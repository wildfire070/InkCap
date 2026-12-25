//! The home launcher's code that draws nothing and never reaches the
//! reader: the page arithmetic (`layout`) and the model (a book's record,
//! its row, and the paging of the shelf), each by its path in the app.
// The app's views use what these files make public, and only the tests use
// it here.
#![allow(dead_code, unused_imports)]

extern crate alloc;

#[path = "../../../src/layout.rs"]
mod layout;
#[path = "../../../src/model/mod.rs"]
mod model;

#[cfg(test)]
mod tests;
