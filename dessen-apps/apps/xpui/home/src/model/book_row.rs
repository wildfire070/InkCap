//! One book, as its row shows it.

use alloc::string::String;
use xpui::Image;

/// What a row says where the bar would be for a book never opened.
pub const NOT_STARTED: &str = "Not started";

/// A book's row, ready to draw: its words, how far it is read, and its
/// cover.
pub struct BookRow {
    /// The title, in full: the row cuts it to the room it has.
    pub title: String,
    /// The author; empty when unknown.
    pub author: String,
    /// The bar and its figure, or [`NOT_STARTED`].
    pub progress: Progress,
    /// The cover, `COVER_HEIGHT` tall; `None` where the reader has none.
    pub cover: Option<Image>,
}

/// How far a book is read, as its row shows it.
#[derive(Debug, PartialEq, Eq)]
pub enum Progress {
    /// Never opened (the reader has no progress for it): the row says
    /// [`NOT_STARTED`] in place of the bar.
    NotStarted,
    /// Opened, at 0% too: `share` of the bar filled, 0 to 100, and `figure`
    /// ("37%") beside it.
    Read { share: u32, figure: String },
}

impl BookRow {
    /// The row of a book called `title` by `author`, with its `cover`.
    /// `progress` is the reader's: 0 to 100 for a book opened, anything else
    /// (-1) for one never opened.
    pub fn new(title: String, author: String, progress: i32, cover: Option<Image>) -> Self {
        let progress = match u32::try_from(progress) {
            Ok(share) if share <= 100 => Progress::Read {
                share,
                figure: xpui::join!(share, "%"),
            },
            _ => Progress::NotStarted,
        };
        BookRow {
            title,
            author,
            progress,
            cover,
        }
    }
}
