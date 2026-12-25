//! The looks the screen's parts share: the C original's (dessen's
//! `apps/home.c`), kept as they were.

use xpui::{Ink, Insets, ProgressBarStyle, SelectionStyle, Shape};

/// The selected row: a light grey band with 18 px corners behind it.
pub const SELECTED_ROW: SelectionStyle =
    SelectionStyle::filled(Ink::LightGrey).shape(Shape::Rounded(ROW_CORNER));

/// The selected cell of the bar, which the original never selects (the
/// keys reach the bar as in CrossPoint's home): the row's band,
/// `BAND_INSET` inside the cell, so it keeps clear of the bar's rule, with
/// the row's corners (a mark drawn inside a view rounds `BAND_INSET` less).
pub const SELECTED_CELL: SelectionStyle = SELECTED_ROW
    .shape(Shape::Rounded(ROW_CORNER + BAND_INSET))
    .offset(Insets::all(-BAND_INSET));

/// The selected band's corners.
const ROW_CORNER: i32 = 18;

/// How far a book is read: a light grey capsule 10 px tall, the part read
/// black over it, with no outline.
pub const READ_BAR: ProgressBarStyle = ProgressBarStyle::filled()
    .track(Ink::LightGrey)
    .fill(Ink::Black)
    .shape(Shape::Capsule)
    .no_stroke();

/// The bar on the selected row: its track white, so it shows on the band.
pub const READ_BAR_SELECTED: ProgressBarStyle = READ_BAR.track(Ink::White);

/// How tall a reading bar is.
pub const READ_BAR_HEIGHT: i32 = 10;
/// Between the bar and its figure.
pub const PERCENT_GAP: i32 = 12;
/// The figure's room beside the bar: the bar ends 70 px short of the row.
pub const PERCENT_WIDTH: i32 = 58;
/// Between the cover and the words.
pub const COVER_GAP: i32 = 20;
/// Between the title and the author.
pub const AUTHOR_GAP: i32 = 6;
/// Between the author and the bar.
pub const BAR_GAP: i32 = 18;
/// How far the selected band reaches past the words, either side.
pub const BAND_REACH: i32 = 12;
/// Between the band and the edge of its row, above and below.
pub const BAND_INSET: i32 = 6;
/// From the bar's rule to the top of a cell's icon.
pub const NAV_ICON_TOP: i32 = 12;
/// Between a cell's icon and its label.
pub const NAV_LABEL_GAP: i32 = 5;
