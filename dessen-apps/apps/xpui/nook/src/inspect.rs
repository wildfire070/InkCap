//! What nook reports of its bookcase to the screen tests, `dsn test` (the
//! `inspect` feature): one grid whose properties are its cubbies, its
//! numbers and whether it is solved, read by the scenarios' checks. Test
//! builds only.

use alloc::string::String;

use xpui::{Description, join};

use crate::model::board::Content;
use crate::model::game::{Clue, Game, Lane};

/// The cubbies, a row at a time from the top, rows apart by `/`: `.` empty,
/// `B` a book, `P` a plant, `!` a plant touching another, `x` crossed out.
fn cells(game: &Game) -> String {
    let side = game.side();
    let mut out = String::new();
    for cell in 0..side * side {
        if cell > 0 && cell % side == 0 {
            out.push('/');
        }
        let cubby = game.cubby(cell);
        out.push(match cubby.content {
            Content::Empty => '.',
            Content::Book => 'B',
            Content::Plant if cubby.crowded => '!',
            Content::Plant => 'P',
            Content::Mark => 'x',
        });
    }
    out
}

/// The numbers along one side, `clue(lane)` for each of `side` lanes, in
/// order, and how each lane stands against its number: "2,0,1" and
/// "short,met,over".
fn lanes(side: usize, clue: impl Fn(usize) -> Clue) -> (String, String) {
    let (mut numbers, mut states) = (String::new(), String::new());
    for lane in 0..side {
        let clue = clue(lane);
        if lane > 0 {
            numbers.push(',');
            states.push(',');
        }
        numbers.push_str(&join!(u32::from(clue.number)));
        states.push_str(match clue.lane {
            Lane::Short => "short",
            Lane::Met => "met",
            Lane::Over => "over",
        });
    }
    (numbers, states)
}

/// The bookcase as a grid labelled `title`, with its plants, books, cubbies
/// and numbers.
pub fn grid(game: &Game, title: &str) -> Description {
    let (column_numbers, column_states) = lanes(game.side(), |lane| game.column(lane));
    let (row_numbers, row_states) = lanes(game.side(), |lane| game.row(lane));
    Description::new("grid", title)
        .state("plants", &join!(game.plants()))
        .state("books", &join!(game.books()))
        .state("solved", if game.solved() { "yes" } else { "no" })
        .state("cells", &cells(game))
        .state("columns", &column_numbers)
        .state("column-states", &column_states)
        .state("rows", &row_numbers)
        .state("row-states", &row_states)
        .whole()
}
