//! The heatmap: each day's level, and the grid's squares and how many weeks
//! of them fit a width, which decides how many weeks it keeps.

use alloc::vec::Vec;

use crate::data::log::{DAYS, Stats};
use crate::model::week::weekday;

/// The most weeks the heatmap shows: all the log's history.
pub(crate) const WEEKS: usize = DAYS / 7;
/// A heatmap day still to come this week.
pub const LATER: u8 = u8::MAX;

/// The heatmap's days: a column per week, the newest last, Sunday first in
/// each; a level from 0 (nothing read) to 3, or [`LATER`].
pub struct Heatmap {
    weeks: Vec<[u8; 7]>,
}

impl Heatmap {
    /// Room for `count` weeks, 1 to [`WEEKS`] of them, none counted yet.
    pub(crate) fn new(count: usize) -> Heatmap {
        let mut weeks = Vec::new();
        weeks.resize(count.clamp(1, WEEKS), [LATER; 7]);
        Heatmap { weeks }
    }

    /// The weeks, the newest last.
    pub fn weeks(&self) -> &[[u8; 7]] {
        &self.weeks
    }

    /// Every day of its weeks as its level, today in the last column.
    pub(crate) fn fill(&mut self, stats: &Stats) {
        let today = weekday(stats.end);
        let count = self.weeks.len();
        for (week, days) in self.weeks.iter_mut().enumerate() {
            // How many days ago this week's Sunday was.
            let sunday = (count - 1 - week) * 7 + today;
            for (day, level) in days.iter_mut().enumerate() {
                *level = match sunday.checked_sub(day) {
                    None => LATER,
                    Some(days_ago) => {
                        let index = DAYS.checked_sub(1 + days_ago);
                        let seconds = index.and_then(|index| stats.day.get(index));
                        heat_level(seconds.copied().unwrap_or(0))
                    }
                };
            }
        }
    }
}

/// A day's level for its reading: 0 for none, then 1 (under a quarter of
/// an hour), 2 (under three quarters) and 3.
pub(crate) fn heat_level(seconds: u32) -> u8 {
    match seconds / 60 {
        0 => 0,
        1..=14 => 1,
        15..=44 => 2,
        _ => 3,
    }
}

/// The smallest a heatmap square gets when the page is short of room.
const SMALLEST: i32 = 6;

/// A heatmap square's side and the space after it, for the small font's
/// line height: three quarters of a line, a quarter of that apart (2 at
/// least). The legend's squares, and the days' when there is room.
pub fn heat_cell(small_line: i32) -> (i32, i32) {
    let cell = small_line * 3 / 4;
    (cell, heat_spacing(cell))
}

/// The days' square in a box `height` pixels tall: the legend's when its
/// seven rows fit, else the largest that fits, [`SMALLEST`] at least.
pub fn heat_fit(height: i32, small_line: i32) -> i32 {
    let (cell, _) = heat_cell(small_line);
    (SMALLEST..=cell.max(SMALLEST))
        .rev()
        .find(|&side| heat_rows(side) <= height)
        .unwrap_or(SMALLEST)
}

/// The height of the seven rows at their smallest and at the legend's size.
pub fn heat_heights(small_line: i32) -> (i32, i32) {
    (heat_rows(SMALLEST), heat_rows(heat_cell(small_line).0))
}

/// The space after a heatmap square `cell` pixels wide: a quarter of it, 2
/// at least.
pub fn heat_spacing(cell: i32) -> i32 {
    (cell / 4).max(2)
}

/// The height of a week's seven squares, `cell` pixels each, Sunday to
/// Saturday.
pub fn heat_rows(cell: i32) -> i32 {
    7 * cell + 6 * heat_spacing(cell)
}

/// How many weeks, one column each, fit `width` pixels; 1 to [`WEEKS`].
pub fn weeks_that_fit(width: i32, cell: i32, spacing: i32) -> usize {
    let pitch = (cell + spacing).max(1);
    ((width + spacing) / pitch).clamp(1, WEEKS as i32) as usize
}

/// The room the weeks are counted in on each side, inside the card's
/// outline: the original app's card padding, so that every screen shows
/// as many weeks as the original's ("Last 29 weeks" at 552x768).
const CARD_INSET: i32 = 12;

/// How many weeks the heatmap shows in a card `card_width` pixels wide,
/// for the small font's line height: the legend's squares, counted inside
/// [`CARD_INSET`] on each side, as the original counts them.
pub fn weeks_in_card(card_width: i32, small_line: i32) -> usize {
    let (cell, spacing) = heat_cell(small_line);
    weeks_that_fit(card_width - 2 * CARD_INSET, cell, spacing)
}
