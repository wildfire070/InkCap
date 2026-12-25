//! Hello, the smallest dessen app: two lines of text, and any button ends
//! it. The Rust version of dessen's C app `apps/hello.c`, on XPUI. See
//! README.md.
//!
//! The modules:
//! - `screen`: the one screen, its words and what any input does;
//! - `views`: the screen's parts, which only draw what they are given.

#![no_std]
#![no_main]
#![forbid(unsafe_code)]

mod screen;
mod views;

use xpui::App;

// Measured on the VM (every key, taps and swipes, on each board, screens
// from 480x800 to 1448x1072): heap 352 B and stack 928 B at most. Each gets
// at most 50 % more, rounded up to 256 bytes, as docs/xpui-apps.md says.
xpui_dessen::heap!(512);
xpui_dessen::stack!(1280);

fn app() -> App {
    App::new(screen::Hello)
}

xpui_dessen::main!(app);
