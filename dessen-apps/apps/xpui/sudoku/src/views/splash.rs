//! What shows while the first puzzle is made.

use xpui::Font;
use xpui::prelude::*;

use crate::views::styles::{SPLASH_LEFT, TITLE_TOP};

/// "Sudoku: making a puzzle..." in the small face, where the C original
/// writes it before making the first puzzle, which takes a moment.
pub struct Splash;

impl View<()> for Splash {
    fn body(self) -> impl View<()> {
        let at = Insets {
            top: TITLE_TOP,
            left: SPLASH_LEFT,
            ..Insets::ZERO
        };
        Text::new("Sudoku: making a puzzle...")
            .font(Font::ui_small())
            .padding(at)
    }
}
