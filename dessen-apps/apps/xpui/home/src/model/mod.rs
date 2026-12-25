//! What the screen shows, made ready from what the reader answers: nothing
//! here draws or reaches the reader, so the unit tests run all of it.
//!
//! - `record`: a book's fields, out of what the reader's shelf hands over;
//! - `book_row`: one book as its row shows it;
//! - `shelf`: the page of rows, what is selected (a row or a cell of the
//!   bar), and where a key or a swipe moves to.

pub mod book_row;
pub mod record;
pub mod shelf;

pub use book_row::{BookRow, NOT_STARTED, Progress};
pub use shelf::{Pick, Selection, Shelf, Step};
