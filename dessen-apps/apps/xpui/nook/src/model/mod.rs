//! The game, as plain data: the shelf and its rules (`board`), a game in
//! play and what its screen says about it (`game`), the sizes the
//! bookcase and the help page's pictures are drawn at (`layout`), and how a
//! sentence is set in lines (`lines`).
//!
//! Nothing here draws or reaches the device: it uses `core` alone, so the
//! tests in each file run on the desktop, in the app's unit crate
//! (tests/unit, `make unit`).

pub mod board;
pub mod game;
pub mod layout;
pub mod lines;
