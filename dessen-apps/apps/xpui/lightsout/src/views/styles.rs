//! The screen's sizes: the C original's values (dessen's `apps/lightsout.c`),
//! kept as they were. There the board's squares are laid out from the top
//! left of a band `HEADER` from the top, `FOOTER` short of the bottom and
//! `SIDE_MARGIN` in from each side; here the same band is the room the board
//! is offered.

/// Between squares (`GAP`). Each square keeps half of it on every side of its
/// cell, so a cell is a square and its share of the gaps.
pub const GAP: i32 = 8;
/// The board's top edge, from the top of the screen (`HEADER`).
pub const HEADER: i32 = 64;
/// Kept free under the board's band (`FOOTER`).
pub const FOOTER: i32 = 110;
/// Kept free on each side of the board's band (half of `w - 48`).
pub const SIDE_MARGIN: i32 = 24;
/// The status line's top, from the top of the screen.
pub const STATUS_TOP: i32 = 16;
/// Between the board's last row and the hint (`fy`'s 12).
pub const HINT_GAP: i32 = 12;
/// From the hint's first line to its second.
pub const HINT_LINE: i32 = 36;
/// The paper inside an unlit square starts this far in from its edge.
pub const SQUARE_EDGE: i32 = 3;
/// The cursor's dot is inset by `DOT_INSET_EIGHTHS` eighths of the square on
/// every side: a quarter of the square, in its middle.
pub const DOT_INSET_EIGHTHS: i32 = 3;

/// The room above the board's cells: the status line's band. The cells
/// begin half a gap above the first square.
pub const STATUS_BAND: i32 = HEADER - STATUS_TOP - GAP / 2;
/// The room under the board's band, half a gap of its last row's cell
/// included: where the hint goes.
pub const HINT_BAND: i32 = FOOTER + GAP / 2;
/// From the foot of the board's last cell to the hint.
pub const HINT_TOP: i32 = GAP / 2 + HINT_GAP;
/// From the left of the board's band to its first square, where the status
/// line and the hint start too. Their room runs on to the screen's right
/// edge, as the original's lines do.
pub const TEXT_INSET: i32 = SIDE_MARGIN + GAP / 2;
