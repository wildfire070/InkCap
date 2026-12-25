//! A row of the help page's pictures: a mark, then pieces of shelf two
//! cubbies high, side by side. The row is one picture, drawn on one canvas.

use xpui::prelude::*;
use xpui::{Canvas, Description, Pen, Rect};

use crate::model::game::Cubby;
use crate::views::art::cubby;
use crate::views::styles::{MARK_BAND, MARK_GAP, PIECE_GAP};

/// A piece of shelf, two cubbies high, its cubbies a row at a time.
pub type Piece = &'static [Cubby];

/// `mark` (the tick or the cross), then `pieces`, each cubby `cell` square.
/// A test build reports the row as an image named `name` that `shows` what
/// it shows.
pub struct HelpPicture {
    mark: fn(&Pen, Rect),
    pieces: &'static [Piece],
    cell: i32,
    name: &'static str,
    shows: &'static str,
}

impl HelpPicture {
    /// The row of `pieces` after `mark`, its cubbies `cell` square.
    pub fn new(mark: fn(&Pen, Rect), pieces: &'static [Piece], cell: i32) -> Self {
        HelpPicture {
            mark,
            pieces,
            cell,
            name: "",
            shows: "",
        }
    }

    /// Named `name`, showing `shows`, for the screen tests.
    pub fn named(mut self, name: &'static str, shows: &'static str) -> Self {
        self.name = name;
        self.shows = shows;
        self
    }
}

/// Paints `mark` and `pieces` from the left of `bounds`, each cubby `cell`
/// square.
fn paint(pen: &Pen, bounds: Rect, mark: fn(&Pen, Rect), pieces: &[Piece], cell: i32) {
    mark(pen, Rect::new(bounds.x(), bounds.y(), MARK_BAND, 2 * cell));
    let mut left = bounds.x() + MARK_BAND + MARK_GAP;
    for piece in pieces {
        let columns = piece.len() / 2;
        for (index, &cubby) in piece.iter().enumerate() {
            let (row, column) = ((index / columns) as i32, (index % columns) as i32);
            let square = Rect::new(left + column * cell, bounds.y() + row * cell, cell, cell);
            cubby::paint(pen, cubby, square);
        }
        left += columns as i32 * cell + PIECE_GAP;
    }
}

/// How wide a picture of `pieces` is, its cubbies `cell` square: the mark's
/// band, then each piece and the gap after it.
pub fn width(pieces: &[Piece], cell: i32) -> i32 {
    let across: i32 = pieces
        .iter()
        .map(|piece| piece.len() as i32 / 2 * cell + PIECE_GAP)
        .sum();
    MARK_BAND + MARK_GAP + across
}

impl<M: 'static> View<M> for HelpPicture {
    fn body(self) -> impl View<M> {
        let (cell, mark, pieces) = (self.cell, self.mark, self.pieces);
        let size = NATURAL.width(width(pieces, cell)).height(2 * cell);
        let report = Description::new("image", self.name)
            .state("shows", self.shows)
            .whole();
        Canvas::new(move |pen: &Pen, bounds: Rect| paint(pen, bounds, mark, pieces, cell))
            .frame(size)
            .describe(report)
    }
}
