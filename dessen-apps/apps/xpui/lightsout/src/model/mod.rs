//! The model: the game's state and rules, plain data with no drawing, so the
//! unit tests (apps/xpui/lightsout/tests/unit) run it on the desktop.
//!
//! - `board`: the lights and what pressing one does, and each level's start;
//! - `game`: a game in play: the board, the cursor, the moves and the level.

pub mod board;
pub mod game;
