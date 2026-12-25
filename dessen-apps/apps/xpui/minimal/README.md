# Minimal

The reader's home screen, as an app: a short menu in the middle of the
screen, under the time and the charge. Edit one table and it is your own
home. It asks for **33,168 bytes of memory**, code, heap and stack together,
and its own code is 1,052 B of that; the rest is XPUI.

<p>
  <img src="tests/golden/minimal_xpui/root.png" width="240" alt="Minimal at 480x800, Continue Reading selected">
  <img src="tests/golden/minimal_xpui/next@552x768.png" width="240" alt="Minimal on the EEGO A4, Library selected">
  <img src="tests/golden/minimal_xpui/to-settings@528x792.png" width="240" alt="Minimal on the Xteink X3, keys only, Settings selected">
</p>

It is a [dessen](https://github.com/Free-Ink/dessen) app: a RISC-V program the
reader's firmware runs in a sandbox, from the SD card. It is written in Rust on
[XPUI](https://github.com/XPUI-Framework/xpui-framework), a UI Framework for
e-paper. Its manifest, [`app.json`](app.json), says `"home": true`, so
CrossPoint can run it instead of its own home screen.

## In numbers

| | |
|---|---|
| Memory asked for | 33,168 B of the 61,440 B every board gives: runs on the X3 and X4 |
| Image | 26,056 B, of which Minimal's own code is 1.1 KB and XPUI's 18.3 KB |
| Heap | peaks at 3,360 B of 4,864 |
| Stack | peaks at 1,492 B of 2,048 |
| Source | about 240 lines of Rust |
| Tests | 17 walks with 14 checks, run 53 times at five sizes; 6 unit tests |

## Using it

| | |
|---|---|
| **Up / Down** | The entry before or after, round from the last to the first. |
| **Confirm** | Opens the selected entry. |
| **Back** | Does nothing: this is the reader's root screen. |
| **Tap** | Selects an entry, shows it, then opens it. |

The menu is **Continue Reading**, shown only when the reader has a recent
book, then **Library**, **Files**, **Dice** and **Settings**. Continue
Reading opens the most recent book, Dice opens another dessen app
(`/plugins/dice/app.bin`), and the rest open the reader's own screens.
Opening anything ends the launcher; the reader runs it again when what it
opened exits. The selected entry is bold, with a bullet and a heavy
underline. The status line is left out on a board with neither clock nor
battery.

The menu, sizes and looks are those of dessen's C original,
`apps/minimal.c`. The original opens an entry as soon as it is tapped; here
a tap shows the selection first, as CrossPoint does.

## How it works

```
src/main.rs        heap!, stack!, and the start: keep_root, so Back stays
src/menu.rs        MENU, the entries and what each opens; the first book's path
src/board.rs       the reader: is there a book to continue, opening an entry
src/screen.rs      Home: the status line and the menu, and update
src/views/         the status line, the menu, an entry, the sizes and looks
```

- **Your own home is one table.** `MENU` in [`src/menu.rs`](src/menu.rs)
  lists each entry's words and what it opens: a firmware screen
  (`DSN_HOME_*`), an app by its `app.bin` path, or the last book.
- **Selection is XPUI's focus.** `on_tap` makes each entry a focus stop, and
  `when_focused` swaps in the selected look, so Up, Down, Confirm and taps
  need no code in the screen.
- **Centred words, measured underline.** The underline is a bottom border on
  the words, so it is as wide as they are. Equal room on both sides keeps
  them centred, and the bullet is laid over the room on the left.
- **Nothing kept that isn't shown.** The recents list is read into 1 KB on
  the stack, when the launcher starts and again when Continue Reading is
  chosen, and let go each time. `board.rs` reaches the reader only through
  `device`, so the unit tests run it against dessen's stand-in.

## Build, run, test

Everything Minimal is made of is in this folder, so these run from here (the
repository's [README](../../../README.md) lists the tools):

```sh
dsn build                     # build/minimal_xpui.bin and the card folder
dsn run --board x4            # on CrossPoint's firmware, in an emulator
dsn test                      # the screen tests
dsn check                     # manifest, settings, goldens, memory budget
dsn report --peaks            # bytes, memory, the largest functions; peaks
cd tests/unit && cargo test   # the unit tests
```

- **Screen tests** ([`tests/minimal_xpui.scenarios`](tests/minimal_xpui.scenarios))
  walk the keys round the menu, each kind of launch, Back and a tap on a
  touch board, and check what is selected and that every entry is centred
  under the status line. They run from 480x800 to 1448x1072, and eight more
  walks play the keys on the Xteink X3's keys-only board. The goldens are
  kept at 480x800, at the EEGO A4's 552x768 and at the X3's 528x792.
- **Unit tests** ([`tests/unit`](tests/unit)) cover the menu with and without
  a book, what each entry opens, and the most recent book from a short, a
  long, an over-long and a broken recents list.
