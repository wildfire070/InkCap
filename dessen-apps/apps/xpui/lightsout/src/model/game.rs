//! A game in play: the board, the cursor the keys move, the moves made on
//! this level, and the level.

use crate::model::board::{Board, SQUARES};

/// One game, from level 1 on. Once the board is solved it waits for
/// [`Game::next_level`]: presses and cursor moves do nothing until then.
pub struct Game {
    board: Board,
    cursor: usize,
    moves: u32,
    level: u32,
}

impl Game {
    /// Level 1, no moves, the cursor on the top-left square.
    pub fn new() -> Self {
        Game {
            board: Board::level(1),
            cursor: 0,
            moves: 0,
            level: 1,
        }
    }

    /// The board's squares, lit or not, counting along rows from the top left.
    pub fn lights(&self) -> [bool; SQUARES] {
        self.board.lights()
    }

    /// The square the cursor is on.
    pub fn cursor(&self) -> usize {
        self.cursor
    }

    /// The presses made on this level.
    pub fn moves(&self) -> u32 {
        self.moves
    }

    /// The level being played, from 1.
    pub fn level(&self) -> u32 {
        self.level
    }

    /// Whether every square is dark.
    pub fn solved(&self) -> bool {
        self.board.solved()
    }

    /// Puts the cursor on `square`, unless the board is solved or there is
    /// no such square.
    pub fn select(&mut self, square: usize) {
        if !self.solved() && square < SQUARES {
            self.cursor = square;
        }
    }

    /// Flips the square under the cursor and its neighbours, and counts a
    /// move; nothing once the board is solved.
    pub fn press(&mut self) {
        if !self.solved() {
            self.board.press(self.cursor);
            self.moves += 1;
        }
    }

    /// Moves on to the next level, with no moves yet, once the board is
    /// solved; the cursor stays where it is.
    pub fn next_level(&mut self) {
        if self.solved() {
            self.level += 1;
            self.board = Board::level(self.level);
            self.moves = 0;
        }
    }
}
