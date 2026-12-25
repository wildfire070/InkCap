//! One book's row: its cover, then its title, author and progress.

use xpui::prelude::*;
use xpui::{Alignment, Alignment2D, Edges, Font, ProgressView};

use crate::layout::{COVER_HEIGHT, ROW_HEIGHT};
use crate::model::{BookRow, NOT_STARTED, Progress};
use crate::views::styles::{
    AUTHOR_GAP, BAND_INSET, BAND_REACH, BAR_GAP, COVER_GAP, PERCENT_GAP, PERCENT_WIDTH, READ_BAR,
    READ_BAR_HEIGHT, READ_BAR_SELECTED, SELECTED_ROW,
};

/// `book`'s row, as wide as the list and `ROW_HEIGHT` tall, on a light grey
/// band when `selected`. The list takes its taps.
pub struct BookRowView<'a> {
    book: &'a BookRow,
    selected: bool,
}

impl<'a> BookRowView<'a> {
    /// The row of `book`.
    pub fn new(book: &'a BookRow, selected: bool) -> Self {
        BookRowView { book, selected }
    }
}

impl<M: 'static> View<M> for BookRowView<'_> {
    fn body(self) -> impl View<M> {
        let cover = self.book.cover.clone().map(|cover| cover.border(1));
        let words = BookWords::new(self.book, self.selected)
            .frame(NATURAL.min_width(0).max_width(INFINITY));
        HStack::new(COVER_GAP)
            .align(Alignment::Center)
            .push(cover)
            .push(words)
            .frame(
                NATURAL
                    .max_width(INFINITY)
                    .height(COVER_HEIGHT)
                    .alignment(Alignment2D::LEADING),
            )
            .padding(Insets {
                top: (ROW_HEIGHT - COVER_HEIGHT) / 2 - BAND_INSET,
                right: BAND_REACH,
                bottom: (ROW_HEIGHT - COVER_HEIGHT) / 2 - BAND_INSET,
                left: BAND_REACH,
            })
            .selected_in(self.selected, SELECTED_ROW)
            .margin_edges(Edges::VERTICAL, BAND_INSET)
    }
}

/// The title in bold, the author small under it, and how far the book is
/// read (its bar and figure, or [`NOT_STARTED`]), as one block.
struct BookWords<'a> {
    book: &'a BookRow,
    selected: bool,
}

impl<'a> BookWords<'a> {
    fn new(book: &'a BookRow, selected: bool) -> Self {
        BookWords { book, selected }
    }
}

impl<M: 'static> View<M> for BookWords<'_> {
    fn body(self) -> impl View<M> {
        let style = match self.selected {
            true => READ_BAR_SELECTED,
            false => READ_BAR,
        };
        // A book opened has its bar, and its figure in a column of its own;
        // one never opened says so in the bar's place.
        let (bar, words, room) = match &self.book.progress {
            Progress::Read { share, figure } => {
                let bar = ProgressView::percent(*share)
                    .label("")
                    .height(READ_BAR_HEIGHT)
                    .bar_style(style)
                    .frame(NATURAL.min_width(0).max_width(INFINITY));
                let column = NATURAL.min_width(PERCENT_WIDTH).max_width(PERCENT_WIDTH);
                (Some(bar), figure.as_str(), column)
            }
            Progress::NotStarted => (None, NOT_STARTED, NATURAL.min_width(0)),
        };
        let words = Text::new(words)
            .font(Font::ui_small())
            .frame(room.alignment(Alignment2D::LEADING));
        // The words are centred on the bar, and the line is as tall as the
        // bar: the gaps above it are the original's.
        let progress = HStack::new(PERCENT_GAP)
            .align(Alignment::Center)
            .push(bar)
            .push(words)
            .frame(
                NATURAL
                    .max_width(INFINITY)
                    .height(READ_BAR_HEIGHT)
                    .alignment(Alignment2D::LEADING),
            );
        VStack::new(0)
            .push(Text::new(self.book.title.as_str()).bold())
            .push(
                Text::new(self.book.author.as_str())
                    .font(Font::ui_small())
                    .padding_edges(Edges::TOP, AUTHOR_GAP),
            )
            .push(progress.padding_edges(Edges::TOP, BAR_GAP))
    }
}
