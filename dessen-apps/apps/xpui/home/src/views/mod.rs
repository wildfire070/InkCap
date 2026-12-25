//! The views: the screen's parts, each a small component that takes ready
//! data and only turns it into pixels.
//!
//! - `heading`: "Recents" and the page's range, over a rule;
//! - `book_list`: the page's rows, built one at a time;
//! - `book_row`: one book: its cover, title, author and progress;
//! - `empty_shelf`: what to do while there are no books;
//! - `nav_bar`: the bar of the reader's own screens along the bottom;
//! - `styles`: the selection's and the bars' looks, the C original's.

mod book_list;
mod book_row;
mod empty_shelf;
mod heading;
mod nav_bar;
mod styles;

pub use book_list::BookList;
pub use empty_shelf::EmptyShelf;
pub use heading::Heading;
pub use nav_bar::{NAV, NavBar};
