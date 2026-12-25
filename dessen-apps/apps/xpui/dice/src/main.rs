//! Dice: a roller of polyhedral dice for tabletop games, d4 to d100. Tap a
//! die to roll it, or tap the result to roll the same die again. With keys,
//! Up and Down pick a die and Confirm rolls it; Back leaves. See README.md.
//!
//! The modules, from the data to the screen:
//! - `model`: the dice and their rolls, as plain data;
//! - `views`: the screen's parts, which only draw what they are given;
//! - `screen`: the screen, its state and what a tap or a key does.

#![no_std]
#![no_main]
#![forbid(unsafe_code)]

extern crate alloc;

mod model;
mod screen;
mod views;

use xpui::App;
/// The device, for `model`: XPUI's dessen backend here, a stand-in in the
/// unit tests (apps/xpui/dice/tests/unit).
use xpui_dessen::system as device;

// Measured on the VM (keys, taps and five rolls kept, screens from 320x800
// to 1448x1072): heap 1,384 B and stack 1,168 B at most. Each gets at most
// 50 % more, rounded up to 256 bytes, as docs/xpui-apps.md says.
xpui_dessen::heap!(2048);
xpui_dessen::stack!(1536);

fn app() -> App {
    App::new(screen::DiceScreen::new())
}

xpui_dessen::main!(app);
