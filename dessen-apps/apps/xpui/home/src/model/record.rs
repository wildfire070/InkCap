//! A book's record, as the reader's shelf hands it over:
//! "path\ttitle\tauthor\t...", a line a book.

/// The fields of one record that the launcher uses, borrowed from the bytes
/// the reader wrote.
#[derive(Debug, PartialEq, Eq)]
pub struct Record<'a> {
    /// Where the book is on the card, from the root.
    pub path: &'a str,
    /// Its title.
    pub title: &'a str,
    /// Its author; empty when unknown.
    pub author: &'a str,
}

/// The first record in `bytes`; `None` without a path from the root or
/// without a title field. A field is read up to its first byte that is not
/// UTF-8, so a damaged title stays readable.
pub fn first(bytes: &[u8]) -> Option<Record<'_>> {
    let line = bytes.split(|byte| *byte == b'\n').next()?;
    let mut fields = line.split(|byte| *byte == b'\t').map(text);
    let path = fields.next()?;
    let title = fields.next()?;
    let author = fields.next().unwrap_or_default();
    path.starts_with('/').then_some(Record {
        path,
        title,
        author,
    })
}

/// Line `index` of `list`, a record a line, from 0: empty past its end.
pub fn line(list: &[u8], index: u32) -> &[u8] {
    list.split(|byte| *byte == b'\n')
        .nth(index as usize)
        .unwrap_or_default()
}

/// `field` as text, up to its first byte that is not UTF-8.
fn text(field: &[u8]) -> &str {
    match core::str::from_utf8(field) {
        Ok(text) => text,
        Err(error) => core::str::from_utf8(&field[..error.valid_up_to()]).unwrap_or_default(),
    }
}
