//! Four figures in tiles: the summary on top, the totals at the end.

use xpui::{Grid, StatTile};

use crate::model::Tile;
use crate::views::sizes::GAP;
use crate::views::styles::SECTION;

/// Four XPUI `StatTile`s, in one row when `wide`, else two rows of two: a
/// caption and its figure, in the bold title font when it fits, else in
/// the bold body font. A grid's cells are equal, and a tile is exactly as
/// wide as its cell, whatever its words.
pub struct TileGrid<'a> {
    pub tiles: &'a [Tile; 4],
    pub wide: bool,
}

impl<M: 'static> xpui::View<M> for TileGrid<'_> {
    fn body(self) -> impl xpui::View<M> {
        let tiles = self.tiles;
        let columns = if self.wide { 4 } else { 2 };
        Grid::new(columns, tiles.len(), move |cell| {
            let (caption, figure) = &tiles[cell.index];
            StatTile::new(*caption, figure.as_str()).box_style(SECTION)
        })
        .spacing(GAP, GAP)
    }
}
