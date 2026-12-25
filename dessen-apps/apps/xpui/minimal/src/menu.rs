//! What the launcher lists: plain data, no views and no calls to the
//! reader, so the unit tests reach all of it.

use crate::device;

/// What an entry opens.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Open {
    /// A firmware screen, one of `DSN_HOME_*`.
    Builtin(i32),
    /// An installed dessen app, by the path of its `app.bin`.
    App(&'static str),
    /// The most recently read book.
    Book,
}

/// One line of the launcher: its words, and what it opens.
#[derive(Clone, Copy, Debug)]
pub struct Entry {
    pub label: &'static str,
    pub opens: Open,
}

impl Entry {
    const fn new(label: &'static str, opens: Open) -> Self {
        Entry { label, opens }
    }
}

/// The launcher's entries, top to bottom. Edit it to build your own home;
/// Continue Reading stays first, since it is shown only when there is a book.
pub const MENU: [Entry; 5] = [
    Entry::new("Continue Reading", Open::Book),
    Entry::new("Library", Open::Builtin(device::DSN_HOME_LIBRARY)),
    Entry::new("Files", Open::Builtin(device::DSN_HOME_FILES)),
    Entry::new("Dice", Open::App("/plugins/dice/app.bin")),
    Entry::new("Settings", Open::Builtin(device::DSN_HOME_SETTINGS)),
];

/// What the launcher shows: the whole menu when there is a book to continue,
/// the menu without Continue Reading when there is none.
pub fn entries(has_book: bool) -> &'static [Entry] {
    if has_book { &MENU } else { &MENU[1..] }
}

/// The most recent book's path: the first field of the recents list's first
/// record, when it is a path from the root.
pub fn first_book(recents: &[u8]) -> Option<&str> {
    let first = recents
        .split(|byte| *byte == b'\t' || *byte == b'\n')
        .next()?;
    let path = core::str::from_utf8(first).ok()?;
    path.starts_with('/').then_some(path)
}
