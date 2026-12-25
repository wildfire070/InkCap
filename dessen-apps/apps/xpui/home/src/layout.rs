//! The sizes the screen is built from, the C original's (dessen's
//! `apps/home.c`), and how many books a page holds. Plain numbers, so the
//! unit tests reach them.

/// The side margin of the heading and the list (`GUTTER`).
pub const GUTTER: i32 = 28;
/// From the top of the screen to the heading.
pub const HEADING_TOP: i32 = 24;
/// From the top of the heading to the rule under it (`HEADER - 14 - 24`).
pub const HEADING_HEIGHT: i32 = 34;
/// From the rule to the first row: the list starts at `HEADER`, 72 px down.
pub const RULE_GAP: i32 = 13;
/// How tall a cover is read and drawn (`COVER_H`); a row is built round it.
pub const COVER_HEIGHT: i32 = 92;
/// The most a cover may take, in bytes (`COVER_MAX`).
pub const COVER_BYTES: usize = 1024;
/// One book's row: the cover, 14 px above and below it (`rowH`).
pub const ROW_HEIGHT: i32 = COVER_HEIGHT + 28;
/// The bar of destinations along the bottom (`FOOT_H`).
pub const NAV_HEIGHT: i32 = 92;
/// How many cells the bar has: Files, OPDS, Plugins, Transfer, Settings.
pub const NAV_CELLS: usize = 5;
/// Kept clear between the list and the bar of destinations.
pub const LIST_GAP: i32 = 8;
/// The most books a page holds, however tall the screen, as in the
/// original: the most the firmware's shelf hands over at once
/// (`DSN_SHELF_PAGE_MAX`).
pub const MOST_BOOKS: usize = 8;

/// Where the list starts: under the heading, its rule and the gap.
pub const LIST_TOP: i32 = HEADING_TOP + HEADING_HEIGHT + 1 + RULE_GAP;

/// How many rows fit on a screen `height` pixels tall, between the heading
/// and the bar of destinations: one at least, [`MOST_BOOKS`] at most.
pub fn books_per_page(height: i32) -> usize {
    let room = height - LIST_TOP - NAV_HEIGHT - LIST_GAP;
    (room / ROW_HEIGHT).clamp(1, MOST_BOOKS as i32) as usize
}

/// How wide a row's words can be on a screen `width` pixels wide: the
/// list's width, as on a row with no cover.
pub fn words_room(width: i32) -> i32 {
    width - 2 * GUTTER
}
