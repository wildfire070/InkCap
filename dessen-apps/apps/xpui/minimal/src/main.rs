//! Minimal, a home launcher: a short centred menu under the time and the
//! battery. Each entry in `menu::MENU` opens a firmware screen or an
//! installed dessen app; edit it to build your own home. A recent book adds
//! Continue Reading on top. Back does nothing, since this is the root of the
//! device. See README.md.
//!
//! The modules, from the data to the screen:
//! - `menu`: what the launcher lists, as plain data (the model);
//! - `board`: what is read from the reader, and opening an entry (the data);
//! - `views`: the screen's parts, which only draw what they are given;
//! - `screen`: the screen, its state and what a choice does.

#![no_std]
#![no_main]
#![forbid(unsafe_code)]

mod board;
mod menu;
mod screen;
mod views;

use xpui::App;
/// The device, for `board.rs` and `menu.rs`: XPUI's dessen backend here, a
/// stand-in in the unit tests (apps/xpui/minimal/tests/unit).
use xpui_dessen::system as device;

// Measured on the VM (keys and taps, screens from 480x800 to 1072x1448):
// heap 3,360 B and stack 1,492 B at most. Each gets at most 50 % more,
// rounded up to 256 bytes, as docs/xpui-apps.md says.
xpui_dessen::heap!(4864);
xpui_dessen::stack!(2048);

fn app() -> App {
    // The device's root screen: Back has nowhere to go, so it stays. The
    // entries are plain tap targets, which XPUI marks with no fill or ring:
    // the focused one shows its own look (views/entry.rs).
    App::new(screen::Home::new()).keep_root()
}

xpui_dessen::main!(app);
