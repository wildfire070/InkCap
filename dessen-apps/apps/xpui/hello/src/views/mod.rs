//! The views: the screen's parts, each a small component that takes ready
//! data and only turns it into pixels.
//!
//! - `greeting`: the lines of text, from the top-left of the screen;
//! - `styles`: the sizes, the C original's values.

mod greeting;
mod styles;

pub use greeting::Greeting;
