//! One die in the grid: its picture, with its name under it.

use xpui::prelude::*;
use xpui::{Edges, Font};

use crate::model::dice::NAMES;
use crate::views::DieArt;
use crate::views::styles::{DIE_INSET, NAME_GAP};

/// Die `die`'s picture, inset from its cell's sides, and its name in the
/// small face under the picture's left edge.
pub struct DieCell {
    die: usize,
    selected: bool,
}

impl DieCell {
    /// The cell of die `die`, drawn as selected or not.
    pub fn new(die: usize, selected: bool) -> Self {
        DieCell { die, selected }
    }
}

impl<M: 'static> View<M> for DieCell {
    fn body(self) -> impl View<M> {
        let name = NAMES.get(self.die).copied().unwrap_or_default();
        vstack![NAME_GAP;
            DieArt::new(self.die, self.selected),
            Text::new(name).font(Font::ui_small()),
        ]
        .padding_edges(Edges::HORIZONTAL, DIE_INSET)
    }
}
