//! The launcher's one screen: the status line at the top, and the menu in
//! the middle of the screen.

use xpui::prelude::*;
use xpui::{ClockFormat, StatusText};

use crate::board;
use crate::menu::{self, Entry};
use crate::views::{MenuList, StatusLine};

/// What the screen's entries ask for.
#[derive(Clone, Copy)]
pub enum Msg {
    /// Open the entry at this index.
    Open(usize),
}

/// The home screen. What it shows is read once, when the launcher starts:
/// the firmware runs it again each time what it opened exits.
pub struct Home {
    entries: &'static [Entry],
    status: StatusText<'static>,
}

impl Home {
    /// Reads from the board whether there is a book to continue, and the
    /// time and the charge for the status line.
    pub fn new() -> Self {
        Home {
            entries: menu::entries(board::has_book()),
            status: xpui_dessen::status::status(ClockFormat::TwelveHour),
        }
    }
}

impl Screen for Home {
    type Message = Msg;

    fn body(&self) -> impl View<Msg> {
        ZStack::new()
            .push(StatusLine::new(self.status.text()))
            .push(MenuList::new(self.entries, Msg::Open))
    }

    fn update(&mut self, message: Msg) {
        let Msg::Open(index) = message;
        if let Some(entry) = self.entries.get(index) {
            board::open(entry.opens);
        }
    }
}
