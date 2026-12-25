//! The app's one screen: the title, the board under it, the number pad under
//! the board and the status line under the pad. The keys move a cursor over
//! the board and Confirm steps the cell under it through 1 to 9 and empty; a
//! tap on a cell puts the cursor there, and a tap on a key fills that cell.
//! Once the puzzle is solved, Confirm or a tap anywhere makes a new one.

use xpui::prelude::*;
use xpui::{Alignment2D, Edges, Key, Point, Renderer, grid};

use crate::model::board::CELLS;
use crate::model::game::Game;
use crate::model::layout::Layout;
use crate::views::styles::{BOX_RULE, PAD_GAP, STATUS_GAP, TITLE_TOP};
use crate::views::{NumberPad, StatusLine, SudokuBoard, TitleLine};

/// Cells along a row of the board, for the keys' steps.
const ROW: usize = 9;

/// What the screen's keys and taps ask for.
#[derive(Clone, Copy)]
pub enum Msg {
    /// A cell was tapped: put the cursor on it.
    Select(usize),
    /// A number pad key was tapped, by its index: 0 to 8 enter 1 to 9, and
    /// 9 empties the cell.
    Enter(usize),
    /// Confirm: the cell under the cursor takes its next digit.
    Step,
    /// Make a new puzzle, once this one is solved.
    NextPuzzle,
}

/// The game being played.
pub struct Sudoku {
    game: Game,
}

impl Sudoku {
    /// The screen playing `game`.
    pub fn new(game: Game) -> Self {
        Sudoku { game }
    }
}

impl Screen for Sudoku {
    type Message = Msg;

    fn body(&self) -> impl View<Msg> {
        let game = &self.game;
        let screen = Renderer::screen_size();
        let layout = Layout::for_screen(screen.width, screen.height);
        // The lines start where the board's cells do, inside its outside
        // rule; the column is as wide as the board, in the middle of the
        // screen. A frame as wide as the screen centres it: a fixed frame,
        // the same as taking all the width offered, for 800 B less code.
        let line = |top: i32| Insets {
            top,
            left: BOX_RULE,
            ..Insets::ZERO
        };
        let column = NATURAL.width(screen.width).alignment(Alignment2D::TOP);
        let board = SudokuBoard::new(
            game.digits(),
            game.clues(),
            game.cursor(),
            layout,
            Msg::Select,
        );
        vstack![0;
            TitleLine::new(layout).padding(line(0)),
            board,
            NumberPad::new(layout, Msg::Enter).padding(line(PAD_GAP - BOX_RULE)),
            StatusLine::new(game.status(), layout).padding(line(STATUS_GAP)),
        ]
        .frame(column)
        .padding_edges(Edges::TOP, TITLE_TOP)
    }

    fn on_key(&self, key: Key) -> Option<Msg> {
        let solved = self.game.solved();
        match key {
            Key::Confirm if solved => Some(Msg::NextPuzzle),
            Key::Confirm => Some(Msg::Step),
            Key::Up | Key::Down | Key::Left | Key::Right if !solved => {
                let cursor = grid::step(self.game.cursor(), CELLS, ROW, key);
                Some(Msg::Select(cursor))
            }
            _ => None,
        }
    }

    fn on_background_tap(&self, _point: Point) -> Option<Msg> {
        self.game.solved().then_some(Msg::NextPuzzle)
    }

    fn update(&mut self, message: Msg) {
        match message {
            // Once solved, a tap on the board or the pad makes a new puzzle,
            // as a tap anywhere does.
            Msg::Select(_) | Msg::Enter(_) if self.game.solved() => self.game.next_puzzle(),
            Msg::Select(cell) => self.game.select(cell),
            Msg::Enter(key) => self.game.enter(key),
            Msg::Step => self.game.step(),
            Msg::NextPuzzle => self.game.next_puzzle(),
        }
    }
}
