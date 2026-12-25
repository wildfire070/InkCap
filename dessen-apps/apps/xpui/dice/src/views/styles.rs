//! The screen's sizes: the C original's values (dessen's `apps/dice.c`),
//! kept as they were. A gap is the room between the foot of one thing and
//! the top of the next, worked out from the original's positions for its
//! 18 px line of small text.

/// Above the caption, left of every line of text, and either side of the
/// dice (`MARGIN`). A line of text runs on to the screen's right edge.
pub const MARGIN: i32 = 16;
/// Between the caption and the dice: the dice start 56 px from the top
/// (`GRID_Y`).
pub const CAPTION_GAP: i32 = 22;
/// Each side of a die in its cell: a die is its cell's width less 16 px.
pub const DIE_INSET: i32 = 8;
/// Between a die and its name: the name starts 12 px above the cell's foot.
pub const NAME_GAP: i32 = 4;
/// Between a die's name and the row of dice under it: a row is a cell's
/// width and 28 px tall (`LABEL_H`).
pub const ROW_GAP: i32 = 22;
/// Between the last die's name and the result, which starts 12 px below
/// the last row.
pub const RESULT_GAP: i32 = 34;
/// Between the result's line and the big number: the number starts 44 px
/// below the line's top.
pub const NUMBER_GAP: i32 = 26;
/// Between the big number and the line of past rolls.
pub const HISTORY_GAP: i32 = 20;
/// Kept free under the line of past rolls: the number is at most as tall as
/// the screen leaves 130 px under the result's top for the lines and gaps.
pub const BOTTOM_ROOM: i32 = 48;
/// The number is sized as five digits would be, so a digit is at most a
/// sixth of the screen's width.
pub const NUMBER_DIGITS: u8 = 5;

/// A die's outline. The original asks for 2 px, which the firmware's line
/// draws 3 px wide; XPUI's pen draws the width it is given, so 3 keeps the
/// look the original has on a reader.
pub const OUTLINE: i32 = 3;
/// The selected die's outline: the original's only selection mark.
pub const SELECTED_OUTLINE: i32 = 5;
/// The lines across a die's faces.
pub const FACET: i32 = 1;
