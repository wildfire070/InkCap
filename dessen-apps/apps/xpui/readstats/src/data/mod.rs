//! The data: what the app reads from the reader and the network.
//!
//! - `log`: the reading session log, streamed and tallied into `Stats`;
//! - `clock`: today and the time zone, from the reader's clock;
//! - `book`: the book being read, from the recents shelf, and its cover;
//! - `sync`: the import of the history kept on CrossPoint Sync.

pub(crate) mod book;
pub(crate) mod clock;
pub(crate) mod log;
pub(crate) mod sync;
