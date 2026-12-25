// Bookmarks, both ways. Part of sync.c.
//
// CrossPoint keeps a book's bookmarks in one JSON file; BookFusion keeps a list,
// each with an id. Two lists of this app's say what was already passed on:
// marks-<book>.txt the hashes of the reader's that were sent, got-<book>.txt the
// ids of BookFusion's that are, or were, on the reader. One deleted here is in
// the second list, so it does not come back; nothing is deleted on either side.

#define MAX_SENT 64    // new bookmarks sent for one book in one sync
#define MAX_PASSED 256  // in each of the two lists
#define MAX_MARKS 128  // as many as the reader syncs itself
#define MARK_NAME 128  // bytes of a name the reader takes
#define MARKS_FILE 48000  // it does not read one of 50,000 bytes

static int marksSent, marksTaken, marksRefused, marksThere = -1;
// The path of the reader's file, where syncHighlights() has its keys later.
static char *const marksFile = names + BODY;
enum { MARKS_PATH = DSN_BOOK_PATH_MAX + 32 };
_Static_assert(sizeof names - BODY >= MARKS_PATH, "");

// One of BookFusion's, not on the reader yet.
struct Mark {
  unsigned id, intra;  // how far into its chapter, in billionths
  unsigned short chapter, from;  // where it starts in the answer
};
// In the memory of `links`, which are read again when needed.
static struct Passed {
  int sentCount, gotCount;
  unsigned sent[MAX_PASSED], got[MAX_PASSED];
  struct Mark mark[MAX_MARKS];
} *const passed = (struct Passed *)&links;
_Static_assert(sizeof(struct Passed) <= sizeof links, "");

static int bookmarksFile(const char *book, char *out, int cap) {
  int n = putText(out, 0, cap, "/.crosspoint/bookmarks/"), dot = -1;
  for (book++; *book && n + 6 < cap; book++) {
    if (*book == '.') dot = n;
    out[n++] = *book == '/' || *book == '\\' ? '_' : *book;
  }
  return putText(out, dot >= 0 ? dot : n, cap, ".json");
}
static int countBookmarks(const struct Entry *e) {
  int n, count = 0;
  bookmarksFile(e->path, marksFile, MARKS_PATH);
  openObjects(&r, marksFile, 0, 3);
  while ((n = nextObject(&r, object, sizeof object)) != 0) count += n > 0 || n == DSN_ERR_TOO_BIG;
  return count;
}

static int loadList(const char *name, unsigned id, unsigned *list) {
  char path[128];
  const int len = ownFile(name, id, path, sizeof path);
  return len > 0 ? imax(0, dsn_fs_read(path, len, list, 4 * MAX_PASSED)) / 4 : 0;
}
static int saveList(const char *name, unsigned id, const unsigned *list, int count) {
  char path[128];
  const int len = ownFile(name, id, path, sizeof path);
  return len > 0 && dsn_fs_write(path, len, list, 4 * count) >= 0;
}
static int listed(const unsigned *list, int count, unsigned v) {
  for (int i = 0; i < count; i++)
    if (list[i] == v) return 1;
  return 0;
}
static void addListed(unsigned *list, int *count, unsigned v) {
  if (*count < MAX_PASSED) list[(*count)++] = v;
}

// A chapter's size, with the book's up to it in *before. -1: not to be read.
static int chapterSpan(unsigned chapter, unsigned *before) {
  int ok = 1;
  *before = chapter ? sizeThrough(&layout, chapter - 1, 0, &ok) : 0;
  const unsigned through = ok ? sizeThrough(&layout, chapter, 0, &ok) : 0;
  return ok && through >= *before ? (int)(through - *before) : -1;
}

// Where a bookmark of the reader's, at object, is. *hash is what tells it from the
// others, 0 for one without an xpath: those are the ones from BookFusion.
static int readerMark(int n, unsigned *hash, struct Place *at) {
  static const char step[] = "DocFragment[";
  const char *const end = object + n;
  char text[512];
  const int len = jsonString(jsonFind(object, end, "xpath"), end, text, sizeof text);
  *hash = len > 0 ? pathHash(text, len) : 0;
  // The chapter: the xpath's DocFragment[N], as the reader writes it, N from 1.
  *at = (struct Place){0, 0xffffffffu, 0, 0, 0};
  for (int i = 0; i + (int)sizeof step < len && at->chapter == 0xffffffffu; i++) {
    int same = 1;
    for (int k = 0; same && step[k]; k++) same = text[i + k] == step[k];
    if (same) at->chapter = jsonUint(text + i + sizeof step - 1, text + len) - 1;
  }
  if (at->chapter >= layout.chapters) at->chapter = jsonUint(jsonFind(object, end, "si"), end);
  if (at->chapter >= layout.chapters) return 0;
  // Its "percentage" is a fraction of the book by chapter sizes.
  const u64 through = jsonNano(jsonFind(object, end, "percentage"), end) * layout.size;
  unsigned before;
  const int size = chapterSpan(at->chapter, &before);
  if (size < 0) return 0;
  if (size && through > (u64)before * NANO) at->intra = divide(through - (u64)before * NANO, (unsigned)size);
  if (at->intra > NANO) at->intra = NANO;
  return locate(&layout, at);
}

// ---- BookFusion's ----

// One of them as the reader writes its own, into object. Without an xpath: the
// reader goes by the percentage then, and the bookmark is not sent to anyone.
static int markObject(const struct Mark *m) {
  char text[512], number[16];
  const char *const from = answer + m->from;
  int len = jsonString(jsonFind(from, answerEnd, "title"), answerEnd, text, sizeof text);
  if (len <= 0) chapterName(&layout, m->chapter, text, sizeof text);
  len = slen(text);
  if (len > MARK_NAME) {
    for (len = MARK_NAME; len > 0 && (text[len] & 0xc0) == 0x80;) len--;
    text[len] = 0;
  }
  unsigned before;
  const int size = chapterSpan(m->chapter, &before);
  if (size < 0) return 0;
  // Two bytes inside the chapter: the reader's rounding must not leave it.
  const int in = iclamp((int)divide((u64)m->intra * (unsigned)size, NANO), 2, imax(2, size - 2));
  putNano(number, 0, sizeof number, divide(((u64)before + (unsigned)in) * NANO, layout.size), 9);

  char *const body0 = body;
  const int cap0 = bodyCap;
  body = object;
  bodyCap = sizeof object;
  int n = addBody(addBody(0, "{\"xpath\":\"\",\"percentage\":"), number);
  n = addQuoted(addBody(n, ",\"summary\":\"\",\"name\":"), text);
  n = putUint(body, addBody(n, ",\"si\":"), bodyCap, m->chapter);
  n = addBody(n, ",\"pc\":0,\"pp\":0}");
  body = body0;
  bodyCap = cap0;
  return n;
}

// Puts `count` bookmarks in front of the reader's `had`, in its file: a new one is
// written elsewhere and takes its place when whole. Whether it did.
static int addMarks(const struct Entry *e, int count, int had) {
  static const char list[] = "\"bookmarks\"";
  char fresh[128], old[128];
  const int len = slen(marksFile), freshLen = ownFile("new-", e->id, fresh, sizeof fresh);
  const int oldLen = ownFile("old-", e->id, old, sizeof old);
  int n = dsn_fs_read_at(marksFile, len, 0, object, sizeof object), at = 0, size;
  const int exists = n > 0;
  if (!exists) n = putText(object, 0, sizeof object, "{\"bookmarks\":[");
  // Up to the list's bracket. What else is in the file follows the list.
  for (int i = 0; i + (int)sizeof list <= n + 1 && !at; i++) {
    int same = 1;
    for (int k = 0; same && list[k]; k++) same = object[i + k] == list[k];
    for (int k = i + (int)sizeof list - 1; same && k < n && !at; k++)
      if (object[k] == '[') at = k + 1;
  }
  if (!at || (had && !exists)) return 0;
  dsn_fs_delete(fresh, freshLen);
  int ok = dsn_fs_append(fresh, freshLen, object, size = at) >= 0;
  for (int i = 0; ok && i < count; i++) {
    n = markObject(&passed->mark[i]);
    if (i + 1 < count || had) n = putText(object, n, sizeof object, ",");
    ok = n > 1 && dsn_fs_append(fresh, freshLen, object, n) >= 0;
    size += n;
  }
  while (ok && exists && (n = dsn_fs_read_at(marksFile, len, (unsigned)at, object, sizeof object)) > 0) {
    ok = dsn_fs_append(fresh, freshLen, object, n) >= 0;
    at += n;
    size += n;
  }
  ok = ok && (exists ? n == 0 : dsn_fs_append(fresh, freshLen, "]}", 2) >= 0) && size < MARKS_FILE;
  if (ok && exists) {
    dsn_fs_delete(old, oldLen);
    ok = dsn_fs_rename(marksFile, len, old, oldLen) >= 0;
  }
  if (ok && dsn_fs_rename(fresh, freshLen, marksFile, len) < 0) {
    ok = 0;
    if (exists) dsn_fs_rename(old, oldLen, marksFile, len);
  }
  dsn_fs_delete(ok ? old : fresh, ok ? oldLen : freshLen);
  return ok;
}

#define MARKS_PAGE 30  // of some 260 bytes each
static int marksPer = MARKS_PAGE;

// Asks for a page of BookFusion's bookmarks, those changed since `since` if that is
// not empty. The web reader has other calls, which want its own sign-in.
static int askBookmarks(const struct Entry *e, const char *since) {
  int status;
  char question[112];  // the answer goes where a body otherwise is
  body = question;
  bodyCap = sizeof question;
  replyCap = sizeof shared.front + BODY;  // short of marksFile
  for (;; marksPer /= 2) {
    int n = putUint(body, addBody(0, "{\"per_page\":"), bodyCap, (unsigned)marksPer);
    n = putUint(body, addBody(n, ",\"book_ids\":["), bodyCap, e->id);
    n = addBody(n, "]");
    if (since[0]) n = addQuoted(addBody(n, ",\"since\":"), since);
    status = call("/api/user/bookmarks/sync", addBody(n, "}"));
    if (status != DSN_ERR_TOO_BIG || marksPer < 4) break;
  }
  replyCap = sizeof shared.front;
  body = names;
  bodyCap = BODY;
  return status;
}
static int isGone(const char *from, const char *end) {
  const char *const gone = jsonFind(from, end, "deleted_at");
  return gone && *gone == '"';
}
// How many BookFusion has, into marksThere: -1 when they are more than a page.
static void countThere(const struct Entry *e) {
  const char *s = answer, *from;
  int all = 0, gone = 0;
  marksThere = -1;
  if (askBookmarks(e, "") != 200) return;
  for (; (from = nextEntry(&s)); all++) gone += isGone(from, s);
  if (all < marksPer) marksThere = all - gone;
}

// Takes from the page in the answer those not here yet. The reader's own at the
// same place count as the same one, whichever side it was made on.
static void takePage(const struct Entry *e) {
  struct Passed *const p = passed;
  p->sentCount = loadList("marks-", e->id, p->sent);
  p->gotCount = loadList("got-", e->id, p->got);
  int count = 0, here = 0, sent = p->sentCount, n;
  const char *s = answer, *from;
  while ((from = nextEntry(&s))) {
    const unsigned id = jsonUint(jsonFind(from, s, "id"), s);
    struct Place at;
    if (!id || count == MAX_MARKS || listed(p->got, p->gotCount, id) || isGone(from, s) || !remotePlace(&layout, from, s, &at)) continue;
    p->mark[count++] = (struct Mark){id, (unsigned)at.intra, (unsigned short)at.chapter, (unsigned short)(from - answer)};
  }
  if (!count) return;
  bookmarksFile(e->path, marksFile, MARKS_PATH);
  char old[128];  // put back if a run was cut off between its two renames: no rename replaces a file
  const int oldLen = ownFile("old-", e->id, old, sizeof old);
  dsn_fs_rename(old, oldLen, marksFile, slen(marksFile));
  openObjects(&r, marksFile, 0, 3);
  while ((n = nextObject(&r, object, sizeof object)) != 0) {
    struct Place at;
    unsigned hash;
    here++;
    if (n < 0 || !readerMark(n, &hash, &at)) continue;
    for (int i = 0; i < count; i++) {
      const struct Mark *const m = &p->mark[i];
      const unsigned intra = (unsigned)at.intra;
      if (m->chapter != at.chapter || (m->intra > intra ? m->intra - intra : intra - m->intra) > NANO / 200) continue;
      addListed(p->got, &p->gotCount, m->id);
      if (hash && !listed(p->sent, p->sentCount, hash)) addListed(p->sent, &p->sentCount, hash);
      for (count--; i < count; i++) p->mark[i] = p->mark[i + 1];
    }
  }
  if (p->sentCount != sent) saveList("marks-", e->id, p->sent, p->sentCount);
  count = iclamp(MAX_MARKS - here, 0, count);
  if (count && addMarks(e, count, here)) {
    for (int i = 0; i < count; i++) addListed(p->got, &p->gotCount, p->mark[i].id);
    marksTaken += count;
  }
  saveList("got-", e->id, p->got, p->gotCount);
}

// Brings down the bookmarks made elsewhere, page after page.
static int takeBookmarks(const struct Entry *e) {
  char since[40] = "";
  unsigned firstId = 0;
  for (int page = 0; page < 10; page++) {
    const int status = askBookmarks(e, since);
    if (status != 200) return page && !stops(status) ? 200 : status;
    const char *s = answer, *from, *last = 0, *lastEnd = 0;
    int all = 0;
    unsigned first = 0;
    for (; (from = nextEntry(&s)); all++) {
      if (!all) first = jsonUint(jsonFind(from, s, "id"), s);
      last = from;
      lastEnd = s;
    }
    if (!all || first == firstId) return 200;  // the same page again
    firstId = first;
    const char *when = jsonFind(last, lastEnd, "updated_at");
    if (!when || *when != '"') when = jsonFind(last, lastEnd, "created_at");
    const int more = all >= marksPer && jsonString(when, lastEnd, since, sizeof since) > 0;
    takePage(e);
    if (!more) return 200;
  }
  return 200;
}

// ---- the reader's ----

// Sends those BookFusion has not had from this reader.
static int sendBookmarks(const struct Entry *e) {
  struct Passed *const p = passed;
  char text[512];
  int sent = 0, n;
  p->sentCount = loadList("marks-", e->id, p->sent);
  p->gotCount = loadList("got-", e->id, p->got);
  bookmarksFile(e->path, marksFile, MARKS_PATH);
  openObjects(&r, marksFile, 0, 3);
  while (sent < MAX_SENT && p->sentCount < MAX_PASSED && (n = nextObject(&r, object, sizeof object)) != 0) {
    struct Place at;
    unsigned hash;
    if (n < 0 || !readerMark(n, &hash, &at) || !hash || listed(p->sent, p->sentCount, hash)) continue;
    if (jsonString(jsonFind(object, object + n, "name"), object + n, text, sizeof text) <= 0)
      chapterName(&layout, at.chapter, text, sizeof text);
    int b = putUint(body, addBody(0, "{\"book_id\":"), bodyCap, e->id);
    b = addQuoted(addBody(b, ",\"title\":"), text);
    b = putUint(body, addBody(b, ",\"chapter_index\":"), bodyCap, at.chapter);
    b = putNano(body, addBody(b, ",\"page_position_in_chapter\":"), bodyCap, at.intra, 9);
    b = putNano(body, addBody(b, ",\"page_position_in_book\":"), bodyCap, at.inBook, 9);
    const int status = call("/api/user/bookmarks", addBody(b, "}"));
    if (status != 200 && status != 201) return status;
    // At once: a bookmark sent and forgotten would be sent twice.
    addListed(p->sent, &p->sentCount, hash);
    saveList("marks-", e->id, p->sent, p->sentCount);
    const unsigned id = jsonUint(jsonFind(answer, answerEnd, "id"), answerEnd);
    if (id) {
      addListed(p->got, &p->gotCount, id);
      saveList("got-", e->id, p->got, p->gotCount);
    }
    sent++;
    marksSent++;
  }
  return 200;
}

// Both ways. Pull: BookFusion's first, so that one made on both sides is not doubled.
// What BookFusion will not have is told, and does not hold up the rest. Nor does it
// sign the reader out: the same sign-in was good for the place a moment ago.
static int syncBookmarks(const struct Entry *e, int pull) {
  int status = pull ? takeBookmarks(e) : 200;
  if (status == 200) status = sendBookmarks(e);
  if (status > 200) marksRefused = status, status = 200;
  return status;
}
