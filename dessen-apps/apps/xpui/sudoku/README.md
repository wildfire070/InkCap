# Sudoku

Sudoku that makes its own puzzles on the reader, each with exactly one
solution. The generator, its solver, the board and the number pad come to
**3,192 bytes** of the app's own code.

<p>
  <img src="tests/golden/sudoku_xpui/root.png" width="240" alt="Sudoku at 480x800: a new puzzle, 51 cells left, the cursor on the centre">
  <img src="tests/golden/sudoku_xpui/tap-cell-5@552x768.png" width="240" alt="Sudoku on the EEGO A4: a 5 entered from the pad, thin among the bold clues">
  <img src="tests/golden/sudoku_xpui/solved@528x792.png" width="240" alt="Sudoku on the Xteink X3: the puzzle solved with the keys">
</p>

It is a [dessen](https://github.com/Free-Ink/dessen) app: a RISC-V program the
reader's firmware runs in a sandbox, from the SD card. It is written in Rust on
[XPUI](https://github.com/XPUI-Framework/xpui-framework), a UI Framework for
e-paper. Its manifest, [`app.json`](app.json), holds its title, description and
icon.

## In numbers

| | |
|---|---|
| Memory asked for | 43,504 B of the 61,440 B every board gives: runs on the X3 and X4 |
| Image | 35,248 B, of which Sudoku's own code is 3,192 B and XPUI's 24,932 B |
| Heap | peaks at 1,464 B of 2,048 |
| Stack | peaks at 4,520 B of 5,888, while a puzzle is made |
| Source | 584 lines of Rust |
| Tests | 37 walks with 10 checks, run 97 times at five sizes; 17 unit tests |

## Using it

| | |
|---|---|
| **Up / Down** | Up moves the cursor a cell back, Down a cell on, along the rows and round from the last cell to the first. On a reader that also has Left and Right keys, those move a cell and Up and Down move a row. |
| **Confirm** | Steps the cell under the cursor through 1 to 9 and back to empty. Once solved: a new puzzle. |
| **Back** | Leaves the app. |
| **Tap a cell** | Puts the cursor on it. |
| **Tap a pad key** | Puts its number in the cursor's cell; the cross empties it. |
| **Tap, once solved** | Anywhere: a new puzzle. |

While the first puzzle is made the screen says "Sudoku: making a puzzle...".
The cursor, a heavy frame inside a cell, starts on the centre. Printed clues
are bold and never change; your entries are thin. The line under the pad
counts the cells left, says "Full, but something is wrong." when every cell
is filled but not with the solution, and "Solved! Tap or Confirm for a new
puzzle." when it is. Solved, the keys no longer move the cursor.

It looks as dessen's C original, `apps/sudoku.c`, does, with its sizes. One
difference: Left and Right work where the reader has them.

## How it works

```
src/main.rs                heap!, stack!; a splash while the first puzzle is made
src/model/board.rs         Board: digits, solution, clues; a solver that counts solutions
src/model/generate.rs      puzzle(): a new puzzle with exactly one solution
src/model/game.rs          Game: the board, the cursor, Confirm and the pad; Status
src/model/layout.rs        Layout: the cell, key and digit sizes for a screen
src/screen.rs              Sudoku: title, board, pad, status line; keys and taps
src/views/board.rs         SudokuBoard: a Grid of 81 cells and its rules
src/views/board_cell.rs    one cell: its digit and the cursor's frame
src/views/number_pad.rs    NumberPad: a Grid of ten keys
src/views/pad_key.rs       one key: its outline, and its digit or the cross
src/views/title_line.rs    "Sudoku", over the board
src/views/status_line.rs   the cells left, a mistake, or solved
src/views/splash.rs        "Sudoku: making a puzzle..."
src/views/styles.rs        the C original's looks, as plain numbers
```

- **One solution by construction.** `generate::puzzle` shuffles a solved
  grid (its digits, its three bands and the lines within each), then takes
  cells away in a random order, keeping a removal only while the puzzle
  still has one solution, until 30 clues are left or every cell has been
  tried.
- **A small, fast solver.** `Board` keeps a 9-bit mask of the digits used in
  each row, column and box, so a cell's candidates take a few bit operations.
  `solutions(2)` fills the cell with the fewest candidates first and stops
  at a second solution. Its recursion is why the stack is the app's largest
  allowance.
- **The board is one `Grid`.** 81 cells share one tap region, and each
  cell's view is built, drawn and dropped in turn. `grid_lines(1, 3, 5)`
  draws 1 px rules between cells and 5 px rules round each box over them.
  The cursor's frame is the cell's own art (`GridCell::selected`), under the
  rules, as in the original.
- **Digits from one component.** Every digit, on the board and the pad, is
  XPUI's `SegmentDigits`; `Layout` sizes it from the cell, a clue's stroke a
  third of the digit's width and an entry's a seventh. The cross is a `Path`.

## Build, run, test

Everything Sudoku is made of is in this folder, so these run from here (the
repository's [README](../../../README.md) lists the tools):

```sh
dsn build                     # build/sudoku_xpui.bin and the card folder
dsn run --board x4            # on CrossPoint's firmware, in an emulator
dsn test                      # the screen tests
dsn check                     # manifest, settings, goldens, memory budget
dsn report --peaks            # bytes, memory, the largest functions; peaks
cd tests/unit && cargo test   # the unit tests
```

- **Screen tests** ([`tests/sudoku_xpui.scenarios`](tests/sudoku_xpui.scenarios))
  play a seeded puzzle, the same every run: the cursor forward, a row and
  round, Confirm on a clue and on a blank, a cell stepped back to empty,
  taps on a cell, a pad key and the cross, a full board with a mistake, the
  puzzle solved with the keys, keys that stay put once it is, a new puzzle by
  Confirm and by a tap, and Back. They run at 480x800, 800x480, 552x768,
  528x792 and 1448x1072. The goldens are kept at 480x800, at the EEGO A4's
  552x768 and at the Xteink X3's 528x792, where the walks run on its
  keys-only board.
- **Unit tests** ([`tests/unit`](tests/unit)) cover the board's masks and
  solver, puzzles from five seeds each having one solution, the same seed
  making the same puzzle, a game (its start, Confirm, the pad, clues that
  never change, a full board with a mistake, a solved one that waits for the
  next puzzle) and the layout's sums at six screen sizes.
