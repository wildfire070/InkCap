//! The screen's looks: the C original's values (dessen's `apps/sudoku.c`),
//! kept as they were. The sizes that follow from the screen are the model's
//! [`Layout`](crate::model::layout::Layout).

use crate::model::layout::GRID_TOP;

/// The title's top, from the top of the screen (`dsn_text(.., 12, ..)`).
pub const TITLE_TOP: i32 = 12;
/// The splash's left edge, from the left of the screen (`MARGIN`).
pub const SPLASH_LEFT: i32 = 16;
/// The board's outside rules and those round each 3 × 3 box. The original
/// asks the firmware for a 4-pixel line, which it draws 5 pixels wide.
pub const BOX_RULE: i32 = 5;
/// The rules between the other cells.
pub const CELL_RULE: i32 = 1;
/// Cells along a box's side: a box rule after every third cell.
pub const BOX_CELLS: usize = 3;
/// From the title's top to the board's outside rule, which is drawn round
/// the cells, so the cells start at `GRID_TOP`.
pub const TITLE_BAND: i32 = GRID_TOP - TITLE_TOP - BOX_RULE;
/// Between the board's last row of cells and the pad (`pad_y`'s 14).
pub const PAD_GAP: i32 = 14;
/// Between the pad and the status line (the `+ 12` under the pad).
pub const STATUS_GAP: i32 = 12;
/// A pad key's outline.
pub const KEY_EDGE: i32 = 2;
/// A pad key's outline starts this far in from each side of its share of
/// the pad, so neighbouring keys stand apart.
pub const KEY_INSET: i32 = 2;
/// The erase key's cross. The original asks the firmware for 3-pixel lines,
/// which it draws 5 pixels across each row on a diagonal; 4 here comes
/// closest to that weight.
pub const CROSS_STROKE: i32 = 4;
/// The cursor: a frame this wide just inside the cell's edges, under the
/// rules.
pub const CURSOR_FRAME: i32 = 5;
