//! The page's rows, one under another.

use xpui::prelude::*;
use xpui::{Edges, Grid};

use crate::layout::GUTTER;
use crate::model::BookRow;
use crate::views::book_row::BookRowView;
use crate::views::styles::BAND_REACH;

/// `rows`, top to bottom, the `selected` one on its band: a grid one column
/// wide.
/// A grid builds a row's views when it draws it and drops them before the
/// next, so the list holds one row's views whatever the page's length, and
/// it takes taps as one region for all the rows: a tap on row `index` sends
/// `tap(index)`.
pub struct BookList<'a, M> {
    rows: &'a [BookRow],
    selected: Option<usize>,
    tap: fn(usize) -> M,
}

impl<'a, M> BookList<'a, M> {
    /// The list of `rows`, with `selected` marked, when a row is.
    pub fn new(rows: &'a [BookRow], selected: Option<usize>, tap: fn(usize) -> M) -> Self {
        BookList {
            rows,
            selected,
            tap,
        }
    }
}

impl<M: Clone + 'static> View<M> for BookList<'_, M> {
    fn body(self) -> impl View<M> {
        let (rows, selected, tap) = (self.rows, self.selected, self.tap);
        Grid::new(1, rows.len(), move |cell| {
            BookRowView::new(&rows[cell.index], selected == Some(cell.index))
        })
        .on_cell_tap(tap)
        .padding_edges(Edges::HORIZONTAL, GUTTER - BAND_REACH)
    }
}
