//! The status line: the time and the battery, centred at the top.

use xpui::prelude::*;
use xpui::{Alignment2D, Edges, Font};

use crate::views::styles::STATUS_TOP;

/// The line `text` ("4:00 PM  72%") in the small face, centred across the
/// top of the screen; nothing when the board has neither clock nor battery.
pub struct StatusLine<'a> {
    text: &'a str,
}

impl<'a> StatusLine<'a> {
    /// The status line showing `text`.
    pub fn new(text: &'a str) -> Self {
        StatusLine { text }
    }
}

impl<M: 'static> View<M> for StatusLine<'_> {
    fn body(self) -> impl View<M> {
        let top = NATURAL
            .max_width(INFINITY)
            .max_height(INFINITY)
            .alignment(Alignment2D::TOP);
        Text::new(self.text)
            .font(Font::ui_small())
            .padding_edges(Edges::TOP, STATUS_TOP)
            .frame(top)
    }
}
