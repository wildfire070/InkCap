use crate::model::board::{Board, CELLS, column, row, square};
use crate::model::game::{CENTRE, Game, PAD_KEYS, Status, pad_digit};
use crate::model::generate;
use crate::model::layout::Layout;

#[test]
fn cells_map_to_their_lanes() {
    assert_eq!((row(0), column(0), square(0)), (0, 0, 0));
    assert_eq!((row(40), column(40), square(40)), (4, 4, 4));
    assert_eq!((row(80), column(80), square(80)), (8, 8, 8));
    assert_eq!((row(26), column(26), square(26)), (2, 8, 2));
    assert_eq!((row(27), column(27), square(27)), (3, 0, 3));
}

/// Every row, column and box holds 1 to 9 once.
fn valid(grid: &[u8; CELLS]) -> bool {
    (0..9).all(|lane| {
        [row as fn(usize) -> usize, column, square]
            .iter()
            .all(|of| {
                let mut seen = 0u16;
                for cell in (0..CELLS).filter(|c| of(*c) == lane) {
                    seen |= 1 << grid[cell];
                }
                seen == 0b11_1111_1110
            })
    })
}

#[test]
fn an_empty_board_has_many_solutions_and_a_full_one_one() {
    let mut board = Board::new([0; CELLS]);
    assert_eq!(board.solutions(2), 2, "counting stops at the limit");
    let solution: [u8; CELLS] =
        core::array::from_fn(|c| ((row(c) * 3 + row(c) / 3 + column(c)) % 9) as u8 + 1);
    assert!(valid(&solution));
    let mut full = Board::new(solution);
    for (cell, &digit) in solution.iter().enumerate() {
        full.set(cell, digit);
    }
    assert_eq!(full.solutions(2), 1);
    assert!(full.solved());
    assert_eq!(full.empty(), 0);
}

#[test]
fn a_contradiction_has_no_solution() {
    // A solved grid with two cells of the top row taken out, and the first
    // one's digit put in the second: the first cell has nothing left to take.
    let solution: [u8; CELLS] =
        core::array::from_fn(|c| ((row(c) * 3 + row(c) / 3 + column(c)) % 9) as u8 + 1);
    let mut board = Board::new(solution);
    for (cell, &digit) in solution.iter().enumerate().skip(2) {
        board.set(cell, digit);
    }
    board.set(1, solution[0]);
    assert_eq!(board.solutions(2), 0);
}

#[test]
fn set_keeps_the_masks_when_a_digit_is_replaced_or_cleared() {
    let mut board = Board::new([0; CELLS]);
    board.set(0, 5);
    board.set(0, 6);
    board.set(1, 5); // legal now that 5 left cell 0
    board.set(0, 0);
    assert_eq!(board.empty(), CELLS - 1);
    assert!(board.solutions(1) >= 1);
}

fn puzzle(seed: u32) -> Board {
    dessen::reset(|w| w.seed = seed);
    generate::puzzle()
}

#[test]
fn every_puzzle_has_exactly_one_solution() {
    for seed in [1, 7, 42, 0xdead_beef, 0x9e37_79b9] {
        let board = puzzle(seed);
        assert!(
            valid(&board.solution),
            "seed {seed}: the solution is a sudoku"
        );
        let clues = (0..CELLS).filter(|c| board.given[*c]).count();
        assert!((17..=40).contains(&clues), "seed {seed}: {clues} clues");
        assert_eq!(board.empty(), CELLS - clues);
        for cell in 0..CELLS {
            assert_eq!(board.given[cell], board.grid[cell] != 0);
            if board.given[cell] {
                assert_eq!(
                    board.grid[cell], board.solution[cell],
                    "seed {seed}: a clue that is not the solution"
                );
            }
        }
        let mut copy = Board::new(board.solution);
        for cell in (0..CELLS).filter(|c| board.given[*c]) {
            copy.set(cell, board.grid[cell]);
        }
        assert_eq!(copy.solutions(2), 1, "seed {seed}: not unique");
        assert!(!board.solved());
    }
}

#[test]
fn the_same_seed_makes_the_same_puzzle() {
    let (a, b) = (puzzle(7), puzzle(7));
    assert_eq!(a.grid, b.grid);
    assert_ne!(puzzle(8).grid, a.grid);
}

#[test]
fn filling_in_the_solution_solves_it() {
    let mut board = puzzle(3);
    let open: Vec<usize> = (0..CELLS).filter(|c| !board.given[*c]).collect();
    for cell in open {
        assert!(!board.solved());
        board.set(cell, board.solution[cell]);
    }
    assert!(board.solved());
    assert_eq!(board.empty(), 0);
}

/// A game on the puzzle seeded with `seed`.
fn game(seed: u32) -> Game {
    Game::new(puzzle(seed))
}

/// The first cell that is not a printed clue.
fn open_cell(game: &Game) -> usize {
    (0..CELLS)
        .find(|cell| !game.clues()[*cell])
        .expect("a puzzle has blanks")
}

/// The first printed clue.
fn clue_cell(game: &Game) -> usize {
    (0..CELLS)
        .find(|cell| game.clues()[*cell])
        .expect("a puzzle has clues")
}

#[test]
fn a_game_starts_on_the_centre_with_its_blanks_left() {
    let game = game(7);
    assert_eq!(game.cursor(), CENTRE);
    assert_eq!(CENTRE, 40);
    let blanks = (0..CELLS).filter(|cell| !game.clues()[*cell]).count();
    assert_eq!(game.status(), Status::Playing { left: blanks });
    // The seeded puzzle the screen tests see: 51 cells left.
    assert_eq!(blanks, 51);
}

#[test]
fn confirm_steps_a_blank_through_the_digits_and_back() {
    let mut game = game(7);
    let cell = open_cell(&game);
    game.select(cell);
    for digit in 1..=9 {
        game.step();
        assert_eq!(game.digits()[cell], digit);
    }
    game.step();
    assert_eq!(game.digits()[cell], 0, "after 9, the cell is empty again");
}

#[test]
fn a_printed_clue_never_changes() {
    let mut game = game(7);
    let cell = clue_cell(&game);
    let digit = game.digits()[cell];
    game.select(cell);
    game.step();
    game.enter(0);
    game.enter(9);
    assert_eq!(game.digits()[cell], digit);
}

#[test]
fn the_pad_enters_its_digit_and_the_last_key_erases() {
    assert_eq!(PAD_KEYS, 10);
    assert_eq!((pad_digit(0), pad_digit(8), pad_digit(9)), (1, 9, 0));
    let mut game = game(7);
    let cell = open_cell(&game);
    game.select(cell);
    game.enter(4);
    assert_eq!(game.digits()[cell], 5);
    game.enter(9);
    assert_eq!(game.digits()[cell], 0);
    game.enter(PAD_KEYS);
    assert_eq!(game.digits()[cell], 0, "no such key: nothing changes");
}

#[test]
fn a_cell_off_the_board_is_not_selected() {
    let mut game = game(7);
    game.select(CELLS);
    assert_eq!(game.cursor(), CENTRE);
}

/// `game` filled with its solution, all but `except`, which takes `digit`.
fn fill(game: &mut Game, solution: &[u8; CELLS], except: Option<(usize, u8)>) {
    let open: Vec<usize> = (0..CELLS).filter(|cell| !game.clues()[*cell]).collect();
    for cell in open {
        game.select(cell);
        let digit = match except {
            Some((wrong, digit)) if wrong == cell => digit,
            _ => solution[cell],
        };
        game.enter(usize::from(digit) - 1);
    }
}

#[test]
fn a_full_board_with_a_mistake_says_so() {
    let board = puzzle(7);
    let solution = board.solution;
    let mut game = Game::new(board);
    let cell = open_cell(&game);
    let wrong = solution[cell] % 9 + 1;
    fill(&mut game, &solution, Some((cell, wrong)));
    assert_eq!(game.status(), Status::Wrong);
    assert!(!game.solved());
}

#[test]
fn a_solved_puzzle_waits_for_the_next_one() {
    let board = puzzle(7);
    let solution = board.solution;
    let mut game = Game::new(board);
    fill(&mut game, &solution, None);
    assert_eq!(game.status(), Status::Solved);
    // Solved, moves and entries do nothing.
    let (cursor, digits) = (game.cursor(), *game.digits());
    game.select(0);
    game.step();
    game.enter(0);
    assert_eq!((game.cursor(), *game.digits()), (cursor, digits));
    // The next puzzle keeps the cursor where it was.
    game.next_puzzle();
    assert!(!game.solved());
    assert_eq!(game.cursor(), cursor);
    assert!(matches!(game.status(), Status::Playing { .. }));
}

#[test]
fn an_unsolved_puzzle_is_kept() {
    let mut game = game(7);
    let digits = *game.digits();
    game.next_puzzle();
    assert_eq!(*game.digits(), digits);
}

#[test]
fn the_layout_is_the_originals() {
    // (width, height) -> (cell, key), as sudoku.c's main works them out.
    let sizes = [
        ((480, 800), (49, 44)),
        ((552, 768), (57, 51)),
        ((800, 480), (36, 32)),
        ((1448, 1072), (95, 85)),
        ((1072, 1448), (115, 103)),
        ((320, 800), (32, 28)),
    ];
    for ((width, height), (cell, key)) in sizes {
        let layout = Layout::for_screen(width, height);
        assert_eq!((layout.cell, layout.key), (cell, key), "{width}x{height}");
        assert_eq!(layout.board(), 9 * cell);
        assert!(
            layout.pad() <= layout.board(),
            "the pad is no wider than the board"
        );
    }
}

#[test]
fn digits_are_sized_from_their_cell() {
    let layout = Layout::for_screen(480, 800);
    assert_eq!(layout.cell_digit(), 14);
    assert_eq!((layout.clue_stroke(), layout.entry_stroke()), (4, 2));
    assert_eq!((layout.key_digit(), layout.key_stroke()), (13, 3));
    // A small cell still draws strokes 2 pixels thick.
    let small = Layout { cell: 10, key: 9 };
    assert_eq!(
        (
            small.clue_stroke(),
            small.entry_stroke(),
            small.key_stroke()
        ),
        (2, 2, 2)
    );
}
