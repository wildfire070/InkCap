//! The bar of the reader's own screens along the bottom.

use xpui::prelude::*;
use xpui::{Alignment, Alignment2D, Divider, Edges, Font, Grid, Image};

use crate::layout::{NAV_CELLS, NAV_HEIGHT};
use crate::views::styles::{NAV_ICON_TOP, NAV_LABEL_GAP, SELECTED_CELL};

// ICON_SIZE and the IC_* icons, from apps/home_icons.h (see build.rs).
include!(concat!(env!("OUT_DIR"), "/icons.rs"));

/// One cell of the bar: its label, the screen it opens (`DSN_HOME_*`), and
/// its icon.
pub struct Destination {
    pub label: &'static str,
    pub screen: i32,
    pub icon: &'static [u8],
}

impl Destination {
    const fn new(label: &'static str, screen: i32, icon: &'static [u8]) -> Self {
        Destination {
            label,
            screen,
            icon,
        }
    }
}

/// The bar's cells, left to right.
pub const NAV: [Destination; NAV_CELLS] = [
    Destination::new("Files", xpui_dessen::system::DSN_HOME_FILES, &IC_FOLDER),
    Destination::new("OPDS", xpui_dessen::system::DSN_HOME_OPDS, &IC_GLOBE),
    Destination::new("Plugins", xpui_dessen::system::DSN_HOME_PLUGINS, &IC_PUZZLE),
    Destination::new(
        "Transfer",
        xpui_dessen::system::DSN_HOME_TRANSFER,
        &IC_TRANSFER,
    ),
    Destination::new(
        "Settings",
        xpui_dessen::system::DSN_HOME_SETTINGS,
        &IC_SETTINGS,
    ),
];

/// The bar: a light grey rule across the screen, then a cell for each of
/// [`NAV`] in equal shares of it, `NAV_HEIGHT` tall in all, the `selected`
/// one on a light grey band ([`SELECTED_CELL`]). A tap on cell `index`
/// sends `tap(index)`.
///
/// The cells take taps and never XPUI's focus: the screen's selection, which
/// the keys move from the books to the bar, marks one. They are a grid of
/// one row, which builds one cell's views at a time and takes the taps as
/// one region.
pub struct NavBar<M> {
    selected: Option<usize>,
    tap: fn(usize) -> M,
}

impl<M> NavBar<M> {
    /// The bar, with `selected` marked, when a cell is, sending `tap(index)`
    /// for a tap on a cell.
    pub fn new(selected: Option<usize>, tap: fn(usize) -> M) -> Self {
        NavBar { selected, tap }
    }
}

impl<M: Clone + 'static> View<M> for NavBar<M> {
    fn body(self) -> impl View<M> {
        let cells = Grid::new(NAV_CELLS, NAV_CELLS, |cell| {
            NavCell::new(&NAV[cell.index], cell.selected)
        })
        .selection(self.selected)
        .on_cell_tap(self.tap);
        VStack::new(0)
            .push(Divider::new().ink(Ink::LightGrey))
            .push(cells)
    }
}

/// One cell: its icon over its label, centred in its share of the bar, on
/// a light grey band inside the share when `selected`.
struct NavCell {
    cell: &'static Destination,
    selected: bool,
}

impl NavCell {
    fn new(cell: &'static Destination, selected: bool) -> Self {
        NavCell { cell, selected }
    }
}

impl<M: 'static> View<M> for NavCell {
    fn body(self) -> impl View<M> {
        let share = NATURAL
            .max_width(INFINITY)
            .height(NAV_HEIGHT - 1)
            .alignment(Alignment2D::TOP);
        VStack::new(NAV_LABEL_GAP)
            .align(Alignment::Center)
            .push(
                // As wide as the cell, so the icon is centred in it and not
                // in the label's width: one rounding, as in the original.
                Image::new(self.cell.icon, ICON_SIZE, ICON_SIZE).frame(NATURAL.max_width(INFINITY)),
            )
            .push(Text::new(self.cell.label).font(Font::ui_small()))
            .padding_edges(Edges::TOP, NAV_ICON_TOP)
            .frame(share)
            .selected_in(self.selected, SELECTED_CELL)
    }
}
