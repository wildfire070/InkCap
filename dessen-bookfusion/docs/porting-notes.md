# Porting notes

What differs from KatiePoint, where these come from. BookFusion itself is
described in [its README](../bfsync/README.md).

## Reading Now: what differs from the firmware theme

- **The name.** In KatiePoint this is the BookFusion theme, after that app's
  Bookshelf screen. It has no connection to BookFusion and syncs nothing, so it
  does not carry the name.
- **The Authors, Series and Tags lines open the `groups` app**, as an app
  cannot open the firmware's own lists. They show when `groups` is installed in
  `/plugins/groups/`; otherwise a second row of books takes their place.
- **No "All" filter or "+" button**, which did nothing in the theme either.
- **Covers need PSRAM**; without it each book gets a cover set in type.
- **English only**, for now.

## Authors & Series: how it works

- **Authors** are read from CrossPoint's library index,
  `/.crosspoint/library.idx`. That file is CrossPoint's own and not part of the
  app API: the app takes version 2 and says so when it meets another.
- **Series and tags** are not in the index, so the app reads each EPUB's
  metadata once and keeps it in its own folder. It stops at `</metadata>` and
  saves every four books, so a scan can be stopped. Only new and changed books
  are read again.
- **What differs from the firmware's browser**: no sort menu, no renaming or
  deleting, titles rather than file names, and at most 850 folders to a list
  (the books of any beyond that follow the folders).
- CrossPoint pull request
  [#4772](https://github.com/crosspoint-reader/crosspoint-reader/pull/4772)
  would put series in the index and change its version. If it is merged,
  `common/clix.h` needs the new version, and series need no scan.
- `tools/make_library.py` makes test libraries, indexed by CrossPoint's own
  builder. `fixtures/library` is one.

## Left and Right

dessen marks Left and Right with `DSN_EV_SIDEWAYS` only when the firmware calls
`FreeInkHost::markSideways()`, which CrossPoint does with pull request
[#4876](https://github.com/crosspoint-reader/crosspoint-reader/pull/4876).
Without it the two arrive as plain Up and Down, so the apps step through
everything with either pair until they see a marked key, then use both
directions (`isSideways()` in `common/launcher.h`). Each app remembers that in
`sideways.txt` in its folder; delete it after going back to a firmware without
the fix, or Up and Down alone will not reach everything. Build with
`-DSIDEWAYS_KEYS=1` to test the second way on the desktop.
