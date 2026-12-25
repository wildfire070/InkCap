//! Reading Stats, an XPUI home launcher: cards built from the firmware's
//! reading session log (`/.crosspoint/reading_sessions.jsonl`, one JSON
//! object per line; see crosspoint-reader `src/sync/ReadingSessionLog.h`),
//! the book being read, and icons for the firmware's own screens.
//!
//! The first page is the summary and the heatmap, with the book being read
//! pinned to its foot; the other cards flow over the pages after it, cut by
//! XPUI's `PagedView`, with the icons pinned to the foot of each. Swipes, a
//! tap on empty space, or Down on a reader with keys turn the page; Back
//! returns to the first page, and on the first leaves. With an empty log
//! and a CrossPoint Sync account set up, the first page offers to import
//! the account's history. See README.md.
//!
//! The modules, from the data to the screen:
//! - `support`: small helpers that know nothing of reading stats;
//! - `data`: what is read from the reader and the network (the log, the
//!   clock, the book, the import);
//! - `model`: what the cards show, made ready from the data;
//! - `views`: the screen's parts, which take the model and only draw it;
//! - `screen`: the screen, its state and what input does to it.

#![no_std]
#![no_main]
#![forbid(unsafe_code)]

extern crate alloc;

mod data;
mod model;
mod screen;
mod support;
mod views;

use xpui::{App, SelectionStyle};

use crate::data::{clock, log, sync};
use crate::screen::{Msg, ReadStats};
use crate::views::sizes::Sizes;

// The most the app uses, measured on the VM (covers at full size, screens up
// to 1448x1072, keys, swipes and the import): heap 15,016 B, stack 3,276 B.
// Each gets at most 50 % more, rounded up to 256 bytes, as docs/xpui-apps.md
// says. README.md has what that means for boards without PSRAM.
xpui_dessen::heap!(21248);
xpui_dessen::stack!(4352);

fn app() -> App {
    let clock = clock::Clock::read();
    let stats = log::Stats::new(clock.today);
    stats.load(clock.valid);

    // Import only into a missing or empty log: one with any lines is this
    // reader's own history.
    let empty = stats.sessions == 0 && stats.error == 0 && log::is_empty();
    let account = if empty { sync::Account::load() } else { None };

    let sizes = Sizes::measure::<Msg>();
    // The focus is a ring round the control, as CrossPoint's own home draws it.
    App::new(ReadStats::new(stats, clock, sizes, account)).selection_style(SelectionStyle::ring())
}

xpui_dessen::main!(app);
