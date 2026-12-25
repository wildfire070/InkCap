//! A book's cover, read from the firmware as it is drawn, as tall as the
//! room the card gives it.

use xpui::prelude::*;
use xpui::{Canvas, Pen, Point, Rect, Size};

use crate::data::book::Cover;
use crate::model::COVER_MAX;

/// The cover of the book at `path`, with a hairline round it. `shape` is
/// its size at its tallest: the room it takes keeps that shape, as tall as
/// offered up to [`COVER_MAX`].
///
/// A picture, so a `Canvas`: it learns the height it has as it draws, and
/// reads the cover at that height then. The cover is on the heap only
/// while it is drawn.
pub struct BookCover<'a> {
    pub path: &'a str,
    pub shape: Size,
}

impl<M: 'static> View<M> for BookCover<'_> {
    fn body(self) -> impl View<M> {
        let (path, shape) = (self.path, self.shape);
        Canvas::new(move |pen: &Pen, bounds: Rect| {
            let Some(cover) = fitted(path, bounds.size) else {
                return;
            };
            // At the size the firmware made it, centred in the room.
            let size = cover.size;
            let origin = Point::new(
                bounds.x() + (bounds.width() - size.width) / 2,
                bounds.y() + (bounds.height() - size.height) / 2,
            );
            pen.image(origin, &cover.bits, size);
            pen.stroke(Rect { origin, size }, Shape::Rect, 1, Ink::Black);
        })
        .sized(move |offered: Size| {
            let height = offered.height.clamp(0, COVER_MAX);
            let width = height * shape.width / shape.height.max(1);
            Size::new(width, height)
        })
    }
}

/// The cover read for a `room`: at the room's height, and, when the firmware
/// makes it larger than the room, once more at the height that fits, so it
/// is never cut and its outline always shows. `None` when it still does
/// not fit.
fn fitted(path: &str, room: Size) -> Option<Cover> {
    let cover = Cover::read(path, room.height)?;
    let size = cover.size;
    if size.width <= room.width && size.height <= room.height {
        return Some(cover);
    }
    // Its bits go before the second read: two covers at once would raise
    // the heap's peak.
    drop(cover);
    let height = (room.height * room.width / size.width.max(1))
        .min(room.height * room.height / size.height.max(1));
    let cover = Cover::read(path, height)?;
    let fits = cover.size.width <= room.width && cover.size.height <= room.height;
    fits.then_some(cover)
}
