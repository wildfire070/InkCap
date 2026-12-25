//! The app's one screen: the status line, the board under it, and the hint
//! under the board. The keys move a cursor over the board and Confirm flips
//! the square under it; a tap flips a square. Once the board is dark, a tap
//! anywhere or Confirm goes on to the next level.

use xpui::prelude::*;
use xpui::{Alignment2D, Edges, Key, Point, grid};

use crate::model::board::{SIDE, SQUARES};
use crate::model::game::Game;
use crate::views::styles::{SIDE_MARGIN, STATUS_TOP};
use crate::views::{Hint, LightsBoard, StatusLine};

/// The hint while the board has lights on.
const PLAYING: &[&str] = &[
    "Turn every square white. Tap one to flip it",
    "and its neighbours. Back quits.",
];
/// The hint once every square is white.
const SOLVED: &[&str] = &["Solved! Tap or Confirm for the next level."];

/// What the screen's keys and taps ask for.
#[derive(Clone, Copy)]
pub enum Msg {
    /// A square was tapped: put the cursor on it and flip it, shown in one
    /// refresh.
    Tapped(usize),
    /// Put the cursor on this square.
    Cursor(usize),
    /// Flip the square under the cursor.
    Press,
    /// Go on to the next level.
    NextLevel,
}

/// The game in play.
pub struct LightsOut {
    game: Game,
}

impl LightsOut {
    /// Level 1, the cursor on the top-left square.
    pub fn new() -> Self {
        LightsOut { game: Game::new() }
    }
}

impl Screen for LightsOut {
    type Message = Msg;

    fn body(&self) -> impl View<Msg> {
        let game = &self.game;
        let hint = if game.solved() { SOLVED } else { PLAYING };
        // The board takes the room the lines leave, less a margin on each
        // side; the column is as wide as the board and its margins, in the
        // middle of the screen.
        let board = LightsBoard::new(game.lights(), game.cursor(), Msg::Tapped)
            .padding_edges(Edges::HORIZONTAL, SIDE_MARGIN)
            .flexible();
        let column = NATURAL
            .max_width(INFINITY)
            .max_height(INFINITY)
            .alignment(Alignment2D::TOP);
        vstack![0;
            StatusLine::new(game.level(), game.moves()),
            board,
            Hint::new(hint),
        ]
        .frame(column)
        .padding_edges(Edges::TOP, STATUS_TOP)
    }

    fn on_key(&self, key: Key) -> Option<Msg> {
        let solved = self.game.solved();
        match key {
            Key::Confirm if solved => Some(Msg::NextLevel),
            Key::Confirm => Some(Msg::Press),
            Key::Up | Key::Down | Key::Left | Key::Right if !solved => {
                let cursor = grid::step(self.game.cursor(), SQUARES, SIDE, key);
                Some(Msg::Cursor(cursor))
            }
            _ => None,
        }
    }

    fn on_background_tap(&self, _point: Point) -> Option<Msg> {
        self.game.solved().then_some(Msg::NextLevel)
    }

    fn update(&mut self, message: Msg) {
        match message {
            // Once solved, a tap on the board goes on, as a tap anywhere does.
            Msg::Tapped(_) if self.game.solved() => self.game.next_level(),
            Msg::Tapped(square) => {
                self.game.select(square);
                self.game.press();
            }
            Msg::Cursor(square) => self.game.select(square),
            Msg::Press => self.game.press(),
            Msg::NextLevel => self.game.next_level(),
        }
    }
}
