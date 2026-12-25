//! What the screen shows while there are no books.

use xpui::prelude::*;
use xpui::{Alignment2D, Font, TextAlignment};

use crate::layout::GUTTER;

/// The C original's message.
const MESSAGE: &str = "No recent books. Open a book or add books and update the Library.";
/// The message's box: four lines of the body face, in which it is centred.
const LINES: u8 = 4;
/// How far above the middle of the screen the box starts.
const ABOVE_MIDDLE: i32 = 40;

/// The message saying how to fill the shelf, centred in a box four lines
/// tall whose top is 40 px above the middle of the screen, as the original
/// places it. Laid over the whole screen.
pub struct EmptyShelf;

impl<M: 'static> View<M> for EmptyShelf {
    fn body(self) -> impl View<M> {
        let height = i32::from(LINES) * Font::ui().line_height();
        // The box's middle is this far below the screen's.
        let below_middle = height / 2 - ABOVE_MIDDLE;
        Text::new(MESSAGE)
            .line_limit(LINES)
            .multiline_alignment(TextAlignment::Center)
            .frame(
                NATURAL
                    .max_width(INFINITY)
                    .height(height)
                    .alignment(Alignment2D::CENTER),
            )
            .padding(Insets {
                top: (2 * below_middle).max(0),
                right: GUTTER,
                bottom: (-2 * below_middle).max(0),
                left: GUTTER,
            })
            .frame(
                NATURAL
                    .max_width(INFINITY)
                    .max_height(INFINITY)
                    .alignment(Alignment2D::CENTER),
            )
    }
}
