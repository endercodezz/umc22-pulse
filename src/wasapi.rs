use crate::engine::*;
use std::{collections::VecDeque, ptr::null_mut, sync::atomic::Ordering::Relaxed};
use windows::{
    core::{Result, GUID},
    Win32::{
        Devices::FunctionDiscovery::PKEY_Device_FriendlyName,
        Foundation::{E_FAIL, HANDLE},
        Media::Audio::*,
        System::Com::*,
    },
};
use windows_sys::Win32::System::Threading::WaitForMultipleObjects;

fn matches_device(name: &str) -> bool {
    let name = name.to_ascii_uppercase();
    name.contains("UMC22")
        || name.contains("BEHRINGER USB WDM AUDIO")
        || name.contains("BEHRINGER USB AUDIO")
}
unsafe fn endpoint(devices: &IMMDeviceEnumerator, flow: EDataFlow) -> Result<IMMDevice> {
    let list = devices.EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE)?;
    let mut found = None;
    for i in 0..list.GetCount()? {
        let device = list.Item(i)?;
        let Ok(name) = device
            .OpenPropertyStore(STGM_READ)
            .and_then(|store| store.GetValue(&PKEY_Device_FriendlyName))
        else {
            continue;
        };
        if matches_device(&name.to_string()) {
            // Never silently route to a default microphone or guess between two cards.
            if found.is_some() {
                return Err(E_FAIL.into());
            }
            found = Some(device);
        }
    }
    found.ok_or(E_FAIL.into())
}
unsafe fn open(
    devices: &IMMDeviceEnumerator,
    flow: EDataFlow,
    event: &Event,
    frames: usize,
) -> Result<IAudioClient> {
    let dev = endpoint(devices, flow)?;
    let client: IAudioClient = dev.Activate(CLSCTX_ALL, None)?;
    let fmt = client.GetMixFormat()?;
    let f = *fmt;
    let float = f.wFormatTag == 3
        || (f.wFormatTag == 0xfffe && f.cbSize >= 22 && {
            let sub = (*fmt.cast::<WAVEFORMATEXTENSIBLE>()).SubFormat;
            sub == GUID::from_u128(0x00000003_0000_0010_8000_00aa00389b71)
        });
    let result = if float
        && f.nChannels == 2
        && f.nSamplesPerSec == 48000
        && f.wBitsPerSample == 32
        && f.nBlockAlign == 8
    {
        client.Initialize(
            AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
            frames as i64 * 10000000 / 48000,
            0,
            fmt,
            None,
        )
    } else {
        Err(AUDCLNT_E_UNSUPPORTED_FORMAT.into())
    };
    CoTaskMemFree(Some(fmt.cast()));
    result?;
    client.SetEventHandle(HANDLE(event.0))?;
    Ok(client)
}
struct Stream(IAudioClient);
impl Drop for Stream {
    fn drop(&mut self) {
        unsafe {
            let _ = self.0.Stop();
        }
    }
}
struct Capture {
    fifo: VecDeque<Frame>,
    next: Option<u64>,
    primed: bool,
}
impl Capture {
    unsafe fn drain(&mut self, src: &IAudioCaptureClient, n: usize, s: &Stats) -> Result<()> {
        for _ in 0..16 {
            if src.GetNextPacketSize()? == 0 {
                break;
            }
            let (mut data, mut count, mut flags, mut pos) = (null_mut(), 0, 0, 0);
            src.GetBuffer(&mut data, &mut count, &mut flags, Some(&mut pos), None)?;
            if let Some(expected) = self.next {
                if pos != expected {
                    s.jumps.fetch_add(1, Relaxed);
                }
                if flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY.0 as u32 != 0 {
                    s.gap(&s.discontinuities);
                }
            }
            self.next = Some(pos.wrapping_add(count as u64));
            for i in 0..count as usize {
                if self.fifo.len() == CAP {
                    self.fifo.drain(..n);
                    s.gap(&s.overflows);
                }
                let x = if flags & AUDCLNT_BUFFERFLAGS_SILENT.0 as u32 != 0 || data.is_null() {
                    [0.; 2]
                } else {
                    data.cast::<Frame>().add(i).read_unaligned()
                };
                self.fifo.push_back(x);
            }
            src.ReleaseBuffer(count)?;
        }
        Ok(())
    }
    fn mix(&mut self, e: &mut Engine) {
        let n = e.buffers.n;
        if self.fifo.len() >= n + reserve(n) {
            self.primed = true;
        }
        if self.primed && self.fifo.len() < n {
            e.stats.gap(&e.stats.shortages);
            self.primed = false;
        }
        e.mix(|| {
            if self.primed {
                self.fifo.pop_front().unwrap_or_default()
            } else {
                [0.; 2]
            }
        });
    }
}
pub unsafe fn run(e: &mut Engine) -> Result<()> {
    let devices: IMMDeviceEnumerator = CoCreateInstance(&MMDeviceEnumerator, None, CLSCTX_ALL)?;
    let tick = Event::new(false).map_err(|_| E_FAIL)?;
    let capture = Event::new(false).map_err(|_| E_FAIL)?;
    let n = e.buffers.n;
    let stats = e.stats.clone();
    let out = Stream(open(&devices, eRender, &tick, stats.target(n).max(1440))?);
    let sink: IAudioRenderClient = out.0.GetService()?;
    let input = if e.buffers.recording() {
        let stream = Stream(open(&devices, eCapture, &capture, 4800)?);
        let src: IAudioCaptureClient = stream.0.GetService()?;
        stream.0.Start()?;
        Some((stream, src))
    } else {
        None
    };
    let capacity = out.0.GetBufferSize()? as usize;
    let adaptive = n < 512 && capacity >= 1440;
    let mut goal = if adaptive {
        1440
    } else {
        capacity.min(stats.target(n))
    };
    let mut staging = vec![[0.; 2]; goal];
    let mut queue = Capture {
        fifo: VecDeque::with_capacity(CAP),
        next: None,
        primed: false,
    };
    let mut offset = n;
    sink.GetBuffer(goal as u32)?;
    sink.ReleaseBuffer(goal as u32, AUDCLNT_BUFFERFLAGS_SILENT.0 as u32)?;
    out.0.Start()?;
    e.online();
    let waits = [e.quit.0, tick.0, capture.0];
    loop {
        let w =
            WaitForMultipleObjects(if input.is_some() { 3 } else { 2 }, waits.as_ptr(), 0, 2000);
        if w == 0 {
            return Ok(());
        }
        if w != 1 && w != 2 {
            return Err(E_FAIL.into());
        }
        if let Some((_, src)) = &input {
            queue.drain(src, n, &stats)?;
        }
        if w == 2 {
            continue;
        }
        let pad = out.0.GetCurrentPadding()? as usize;
        if adaptive {
            if stats.events.load(Relaxed) < 24 {
                if pad < 960 {
                    stats.extra.store(480, Relaxed);
                }
            } else {
                if pad == 0 {
                    stats.extra.store(480, Relaxed);
                }
                goal = stats.target(n);
            }
        }
        if pad >= goal {
            continue;
        }
        let count = goal - pad;
        let mut dst = &mut staging[..count];
        while !dst.is_empty() {
            if offset == n {
                queue.mix(e);
                offset = 0;
            }
            let take = dst.len().min(n - offset);
            dst[..take].copy_from_slice(&e.block[offset..offset + take]);
            offset += take;
            dst = &mut dst[take..];
        }
        let pad = out.0.GetCurrentPadding()?;
        if pad == 0 {
            stats.empty.fetch_add(1, Relaxed);
            if adaptive {
                stats.extra.store(480, Relaxed);
                goal = 1440;
            }
        }
        stats.minimum.fetch_min(pad, Relaxed);
        stats.events.fetch_add(1, Relaxed);
        let bytes = sink.GetBuffer(count as u32)?;
        std::ptr::copy_nonoverlapping(staging.as_ptr().cast::<u8>(), bytes, count * 8);
        sink.ReleaseBuffer(count as u32, 0)?;
    }
}
#[test]
fn discovery() {
    assert!(matches_device("Лин. вход (BEHRINGER USB WDM AUDIO 2.8.40)"));
    assert!(!matches_device("Steam Streaming Microphone"));
}
#[test]
#[ignore = "enumerates local endpoints without starting audio"]
fn enumerate_card() {
    unsafe {
        CoInitializeEx(None, COINIT_MULTITHREADED).ok().unwrap();
        {
            let d: IMMDeviceEnumerator =
                CoCreateInstance(&MMDeviceEnumerator, None, CLSCTX_ALL).unwrap();
            for flow in [eRender, eCapture] {
                endpoint(&d, flow).unwrap();
            }
        }
        CoUninitialize();
    }
}

#[test]
fn capture_primes_recovers_and_counts_once() {
    use crate::{asio::Callbacks, engine::Buffers};
    use std::sync::Arc;
    for n in [128, 256, 512, 1024, 2048] {
        let mut b = Buffers::new(n, Callbacks::default());
        b.used[2] = true;
        let event = || Arc::new(Event::new(true).unwrap());
        let mut e = Engine::new(Arc::new(b), Arc::default(), event(), event());
        let mut q = Capture {
            fifo: VecDeque::from(vec![[0.5, -0.5]; reserve(n) + n - 1]),
            primed: false,
            next: None,
        };
        q.mix(&mut e);
        assert!(!q.primed);
        assert_eq!(q.fifo.len(), reserve(n) + n - 1);
        q.fifo.push_back([0.; 2]);
        q.mix(&mut e);
        assert!(q.primed);
        assert_eq!(q.fifo.len(), reserve(n));
        unsafe {
            assert_eq!(*e.buffers.plane(2, 1), 0.5);
            assert_eq!(*e.buffers.plane(3, 1), -0.5);
        }
        q.fifo.clear();
        q.mix(&mut e);
        q.mix(&mut e);
        assert!(!q.primed);
        unsafe {
            assert_eq!(*e.buffers.plane(2, 1), 0.);
        }
        assert_eq!(e.stats.shortages.load(Relaxed), 1);
        assert_eq!(e.stats.gaps.load(Relaxed), 1);
        q.fifo.resize(n + reserve(n), [0.25; 2]);
        q.mix(&mut e);
        assert!(q.primed);
    }
}
