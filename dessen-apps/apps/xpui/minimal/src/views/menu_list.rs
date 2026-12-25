//! The entries, one under another, centred on the screen.

use xpui::prelude::*;

use crate::menu::Entry;
use crate::views::entry::MenuEntry;

/// `entries` in a column centred on the whole screen, each sending
/// `open(index)` when tapped or confirmed.
pub struct MenuList<'a, M> {
    entries: &'a [Entry],
    open: fn(usize) -> M,
}

impl<'a, M> MenuList<'a, M> {
    /// The list of `entries`, opened by `open`.
    pub fn new(entries: &'a [Entry], open: fn(usize) -> M) -> Self {
        MenuList { entries, open }
    }
}

impl<M: Clone + 'static> View<M> for MenuList<'_, M> {
    fn body(self) -> impl View<M> {
        let open = self.open;
        let rows = self
            .entries
            .iter()
            .enumerate()
            .map(move |(index, entry)| MenuEntry::new(entry.label, open(index)));
        // As tall as its entries, in the middle of the screen.
        VStack::new(0)
            .extend(rows)
            .frame(NATURAL.max_width(INFINITY).max_height(INFINITY))
    }
}
