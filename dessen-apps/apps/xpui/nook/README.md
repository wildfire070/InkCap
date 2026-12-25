# Book Nook

A logic puzzle on a bookcase: give every book a potted plant of its own, in
the cubby beside it, with no two plants touching. Every shelf is dealt on the
device with exactly one answer, and the whole game asks for **61,088 bytes
of memory**, 352 B under what a board without PSRAM gives.

<p>
  <img src="tests/golden/nook_xpui/root.png" width="240" alt="Book Nook at 480x800: shelf 1, six cubbies square, no plants yet">
  <img src="tests/golden/nook_xpui/solved@552x768.png" width="240" alt="Book Nook on the EEGO A4: shelf 1 solved, Shelf Complete and Next Shelf">
  <img src="tests/golden/nook_xpui/help.png" width="240" alt="How to Play: a right and a wrong picture, and the four rules">
</p>

It is a [dessen](https://github.com/Free-Ink/dessen) app: a RISC-V program the
reader's firmware runs in a sandbox, from the SD card. It is written in Rust on
[XPUI](https://github.com/XPUI-Framework/xpui-framework), a UI Framework for
e-paper. Its manifest, [`app.json`](app.json), says `"requires": ["touch"]`:
the cubbies are played by tapping them, so it runs only on boards with a
touchscreen.

## In numbers

| | |
|---|---|
| Memory asked for | 61,088 B of the 61,440 B every board gives; it needs touch, so not the X3 or X4 |
| Image | 53,312 B, of which Book Nook's own code is 12.2 KB and XPUI's 31.5 KB |
| Heap | peaks at 2,552 B of 3,584 |
| Stack | peaks at 2,580 B of 3,840 |
| Source | about 1,660 lines of Rust, 730 of them the model |
| Tests | 26 walks with 158 checks, run 38 times at four sizes; 17 unit tests |

## Using it

| | |
|---|---|
| **Tap a cubby** | A plant, then a cross, then empty again. A book stays as it is. |
| **+** (New) | Deals the shelf again; with anything on it, asks first. |
| **?** | How to Play: a right and a wrong picture, and the rules. |
| **Next Shelf** | Under a solved shelf: the next one. |
| **Back** | From How to Play or the question, back to the shelf as it was. |

Shelf 1 is six cubbies square; each next shelf is a size larger, up to
eight. The numbers along the top and the left say how many plants each
column and row holds: a number is outlined while its line needs more,
solid once it has as many, and grey with too many. A plant touching another
wears a `!`. The line under the bookcase says the most useful thing about
the shelf as it stands, from "Tap a cubby to place a plant." to "A book has
no plant beside it.", until every plant is placed and it says
**Shelf Complete!** beside **Next Shelf**. New's question, **Start a New
Shelf?**, is a page of its own: **New Shelf** or **Keep Playing**.

## How it works

```
src/main.rs        heap!, stack!, and the start
src/model/         the shelf, its rules and the dealer; a game; sizes; lines
src/screen.rs      Nook: the shelf, How to Play and New's question
src/views/         the bookcase, the numbers, the line, the help page
src/views/art/     cubbies, books, plants, the case and the marks, drawn
src/inspect.rs     test builds only: what the bookcase tells the screen tests
```

- **One answer, dealt on the device.** `board::shelf` drops plants on random
  cubbies that touch no other, puts a book beside each, and deals again
  until the numbers allow no second answer.
- **The model is plain Rust.** Everything the screen shows, from each
  number's state to the hint, is worked out in [`src/model/`](src/model),
  which uses `core` alone, so its tests run on the computer with no XPUI
  ([`tests/unit`](tests/unit) includes it).
- **One screen type for three pages.** The shelf, How to Play and the
  question are one `Nook` enum, so they share one copy of XPUI's screen
  code. The question shares the game with the shelf through an
  `Rc<Cell<Game>>`.
- **A grid of cubbies is one view.** XPUI's `CellGrid` paints every cubby
  from one function and turns a tap into its index, and the numbers are
  XPUI `Badge`s, whose states give the outlined, solid and grey looks.

## Build, run, test

Everything Book Nook is made of is in this folder, so these run from here
(the repository's [README](../../../README.md) lists the tools):

```sh
dsn build                     # build/nook_xpui.bin and the card folder
dsn run --board x4pro         # on CrossPoint's firmware, in an emulator
dsn test                      # the screen tests
dsn check                     # manifest, settings, goldens, memory budget
dsn report --peaks            # bytes, memory, the largest functions; peaks
cd tests/unit && cargo test   # the unit tests
```

- **Screen tests** ([`tests/nook_xpui.scenarios`](tests/nook_xpui.scenarios))
  walk the shelf, a plant, New's question with both answers and Back, How to
  Play and both ways back, a solved shelf and the next one. Every element the
  test build reports is checked on every screen, at 480x800, 800x480,
  552x768 and 1448x1072. The goldens are kept at 480x800 and at the EEGO
  A4's 552x768.
- **Unit tests** live in the model's files, run by
  [`tests/unit`](tests/unit): the rules, shelves with one answer, the hint,
  the numbers' states, the cubbies, a solved shelf and the next, New, the
  sizes, and setting the rules in lines.
