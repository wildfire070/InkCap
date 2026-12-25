//! "Most read": the books read longest, each with a bar for its share.

use xpui::prelude::*;
use xpui::{Font, GroupBox, LabeledContent, ProgressView};

use crate::model::{ReadBook, Share};
use crate::views::styles::{READ_BAR, SECTION};

/// The space between a book's title and its bar, and between books.
const BAR_GAP: i32 = 4;
const ROW_GAP: i32 = 10;
const BAR_HEIGHT: i32 = 6;

/// The books read most, most first, each bar measured against the first.
pub struct MostReadCard<'a> {
    pub books: &'a [ReadBook],
}

impl<M: 'static> View<M> for MostReadCard<'_> {
    fn body(self) -> impl View<M> {
        let rows = self.books.iter().map(|book| BookShare {
            title: &book.title,
            time: &book.time,
            share: book.share,
        });
        GroupBox::new("Most read", VStack::new(ROW_GAP).extend(rows)).box_style(SECTION)
    }
}

/// One book's row: its title, and its time against the trailing edge (a
/// long title gives way to it), then its share of the longest as a bar.
struct BookShare<'a> {
    title: &'a str,
    time: &'a str,
    share: Share,
}

impl<M: 'static> View<M> for BookShare<'_> {
    fn body(self) -> impl View<M> {
        let line = LabeledContent::new(self.title, self.time)
            .value_style(|time| time.font(Font::ui_small()));
        let bar = ProgressView::value(self.share.part(), self.share.whole())
            .label("")
            .height(BAR_HEIGHT)
            .bar_style(READ_BAR);
        vstack![BAR_GAP; line, bar]
    }
}
