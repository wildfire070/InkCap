//! The views: the screen's parts, each a small component that takes ready
//! data and only turns it into pixels.
//!
//! - `title_line`: "Sudoku", over the board;
//! - `board`: the nine-by-nine board and its rules;
//! - `board_cell`: one cell: its digit, bold for a printed clue, and the
//!   cursor's frame;
//! - `number_pad`: the ten keys under the board;
//! - `pad_key`: one key, a digit or the cross that erases;
//! - `status_line`: the cells left, or the puzzle solved, under the pad;
//! - `splash`: what shows while the first puzzle is made;
//! - `styles`: the looks, the C original's values.

mod board;
mod board_cell;
mod number_pad;
mod pad_key;
mod splash;
mod status_line;
pub mod styles;
mod title_line;

pub use board::SudokuBoard;
pub use number_pad::NumberPad;
pub use splash::Splash;
pub use status_line::StatusLine;
pub use title_line::TitleLine;
