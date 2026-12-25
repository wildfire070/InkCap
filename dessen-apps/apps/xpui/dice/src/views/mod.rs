//! The views: the screen's parts, each a small component that takes ready
//! data and only turns it into pixels.
//!
//! - `dice_grid`: the seven dice to pick from, in rows;
//! - `die_cell`: one die, its picture over its name;
//! - `die_art`: a die's picture, drawn on a canvas;
//! - `roll_panel`: the roll, its number in big digits and the rolls before;
//! - `styles`: the sizes, the C original's values.

mod dice_grid;
mod die_art;
mod die_cell;
mod roll_panel;
pub mod styles;

pub use dice_grid::DiceGrid;
pub use die_art::DieArt;
pub use die_cell::DieCell;
pub use roll_panel::RollPanel;
