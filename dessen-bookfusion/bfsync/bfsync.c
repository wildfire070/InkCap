// BookFusion: the books on this reader that sync, the BookFusion library and the
// settings. Syncing itself is sync.c, a program of its own that this one opens:
// together they would leave Wi-Fi too little memory on a reader without PSRAM.
// The books are those opened lately that carry a BookFusion id in their sidecar,
// as a download leaves it.
#include "core.h"
#include "signin.h"
#include "library.h"

#define MAX_BOOKS 12
#define SCAN_PAGES 6

static const char *const noteText[] = {"",           "Up to date",        "Sent to BookFusion", "Place updated",
                                       "Choose a place", "Open it once first", "Failed"};
struct Entry {
  const char *path, *title;
  unsigned id;
  int percent;  // -1: not opened
  enum Note note;
};
static struct Entry books[MAX_BOOKS];
static int bookCount;
static int namesUsed;
static struct Layout layout;
static struct Place local;

// ---- the list ----

enum { ROW_LIBRARY, ROW_SETTINGS, ROW_AUTOMATIC, ROWS_ABOVE };  // row i is the book i - ROWS_ABOVE
static int autoOn;  // a bit per enum Trigger
static int every;   // which everyValue
static void drawList(int selected) {
  int y = header("BookFusion");
  rowsShown = 0;
  y = option(ROW_LIBRARY, y, "My library", selected == ROW_LIBRARY);
  y = option(ROW_SETTINGS, y, "Settings", selected == ROW_SETTINGS);
  y = option(ROW_AUTOMATIC, y, autoOn & ~(1 << ON_MENU) ? "Automatic sync: on" : "Automatic sync: off", selected == ROW_AUTOMATIC);
  const int rowH = lineBody + lineSmall + pad;
  const int fits = iclamp((screenH - hintH - y) / rowH, 1, MAX_ROWS - ROWS_ABOVE);
  const int first = selected >= ROWS_ABOVE ? (selected - ROWS_ABOVE) / fits * fits : 0;
  for (int i = first; i < bookCount && i < first + fits; i++, y += rowH) {
    const struct Entry *e = &books[i];
    const int on = selected == i + ROWS_ABOVE, ink = on ? DSN_TEXT_INVERTED : 0, x = 2 * pad, w = screenW - 4 * pad;
    char pct[24];
    if (on) dsn_fill_round(pad, y, screenW - 2 * pad, rowH, DSN_BLACK, 8, DSN_CORNERS_ALL);
    line(x, y + pad / 2, w, e->title, DSN_FONT_BODY, DSN_ALIGN_LEFT, ink);
    if (e->percent < 0) putText(pct, 0, sizeof pct, "Not opened yet");
    else putText(pct, putUint(pct, 0, sizeof pct, (unsigned)e->percent), sizeof pct, "% read");
    line(x, y + pad / 2 + lineBody, w / 2, pct, DSN_FONT_SMALL, DSN_ALIGN_LEFT, ink);
    line(x + w / 2, y + pad / 2 + lineBody, w / 2, noteText[e->note], DSN_FONT_SMALL, DSN_ALIGN_RIGHT, ink);
    rowIndex[rowsShown] = i + ROWS_ABOVE;
    rows[rowsShown++] = (struct Rect){pad, y, screenW - 2 * pad, rowH};
  }
  if (!bookCount) {
    static const char none[] = "No BookFusion books on this reader yet. Download one from My library, open it once, and it syncs from then on.";
    dsn_text_box(pad, y + pad, screenW - 2 * pad, 5 * lineBody, none, sizeof none - 1, DSN_FONT_BODY, DSN_ALIGN_LEFT, 5, 0);
  }
  drawHints(selected < ROWS_ABOVE ? "Close\nOpen" : "Close\nSync", 0);
}

static const char *keep(const char *s) {
  const char *at = names + namesUsed;
  if (namesUsed + slen(s) + 1 > (int)sizeof names) return 0;
  namesUsed = putText(names, namesUsed, sizeof names, s) + 1;
  return at;
}

static void findBooks(void) {
  bookCount = namesUsed = 0;
  for (int page = 0; page < SCAN_PAGES && bookCount < MAX_BOOKS; page++) {
    char *const shelf = reply;
    int n = dsn_recent_shelf((unsigned)page * SCAN_PAGE, SCAN_PAGE, shelf, sizeof reply - 1);
    if (n < 0 && page == 0) n = dsn_recents(shelf, sizeof reply - 1);
    if (n <= 0) return;
    shelf[n] = 0;
    for (char *p = shelf; *p && bookCount < MAX_BOOKS;) {
      char *path = p, *title = 0;
      for (; *p && *p != '\n'; p++)
        if (*p == '\t') {
          *p = 0;
          if (!title) title = p + 1;
        }
      if (*p) *p++ = 0;
      if (!isEpub(path)) continue;
      const unsigned id = bookId(path);
      if (!id) continue;
      struct Entry *e = &books[bookCount];
      e->path = keep(path);
      e->title = keep(title && title[0] ? title : path);
      if (!e->path || !e->title) return;
      e->id = id;
      e->percent = -1;
      e->note = NOTE_NONE;
      if (loadLayout(path, &layout) && loadPlace(&layout, &local))
        e->percent = (int)divide(local.fraction * 100 + NANO / 2, NANO);
      bookCount++;
    }
  }
}

// ---- settings ----

#define TRIGGERS_FORM 2  // of device.json as written here; 1 opened the app over the screen for each event
static int saveTriggers(void) {
  char path[128];
  const int len = dsn_config_path("device.json", path, sizeof path);
  if (len <= 0) return 0;
  if (settings.triggers != TRIGGERS_FORM) {
    settings.triggers = TRIGGERS_FORM;
    saveSettings();
  }
  if (!autoOn) {
    dsn_fs_delete(path, len);
    return 1;
  }
  int n = addBody(0, "{\"events\":{"), some = 0;
  for (int i = 0; i < TRIGGERS; i++) {
    if (!(autoOn & 1 << i)) continue;
    n = addQuoted(addBody(n, some++ ? "," : ""), eventName[i]);
    n = addBody(addBody(n, ":{\"app\":\"sync.bin\",\"mode\":"), i == ON_MENU || i == ON_SLEEP ? "\"launch\"" : "\"background\"");
    n = addBody(n, ",\"require_meta\":\"bookfusion_id\"");
    if (i == ON_PROGRESS) {
      n = addBody(n, ",\"every\":");
      n = everyValue[every] ? putUint(body, n, bodyCap, everyValue[every]) : addQuoted(n, "chapter");
    }
    n = addBody(n, "}");
  }
  return dsn_fs_write(path, len, body, addBody(n, "}}")) >= 0;
}
static void loadTriggers(void) {
  char path[128];
  const int len = dsn_config_path("device.json", path, sizeof path);
  const int n = len > 0 ? dsn_fs_read(path, len, object, sizeof object) : 0;
  const char *const events = n > 0 ? jsonFind(object, object + n, "events") : 0;
  autoOn = every = 0;
  for (int i = 0; events && i < TRIGGERS; i++) {
    const char *const handler = jsonFind(events, object + n, eventName[i]);
    if (!handler) continue;
    autoOn |= 1 << i;
    const unsigned points = jsonUint(jsonFind(handler, object + n, "every"), object + n);
    if (i == ON_PROGRESS) every = !points ? 0 : points < 10 ? 1 : 2;
  }
  // From the start the reader's own Sync Progress means BookFusion for its books.
  if (settings.triggers != TRIGGERS_FORM) {
    if (!settings.triggers) autoOn |= 1 << ON_MENU;
    saveTriggers();
  }
}

static void automaticScreen(void) {
  const char *note = "";
  for (int at = 0;;) {
    int y = header("Automatic sync");
    rowsShown = 0;
    for (int i = 0; i < TRIGGERS; i++) {
      char label[48];
      const int n = putText(label, putText(label, 0, sizeof label, triggerText[i]), sizeof label, ": ");
      putText(label, n, sizeof label, !(autoOn & 1 << i) ? "off" : i == ON_PROGRESS ? everyText[every] : "on");
      y = option(i, y, label, i == at);
    }
    // One call each: the firmware takes 200 bytes of text at a time.
    static const char *const about[] = {
        "Each one joins Wi-Fi, which takes a few seconds. If you read in two places it asks you, or at sleep leaves both "
        "alone.",
        "Changes start once you leave Plugins and open it again, or restart.",
        "All but closing need a CrossPoint that can run apps then."};
    if (note[0]) {
      line(pad, y, screenW - 2 * pad, note, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
      y += lineSmall;
    }
    for (int i = 0; i < 3; i++) {
      const int w = screenW - 2 * pad, n = slen(about[i]);
      const int h = (textWidth(about[i], n, DSN_FONT_SMALL, 0) / (w - w / 8) + 1) * lineSmall;
      if (y + pad / 2 + h > screenH - hintH) break;
      dsn_text_box(pad, y + pad / 2, w, h, about[i], n, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 4, 0);
      y += h + pad / 2;
    }
    drawHints("Back\nChange", 0);
    dsn_refresh();
    const int done = pick(dsn_wait_event(), &at, TRIGGERS);
    if (done < 0) return;
    if (!done) continue;
    const int was = autoOn, wasEvery = every;
    if (at == ON_PROGRESS && autoOn & 1 << at && every < 2) {
      every++;
    } else {
      autoOn ^= 1 << at;
      if (at == ON_PROGRESS) every = 0;
    }
    if (saveTriggers()) {
      note = "";
    } else {
      note = "Could not save this to the card.";
      autoOn = was;
      every = wasEvery;
    }
  }
}

static const char *const folderText[] = {"the top of the card", "one for each author", "BookFusion", "BookFusion, one for each author"};
static void settingsScreen(void) {
  const char *note = "";
  for (int at = 0;;) {
    char label[80];
    int y = header("Settings");
    rowsShown = 0;
    y = option(0, y, settings.highlights ? "Sync highlights: on" : "Sync highlights: off", at == 0);
    y = option(1, y, settings.time ? "Send reading time: on" : "Send reading time: off", at == 1);
    putText(label, putText(label, 0, sizeof label, "Download folder: "), sizeof label, folderText[settings.folder]);
    y = option(2, y, label, at == 2);
    y = option(3, y, settings.author ? "File name: title and author" : "File name: title", at == 3);
    y = option(4, y, "Unlink this reader", at == 4);
    line(pad, y, screenW - 2 * pad, note, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
    drawHints("Back\nChange", 0);
    dsn_refresh();
    const int done = pick(dsn_wait_event(), &at, 5);
    if (done < 0) return;
    if (!done) continue;
    note = "";
    if (at == 4) {
      static const char *const sure[] = {"Unlink", "Stay signed in"};
      if (choose("Unlink this reader", "It signs out of BookFusion. Your books and places stay here, and stop syncing until you sign in again.",
                 sure, 2) == 0) {
        token[0] = 0;
        saveToken();  // an empty one: the BookFusion plugin's is not to be taken over again
        online = 0;
        note = "Unlinked.";
      }
      continue;
    }
    if (at == 2) settings.folder = (settings.folder + 1) % FOLDERS;
    else *settingAt[at] = !*settingAt[at];
    if (!saveSettings()) note = "Could not save this to the card.";
  }
}

// What the sync program left: the book it was for and what came of it.
static void takeResult(void) {
  char path[128];
  unsigned done[2];
  const int len = dsn_config_path(DONE_FILE, path, sizeof path);
  if (len <= 0 || dsn_fs_read(path, len, done, sizeof done) != sizeof done) return;
  dsn_fs_delete(path, len);
  for (int i = 0; i < bookCount; i++)
    if (books[i].id == done[0] && done[1] <= NOTE_FAILED) books[i].note = (enum Note)done[1];
}
static void openSync(const struct Entry *e) {
  char path[128];
  const int len = dsn_config_path(BOOK_FILE, path, sizeof path);
  if (!token[0] && !signIn()) return;
  if (len > 0 && dsn_fs_write(path, len, e->path, slen(e->path)) >= 0) openProgram("sync.bin");
  pause("BookFusion", "sync.bin is missing, or the card is full. Installing BookFusion again brings it back.");
}

int main(void) {
  start();
  char path[128], b;
  const int len = dsn_config_path("app-events.jsonl", path, sizeof path);
  if (len > 0 && dsn_fs_read_at(path, len, 0, &b, 1) == 1) openProgram("sync.bin");
  findBooks();
  takeResult();
  loadTriggers();
  for (int selected = bookCount ? ROWS_ABOVE : ROW_LIBRARY;;) {
    const int last = bookCount + ROWS_ABOVE - 1;
    drawList(selected);
    dsn_refresh();
    const unsigned e = dsn_wait_event();
    if (DSN_EV_TYPE(e) == DSN_EV_SWIPE_UP) selected = imin(selected + 4, last);
    if (DSN_EV_TYPE(e) == DSN_EV_SWIPE_DOWN) selected = imax(selected - 4, 0);
    const int done = pick(e, &selected, last + 1);
    if (done < 0) return 0;
    if (!done) continue;
    if (selected >= ROWS_ABOVE) {
      openSync(&books[selected - ROWS_ABOVE]);
    } else if (selected == ROW_AUTOMATIC) {
      automaticScreen();
    } else if (selected == ROW_SETTINGS) {
      settingsScreen();
    } else {
      library();
      findBooks();  // their names were in the library's memory, and one may be new
    }
  }
}
