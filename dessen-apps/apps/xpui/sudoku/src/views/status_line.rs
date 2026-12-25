//! The status line under the number pad.

use xpui::prelude::*;
use xpui::{Alignment2D, Font, join};

use crate::model::game::Status;
use crate::model::layout::Layout;

/// What the game's `status` is, in the small face, and what to do next: the
/// cells left, a full board with a mistake in it, or the puzzle solved. As
/// wide as the board, so a long line never moves the column.
pub struct StatusLine {
    status: Status,
    layout: Layout,
}

impl StatusLine {
    /// The line for `status`, under a board of `layout`'s size.
    pub fn new(status: Status, layout: Layout) -> Self {
        StatusLine { status, layout }
    }
}

impl<M: 'static> View<M> for StatusLine {
    fn body(self) -> impl View<M> {
        let line = match self.status {
            Status::Playing { left } => {
                Text::new(join!(left, " cells left. Tap a cell, then a number."))
            }
            Status::Wrong => Text::new("Full, but something is wrong."),
            Status::Solved => Text::new("Solved! Tap or Confirm for a new puzzle."),
        };
        let width = NATURAL
            .width(self.layout.board())
            .alignment(Alignment2D::LEADING);
        line.font(Font::ui_small()).frame(width)
    }
}
