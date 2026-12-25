//! The seven dice to pick from, in rows.

use xpui::prelude::*;
use xpui::{Edges, Grid};

use crate::model::dice::DICE;
use crate::views::DieCell;
use crate::views::styles::{MARGIN, ROW_GAP};

/// The dice, `columns` to a row across the screen's width less its margins,
/// the `selected` one outlined heavier. A tap on a die sends `pick` with its
/// index.
pub struct DiceGrid<M> {
    columns: usize,
    selected: usize,
    pick: fn(usize) -> M,
}

impl<M> DiceGrid<M> {
    /// The dice in rows of `columns`, die `selected` picked; a tap sends
    /// `pick(index)`.
    pub fn new(columns: usize, selected: usize, pick: fn(usize) -> M) -> Self {
        DiceGrid {
            columns,
            selected,
            pick,
        }
    }
}

impl<M: 'static> View<M> for DiceGrid<M> {
    fn body(self) -> impl View<M> {
        // Cells as wide as the columns, touching; each as tall as its die
        // and name, with a gap between the rows.
        Grid::new(self.columns, DICE, |cell| {
            DieCell::new(cell.index, cell.selected)
        })
        .spacing(0, ROW_GAP)
        .selection(Some(self.selected))
        .on_cell_tap(self.pick)
        .padding_edges(Edges::HORIZONTAL, MARGIN)
    }
}
