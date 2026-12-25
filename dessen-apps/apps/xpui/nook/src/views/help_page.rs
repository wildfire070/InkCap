//! How to play: pictures of what is right and what is not, then the rules,
//! under the pictures or, on a page too short for that, beside them.

use xpui::prelude::*;
use xpui::{Edges, Font, Size};

use crate::model::board::Content;
use crate::model::game::Cubby;
use crate::model::layout::HelpPlan;
use crate::model::lines::Lines;
use crate::views::art::marks;
use crate::views::help_picture::{self, HelpPicture, Piece};
use crate::views::styles::{PAGE_TOP, ROW_GAP, RULES_GAP};

/// The rules, a paragraph each.
const RULES: [&str; 4] = [
    "Every book needs a plant of its own, in the cubby above, below or beside it.",
    "Plants never touch each other, not even at a corner.",
    "The numbers say how many plants each row and column holds. A number turns solid when its line is right.",
    "Tap a cubby for a plant, again to cross it out, and again to clear it.",
];

/// A cubby of a picture holding `content`, its books or plant picked by
/// `seed`.
const fn shown(content: Content, seed: u32) -> Cubby {
    Cubby {
        content,
        seed,
        crowded: false,
    }
}

/// A plant shown touching another, which wears the warning badge.
const fn touching(seed: u32) -> Cubby {
    Cubby {
        content: Content::Plant,
        seed,
        crowded: true,
    }
}

const EMPTY: Cubby = shown(Content::Empty, 1);

/// Right: a plant beside its book, above it, and below it.
const RIGHT: [Piece; 3] = [
    &[
        EMPTY,
        EMPTY,
        shown(Content::Book, 7),
        shown(Content::Plant, 9),
    ],
    &[shown(Content::Plant, 13), shown(Content::Book, 3)],
    &[shown(Content::Book, 11), shown(Content::Plant, 21)],
];

/// Not right: plants touching, side by side and at a corner.
const WRONG: [Piece; 2] = [
    &[EMPTY, EMPTY, touching(6), touching(18)],
    &[touching(26), EMPTY, EMPTY, touching(30)],
];

/// The page, in `room`: the two rows of pictures, their cubbies `cell`
/// square, and the rules in `font`.
pub struct HelpPage {
    room: Size,
    cell: i32,
    font: Font,
}

impl HelpPage {
    /// The page for content `room`, with pictures of `cell` square cubbies
    /// and rules in `font`.
    pub fn new(room: Size, cell: i32, font: Font) -> Self {
        HelpPage { room, cell, font }
    }
}

impl<M: 'static> View<M> for HelpPage {
    fn body(self) -> impl View<M> {
        let (cell, font) = (self.cell, self.font);
        let right =
            HelpPicture::new(marks::tick, &RIGHT, cell).named("Right", "a plant beside each book");
        let wrong =
            HelpPicture::new(marks::cross, &WRONG, cell).named("Not Right", "plants touching");
        let pictures = (
            help_picture::width(&RIGHT, cell).max(help_picture::width(&WRONG, cell)),
            4 * cell + ROW_GAP,
        );
        let (line, paragraph) = (font.line_height(), font.line_height() / 2);
        let page = (self.room.width, self.room.height - PAGE_TOP);
        let measure = move |text: &str| font.text_width(text);
        let plan = HelpPlan::new(
            page,
            pictures,
            RULES_GAP,
            &RULES,
            (line, paragraph),
            measure,
        );
        // Each rule a paragraph of the lines the plan's width gives it.
        let paragraphs = RULES.map(|rule| {
            let lines = Lines::new(rule, plan.rules_width, measure);
            VStack::new(0).extend(lines.map(|line| Text::new(line).font(font)))
        });
        let rules = VStack::new(paragraph).extend(paragraphs);
        let pictures = vstack![ROW_GAP; right, wrong];
        let page = if plan.beside {
            Either::First(hstack![RULES_GAP; pictures, rules])
        } else {
            Either::Second(vstack![0; pictures, rules.padding_edges(Edges::TOP, RULES_GAP)])
        };
        page.padding_edges(Edges::TOP, PAGE_TOP)
    }
}
