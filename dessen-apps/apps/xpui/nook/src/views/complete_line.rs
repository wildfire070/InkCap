//! The line under a complete shelf: it says so, and offers the next one.

use xpui::ButtonStyle;
use xpui::prelude::*;

/// "Shelf Complete!" on the left, in bold, and Next Shelf, the screen's one
/// next step, on the right, sending `next`.
pub struct CompleteLine<M> {
    next: M,
}

impl<M> CompleteLine<M> {
    /// The line whose button sends `next`.
    pub fn new(next: M) -> Self {
        CompleteLine { next }
    }
}

impl<M: Clone + 'static> View<M> for CompleteLine<M> {
    fn body(self) -> impl View<M> {
        let next = Button::new("Next Shelf", self.next).style(ButtonStyle::Prominent);
        hstack![0; Text::new("Shelf Complete!").bold(), Spacer::new(), next]
            .align(xpui::Alignment::Center)
    }
}
