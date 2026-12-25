//! The screen: the heading, the page of books and the bar of the reader's
//! screens, and what each key, swipe and tap does.

use alloc::vec::Vec;
use xpui::prelude::*;
use xpui::{Alignment2D, Key, SwipeDir};

use crate::data::shelf;
use crate::model::{Pick, Selection, Shelf, Step};
use crate::views::{BookList, EmptyShelf, Heading, NAV, NavBar};

/// What the screen's input asks for.
#[derive(Clone, Copy)]
pub enum Msg {
    /// A tap on a row or a cell of the bar: select it, then open it.
    Tap(Selection),
    /// Open what is selected: its book, or the cell's screen.
    Confirm,
    /// Move the selection, or turn the page: a key or a swipe.
    Move(Step),
    /// Back: open the file browser.
    Browse,
}

/// The launcher's one screen: a page of the shelf, read when the launcher
/// starts and again as the pages turn.
pub struct Recents {
    shelf: Shelf,
    /// How wide a row's words can be, at most: what of a title is kept.
    room: i32,
    /// A tapped row or cell, shown selected, opens on the next frame.
    opening: bool,
}

impl Recents {
    /// The first page of the shelf, `per_page` books to a page, on a screen
    /// whose rows' words are at most `room` pixels wide.
    pub fn new(per_page: usize, room: i32) -> Self {
        let mut recents = Recents {
            shelf: Shelf::new(per_page),
            room,
            opening: false,
        };
        recents.turn(0, Pick::First);
        recents
    }

    /// Shows the page from `start`, selecting `pick`; nothing changes when
    /// the shelf has no book there. The page on the screen goes before the
    /// new one is read, so two pages never share the heap.
    fn turn(&mut self, start: u32, pick: Pick) {
        if !shelf::has(start) {
            return;
        }
        self.shelf.clear();
        let per_page = self.shelf.per_page();
        let mut rows = Vec::with_capacity(per_page);
        while rows.len() < per_page {
            match shelf::row(start + rows.len() as u32, self.room) {
                Some(row) => rows.push(row),
                None => break,
            }
        }
        self.shelf.show(start, rows, pick);
    }

    /// Takes `step`: a selection, or a page turned.
    fn step(&mut self, step: Step) {
        match step {
            Step::Stay => {}
            Step::Row(index) => self.shelf.select(Selection::Row(index)),
            Step::Cell(index) => self.shelf.select(Selection::Cell(index)),
            Step::Turn { start, pick } => self.turn(start, pick),
        }
    }

    /// Opens what is selected: the book, or the cell's screen.
    fn open(&mut self) {
        self.opening = false;
        match self.shelf.selection() {
            Selection::Cell(index) => shelf::open_home(NAV[index].screen),
            Selection::Row(row) => shelf::open(self.shelf.index_of(row)),
        }
    }
}

impl Screen for Recents {
    type Message = Msg;

    fn body(&self) -> impl View<Msg> {
        let shelf = &self.shelf;
        let books = BookList::new(shelf.rows(), shelf.selected_row(), |index| {
            Msg::Tap(Selection::Row(index))
        })
        .frame(
            NATURAL
                .max_width(INFINITY)
                .max_height(INFINITY)
                .alignment(Alignment2D::TOP),
        );
        let empty = shelf.is_empty().then_some(EmptyShelf);
        VStack::new(0)
            .push(Heading::new(shelf.range()))
            .push(books)
            .push(NavBar::new(shelf.selected_cell(), |index| {
                Msg::Tap(Selection::Cell(index))
            }))
            .overlay(empty)
    }

    /// Back opens the file browser. Down and Up move the selection a row,
    /// turning the page past either end, and past the shelf's two ends
    /// along the bar; Right and Left do the same, as on CrossPoint's own
    /// home. Confirm opens what is selected. With no books, the four move
    /// along the bar alone, wrapping at its ends.
    fn on_key(&self, key: Key) -> Option<Msg> {
        Some(match key {
            Key::Back => Msg::Browse,
            Key::Down | Key::Right | Key::PageForward => Msg::Move(self.shelf.next(shelf::has)),
            Key::Up | Key::Left | Key::PageBack => Msg::Move(self.shelf.previous(shelf::has)),
            Key::Confirm => Msg::Confirm,
            _ => return None,
        })
    }

    /// A swipe up turns to the next page, and down to the one before; with
    /// no books, a swipe up looks again.
    fn on_swipe(&self, direction: SwipeDir) -> Option<Msg> {
        match direction {
            SwipeDir::Up => Some(Msg::Move(self.shelf.page_forward())),
            SwipeDir::Down => Some(Msg::Move(self.shelf.page_back())),
            _ => None,
        }
    }

    /// A tapped row or cell opens once it has been shown selected.
    fn tick(&self) -> Option<Msg> {
        self.opening.then_some(Msg::Confirm)
    }

    fn update(&mut self, message: Msg) {
        match message {
            Msg::Tap(target) if target == self.shelf.selection() => self.open(),
            Msg::Tap(target) => {
                self.shelf.select(target);
                self.opening = true;
            }
            Msg::Confirm => self.open(),
            Msg::Move(step) => self.step(step),
            Msg::Browse => shelf::browse(),
        }
    }
}
