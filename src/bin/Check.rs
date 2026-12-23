#[path = "common/audio.rs"]
mod audio;
mod common;
use common::Host;
fn main() {
    if !unsafe { audio::run(false) } {
        std::process::exit(1);
    }
}
