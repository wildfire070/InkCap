//! The minimal launcher's model (`menu.rs`) and what it asks of the reader
//! (`board.rs`), against dessen-host, the SDK's stand-in.
#![allow(dead_code)]

/// The device the app's files call: dessen-host here.
use dessen as device;

#[path = "../../../src/menu.rs"]
mod menu;

#[path = "../../../src/board.rs"]
mod board;

#[cfg(test)]
mod tests;
