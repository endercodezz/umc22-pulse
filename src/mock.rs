//! In-process ASIO device for start/stop and callback lifetime tests.
use crate::engine::Event;
use crate::{asio::*, API};
use std::{
    sync::{
        atomic::{AtomicUsize, Ordering::*},
        Arc,
    },
    thread::{self, JoinHandle},
    time::Duration,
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
unsafe extern "system" fn start(p: Ptr) -> i32 {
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
#[test]
fn start_stop_restart() {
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
