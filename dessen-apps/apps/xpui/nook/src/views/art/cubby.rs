//! One cubby of the bookcase: its uprights, the shelf it stands on, the
//! shadow of the shelf over it, and what it holds.

use xpui::{Ink, Pen, Point, Rect};

use super::{block, books, disc, next, plank, plants};
use crate::model::board::Content;
use crate::model::game::Cubby;

/// Paints `cubby` in `cell`, a square.
pub fn paint(pen: &Pen, cubby: Cubby, cell: Rect) {
    let (left, top, side) = (cell.x(), cell.y(), cell.width());
    let shelf = (side / 10).max(4);
    let floor = top + side - shelf;
    let shadow = (side / 14).max(2);

    block(pen, Rect::new(left, top, 1, side), Ink::Black);
    block(pen, Rect::new(left + side - 1, top, 1, side), Ink::Black);
    let overhead = Rect::new(left + 1, top, side - 2, shadow);
    block(pen, overhead, Ink::LightGrey);
    let beside = Rect::new(left + 1, top, shadow / 2, side - shelf);
    block(pen, beside, Ink::LightGrey);
    plank(pen, Rect::new(left, floor, side, shelf), false);

    let (inner_left, inner_right, inner_top) = (left + 4, left + side - 4, top + shadow + 3);
    match cubby.content {
        Content::Empty => {}
        Content::Book => books::row(pen, inner_left, inner_right, inner_top, floor, cubby.seed),
        Content::Plant => {
            let height = floor - inner_top;
            // Stirred first: neighbouring cubbies' seeds are too alike.
            let mut seed = cubby.seed;
            next(&mut seed);
            let kind = next(&mut seed) as u32;
            let width = side * 4 / 5;
            plants::potted(pen, Point::new(left + side / 2, floor), width, height, kind);
            if cubby.crowded {
                let radius = (side / 9).max(5);
                let badge = Point::new(left + side - radius - 4, top + shadow + radius + 3);
                warning(pen, badge, radius);
            }
        }
        Content::Mark => {
            let arm = (side / 10).max(3);
            let (across, down) = (left + side / 2, top + (floor - top) / 2);
            let line = |from: (i32, i32), to: (i32, i32)| {
                pen.line(
                    Point::new(from.0, from.1),
                    Point::new(to.0, to.1),
                    CROSS,
                    Ink::Black,
                );
            };
            line((across - arm, down - arm), (across + arm, down + arm));
            line((across + arm, down - arm), (across - arm, down + arm));
        }
    }
}

/// A crossed-out cubby's stroke: as bold as nook's 2 px host lines drew it.
const CROSS: i32 = 5;

/// A warning badge on a plant that touches another: an ink disc round
/// `centre`, edged in paper, with a pale exclamation mark.
fn warning(pen: &Pen, centre: Point, radius: i32) {
    disc(pen, centre.x, centre.y, radius + 1, Ink::White);
    disc(pen, centre.x, centre.y, radius, Ink::Black);
    let stroke = (radius / 3).max(2);
    let left = centre.x - stroke / 2;
    let bar = Rect::new(left, centre.y - radius * 3 / 5, stroke, radius * 3 / 4);
    block(pen, bar, Ink::White);
    let dot = Rect::new(left, centre.y + radius * 2 / 5, stroke, stroke);
    block(pen, dot, Ink::White);
}
