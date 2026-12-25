// Authors & Series: a dessen app, ported from KatiePoint's built-in group
// browser (src/activities/home/GroupBrowserActivity.cpp). The library as
// folders, by author, series or tag, each with how many books it has; the
// books that have none follow them. A series' books are in reading order.
//
// Authors come from CrossPoint's library index. Series and tags are not in
// it, so each EPUB is read once for them (epubmeta.h) and what it says is kept
// in the app's folder, in catNNN.bin; only new and changed books are read
// after that. Other apps use two files there:
//   open.txt   written by a launcher before it opens this app: a, s or t, the
//              list to show. Read once, then deleted.
//   lines.txt  written here after a scan: the newest series, then the newest
//              tags, a line each, for a launcher to show.
#include "epubmeta.h"

#define SIDE 20
#define TOP 10
#define ROW_H 40
#define ICON 24
#define PAD 8
#define TAB_H 34
#define TAB_PAD 12
#define TAB_GAP 10

enum { AUTHORS, SERIES, TAGS, MODES };
static const char *const modeLabel[MODES] = {"Authors", "Series", "Tags"};
static const char *const noneLabel[MODES] = {"No authors found.", "No series found.", "No tags found."};

static int W, H, hintH, smallLh, bodyLh, hasTouch;

// ---- memory ----

struct Group {
  unsigned hash;  // of the name in lower case
  unsigned at;    // the name: file offset in the index (authors) or segment << 16 | offset
  unsigned short count;
  unsigned char len;
  char prefix[13];  // in lower case, for sorting
};
#define GROUPS_MAX 850
#define SLOTS 2048    // of the table that finds a group by its hash
#define ORDERED_MAX 512
#define SYNC_SLOTS 6143  // of the table that finds a book by its key

// A sync, then a scan, then the lists: never two at once.
static union {
  unsigned char bytes[WINDOW_SIZE];
  struct {
    unsigned short tag[CLX_MAX_BOOKS];  // half of each key: the record settles it
    unsigned short slot[SYNC_SLOTS];
  } sync;
  unsigned short rank[CLX_MAX_BOOKS];
  struct {
    struct Group group[GROUPS_MAX];
    union {
      unsigned short slot[SLOTS];
      struct {
        int number;
        unsigned short ordinal;
      } ordered[ORDERED_MAX];
    } u;
  } list;
} arena;
_Static_assert(sizeof arena == WINDOW_SIZE, "the lists and the sync fit the window");

#define BITS (CLX_MAX_BOOKS / 32)
static unsigned scanned[BITS];  // books the catalogue has
static unsigned loose[BITS];    // books in no group
static unsigned member[BITS];   // books of the open group
static inline void setBit(unsigned *b, int i) { b[i >> 5] |= 1u << (i & 31); }
static inline int bit(const unsigned *b, int i) { return b[i >> 5] >> (i & 31) & 1; }
static void clearBits(unsigned *b) {
  for (int i = 0; i < BITS; i++) b[i] = 0;
}
static int popcount(unsigned v) {
  int n = 0;
  for (; v; v &= v - 1) n++;
  return n;
}
static int countBits(const unsigned *b) {
  int n = 0;
  for (int i = 0; i < BITS; i++) n += popcount(b[i]);
  return n;
}
// The k-th set bit.
static int findBit(const unsigned *b, int k) {
  for (int i = 0; i < BITS; i++) {
    const int n = popcount(b[i]);
    if (k >= n) {
      k -= n;
      continue;
    }
    for (int j = 0; j < 32; j++)
      if (b[i] >> j & 1 && k-- == 0) return i * 32 + j;
  }
  return -1;
}

static unsigned hashFold(const char *s, int n) {
  unsigned h = 2166136261u;
  for (int i = 0; i < n; i++) h = (h ^ (unsigned char)lower(s[i])) * 16777619u;
  return h;
}

// ---- the app's files ----

static char appPath[300];
static int appLen;

// The path of a file in the app's folder, in appPath; its length.
static int appFile(const char *name) {
  int n = appLen;
  appPath[n++] = '/';
  while (*name && n < (int)sizeof appPath - 1) appPath[n++] = *name++;
  appPath[n] = 0;
  return n;
}

// ---- the catalogue: catNNN.bin, 3 KB at most each ----
//
// "GRP1", then records: u16 length, u16 ordinal, u32 key, i32 number (series
// position, hundredths), u8 series length, series, u8 tag count, {u8, tag}...

#define SEG_CAP 3072
#define SEG_MAX 999
#define REC_HEAD 12
static unsigned char seg[SEG_CAP] __attribute__((aligned(4)));
static int segLen, segNo;

static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8); }
static void put32(unsigned char *p, unsigned v) { put16(p, v), put16(p + 2, v >> 16); }

static int segPath(int n) {
  char name[] = "cat000.bin";
  name[3] = (char)('0' + n / 100);
  name[4] = (char)('0' + n / 10 % 10);
  name[5] = (char)('0' + n % 10);
  return appFile(name);
}
static void segNew(int n) {
  segNo = n;
  seg[0] = 'G', seg[1] = 'R', seg[2] = 'P', seg[3] = '1';
  segLen = 4;
}
// 0 when there is no such segment. One that is not ours reads as empty.
static int segLoad(int n) {
  if (n > SEG_MAX) return 0;
  const int len = segPath(n);
  const int got = dsn_fs_read_at(appPath, len, 0, seg, SEG_CAP);
  segNew(n);
  if (got < 0) return 0;
  if (got >= 4 && seg[0] == 'G' && seg[1] == 'R' && seg[2] == 'P' && seg[3] == '1') segLen = got;
  return 1;
}
static int segSave(void) {
  const int len = segPath(segNo);
  return dsn_fs_write(appPath, len, seg, segLen) == 0;
}

// The length of the record at `at`, or 0 when what is there is none.
static int recordAt(int at) {
  if (at + REC_HEAD + 2 > segLen) return 0;
  const unsigned char *r = seg + at;
  const int len = (int)le16(r);
  if (len < REC_HEAD + 2 || at + len > segLen) return 0;
  int p = REC_HEAD + 1 + r[REC_HEAD];
  if (p >= len) return 0;
  for (int tags = r[p++]; tags > 0; tags--) {
    if (p >= len) return 0;
    p += 1 + r[p];
  }
  return p == len ? len : 0;
}

// A book as the index describes it: any change to it makes a new key.
static unsigned bookKey(const struct ClxRecord *r) {
  unsigned h = 2166136261u;
  h = (h ^ r->fileSize) * 16777619u;
  h = (h ^ h >> 15 ^ r->modified) * 16777619u;
  h = (h ^ h >> 15 ^ r->nameLen) * 16777619u;
  const unsigned *w = (const void *)r->fold;  // zeroed past foldLen by its writer
  for (int i = 0; i < imin(r->foldLen, 96) / 4; i++) h = (h ^ h >> 15 ^ w[i]) * 16777619u;
  return h ^ h >> 13;
}

// ---- drawing ----

static void text(int x, int y, int w, const char *s, int n, int font, int align, int flags) {
  n = cutText(s, n, 200);
  if (w > 0 && n > 0) dsn_text_box(x, y, w, font == DSN_FONT_SMALL ? smallLh : bodyLh, s, n, font, align, 1, flags);
}

static int headerH(void) { return TOP + bodyLh + 10; }

static void drawTitle(const char *title, int n, int back) {
  const int indent = back && hasTouch ? 28 : 0;
  if (indent) {
    const int cy = TOP + bodyLh / 2;
    for (int i = 0; i < 2; i++) {
      dsn_line(SIDE + 10 + i, cy - 9, SIDE + 1 + i, cy, 2, DSN_BLACK);
      dsn_line(SIDE + 1 + i, cy, SIDE + 10 + i, cy + 9, 2, DSN_BLACK);
    }
  }
  if (hasTouch) dsn_back_button(0, 0, indent ? SIDE + 60 : 0, headerH());
  text(SIDE + indent, TOP, W - 2 * SIDE - indent, title, n, DSN_FONT_BODY, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
  dsn_fill(0, headerH() - 3, W, 3, DSN_BLACK);
}

// A screen of words: a title, then lines of its own.
static void drawMessage(const char *title, const char *a, const char *b, const char *confirm) {
  dsn_clear();
  drawTitle(title, slen(title), 0);
  const int y = headerH() + 24;
  dsn_text_box(SIDE, y, W - 2 * SIDE, 4 * bodyLh, a, slen(a), DSN_FONT_BODY, DSN_ALIGN_LEFT, 4, 0);
  dsn_text_box(SIDE, y + 4 * bodyLh + 8, W - 2 * SIDE, 4 * smallLh, b, slen(b), DSN_FONT_SMALL, DSN_ALIGN_LEFT, 4, 0);
  if (hintH > 0) {
    char hints[40];
    int n = 0;
    for (const char *s = "Back\n"; *s;) hints[n++] = *s++;
    while (*confirm) hints[n++] = *confirm++;
    dsn_button_hints(hints, n);
  }
  dsn_refresh();
}

static void drawScan(int done, int total) {
  char line[48];
  int n = putNumber(line, done);
  for (const char *s = " of "; *s;) line[n++] = *s++;
  n += putNumber(line + n, total);
  for (const char *s = total == 1 ? " book" : " books"; *s;) line[n++] = *s++;
  dsn_clear();
  drawTitle("Reading your books", 18, 0);
  const int y = headerH() + 24, w = W - 2 * SIDE;
  text(SIDE, y, w, "Looking for series and tags", 27, DSN_FONT_BODY, DSN_ALIGN_LEFT, 0);
  dsn_stroke(SIDE, y + bodyLh + 12, w, 16, DSN_BLACK, 1, 8, DSN_CORNERS_ALL);
  const int fill = (w - 6) * done / imax(1, total);
  if (fill >= 10) dsn_fill_round(SIDE + 3, y + bodyLh + 15, fill, 10, DSN_BLACK, 5, DSN_CORNERS_ALL);
  text(SIDE, y + bodyLh + 36, w, line, n, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  static const char note[] =
      "Each book is read once. To stop, hold Back for a second; it goes on from there the next time.";
  dsn_text_box(SIDE, y + bodyLh + 48 + smallLh, w, 4 * smallLh, note, sizeof note - 1, DSN_FONT_SMALL, DSN_ALIGN_LEFT,
               4, 0);
  if (hintH > 0) dsn_button_hints("Stop", 4);
  dsn_refresh();
}

// ---- paths ----

// Where every 16th folder of the index starts, so that one is found without
// walking them all. Filled when first needed.
static unsigned folderAt[CLX_MAX_BOOKS / 16 + 1];
static int foldersKnown;
static char bookPath[DSN_BOOK_PATH_MAX + 1];

// The path of a book, in bookPath; its length, or 0.
static int pathOf(const struct ClxRecord *r) {
  const unsigned end = clx.folderStart + clx.folderLen;
  const unsigned char *p;
  const int id = r->folderId;
  if (id >= clx.folders || clx.folders > CLX_MAX_BOOKS) return 0;
  if (!foldersKnown) {
    unsigned at = clx.folderStart;
    for (int i = 0; i < clx.folders; i++) {
      if (i % 16 == 0) folderAt[i / 16] = at;
      if (at >= end || !(p = peekAt(&clxNames, at, 1))) return 0;
      at += 1u + *p;
    }
    foldersKnown = 1;
  }
  unsigned at = folderAt[id / 16];
  for (int i = id / 16 * 16; i < id; i++) {
    if (!(p = peekAt(&clxNames, at, 1))) return 0;
    at += 1u + *p;
  }
  if (!(p = peekAt(&clxNames, at, 1))) return 0;
  int n = *p;
  if (!(p = peekAt(&clxNames, at + 1, n))) return 0;
  for (int i = 0; i < n; i++) bookPath[i] = (char)p[i];
  if (!n || bookPath[n - 1] != '/') bookPath[n++] = '/';
  struct ClxNames s;
  if (!clxNamesOf(r, &s) || n + s.nameLen > DSN_BOOK_PATH_MAX) return 0;
  for (int i = 0; i < s.nameLen; i++) bookPath[n++] = s.name[i];
  bookPath[n] = 0;
  return n;
}

// ---- sync and scan ----

// What the catalogue was last made for: the index's header and its orders,
// which change with any book added, removed or renamed.
static unsigned indexPrint(void) {
  const unsigned char *p = peekAt(&clxNames, 0, 64);
  unsigned h = 2166136261u;
  for (int i = 0; p && i < 64; i++) h = (h ^ p[i]) * 16777619u;
  for (int i = 0; i < clx.books; i++) {
    if (!(p = peekAt(&clxNames, clx.permStart + 4u * (unsigned)i, 4))) return 0;
    h = (h ^ h >> 15 ^ le32(p)) * 16777619u;
  }
  // Titles and dates can change where nothing else does.
  for (int i = 0; i < clx.books; i++) {
    const struct ClxRecord *r = clxRecord(i);
    if (!r) return 0;
    h = (h ^ h >> 15 ^ r->modified ^ r->fileSize << 7) * 16777619u;
  }
  return h ? h : 1;
}

static int catalogueIsCurrent(unsigned print) {
  unsigned char was[4];
  const int n = appFile("state.bin");
  return print && dsn_fs_read(appPath, n, was, 4) == 4 && le32(was) == print;
}

// Matches the catalogue to the index: books that are gone drop out, the rest
// get the ordinals they have now. Leaves the books it has in `scanned`, and
// the last segment loaded to be added to.
static void syncCatalogue(void) {
  clearBits(scanned);
  for (int i = 0; i < SYNC_SLOTS; i++) arena.sync.slot[i] = 0xffff;
  for (int i = 0; i < clx.books; i++) {
    const struct ClxRecord *r = clxRecord(i);
    const unsigned key = r ? bookKey(r) : 0;
    arena.sync.tag[i] = (unsigned short)(key >> 16);
    unsigned s = key % SYNC_SLOTS;
    while (arena.sync.slot[s] != 0xffff) s = (s + 1) % SYNC_SLOTS;
    arena.sync.slot[s] = (unsigned short)i;
  }
  int last = -1;
  for (int n = 0; segLoad(n); n++) {
    last = n;
    int to = 4, changed = 0;
    for (int at = 4, len; (len = recordAt(at)); at += len) {
      const unsigned key = le32(seg + at + 4);
      // Two copies of a book have one key and a record each.
      int ordinal = -1;
      const struct ClxRecord *r;
      for (unsigned s = key % SYNC_SLOTS; arena.sync.slot[s] != 0xffff; s = (s + 1) % SYNC_SLOTS) {
        const int i = arena.sync.slot[s];
        if (arena.sync.tag[i] == key >> 16 && !bit(scanned, i) && (r = clxRecord(i)) && bookKey(r) == key) {
          ordinal = i;
          break;
        }
      }
      if (ordinal < 0) {
        changed = 1;
        continue;
      }
      setBit(scanned, ordinal);
      if (le16(seg + at + 2) != (unsigned)ordinal) put16(seg + at + 2, (unsigned)ordinal), changed = 1;
      if (to != at)
        for (int i = 0; i < len; i++) seg[to + i] = seg[at + i];
      to += len;
    }
    if (to != segLen) changed = 1;
    segLen = to;
    if (changed) segSave();
  }
  if (last < 0) segNew(0);
  else segLoad(last);
}

// Adds the book just read into `meta`. 0 when the card will not take it.
static int addRecord(int ordinal, unsigned key) {
  const int len = REC_HEAD + 1 + meta.seriesLen + 1 + meta.tagsLen;
  if (segLen + len > SEG_CAP) {
    if (!segSave() || segNo == SEG_MAX) return 0;
    segNew(segNo + 1);
  }
  unsigned char *r = seg + segLen;
  put16(r, (unsigned)len);
  put16(r + 2, (unsigned)ordinal);
  put32(r + 4, key);
  put32(r + 8, (unsigned)meta.number);
  r += REC_HEAD;
  *r++ = (unsigned char)meta.seriesLen;
  for (int i = 0; i < meta.seriesLen; i++) *r++ = (unsigned char)meta.series[i];
  *r++ = (unsigned char)meta.tagCount;
  for (int i = 0; i < meta.tagsLen; i++) *r++ = meta.tags[i];
  segLen += len;
  return 1;
}

#define SAVE_EVERY 4   // books a stopped scan may have to read again
#define DRAW_SECONDS 4  // between two drawings of the bar: each takes the screen a moment

static int scanBooks(void) {
  const int total = clx.books - countBits(scanned);
  if (!total) return 1;
  int done = 0, unsaved = 0, drawn = 0;
  unsigned last = dsn_time();
  drawScan(0, total);
  for (int i = 0; i < clx.books; i++) {
    if (bit(scanned, i)) continue;
    const struct ClxRecord *r = clxRecord(i);
    if (!r) return 0;
    const unsigned key = bookKey(r), size = r->fileSize;
    const int n = pathOf(r);
    if (n > 5 && equalFold(bookPath + n - 5, 5, ".epub", 5)) {
      readEpubMeta(bookPath, n, size, arena.bytes);
    } else {  // an XTC has neither
      meta.seriesLen = meta.tagsLen = meta.tagCount = 0;
      meta.number = NO_NUMBER;
    }
    if (!addRecord(i, key)) return 0;
    done++;
    if (++unsaved == SAVE_EVERY) {
      if (!segSave()) return 0;
      unsaved = 0;
    }
    const unsigned now = dsn_time();
    if (done < total && (now ? now - last >= DRAW_SECONDS : done - drawn >= 20)) {
      drawScan(done, total);
      last = dsn_time();
      drawn = done;
    }
  }
  return !unsaved || segSave();
}

// lines.txt: the series, then the tags, of the books added last, three each.
#define LINE_NAMES 3
#define LINE_NAME_MAX 60
static void writeLines(void) {
  static struct {
    char name[LINE_NAME_MAX];
    int len, rank;
  } best[2][LINE_NAMES];
  for (int i = 0; i < CLX_MAX_BOOKS; i++) arena.rank[i] = 0;
  for (int k = 0; k < clx.books; k++) {
    const int i = clxNewest(k);
    if (i >= 0) arena.rank[i] = (unsigned short)(clx.books - k);
  }
  for (int l = 0; l < 2; l++)
    for (int k = 0; k < LINE_NAMES; k++) best[l][k].rank = best[l][k].len = 0;
  for (int n = 0; segLoad(n); n++)
    for (int at = 4, len; (len = recordAt(at)); at += len) {
      const unsigned char *r = seg + at + REC_HEAD;
      const int rank = arena.rank[le16(seg + at + 2) % CLX_MAX_BOOKS];
      for (int l = 0; l < 2; l++) {
        const unsigned char *s = l ? r + 1 + r[0] + 1 : r;
        if (l && !s[-1]) continue;  // no tags: the first one names the line
        const int sLen = cutText((const char *)s + 1, s[0], LINE_NAME_MAX);
        if (!sLen) continue;
        int put = -1, low = 0;
        for (int k = 0; k < LINE_NAMES; k++) {
          if (equalFold(best[l][k].name, best[l][k].len, (const char *)s + 1, sLen)) put = k;
          if (best[l][k].rank < best[l][low].rank) low = k;
        }
        if (put < 0) put = low;
        if (best[l][put].rank >= rank) continue;
        best[l][put].rank = rank;
        best[l][put].len = sLen;
        for (int i = 0; i < sLen; i++) best[l][put].name[i] = (char)s[1 + i];
      }
    }
  char out[2 * (LINE_NAMES * (LINE_NAME_MAX + 2) + 1)];
  int n = 0;
  for (int l = 0; l < 2; l++) {
    for (int k = 0; k < LINE_NAMES; k++) {
      int top = 0;
      for (int j = 1; j < LINE_NAMES; j++)
        if (best[l][j].rank > best[l][top].rank) top = j;
      if (!best[l][top].rank) break;
      if (k) out[n++] = ',', out[n++] = ' ';
      for (int i = 0; i < best[l][top].len; i++) out[n++] = best[l][top].name[i];
      best[l][top].rank = 0;
    }
    out[n++] = '\n';
  }
  const int len = appFile("lines.txt");
  dsn_fs_write(appPath, len, out, n);
}

// Brings the catalogue up to date. 0 when the card would not take it.
static int updateCatalogue(void) {
  static char checked;
  if (checked) return 1;
  const unsigned print = indexPrint();
  if (!catalogueIsCurrent(print)) {
    syncCatalogue();
    if (!scanBooks()) return 0;
    writeLines();
    unsigned char now[4];
    put32(now, print);
    const int n = appFile("state.bin");
    dsn_fs_write(appPath, n, now, 4);
  }
  checked = 1;
  return 1;
}

// ---- the lists ----

static int mode, tabs;         // tabs: this app was opened by itself, so it shows all three
static int groupCount, looseCount, crowded;
static int open_ = -1;         // the open group, or -1 for the list of them
static int memberCount, ordered;
static int sel, groupSel;      // sel -1 is the tabs
static int top, perPage;

static struct Group *group(int i) { return &arena.list.group[i]; }

// Calls name() for each of a book's names in this mode, or none().
typedef void (*OnName)(int ordinal, const char *s, int n, unsigned at, int number);
typedef void (*OnNone)(int ordinal);

static void eachBook(OnName name, OnNone none) {
  if (mode == AUTHORS) {
    for (int i = 0; i < clx.books; i++) {
      const struct ClxRecord *r = clxRecord(i);
      struct ClxNames s;
      int any = 0;
      if (r && clxNamesOf(r, &s))
        for (int from = 0, to = 0; to <= s.authorLen; to++) {  // "A & B" is two authors
          if (to < s.authorLen && s.author[to] != '&') continue;
          int a = from, b = to;
          while (a < b && s.author[a] == ' ') a++;
          while (b > a && s.author[b - 1] == ' ') b--;
          if (b > a) name(i, s.author + a, b - a, s.authorAt + (unsigned)a, NO_NUMBER), any = 1;
          from = to + 1;
        }
      if (!any) none(i);
    }
    return;
  }
  for (int n = 0; segLoad(n); n++)
    for (int at = 4, len; (len = recordAt(at)); at += len) {
      const unsigned char *r = seg + at;
      const int i = (int)le16(r + 2);
      if (i >= clx.books) continue;
      int p = at + REC_HEAD;
      if (mode == SERIES) {
        if (seg[p]) name(i, (char *)seg + p + 1, seg[p], (unsigned)(n << 16 | (p + 1)), (int)le32(r + 8));
        else none(i);
        continue;
      }
      p += 1 + seg[p];
      const int tags = seg[p++];
      for (int t = 0; t < tags; t++, p += 1 + seg[p])
        name(i, (char *)seg + p + 1, seg[p], (unsigned)(n << 16 | (p + 1)), NO_NUMBER);
      if (!tags) none(i);
    }
}

static void looseBook(int ordinal) { setBit(loose, ordinal); }

static void groupBook(int ordinal, const char *s, int n, unsigned at, int number) {
  (void)number;
  const unsigned h = hashFold(s, n);
  unsigned k = h % SLOTS;
  while (arena.list.u.slot[k] != 0xffff) {
    struct Group *g = group(arena.list.u.slot[k]);
    if (g->hash == h) {
      g->count++;
      return;
    }
    k = (k + 1) % SLOTS;
  }
  if (groupCount == GROUPS_MAX) {  // it stays reachable, after the folders
    crowded = 1;
    setBit(loose, ordinal);
    return;
  }
  arena.list.u.slot[k] = (unsigned short)groupCount;
  struct Group *g = group(groupCount++);
  g->hash = h;
  g->at = at;
  g->count = 1;
  g->len = (unsigned char)n;
  for (int i = 0; i < (int)sizeof g->prefix; i++) g->prefix[i] = i < n ? lower(s[i]) : 0;
}

// A group's name, read from where it is. Returns its length.
static int groupName(const struct Group *g, char *out) {
  int got;
  if (mode == AUTHORS) {
    got = dsn_fs_read_at(CLX_PATH, sizeof CLX_PATH - 1, g->at, out, g->len);
  } else {
    const int n = segPath((int)(g->at >> 16));
    got = dsn_fs_read_at(appPath, n, g->at & 0xffff, out, g->len);
  }
  return got == g->len ? got : 0;
}

static int comparePrefix(const struct Group *a, const struct Group *b) {
  for (int i = 0; i < (int)sizeof a->prefix; i++)
    if (a->prefix[i] != b->prefix[i]) return (unsigned char)a->prefix[i] < (unsigned char)b->prefix[i] ? -1 : 1;
  return 0;
}

static void sortGroups(void) {
  static char an[256], bn[256];
  int gap = 1;
  while (gap < groupCount / 3) gap = gap * 3 + 1;
  for (; gap > 0; gap /= 3)
    for (int i = gap; i < groupCount; i++) {
      const struct Group g = *group(i);
      int j = i;
      for (; j >= gap && comparePrefix(group(j - gap), &g) > 0; j -= gap) *group(j) = *group(j - gap);
      *group(j) = g;
    }
  // Names alike in what is held ("The Lord of the...") are told apart whole.
  for (int i = 1; i < groupCount; i++) {
    const struct Group g = *group(i);
    if (comparePrefix(group(i - 1), &g)) continue;
    const int n = groupName(&g, an);
    int j = i;
    for (; j > 0 && !comparePrefix(group(j - 1), &g); j--) {
      const int m = groupName(group(j - 1), bn);
      int k = 0;
      while (k < n && k < m && lower(an[k]) == lower(bn[k])) k++;
      const int less = k < n && k < m ? (unsigned char)lower(an[k]) < (unsigned char)lower(bn[k]) : n < m;
      if (!less) break;
      *group(j) = *group(j - 1);
    }
    *group(j) = g;
  }
}

static unsigned wanted;  // the hash of the group being opened
static void memberBook(int ordinal, const char *s, int n, unsigned at, int number) {
  (void)at;
  if (hashFold(s, n) != wanted) return;
  if (bit(member, ordinal)) return;
  setBit(member, ordinal);
  if (mode == SERIES && memberCount < ORDERED_MAX) {
    arena.list.u.ordered[memberCount].number = number;
    arena.list.u.ordered[memberCount].ordinal = (unsigned short)ordinal;
  }
  memberCount++;
}
static void nothing(int ordinal) { (void)ordinal; }

static void openGroup(int i) {
  groupSel = i;
  open_ = i;
  wanted = group(i)->hash;
  memberCount = 0;
  clearBits(member);
  eachBook(memberBook, nothing);
  // By number, the ones without after them, by title among equals. A group
  // with more than fit is in title order.
  ordered = mode == SERIES && memberCount <= ORDERED_MAX;
  for (int a = 1; ordered && a < memberCount; a++) {
    const int number = arena.list.u.ordered[a].number, ordinal = arena.list.u.ordered[a].ordinal;
    int b = a;
    for (; b > 0; b--) {
      const int bNumber = arena.list.u.ordered[b - 1].number, bOrdinal = arena.list.u.ordered[b - 1].ordinal;
      if (bNumber < number || (bNumber == number && bOrdinal < ordinal)) break;
      arena.list.u.ordered[b].number = bNumber;
      arena.list.u.ordered[b].ordinal = (unsigned short)bOrdinal;
    }
    arena.list.u.ordered[b].number = number;
    arena.list.u.ordered[b].ordinal = (unsigned short)ordinal;
  }
  sel = 0;
}

static int loadMode(int m) {
  mode = m;
  open_ = -1;
  sel = groupCount = looseCount = crowded = 0;
  if (m != AUTHORS && !updateCatalogue()) return 0;
  clearBits(loose);
  for (int i = 0; i < SLOTS; i++) arena.list.u.slot[i] = 0xffff;
  eachBook(groupBook, looseBook);
  sortGroups();
  looseCount = countBits(loose);
  return 1;
}

static int rowCount(void) { return open_ >= 0 ? memberCount : groupCount + looseCount; }

// The book of a row, or -1 for a folder's.
static int rowBook(int row) {
  if (open_ < 0) return row < groupCount ? -1 : findBit(loose, row - groupCount);
  return ordered ? arena.list.u.ordered[row].ordinal : findBit(member, row);
}

// ---- the list on screen ----

static struct Rect tabPill[MODES];
static int listY(void) { return headerH() + (open_ < 0 && tabs ? 10 + TAB_H : 0) + 10; }
static struct Rect rowRect(int k) { return (struct Rect){SIDE, listY() + k * ROW_H, W - 2 * SIDE - 10, ROW_H}; }

static void drawTabs(void) {
  int x = SIDE;
  for (int m = 0; m < MODES; m++) {
    const int n = slen(modeLabel[m]), w = textWidth(modeLabel[m], n, DSN_FONT_SMALL, 0) + 2 * TAB_PAD + 2;
    const struct Rect r = {x, headerH() + 10, w, TAB_H};
    tabPill[m] = r;
    if (m == mode) dsn_fill_round(r.x, r.y, r.w, r.h, DSN_BLACK, r.h / 2, DSN_CORNERS_ALL);
    if (m == mode && sel < 0)
      dsn_stroke(r.x - 4, r.y - 4, r.w + 8, r.h + 8, DSN_BLACK, 2, r.h / 2 + 4, DSN_CORNERS_ALL);
    text(r.x + TAB_PAD, r.y + (r.h - smallLh) / 2, r.w - 2 * TAB_PAD, modeLabel[m], n, DSN_FONT_SMALL,
         DSN_ALIGN_CENTER, m == mode ? DSN_TEXT_INVERTED : 0);
    x += w + TAB_GAP;
  }
}

static void drawRow(int row, struct Rect r) {
  char name[256], value[12];
  int n = 0, v = 0;
  const int book = rowBook(row);
  if (row == sel) dsn_fill_round(r.x, r.y, r.w, r.h, DSN_LIGHT_GRAY, 6, DSN_CORNERS_ALL);
  if (book < 0) {
    n = groupName(group(row), name);
    v = putNumber(value, group(row)->count);
  } else {
    const struct ClxRecord *rec = clxRecord(book);
    struct ClxNames s;
    if (rec && clxNamesOf(rec, &s)) {
      const char *t = s.title;
      n = s.titleLen;
      if (!n) {  // the file's name without its ending
        t = s.name;
        for (n = s.nameLen; n > 0 && t[n - 1] != '.'; n--) {}
        n = n > 1 ? n - 1 : s.nameLen;
      }
      for (int i = 0; i < n; i++) name[i] = t[i];
      const int len = pathOf(rec), percent = len ? dsn_book_progress(bookPath, len) : -1;
      if (percent >= 0 && percent <= 100) v = putNumber(value, percent), value[v++] = '%';
    }
  }
  dsn_bitmap(r.x + PAD, r.y + (r.h - ICON) / 2, ICON, ICON, book < 0 ? ic_folder24 : ic_book24, 72, ICON, ICON,
             DSN_BITMAP_MASK, DSN_BITMAP_CENTER, DSN_BLACK, 0);
  const int x = r.x + PAD + ICON + PAD, vw = v ? textWidth(value, v, DSN_FONT_SMALL, 0) + 2 : 0;
  const int right = r.x + r.w - PAD;
  if (v) text(right - vw, r.y + (r.h - smallLh) / 2, vw, value, v, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  text(x, r.y + (r.h - smallLh) / 2, right - (v ? vw + PAD : 0) - x, name, n, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
}

static void draw(void) {
  const int rows = rowCount(), y = listY();
  perPage = imax(1, (H - hintH - 10 - y) / ROW_H);
  top = imax(0, sel) / perPage * perPage;
  dsn_clear();
  if (open_ >= 0) {
    char name[256];
    drawTitle(name, groupName(group(open_), name), 1);
  } else {
    drawTitle(tabs ? "Authors & Series" : modeLabel[mode], slen(tabs ? "Authors & Series" : modeLabel[mode]), !tabs);
    if (tabs) drawTabs();
  }
  if (!rows) text(SIDE, y + 10, W - 2 * SIDE, noneLabel[mode], slen(noneLabel[mode]), DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  for (int k = 0; k < perPage && top + k < rows; k++) drawRow(top + k, rowRect(k));
  if (rows > perPage) {
    const int pages = (rows + perPage - 1) / perPage, h = perPage * ROW_H, bar = imax(12, h * perPage / rows);
    dsn_fill(W - 10, y, 1, h, DSN_BLACK);
    dsn_fill(W - 14, y + (h - bar) * (top / perPage) / (pages - 1), 4, bar, DSN_BLACK);
  }
  if (hintH > 0) {
    if (sel < 0) drawHints("Back\nNext tab", 0);
    else if (rows) drawHints("Back\nOpen", 0);
    else dsn_button_hints("Back", 4);
  }
  dsn_refresh();
}

// ---- input ----

static void failScan(void) {
  drawMessage("Authors & Series", "The results could not be saved.", "The card may be full or locked.", "");
  for (;;) {
    const unsigned e = dsn_wait_event();
    if (DSN_EV_TYPE(e) == DSN_EV_BACK || DSN_EV_TYPE(e) == DSN_EV_TAP) dsn_exit(0);
  }
}

static int showMode(int m, int keepTabs) {
  if (m < 0 || m >= MODES || m == mode) return 0;
  if (!loadMode(m)) failScan();
  if (keepTabs) sel = -1;
  return 1;
}

static int activate(int row) {
  if (row < 0 || row >= rowCount()) return 0;
  const int book = rowBook(row);
  if (book < 0) {
    openGroup(row);
    return 1;
  }
  const struct ClxRecord *r = clxRecord(book);
  const int n = r ? pathOf(r) : 0;
  if (n) dsn_open_book(bookPath, n);
  return 0;
}

static int leave(void) {
  if (open_ < 0) dsn_exit(0);
  open_ = -1;
  sel = groupSel;
  return 1;
}

static int moveTo(int row) {
  row = iclamp(row, 0, imax(0, rowCount() - 1));
  if (row == sel) return 0;
  sel = row;
  return 1;
}
static int movePage(int dir) {
  const int page = top / perPage + dir;
  return page < 0 || page * perPage >= rowCount() ? 0 : moveTo(page * perPage);
}

// Up and Down step through the rows, round from the last to the first (by way
// of the tabs, when there are some); Left and Right turn pages, or tabs.
// Confirm on the tabs turns them too, for firmware that does not tell Left and
// Right from Up and Down.
static int navigate(int dir, int sideways) {
  const int rows = rowCount(), hasTabs = tabs && open_ < 0, first = hasTabs ? -1 : 0;
  if (sel < 0 && sideways) return showMode(mode + dir, 1);
  if (sideways) return movePage(dir);
  const int count = rows - first;
  if (count < 2) return 0;
  sel = (sel - first + dir + count) % count + first;
  return 1;
}

static int tap(int x, int y) {
  if (tabs && open_ < 0)
    for (int m = 0; m < MODES; m++)
      if (contains(tabPill[m], x, y)) return showMode(m, 0);
  for (int k = 0; k < perPage && top + k < rowCount(); k++)
    if (contains(rowRect(k), x, y)) return activate(top + k);
  return 0;
}

static int askedMode(void) {
  char c = 0;
  const int n = appFile("open.txt");
  if (dsn_fs_read_at(appPath, n, 0, &c, 1) != 1) return -1;
  dsn_fs_delete(appPath, n);
  return c == 'a' ? AUTHORS : c == 's' ? SERIES : c == 't' ? TAGS : -1;
}

int main(void) {
  loadKeys();
  dsn_device_info info;
  for (int i = 0; i < (int)sizeof info; i++) ((unsigned char *)&info)[i] = 0;
  dsn_device(&info, sizeof info);
  W = dsn_screen_width();
  H = dsn_screen_height();
  hintH = info.hint_height;
  hasTouch = info.has_touch;
  smallLh = dsn_line_height(DSN_FONT_SMALL);
  bodyLh = dsn_line_height(DSN_FONT_BODY);
  appLen = imax(0, dsn_fs_app_dir(appPath, sizeof appPath - 16));

  const int asked = askedMode();
  tabs = asked < 0;
  const int state = clxOpen();
  if (state != CLX_OK || !clx.books) {
    if (state == CLX_UNKNOWN)
      drawMessage("Authors & Series", "This version of CrossPoint keeps its library in a way this app does not know.",
                  "Look for a newer Authors & Series.", "");
    else
      drawMessage("Authors & Series", "CrossPoint has not listed your books yet.",
                  "Open the Library once, then come back.", "Library");
    for (;;) {
      const unsigned type = DSN_EV_TYPE(dsn_wait_event());
      if (type == DSN_EV_BACK) dsn_exit(0);
      if (state != CLX_UNKNOWN && (type == DSN_EV_CONFIRM || type == DSN_EV_TAP)) dsn_open_home(DSN_HOME_LIBRARY);
    }
  }
  if (!loadMode(tabs ? AUTHORS : asked)) failScan();
  draw();
  for (;;) {
    const unsigned e = dsn_wait_event();
    int changed = 0;
    switch (DSN_EV_TYPE(e)) {
      case DSN_EV_BACK: changed = leave(); break;
      case DSN_EV_CONFIRM: changed = sel < 0 ? showMode((mode + 1) % MODES, 1) : activate(sel); break;
      case DSN_EV_TAP: changed = tap(DSN_EV_X(e), DSN_EV_Y(e)); break;
      case DSN_EV_PREV: changed = navigate(-1, isSideways(e)); break;
      case DSN_EV_NEXT: changed = navigate(1, isSideways(e)); break;
      case DSN_EV_SWIPE_UP: changed = movePage(1); break;
      case DSN_EV_SWIPE_DOWN: changed = movePage(-1); break;
      case DSN_EV_SWIPE_LEFT: changed = tabs && open_ < 0 && showMode(mode + 1, 0); break;
      case DSN_EV_SWIPE_RIGHT: changed = open_ >= 0 ? leave() : tabs && showMode(mode - 1, 0); break;
    }
    if (changed) draw();
  }
}
