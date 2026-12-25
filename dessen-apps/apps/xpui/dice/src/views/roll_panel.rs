//! What was rolled: the line saying so, the number in big digits and the
//! rolls before it; or that nothing has been rolled yet.

use xpui::prelude::*;
use xpui::{Alignment2D, Edges, Font, SegmentDigits};

use crate::model::dice::Outcome;
use crate::views::styles::{BOTTOM_ROOM, HISTORY_GAP, MARGIN, NUMBER_DIGITS, NUMBER_GAP};

/// Shown before the picked die is rolled.
const NOTHING_ROLLED: &str = "No rolls yet.";

/// `words` in the small face, on one line from the left margin to the
/// screen's edge.
fn line<'a, M: 'static>(words: &'a str) -> impl View<M> + 'a {
    Text::new(words)
        .font(Font::ui_small())
        .padding_edges(Edges::LEADING, MARGIN)
}

/// The rest of the screen under the dice. A tap anywhere on it sends `roll`,
/// so the same die rolls again.
pub struct RollPanel<'a, M> {
    outcome: Option<&'a Outcome>,
    roll: M,
}

impl<'a, M> RollPanel<'a, M> {
    /// The panel showing `outcome`, or that nothing is rolled; a tap sends
    /// `roll`.
    pub fn new(outcome: Option<&'a Outcome>, roll: M) -> Self {
        RollPanel { outcome, roll }
    }
}

impl<M: Clone + 'static> View<M> for RollPanel<'_, M> {
    fn body(self) -> impl View<M> {
        let mut panel = VStack::new(0);
        match self.outcome {
            None => panel = panel.push(line(NOTHING_ROLLED)),
            Some(outcome) => {
                // As large as the room under the line allows, but a digit
                // never wider than a sixth of the screen: the number is
                // sized for five digits across the whole width, and
                // centred on it.
                let number = SegmentDigits::new(outcome.value)
                    .min_digits(NUMBER_DIGITS)
                    .frame(NATURAL.max_width(INFINITY))
                    .flexible();
                // What does not fit the line flows onto the next.
                let history = Text::new(outcome.history.as_str())
                    .font(Font::ui_small())
                    .wrap()
                    .padding_edges(Edges::LEADING, MARGIN)
                    .padding_edges(Edges::TOP, HISTORY_GAP);
                panel = panel
                    .push(line(&outcome.verdict).padding_edges(Edges::BOTTOM, NUMBER_GAP))
                    .push(number)
                    .push(history);
            }
        }
        let rest = NATURAL
            .max_width(INFINITY)
            .max_height(INFINITY)
            .alignment(Alignment2D::TOP_LEADING);
        panel
            .padding_edges(Edges::BOTTOM, BOTTOM_ROOM)
            .frame(rest)
            .on_tap(self.roll)
    }
}
