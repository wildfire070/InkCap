//! One square of the board, as game art: what a lit, an unlit and a
//! cursor-marked square look like.

use xpui::{Ink, Insets, Pen, Rect, Shape};

use crate::views::styles::{DOT_INSET_EIGHTHS, GAP, SQUARE_EDGE};

/// A square of the board: solid ink when lit, paper in an ink edge when not,
/// and, under the cursor, a dot in the other tone in its middle.
#[derive(Clone, Copy)]
pub struct Square {
    /// Whether the light is on.
    pub lit: bool,
    /// Whether the cursor is on it.
    pub cursor: bool,
}

impl Square {
    /// Paints the square in `cell`, a gap's half in from each side.
    pub fn paint(self, pen: &Pen, cell: Rect) {
        let square = cell.inset(Insets::all(GAP / 2));
        // Ink, then paper inside it for an unlit square: two fills, as the
        // original draws it, where an outline would take four.
        pen.fill(square, Shape::Rect, Ink::Black);
        if !self.lit {
            let paper = square.inset(Insets::all(SQUARE_EDGE));
            pen.fill(paper, Shape::Rect, Ink::White);
        }
        if self.cursor {
            let inset = square.width() * DOT_INSET_EIGHTHS / 8;
            let dot = if self.lit { Ink::White } else { Ink::Black };
            pen.fill(square.inset(Insets::all(inset)), Shape::Rect, dot);
        }
    }
}
