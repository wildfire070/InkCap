//! The model: the puzzle, the game in play and the screen's sizes, plain
//! data with no drawing, so the unit tests (apps/xpui/sudoku/tests/unit) run it
//! on the desktop.
//!
//! - `board`: the digits placed, the solution, and a solver that counts
//!   solutions;
//! - `generate`: making a puzzle with exactly one solution;
//! - `game`: a game in play: the board, the cursor, and what keys and taps
//!   do to them;
//! - `layout`: the board's and the pad's sizes for a screen, the C
//!   original's sums.

pub mod board;
pub mod game;
pub mod generate;
pub mod layout;
