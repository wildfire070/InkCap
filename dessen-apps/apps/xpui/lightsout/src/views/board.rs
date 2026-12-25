//! The board: five rows of five squares, as large as its band allows.

use xpui::prelude::*;
use xpui::{CellGrid, Pen, Rect};

use crate::model::board::{SIDE, SQUARES};
use crate::views::square::Square;

/// The squares in `lights`, the cursor's dot on `cursor`, each cell as large
/// as both the band's width and height allow and only as wide as its cells.
/// A tap on a square sends `tap(index)`.
pub struct LightsBoard<M> {
    lights: [bool; SQUARES],
    cursor: usize,
    tap: fn(usize) -> M,
}

impl<M> LightsBoard<M> {
    /// The board showing `lights`, with the cursor on `cursor`.
    pub fn new(lights: [bool; SQUARES], cursor: usize, tap: fn(usize) -> M) -> Self {
        LightsBoard {
            lights,
            cursor,
            tap,
        }
    }
}

impl<M: 'static> View<M> for LightsBoard<M> {
    fn body(self) -> impl View<M> {
        let (lights, cursor) = (self.lights, self.cursor);
        let paint = move |pen: &Pen, index: usize, cell: Rect| {
            let square = Square {
                lit: lights[index],
                cursor: index == cursor,
            };
            square.paint(pen, cell);
        };
        CellGrid::new(SIDE, SIDE, paint).hug().on_cell_tap(self.tap)
    }
}
