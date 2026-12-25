//! The page of the shelf on the screen, what is selected, and where a key
//! or a swipe moves to: the C original's paging, as plain data, with the
//! keys reaching the bar as CrossPoint's home does.

use alloc::string::String;
use alloc::vec::Vec;

use crate::layout::NAV_CELLS;
use crate::model::BookRow;

/// The books on the screen: a page of the shelf, at most `per_page` long,
/// and what is selected.
pub struct Shelf {
    /// Where on the shelf the page starts, from 0.
    start: u32,
    /// How many books a full page holds.
    per_page: usize,
    /// The page's rows, top to bottom.
    rows: Vec<BookRow>,
    /// A row or a cell of the bar, on every board: a row while the page
    /// has rows and the keys or a tap have not moved to the bar; a cell,
    /// Files first, while it has none.
    selection: Selection,
    /// "1-5": which books of the shelf the page shows; empty with none.
    range: String,
}

/// What is selected: one at a time, a book or a cell of the bar.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Selection {
    /// Row `index` of the page.
    Row(usize),
    /// Cell `index` of the bar, from 0 (Files) to `NAV_CELLS - 1`
    /// (Settings).
    Cell(usize),
}

/// What a key or a swipe does.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Step {
    /// Nothing: there is nothing that way.
    Stay,
    /// Select row `index` of this page.
    Row(usize),
    /// Select cell `index` of the bar.
    Cell(usize),
    /// Show the page starting at `start`, selecting `pick` on it.
    Turn { start: u32, pick: Pick },
}

/// Which row a page turned to selects.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Pick {
    /// Its first, going forward a row at a time.
    First,
    /// Its last, going back a row at a time, or a page back.
    Last,
}

/// The bar's last cell, Settings.
const LAST_CELL: usize = NAV_CELLS - 1;

impl Shelf {
    /// No books yet, `per_page` to a page: Files is selected.
    pub fn new(per_page: usize) -> Self {
        Shelf {
            start: 0,
            per_page: per_page.max(1),
            rows: Vec::new(),
            selection: Selection::Cell(0),
            range: String::new(),
        }
    }

    /// The page's rows, top to bottom.
    pub fn rows(&self) -> &[BookRow] {
        &self.rows
    }

    /// What is selected.
    pub fn selection(&self) -> Selection {
        self.selection
    }

    /// The selected row; `None` while a cell of the bar is selected or the
    /// page has no rows.
    pub fn selected_row(&self) -> Option<usize> {
        match self.selection {
            Selection::Row(index) if index < self.rows.len() => Some(index),
            _ => None,
        }
    }

    /// The selected cell of the bar; `None` while a row is selected.
    pub fn selected_cell(&self) -> Option<usize> {
        match self.selection {
            Selection::Cell(index) => Some(index),
            Selection::Row(_) => None,
        }
    }

    /// "1-5", or "" with no books.
    pub fn range(&self) -> &str {
        &self.range
    }

    /// How many books a full page holds.
    pub fn per_page(&self) -> usize {
        self.per_page
    }

    /// Where on the shelf row `index` of the page is.
    pub fn index_of(&self, row: usize) -> u32 {
        self.start + row as u32
    }

    /// Whether the page shows no books.
    pub fn is_empty(&self) -> bool {
        self.rows.is_empty()
    }

    /// Shows `rows`, the page from `start`, selecting `pick`; with no rows,
    /// Files.
    pub fn show(&mut self, start: u32, rows: Vec<BookRow>, pick: Pick) {
        self.selection = match (rows.len(), pick) {
            (0, _) => Selection::Cell(0),
            (_, Pick::First) => Selection::Row(0),
            (shown, Pick::Last) => Selection::Row(shown - 1),
        };
        self.start = start;
        self.range = range(start, rows.len());
        self.rows = rows;
    }

    /// Lets the page's rows go, before the next page is read, so the two
    /// never share the heap. The selection and the range stay.
    pub fn clear(&mut self) {
        self.rows = Vec::new();
    }

    /// Selects `target`, when the page has that row or the bar that cell.
    pub fn select(&mut self, target: Selection) {
        let there = match target {
            Selection::Row(index) => index < self.rows.len(),
            Selection::Cell(index) => index < NAV_CELLS,
        };
        if there {
            self.selection = target;
        }
    }

    /// Down: the next row, or the first of the next page from the last;
    /// from the shelf's last book, the bar's first cell; along the bar to
    /// the right; from its last cell, the first book of the first page, or
    /// with no books the first cell again. `has(index)` says whether the
    /// shelf has a book at `index`.
    pub fn next(&self, has: impl Fn(u32) -> bool) -> Step {
        match self.selection {
            Selection::Cell(LAST_CELL) if self.rows.is_empty() => Step::Cell(0),
            Selection::Cell(LAST_CELL) => self.first_book(),
            Selection::Cell(index) => Step::Cell(index + 1),
            Selection::Row(index) if index + 1 < self.rows.len() => Step::Row(index + 1),
            Selection::Row(_) => match self.forward(Pick::First) {
                Step::Turn { start, .. } if !has(start) => Step::Cell(0),
                Step::Stay => Step::Cell(0),
                step => step,
            },
        }
    }

    /// Up: the row before, or the last of the page before from the first;
    /// from the first book of the first page, the bar's last cell; along
    /// the bar to the left; from its first cell, the last book of the
    /// shelf's last page, found a page at a time with `has(index)`, or with
    /// no books the last cell again.
    pub fn previous(&self, has: impl Fn(u32) -> bool) -> Step {
        match self.selection {
            Selection::Cell(0) if self.rows.is_empty() => Step::Cell(LAST_CELL),
            Selection::Cell(0) => self.last_book(has),
            Selection::Cell(index) => Step::Cell(index - 1),
            Selection::Row(index) if index > 0 && index < self.rows.len() => Step::Row(index - 1),
            Selection::Row(_) => match self.back() {
                Step::Stay => Step::Cell(LAST_CELL),
                step => step,
            },
        }
    }

    /// A swipe up: the next page, on its first row. With no books, it
    /// looks again.
    pub fn page_forward(&self) -> Step {
        match self.rows.is_empty() {
            true => self.first_book_turned(),
            false => self.forward(Pick::First),
        }
    }

    /// A swipe down: the page before, on its last row.
    pub fn page_back(&self) -> Step {
        self.back()
    }

    /// The page after this one, when this one is full: a shorter page is
    /// the shelf's last.
    fn forward(&self, pick: Pick) -> Step {
        match !self.rows.is_empty() && self.rows.len() == self.per_page {
            true => Step::Turn {
                start: self.start + self.per_page as u32,
                pick,
            },
            false => Step::Stay,
        }
    }

    /// The page before this one, on its last row.
    fn back(&self) -> Step {
        match self.start.checked_sub(self.per_page as u32) {
            Some(start) => Step::Turn {
                start,
                pick: Pick::Last,
            },
            None => Step::Stay,
        }
    }

    /// The first book of the first page: on this page when it is the first,
    /// else turning to it.
    fn first_book(&self) -> Step {
        match self.start {
            0 => Step::Row(0),
            _ => self.first_book_turned(),
        }
    }

    /// The first page, read again, on its first row.
    fn first_book_turned(&self) -> Step {
        Step::Turn {
            start: 0,
            pick: Pick::First,
        }
    }

    /// The last book of the shelf's last page: the pages after this one are
    /// looked for one at a time, by their first book.
    fn last_book(&self, has: impl Fn(u32) -> bool) -> Step {
        let mut start = self.start;
        if self.rows.len() == self.per_page {
            while has(start + self.per_page as u32) {
                start += self.per_page as u32;
            }
        }
        match start == self.start {
            true => Step::Row(self.rows.len().saturating_sub(1)),
            false => Step::Turn {
                start,
                pick: Pick::Last,
            },
        }
    }
}

/// "6-10" for `shown` books from `start` (0-based), "6" for one, "" for none.
fn range(start: u32, shown: usize) -> String {
    let first = start + 1;
    match shown as u32 {
        0 => String::new(),
        1 => xpui::join!(first),
        shown => xpui::join!(first, "-", start + shown),
    }
}
