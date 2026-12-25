//! One entry of the menu, and how it looks plain and selected.

use xpui::prelude::*;
use xpui::{Alignment2D, Edges, Font};

use crate::views::styles::{ENTRY_HEIGHT, EntryLook, MARK_GAP, MARK_WIDTH, PLAIN, SELECTED};

/// One entry: its words centred in a band as wide as the screen and
/// `ENTRY_HEIGHT` tall. A tap or Confirm sends `open`; while it holds the
/// focus it is drawn selected.
pub struct MenuEntry<M> {
    label: &'static str,
    open: M,
}

impl<M> MenuEntry<M> {
    /// The entry `label`, sending `open`.
    pub fn new(label: &'static str, open: M) -> Self {
        MenuEntry { label, open }
    }
}

impl<M: Clone + 'static> View<M> for MenuEntry<M> {
    fn body(self) -> impl View<M> {
        let band = NATURAL
            .max_width(INFINITY)
            .height(ENTRY_HEIGHT)
            .alignment(Alignment2D::TOP);
        EntryWords::new(self.label, PLAIN)
            .frame(band)
            .on_tap(self.open)
            .when_focused(EntryWords::new(self.label, SELECTED).frame(band))
    }
}

/// An entry's words in the title face, underlined as wide as they are, with
/// the look's mark laid over a slot on their left. The same room stays free
/// on their right, so the words are centred whatever the mark.
struct EntryWords {
    label: &'static str,
    look: EntryLook,
}

impl EntryWords {
    fn new(label: &'static str, look: EntryLook) -> Self {
        EntryWords { label, look }
    }
}

impl<M: 'static> View<M> for EntryWords {
    fn body(self) -> impl View<M> {
        let mark = Text::new(self.look.mark)
            .font(Font::title())
            .frame(NATURAL.width(MARK_WIDTH));
        Text::new(self.label)
            .font(Font::title().with_style(self.look.style))
            .padding_edges(Edges::BOTTOM, self.look.below)
            .border_edges(Edges::BOTTOM, self.look.underline)
            .frame(NATURAL.min_width(0))
            .padding_edges(Edges::HORIZONTAL, MARK_WIDTH + MARK_GAP)
            .overlay(mark)
            .align(Alignment2D::TOP_LEADING)
    }
}
