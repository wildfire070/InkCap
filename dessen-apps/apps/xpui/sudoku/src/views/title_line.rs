//! The title over the board.

use xpui::prelude::*;
use xpui::{Alignment2D, Font};

use crate::model::layout::Layout;
use crate::views::styles::TITLE_BAND;

/// "Sudoku" in the small face, at the top of a band as wide as the board
/// that ends where the board's outside rule begins.
pub struct TitleLine {
    layout: Layout,
}

impl TitleLine {
    /// The title over a board of `layout`'s size.
    pub fn new(layout: Layout) -> Self {
        TitleLine { layout }
    }
}

impl<M: 'static> View<M> for TitleLine {
    fn body(self) -> impl View<M> {
        let band = NATURAL
            .width(self.layout.board())
            .height(TITLE_BAND)
            .alignment(Alignment2D::TOP_LEADING);
        Text::new("Sudoku").font(Font::ui_small()).frame(band)
    }
}
