//! A game in play: the shelf on the table and its number, what a tap does,
//! and everything the screen shows about it, worked out here so the views
//! only draw it: the tally, each number's state, each cubby, the hint.

use super::board::{self, Board, Content, MAX_SIDE};

/// How a row or column stands against its number.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Lane {
    /// Fewer plants than its number: the plaque is outlined.
    Short,
    /// As many as its number: the plaque is solid.
    Met,
    /// More than its number: the plaque is grey.
    Over,
}

impl Lane {
    /// A lane holding `has` plants, whose number is `wants`.
    fn of(has: u8, wants: u8) -> Lane {
        match has.cmp(&wants) {
            core::cmp::Ordering::Less => Lane::Short,
            core::cmp::Ordering::Equal => Lane::Met,
            core::cmp::Ordering::Greater => Lane::Over,
        }
    }
}

/// One lane's number and how the lane stands against it.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Clue {
    /// The plants the lane must hold.
    pub number: u8,
    /// How it stands.
    pub lane: Lane,
}

/// What one cubby shows.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Cubby {
    /// What it holds.
    pub content: Content,
    /// Picks its books, or which plant it is: the same every time the shelf
    /// is drawn, and different from cubby to cubby and shelf to shelf.
    pub seed: u32,
    /// A plant touching another, which wears a warning badge.
    pub crowded: bool,
}

/// The shelf being played and its number, from 1.
#[derive(Clone, Copy)]
pub struct Game {
    board: Board,
    shelf: u32,
}

/// Shelf `number`, with no plants yet: 6 cubbies square, then 7, then 8
/// from there on. `below(count)` is a random number under `count`.
fn deal(number: u32, below: &mut impl FnMut(usize) -> usize) -> Board {
    let side = (5 + number as usize).min(MAX_SIDE);
    let mut board = board::shelf(side, below);
    board.plants = 0;
    board
}

impl Game {
    /// Shelf 1, dealt with the random numbers `below(count)` gives.
    pub fn new(below: &mut impl FnMut(usize) -> usize) -> Game {
        Game {
            board: deal(1, below),
            shelf: 1,
        }
    }

    /// A game at shelf `shelf` holding `board`, as the tests set one up.
    #[cfg(test)]
    pub fn with(board: Board, shelf: u32) -> Game {
        Game { board, shelf }
    }

    /// The shelf's number.
    pub fn shelf(&self) -> u32 {
        self.shelf
    }

    /// Cubbies along a side.
    pub fn side(&self) -> usize {
        self.board.side
    }

    /// The plants placed so far.
    pub fn plants(&self) -> u32 {
        self.board.plants.count_ones()
    }

    /// The plants the shelf needs: one for each book.
    pub fn books(&self) -> u32 {
        self.board.books.count_ones()
    }

    /// Whether every plant is where the rules want it.
    pub fn solved(&self) -> bool {
        self.board.solved()
    }

    /// Whether the player has put anything down: a plant or a cross.
    pub fn started(&self) -> bool {
        self.board.plants | self.board.marks != 0
    }

    /// A tap on `cell`: a plant, then a cross, then empty again. A complete
    /// shelf stays as it is until the next one.
    pub fn tap(&mut self, cell: usize) {
        if !self.solved() && cell < self.side() * self.side() {
            self.board.tap(cell);
        }
    }

    /// The same shelf number, dealt again.
    pub fn deal_again(&mut self, below: &mut impl FnMut(usize) -> usize) {
        self.board = deal(self.shelf, below);
    }

    /// The next shelf, a size larger up to 8 × 8.
    pub fn next_shelf(&mut self, below: &mut impl FnMut(usize) -> usize) {
        self.shelf += 1;
        self.board = deal(self.shelf, below);
    }

    /// Column `lane`'s number and how the column stands.
    pub fn column(&self, lane: usize) -> Clue {
        let number = self.board.columns[lane];
        let lane = Lane::of(self.board.column_plants(lane), number);
        Clue { number, lane }
    }

    /// Row `lane`'s number and how the row stands.
    pub fn row(&self, lane: usize) -> Clue {
        let number = self.board.rows[lane];
        let lane = Lane::of(self.board.row_plants(lane), number);
        Clue { number, lane }
    }

    /// What cubby `cell` shows.
    pub fn cubby(&self, cell: usize) -> Cubby {
        let books = self.board.books;
        let stir = (cell as u32).wrapping_mul(0x9e37_79b9);
        let seed = (books as u32 ^ (books >> 32) as u32).wrapping_add(stir) | 1;
        let content = self.board.content(cell);
        Cubby {
            content,
            seed,
            crowded: content == Content::Plant && self.board.crowded(cell),
        }
    }

    /// The line under the bookcase: the most useful thing to say about the
    /// shelf as it stands.
    pub fn hint(&self) -> &'static str {
        let board = &self.board;
        let cells = board.side * board.side;
        let touching =
            (0..cells).any(|cell| board.content(cell) == Content::Plant && board.crowded(cell));
        let too_many = (0..board.side)
            .any(|lane| self.row(lane).lane == Lane::Over || self.column(lane).lane == Lane::Over);
        if touching {
            "Plants marked ! are touching."
        } else if too_many {
            "A grey number has too many plants."
        } else if board.plants == 0 {
            "Tap a cubby to place a plant."
        } else if self.plants() >= self.books() {
            "A book has no plant beside it."
        } else {
            "Tap again to cross out, then clear."
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The shelf the screen tests deal first: books down the right and in
    /// the second row, every number given.
    fn shelf() -> Board {
        let books: u64 = [8, 10, 17, 23, 25, 29, 34]
            .iter()
            .fold(0, |mask, cell| mask | 1 << cell);
        Board {
            side: 6,
            books,
            plants: 0,
            marks: 0,
            rows: [0, 3, 0, 2, 0, 2, 0, 0],
            columns: [0, 2, 0, 2, 1, 2, 0, 0],
        }
    }

    /// Its one answer.
    const ANSWER: [usize; 7] = [7, 9, 11, 19, 22, 33, 35];

    /// A game with plants on `cells`.
    fn planted(cells: &[usize]) -> Game {
        let mut game = Game::with(shelf(), 1);
        for &cell in cells {
            game.tap(cell);
        }
        game
    }

    #[test]
    fn the_hint_says_what_matters_most() {
        assert_eq!(planted(&[]).hint(), "Tap a cubby to place a plant.");
        assert_eq!(planted(&[7]).hint(), "Tap again to cross out, then clear.");
        // A plant in row 0, which wants none.
        assert_eq!(planted(&[0]).hint(), "A grey number has too many plants.");
        // Touching outranks too many.
        assert_eq!(planted(&[7, 13]).hint(), "Plants marked ! are touching.");
        // Every number met and nothing touching, but both plants beside
        // the top book: a 3 x 3 shelf with books in the middle of the top
        // and bottom rows.
        let mut board = Board {
            side: 3,
            books: 1 << 1 | 1 << 7,
            plants: 1 << 0 | 1 << 2,
            marks: 0,
            rows: [0; MAX_SIDE],
            columns: [0; MAX_SIDE],
        };
        board.rows[..3].copy_from_slice(&[2, 0, 0]);
        board.columns[..3].copy_from_slice(&[1, 0, 1]);
        let game = Game::with(board, 1);
        assert!(!game.solved());
        assert_eq!(game.hint(), "A book has no plant beside it.");
    }

    #[test]
    fn numbers_show_how_each_lane_stands() {
        let game = planted(&[0]);
        assert_eq!(
            game.column(0),
            Clue {
                number: 0,
                lane: Lane::Over
            }
        );
        assert_eq!(
            game.column(1),
            Clue {
                number: 2,
                lane: Lane::Short
            }
        );
        assert_eq!(
            game.column(2),
            Clue {
                number: 0,
                lane: Lane::Met
            }
        );
        assert_eq!(game.row(0).lane, Lane::Over);
        assert_eq!(game.row(1).lane, Lane::Short);
    }

    #[test]
    fn a_cubby_is_drawn_from_its_content_and_seed() {
        let game = planted(&[7, 14]);
        assert_eq!(game.cubby(8).content, Content::Book);
        assert_eq!(game.cubby(7).content, Content::Plant);
        assert!(game.cubby(7).crowded && game.cubby(14).crowded);
        assert_eq!(game.cubby(0).content, Content::Empty);
        // Seeds are odd, differ by cubby, and stay the same.
        assert_eq!(game.cubby(3).seed % 2, 1);
        assert_ne!(game.cubby(3).seed, game.cubby(4).seed);
        assert_eq!(game.cubby(3), planted(&[7, 14]).cubby(3));
    }

    #[test]
    fn a_solved_shelf_stays_until_the_next() {
        let mut game = planted(&ANSWER);
        assert!(game.solved());
        assert_eq!((game.plants(), game.books()), (7, 7));
        game.tap(7);
        assert!(game.solved(), "a tap on a complete shelf does nothing");
        let mut seed = 7u32;
        let mut below = |count: usize| {
            seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
            ((u64::from(seed) * count as u64) >> 32) as usize
        };
        game.next_shelf(&mut below);
        assert_eq!((game.shelf(), game.side(), game.plants()), (2, 7, 0));
        assert!(!game.started());
        for _ in 0..6 {
            game.next_shelf(&mut below);
        }
        assert_eq!(game.side(), MAX_SIDE, "never past 8 x 8");
    }

    #[test]
    fn a_cross_counts_as_started() {
        let mut game = planted(&[]);
        assert!(!game.started());
        game.tap(0);
        game.tap(0);
        assert_eq!(game.cubby(0).content, Content::Mark);
        assert!(game.started());
        let mut fixed = |_: usize| 0;
        game.deal_again(&mut fixed);
        assert_eq!((game.shelf(), game.plants()), (1, 0));
        assert!(!game.started());
    }

    #[test]
    fn taps_outside_the_shelf_are_ignored() {
        let mut game = planted(&[]);
        game.tap(36);
        game.tap(usize::MAX);
        assert_eq!(game.plants(), 0);
    }
}
