//! The first page while there is nothing to count: what to do, and the
//! offer to bring the history from CrossPoint Sync.

use xpui::prelude::*;
use xpui::{Alignment, Edges, Font, TextAlignment};

use crate::views::sizes::GAP;

/// `message`, then, when `import` is given, the import button with `note`,
/// what the last attempt had to say, under it; centred.
pub struct EmptyStats<'a, M> {
    pub message: &'static str,
    pub import: Option<M>,
    pub note: &'a str,
}

impl<M: Clone + 'static> View<M> for EmptyStats<'_, M> {
    fn body(self) -> impl View<M> {
        let offer = self.import.map(|import| {
            let button = Button::new("Import from CrossPoint Sync", import).default_focus();
            let note = Text::new(self.note)
                .font(Font::ui_small())
                .line_limit(3)
                .multiline_alignment(TextAlignment::Center);
            vstack![GAP; button, note].align(Alignment::Center)
        });
        VStack::new(2 * GAP)
            .align(Alignment::Center)
            .push(
                Text::new(self.message)
                    .line_limit(3)
                    .multiline_alignment(TextAlignment::Center),
            )
            .push(offer)
            .padding_edges(Edges::TOP, GAP)
    }
}
