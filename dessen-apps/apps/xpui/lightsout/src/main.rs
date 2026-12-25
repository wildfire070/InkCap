//! Lights Out: flipping a square also flips its four neighbours; turn the
//! whole board white. Tap a square, or move the cursor with the keys and flip
//! with Confirm. Every level is solvable: it is built by pressing random
//! squares, starting from a solved board. See README.md.
//!
//! The modules, from the data to the screen:
//! - `model`: the board, its levels and a game in play (unit-tested);
//! - `views`: the screen's parts, which only draw what they are given;
//! - `screen`: the screen, its state and what keys and taps do.

#![no_std]
#![no_main]
#![forbid(unsafe_code)]

mod model;
mod screen;
mod views;

use xpui::App;

// Measured on the VM (keys and taps, solving a level and the next, screens
// from 320x800 to 1448x1072): heap 912 B and stack 1,040 B at most. Each gets
// at most 50 % more, rounded up to 256 bytes, as docs/xpui-apps.md says.
xpui_dessen::heap!(1280);
xpui_dessen::stack!(1536);

fn app() -> App {
    App::new(screen::LightsOut::new())
}

xpui_dessen::main!(app);
