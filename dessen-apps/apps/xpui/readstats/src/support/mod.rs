//! Small helpers that know nothing of reading stats.
//!
//! - `bytes`: a fixed byte buffer, filled by appending;
//! - `json`: just enough JSON to read a number or a string from a line;
//! - `format`: durations and day counts as text ("5h 45m", "2 days").

pub(crate) mod bytes;
pub(crate) mod format;
pub(crate) mod json;
