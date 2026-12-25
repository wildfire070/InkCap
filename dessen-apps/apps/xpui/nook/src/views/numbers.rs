//! The bookcase's numbers: a plaque for each column, along the top, and for
//! each row, down the left side. A plaque is outlined while its lane is
//! short of plants, solid once it holds that many, and grey with too many.

use xpui::prelude::*;
use xpui::{Badge, BadgeState, Font};

use crate::model::game::{Clue, Game, Lane};
use crate::model::layout::Shelf;

/// The numbers a lane can want, 0 to 8, as the badges show them: borrowed,
/// so a plaque's text takes no heap.
const DIGITS: [&str; 9] = ["0", "1", "2", "3", "4", "5", "6", "7", "8"];

/// The badge a lane's number is shown on.
fn plaque(clue: Clue, font: Font) -> Badge<'static> {
    let state = match clue.lane {
        Lane::Short => BadgeState::Todo,
        Lane::Met => BadgeState::Done,
        Lane::Over => BadgeState::Wrong,
    };
    let digits = DIGITS[usize::from(clue.number).min(8)];
    Badge::new(digits).font(font).state(state)
}

/// The columns' numbers, left to right, each over its column in a band a
/// cubby wide and a plaque tall.
pub struct ColumnNumbers {
    game: Game,
    shelf: Shelf,
    font: Font,
}

impl ColumnNumbers {
    /// `game`'s column numbers, in `font`, over the cubbies of `shelf`.
    pub fn new(game: Game, shelf: Shelf, font: Font) -> Self {
        ColumnNumbers { game, shelf, font }
    }
}

/// A badge's side: one digit on a square plaque, its line and the room
/// above and below it.
fn badge(font: Font) -> i32 {
    font.line_height() + BADGE_PAD
}

/// The room round a `side` square badge in the middle of a band `wide` ×
/// `tall`: the run of badges takes the room the bands would, each badge
/// where its band's middle puts it.
fn band(wide: i32, tall: i32, side: i32) -> Insets {
    let (left, top) = ((wide - side) / 2, (tall - side) / 2);
    Insets {
        top,
        right: wide - side - left,
        bottom: tall - side - top,
        left,
    }
}

/// Room above and below a badge's text.
pub const BADGE_PAD: i32 = 8;

impl<M: 'static> View<M> for ColumnNumbers {
    /// The plaques a cubby apart, the run in the middle of the band over
    /// the cubbies: each in the middle of its own cubby's.
    fn body(self) -> impl View<M> {
        let (game, shelf, font) = (self.game, self.shelf, self.font);
        let inset = band(shelf.cell, shelf.plaque_height, badge(font));
        let plaques = (0..game.side()).map(move |lane| plaque(game.column(lane), font));
        HStack::new(shelf.cell - badge(font))
            .extend(plaques)
            .padding(inset)
    }
}

/// The rows' numbers, top to bottom, each beside its row in a band a cubby
/// tall and a plaque wide.
pub struct RowNumbers {
    game: Game,
    shelf: Shelf,
    font: Font,
}

impl RowNumbers {
    /// `game`'s row numbers, in `font`, beside the cubbies of `shelf`.
    pub fn new(game: Game, shelf: Shelf, font: Font) -> Self {
        RowNumbers { game, shelf, font }
    }
}

impl<M: 'static> View<M> for RowNumbers {
    /// The plaques a cubby apart, the run in the middle of the band beside
    /// the cubbies: each in the middle of its own cubby's.
    fn body(self) -> impl View<M> {
        let (game, shelf, font) = (self.game, self.shelf, self.font);
        let inset = band(shelf.plaque_width, shelf.cell, badge(font));
        let plaques = (0..game.side()).map(move |lane| plaque(game.row(lane), font));
        VStack::new(shelf.cell - badge(font))
            .extend(plaques)
            .padding(inset)
    }
}
