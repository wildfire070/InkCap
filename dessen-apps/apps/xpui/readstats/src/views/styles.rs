//! The looks the screen shares between its parts.

use xpui::{BoxStyle, Ink, ProgressBarStyle, Shape};

use crate::views::sizes::CARD_RADIUS;

/// How far something is read: a light grey capsule, the part read black
/// over it, with no outline. The book card's progress and Most read's
/// shares, as the reader draws its own reading bars.
pub const READ_BAR: ProgressBarStyle = ProgressBarStyle::filled()
    .track(Ink::LightGrey)
    .fill(Ink::Black)
    .shape(Shape::Capsule)
    .no_stroke();

/// A section's box: the theme's outline, its corners as round as the book
/// card's. Every `GroupBox` and `StatTile` on the screen.
pub const SECTION: BoxStyle = BoxStyle::themed().radius(CARD_RADIUS);
