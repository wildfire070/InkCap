//! The board: nine rows of nine cells, with their rules and the cursor.

use xpui::prelude::*;
use xpui::{Grid, GridCell};

use crate::model::board::CELLS;
use crate::model::layout::Layout;
use crate::views::board_cell::BoardCell;
use crate::views::styles::{BOX_CELLS, BOX_RULE, CELL_RULE};

/// Cells along a side of the board.
const SIDE: usize = 9;

/// The cells' `digits`, bold where `clues` says, and the cursor's frame on
/// `cursor`, under one-pixel rules between cells and heavier ones round the
/// board and each 3 × 3 box. Its cells are `layout`'s; a tap on one sends
/// `tap(index)`.
pub struct SudokuBoard<'a, M> {
    digits: &'a [u8; CELLS],
    clues: &'a [bool; CELLS],
    cursor: usize,
    layout: Layout,
    tap: fn(usize) -> M,
}

impl<'a, M> SudokuBoard<'a, M> {
    /// The board showing `digits`, with the cursor on `cursor`.
    pub fn new(
        digits: &'a [u8; CELLS],
        clues: &'a [bool; CELLS],
        cursor: usize,
        layout: Layout,
        tap: fn(usize) -> M,
    ) -> Self {
        SudokuBoard {
            digits,
            clues,
            cursor,
            layout,
            tap,
        }
    }
}

impl<M: 'static> View<M> for SudokuBoard<'_, M> {
    fn body(self) -> impl View<M> {
        let (digits, clues, layout) = (self.digits, self.clues, self.layout);
        // The outside rules are drawn round the cells, in room of their own.
        let side = layout.board() + 2 * BOX_RULE;
        // The cursor's frame is the cell's own art, as the original draws
        // it: a selection mark would keep clear of the rules, and crowd the
        // digit in a small cell.
        let cell = move |cell: GridCell| {
            let index = cell.index;
            BoardCell::new(digits[index], clues[index], cell.selected, layout)
        };
        Grid::new(SIDE, CELLS, cell)
            .square()
            .grid_lines(CELL_RULE, BOX_CELLS, BOX_RULE)
            .selection(Some(self.cursor))
            .on_cell_tap(self.tap)
            .frame(NATURAL.width(side).height(side))
    }
}
