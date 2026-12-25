//! The card for the book being read: its cover, title, author and how far
//! it is read. A tap, or Confirm, opens it.

use xpui::prelude::*;
use xpui::{Alignment, Alignment2D, Edges, Font, ProgressView};

use crate::model::CurrentBook;
use crate::views::BookCover;
use crate::views::sizes::{CARD_RADIUS, PAD};
use crate::views::styles::READ_BAR;

/// Between the cover and the words.
const COVER_GAP: i32 = 16;
/// Between the author and the progress bar.
const PROGRESS_GAP: i32 = 8;
/// The progress bar's height, as the original card drew it.
const BAR_HEIGHT: i32 = 10;

/// "Continue reading", with the book's cover on the left. Its cover grows
/// into the height it is offered, up to [`COVER_MAX`](crate::model::COVER_MAX), and the card with
/// it; without a cover the card is as tall as its words.
pub struct BookCard<'a, M> {
    pub book: &'a CurrentBook,
    pub open: M,
}

impl<M: Clone + 'static> View<M> for BookCard<'_, M> {
    fn body(self) -> impl View<M> {
        let book = self.book;
        let small = Font::ui_small();
        let progress = book.percent.map(|percent| {
            ProgressView::percent(percent)
                .bar_style(READ_BAR)
                .height(BAR_HEIGHT)
                .padding_edges(Edges::TOP, PROGRESS_GAP)
        });
        let words = VStack::new(0)
            .push(Text::new("Continue reading").font(small))
            .push(Text::new(book.title.as_str()).bold())
            .push(Text::new(book.author.as_str()).font(small))
            .push(progress);
        let cover = book.cover.map(|shape| BookCover {
            path: &book.path,
            shape,
        });
        HStack::new(COVER_GAP)
            .align(Alignment::Center)
            .push(cover)
            .push(words.flexible())
            .padding(PAD)
            .frame(NATURAL.max_width(INFINITY).alignment(Alignment2D::LEADING))
            .background(Shape::Rounded(CARD_RADIUS), Paint::Stroke(2, Ink::Black))
            .on_tap(self.open)
            .focus_ring()
            .shape(Shape::Rounded(CARD_RADIUS))
    }
}

/// The least height the card needs: its words, with the progress bar, in
/// its padding. A page keeps this much room for it, and the cover grows
/// into whatever is more.
pub fn book_card_least() -> i32 {
    let (small, body) = (Font::ui_small().line_height(), Font::ui().line_height());
    // "Continue reading", the title, the author, then the bar and its figure.
    let progress = PROGRESS_GAP + BAR_HEIGHT.max(small);
    small + body + small + progress + 2 * PAD
}
