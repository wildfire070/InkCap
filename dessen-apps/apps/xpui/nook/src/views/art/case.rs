//! The bookcase's boards round its cubbies: a side panel each side, a top
//! board under a moulded crown, and a plinth cut by an arch, so the case
//! stands on two feet.

use xpui::{Ink, Pen, Rect, Shape};

use super::{block, plank};
use crate::model::layout::Case;

/// Paints `case` round `grid`, the rectangle of its cubbies, inside the
/// room the case keeps round it.
pub fn paint(pen: &Pen, case: Case, grid: Rect) {
    let (left, top, wide, tall) = (grid.x(), grid.y(), grid.width(), grid.height());
    let (panel, lip) = (case.panel, case.lip);
    let (outer_left, outer_wide) = (left - panel, wide + 2 * panel);
    plank(pen, Rect::new(outer_left, top, panel, tall), true);
    plank(pen, Rect::new(left + wide, top, panel, tall), true);
    plank(
        pen,
        Rect::new(outer_left, top - panel, outer_wide, panel),
        false,
    );
    // The crown: an ink moulding with one pale groove.
    let crown = Rect::new(
        outer_left - lip,
        top - panel - case.crown,
        outer_wide + 2 * lip,
        case.crown,
    );
    block(pen, crown, Ink::Black);
    let groove = Rect::new(
        crown.x() + 2,
        crown.y() + case.crown - 3,
        crown.width() - 4,
        1,
    );
    block(pen, groove, Ink::White);
    // The plinth, with an arch cut from it.
    let base = top + tall;
    let plinth = Rect::new(outer_left - lip, base, outer_wide + 2 * lip, case.plinth);
    plank(pen, plinth, false);
    let arch = Rect::new(
        left + wide / 6,
        base + case.plinth / 3,
        wide * 2 / 3,
        case.plinth,
    );
    let round = Shape::Rounded(case.plinth / 2);
    pen.fill(arch, round, Ink::White);
    pen.stroke(arch, round, 1, Ink::Black);
    // Under the plinth, the arch's foot is cleared: only its curve shows.
    let below = Rect::new(
        arch.x() - 1,
        base + case.plinth,
        arch.width() + 2,
        case.plinth / 3,
    );
    block(pen, below, Ink::White);
}
