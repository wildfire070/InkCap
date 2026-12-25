//! One cell of the board.

use xpui::prelude::*;
use xpui::{Rectangle, SegmentDigits};

use crate::model::layout::Layout;
use crate::views::styles::CURSOR_FRAME;

/// A cell, as the board's art: `digit` in seven segments in its middle,
/// bold for a printed clue, thin for an entry and nothing for 0, and, under
/// the cursor, a heavy frame just inside its edges. The board's rules are
/// drawn over it.
pub struct BoardCell {
    digit: u8,
    clue: bool,
    cursor: bool,
    layout: Layout,
}

impl BoardCell {
    /// The cell showing `digit`, a printed clue when `clue`, framed when the
    /// `cursor` is on it, at `layout`'s sizes.
    pub fn new(digit: u8, clue: bool, cursor: bool, layout: Layout) -> Self {
        BoardCell {
            digit,
            clue,
            cursor,
            layout,
        }
    }
}

impl<M: 'static> View<M> for BoardCell {
    fn body(self) -> impl View<M> {
        let layout = self.layout;
        let cell = NATURAL.width(layout.cell).height(layout.cell);
        let stroke = match self.clue {
            true => layout.clue_stroke(),
            false => layout.entry_stroke(),
        };
        let frame = Rectangle::new()
            .stroke(CURSOR_FRAME)
            .frame(cell)
            .visible(self.cursor);
        let digit = SegmentDigits::new(u32::from(self.digit))
            .digit_width(layout.cell_digit())
            .thickness(stroke)
            .frame(cell)
            .visible(self.digit != 0);
        zstack![frame, digit]
    }
}
