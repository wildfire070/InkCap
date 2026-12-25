//! The views: the screen's parts, each a small component that takes ready
//! data and only turns it into pixels.
//!
//! - `status_line`: the name, the level and the moves, over the board;
//! - `board`: the five-by-five board of squares;
//! - `square`: one square's game art, lit, unlit and under the cursor;
//! - `hint`: what to do now, under the board;
//! - `styles`: the sizes, the C original's values.

mod board;
mod hint;
mod square;
mod status_line;
pub mod styles;

pub use board::LightsBoard;
pub use hint::Hint;
pub use status_line::StatusLine;
