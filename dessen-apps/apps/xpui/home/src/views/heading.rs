//! The heading: "Recents", the page's range on the right, and a rule under
//! them.

use xpui::prelude::*;
use xpui::{Alignment, Alignment2D, Divider, Edges, Font};

use crate::layout::{GUTTER, HEADING_HEIGHT, HEADING_TOP, RULE_GAP};

/// "Recents" in the title face and `range` ("1-5") small on the right, both
/// from the top of the heading, over a light grey rule `HEADING_HEIGHT`
/// below it. The rule stays there whatever the title face's line, as in the
/// original: a taller line reaches past it, never moving it or the list.
pub struct Heading<'a> {
    range: &'a str,
}

impl<'a> Heading<'a> {
    /// The heading showing `range`.
    pub fn new(range: &'a str) -> Self {
        Heading { range }
    }
}

impl<M: 'static> View<M> for Heading<'_> {
    fn body(self) -> impl View<M> {
        let words = HStack::new(0)
            .align(Alignment::Start)
            .push(Text::new("Recents").font(Font::title()))
            .push(Spacer::new())
            .push(Text::new(self.range).font(Font::ui_small()));
        let rule = Divider::new()
            .ink(Ink::LightGrey)
            .padding_edges(Edges::TOP, HEADING_HEIGHT);
        rule.overlay(words).align(Alignment2D::TOP).padding(Insets {
            top: HEADING_TOP,
            right: GUTTER,
            bottom: RULE_GAP,
            left: GUTTER,
        })
    }
}
