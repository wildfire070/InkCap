# Reading Stats

A home screen that shows how you read: today, the week, your streak, a year
of days as a heatmap, the hours you read at and the books you read most,
all from the reader's own session log, with the book you are reading at the
foot. However long the log grows, the tally takes **2,644 bytes**.

<p>
  <img src="tests/golden/readstats_xpui/page1.png" width="240" alt="Reading Stats at 480x800: the tiles, 25 weeks of heatmap and the book card">
  <img src="tests/golden/readstats_xpui/focus-icon@552x768.png" width="240" alt="Reading Stats on the EEGO A4, page 2: the week, the time of day, most read and the six icons">
  <img src="tests/golden/readstats_xpui/import-offer.png" width="240" alt="Reading Stats with an empty log, offering the import from CrossPoint Sync">
</p>

It is a [dessen](https://github.com/Free-Ink/dessen) app: a RISC-V program the
reader's firmware runs in a sandbox, from the SD card. It is written in Rust on
[XPUI](https://github.com/XPUI-Framework/xpui-framework), a UI Framework for
e-paper. Its manifest, [`app.json`](app.json), says `"home": true`, so
CrossPoint can run it instead of its own home screen, and `"requires":
["psram"]`: it runs only on boards with PSRAM.

## In numbers

| | |
|---|---|
| Memory asked for | 107,040 B of the 131,072 B (128 KB) it is linked for: PSRAM boards only, not the X3 or X4 |
| Image | 78,460 B, of which Reading Stats' own code is 13.3 KB and XPUI's 45.7 KB |
| Heap | peaks at 15,016 B of 21,248, with the book's cover drawn |
| Stack | peaks at 3,276 B of 4,352 |
| Source | about 1,750 lines of Rust |
| Tests | 24 walks with 30 checks, run 97 times at six sizes; 39 unit tests |

## Using it

| | |
|---|---|
| **Down** | The next page, on every page but the last; on the last, the next icon, round. |
| **Up** | The page before, from a page between the first and the last; on the last, the icon before. |
| **Confirm** | Opens what is selected: the book on the first page, or an icon. |
| **Back** | The first page; on the first page, leaves the app. |
| **Swipe** | Up or left, the next page; down or right, the page before. |
| **Tap** | On the book or an icon: selects it, shows it, then opens it. On empty space: the next page, round to the first. |

The first page holds Today, Last 7 days, Streak and Total time, the heatmap
(as many weeks as fit, up to 53) and the book card: cover, title, author and
progress. The pages after it hold the last 7 days and the time of day as
bars, the three books read most, and Sessions, Average session, Best streak
and Books' worth read, with six icons at the foot of each: Library, Files,
OPDS, Plugins, Transfer and Settings. That is three pages at 480x800, four
at 800x480 and two at 1448x1072. From 640 px of content, tiles and icons go
in one row.

With an empty log and a CrossPoint Sync account set up on the reader
(`/.crosspoint/koreader.json`), the first page offers to import the account's
history. It asks for the password with the firmware's keyboard, joins Wi-Fi,
asks the server where the history is, downloads it into the log and counts
again. Back and Home stop the download.

dessen's original, `apps/readstats.rs`, is written without XPUI and runs on
every board; this one needs PSRAM. There Next steps the selection through
the book and each icon before it turns the page; here Down turns it at once.

## How it works

```
src/main.rs        heap!, stack!, and the start: the clock, the log, the account
src/screen.rs      ReadStats: the pages, the keys, swipes and taps, the import's steps
src/data/          the session log, the clock, the book and its cover, the import
src/model/         every figure a card shows, worked out from the tally
src/support/       a byte buffer, a JSON reader, "5h 45m" and "2 days"
src/views/         the tiles, heatmap, charts, most read, book card, icons, sizes
```

- **The log is streamed, never loaded.** The firmware never trims
  `/.crosspoint/reading_sessions.jsonl`, so it is read through a 2 KB buffer
  into fixed tallies: seconds per day for 53 weeks, per hour, and per book
  for up to 64 books, whose titles stay in the log, found again by offset.
  A unit test reads 1,000 sessions of 150 books into the same tally.
- **XPUI cuts the pages.** The cards go to a `PagedView`, which cuts them
  into pages; the app never computes where a page breaks. On the first page
  the book card keeps its least room, and the heatmap's squares give way,
  down to 6 px, so the page never overflows at any size or font.
- **The cover is read as it is drawn.** A `Canvas` asks the firmware for the
  cover at the height the card has, up to 240 px, so it is on the heap only
  while it is drawn.
- **A blocking import that shows its steps.** Each network step runs one per
  frame, from `tick`, so the screen says "Connecting..." before the network
  is asked, and a failure is shown under the import button.

## Build, run, test

Everything Reading Stats is made of is in this folder, so these run from here
(the repository's [README](../../../README.md) lists the tools). Its own
[`.cargo/config.toml`](.cargo/config.toml) links it with `APP_MEM=131072`, so
`dsn build` makes the image a device runs:

```sh
dsn build                     # build/readstats_xpui.bin and the card folder
dsn run --board x4pro         # on CrossPoint's firmware, in an emulator
dsn test                      # the screen tests
dsn check                     # manifest, settings, goldens, memory budget
dsn report --peaks            # bytes, memory, the largest functions; peaks
cd tests/unit && cargo test   # the unit tests
```

- **Screen tests** ([`tests/readstats_xpui.scenarios`](tests/readstats_xpui.scenarios))
  walk the pages by keys, swipes and taps, the icons and the book (with its
  cover and without), a log of one book, long titles and large figures, the empty and "needs newer
  firmware" states, and the import against a fixture server
  ([`tests/fixtures/sync-server`](tests/fixtures/sync-server)). They run at
  every size from 480x800 to 1448x1072, and at 320x800 for a reader's larger
  fonts. The goldens are kept at 480x800 and at the EEGO A4's 552x768.
- **Unit tests** ([`tests/unit`](tests/unit)) cover the tally (time zones,
  streaks, implausible sessions, an unfinished last line, a long log, past
  64 books), the JSON reader, the clock, the formats and every card's
  figures.
