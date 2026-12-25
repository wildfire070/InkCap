//! A part of a whole, as the bars show it.

use core::num::NonZeroU32;

/// A part of a whole, kept as both so that a view scales it to its pixels
/// exactly. Never a zero whole, which also lets `Option<Share>` take no
/// more room than a `Share`.
#[derive(Clone, Copy)]
pub struct Share {
    part: u32,
    whole: NonZeroU32,
}

impl Share {
    /// `part` of `whole`; a whole of 0 counts as 1.
    pub fn new(part: u32, whole: u32) -> Share {
        Share {
            part,
            whole: NonZeroU32::new(whole).unwrap_or(NonZeroU32::MIN),
        }
    }

    /// The part, for a bar that measures it against the whole itself.
    pub fn part(self) -> u32 {
        self.part
    }

    /// The whole, never zero.
    pub fn whole(self) -> u32 {
        self.whole.get()
    }

    /// Its length out of `length` pixels.
    pub fn of(self, length: i32) -> i32 {
        (self.part * length.max(0) as u32 / self.whole) as i32
    }
}
