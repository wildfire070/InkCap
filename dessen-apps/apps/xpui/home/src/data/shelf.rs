//! The shelf, as the reader keeps it: recently opened books, then recently
//! added ones. Read a book at a time, each with its cover.

use alloc::string::String;
use xpui::Font;
use xpui::host::text_layout;
use xpui_dessen::library;
use xpui_dessen::system::{self as device, DSN_SHELF_RECORD_MAX};

use crate::layout::{COVER_BYTES, COVER_HEIGHT};
use crate::model::{BookRow, record};

/// The most one book's record takes.
const RECORD: usize = DSN_SHELF_RECORD_MAX as usize;

/// The row of the book at `index` on the shelf, with its cover; `None` when
/// the shelf ends before it. Its title and author are kept only as far as a
/// row `room` pixels wide can show them, and its path not at all: [`open`]
/// reads it again.
///
/// The record is read onto the stack, one book a request, so the heap only
/// ever holds what the rows show.
#[inline(never)]
pub fn row(index: u32, room: i32) -> Option<BookRow> {
    let mut bytes = [0u8; RECORD];
    let book = record::first(read(index, &mut bytes))?;
    // The firmware decodes a cover slowly the first time, and keeps it
    // after: each page reads its own before it is drawn.
    let cover = library::cover(book.path, COVER_HEIGHT, COVER_BYTES);
    let progress = device::dsn_book_progress(book.path.as_bytes());
    let title = shown(book.title, Font::ui().bold(), room);
    let author = shown(book.author, Font::ui_small(), room);
    Some(BookRow::new(title, author, progress, cover))
}

/// Whether the shelf has a book at `index`: its record alone is read, onto
/// the stack.
#[inline(never)]
pub fn has(index: u32) -> bool {
    let mut bytes = [0u8; RECORD];
    record::first(read(index, &mut bytes)).is_some()
}

/// Opens the book at `index` on the shelf. It ends the app when it
/// succeeds; the firmware runs this launcher again when the book is closed.
#[inline(never)]
pub fn open(index: u32) {
    let mut bytes = [0u8; RECORD];
    if let Some(book) = record::first(read(index, &mut bytes)) {
        device::dsn_open_book(book.path.as_bytes());
    }
}

/// Opens the reader's file browser, ending the app.
pub fn browse() {
    device::dsn_open_browser();
}

/// Opens the reader's own screen `destination`, a `DSN_HOME_*`, ending the
/// app.
pub fn open_home(destination: i32) {
    device::dsn_open_home(destination);
}

/// The record of the book at `index`, read into `bytes`: empty when there
/// is none. A firmware without the shelf answers its recents list instead,
/// as many books of it as `bytes` holds, as the original does.
fn read(index: u32, bytes: &mut [u8]) -> &[u8] {
    let len = device::dsn_recent_shelf(index, 1, bytes);
    if len >= 0 {
        return &bytes[..fitted(len, bytes.len())];
    }
    let len = fitted(device::dsn_recents(bytes), bytes.len());
    record::line(&bytes[..len], index)
}

/// What a call answered, `len`, as a length within `room`: 0 for an error.
fn fitted(len: i32, room: usize) -> usize {
    usize::try_from(len).unwrap_or(0).min(room)
}

/// `text` as far as a line `room` pixels wide in `font` shows it, and one
/// character more, so the row still cuts it with "…" where it would.
fn shown(text: &str, font: Font, room: i32) -> String {
    let (fits, _) = text_layout::fit(text, font, room);
    let end = text
        .char_indices()
        .map(|(at, _)| at)
        .find(|at| *at > fits)
        .unwrap_or(text.len());
    String::from(text.get(..end).unwrap_or(text))
}
