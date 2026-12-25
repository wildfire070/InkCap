//! The few sizes the screen is built from, and the choices made once from
//! the screen's size when the app starts: whether rows go four (tiles) or
//! six (icons) across, and how many weeks the heatmap shows.

use xpui::{Font, NavigationScreen};

use crate::model::heatmap::weeks_in_card;

/// The margin on each side of the cards, inside the content's own.
pub const GUTTER: i32 = 12;
/// The space between cards, and above and below them.
pub const GAP: i32 = 12;
/// The space inside the book card, from its outline to what it shows.
pub const PAD: i32 = 12;
/// How round the book card's corners are.
pub const CARD_RADIUS: i32 = 8;
/// The content width from which the tiles and the icons go in one row.
const WIDE: i32 = 640;

/// What the screen's size decides, measured once.
#[derive(Clone, Copy)]
pub struct Sizes {
    /// Room for four tiles and six icons in a row.
    pub wide: bool,
    /// The heatmap's columns.
    pub weeks: usize,
}

impl Sizes {
    /// The sizes for the content area of a screen with the bar, `M` being
    /// its message type.
    pub fn measure<M: 'static>() -> Sizes {
        let content = NavigationScreen::<M>::content_size();
        let width = content.width - 2 * GUTTER;
        Sizes {
            wide: width >= WIDE,
            weeks: weeks_in_card(width, Font::ui_small().line_height()),
        }
    }
}
