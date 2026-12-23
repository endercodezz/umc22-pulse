//! In-process ASIO device for start/stop and callback lifetime tests.
use crate::engine::{Event, BUSY, TIMEOUT};
use crate::{asio::*, API};
use std::{
    sync::{
        atomic::{AtomicUsize, Ordering::*},
        Arc, Mutex, MutexGuard,
    },
    thread::{self, JoinHandle},
    time::{Duration, Instant},
};
use windows::core::{IUnknown, Interface};

#[repr(C)]
struct Device {
    table: &'static Asio,
    planes: [Box<[i32; 48]>; 8],
    callbacks: Callbacks,
    stop: Arc<Event>,
    worker: Option<JoinHandle<()>>,
}
unsafe fn device<'a>(p: Ptr) -> &'a mut Device {
    &mut *p.cast::<Device>()
}
unsafe extern "system" fn release(p: Ptr) -> u32 {
    drop(Box::from_raw(p.cast::<Device>()));
    0
}
unsafe extern "system" fn sizes(_: Ptr, _: *mut i32, _: *mut i32, n: *mut i32, _: *mut i32) -> i32 {
    *n = 48;
    0
}
unsafe extern "system" fn channel(_: Ptr, c: *mut Channel) -> i32 {
    (*c).kind = 18;
    0
}
unsafe extern "system" fn latency(_: Ptr, a: *mut i32, b: *mut i32) -> i32 {
    *a = 96;
    *b = 281;
    0
}
unsafe extern "system" fn create(
    p: Ptr,
    b: *mut Buffer,
    count: i32,
    n: i32,
    cb: *const Callbacks,
) -> i32 {
    let d = device(p);
    if n != 48 {
        return -1;
    }
    d.callbacks = *cb;
    for i in 0..count as usize {
        (*b.add(i)).data = std::array::from_fn(|half| d.planes[i * 2 + half].as_mut_ptr().cast());
    }
    0
}
/// While set, start() hangs like a stuck vendor driver.
static GATE: Mutex<Option<Arc<Event>>> = Mutex::new(None);
static ENTERED: AtomicUsize = AtomicUsize::new(0);
unsafe extern "system" fn start(p: Ptr) -> i32 {
    ENTERED.fetch_add(1, SeqCst);
    let gate = GATE.lock().unwrap().clone();
    if let Some(gate) = gate {
        assert!(gate.wait(60000));
    }
    let d = device(p);
    let stop = d.stop.clone();
    let swap = { d.callbacks.swap }.unwrap();
    d.worker = Some(thread::spawn(move || {
        let mut half = 0;
        while !stop.wait(1) {
            swap(half, 1);
            half ^= 1;
        }
    }));
    0
}
unsafe extern "system" fn stop(p: Ptr) -> i32 {
    let d = device(p);
    d.stop.signal();
    d.worker.take().unwrap().join().unwrap();
    0
}
unsafe extern "system" fn dispose(_: Ptr) -> i32 {
    0
}
static TABLE: Asio = Asio {
    release,
    sizes,
    channel,
    latency,
    create,
    start,
    stop,
    dispose,
    ..API
};
pub fn open() -> Result<IUnknown, i32> {
    let d = Box::new(Device {
        table: &TABLE,
        planes: std::array::from_fn(|_| Box::new([0; 48])),
        callbacks: Callbacks::default(),
        stop: Arc::new(Event::new(true)?),
        worker: None,
    });
    Ok(unsafe { IUnknown::from_raw(Box::into_raw(d).cast()) })
}
static CALLS: AtomicUsize = AtomicUsize::new(0);
unsafe extern "system" fn count(_: i32, _: i32) {
    CALLS.fetch_add(1, Relaxed);
}
// The device, the module reference count and the counters are process-wide.
static SERIAL: Mutex<()> = Mutex::new(());
fn serial() -> MutexGuard<'static, ()> {
    let guard = SERIAL.lock().unwrap_or_else(|e| e.into_inner());
    CALLS.store(0, SeqCst);
    ENTERED.store(0, SeqCst);
    guard
}
fn until(what: &str, mut done: impl FnMut() -> bool) {
    let start = Instant::now();
    while !done() {
        assert!(start.elapsed() < Duration::from_secs(10), "{what}");
        thread::sleep(Duration::from_millis(5));
    }
}
unsafe fn open_host(cb: &Callbacks) -> Ptr {
    let p = crate::Object::alloc(false);
    let mut b = stereo();
    assert_eq!((API.create)(p, b.as_mut_ptr(), 2, 128, cb), 0);
    p
}
fn hold() -> Arc<Event> {
    let gate = Arc::new(Event::new(true).unwrap());
    *GATE.lock().unwrap() = Some(gate.clone());
    gate
}
unsafe fn status(p: Ptr) -> i32 {
    crate::object(p)
        .state
        .lock()
        .unwrap()
        .stats
        .status
        .load(SeqCst)
}
unsafe fn plays(p: Ptr) {
    let before = CALLS.load(SeqCst);
    assert_eq!((API.start)(p), 0);
    until("stream runs", || CALLS.load(SeqCst) >= before + 3);
    assert_eq!((API.stop)(p), 0);
    silent();
}
fn silent() {
    let calls = CALLS.load(SeqCst);
    thread::sleep(Duration::from_millis(100));
    assert_eq!(CALLS.load(SeqCst), calls, "late callback");
}
#[test]
fn hung_start_is_bounded_and_recovers() {
    let _serial = serial();
    unsafe {
        let cb = Callbacks {
            swap: Some(count),
            ..Default::default()
        };
        let p = open_host(&cb);
        let gate = hold();
        let begin = Instant::now();
        assert_ne!((API.start)(p), 0);
        assert!(begin.elapsed() < Duration::from_secs(7));
        assert_eq!(status(p), TIMEOUT);
        // The stuck worker still owns the device: no instance may reopen it.
        let begin = Instant::now();
        assert_ne!((API.start)(p), 0);
        assert_eq!(status(p), BUSY);
        assert_eq!((API.dispose)(p), 0);
        assert_eq!((API.release)(p), 0);
        let p = open_host(&cb);
        assert_ne!((API.start)(p), 0);
        assert!(begin.elapsed() < Duration::from_secs(1));
        assert_eq!(ENTERED.load(SeqCst), 1);
        assert_eq!((API.release)(p), 0);
        // Without any host object the worker alone keeps the module in use.
        assert_ne!(crate::DllCanUnloadNow(), 0);
        *GATE.lock().unwrap() = None;
        gate.signal();
        until("worker exits", || crate::DllCanUnloadNow() == 0);
        until("device is free", || !crate::device_busy());
        assert_eq!(CALLS.load(SeqCst), 0, "late callback");
        let p = open_host(&cb);
        plays(p);
        assert_eq!((API.release)(p), 0);
        assert_eq!(crate::DllCanUnloadNow(), 0);
    }
}
#[test]
fn stop_interrupts_hung_start() {
    let _serial = serial();
    unsafe {
        let p = open_host(&Callbacks {
            swap: Some(count),
            ..Default::default()
        });
        let gate = hold();
        let addr = p as usize;
        let begin = Instant::now();
        let starter = thread::spawn(move || (API.start)(addr as Ptr));
        until("driver start entered", || ENTERED.load(SeqCst) == 1);
        assert_eq!((API.stop)(p), 0);
        assert_ne!(starter.join().unwrap(), 0);
        assert!(begin.elapsed() < Duration::from_secs(4));
        *GATE.lock().unwrap() = None;
        gate.signal();
        until("device is free", || !crate::device_busy());
        assert_eq!(CALLS.load(SeqCst), 0, "late callback");
        plays(p);
        assert_eq!((API.release)(p), 0);
        assert_eq!(crate::DllCanUnloadNow(), 0);
    }
}
#[test]
fn start_stop_restart() {
    let _serial = serial();
    unsafe {
        assert_eq!(crate::DllCanUnloadNow(), 0);
        let p = crate::Object::alloc(false);
        let mut b = stereo();
        let cb = Callbacks {
            swap: Some(count),
            ..Default::default()
        };
        assert_eq!((API.create)(p, b.as_mut_ptr(), 2, 128, &cb), 0);
        for _ in 0..2 {
            CALLS.store(0, Relaxed);
            assert_eq!((API.start)(p), 0);
            assert_ne!((API.start)(p), 0);
            for _ in 0..100 {
                if CALLS.load(Relaxed) >= 3 {
                    break;
                }
                thread::sleep(Duration::from_millis(10));
            }
            assert_eq!((API.stop)(p), 0);
            let calls = CALLS.load(Relaxed);
            assert!(calls >= 3);
            let (mut a, mut out) = (0, 0);
            (API.latency)(p, &mut a, &mut out);
            assert_eq!(out, 617);
            let mut pos = Stamp(0, 0);
            let mut time = Stamp(0, 0);
            (API.position)(p, &mut pos, &mut time);
            assert_eq!(pos.1 as usize, 128 * calls);
            assert_ne!((time.0, time.1), (0, 0));
        }
        assert_eq!((API.dispose)(p), 0);
        assert_ne!(crate::DllCanUnloadNow(), 0);
        assert_eq!((API.release)(p), 0);
        assert_eq!(crate::DllCanUnloadNow(), 0);
    }
}
