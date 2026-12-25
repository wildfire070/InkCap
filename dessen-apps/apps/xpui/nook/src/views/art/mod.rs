//! The game's art, drawn with a `Canvas`'s or a `CellGrid`'s pen: the
//! bookcase's boards (`case`), one cubby and what it holds (`cubby`, with
//! `books` and `plants`), and the marks: the help page's tick and cross, and
//! New's plus (`marks`).
//! dessen's docs/drawing-icons.md describes the style: solid ink, paper and
//! one light grey, edges that read on a 1-bit panel.
//!
//! Every function takes the rectangle it draws in and draws the same picture
//! for the same arguments, so a redraw never changes a cubby.

mod books;
pub mod case;
pub mod cubby;
pub mod marks;
mod plants;

use xpui::{Ink, Pen, Rect, Shape};

/// A wooden board: ink between its two long edges, which run along it, and
/// a pale line where the light catches its upper or left edge.
///
/// The board's middle was dessen's dark grey, which the runner and a 1-bit
/// panel draw as solid ink; a pen has no dark grey, so it is ink here.
fn plank(pen: &Pen, rect: Rect, upright: bool) {
    block(pen, rect, Ink::Black);
    let (along, across) = if upright { (0, 1) } else { (1, 0) };
    let inner = Rect::new(
        rect.x() + across,
        rect.y() + along,
        rect.width() - 2 * across,
        rect.height() - 2 * along,
    );
    if inner.width() > 3 && inner.height() > 3 {
        let (wide, tall) = if upright {
            (1, rect.height())
        } else {
            (rect.width(), 1)
        };
        block(pen, Rect::new(inner.x(), inner.y(), wide, tall), Ink::White);
    }
}

/// Fills `rect` in `ink`: the art's most common call, kept out of line so
/// each use is a short call.
#[inline(never)]
fn block(pen: &Pen, rect: Rect, ink: Ink) {
    pen.fill(rect, Shape::Rect, ink);
}

/// A filled circle of `radius` round (`across`, `down`).
fn disc(pen: &Pen, across: i32, down: i32, radius: i32, ink: Ink) {
    let wide = 2 * radius + 1;
    let square = Rect::new(across - radius, down - radius, wide, wide);
    pen.fill(square, Shape::Rounded(radius), ink);
}

/// The next number of a small generator, so a cubby's books differ from the
/// next one's but come out the same every time the screen is drawn.
fn next(seed: &mut u32) -> i32 {
    *seed ^= *seed << 13;
    *seed ^= *seed >> 17;
    *seed ^= *seed << 5;
    (*seed >> 8) as i32
}
