//! The screen's sizes: the C original's values (dessen's `apps/hello.c`),
//! kept as they were.

/// From the left of the screen to the words (the original's x).
pub const LEFT: i32 = 40;
/// From the top of the screen to the top of the first line (its first y).
pub const TOP: i32 = 60;
/// From the top of one line to the top of the next (100 - 60): the most a
/// line takes, unless the font's line is taller.
pub const LINE_PITCH: i32 = 40;
