# BookFusion for CrossPoint

Your [BookFusion](https://www.bookfusion.com) library on an e-reader running
[CrossPoint](https://github.com/crosspoint-reader/crosspoint-reader), as three
apps for [dessen](https://github.com/Free-Ink/dessen), its app runtime:

| App | What it does |
|---|---|
| [BookFusion](bfsync) | Browse, search and download your library. Keeps your place, highlights and bookmarks in step both ways, and sends your reading time. |
| [Reading Now](readingnow) | A home screen: the books you are reading as a carousel, with your bookshelf under it. |
| [Authors & Series](groups) | Your library as folders, by author, by series in reading order, or by tag. Reading Now shows these lists too. |

They are ported from the BookFusion integration and home screen of
[KatiePoint](https://github.com/InsiderPhD/katiepoint-crosspoint-fork), a CrossPoint
fork, and improve on the
[BookFusion plugin](https://github.com/itsthisjustin/bookfusion.crosspoint-plugin)
for CrossPoint. You need only one of the two.

This project is not made or endorsed by BookFusion. You need a BookFusion
account for the first app; the other two work with any books.

**Early days:** this needs a CrossPoint with app support, which is
[not merged yet](https://github.com/crosspoint-reader/crosspoint-reader/pull/4559),
and the [changes below](#what-it-needs-from-the-firmware). It has been used on
an Xteink X4; other readers are untested.

## Screenshots

Made with dessen's desktop runner, with invented books. The fonts differ a
little on a reader.

### Get your books

| Sign in with your phone | Pick a list | Pick a book | Read it |
|---|---|---|---|
| ![A QR code and a short code to enter on your phone](docs/screenshots/sign-in.png) | ![Search, all books, currently reading, favorites, plan to read, completed, my shelves](docs/screenshots/library.png) | ![A page of books, with those already on the reader marked](docs/screenshots/books.png) | ![A finished download, with Read now](docs/screenshots/downloaded.png) |

### Keep them in step

| Books that sync | Both places, and you choose | Or let it do so by itself |
|---|---|---|
| ![The app's first screen, with recently read books](docs/screenshots/sync-list.png) | ![70% on this reader and 92.8% on BookFusion, with a choice between them](docs/screenshots/sync-book.png) | ![Switches for syncing on close, sleep, open and while reading](docs/screenshots/automatic-sync.png) |

Automatic sync works in the background, behind Home or the page you are reading.

### Find your next one

| Reading Now | Authors | Series | In reading order |
|---|---|---|---|
| ![A carousel of current books over a bookshelf and lists of authors, series and tags](docs/screenshots/reading-now.png) | ![Authors as folders, with how many books each has](docs/screenshots/authors.png) | ![Series as folders, then books without one](docs/screenshots/series.png) | ![The two books of one series](docs/screenshots/series-open.png) |

On a reader with PSRAM, Reading Now shows the real covers.

## Install

1. Build the apps (below).
2. Copy the folders `bfsync`, `readingnow` and `groups` from
   `build/sd/plugins/` into `/plugins/` on the SD card.
3. Open **BookFusion** from Plugins to sign in.
4. For the home screen: Settings > Display > Home Launcher > Reading Now. To
   leave it, hold Back for one second.

Each app's own README, linked above, has the details.
[Porting notes](docs/porting-notes.md) has what differs from KatiePoint.

More KatiePoint home screens are in
[katies-dessen-themes](https://github.com/InsiderPhD/katies-dessen-themes).

## What it needs from the firmware

Porting these showed what was missing, so the fixes went back as pull requests:

| | What for |
|---|---|
| CrossPoint [#4559](https://github.com/crosspoint-reader/crosspoint-reader/pull/4559) | dessen apps at all |
| CrossPoint [#4876](https://github.com/crosspoint-reader/crosspoint-reader/pull/4876) | Left and Right apart from Up and Down |
| CrossPoint [#4877](https://github.com/crosspoint-reader/crosspoint-reader/pull/4877) | The right date once online |
| CrossPoint [#4878](https://github.com/crosspoint-reader/crosspoint-reader/pull/4878) | HTTPS on readers without PSRAM (X3, X4) |
| CrossPoint [#4889](https://github.com/crosspoint-reader/crosspoint-reader/pull/4889) | Memory for a sync started by closing a book, and downloads into a new folder |
| CrossPoint [#4890](https://github.com/crosspoint-reader/crosspoint-reader/pull/4890) | Automatic sync behind the screen, and Sync Progress in the book's menu |
| dessen [#16](https://github.com/Free-Ink/dessen/pull/16) | Downloads: BookFusion's links are over 1,024 bytes |
| dessen [#17](https://github.com/Free-Ink/dessen/pull/17) | Highlights: DELETE requests, `fs_append`, `fs_rename` |
| dessen [#18](https://github.com/Free-Ink/dessen/pull/18) | Running the BookFusion app, which is compressed to save memory |

CrossPoint also has to take up the dessen ones once they are merged: the newer
dessen, and the two file calls of #17.

Reading Now and Authors & Series need only the first; #4876 makes them nicer to
use.

## Build

You need a [dessen](https://github.com/Free-Ink/dessen) checkout beside this
one, with its desktop runner built (`build/dessen`, and `build/dessen-rvc` for
the tests), and an RV32 GCC. PlatformIO's `toolchain-riscv32-esp` works.

```sh
make sd      # the apps, into build/sd/plugins/
make test    # BookFusion against a made-up card and server
make shots   # every screen, into build/shots/
```

Set `DESSEN=` or `RISCV=` if yours are elsewhere. No test talks to BookFusion.

`bfsync` is two programs, `app.bin` (the library and settings) and `sync.bin`,
so that each leaves Wi-Fi enough memory on an ESP32-C3. If you add to
`sync.bin`, mind the size `make` prints: an X4 has room for about 54,800 bytes
of it, stack included.

## Your data

Your sign-in is kept on the SD card, in the app's folder, and is sent only to
bookfusion.com. **Settings > Unlink this reader** removes it. Take care not to
share a copy of the card with it on.

## Licence

[MIT](LICENSE). Icons: CrossPoint's Lyra set (MIT) and
[Lucide](https://lucide.dev) (ISC).
