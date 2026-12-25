//! The marks: on the help page a tick beside what is right and a cross
//! beside what is not, each `REACH` pixels either side of its centre in bold
//! strokes; and the plus on the bar's New button.

use xpui::{Ink, Pen, Point, Rect};

/// How far a mark reaches from its centre.
const REACH: i32 = 10;
/// A mark's stroke: as bold as nook's 3 px host lines drew it (the host
/// widens a line on both sides, XPUI's Pen draws it `width` across).
const STROKE: i32 = 5;

/// A tick, centred in `bounds`.
pub fn tick(pen: &Pen, bounds: Rect) {
    let (x, y) = centre(bounds);
    let (size, low) = (REACH, Point::new(x - REACH / 3, y + REACH * 2 / 3));
    pen.line(Point::new(x - size, y), low, STROKE, Ink::Black);
    pen.line(
        low,
        Point::new(x + size, y - size * 2 / 3),
        STROKE,
        Ink::Black,
    );
}

/// A cross, centred in `bounds`.
pub fn cross(pen: &Pen, bounds: Rect) {
    let (x, y) = centre(bounds);
    let size = REACH;
    pen.line(
        Point::new(x - size, y - size),
        Point::new(x + size, y + size),
        STROKE,
        Ink::Black,
    );
    pen.line(
        Point::new(x + size, y - size),
        Point::new(x - size, y + size),
        STROKE,
        Ink::Black,
    );
}

/// The middle of `bounds`.
fn centre(bounds: Rect) -> (i32, i32) {
    (
        bounds.x() + bounds.width() / 2,
        bounds.y() + bounds.height() / 2,
    )
}

/// The bar's New button: a plus, its arms a third of `bounds`' width either
/// side of the middle, in the glyph pen's hairlines.
pub fn plus(pen: &Pen, bounds: Rect) {
    let (x, y) = centre(bounds);
    let reach = bounds.width() / 3;
    pen.line(
        Point::new(x - reach, y),
        Point::new(x + reach, y),
        1,
        Ink::Black,
    );
    pen.line(
        Point::new(x, y - reach),
        Point::new(x, y + reach),
        1,
        Ink::Black,
    );
}
