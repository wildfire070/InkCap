//! The board's and the number pad's sizes for a screen: the C original's
//! sums (dessen's `apps/sudoku.c`, its `main` and `draw`), kept as they were.
//!
//! There the board's cells are as large as both the screen's width, less a
//! margin on each side, and the band under the board's top allow, that band
//! holding nine rows of cells and the pad, about a cell tall, with room left
//! under it for the status line. The pad's ten keys are as wide together as
//! nine cells.

/// Kept free on each side of the board (`MARGIN`).
pub const MARGIN: i32 = 16;
/// The board's top edge, from the top of the screen (`GRID_Y`).
pub const GRID_TOP: i32 = 48;
/// Kept free under the board's band, for the gaps and the status line.
pub const BELOW: i32 = 70;
/// Cells along a side of the board.
const SIDE: i32 = 9;
/// Rows the board's band is shared by: the board's nine and the pad's one.
const BAND_ROWS: i32 = SIDE + 1;
/// Keys on the number pad.
const KEYS: i32 = 10;

/// The sizes the board and the pad are drawn at on one screen.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Layout {
    /// A board cell's side.
    pub cell: i32,
    /// A number pad key's side.
    pub key: i32,
}

impl Layout {
    /// The sizes for a screen `width` by `height` pixels.
    pub fn for_screen(width: i32, height: i32) -> Self {
        let across = (width - 2 * MARGIN) / SIDE;
        let down = (height - GRID_TOP - BELOW) / BAND_ROWS;
        let cell = across.min(down).max(0);
        Layout {
            cell,
            key: SIDE * cell / KEYS,
        }
    }

    /// The board's side, its nine cells.
    pub fn board(&self) -> i32 {
        SIDE * self.cell
    }

    /// The pad's width, its ten keys.
    pub fn pad(&self) -> i32 {
        KEYS * self.key
    }

    /// The width of a digit in a cell, half its height.
    pub fn cell_digit(&self) -> i32 {
        self.cell * 3 / 10
    }

    /// A printed clue's stroke: heavy.
    pub fn clue_stroke(&self) -> i32 {
        (self.cell_digit() / 3).max(2)
    }

    /// An entry's stroke: thin.
    pub fn entry_stroke(&self) -> i32 {
        (self.cell_digit() / 7).max(2)
    }

    /// The width of a digit on a pad key, half its height.
    pub fn key_digit(&self) -> i32 {
        self.key * 3 / 10
    }

    /// A pad digit's stroke.
    pub fn key_stroke(&self) -> i32 {
        (self.key_digit() / 4).max(2)
    }
}
