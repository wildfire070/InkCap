//! One key of the number pad.

use xpui::prelude::*;
use xpui::{Edges, Path, Rectangle, SegmentDigits};

use crate::model::layout::Layout;
use crate::views::styles::{CROSS_STROKE, KEY_EDGE, KEY_INSET};

/// The erase key's cross, on a 4 × 4 grid: down one diagonal, back to the
/// middle, and down the other, a quarter of the key in from each side.
const CROSS: &[(i8, i8)] = &[(1, 1), (3, 3), (2, 2), (3, 1), (1, 3)];

/// A key: an outline, and in it `digit` in seven segments, or a cross for
/// 0, the key that empties a cell.
pub struct PadKey {
    digit: u8,
    layout: Layout,
}

impl PadKey {
    /// The key entering `digit` (0 to erase), at `layout`'s sizes.
    pub fn new(digit: u8, layout: Layout) -> Self {
        PadKey { digit, layout }
    }
}

impl<M: 'static> View<M> for PadKey {
    fn body(self) -> impl View<M> {
        let layout = self.layout;
        let key = NATURAL.width(layout.key).height(layout.key);
        let outline = Rectangle::new()
            .stroke(KEY_EDGE)
            .padding_edges(Edges::HORIZONTAL, KEY_INSET);
        let digit = SegmentDigits::new(u32::from(self.digit))
            .digit_width(layout.key_digit())
            .thickness(layout.key_stroke())
            .frame(key)
            .visible(self.digit != 0);
        let cross = Path::new(CROSS, 4)
            .stroke(CROSS_STROKE)
            .square()
            .frame(key)
            .visible(self.digit == 0);
        zstack![outline.frame(key), digit, cross]
    }
}
