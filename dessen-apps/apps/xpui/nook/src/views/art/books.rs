//! The books in a cubby: a row standing on the shelf in three bindings,
//! and beside it a book leaning on the row or a stack lying flat.

use xpui::{Ink, Pen, Point, Rect, Shape};

use super::{block, next};

/// One book seen spine on, in one of three bindings.
fn spine(pen: &Pen, rect: Rect, binding: i32) {
    let (left, top, width, height) = (rect.x(), rect.y(), rect.width(), rect.height());
    let band = (height / 14).max(2);
    let across = |down: i32, tall: i32, ink: Ink| {
        block(pen, Rect::new(left + 1, top + down, width - 2, tall), ink);
    };
    match binding {
        // Dark cloth: two pale bands at the head and a pale title label.
        0 => {
            block(pen, rect, Ink::Black);
            across(band, 1, Ink::White);
            across(band * 2 + 1, 1, Ink::White);
            if width >= 6 {
                let label = Rect::new(left + 2, top + height / 3, width - 4, height / 4);
                block(pen, label, Ink::White);
            }
        }
        // Pale paper: dark bands at head and foot and a title down the spine.
        1 => {
            block(pen, rect, Ink::White);
            pen.stroke(rect, Shape::Rect, 1, Ink::Black);
            across(band, band, Ink::Black);
            across(height - 2 * band, band, Ink::Black);
            let title = Rect::new(left + width / 2 - 1, top + height / 3, 2, height / 3);
            block(pen, title, Ink::Black);
        }
        // Grey leather: a raised band at head and foot.
        _ => {
            block(pen, rect, Ink::Black);
            let leather = Rect::new(left + 1, top + 1, width - 2, height - 2);
            block(pen, leather, Ink::LightGrey);
            across(band * 2, band, Ink::Black);
            across(height - 3 * band, band, Ink::Black);
        }
    }
}

/// Three books lying flat, one on another, from `left` across `width`.
fn stack(pen: &Pen, left: i32, floor: i32, width: i32, height: i32, seed: &mut u32) {
    let thick = (height / 7).max(4);
    for level in 0..3 {
        let long = width - 2 - next(seed) % (width / 4).max(1);
        let book = Rect::new(
            left + 1 + next(seed) % (width - long).max(1),
            floor - (level + 1) * (thick - 1) - 1,
            long,
            thick,
        );
        block(pen, book, Ink::Black);
        let inner = Rect::new(book.x() + 1, book.y() + 1, long - 2, thick - 2);
        match level {
            0 => block(pen, inner, Ink::LightGrey),
            1 => block(pen, inner, Ink::White),
            _ => {}
        }
        // The band near the spine's end.
        let band = Rect::new(book.x() + long / 5, book.y() + 1, 2, thick - 2);
        let ink = if level == 1 { Ink::Black } else { Ink::White };
        block(pen, band, ink);
    }
}

/// What a book cubby holds between `left` and `right` under `top`: a row of
/// books standing on the shelf at `floor`, some with a book leaning on the
/// row or a stack lying flat beside it, picked by `seed`.
pub fn row(pen: &Pen, left: i32, right: i32, top: i32, floor: i32, mut seed: u32) {
    let (width, height) = (right - left, floor - top);
    let thinnest = (width / 9).max(4);
    let beside = next(&mut seed) % 3;
    let room = [width / 4, width * 2 / 5, 0][beside as usize];
    // The row takes one end of the cubby and the other thing the far end.
    let row_first = next(&mut seed) % 2 == 0;
    let (mut at, end, item) = if row_first {
        (left, right - room, right - room)
    } else {
        (left + room, right, left)
    };
    let mut binding = next(&mut seed) % 3;
    loop {
        let thick = thinnest + next(&mut seed) % thinnest;
        if at + thick > end {
            break;
        }
        let tall = height * 13 / 20 + next(&mut seed) % (height * 7 / 20);
        // Never two of a binding together, so each spine stands apart.
        binding = (binding + 1 + next(&mut seed) % 2) % 3;
        spine(pen, Rect::new(at, floor - tall, thick, tall), binding);
        // Neighbours share an edge.
        at += thick - 1;
    }
    match beside {
        0 => {
            // Its head rests on the row, its foot out on the shelf.
            let (head, lean) = if row_first {
                (at + thinnest / 2, room * 2 / 3)
            } else {
                (left + room - thinnest / 2, -room * 2 / 3)
            };
            let from = Point::new(head, floor - height * 3 / 5);
            pen.line(
                from,
                Point::new(head + lean, floor - 1),
                thinnest,
                Ink::Black,
            );
        }
        1 => stack(pen, item, floor, room, height, &mut seed),
        _ => {}
    }
}
