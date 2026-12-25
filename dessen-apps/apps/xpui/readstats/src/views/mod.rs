//! The views: the screen's parts, each a small component over the model's
//! plain data, which it only turns into pixels; and what only they use.
//!
//! - `tiles`, `heatmap`, `charts`, `most_read`: the cards;
//! - `book_card`, `cover`: the book being read, and its cover;
//! - `home_icons`, `glyphs`: the icons for the firmware's screens, and
//!   their bitmaps;
//! - `empty_stats`: the first page with nothing to count;
//! - `sizes`: the margins and gaps, and what the screen's size decides;
//! - `styles`: the looks the parts share (the reading bar, the sections' boxes).

mod book_card;
mod charts;
mod cover;
mod empty_stats;
mod glyphs;
mod heatmap;
mod home_icons;
mod most_read;
pub(crate) mod sizes;
mod styles;
mod tiles;

pub use book_card::{BookCard, book_card_least};
pub use charts::{HourCard, WeekCard};
pub use cover::BookCover;
pub use empty_stats::EmptyStats;
pub use heatmap::HeatmapCard;
pub use home_icons::{HOME_SCREENS, HomeIcons};
pub use most_read::MostReadCard;
pub use tiles::TileGrid;
