//! The model: what the cards show, made ready from the data when the log is
//! read (and again after an import). Every name, minute, share, level and
//! time is worked out here; the views take them as they are and only turn
//! them into pixels. Nothing here draws.
//!
//! - `share`: a part of a whole, for the bars;
//! - `tiles`: the tiles' figures;
//! - `week`: the week chart's days, and day names;
//! - `hours`: the time-of-day chart's bars;
//! - `heatmap`: the days' levels, and the grid's size;
//! - `most_read`: the books read longest;
//! - `book`: the book being read.

use alloc::boxed::Box;
use alloc::string::String;
use alloc::vec::Vec;

use crate::data::log::Stats;

pub(crate) mod book;
pub(crate) mod heatmap;
pub(crate) mod hours;
pub(crate) mod most_read;
pub(crate) mod share;
pub(crate) mod tiles;
pub(crate) mod week;

pub use book::{COVER_MAX, CurrentBook};
pub use heatmap::{Heatmap, LATER};
pub use most_read::ReadBook;
pub use share::Share;
pub use tiles::Tile;
pub use week::WeekDay;

/// Everything the cards show from the log.
pub struct Model {
    /// Today, the last 7 days, the streak and the time in all.
    pub summary: [Tile; 4],
    /// Sessions, their average, the best streak and the books' worth.
    pub totals: [Tile; 4],
    /// The last 7 days, today last.
    pub week: [WeekDay; 7],
    /// The reading by the hour it started, each a share of the busiest
    /// hour's; `None` for an hour with none.
    pub hours: [Option<Share>; 24],
    /// As many weeks as the screen shows.
    pub heatmap: Heatmap,
    /// Up to three books, most read first.
    pub most_read: Vec<ReadBook>,
}

impl Model {
    /// The model of `stats`, with `weeks` weeks of heatmap, made ready on the
    /// heap: built in place there, it is never whole on the stack.
    // Not inlined: its parts would stay in the caller's frame, under
    // every call it makes after.
    #[inline(never)]
    pub fn new(stats: &Stats, weeks: usize) -> Box<Model> {
        const NO_TILE: Tile = ("", String::new());
        let mut model = Box::new(Model {
            summary: [NO_TILE; 4],
            totals: [NO_TILE; 4],
            week: [WeekDay::NONE; 7],
            hours: [None; 24],
            heatmap: Heatmap::new(weeks),
            most_read: Vec::new(),
        });
        model.reload(stats);
        model
    }

    /// Made ready again from `stats`, after an import. The hours and the
    /// heatmap, the largest parts, are filled where they are.
    #[inline(never)]
    pub fn reload(&mut self, stats: &Stats) {
        self.summary = tiles::summary_tiles(stats);
        self.totals = tiles::totals_tiles(stats);
        self.week = week::week_days(stats);
        hours::fill_hours(&mut self.hours, stats);
        self.heatmap.fill(stats);
        self.most_read = most_read::most_read(stats);
    }
}
