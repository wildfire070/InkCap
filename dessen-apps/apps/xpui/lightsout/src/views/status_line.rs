//! The status line over the board: the game's name, the level and the moves.

use xpui::prelude::*;
use xpui::{Alignment2D, Edges, Font, join};

use crate::views::styles::{STATUS_BAND, TEXT_INSET};

/// "Lights Out   Level 1   Moves 0" in the small face, level with the
/// board's left edge, in a band that ends where the board's cells begin.
pub struct StatusLine {
    level: u32,
    moves: u32,
}

impl StatusLine {
    /// The line for `level`, with `moves` made on it.
    pub fn new(level: u32, moves: u32) -> Self {
        StatusLine { level, moves }
    }
}

impl<M: 'static> View<M> for StatusLine {
    fn body(self) -> impl View<M> {
        let line = join!("Lights Out   Level ", self.level, "   Moves ", self.moves);
        let band = NATURAL
            .height(STATUS_BAND)
            .alignment(Alignment2D::TOP_LEADING);
        Text::new(line)
            .font(Font::ui_small())
            .padding_edges(Edges::LEADING, TEXT_INSET)
            .frame(band)
    }
}
