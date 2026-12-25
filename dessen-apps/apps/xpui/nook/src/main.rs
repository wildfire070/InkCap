//! Book Nook: a bookcase of cubbies, some holding books. Give every book a
//! plant in a cubby beside it, with no two plants touching; the numbers say
//! how many plants each row and column holds. Every shelf is generated on the
//! device and has exactly one answer. Touch only: tap a cubby for a plant,
//! again to cross it out, again to clear it; New deals another shelf and ?
//! says how to play. See README.md.
//!
//! The modules, from the data to the screen:
//! - `model`: the shelf and its rules, a game in play and the sizes it is
//!   drawn at (unit-tested);
//! - `views`: the screens' parts and the game's art, which only draw what
//!   they are given;
//! - `screen`: the two screens, their state and what taps do.

#![no_std]
#![no_main]
#![forbid(unsafe_code)]

extern crate alloc;

#[cfg(feature = "inspect")]
mod inspect;
mod model;
mod screen;
mod views;

use xpui::App;

// Peaks measured on the VM over three shelves, the help page and New's
// question, at every size: heap 2,552 B (3,016 B in the test build) and stack
// 2,580 B. Each gets at most 50 % more, rounded up to 256 bytes, as
// docs/xpui-apps.md says. See README.md.
xpui_dessen::heap!(3584);
xpui_dessen::stack!(3840);

fn app() -> App {
    App::new(screen::Nook::new())
}

xpui_dessen::main!(app);
