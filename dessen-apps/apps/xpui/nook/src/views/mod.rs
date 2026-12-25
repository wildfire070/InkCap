//! The views: the screens' parts, each a small component that takes ready
//! data and only turns it into pixels.
//!
//! - `bookcase`: the case, its cubbies and the numbers round them;
//! - `numbers`: a row of the column numbers, or a column of the row numbers;
//! - `complete_line`: the line under a complete shelf, with Next Shelf;
//! - `help_page`: how to play, the pictures and the rules;
//! - `help_picture`: a row of the help page's pictures after its mark;
//! - `art`: the game's art, drawn with a pen;
//! - `styles`: the sizes the help page's pictures are set apart by.

pub mod art;
mod bookcase;
mod complete_line;
mod help_page;
mod help_picture;
mod numbers;
pub mod styles;

pub use bookcase::Bookcase;
pub use complete_line::CompleteLine;
pub use help_page::HelpPage;
