//! The screens: the game, under a bar with the shelf, its plants, New and
//! `?`; and the pages pushed over it, How to Play and New's question.
//! All three are one screen type, `Nook`.

use alloc::rc::Rc;
use core::cell::Cell;

use xpui::prelude::*;
use xpui::{BarButton, ButtonStyle, Description, Font, NavigationScreen, dismiss, join, present};
use xpui_dessen::system::dsn_random;

use crate::model::game::Game;
use crate::model::layout::{Shelf, picture_cell, small_rules};
use crate::views::art::marks;
use crate::views::{Bookcase, CompleteLine, HelpPage};

/// What the game's taps and buttons ask for.
#[derive(Clone, Copy)]
pub enum Msg {
    /// A tap on a cubby.
    Tap(usize),
    /// Next Shelf, under a complete shelf.
    NextShelf,
    /// The New button: asks first when there is work to lose.
    AskNew,
    /// New Shelf, on the question.
    NewShelf,
    /// Keep Playing, on the question.
    KeepPlaying,
    /// The `?` button.
    Help,
}

/// A number in `0..count`, from the device's random source.
fn below(count: usize) -> usize {
    ((u64::from(dsn_random()) * count as u64) >> 32) as usize
}

/// The game in play, shared with the question New pushes, which deals the
/// shelf again when the answer is New Shelf.
type Shared = Rc<Cell<Game>>;

/// Book Nook's pages: the shelf, and the two pushed over it. One type for
/// all three, taking one message type, so they share XPUI's code for a
/// screen: one copy of it, where a type each would link three.
pub enum Nook {
    /// The game: the shelf in play.
    Shelf(Shared),
    /// How to play: pictures and the rules.
    HowToPlay,
    /// New's question, before it throws away the plants on the shelf.
    NewShelf(Shared),
}

impl Nook {
    /// Shelf 1, freshly dealt.
    pub fn new() -> Self {
        Nook::Shelf(Rc::new(Cell::new(Game::new(&mut below))))
    }
}

/// What a test build says of the bookcase; nothing in a shipped one.
fn report(game: &Game, title: &str) -> Description {
    #[cfg(feature = "inspect")]
    return crate::inspect::grid(game, title);
    #[cfg(not(feature = "inspect"))]
    {
        let _ = game;
        Description::new("grid", title)
    }
}

impl Screen for Nook {
    type Message = Msg;

    /// A pushed page's title, in the bar by its back arrow; the shelf sets
    /// its own.
    fn title(&self) -> Option<&'static str> {
        match self {
            Nook::Shelf(_) => None,
            Nook::HowToPlay => Some("How to Play"),
            Nook::NewShelf(_) => Some("Start a New Shelf?"),
        }
    }

    fn body(&self) -> impl View<Msg> {
        match self {
            Nook::Shelf(game) => shelf(game.get()),
            Nook::HowToPlay => NavigationScreen::new(how_to_play()),
            Nook::NewShelf(_) => NavigationScreen::new(question()),
        }
    }

    fn update(&mut self, message: Msg) {
        match self {
            Nook::Shelf(shared) => {
                let mut game = shared.get();
                match message {
                    Msg::Tap(cell) => game.tap(cell),
                    Msg::NextShelf => game.next_shelf(&mut below),
                    // Nothing placed is nothing to lose.
                    Msg::AskNew if !game.started() => game.deal_again(&mut below),
                    // Something is: ask first, on a page of its own.
                    Msg::AskNew => {
                        present(Nook::NewShelf(shared.clone()));
                    }
                    // A page of its own on the stack; its arrow, or Back,
                    // pops it.
                    Msg::Help => {
                        present(Nook::HowToPlay);
                    }
                    Msg::NewShelf | Msg::KeepPlaying => {}
                }
                shared.set(game);
            }
            // New Shelf deals the shelf again; either answer goes back to it.
            Nook::NewShelf(shared) => {
                if let Msg::NewShelf = message {
                    let mut game = shared.get();
                    game.deal_again(&mut below);
                    shared.set(game);
                }
                dismiss();
            }
            Nook::HowToPlay => {}
        }
    }
}

/// The shelf and its plants in the bar, with New and `?`; the bookcase;
/// under it what to do, or Next Shelf once the shelf is complete.
fn shelf(game: Game) -> NavigationScreen<'static, Msg> {
    let side = game.side();
    // The room over the line a complete shelf shows, the taller of the two
    // lines: the bookcase stays where it is when the shelf is solved.
    let room = NavigationScreen::content_size_over(CompleteLine::new(Msg::NextShelf));
    let shelf = Shelf::new(room.width, room.height, Font::ui().line_height(), side);
    let title = join!("Shelf ", game.shelf());
    let bookcase = Bookcase::new(game, shelf, Msg::Tap).report(report(&game, &title));
    let toolbar = [
        BarButton::new(marks::plus, "New", Msg::AskNew),
        BarButton::help(Msg::Help),
    ];
    let screen = NavigationScreen::new(bookcase)
        .title(title)
        .detail(join!(game.plants(), " of ", game.books(), " plants"))
        .toolbar(toolbar);
    if game.solved() {
        screen.footer(CompleteLine::new(Msg::NextShelf))
    } else {
        screen.hint(game.hint()).hint_font(Font::ui())
    }
}

/// The help page: the pictures sized to the screen's width, and the rules in
/// the small face where the page is short.
fn how_to_play() -> impl View<Msg> {
    let room = NavigationScreen::<Msg>::content_size();
    let line = Font::ui().line_height();
    let font = if small_rules(room.height, line) {
        Font::ui_small()
    } else {
        Font::ui()
    };
    HelpPage::new(room, picture_cell(room.width, line), font)
}

/// The question's answers: New Shelf, the one next step, and Keep Playing.
fn question() -> impl View<Msg> {
    let new = Button::new("New Shelf", Msg::NewShelf).style(ButtonStyle::Prominent);
    vstack![8; new, Button::new("Keep Playing", Msg::KeepPlaying)]
}
