//! What the launcher asks of the reader: whether there is a book to
//! continue, and opening an entry. Calls only, no views, so the unit tests
//! run it against a stand-in for the reader.

use crate::device;
use crate::menu::{self, Open};

/// The room for the recents list, as the C original keeps: a list longer
/// than this is refused by the reader, and then there is no book to continue.
const RECENTS: usize = 1024;

/// Whether there is a book to continue.
pub fn has_book() -> bool {
    with_book(|_| ()).is_some()
}

/// Opens `entry`. Each call ends the app when it succeeds; the firmware runs
/// this launcher again when the screen or app it opened exits.
pub fn open(entry: Open) {
    match entry {
        Open::Builtin(screen) => {
            device::dsn_open_home(screen);
        }
        Open::App(path) => {
            device::dsn_open_app(path.as_bytes());
        }
        Open::Book => {
            with_book(|path| device::dsn_open_book(path.as_bytes()));
        }
    }
}

/// Reads the recents list and hands `use_path` the most recent book's path,
/// if there is one. The list is read again each time rather than kept: the
/// launcher needs it once, and keeping it would hold its room for good.
fn with_book<R>(use_path: impl FnOnce(&str) -> R) -> Option<R> {
    let mut list = [0u8; RECENTS];
    let len = usize::try_from(device::dsn_recents(&mut list))
        .ok()?
        .min(list.len());
    menu::first_book(&list[..len]).map(use_path)
}
