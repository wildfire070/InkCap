# Lights Out

The classic puzzle on a five-by-five board: flipping a square also flips its
four neighbours, and you win when every square is white. Every level is the
same each time and can be solved, and the whole game, rules and views, is
**1,440 bytes** of the app's own code.

<p>
  <img src="tests/golden/lightsout_xpui/move-press.png" width="240" alt="Lights Out at 480x800: level 1 after one move, the cursor's dot on the third square">
  <img src="tests/golden/lightsout_xpui/root@552x768.png" width="240" alt="Lights Out on the EEGO A4: level 1 at the start, the cursor on the first square">
  <img src="tests/golden/lightsout_xpui/solved@528x792.png" width="240" alt="Lights Out on the Xteink X3: level 1 solved in four moves">
</p>

It is a [dessen](https://github.com/Free-Ink/dessen) app: a RISC-V program the
reader's firmware runs in a sandbox, from the SD card. It is written in Rust on
[XPUI](https://github.com/XPUI-Framework/xpui-framework), a UI Framework for
e-paper. Its manifest, [`app.json`](app.json), holds its title, description and
icon.

## In numbers

| | |
|---|---|
| Memory asked for | 27,680 B of the 61,440 B every board gives: runs on the X3 and X4 |
| Image | 24,660 B, of which Lights Out's own code is 1,440 B and XPUI's 17,092 B |
| Heap | peaks at 912 B of 1,280 |
| Stack | peaks at 1,040 B of 1,536 |
| Source | 321 lines of Rust |
| Tests | 24 walks with 12 checks, run 84 times at five sizes; 9 unit tests |

## Using it

| | |
|---|---|
| **Up / Down** | Up moves the cursor a square back, Down a square on, round from the last square to the first. On a reader that also has Left and Right keys, those move a square and Up and Down move a row. |
| **Confirm** | Flips the square under the cursor and its neighbours. Once solved: the next level. |
| **Back** | Leaves the app. |
| **Tap a square** | Puts the cursor on it, shows it there, then flips it. |
| **Tap, once solved** | Anywhere: the next level. |

The game starts on level 1, with the cursor, a dot, on the top-left square.
The line over the board counts the level and the moves; the hint under it
says "Solved! Tap or Confirm for the next level." once the board is white.
Solved, the keys no longer move the cursor. The next level starts with no
moves, the cursor where it was.

It looks as dessen's C original, `apps/lightsout.c`, does, with its sizes. Two
things differ: a tapped square shows the cursor before it flips, and Left and
Right work where the reader has them.

## How it works

```
src/main.rs                heap!, stack!, and the start
src/model/board.rs         Board: the lights, a press, solved; each level's start
src/model/game.rs          Game: the board, the cursor, the moves and the level
src/screen.rs              LightsOut: status line, board, hint; keys and taps
src/views/status_line.rs   "Lights Out   Level 1   Moves 0"
src/views/board.rs         LightsBoard: a CellGrid of 25 squares
src/views/square.rs        one square's art: lit, unlit, the cursor's dot
src/views/hint.rs          the hint's lines, under the board
src/views/styles.rs        the C original's sizes, as plain numbers
```

- **Solvable by construction.** `Board::level` starts from a white board and
  presses 3 + level squares (12 at most) from a generator seeded with the
  level, so a level is the same every time and can always be undone. The
  unit tests solve every level up to 40.
- **One view for 25 squares.** The board is a `CellGrid`: one view and one
  tap region, each square painted with the cell's `Pen` in two fills, ink
  and then paper inside an unlit one. `hug` keeps it as wide as its cells,
  so the lines above and under it start where it starts.
- **The cursor is game art.** The dot is a quarter of its square, in the
  square's other tone, painted with the square. It is the game's state, not
  XPUI's focus, so no selection style has to reach inside a square.
- **A tap flips at once.** The cursor moves to the square and it flips in one
  update, so a tap costs one refresh of the panel: in a game, speed comes
  before showing the selection first.

## Build, run, test

Everything Lights Out is made of is in this folder, so these run from here
(the repository's [README](../../../README.md) lists the tools):

```sh
dsn build                     # build/lightsout_xpui.bin and the card folder
dsn run --board x4            # on CrossPoint's firmware, in an emulator
dsn test                      # the screen tests
dsn check                     # manifest, settings, goldens, memory budget
dsn report --peaks            # bytes, memory, the largest functions; peaks
cd tests/unit && cargo test   # the unit tests
```

- **Screen tests** ([`tests/lightsout_xpui.scenarios`](tests/lightsout_xpui.scenarios))
  move the cursor both ways and round, press, undo a press, tap, solve
  level 1 in four presses, check that the keys stay put once it is solved,
  and go on to level 2 by Confirm, by a tap on the hint and by a tap on the
  board. Their checks place the status line, the board and the hint, and say
  which hint shows. They run at 480x800, 800x480, 552x768, 528x792 and
  1448x1072. The goldens are kept at 480x800, at the EEGO A4's 552x768 and at
  the Xteink X3's 528x792, where the walks run on its keys-only board.
- **Unit tests** ([`tests/unit`](tests/unit)) cover a press in the middle
  and at the edges, every level up to 40 being lit, solvable and the same each
  time, levels differing, the presses the screen tests play, and a game: its
  start, presses and moves, the cursor, and a solved board that waits for
  the next level.
