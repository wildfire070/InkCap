//! The dice app's model (`model/dice.rs`): the dice, the rolls and the words
//! the screen shows for them, against dessen-host, the SDK's stand-in.
#![allow(dead_code)]

extern crate alloc;

/// The device the app's model calls: dessen-host here.
use dessen as device;

#[path = "../../../src/model/dice.rs"]
mod dice;

#[cfg(test)]
mod tests;
