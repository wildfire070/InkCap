//! A game in play: the puzzle, the cell the cursor is on, and what Confirm,
//! the number pad and a new puzzle do to them.

use crate::model::board::{Board, CELLS};
use crate::model::generate;

/// The cell the cursor starts on: the centre.
pub const CENTRE: usize = CELLS / 2;
/// Keys on the number pad: 1 to 9, then the one that erases.
pub const PAD_KEYS: usize = 10;

/// What the line under the number pad says.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Status {
    /// Cells are still empty: `left` of them.
    Playing {
        /// The empty cells.
        left: usize,
    },
    /// Every cell is filled, but not with the solution.
    Wrong,
    /// Every cell holds its solution's digit.
    Solved,
}

/// The digit number pad key `key` enters: 1 to 9 for the first nine keys,
/// then 0, which empties the cell.
pub fn pad_digit(key: usize) -> u8 {
    if key < 9 { key as u8 + 1 } else { 0 }
}

/// One puzzle being solved, and the cursor over it. Once solved it waits for
/// [`Game::next_puzzle`]: moves and entries do nothing until then.
pub struct Game {
    board: Board,
    cursor: usize,
}

impl Game {
    /// `board` to solve, the cursor on the centre.
    pub fn new(board: Board) -> Self {
        Game {
            board,
            cursor: CENTRE,
        }
    }

    /// The digit in each cell, 0 for an empty one.
    pub fn digits(&self) -> &[u8; CELLS] {
        &self.board.grid
    }

    /// Whether each cell is a printed clue.
    pub fn clues(&self) -> &[bool; CELLS] {
        &self.board.given
    }

    /// The cell the cursor is on.
    pub fn cursor(&self) -> usize {
        self.cursor
    }

    /// Whether the puzzle is solved.
    pub fn solved(&self) -> bool {
        self.board.solved()
    }

    /// What the line under the pad says now.
    pub fn status(&self) -> Status {
        match self.board.empty() {
            _ if self.board.solved() => Status::Solved,
            0 => Status::Wrong,
            left => Status::Playing { left },
        }
    }

    /// Puts the cursor on `cell`, unless the puzzle is solved or there is no
    /// such cell.
    pub fn select(&mut self, cell: usize) {
        if !self.solved() && cell < CELLS {
            self.cursor = cell;
        }
    }

    /// Confirm: the cell under the cursor takes its next digit, 1 to 9 and
    /// then empty again. A printed clue keeps its digit.
    pub fn step(&mut self) {
        let next = (self.board.grid[self.cursor] + 1) % 10;
        self.put(next);
    }

    /// Number pad key `key`: its digit into the cell under the cursor, or
    /// empties it for the last key. A printed clue keeps its digit.
    pub fn enter(&mut self, key: usize) {
        if key < PAD_KEYS {
            self.put(pad_digit(key));
        }
    }

    /// A new puzzle, once this one is solved; the cursor stays where it is.
    pub fn next_puzzle(&mut self) {
        if self.solved() {
            self.board = generate::puzzle();
        }
    }

    /// `digit` (0 to empty) into the cell under the cursor, unless it is a
    /// printed clue or the puzzle is solved.
    fn put(&mut self, digit: u8) {
        if !self.solved() && !self.board.given[self.cursor] {
            self.board.set(self.cursor, digit);
        }
    }
}
