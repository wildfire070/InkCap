//! A die's picture: its outline and the lines across its faces, drawn on a
//! 16 × 16 grid scaled to a square as wide as it is offered.

use xpui::prelude::*;
use xpui::{Canvas, Pen, Point, Rect, Size};

use crate::views::styles::{FACET, OUTLINE, SELECTED_OUTLINE};

/// A point on the 16 × 16 grid the dice are drawn on.
type GridPoint = (i32, i32);

/// How many steps the grid has across and down.
const GRID: i32 = 16;

/// Each die's outline on the grid, as a closed polygon.
const OUTLINES: [&[GridPoint]; 7] = [
    // d4: a triangle.
    &[(8, 1), (15, 14), (1, 14)],
    // d6: a square.
    &[(2, 2), (14, 2), (14, 14), (2, 14)],
    // d8: a diamond.
    &[(8, 1), (15, 8), (8, 15), (1, 8)],
    // d10: a kite.
    &[(8, 1), (15, 6), (8, 15), (1, 6)],
    // d12: a pentagon.
    &[(8, 1), (15, 6), (12, 15), (4, 15), (1, 6)],
    // d20: a hexagon.
    &[(8, 1), (14, 4), (14, 12), (8, 15), (2, 12), (2, 4)],
    // d100: an octagon.
    &[
        (5, 1),
        (11, 1),
        (15, 5),
        (15, 11),
        (11, 15),
        (5, 15),
        (1, 11),
        (1, 5),
    ],
];

/// The lines across each die's faces, each from one point to the next.
const FACETS: [&[(GridPoint, GridPoint)]; 7] = [
    &[],
    &[],
    &[((1, 8), (15, 8))],
    &[((1, 6), (8, 10)), ((8, 10), (15, 6)), ((8, 10), (8, 15))],
    &[],
    &[((8, 4), (13, 12)), ((13, 12), (3, 12)), ((3, 12), (8, 4))],
    &[],
];

/// Die `die` as a square as wide as it is offered, its outline heavier when
/// `selected`.
pub struct DieArt {
    die: usize,
    selected: bool,
}

impl DieArt {
    /// The picture of die `die`, drawn as selected or not.
    pub fn new(die: usize, selected: bool) -> Self {
        DieArt { die, selected }
    }
}

impl<M: 'static> View<M> for DieArt {
    fn body(self) -> impl View<M> {
        let outline = OUTLINES.get(self.die).copied().unwrap_or_default();
        let facets = FACETS.get(self.die).copied().unwrap_or_default();
        let width = if self.selected {
            SELECTED_OUTLINE
        } else {
            OUTLINE
        };
        Canvas::new(move |pen: &Pen, bounds: Rect| {
            let side = bounds.width();
            let at = |(across, down): GridPoint| {
                Point::new(
                    bounds.x() + across * side / GRID,
                    bounds.y() + down * side / GRID,
                )
            };
            for (corner, next) in outline.iter().zip(outline.iter().cycle().skip(1)) {
                pen.line(at(*corner), at(*next), width, Ink::Black);
            }
            for (from, to) in facets {
                pen.line(at(*from), at(*to), FACET, Ink::Black);
            }
        })
        .sized(|available: Size| Size::new(available.width, available.width))
    }
}
