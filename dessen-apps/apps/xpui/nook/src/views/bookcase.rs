//! The bookcase: its cubbies, the case round them and the numbers along its
//! top and left side, where the shelf's sizes put them.

use xpui::prelude::*;
use xpui::{Canvas, CellGrid, Description, Edges, Font, Pen, Rect};

use crate::model::game::Game;
use crate::model::layout::Shelf;
use crate::views::art::{case, cubby};
use crate::views::numbers::{BADGE_PAD, ColumnNumbers, RowNumbers};

/// The shelf of `game`: its cubbies and the column and row numbers along
/// them, at `shelf`'s sizes and place in the content. A tap on a cubby sends
/// `tap(index)`. `report` is what a test build says of it, numbers included.
pub struct Bookcase<M> {
    game: Game,
    shelf: Shelf,
    tap: fn(usize) -> M,
    report: Description,
}

impl<M> Bookcase<M> {
    /// The bookcase showing `game`'s shelf as it stands.
    pub fn new(game: Game, shelf: Shelf, tap: fn(usize) -> M) -> Self {
        Bookcase {
            game,
            shelf,
            tap,
            report: Description::new("grid", ""),
        }
    }

    /// Reports the bookcase to the screen tests as `report`: the cubbies and
    /// the numbers, as one element.
    pub fn report(mut self, report: Description) -> Self {
        self.report = report;
        self
    }
}

/// The face the numbers are set in: the body's, or the small face where a
/// plaque in the body's would crowd a cubby.
fn numbers_font(shelf: Shelf) -> Font {
    if shelf.small_numbers(Font::ui().bold().line_height() + BADGE_PAD) {
        Font::ui_small()
    } else {
        Font::ui()
    }
}

impl<M: 'static> View<M> for Bookcase<M> {
    fn body(self) -> impl View<M> {
        let (game, shelf) = (self.game, self.shelf);
        let (case, side) = (shelf.case, game.side());
        let font = numbers_font(shelf);
        let paint =
            move |pen: &Pen, index: usize, cell: Rect| cubby::paint(pen, game.cubby(index), cell);
        let grid = shelf.grid(side);
        let cells = CellGrid::new(side, side, paint)
            .on_cell_tap(self.tap)
            .frame(NATURAL.width(grid).height(grid));
        // The case round the cubbies, in the room its boards keep.
        let room = Insets {
            top: case.top(),
            right: case.side(),
            bottom: case.bottom(),
            left: case.side(),
        };
        let boards =
            Canvas::new(move |pen: &Pen, bounds: Rect| case::paint(pen, case, bounds.inset(room)));
        let cased = cells.padding(room).background_view(boards);
        let columns =
            ColumnNumbers::new(game, shelf, font).padding_edges(Edges::LEADING, case.side());
        let rows = RowNumbers::new(game, shelf, font)
            .padding_edges(Edges::TOP, shelf.plaque_height + shelf.gap() + case.top());
        let place = Insets {
            top: shelf.top,
            left: shelf.left,
            ..Insets::ZERO
        };
        // One element to the screen tests, its numbers among its properties.
        hstack![shelf.gap(); rows, vstack![shelf.gap(); columns, cased]]
            .describe(self.report)
            .padding(place)
    }
}
