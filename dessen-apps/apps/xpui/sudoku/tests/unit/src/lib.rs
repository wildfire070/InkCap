//! Sudoku's model (`model/`): the board, the puzzle generator, a game in
//! play and the screen's sizes, against dessen-host, the SDK's stand-in.
#![allow(dead_code)]

/// The device the app's model calls: dessen-host here.
use dessen as device;

#[path = "../../../src/model/mod.rs"]
mod model;

#[cfg(test)]
mod tests;
