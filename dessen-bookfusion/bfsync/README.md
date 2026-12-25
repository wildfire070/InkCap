# BookFusion

Your [BookFusion](https://www.bookfusion.com) library on the reader: browse and
search it, download books, and keep your place, highlights, bookmarks and
reading time in step. It is not made by BookFusion.

It does everything the
[BookFusion plugin](https://github.com/itsthisjustin/bookfusion.crosspoint-plugin)
is needed for, so you need only one of the two. If that one is installed, this
app takes over its sign-in and finds the books it downloaded; you can then
delete it.

## Use

1. Open **BookFusion** from Plugins and choose **My library**. The first time, it
   shows a code to enter on your phone, and a QR code for the page to enter it on.
2. Pick a list (all books, currently reading, favorites, plan to read,
   completed, or a shelf of your own) or search, then pick a book to download it.
3. Read it. Your place syncs once you have opened the book.
4. To sync, pick a book on the first screen: it shows both places and you choose
   one. Or turn on **Automatic sync**.

Back stops a download and keeps nothing of it. A book over 10 MB asks first. A
book already on the reader is marked **On this reader**; open it there to read
it, refresh its cover, download it again or unlink it.

**A book you already had:** open it on the reader once, find it in My library and
choose **It is already on this reader**. It then syncs without a download.

**Settings** has the folder downloads go to, their file names, whether
highlights and reading time sync, and **Unlink this reader**.

**In a browser:** the reader's Plugins web page has the library too, with
downloads, linking any EPUB on the card, and these settings.

## What syncs

Automatic sync moves a place only when one side has changed since the last sync.
If you read in both, it asks.

| | This reader to BookFusion | BookFusion to this reader |
|---|---|---|
| Place | yes | yes |
| Reading time | yes, from the first sync on | no |
| Bookmarks | yes, new ones | yes, new ones |
| Highlights | yes, and deletions | yes, and deletions |

BookFusion keeps the place that is furthest on: one further back is not taken.
Once a book is finished there, starting it again here neither asks nor jumps to
the end.

A highlight deleted on one side is deleted on the other. Nothing is deleted when
BookFusion's list could not be read in full, or came back empty, or when the
reader's own file is missing. **Sync bookmarks and highlights** on a book's sync screen
leaves the place alone.

## Automatic sync

Under **Automatic sync** in the app. All but the last are off until you turn them
on:

| | What happens |
|---|---|
| When I close a book | Syncs that book behind Home, once you leave the buttons alone for 2 seconds. |
| When the reader sleeps | Syncs it once the sleep screen is up. |
| When I open a book | Opens the book at once, and looks behind the page whether BookFusion has a newer place. Asks before it jumps there. Also when the reader wakes into a book. |
| While I read | Sends your place, highlights, bookmarks and time at every chapter, 5% or 10%, behind the page. It never moves the page, and brings no highlights. |
| Sync Progress in the book's menu | For a BookFusion book the reader's own menu entry opens this app's sync screen, then goes back to the book. |

- Nothing shows while it syncs, unless there is a question. Pressing a button
  stops the sync and turns the page as usual; it tries again a little later.
- Where there is no Wi-Fi, it does not try again for half an hour.
- If you read in two places, closing and opening ask which to keep. Sleep leaves
  both as they are.
- A change starts once you leave Plugins and open it again, or restart.
- All but closing need a CrossPoint that can run an app then. An older one
  ignores them.

## Good to know

- It is two programs, `app.bin` and `sync.bin`, so that each leaves Wi-Fi enough
  memory on a reader without PSRAM. It needs both.
- Up to 256 highlights of one book sync, the first 1,200 bytes of each are sent,
  and their notes stay on BookFusion. One from BookFusion shows on the page once
  you have opened its chapter here and synced again.
- Highlights need a CrossPoint whose dessen has DELETE requests, `fs_append` and
  `fs_rename`.
- Refreshing a cover changes the pictures the home screen has already made, not
  the one shown while the reader sleeps.
- Only EPUBs can be downloaded. Others are listed with their format.
- The library shows no covers, so that it runs on readers without PSRAM.
- The sync list has up to 12 of your most recently opened EPUBs that have a
  BookFusion id. Books the BookFusion plugin downloaded before it kept ids need
  downloading again.
- Up to 256 bookmarks of one book are sent, and BookFusion's are added until the
  book has 128 here.
- A bookmark from BookFusion is placed by how far into the chapter it is, so it
  can open a page off. It shows BookFusion's name for it, not the page's text.
- Reading time needs the reader's clock to be set while you read.
- A bookmark deleted on one side stays on the other. It does not come back to the
  side it was deleted on.
- A place pulled into another chapter is exact to about a page, as that chapter
  is laid out again when you open the book.
- Your sign-in is kept on the SD card, in this plugin's folder.
- It is a compressed (rv32imc) app, which leaves Wi-Fi the memory it needs. A
  CrossPoint built without `DVM_RVC=1` refuses to start it.
- Downloading needs a CrossPoint whose dessen takes requests of up to 4,096
  bytes: BookFusion's download links are too long for older ones.
- On readers without PSRAM (X3, X4) it needs a firmware that lends its screen
  memory to network requests (crosspoint-reader PR #4878).
