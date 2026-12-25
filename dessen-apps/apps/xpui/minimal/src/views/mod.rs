//! The views: the screen's parts, each a small component that takes ready
//! data and only turns it into pixels.
//!
//! - `status_line`: the time and the battery, centred at the top;
//! - `menu_list`: the entries, one under another, centred on the screen;
//! - `entry`: one entry, and how it looks plain and selected;
//! - `styles`: the sizes and looks, the C original's values.

mod entry;
mod menu_list;
mod status_line;
mod styles;

pub use menu_list::MenuList;
pub use status_line::StatusLine;
