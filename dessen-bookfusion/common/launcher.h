// What the launchers share: rectangles, the bits of libc they use, the
// shelf, covers and the home menu's destinations. Static inline, so an app pays only for what it
// calls.
#pragma once
#include "dessen.h"
#include "icons.h"

struct Rect {
  int x, y, w, h;
};

static inline int slen(const char *s) {
  int n = 0;
  while (s[n]) n++;
  return n;
}
static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline int iclamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int iabs(int v) { return v < 0 ? -v : v; }
static inline int contains(struct Rect r, int x, int y) { return r.w > 0 && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

static inline int textWidth(const char *s, int n, int font, int flags) { return (int)(dsn_measure_text(s, n, font, flags) >> 16); }

static inline int putNumber(char *out, int v) {
  int n = 0, place = 1;
  while (v / place >= 10) place *= 10;
  for (; place > 0; place /= 10) out[n++] = (char)('0' + v / place % 10);
  return n;
}

// ---- keys ----

// Left and Right come as PREV and NEXT, marked sideways only by a firmware that
// bothers to. CrossPoint's (PR #4559) does not without a fix, so all four keys
// look like Up and Down there. Until a marked one is seen, an app must let PREV
// and NEXT alone reach everything. Once seen, that is kept in the app's folder,
// so the next visit starts with both directions.
#ifndef SIDEWAYS_KEYS
#define SIDEWAYS_KEYS 0  // 1 in tests: as if one had been seen
#endif
static int sidewaysKeys = SIDEWAYS_KEYS;
static inline int keysPath(char *path, int cap) { return dsn_config_path("sideways.txt", path, cap); }
static inline void loadKeys(void) {
  char path[128], c;
  const int n = keysPath(path, sizeof path);
  if (n > 0 && dsn_fs_read(path, n, &c, 1) > 0) sidewaysKeys = 1;
}
static inline int isSideways(unsigned e) {
  if (!(e & DSN_EV_SIDEWAYS)) return 0;
  if (!sidewaysKeys) {
    char path[128];
    const int n = keysPath(path, sizeof path);
    sidewaysKeys = 1;
    if (n > 0) dsn_fs_write(path, n, "1", 1);
  }
  return 1;
}
// Draws the button hints: Back's and Confirm's labels as "Back\nOpen", then the
// front pair. A grid always calls them Left and Right; a list says Up and Down
// for as long as that is what they do there.
static inline void drawHints(const char *labels, int grid) {
  char out[48];
  int n = 0;
  for (const char *s = labels; *s && n < 32; s++) out[n++] = *s;
  for (const char *s = grid || sidewaysKeys ? "\nLeft\nRight" : "\nUp\nDown"; *s; s++) out[n++] = *s;
  dsn_button_hints(out, n);
}

// ---- books ----

struct Book {
  const char *path;
  const char *title;
  const char *author;
  int pathLen, titleLen, authorLen;
  int percent;  // 0..100 for an opened book, -1 for one only added
  unsigned hash;
};

// FNV-1a over the path: what a book's looks are picked by.
static inline unsigned pathHash(const char *s, int n) {
  unsigned h = 2166136261u;
  for (int i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 16777619u;
  return h;
}

// `count` books of the shelf from `first` on, newest first: the opened ones,
// then the rest of the library. Their strings live in text, which takes
// count * DSN_SHELF_RECORD_MAX + 1 bytes. Returns how many there are.
static inline int loadBooks(int first, int count, char *text, int cap, struct Book *books) {
  int bookCount = 0;
  int n = dsn_recent_shelf((unsigned)first, count, text, cap - 1);
  if (n < 0 && first == 0) n = dsn_recents(text, cap - 1);
  if (n <= 0 || n >= cap) return 0;
  text[n] = 0;
  char *p = text;
  while (*p && bookCount < count) {
    char *fields[4] = {p, 0, 0, 0};
    int f = 1;
    char *e = p;
    while (*e && *e != '\n') {
      if (*e == '\t' && f < 4) {
        *e = 0;
        fields[f++] = e + 1;
      }
      e++;
    }
    const int more = *e == '\n';
    *e = 0;
    if (fields[1] && fields[0][0]) {  // a blank line is an unreadable entry
      struct Book *b = &books[bookCount++];
      b->path = fields[0];
      b->pathLen = slen(b->path);
      b->title = fields[1][0] ? fields[1] : fields[0];
      b->titleLen = slen(b->title);
      b->author = fields[2] ? fields[2] : "";
      b->authorLen = slen(b->author);
      const int pct = dsn_book_progress(b->path, b->pathLen);
      b->percent = pct >= 0 && pct <= 100 ? pct : -1;
      b->hash = pathHash(b->path, b->pathLen);
    }
    p = more ? e + 1 : e;
  }
  return bookCount;
}

// A cover fitted into box at the artwork's aspect (scaled up or down),
// bottom-aligned or top-aligned, left-aligned or centred. Returns the rect.
static inline struct Rect drawCover(const unsigned char *c, int len, struct Rect box, int bottomAlign, int centerX) {
  const int cw = c[0] | c[1] << 8, ch = c[2] | c[3] << 8;
  int w = box.w, h = ch * box.w / imax(1, cw);
  if (h > box.h) {
    h = box.h;
    w = cw * box.h / imax(1, ch);
  }
  const int x = centerX ? box.x + (box.w - w) / 2 : box.x;
  const int y = bottomAlign ? box.y + box.h - h : box.y;
  dsn_bitmap(x, y, w, h, c + 4, len - 4, cw, ch, DSN_BITMAP_BW, DSN_BITMAP_STRETCH, DSN_BLACK, 0);
  dsn_stroke(x, y, w, h, DSN_BLACK, 1, 0, 0);
  return (struct Rect){x, y, w, h};
}

// The firmware's coverless look: a black lower two-thirds under a white band.
static inline struct Rect drawPlaceholder(struct Rect box) {
  const int w = imin(box.w, box.h * 2 / 3);
  const struct Rect r = {box.x + (box.w - w) / 2, box.y, w, box.h};
  dsn_fill_round(r.x, r.y + r.h / 3, r.w, r.h - r.h / 3, DSN_BLACK, 8, 12);  // bottom corners
  dsn_stroke(r.x, r.y, r.w, r.h, DSN_BLACK, 1, 8, DSN_CORNERS_ALL);
  return r;
}

// A cover at `height`, or shorter when it will not fit the buffer at that
// height. Returns dsn_book_cover's answer.
static inline int fetchCover(const char *path, int pathLen, int height, unsigned char *buf, int cap) {
  int n;
  do {
    n = dsn_book_cover(path, pathLen, height, buf, cap);
    height = height * 3 / 4;
  } while (n == DSN_ERR_TOO_BIG && height >= 16);
  return n;
}

// ---- the home menu ----

#define HOME_ITEMS 6
#define HOME_ICON 32
static const int homeDest[HOME_ITEMS] = {DSN_HOME_LIBRARY, DSN_HOME_FILES,    DSN_HOME_OPDS,
                                         DSN_HOME_PLUGINS, DSN_HOME_TRANSFER, DSN_HOME_SETTINGS};
static const char *const homeLabel[HOME_ITEMS] = {"Library", "Files", "OPDS", "Plugins", "Transfer", "Settings"};

static inline void drawHomeIcon(int dest, int x, int y) {
  const unsigned char *mask = 0;
  switch (dest) {
    case DSN_HOME_LIBRARY: mask = ic_library; break;
    case DSN_HOME_FILES: mask = ic_folder; break;
    case DSN_HOME_TRANSFER: mask = ic_transfer; break;
    case DSN_HOME_SETTINGS: mask = ic_settings2; break;
    case DSN_HOME_OPDS:
      dsn_bitmap(x, y, HOME_ICON, HOME_ICON, ic_globe, sizeof ic_globe, 30, 30, DSN_BITMAP_BW,
                 DSN_BITMAP_CENTER, DSN_BLACK, 0);
      return;
    case DSN_HOME_PLUGINS:
      dsn_bitmap(x, y, HOME_ICON, HOME_ICON, ic_puzzle, sizeof ic_puzzle, 30, 30, DSN_BITMAP_BW,
                 DSN_BITMAP_CENTER, DSN_BLACK, 0);
      return;
  }
  if (mask)
    dsn_bitmap(x, y, HOME_ICON, HOME_ICON, mask, 128, 32, 32, DSN_BITMAP_MASK, DSN_BITMAP_CENTER, DSN_BLACK, 0);
}
