// Reading Now: a dessen home launcher, ported from KatiePoint's built-in
// BookFusion theme (src/components/themes/bookfusion/BookFusionTheme.cpp):
//
//   (=)  Bookshelf                                    (^)   settings, transfer
//   (Library)  Files   OPDS   Plugins
//   Welcome!
//   You're currently reading
//   [cover] [ card: author / title / (ring) Continue ] [next card, cut]
//   <                     * o o o                        >
//   My Bookshelf                                   View all
//   [cover] [cover] [cover] [cover]             author and title under each
//   > Authors  T. Kingfisher, ...                  View all
//   > Series   The Saint of Steel, ...             View all
//   > Tags     Fantasy, ...                        View all
//
//  - The card is a carousel of up to four opened books. Left and Right, a
//    swipe, or a tap on the chevrons, a dot or the cut card step it.
//  - The rows hold the next books of the shelf: further opened ones, then the
//    rest of the library.
//  - The lines open the Authors & Series app (groups/), as an app cannot open
//    the firmware's own lists. Without that app on the card, a second row of
//    books has their place.
//
// Differences from the firmware theme, forced by the app API:
//  - Covers need a board with PSRAM; elsewhere a cover is set in type.
//  - English labels only.
#include "clix.h"
#include "pen.h"

// ---- layout constants (pixel values from BookFusionTheme.cpp) ----

#define SIDE_INSET 18
#define TOP_INSET 10
#define BOTTOM_GAP 10
#define GAP 8
#define RADIUS 10
#define ROUND_D 40
#define TAB_H 34
#define TAB_PAD 12
#define TAB_GAP 10
#define CARD_BAND_H 170
#define CARD_COVER_W 100
#define CARD_COVER_H 150  // the cover stands proud of the card
#define CARD_OVERHANG 16
#define CARD_GAP 10
#define CARD_W 314  // cover included: leaves room for the next card's cover
#define RING_R 13
#define PAGER_H 36
#define DOT_D 10
#define DOT_GAP 10
#define CHEVRON_H 22
#define SECTION_H 32
#define ROW_COVER_W 82
#define ROW_COVER_H 124
#define ROW_COVER_MIN_H 96  // shrunk to here to fit a second row
#define ROW_GAP 10
#define SELECTED_STROKE 3
#define LINE_H 36
#define LINES 3

#define CAROUSEL_MAX 4
#define ROW_SLOTS 4
#define ROWS_MAX 2
#define BOOKS_MAX (CAROUSEL_MAX + ROWS_MAX * ROW_SLOTS)
#define TABS 4

// ---- state ----

static int W, H, hintH, smallLh, bodyLh;

// Two pages of the shelf: one call gives DSN_SHELF_PAGE_MAX books at most.
#define PAGE_TEXT (DSN_SHELF_PAGE_MAX * DSN_SHELF_RECORD_MAX + 1)
#define REST_TEXT ((BOOKS_MAX - DSN_SHELF_PAGE_MAX) * DSN_SHELF_RECORD_MAX + 1)
static char shelfText[PAGE_TEXT + REST_TEXT];
static struct Book books[BOOKS_MAX];
static int bookCount;
static int carouselCount;  // books[0..carouselCount) are the carousel, the rest the rows
static int rowCount;       // books shown in the rows
static int shown;          // the carousel book on the card

// Covers, each with room for a 3:4 one: {u16 w, u16 h}, then 1-bit rows.
#define CARD_COVER_MAX (4 + (CARD_COVER_H * 3 / 4 + 7) / 8 * CARD_COVER_H)
#define ROW_COVER_MAX (4 + (ROW_COVER_H * 3 / 4 + 7) / 8 * ROW_COVER_H)
static unsigned char cardCovers[CAROUSEL_MAX][CARD_COVER_MAX];
static unsigned char rowCovers[BOOKS_MAX - 1][ROW_COVER_MAX];
static int coverLen[BOOKS_MAX];

static struct {
  struct Rect header, tabs, welcome, card, pager, section, rows, lines;
  int rowLines, rowCoverH, lineCount;
} L;

// Selection, band by band from the top. SEL_CARD stands for whichever book the
// card shows; SEL_LINE + k is the k-th of the lines, SEL_ROW + k the k-th book
// of the rows.
enum { SEL_SETTINGS, SEL_TRANSFER, SEL_TAB, SEL_CARD = SEL_TAB + TABS, SEL_LINE, SEL_ROW = SEL_LINE + LINES };
static int sel = SEL_CARD;

static const int tabDest[TABS] = {DSN_HOME_LIBRARY, DSN_HOME_FILES, DSN_HOME_OPDS, DSN_HOME_PLUGINS};
static const char *const tabLabel[TABS] = {"Library", "Files", "OPDS", "Plugins"};

// What draw() painted, for taps.
static struct Rect tabPill[TABS], viewAll, peek;

static void text(int x, int y, int w, const char *s, int font, int align, int flags) {
  if (w > 0) dsn_text_box(x, y, w, font == DSN_FONT_SMALL ? smallLh : bodyLh, s, slen(s), font, align, 1, flags);
}

// ---- loading ----

static void loadShelf(void) {
  bookCount = loadBooks(0, DSN_SHELF_PAGE_MAX, shelfText, PAGE_TEXT, books);
  if (bookCount == DSN_SHELF_PAGE_MAX)
    bookCount += loadBooks(bookCount, BOOKS_MAX - bookCount, shelfText + PAGE_TEXT, REST_TEXT, books + bookCount);
  // The opened books lead the shelf. With none, a library pick stands in.
  while (carouselCount < CAROUSEL_MAX && carouselCount < bookCount && books[carouselCount].percent >= 0) carouselCount++;
  if (!carouselCount && bookCount) carouselCount = 1;
}

static unsigned char *coverOf(int i) { return i < carouselCount ? cardCovers[i] : rowCovers[i - carouselCount]; }

// Returns 1 when any cover came.
static int loadCovers(void) {
  int any = 0;
  for (int i = 0; i < carouselCount + rowCount; i++) {
    const int onCard = i < carouselCount;
    const int n = fetchCover(books[i].path, books[i].pathLen, onCard ? CARD_COVER_H : ROW_COVER_H, coverOf(i),
                             onCard ? CARD_COVER_MAX : ROW_COVER_MAX);
    if (n == DSN_ERR_UNAVAILABLE) break;  // no PSRAM: there are none to have
    if (n > 4) coverLen[i] = n, any = 1;
  }
  return any;
}

// ---- the Authors, Series and Tags lines ----

#define GROUPS_DIR "/plugins/groups/"
static const char *const lineLabel[LINES] = {"Authors", "Series", "Tags"};
static char lineText[LINES][200];
static int lineLen[LINES];
static int hasGroups;  // the Authors & Series app is on the card

// Up to three authors of the newest books, from CrossPoint's library index.
static void loadAuthors(void) {
  static char seen[3][64];
  int seenLen[3], n = 0;
  if (clxOpen() != CLX_OK) return;
  for (int k = 0; k < 24 && n < 3; k++) {
    const int i = clxNewest(k);
    const struct ClxRecord *r = i < 0 ? 0 : clxRecord(i);
    struct ClxNames s;
    if (!r || !clxNamesOf(r, &s) || !s.authorLen) continue;
    int len = imin(s.authorLen, 63), again = 0;
    while (len < s.authorLen && len > 0 && ((unsigned char)s.author[len] & 0xc0) == 0x80) len--;
    for (int j = 0; j < n && !again; j++) {
      again = seenLen[j] == len;
      for (int c = 0; c < len && again; c++) again = seen[j][c] == s.author[c];
    }
    if (again) continue;
    if (n) lineText[0][lineLen[0]++] = ',', lineText[0][lineLen[0]++] = ' ';
    for (int c = 0; c < len; c++) lineText[0][lineLen[0]++] = seen[n][c] = s.author[c];
    seenLen[n++] = len;
  }
}

// The series and tags as the Authors & Series app left them when it last read
// the books; until then, what to do about it.
static void loadLines(void) {
  static const char app[] = GROUPS_DIR "app.bin", file[] = GROUPS_DIR "lines.txt", none[] = "Open to find them";
  char both[400];
  hasGroups = dsn_fs_read_at(app, sizeof app - 1, 0, both, 1) == 1;
  if (!hasGroups) return;
  loadAuthors();
  const int n = dsn_fs_read_at(file, sizeof file - 1, 0, both, sizeof both);
  for (int l = 1, i = 0; l < LINES; l++) {
    const char *s = n > 0 ? both + i : none;
    const int end = n > 0 ? n : (int)sizeof none - 1;
    int len = 0;
    while ((n > 0 ? i + len : len) < end && s[len] != '\n') len++;
    i += len + 1;
    len = imin(len, (int)sizeof lineText[l]);
    for (int c = 0; c < len; c++) lineText[l][c] = s[c];
    lineLen[l] = len;
  }
}

// ---- layout ----

static int rowH(void) { return L.rowCoverH + 4 + 2 * smallLh; }

// The bands from the header to the pager, from y down. Returns the next y.
static int topBands(int x, int y, int w) {
  L.header = (struct Rect){x, y, w, ROUND_D};
  y += ROUND_D + GAP;
  L.tabs = (struct Rect){x, y, w, TAB_H};
  y += TAB_H + GAP;
  L.welcome = (struct Rect){x, y, w, bodyLh + smallLh};
  y += L.welcome.h + 6;
  L.card = (struct Rect){x, y, w, CARD_BAND_H};
  y += CARD_BAND_H + 4;
  L.pager = (struct Rect){x, y, w, PAGER_H};
  return y + PAGER_H + GAP;
}

// Portrait stacks everything; a wide screen puts the rows in a second column.
static void computeLayout(void) {
  const int x = SIDE_INSET, w = imax(1, W - 2 * SIDE_INSET), bottom = H - hintH - BOTTOM_GAP;
  int rx = x, rw = w, y = TOP_INSET;
  if (W > H) {
    const int colW = (w - 2 * GAP) / 2;
    topBands(x, y, colW);
    rx = x + colW + 2 * GAP;
    rw = w - colW - 2 * GAP;
  } else {
    y = topBands(x, y, w);
  }
  L.section = (struct Rect){rx, y, rw, SECTION_H};
  y += SECTION_H + 4;
  L.rows = (struct Rect){rx, y, rw, imax(0, bottom - y)};
  const int lines = hasGroups ? ROWS_MAX - 1 : ROWS_MAX;
  // One row keeps its full height when the lines fit under it; on a short
  // screen it gives some up for them.
  const int room = hasGroups ? L.rows.h - LINES * LINE_H - GAP : (L.rows.h - (ROWS_MAX - 1) * GAP) / ROWS_MAX;
  L.rowCoverH = iclamp(room - 4 - 2 * smallLh, ROW_COVER_MIN_H, ROW_COVER_H);
  L.rowLines = iclamp((L.rows.h + GAP) / (rowH() + GAP), 0, lines);
  if (hasGroups) {
    const int used = L.rowLines * (rowH() + GAP);
    L.lineCount = iclamp((L.rows.h - used) / LINE_H, 0, LINES);
    L.lines = (struct Rect){rx, y + used, rw, L.lineCount * LINE_H};
  }
  rowCount = iclamp(bookCount - carouselCount, 0, L.rowLines * ROW_SLOTS);
}

static struct Rect rowTile(int k) {
  const int w = (L.rows.w - (ROW_SLOTS - 1) * ROW_GAP) / ROW_SLOTS;
  return (struct Rect){L.rows.x + k % ROW_SLOTS * (w + ROW_GAP), L.rows.y + k / ROW_SLOTS * (rowH() + GAP), w, rowH()};
}

static struct Rect lineRect(int k) { return (struct Rect){L.lines.x, L.lines.y + k * LINE_H, L.lines.w, LINE_H}; }

static struct Rect settingsButton(void) { return (struct Rect){L.header.x, L.header.y, ROUND_D, ROUND_D}; }
static struct Rect transferButton(void) {
  return (struct Rect){L.header.x + L.header.w - ROUND_D, L.header.y, ROUND_D, ROUND_D};
}
static struct Rect pagerEnd(int right) {
  const int w = imax(CHEVRON_H + 16, L.pager.w / 5);
  return (struct Rect){right ? L.pager.x + L.pager.w - w : L.pager.x, L.pager.y, w, L.pager.h};
}
// A dot's tap target; the dot is in its middle.
static struct Rect pagerDot(int i) {
  const int step = DOT_D + DOT_GAP;
  return (struct Rect){L.pager.x + (L.pager.w - carouselCount * step) / 2 + i * step, L.pager.y, step, L.pager.h};
}

// ---- header and tabs ----

static void drawHeader(void) {
  // Settings: three lines in a circle.
  const struct Rect m = settingsButton();
  int cx = m.x + m.w / 2, cy = m.y + m.h / 2;
  dsn_stroke(m.x, m.y, m.w, m.h, DSN_BLACK, sel == SEL_SETTINGS ? SELECTED_STROKE : 1, m.w / 2, DSN_CORNERS_ALL);
  for (int i = -1; i <= 1; i++) dsn_fill(cx - 8, cy + i * 6 - 1, 16, 2, DSN_BLACK);

  // Transfer: an arrow over a tray, on a filled circle.
  const struct Rect u = transferButton();
  cx = u.x + u.w / 2;
  cy = u.y + u.h / 2;
  dsn_fill_round(u.x, u.y, u.w, u.h, DSN_BLACK, u.w / 2, DSN_CORNERS_ALL);
  if (sel == SEL_TRANSFER)
    dsn_stroke(u.x - 5, u.y - 5, u.w + 10, u.h + 10, DSN_BLACK, SELECTED_STROKE, u.w / 2 + 5, DSN_CORNERS_ALL);
  dsn_fill(cx - 1, cy - 9, 2, 12, DSN_WHITE);
  dsn_triangle(cx - 6, cy - 4, cx + 5, cy - 4, cx, cy - 10, DSN_WHITE);
  dsn_fill(cx - 8, cy + 6, 16, 2, DSN_WHITE);
  dsn_fill(cx - 8, cy + 2, 2, 6, DSN_WHITE);
  dsn_fill(cx + 6, cy + 2, 2, 6, DSN_WHITE);

  const int x = m.x + m.w + 14;
  text(x, L.header.y + (ROUND_D - bodyLh) / 2, u.x - 8 - x, "Bookshelf", DSN_FONT_BODY, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
}

// Library in a pill, the others plain; the selected one filled.
static void drawTabs(void) {
  int x = L.tabs.x;
  for (int k = 0; k < TABS; k++) {
    const int w = imin(textWidth(tabLabel[k], slen(tabLabel[k]), DSN_FONT_SMALL, 0) + 2 * TAB_PAD + 2,
                       L.tabs.x + L.tabs.w - x);
    const struct Rect r = {x, L.tabs.y, imax(0, w), L.tabs.h};
    tabPill[k] = r;
    if (r.w <= 2 * TAB_PAD) continue;
    const int selected = sel == SEL_TAB + k;
    if (selected) dsn_fill_round(r.x, r.y, r.w, r.h, DSN_BLACK, r.h / 2, DSN_CORNERS_ALL);
    else if (k == 0) dsn_stroke(r.x, r.y, r.w, r.h, DSN_BLACK, 1, r.h / 2, DSN_CORNERS_ALL);
    text(r.x + TAB_PAD, r.y + (r.h - smallLh) / 2, r.w - 2 * TAB_PAD, tabLabel[k], DSN_FONT_SMALL, DSN_ALIGN_CENTER,
         selected ? DSN_TEXT_INVERTED : 0);
    x += w + TAB_GAP;
  }
}

// ---- covers ----

// Book i's cover in box, or one set in type: its title between two rules, on
// black or white by its path. Returns the drawn rect.
static struct Rect drawBookCover(int i, struct Rect box, int bottomAlign, int centre) {
  if (coverLen[i] > 4) return drawCover(coverOf(i), coverLen[i], box, bottomAlign, centre);
  const struct Book *b = &books[i];
  const int dark = (b->hash >> 8) & 1u, ink = dark ? DSN_WHITE : DSN_BLACK;
  if (dark) dsn_fill_round(box.x, box.y, box.w, box.h, DSN_BLACK, 4, DSN_CORNERS_ALL);
  else dsn_stroke(box.x, box.y, box.w, box.h, DSN_BLACK, 1, 4, DSN_CORNERS_ALL);
  dsn_fill(box.x + 8, box.y + 12, box.w - 16, 2, ink);
  dsn_fill(box.x + 8, box.y + box.h - 14, box.w - 16, 2, ink);
  const int lines = imax(1, (box.h - 36) / smallLh), h = lines * smallLh;
  dsn_text_box(box.x + 6, box.y + (box.h - h) / 2, box.w - 12, h, b->title, b->titleLen, DSN_FONT_SMALL,
               DSN_ALIGN_CENTER, lines, DSN_TEXT_BOLD | (dark ? DSN_TEXT_INVERTED : 0));
  return box;
}

// ---- the reading strip ----

// A thin track with the read share thick over it, from 12 o'clock.
static void drawRing(int cx, int cy, int percent) {
  dsn_stroke(cx - RING_R, cy - RING_R, 2 * RING_R + 1, 2 * RING_R + 1, DSN_BLACK, 1, RING_R, DSN_CORNERS_ALL);
  const int sweep = imin(percent, 100) * 360 / 100;
  if (sweep > 0) penArc(cx, cy, RING_R, RING_R, 270, 270 + sweep, 1);
  else penDot(cx, cy - RING_R, 2);
}

// One card from x, cut at right: the cover over its left edge, author, title,
// the ring.
static void drawCard(int x, int right, int i, int selected) {
  const struct Book *b = &books[i];
  const struct Rect c = {x + CARD_COVER_W / 2, L.card.y + CARD_OVERHANG, CARD_W - CARD_COVER_W / 2,
                         L.card.h - CARD_OVERHANG};
  const struct Rect box = {x, L.card.y, CARD_COVER_W, CARD_COVER_H};
  dsn_set_clip(0, box.y, right, L.card.h);
  const struct Rect art = drawBookCover(i, box, 0, 1);
  // The card's outline breaks around the cover: what is right of it, then
  // what is under it.
  const int ax = art.x + art.w + 4, ay = art.y + art.h + 4;
  for (int part = 0; part < 2; part++) {
    if (part) dsn_set_clip(c.x, ay, imax(0, imin(ax, right) - c.x), imax(0, c.y + c.h - ay));
    else dsn_set_clip(ax, c.y, imax(0, right - ax), c.h);
    dsn_stroke(c.x, c.y, c.w, c.h, DSN_BLACK, selected ? SELECTED_STROKE : 1, RADIUS, DSN_CORNERS_ALL);
  }
  dsn_set_clip(0, 0, -1, -1);

  const int tx = box.x + box.w + 14, tw = c.x + c.w - 12 - tx;
  if (c.x + c.w > right) return;  // a cut card shows its cover only
  int y = c.y + 10;
  if (b->authorLen) text(tx, y, tw, b->author, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  y += smallLh + 2;
  // The title takes one line or two, whatever is left above the ring.
  const int ringY = c.y + c.h - 12 - RING_R, room = ringY - RING_R - 4 - y;
  const int lines = iclamp(textWidth(b->title, b->titleLen, DSN_FONT_BODY, DSN_TEXT_BOLD) > tw ? 2 : 1, 1,
                           imax(1, room / bodyLh));
  dsn_text_box(tx, y, tw, lines * bodyLh, b->title, b->titleLen, DSN_FONT_BODY, DSN_ALIGN_LEFT, lines, DSN_TEXT_BOLD);
  drawRing(tx + RING_R + 1, ringY, imax(0, b->percent));
  text(tx + 2 * RING_R + 14, ringY - smallLh / 2, tw - 2 * RING_R - 14, b->percent > 0 ? "Continue" : "Start reading",
       DSN_FONT_SMALL, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
}

static void drawChevron(struct Rect r, int dir) {
  const int half = CHEVRON_H / 2, x = r.x + r.w / 2 + dir * half / 2, cy = r.y + r.h / 2;
  penLine(x - dir * half, cy - half, x, cy, 1);
  penLine(x, cy, x - dir * half, cy + half, 1);
}

static void drawStrip(void) {
  text(L.welcome.x, L.welcome.y, L.welcome.w, "Welcome!", DSN_FONT_BODY, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
  text(L.welcome.x, L.welcome.y + bodyLh, L.welcome.w,
       carouselCount && books[0].percent >= 0 ? "You're currently reading" : "Pick something to read", DSN_FONT_SMALL,
       DSN_ALIGN_LEFT, 0);
  peek = (struct Rect){0, 0, 0, 0};
  if (!carouselCount) {
    const struct Rect c = {L.card.x, L.card.y + CARD_OVERHANG, L.card.w, L.card.h - CARD_OVERHANG};
    dsn_stroke(c.x, c.y, c.w, c.h, DSN_BLACK, sel == SEL_CARD ? SELECTED_STROKE : 1, RADIUS, DSN_CORNERS_ALL);
    text(c.x + 12, c.y + (c.h - smallLh) / 2, c.w - 24, "No books yet. Open one from Files.", DSN_FONT_SMALL,
         DSN_ALIGN_CENTER, 0);
    return;
  }
  // The strip runs under the screen's edge, or the second column's.
  const int right = W > H ? L.card.x + L.card.w : W;
  drawCard(L.card.x, imax(right, L.card.x + CARD_W), shown, sel == SEL_CARD);
  const int nx = L.card.x + CARD_W + CARD_GAP;
  if (shown + 1 < carouselCount && nx < right) {
    drawCard(nx, right, shown + 1, 0);
    peek = (struct Rect){nx, L.card.y, right - nx, L.card.h};
  }

  if (carouselCount < 2) return;
  drawChevron(pagerEnd(0), -1);
  drawChevron(pagerEnd(1), 1);
  for (int i = 0; i < carouselCount; i++) {
    const struct Rect d = pagerDot(i);
    const int x = d.x + (d.w - DOT_D) / 2, y = d.y + (d.h - DOT_D) / 2;
    if (i == shown) dsn_fill_round(x, y, DOT_D, DOT_D, DSN_BLACK, DOT_D / 2, DSN_CORNERS_ALL);
    else dsn_stroke(x, y, DOT_D, DOT_D, DSN_BLACK, 1, DOT_D / 2, DSN_CORNERS_ALL);
  }
}

// ---- the rows ----

static void drawRows(void) {
  static const char all[] = "View all";
  const int allW = textWidth(all, sizeof all - 1, DSN_FONT_SMALL, DSN_TEXT_BOLD) + 2;
  const struct Rect s = L.section;
  viewAll = (struct Rect){s.x + s.w - allW - 8, s.y, allW + 8, s.h};
  text(s.x, s.y + (s.h - bodyLh) / 2, s.w - viewAll.w - 8, "My Bookshelf", DSN_FONT_BODY, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
  text(viewAll.x + 8, s.y + (s.h - smallLh) / 2, allW, all, DSN_FONT_SMALL, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
  if (!rowCount) {
    if (L.rowLines)
      text(s.x, L.rows.y, s.w, bookCount ? "Add more books to see them here." : "Books you add show up here.",
           DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
    return;
  }
  for (int k = 0; k < rowCount; k++) {
    const int i = carouselCount + k;
    const struct Rect t = rowTile(k), box = {t.x, t.y, imin(t.w, ROW_COVER_W), L.rowCoverH};
    const struct Rect art = drawBookCover(i, box, 1, 0);
    if (sel == SEL_ROW + k)
      dsn_stroke(art.x - 4, art.y - 4, art.w + 8, art.h + 8, DSN_BLACK, SELECTED_STROKE, 7, DSN_CORNERS_ALL);
    const int y = t.y + L.rowCoverH + 4;
    text(t.x, y, t.w, books[i].author, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
    text(t.x, y + smallLh, t.w, books[i].title, DSN_FONT_SMALL, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
  }
}

// "> Authors  T. Kingfisher, ...   View all", a rule over each and under the
// last, the selected one outlined.
static void drawLines(void) {
  static const char all[] = "View all";
  const int allW = textWidth(all, sizeof all - 1, DSN_FONT_SMALL, DSN_TEXT_BOLD) + 2;
  for (int k = 0; k < L.lineCount; k++) {
    const struct Rect r = lineRect(k);
    const int cy = r.y + r.h / 2, ty = cy - smallLh / 2, x = r.x + 18, right = r.x + r.w - allW;
    dsn_fill(r.x, r.y, r.w, 1, DSN_BLACK);
    dsn_triangle(r.x + 1, cy - 5, r.x + 9, cy, r.x + 1, cy + 5, DSN_BLACK);
    text(right, ty, allW, all, DSN_FONT_SMALL, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
    const int w = textWidth(lineLabel[k], slen(lineLabel[k]), DSN_FONT_SMALL, DSN_TEXT_BOLD) + 2;
    text(x, ty, w, lineLabel[k], DSN_FONT_SMALL, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
    const int nx = x + w + 10;
    if (lineLen[k] && right - 8 - nx > 40)
      dsn_text_box(nx, ty, right - 8 - nx, smallLh, lineText[k], lineLen[k], DSN_FONT_SMALL, DSN_ALIGN_LEFT, 1, 0);
    if (sel == SEL_LINE + k)
      dsn_stroke(r.x - 6, r.y + 2, r.w + 12, r.h - 4, DSN_BLACK, 2, 8, DSN_CORNERS_ALL);
  }
  if (L.lineCount) dsn_fill(L.lines.x, L.lines.y + L.lines.h - 1, L.lines.w, 1, DSN_BLACK);
}

static void draw(void) {
  dsn_clear();
  drawHeader();
  drawTabs();
  drawStrip();
  drawRows();
  drawLines();
  if (hintH > 0) {
    drawHints("Files\nOpen", 1);
  }
  dsn_refresh();
}

// ---- input ----

static int stepCarousel(int dir) {
  const int next = iclamp(shown + dir, 0, imax(0, carouselCount - 1));
  if (next == shown) return 0;
  shown = next;
  return 1;
}

// Every stop in turn, round from the last to the first: the header, the tabs,
// each book of the carousel, the rows, the lines.
static int stepAll(int dir) {
  const int cards = imax(1, carouselCount), rows = SEL_CARD + cards, lines = rows + rowCount;
  const int count = lines + L.lineCount;
  const int at = sel < SEL_CARD ? sel : sel == SEL_CARD ? SEL_CARD + shown
                 : sel < SEL_ROW ? lines + sel - SEL_LINE : rows + sel - SEL_ROW;
  const int next = (at + dir + count) % count;
  if (next < SEL_CARD) sel = next;
  else if (next < rows) sel = SEL_CARD, shown = next - SEL_CARD;
  else if (next < lines) sel = SEL_ROW + next - rows;
  else sel = SEL_LINE + next - lines;
  return 1;
}

// Up and Down step between the bands, Left and Right within one; a move off an
// edge stays put. Returns 1 when something changed.
static int navigate(int down, int sideways) {
  const int dir = down ? 1 : -1;
  int next = sel;
  if (!sidewaysKeys) return stepAll(dir);
  if (sel == SEL_CARD) {
    if (sideways) return stepCarousel(dir);
    next = !down ? SEL_TAB : rowCount ? SEL_ROW : L.lineCount ? SEL_LINE : sel;
  } else if (sel >= SEL_ROW) {
    const int k = sel - SEL_ROW + (sideways ? dir : dir * ROW_SLOTS);
    if (k >= 0 && k < rowCount) next = SEL_ROW + k;
    else if (!sideways && !down) next = SEL_CARD;
    // Down onto a shorter row: its last book.
    else if (!sideways && (sel - SEL_ROW) / ROW_SLOTS < (rowCount - 1) / ROW_SLOTS) next = SEL_ROW + rowCount - 1;
    else if (!sideways && L.lineCount) next = SEL_LINE;
  } else if (sel >= SEL_LINE) {
    const int k = sel - SEL_LINE + dir;
    if (sideways) return 0;
    if (k >= 0) next = SEL_LINE + imin(k, L.lineCount - 1);
    else next = rowCount ? SEL_ROW : SEL_CARD;
  } else if (sel >= SEL_TAB) {
    const int k = sel - SEL_TAB;
    if (sideways) next = SEL_TAB + iclamp(k + dir, 0, TABS - 1);
    else next = down ? SEL_CARD : k < TABS / 2 ? SEL_SETTINGS : SEL_TRANSFER;
  } else if (sideways) {
    next = down ? SEL_TRANSFER : SEL_SETTINGS;
  } else if (down) {
    next = sel == SEL_SETTINGS ? SEL_TAB : SEL_TAB + TABS - 1;
  }
  if (next == sel) return 0;
  sel = next;
  return 1;
}

static void openBook(int i) {
  if (i < bookCount) dsn_open_book(books[i].path, books[i].pathLen);
  else dsn_open_home(DSN_HOME_FILES);
}

// The Authors & Series app, at one of its lists: which one is left for it in a
// file, as an app cannot be opened with a word.
static void openLine(int k) {
  static const char app[] = GROUPS_DIR "app.bin", file[] = GROUPS_DIR "open.txt";
  dsn_fs_write(file, sizeof file - 1, "ast" + k, 1);
  dsn_open_app(app, sizeof app - 1);
}

static void openSelected(void) {
  if (sel == SEL_SETTINGS) dsn_open_home(DSN_HOME_SETTINGS);
  else if (sel == SEL_TRANSFER) dsn_open_home(DSN_HOME_TRANSFER);
  else if (sel < SEL_CARD) dsn_open_home(tabDest[sel - SEL_TAB]);
  else if (sel >= SEL_LINE && sel < SEL_ROW) openLine(sel - SEL_LINE);
  else openBook(sel == SEL_CARD ? shown : carouselCount + sel - SEL_ROW);
}

// Returns 1 when the tap changed what is shown; opening a screen ends the app.
static int tap(int x, int y) {
  if (contains(settingsButton(), x, y)) dsn_open_home(DSN_HOME_SETTINGS);
  else if (contains(transferButton(), x, y)) dsn_open_home(DSN_HOME_TRANSFER);
  else if (contains(viewAll, x, y)) dsn_open_home(DSN_HOME_LIBRARY);
  for (int k = 0; k < TABS; k++)
    if (contains(tabPill[k], x, y)) dsn_open_home(tabDest[k]);
  for (int k = 0; k < rowCount; k++)
    if (contains(rowTile(k), x, y)) openBook(carouselCount + k);
  for (int k = 0; k < L.lineCount; k++)
    if (contains(lineRect(k), x, y)) openLine(k);
  if (carouselCount > 1) {
    if (contains(peek, x, y) || contains(pagerEnd(1), x, y)) return stepCarousel(1);
    if (contains(pagerEnd(0), x, y)) return stepCarousel(-1);
    for (int i = 0; i < carouselCount; i++)
      if (contains(pagerDot(i), x, y)) return stepCarousel(i - shown);
  }
  if (contains(L.card, x, y)) openBook(shown);
  return 0;
}

int main(void) {
  loadKeys();
  dsn_device_info info;
  for (int i = 0; i < (int)sizeof info; i++) ((unsigned char *)&info)[i] = 0;
  dsn_device(&info, sizeof info);
  W = dsn_screen_width();
  H = dsn_screen_height();
  hintH = info.hint_height;
  smallLh = dsn_line_height(DSN_FONT_SMALL);
  bodyLh = dsn_line_height(DSN_FONT_BODY);

  loadShelf();
  loadLines();
  computeLayout();
  draw();
  if (loadCovers()) draw();

  for (;;) {
    const unsigned e = dsn_wait_event();
    int changed = 0;
    switch (DSN_EV_TYPE(e)) {
      case DSN_EV_BACK: dsn_open_home(DSN_HOME_FILES); break;
      case DSN_EV_CONFIRM: openSelected(); break;
      case DSN_EV_TAP: changed = tap(DSN_EV_X(e), DSN_EV_Y(e)); break;
      case DSN_EV_PREV: changed = navigate(0, isSideways(e)); break;
      case DSN_EV_NEXT: changed = navigate(1, isSideways(e)); break;
      case DSN_EV_SWIPE_LEFT: changed = stepCarousel(1); break;
      case DSN_EV_SWIPE_RIGHT: changed = stepCarousel(-1); break;
    }
    if (changed) draw();
  }
}
