#[path = "common/audio.rs"]
mod audio;
mod common;
use common::Host;
fn main() {
    if !unsafe { audio::run(true) } {
        std::process::exit(1);
    }
}
