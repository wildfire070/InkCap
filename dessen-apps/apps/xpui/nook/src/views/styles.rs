//! The help page's spacing, as nook has always set it: each picture row
//! after its mark, pieces of shelf side by side, the rules under them.

/// The band a mark (the tick or the cross) stands in, before its row.
pub const MARK_BAND: i32 = 32;
/// From the mark's band to the first piece of shelf.
pub const MARK_GAP: i32 = 12;
/// Between two pieces of shelf in a row.
pub const PIECE_GAP: i32 = 14;
/// Between the two rows of pictures.
pub const ROW_GAP: i32 = 16;
/// From the pictures to the rules under them.
pub const RULES_GAP: i32 = 18;
/// Above the pictures, past the room the screen keeps under the bar's
/// rule: together 14 px under the rule, as nook has always set it.
pub const PAGE_TOP: i32 = 5;
