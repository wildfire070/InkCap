# Recents

The reader's home screen, as an app. Your recent books with their covers and
how far you've read them, up to eight rows a page, over a bar that opens the
reader's own screens. All of it in **60 kilobytes of memory**, code, heap
and stack together, on an ESP32-C3 with no PSRAM.

<p>
  <img src="tests/golden/home_xpui/covers.png" width="240" alt="Recents at 480x800, with covers">
  <img src="tests/golden/home_xpui/covers@552x768.png" width="240" alt="Recents on the EEGO A4, four books a page">
  <img src="tests/golden/home_xpui/full@528x792.png" width="240" alt="Recents on the Xteink X3, keys only, no covers">
</p>

It is a [dessen](https://github.com/Free-Ink/dessen) app: a RISC-V program the
reader's firmware runs in a sandbox, from the SD card. It is written in Rust on
[XPUI](https://github.com/XPUI-Framework/xpui-framework), a UI
Framework for e-paper. Its manifest, [`app.json`](app.json), says
`"home": true`, so CrossPoint can run it instead of its own home screen.

## In numbers

| | |
|---|---|
| Memory asked for | 60,000 B of the 61,440 B every board gives: runs on the X3 and X4 |
| Image | 41,108 B, of which Recents' own code is 3.5 KB and XPUI's 26.8 KB |
| Heap | peaks at 11,376 B of 15,872, with eight rows of covers at 1072x1448 |
| Stack | peaks at 1,984 B of 2,816 |
| Source | about 750 lines of Rust |
| Tests | 70 walks with 114 checks, run 200 times at six sizes; 38 unit tests |

A shelf of 12 books and one of 120 take the same heap (see below).

## Using it

| | |
|---|---|
| **Up / Down** | The row before or after. The page turns past either end; past the shelf's ends the selection goes on through the bar (Files … Settings), wrapping, as on CrossPoint's own home. |
| **Left / Right** | As Up and Down. |
| **Confirm** | Opens the book, or the selected cell of the bar. |
| **Back** | Opens Files. |
| **Swipe up / down** | The next or the previous page. |
| **Tap** | Selects a row or a cell, shows it, then opens it. |

A page holds what the screen has room for: two books at 800x480, four at
552x768, five at 480x800 and 528x792, seven at 1448x1072, eight at 1072x1448.
Each row shows the reader's progress ("37%"). A book never opened says
"Not started": the reader reports -1 until it has shown a book's first page.
With no books, Files is selected and the keys go round the bar. A swipe up
looks for books again.

Two things differ from dessen's C original, `apps/home.c`. The keys reach the
bar, so keys-only boards like the X3 can use it, and a book never opened is
told apart from one opened at 0%.

## How it works

```
src/main.rs        heap!, stack!, and the start: how many rows fit this screen
src/layout.rs      the original's sizes, as plain numbers
src/data/shelf.rs  the reader: one book's record, cover and progress; opening things
src/model/         a record's fields, a row's ready data, the shelf's paging and selection
src/screen.rs      Recents: its body, what each key, swipe and tap asks for, update
src/views/         the heading, the list, a row, the empty shelf, the bar, the styles
```

- **Model and views.** The model works out every step: where Down goes from
  any row or cell (`Shelf::next`, a flat `Step`), a row's progress figure,
  "Not started". The views only compose XPUI components (`Grid`, `HStack`,
  `ProgressView`, `selected_in`) and never say where anything goes. The model
  is unit-tested on the computer, and the views by screen tests.
- **Memory follows the page, not the shelf.** Books are read one record at a
  time, onto the stack. A row keeps only what it shows: its title and author,
  cut to fit, the figure, and the cover (832 B at most). Paths aren't kept,
  since opening a book reads its record again. The page on the screen is let
  go before the next one is read. The list and the bar are `Grid`s, which
  build one cell's views at a time, so eight rows of covers fit in the heap.
- **Selection is app state.** The selection is the screen's own data, not
  XPUI's focus. One selection walks the books and then the bar, and every
  board shows it, as a light grey band.
- **Smaller code.** [`.cargo/config.toml`](.cargo/config.toml) builds with
  LLVM's lower inlining threshold, so XPUI's generic code is called rather
  than copied (−0.9 KB).

## Build, run, test

Everything Recents is made of is in this folder, so these run from here (the
repository's [README](../../../README.md) lists the tools):

```sh
dsn build                     # build/home_xpui.bin and the card folder
dsn run --board x4            # on CrossPoint's firmware, in an emulator
dsn test                      # the screen tests
dsn check                     # manifest, settings, goldens, memory budget
dsn report --peaks            # bytes, memory, the largest functions; peaks
cd tests/unit && cargo test   # the unit tests
```

- **Screen tests** ([`tests/home_xpui.scenarios`](tests/home_xpui.scenarios))
  walk every key path, page turn, launch and tap, on shelves of 0, 3, 12 and
  120 books ([`tests/fixtures/`](tests/fixtures)). They run with covers and
  without, at every size from 480x800 to 1448x1072. The goldens are kept at
  480x800, at the EEGO A4's 552x768 and at the Xteink X3's 528x792 (keys only,
  no covers).
- **Unit tests** ([`tests/unit`](tests/unit)) cover the paging, the
  selection's loop through the bar, reading records (short, damaged, broken)
  and the progress figure.
