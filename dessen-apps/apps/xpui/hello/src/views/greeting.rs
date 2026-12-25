//! The lines of text, one under another, from the top-left of the screen.

use xpui::prelude::*;
use xpui::{Alignment2D, Font};

use crate::views::styles::{LEFT, LINE_PITCH, TOP};

/// `lines` in the small face, `LINE_PITCH` apart, `LEFT` from the left and
/// `TOP` from the top of the screen. Each is one line, cut at the right
/// edge of the screen.
pub struct Greeting<'a> {
    lines: &'a [&'a str],
}

impl<'a> Greeting<'a> {
    /// The greeting showing `lines`.
    pub fn new(lines: &'a [&'a str]) -> Self {
        Greeting { lines }
    }
}

impl<M: 'static> View<M> for Greeting<'_> {
    fn body(self) -> impl View<M> {
        // A line's room: the pitch, or more where the font's line is taller.
        let row = NATURAL
            .min_height(LINE_PITCH)
            .alignment(Alignment2D::TOP_LEADING);
        let whole_screen = NATURAL
            .max_width(INFINITY)
            .max_height(INFINITY)
            .alignment(Alignment2D::TOP_LEADING);
        let rows = self
            .lines
            .iter()
            .map(move |line| Text::new(*line).font(Font::ui_small()).frame(row));
        VStack::new(0)
            .extend(rows)
            .padding(Insets {
                top: TOP,
                left: LEFT,
                ..Insets::ZERO
            })
            .frame(whole_screen)
    }
}
