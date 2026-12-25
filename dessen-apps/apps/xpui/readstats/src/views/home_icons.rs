//! The icons for the firmware's own screens, the last thing on the pages.

use xpui::prelude::*;
use xpui::{Alignment, Alignment2D, Font, Image, InputMask, Rectangle, RoundedRectangle};

use crate::views::glyphs::{GLYPH, GLYPHS, TILE, TILE_RADIUS};
use crate::views::sizes::GAP;

/// A firmware screen an icon opens.
pub struct HomeScreen {
    pub label: &'static str,
    /// Its `DSN_HOME_*` number, for `dsn_open_home`.
    pub home: i32,
}

/// The icons, in the order of `GLYPHS`.
pub const HOME_SCREENS: [HomeScreen; 6] = [
    HomeScreen {
        label: "Library",
        home: dessen::DSN_HOME_LIBRARY,
    },
    HomeScreen {
        label: "Files",
        home: dessen::DSN_HOME_FILES,
    },
    HomeScreen {
        label: "OPDS",
        home: dessen::DSN_HOME_OPDS,
    },
    HomeScreen {
        label: "Plugins",
        home: dessen::DSN_HOME_PLUGINS,
    },
    HomeScreen {
        label: "Transfer",
        home: dessen::DSN_HOME_TRANSFER,
    },
    HomeScreen {
        label: "Settings",
        home: dessen::DSN_HOME_SETTINGS,
    },
];

/// The glyphs, kept in the image for an `Image` to borrow.
static ICONS: [[u8; GLYPH_BYTES]; 6] = GLYPHS;
const GLYPH_BYTES: usize = (GLYPH * GLYPH / 8) as usize;

/// Six icons, in one row when `wide`, else two rows of three. A tap on one,
/// or Confirm, sends `open(index)`.
///
/// Without `open` it is the icons' room and nothing in it: the first page
/// keeps that room under its cards, so that every page is cut to the same
/// height, and lays the book card over it.
pub struct HomeIcons<M> {
    pub wide: bool,
    pub open: Option<fn(usize) -> M>,
}

impl<M: Clone + 'static> View<M> for HomeIcons<M> {
    fn body(self) -> impl View<M> {
        let across = if self.wide { 6 } else { 3 };
        let open = self.open;
        let rows = HOME_SCREENS
            .chunks(across)
            .enumerate()
            .map(move |(row, screens)| {
                let icons = screens.iter().enumerate().map(move |(column, screen)| {
                    let index = row * across + column;
                    let icon = open.map(|open| HomeIcon {
                        glyph: &ICONS[index],
                        label: screen.label,
                        open: open(index),
                    });
                    let cell = match icon {
                        Some(icon) => Either::First(icon),
                        None => Either::Second(IconRoom),
                    };
                    // An equal share of the row, whatever the label.
                    cell.frame(NATURAL.min_width(0).max_width(INFINITY))
                });
                HStack::new(0).extend(icons)
            });
        VStack::new(GAP).extend(rows)
    }
}

/// Between a tile and its label.
const LABEL_GAP: i32 = 6;

/// One icon: a white glyph on a black rounded tile, its label under it.
/// The tile is the control, ringed while it has the focus; a tap on the
/// label opens the screen too, without being a second stop for the keys.
struct HomeIcon<M> {
    glyph: &'static [u8],
    label: &'static str,
    open: M,
}

impl<M: Clone + 'static> View<M> for HomeIcon<M> {
    fn body(self) -> impl View<M> {
        // An image draws its clear bits in ink, and a glyph's are its
        // background: on a white square, they leave the glyph white.
        let tile = ZStack::new()
            .align(Alignment2D::CENTER)
            .push(
                RoundedRectangle::new(TILE_RADIUS)
                    .fill(Ink::Black)
                    .frame(NATURAL.width(TILE).height(TILE)),
            )
            .push(
                Rectangle::new()
                    .fill(Ink::White)
                    .frame(NATURAL.width(GLYPH).height(GLYPH)),
            )
            .push(Image::new(self.glyph, GLYPH, GLYPH))
            .on_tap(self.open.clone())
            .focus_ring()
            .shape(Shape::Rounded(TILE_RADIUS));
        let label = Text::new(self.label)
            .font(Font::ui_small())
            .on_tap(self.open)
            .accepting(InputMask::TAP);
        VStack::new(LABEL_GAP)
            .align(Alignment::Center)
            .push(tile)
            .push(label)
    }
}

/// An icon's room, blank: a tile's height, the gap and a label's line.
struct IconRoom;

impl<M: 'static> View<M> for IconRoom {
    fn body(self) -> impl View<M> {
        let height = TILE + LABEL_GAP + Font::ui_small().line_height();
        Spacer::new().frame(NATURAL.height(height))
    }
}
