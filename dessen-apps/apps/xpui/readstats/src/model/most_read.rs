//! "Most read": the books read longest, with their times and shares.

use alloc::string::String;
use alloc::vec::Vec;

use crate::data::log::Stats;
use crate::model::Share;
use crate::support::format::duration;

/// Books "Most read" lists.
const SHOWN: usize = 3;

/// One book on "Most read".
pub struct ReadBook {
    pub title: String,
    /// How long it was read, as "5h 30m".
    pub time: String,
    /// Its time, a share of the most read book's.
    pub share: Share,
}

/// Up to three books, most read first, each a share of the first's time.
pub(crate) fn most_read(stats: &Stats) -> Vec<ReadBook> {
    let mut books = stats.most_read(SHOWN).peekable();
    let longest = books.peek().map_or(0, |book| book.seconds);
    books
        .map(|book| ReadBook {
            title: String::from(book.title()),
            time: duration(book.seconds),
            share: Share::new(book.seconds / 60, longest / 60),
        })
        .collect()
}
