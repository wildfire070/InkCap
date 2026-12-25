//! The book being read, as its card shows it.

use alloc::string::String;
use xpui::Size;

/// The tallest a cover is drawn.
pub const COVER_MAX: i32 = 240;

/// The book being read, as its card shows it.
pub struct CurrentBook {
    /// Where it is on the SD card, to open it and read its cover.
    pub path: String,
    pub title: String,
    /// Empty when the firmware does not know it.
    pub author: String,
    /// How much of it is read, 0 to 100; `None` when unknown.
    pub percent: Option<u32>,
    /// Its cover's size at [`COVER_MAX`], for the shape of the room the card
    /// keeps for it; `None` when it has none or the board draws no covers.
    pub cover: Option<Size>,
}

impl CurrentBook {
    /// The book at `path`, its percent read kept to 100 at most.
    pub fn new(
        path: String,
        title: String,
        author: String,
        percent: Option<u32>,
        cover: Option<Size>,
    ) -> CurrentBook {
        CurrentBook {
            path,
            title,
            author,
            percent: percent.map(|percent| percent.min(100)),
            cover,
        }
    }
}
