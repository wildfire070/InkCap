# Apps built with xpui

[`apps/xpui/`](../apps/xpui) holds Rust versions of hello, dice, Lights Out,
Sudoku and the three home launchers (minimal, Recents and Reading Stats),
plus Book Nook, a touch-only shelf puzzle that exists only here, written against
[xpui](https://github.com/XPUI-Framework/xpui-framework) and drawn through its
dessen backend, `xpui-dessen` (in xpui-backends). dessen's C apps stay; these
are parallel versions. A screen is a type with `body()` and `update()`; XPUI lays
it out, draws the header, moves focus and routes taps, and the backend turns
each dessen event into the input XPUI polls. Button hints are the host's: the
backend keeps `hint_height` clear and hands each action's label to
`dsn_button_hints`, and the host draws them as its own screens do. A touch
board reports no band, so it shows no hints and its content keeps that space.

```rust
#![no_std]
#![no_main]
#![forbid(unsafe_code)]

use xpui::{App, NavigationScreen, Screen, Text, View, vstack};

xpui_dessen::heap!(1024);
xpui_dessen::stack!(2560);

struct Hello;

impl Screen for Hello {
    type Message = ();
    fn title(&self) -> Option<&'static str> { Some("Hello") }
    fn body(&self) -> impl View<()> {
        NavigationScreen::new(vstack![16; Text::new("Hello from xpui")])
    }
    fn update(&mut self, _message: ()) {}
}

fn app() -> App {
    App::new(Hello)
}

xpui_dessen::main!(app); // returns when Back leaves the screen
```

**An app needs no `unsafe`.** `xpui_dessen::main!` writes the entry point the
image's `_start` calls (a plain `dessen` app uses `dessen::main!(run)` for
the same), installs the backend and runs the app, so every app in
`apps/xpui/` carries `#![forbid(unsafe_code)]`.
State too big for the stack and with no reason to be on the heap goes in a
`dessen::ConstStaticCell`, which hands out `&'static mut` to its value once:

```rust
static STATS: dessen::ConstStaticCell<Stats> = dessen::ConstStaticCell::new(Stats::ZERO);
let stats: &'static mut Stats = STATS.take().expect("taken once");
```

The apps build with `--cfg xpui_static_host` (in `apps/xpui/.cargo/config.toml`):
xpui then calls the backend through named functions instead of a table of
function pointers, so the linker drops every host method an app never calls
(hello keeps 24 of 43). Without it every image carried all of them, about
7 KB.

Taps on the desktop runner need a board with touch: `DESSEN_BOARD=both`
(or `touch`), since the default board has keys only and drops `t<x>,<y>;`.

`make` builds all eight into `build/<name>_xpui.bin`, each from its own
folder as `dsn build` does, so its `.cargo/config.toml` applies and the image
is the same, byte for byte. `make check` checks each on dessen's runner, the
launchers with the same checks as their C and Rust versions, and `make test`
adds the screen and unit tests; `make sd` stages them. Cargo fetches xpui, its dessen backend and the dessen SDK from git the
first time, so that build needs the network.

Each app asks only for the memory it uses, which matters on an ESP32-C3: the
firmware needs the whole block in one piece of internal RAM, and on dessen the
code is RAM too, since the VM loads the whole image. Each app's `main.rs` sets
its heap with `xpui_dessen::heap!` and its stack with `xpui_dessen::stack!`,
from the peaks `dsn check` measures: it runs every walk of the app's screen
tests on the release image, one step at a time, and keeps the most heap and
the most stack any step used (`dsn test --peaks` shows them walk by walk).
Each gets at most 50 % more than its peak, rounded up to 256 bytes, and
never less than `dsn check` accepts. In numbers: a multiple of 256 B, at least
the peak plus 10 % and at most the peak plus 50 % (dice's heap peaks at
1,384 B, so 1,536 B to 2,048 B; it gets 2,048 B). That is `dsn check`'s rule:

- less than 10 % over the peak fails;
- more than 50 % over it warns, unless the test build, which reports what it
  draws and runs in the same room, needs it (its own peak plus 10 %).

`make peaks` measures the peaks on dessen's runner too, with covers at full
size, and `make sizes` prints what each image asks for. `APP_MEM=65536` makes
the link fail for an app past the 64 KB every dessen app must fit in; an app
without PSRAM asks for at most 61,440 B, what every board gives.

What each app asks for now, its image (code and data), and the heap and
stack it sets aside, each with the peak `dsn check` measures:

| App | Asks for | Image | Heap (peak) | Stack (peak) |
|---|---|---|---|---|
| hello | 18,912 B | 16,920 B | 512 B (352 B) | 1,280 B (928 B) |
| dice | 36,032 B | 32,124 B | 2,048 B (1,384 B) | 1,536 B (1,168 B) |
| lightsout | 27,680 B | 24,660 B | 1,280 B (912 B) | 1,536 B (1,040 B) |
| minimal | 33,168 B | 26,056 B | 4,864 B (3,360 B) | 2,048 B (1,492 B) |
| sudoku | 43,504 B | 35,248 B | 2,048 B (1,464 B) | 5,888 B (4,520 B) |
| nook (Book Nook) | 61,088 B | 53,312 B | 3,584 B (2,552 B) | 3,840 B (2,580 B) |
| home (Recents) | 60,000 B | 41,108 B | 15,872 B (11,376 B) | 2,816 B (1,984 B) |
| readstats (PSRAM) | 107,040 B | 78,460 B | 21,248 B (15,016 B) | 4,352 B (3,276 B) |

About 15 KB of every image is XPUI itself, its dessen backend and the chrome
it draws; hello's own code is a few hundred bytes. What keeps the rest small:

- **No `format!`.** It links Rust's formatting machinery, 3 to 5 KB of every
  image that uses it. `xpui::join!("Level ", level)` puts words and numbers
  together without it.
- **No interaction per cell.** XPUI keeps 48 bytes for each one, so an
  `xpui::CellGrid` declares one for the whole board and works out the cell
  from where the tap landed.
- **No 64-bit division.** It is a library routine on RV32, over a kilobyte;
  the chrome scales its bars with a 32-bit long division instead, and the
  apps keep their own arithmetic in 32 bits.
- **Images go to the firmware as they are.** xpui's 1-bit images are already
  dessen's `DSN_BITMAP_MASK` format, so the backend passes the app's bytes
  straight to `dsn_bitmap`, with no copy.
- **One buffer per cover.** `xpui_dessen::library::cover` sizes its buffer
  from the height asked for (a cover three quarters as wide as it is tall at
  most) and makes the image in the buffer it was read into, so a cover never
  needs room for two copies of itself.
- **Reading Stats keeps titles in the log.** Its tally of 64 books holds each
  title's offset in the session log, and reads back only the three it shows.

Things to know:

- **Back on the root screen ends the app.** A home launcher keeps its root
  screen with `App::keep_root()` instead, as `minimal` does, or claims Back
  in `on_key`: Recents opens Files with it.
- **Covers load before the page draws.** The C Recents shows a page, then pops
  each cover in on its own redraw; XPUI only repaints after an event, so the
  XPUI version fetches a page's covers first (slow only the first time the
  firmware decodes one).
- **Custom drawing is a `View`.** The puzzles draw their boards with
  `xpui::CellGrid`, which sizes square cells to the space given, paints each
  through one closure and sends `on_cell_tap(index)` for a tap;
  `xpui::SegmentDigits` draws seven-segment numbers.
- **Keys reach the screen first** through `on_key`, so a game can claim Up,
  Down and Confirm for its cursor. `xpui::grid::step` moves a cursor: on a
  board with Left and Right, those along a row and Up and Down by a row;
  without them, Up and Down through every cell.
- **Clipping is real** through `dsn_set_clip`, so a `ScrollView` stays inside
  its frame. A dialog's dimmed backdrop uses `DSN_SCRIM`, and dims only where
  the firmware's renderer supports it.
- **The apps build from git:** xpui, xpui-chrome and xpui-backends, each
  from its `main` branch, and the dessen SDK from dessen's `master`. To build
  against local checkouts instead, copy `.cargo/local.toml.example` to
  `.cargo/local.toml` (git ignores it) and fix its paths: `.cargo/config.toml`
  includes it when it exists. A patch only
  replaces a branch that is on the remote, so push a branch before patching it.
