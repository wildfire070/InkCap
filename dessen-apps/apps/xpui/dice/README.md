# Dice

A roller of polyhedral dice for tabletop games, the d4 to the d100, each drawn
in code from a table of points. Pick a die and roll it: the number comes up in
big digits, over your last five rolls, in **1,852 bytes** of the app's own code.

<p>
  <img src="tests/golden/dice_xpui/roll-again.png" width="240" alt="Dice at 480x800: the d20 rolled twice, a 3 after a 1">
  <img src="tests/golden/dice_xpui/five-d100@552x768.png" width="240" alt="Dice on the EEGO A4: a d100 roll of 67, under the dice, over the last five rolls">
  <img src="tests/golden/dice_xpui/last-die-roll@528x792.png" width="240" alt="Dice on the Xteink X3: the d12 picked with the keys and rolled">
</p>

It is a [dessen](https://github.com/Free-Ink/dessen) app: a RISC-V program the
reader's firmware runs in a sandbox, from the SD card. It is written in Rust on
[XPUI](https://github.com/XPUI-Framework/xpui-framework), a UI Framework for
e-paper. Its manifest, [`app.json`](app.json), holds its title, description and
icon.

## In numbers

| | |
|---|---|
| Memory asked for | 36,032 B of the 61,440 B every board gives: runs on the X3 and X4 |
| Image | 32,124 B, of which Dice's own code is 1,852 B and XPUI's 23,184 B |
| Heap | peaks at 1,384 B of 2,048 |
| Stack | peaks at 1,168 B of 1,536 |
| Source | 347 lines of Rust |
| Tests | 27 walks with 15 checks, run 77 times at five sizes; 7 unit tests |

## Using it

| | |
|---|---|
| **Up / Left** | The die before, from the d4 round to the d100. |
| **Down / Right** | The die after, from the d100 round to the d4. |
| **Confirm** | Rolls the picked die. |
| **Back** | Leaves the app. |
| **Tap a die** | Picks it, shows it picked, then rolls it. |
| **Tap under the dice** | Rolls the picked die again. |

It starts with the d20 picked and nothing rolled. Picking another die clears
the number until that die is rolled; the line of past rolls keeps the last
five, of any die, newest first. On the d20, a 20 is a critical hit and a 1 a
critical fail. Each roll is a 32-bit random number from the reader, scaled to
the die's sides by a multiply and a shift, not a modulo. The dice go four to a
row, all seven in one row on a screen 700 px wide or more.

It looks as dessen's C original, `apps/dice.c`, does, with its sizes. One
difference: a tapped die is shown picked before it rolls, where the original
rolls it at once.

## How it works

```
src/main.rs               heap!, stack!, and the start
src/model/dice.rs         the dice, the pick, the last five rolls, a roll's words
src/screen.rs             DiceScreen: caption, dice, roll; what keys and taps ask
src/views/dice_grid.rs    the seven dice in a Grid
src/views/die_cell.rs     one die: its picture over its name
src/views/die_art.rs      a die's picture, drawn on a Canvas from a table of points
src/views/roll_panel.rs   "No rolls yet.", or the roll, its number, the past rolls
src/views/styles.rs       the C original's sizes, as plain numbers
```

- **Game art as data.** Each die is a closed polygon and a few facet lines on
  a 16 x 16 grid (`OUTLINES`, `FACETS` in `die_art.rs`), scaled to the square
  its cell offers and drawn with a `Canvas`'s pen. The picked die's outline is
  5 px instead of 3: the only selection mark, as in the original.
- **The model words the roll.** `Dice::roll` builds an `Outcome` with the
  number, "Rolled d20: critical hit!" and "Last:  d20=17  d6=3" at once, so
  the views only show strings. The unit tests build `src/model/dice.rs` on the
  computer against a stand-in for the device.
- **A tap rolls at once.** The die is picked and rolled in one update, so a
  tap costs one refresh of the panel: in a game, speed comes before showing
  the selection first.
- **Big digits for free.** The number is XPUI's `SegmentDigits`, sized for
  five digits across the screen, so a digit is never wider than a sixth of
  it, and `flexible`, so it takes the height the panel leaves. The whole panel
  is one `on_tap` target.

## Build, run, test

Everything Dice is made of is in this folder, so these run from here (the
repository's [README](../../../README.md) lists the tools):

```sh
dsn build                     # build/dice_xpui.bin and the card folder
dsn run --board x4            # on CrossPoint's firmware, in an emulator
dsn test                      # the screen tests
dsn check                     # manifest, settings, goldens, memory budget
dsn report --peaks            # bytes, memory, the largest functions; peaks
cd tests/unit && cargo test   # the unit tests
```

- **Screen tests** ([`tests/dice_xpui.scenarios`](tests/dice_xpui.scenarios))
  roll with keys and taps, step round the dice both ways, pick another die
  after a roll, keep five rolls, tap under the dice before and after a roll,
  and leave with Back. Their checks place the caption, the dice, the line,
  the number and the past rolls. They run at 480x800, 800x480, 552x768,
  528x792 and 1448x1072. The goldens are kept at 480x800, at the EEGO A4's
  552x768 and at the Xteink X3's 528x792, where the walks run on its
  keys-only board.
- **Unit tests** ([`tests/unit`](tests/unit)) cover a roll's range, 1 to
  the die's sides over many rolls, the critical hit and fail, the five past
  rolls, stepping round the dice, and how many dice go in a row.
