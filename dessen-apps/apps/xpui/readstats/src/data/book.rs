//! The book to continue, read from the firmware: the first on its recents
//! shelf, once when the app starts, and its cover, each time the card is
//! drawn, at the height the card has room for.

use alloc::vec;
use alloc::vec::Vec;
use xpui::Size;
use xpui_dessen::library;

use crate::model::{COVER_MAX, CurrentBook};

/// The first book on the firmware's recents shelf; `None` when the shelf is
/// empty. Its cover is read once, at its tallest, for its shape.
pub fn current_book() -> Option<CurrentBook> {
    let book = library::shelf(0, 1)?.pop()?;
    let cover = Cover::read(&book.path, COVER_MAX).map(|cover| cover.size);
    Some(CurrentBook::new(
        book.path,
        book.title,
        book.author,
        book.percent,
        cover,
    ))
}

/// A cover as the firmware makes it: one bit a pixel, in XPUI's format (a
/// clear bit is ink).
pub struct Cover {
    pub bits: Vec<u8>,
    pub size: Size,
}

impl Cover {
    /// The cover of the book at `path`, `height` pixels tall and at most
    /// three quarters as wide; `None` when it has none, is wider, or the
    /// board cannot decode one. The firmware decodes it the first time it
    /// is asked for at a height, and keeps it after.
    pub fn read(path: &str, height: i32) -> Option<Cover> {
        // The firmware's answer: {u16 width, u16 height}, then the rows.
        const HEADER: usize = 4;
        let tall = usize::try_from(height).ok()?;
        let wide = tall * 3 / 4;
        let mut bits = vec![0u8; HEADER + wide.div_ceil(8) * tall];
        let length = dessen::dsn_book_cover(path.as_bytes(), height, &mut bits);
        let length = usize::try_from(length).ok()?.min(bits.len());
        let [width_low, width_high, height_low, height_high, ..] = bits[..length] else {
            return None;
        };
        let width = usize::from(u16::from_le_bytes([width_low, width_high]));
        let height = usize::from(u16::from_le_bytes([height_low, height_high]));
        let rows = width.div_ceil(8) * height;
        if width == 0 || height == 0 || HEADER + rows > length {
            return None;
        }
        bits.copy_within(HEADER..HEADER + rows, 0);
        bits.truncate(rows);
        // The firmware's set bit is ink; XPUI's clear bit is.
        for byte in &mut bits {
            *byte = !*byte;
        }
        let size = Size::new(width as i32, height as i32);
        Some(Cover { bits, size })
    }
}
