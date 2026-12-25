//! Recents, a home launcher: the books you opened last, then the ones you
//! added, a page at a time, each with its cover and how far it is read,
//! over a bar of the reader's own screens. It is the Rust version of
//! dessen's `apps/home.c`, and looks as that one does. See README.md.
//!
//! The modules, from the data to the screen:
//! - `layout`: the original's sizes, and how many books a page holds;
//! - `data`: the shelf and the covers, read from the reader, and opening;
//! - `model`: the page's rows made ready to draw, and the paging;
//! - `views`: the screen's parts, which only draw what they are given;
//! - `screen`: the screen, its state and what input does.

#![no_std]
#![no_main]
#![forbid(unsafe_code)]

extern crate alloc;

mod data;
mod layout;
mod model;
mod screen;
mod views;

use xpui::{App, Renderer};

// Measured with the runner's paint method on every screen (480x800 to
// 1072x1448), every board, with keys (round the books and the bar), swipes
// and taps, an empty shelf, and shelves of 3, 12 and 120 books with the
// longest records and covers: the heap peaks at 11,376 B (eight rows at
// 1072x1448), the stack at 1,984 B (a tap). Each gets at most 50 % more,
// rounded up to 256 bytes, as docs/xpui-apps.md says. The runner's covers
// are the largest `library::cover` takes (three quarters as wide as tall,
// 832 B), so a real one is never bigger.
xpui_dessen::heap!(15872);
xpui_dessen::stack!(2816);

fn app() -> App {
    let screen = Renderer::screen_size();
    let per_page = layout::books_per_page(screen.height);
    App::new(screen::Recents::new(
        per_page,
        layout::words_room(screen.width),
    ))
}

xpui_dessen::main!(app);
