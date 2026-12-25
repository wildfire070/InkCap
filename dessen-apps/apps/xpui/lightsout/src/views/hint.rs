//! The hint under the board: what to do now.

use xpui::prelude::*;
use xpui::{Alignment2D, Font};

use crate::views::styles::{HINT_BAND, HINT_LINE, HINT_TOP, TEXT_INSET};

/// `lines` in the small face, one under another `HINT_LINE` apart, level
/// with the board's left edge and `HINT_TOP` under its last cell.
pub struct Hint {
    lines: &'static [&'static str],
}

impl Hint {
    /// The hint made of `lines`.
    pub fn new(lines: &'static [&'static str]) -> Self {
        Hint { lines }
    }
}

impl<M: 'static> View<M> for Hint {
    fn body(self) -> impl View<M> {
        let line = NATURAL
            .height(HINT_LINE)
            .alignment(Alignment2D::TOP_LEADING);
        let lines = self
            .lines
            .iter()
            .map(move |words| Text::new(*words).font(Font::ui_small()).frame(line));
        let band = NATURAL
            .height(HINT_BAND)
            .alignment(Alignment2D::TOP_LEADING);
        VStack::new(0)
            .extend(lines)
            .padding(Insets {
                top: HINT_TOP,
                left: TEXT_INSET,
                ..Insets::ZERO
            })
            .frame(band)
    }
}
