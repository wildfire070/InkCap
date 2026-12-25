//! The number pad under the board.

use xpui::prelude::*;
use xpui::{Grid, GridCell};

use crate::model::game::{PAD_KEYS, pad_digit};
use crate::model::layout::Layout;
use crate::views::pad_key::PadKey;

/// Ten keys in a row, 1 to 9 and the cross that erases, at `layout`'s key
/// size, together as wide as nine cells. A tap on a key sends `tap(index)`.
pub struct NumberPad<M> {
    layout: Layout,
    tap: fn(usize) -> M,
}

impl<M> NumberPad<M> {
    /// The pad at `layout`'s sizes.
    pub fn new(layout: Layout, tap: fn(usize) -> M) -> Self {
        NumberPad { layout, tap }
    }
}

impl<M: 'static> View<M> for NumberPad<M> {
    fn body(self) -> impl View<M> {
        let layout = self.layout;
        let key = move |cell: GridCell| PadKey::new(pad_digit(cell.index), layout);
        Grid::new(PAD_KEYS, PAD_KEYS, key)
            .square()
            .on_cell_tap(self.tap)
            .frame(NATURAL.width(layout.pad()).height(layout.key))
    }
}
