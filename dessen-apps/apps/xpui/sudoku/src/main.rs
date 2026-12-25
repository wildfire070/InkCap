//! Sudoku. Every puzzle is made on the device and has exactly one solution.
//! Tap a cell, then a number under the board (the cross empties it). With
//! the keys: move the cursor, and Confirm steps the cell through 1 to 9 and
//! empty. See README.md.
//!
//! The modules, from the data to the screen:
//! - `model`: the puzzle, a game in play and the screen's sizes
//!   (unit-tested);
//! - `views`: the screen's parts, which only draw what they are given;
//! - `screen`: the screen, its state and what keys and taps do.

#![no_std]
#![no_main]
#![forbid(unsafe_code)]

mod model;
mod screen;
mod views;

use xpui::App;
/// The device, for `model`: XPUI's dessen backend here, a stand-in in the
/// unit tests (apps/xpui/sudoku/tests/unit).
use xpui_dessen::system as device;

use crate::model::game::Game;
use crate::model::generate;

// Measured on the VM (keys and taps, solving the puzzle, a full board with a
// mistake and the next puzzle, screens from 320x800 to 1448x1072): heap
// 1,464 B and stack 4,520 B at most, the stack while a puzzle is made. Each
// gets at most 50 % more, rounded up to 256 bytes, as docs/xpui-apps.md says.
xpui_dessen::heap!(2048);
xpui_dessen::stack!(5888);

fn app() -> App {
    // Making the first puzzle takes a moment, so say so first.
    App::splash(views::Splash, || {
        screen::Sudoku::new(Game::new(generate::puzzle()))
    })
}

xpui_dessen::main!(app);
