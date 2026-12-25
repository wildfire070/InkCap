// BookFusion, the part that syncs: one book's place, reading time, bookmarks and
// highlights, kept in step between this reader and BookFusion. bfsync.c opens it
// for the book chosen there, the firmware for its events. Ported from
// KatiePoint's sync (src/activities/reader/BookFusionSyncActivity.cpp).
#define SYNC
#include "core.h"

#define TIME_BATCH 8  // reading sessions in one request
#define SAME_PLACE 10000  // billionths of the book; a server's float is good to 60

static struct ObjectReader r;  // one file at a time is read through it
struct Entry {
  const char *path, *title;
  unsigned id;
  int percent;  // -1: not opened
  enum Note note;
};
// Whether a status would meet the next request too. Any other refusal is about
// the one book or thing: deleted from BookFusion, say.
static int stops(int status) { return status < 0 || status == 401 || status == 403 || status == 429 || status >= 500; }

// The one being synced.
static struct Entry open;
static char openPath[DSN_BOOK_PATH_MAX + 1], openTitle[160];
// Makes the book at `path` the open one. Overwrites reply.
static void setOpen(const char *path) {
  putText(openPath, 0, sizeof openPath, path);
  open = (struct Entry){openPath, openPath, bookId(openPath), -1, NOTE_NONE};
  for (const char *p = openPath; *p; p++)
    if (*p == '/') open.title = p + 1;
  // Its title, if it is among the last books opened: path, tab, title, tab.
  const int n = dsn_recent_shelf(0, SCAN_PAGE, reply, sizeof reply - 1);
  reply[imax(0, n)] = 0;
  for (char *p = reply; *p;) {
    char *const row = p;
    char *title = 0;
    for (; *p && *p != '\n'; p++)
      if (*p == '\t') {
        *p = 0;
        if (!title) title = p + 1;
      }
    if (*p) *p++ = 0;
    if (title && title[0] && same(row, openPath)) {
      putText(openTitle, 0, sizeof openTitle, title);
      open.title = openTitle;
      return;
    }
  }
}

static int addDate(int n, unsigned t) {  // ISO 8601, UTC
  const unsigned days = t / 86400, rest = t % 86400;
  // Civil date from days since 1970 (Howard Hinnant's algorithm).
  const unsigned z = days + 719468, era = z / 146097, doe = z % 146097;
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  const unsigned d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9, y = yoe + era * 400 + (m <= 2);
  const unsigned part[6] = {y, m, d, rest / 3600, rest / 60 % 60, rest % 60};
  static const char after[] = "--T::Z";
  for (int i = 0; i < 6; i++) {
    if (part[i] < 10) n = addBody(n, "0");
    n = putUint(body, n, bodyCap, part[i]);
    body[n++] = after[i];
  }
  body[n] = 0;
  return n;
}

// The places both sides had after the last sync: chapter, page and pages of the
// reader and chapter and inBook of BookFusion.
struct Baseline {
  unsigned known, chapter, page, pages, remoteChapter, remoteInBook;
};
static void loadBaseline(unsigned id, struct Baseline *b) {
  unsigned char raw[24];
  char path[128];
  const int n = ownFile("place-", id, path, sizeof path);
  b->known = 0;
  if (n <= 0 || dsn_fs_read(path, n, raw, sizeof raw) != sizeof raw) return;
  unsigned *field = &b->known;
  for (int i = 0; i < 6; i++) field[i] = dsn__le(raw + 4 * i, 4);
}
static void saveBaseline(unsigned id, const struct Layout *l, const struct Place *local, const struct Place *remote) {
  const struct Baseline b = {1, local->chapter, l->page, l->pages, remote->chapter, (unsigned)remote->inBook};
  char path[128];
  const int n = ownFile("place-", id, path, sizeof path);
  if (n > 0) dsn_fs_write(path, n, &b, sizeof b);
}
// Where in this book BookFusion's thing at `from` is. 0: it does not say.
static int remotePlace(const struct Layout *l, const char *from, const char *end, struct Place *p) {
  const char *const chapter = jsonFind(from, end, "chapter_index");
  const char *const position = jsonFind(from, end, "page_position_in_book");
  const u64 inBook = jsonNano(position, end);
  p->known = 0;
  if (!chapter || inBook > NANO || (*chapter == 'n' && (!position || *position == 'n'))) return 0;
  const u64 scaled = inBook * l->chapters;
  p->chapter = jsonUint(chapter, end);
  if (*chapter == 'n' || *chapter == '-' || p->chapter >= l->chapters)  // none given, or of another edition
    p->chapter = (unsigned)imin((int)divide(scaled, NANO), (int)l->chapters - 1);
  const u64 start = (u64)p->chapter * NANO;
  p->intra = scaled <= start ? 0 : scaled - start > NANO ? NANO : scaled - start;
  return locate(l, p);
}
static void readRemote(const struct Layout *l, struct Place *p, char *updated, int cap) {
  jsonString(jsonFind(answer, answerEnd, "updated_at"), answerEnd, updated, cap);
  remotePlace(l, answer, answerEnd, p);
}

// One book's two places.
static struct Layout layout;
static struct Place local, remote;
static char updatedAt[40];

static int fetchRemote(const struct Entry *e) {
  char path[80];
  bookUrl(path, sizeof path, "/api/user/books/", e->id, "/reading_position");
  remote.known = 0;
  updatedAt[0] = 0;
  const int status = call(path, -1);
  if (status == 200) readRemote(&layout, &remote, updatedAt, sizeof updatedAt);
  return status == 404 ? 200 : status;  // no place there yet
}
static int sendPlace(struct Entry *e) {
  char path[80];
  bookUrl(path, sizeof path, "/api/user/books/", e->id, "/reading_position");
  int n = addBody(0, "{\"percentage\":");
  n = putNano(body, n, bodyCap, local.fraction * 100, 4);
  n = putUint(body, addBody(n, ",\"chapter_index\":"), bodyCap, local.chapter);
  n = putNano(body, addBody(n, ",\"page_position_in_book\":"), bodyCap, local.inBook, 9);
  const int status = call(path, addBody(n, "}"));
  if (status != 200 && status != 201) return status;
  readRemote(&layout, &remote, updatedAt, sizeof updatedAt);
  if (!remote.known) remote = local;  // it need not repeat it
  saveBaseline(e->id, &layout, &local, &remote);
  e->note = NOTE_SENT;
  return 200;
}
static int applyRemote(struct Entry *e) {
  if (!savePlace(&layout, &local, &remote)) return 0;
  loadPlace(&layout, &local);
  saveBaseline(e->id, &layout, &local, &remote);
  e->percent = (int)divide(local.fraction * 100 + NANO / 2, NANO);
  e->note = NOTE_MOVED;
  return 1;
}
static int samePlace(const struct Place *a, const struct Place *b) {
  const u64 apart = a->inBook > b->inBook ? a->inBook - b->inBook : b->inBook - a->inBook;
  return apart < SAME_PLACE || (a->chapter == b->chapter && layout.pages && apart * layout.chapters * layout.pages < NANO / 2);
}

// What to do with the two places, from what each was after the last sync.
static enum Note decide(const struct Entry *e) {
  struct Baseline b;
  if (!local.known && !remote.known) return NOTE_UNOPENED;
  if (!remote.known) return NOTE_SENT;
  if (!local.known) return NOTE_MOVED;
  if (samePlace(&local, &remote)) return NOTE_SAME;
  loadBaseline(e->id, &b);
  if (!b.known) return NOTE_ASK;
  const unsigned now = (unsigned)remote.inBook;
  const int there = (now > b.remoteInBook ? now - b.remoteInBook : b.remoteInBook - now) >= SAME_PLACE;
  const int here = local.chapter != b.chapter || layout.page != b.page || layout.pages != b.pages;
  return here && there ? NOTE_ASK : there ? NOTE_MOVED : here ? NOTE_SENT : NOTE_SAME;
}

#include "highlights.h"

#include "bookmarks.h"

// ---- reading time ----

static int minutesSent, timeRefused;

// Sends the reading sessions the reader logged since the last sync. The log is
// only ever added to, so a place in it is all there is to remember. It starts
// at the end: what was read before this app came is not sent.
static int sendReadingTime(void) {
  static const char log[] = "/.crosspoint/reading_sessions.jsonl";
  char *const path = reply;  // free until the next call()
  char own[128];
  unsigned char raw[4];
  const int ownLen = ownFile("time", 0, own, sizeof own);
  unsigned from = 0, seconds = 0;
  if (ownLen <= 0) return 200;
  const int first = dsn_fs_read(own, ownLen, raw, 4) != 4;
  if (!first) from = dsn__le(raw, 4);
  if (from && dsn_fs_read_at(log, sizeof log - 1, from - 1, raw, 1) != 1) from = 0;  // the log was deleted
  if (first) {
    for (int n; (n = dsn_fs_read_at(log, sizeof log - 1, from, object, sizeof object)) > 0;) from += (unsigned)n;
    dsn_fs_write(own, ownLen, &from, 4);
    return 200;
  }
  openObjects(&r, log, from, 1);
  for (int n = 1; n != 0;) {
    int b = addBody(0, "{\"records\":["), count = 0;
    unsigned total = 0;
    while (count < TIME_BATCH && (n = nextObject(&r, object, sizeof object)) != 0) {
      if (n < 0) continue;
      const char *end = object + n;
      const unsigned start = jsonUint(jsonFind(object, end, "start"), end);
      const unsigned secs = jsonUint(jsonFind(object, end, "secs"), end);
      if (jsonString(jsonFind(object, end, "path"), end, path, DSN_BOOK_PATH_MAX + 1) <= 0 || secs < 5 || !start) continue;
      const unsigned id = bookId(path);
      if (!id) continue;
      b = putUint(body, addBody(b, count ? ",{\"book_id\":" : "{\"book_id\":"), bodyCap, id);
      b = putUint(body, addBody(b, ",\"duration\":"), bodyCap, secs);
      b = addDate(addBody(b, ",\"logged_at\":\""), start + secs);
      b = addBody(b, "\",\"online\":true,\"foreground\":true}");
      total += secs;
      count++;
    }
    // The reader's place in the log is past the last object taken.
    const unsigned next = r.offset;
    if (count) {
      const int status = call("/api/user/reading/track", addBody(b, "]}"));
      if (status == 200 || status == 201) seconds += total;
      else if (status >= 400 && status < 500 && status != 401 && status != 403 && status != 408 && status != 429)
        timeRefused += count;  // it would refuse them again, and hold up the rest
      else
        return status;
    }
    if (n != 0 || count || next > from) dsn_fs_write(own, ownLen, &next, 4);
  }
  minutesSent += (int)((seconds + 30) / 60);
  return 200;
}

static void percentText(char *out, int cap, u64 fraction) {  // one decimal, rounded
  putText(out, putNano(out, 0, cap, fraction * 100 + NANO / 20, 1), cap, "%");
}

static int card(int x, int y, int w, const char *where, const struct Place *p, const char *counts, const char *when) {
  const int h = 2 * lineSmall + lineTitle + 10 + 2 * pad + pad / 2 + (counts[0] ? lineSmall : 0) + (when[0] ? lineSmall : 0);
  dsn_stroke(x, y, w, h, DSN_BLACK, 2, 8, DSN_CORNERS_ALL);
  x += pad;
  w -= 2 * pad;
  y += pad;
  line(x, y, w, where, DSN_FONT_SMALL, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
  y += lineSmall;
  if (p->known) {
    char text[96];
    percentText(text, sizeof text, p->fraction);
    line(x, y, w, text, DSN_FONT_TITLE, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
    y += lineTitle;
    dsn_stroke(x, y, w, 10, DSN_BLACK, 1, 0, 0);
    dsn_fill(x, y, (int)divide(p->fraction * (unsigned)w, NANO), 10, DSN_BLACK);
    y += 10 + pad / 2;
    chapterName(&layout, p->chapter, text, sizeof text);
    line(x, y, w, text, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  } else {
    line(x, y + (lineTitle - lineBody) / 2, w, "No place saved", DSN_FONT_BODY, DSN_ALIGN_LEFT, 0);
    y += lineTitle + 10 + pad / 2;
  }
  if (counts[0]) line(x, y += lineSmall, w, counts, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  if (when[0]) line(x, y + lineSmall, w, when, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  return h;
}

// ---- syncing ----

static void openLayout(const struct Entry *e, int *have) {
  local.known = remote.known = 0;
  layout.page = layout.pages = 0;
  *have = loadLayout(e->path, &layout);
  if (*have) loadPlace(&layout, &local);
}

static char summary[160];
static int addCount(int n, int count, const char *one, const char *many) {
  if (!count) return n;
  if (n) n = putText(summary, n, sizeof summary, ", ");
  n = putText(summary, putUint(summary, n, sizeof summary, (unsigned)count), sizeof summary, " ");
  return putText(summary, n, sizeof summary, count == 1 ? one : many);
}
static void finishSummary(int n) {
  n = addCount(n, clipsSent, "highlight sent", "highlights sent");
  n = addCount(n, clipsTaken, "highlight added here", "highlights added here");
  n = addCount(n, clipsDeleted, "highlight deleted there", "highlights deleted there");
  n = addCount(n, clipsRemoved, "highlight deleted here", "highlights deleted here");
  n = addCount(n, marksSent, "bookmark sent", "bookmarks sent");
  n = addCount(n, marksTaken, "bookmark added here", "bookmarks added here");
  n = addCount(n, minutesSent, "minute of reading sent", "minutes of reading sent");
  n = addCount(n, timeRefused, "reading session refused", "reading sessions refused");
  n = addCount(n, imax(0, clipsFailed), "highlight refused", "highlights refused");
  if (clipsFailed < 0) n = putText(summary, n ? putText(summary, n, sizeof summary, ", ") : 0, sizeof summary, "highlights could not all be read or saved");
  if (marksRefused) {
    n = putText(summary, n ? putText(summary, n, sizeof summary, ", ") : 0, sizeof summary, "bookmarks refused: error ");
    n = putUint(summary, n, sizeof summary, (unsigned)marksRefused);
  }
  if (!n) putText(summary, 0, sizeof summary, "Everything is up to date");
}
static void clearCounts(void) {
  clipsSent = clipsTaken = clipsDeleted = clipsRemoved = clipsFailed = marksSent = marksTaken = marksRefused = minutesSent = timeRefused = 0;
}

// What a book has on each side: "3 bookmarks, 4 highlights". Only told when asked
// by hand: the remote bookmarks cost a request. BookFusion's highlights are as of
// the last sync, since counting them means reading them all.
static char countsHere[48], countsThere[48];
static void putCounts(char *out, int cap, int marks, int lights) {
  int n = 0;
  if (marks >= 0) n = putText(out, putUint(out, 0, cap, (unsigned)marks), cap, marks == 1 ? " bookmark" : " bookmarks");
  if (lights < 0) return;
  if (n) n = putText(out, n, cap, ", ");
  putText(out, putUint(out, n, cap, (unsigned)lights), cap, lights == 1 ? " highlight" : " highlights");
}
static void countBoth(const struct Entry *e, int ask) {
  if (ask) countThere(e);
  loadLinks(e->id);
  int known = 0;  // some were perhaps sent since
  for (int i = 0; i < links.count; i++) known += links.link[i].id != 0;
  countsHere[0] = countsThere[0] = 0;
  putCounts(countsHere, sizeof countsHere, countBookmarks(e), countClips(e->path));
  putCounts(countsThere, sizeof countsThere, marksThere < 0 ? -1 : marksThere + marksSent, links.remote < 0 ? -1 : imax(links.remote, known));
}

// Everything but the place. Pull: BookFusion's bookmarks and highlights too.
static int syncRest(const struct Entry *e, int highlights, int pull) {
  int status = syncBookmarks(e, pull);
  if ((status == 200 || !stops(status)) && highlights) status = syncHighlights(e, pull);
  if ((status == 200 || !stops(status)) && settings.time) status = sendReadingTime();
  return status;
}

static void openReader(const struct Entry *e) { dsn_open_book(e->path, slen(e->path)); }

enum Choice { USE_REMOTE, SEND_LOCAL, THE_REST, READ, KEEP_LOCAL };
static const char *const choiceText[] = {"Use BookFusion's place", "Send this reader's place", "Sync bookmarks and highlights", "Read this book",
                                         "Stay at this reader's place"};

// Both places as cards. Returns where the next thing goes.
static int drawPlaces(const char *title) {
  int y = header(title);
  char when[48] = "";
  if (updatedAt[0]) {
    // "2026-12-19T21:49:27.000Z" as "Updated 2026-12-19 21:49 UTC"
    const int n = putText(when, 0, sizeof when, "Updated ");
    putText(when, n, n + 17, updatedAt);
    if (slen(when) == n + 16) when[n + 10] = ' ';
    putText(when, slen(when), sizeof when, " UTC");
  }
  if (screenW > screenH) {
    const int w = (screenW - 3 * pad) / 2;
    card(pad, y, w, "On this reader", &local, countsHere, "");
    return y + card(2 * pad + w, y, w, "On BookFusion", &remote, countsThere, when) + pad;
  }
  y += card(pad, y, screenW - 2 * pad, "On this reader", &local, countsHere, "") + pad;
  return y + card(pad, y, screenW - 2 * pad, "On BookFusion", &remote, countsThere, when) + pad;
}

// The sync screen of the open book.
static void syncBook(struct Entry *e) {
  int have, status;
  clearCounts();
  if (!token[0]) {
    pause(e->title, "This reader is not signed in. Open BookFusion from the Plugins screen and sign in first.");
    return;
  }
  if (!connect()) return;
  message(e->title, "Asking BookFusion for your place...");
  dsn_refresh();
  openLayout(e, &have);
  if (!have) {
    e->note = NOTE_UNOPENED;
    message(e->title, "Open this book on the reader once, then sync: its chapters are only known after that.");
    drawHints("Back\nRead", 0);
    dsn_refresh();
    if (DSN_EV_TYPE(dsn_wait_event()) == DSN_EV_CONFIRM) openReader(e);
    return;
  }
  if ((status = fetchRemote(e)) != 200) {
    failed(status);
    e->note = NOTE_FAILED;
    pause(e->title, problem(status));
    return;
  }
  countBoth(e, 1);
  const int level = local.known && remote.known && samePlace(&local, &remote);
  const enum Note advice = decide(e);
  if (advice == NOTE_SAME) {
    saveBaseline(e->id, &layout, &local, &remote);
    e->note = NOTE_SAME;
  }
  const char *note = level ? "Both are at the same place." : advice == NOTE_SAME ? "Nothing new on either side. BookFusion keeps the place furthest on." : "";
  enum Choice list[4];
  int count, at = 0;
  for (int offer = !level;; ) {
    count = 0;
    if (offer && remote.known) list[count++] = USE_REMOTE;
    if (offer && local.known) list[count++] = SEND_LOCAL;
    list[count++] = THE_REST;
    list[count++] = READ;
    if (offer == 1) {  // first time round: what an automatic sync would do comes first
      for (int i = 0; i < count; i++)
        if (list[i] == (advice == NOTE_SENT || advice == NOTE_SAME ? SEND_LOCAL : USE_REMOTE)) at = i;
      offer = 2;
    }
    int y = drawPlaces(e->title);
    if (note[0]) {
      const int w = screenW - 2 * pad, n = slen(note);
      const int lines = imin(textWidth(note, n, DSN_FONT_SMALL, 0) / (w - w / 8) + 1, 3);
      dsn_text_box(pad, y, w, lines * lineSmall, note, n, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 3, 0);
      y += lines * lineSmall + pad / 2;
    }
    const int fits = iclamp((screenH - hintH - y) / (lineBody + pad + pad / 2), 1, count);
    rowsShown = 0;
    for (int i = imax(0, at - fits + 1); i < count && rowsShown < fits; i++) y = option(i, y, choiceText[list[i]], i == at);
    drawHints("Back\nSelect", 0);
    dsn_refresh();

    const int done = pick(dsn_wait_event(), &at, count);
    if (done < 0) return;
    if (!done) continue;
    if (list[at] == READ) {
      openReader(e);
      return;
    }
    message(e->title, "Syncing...");
    dsn_refresh();
    if (list[at] == USE_REMOTE) {
      if (!applyRemote(e)) {
        note = "Could not save the place to the card.";
        continue;
      }
    } else if (list[at] == SEND_LOCAL && (status = sendPlace(e)) != 200) {
      failed(status);
      note = problem(status);
      if (!token[0]) return;
      continue;
    }
    const int only = list[at] == THE_REST;
    clearCounts();
    status = syncRest(e, only || settings.highlights, 1);
    countBoth(e, 0);
    if (status == 200) {
      const char *const what = list[at] == USE_REMOTE            ? "Place updated"
                               : samePlace(&local, &remote) ? "Place sent"
                                                            : "BookFusion kept its own place, which is further on";
      finishSummary(only ? 0 : putText(summary, 0, sizeof summary, what));
      note = summary;
    } else {
      failed(status);
      note = only ? problem(status) : "Your place is synced. The rest will follow next time.";
      if (!token[0]) return;
    }
    if (only && offer) offer = 2;
    else offer = 0;
    at = 0;
  }
}

// ---- syncing by itself ----

#define FRESH 30         // seconds an event is taken as what started this run
#define OFFLINE_WAIT 600  // seconds without a try after Wi-Fi was not there

// The question when the places differ and neither is plainly the newer.
static int askPlace(const struct Entry *e, enum Choice other) {
  const enum Choice list[2] = {USE_REMOTE, other};
  for (int at = 0;;) {
    int y = drawPlaces(e->title);
    rowsShown = 0;
    for (int i = 0; i < 2; i++) y = option(i, y, choiceText[list[i]], i == at);
    drawHints("Skip\nSelect", 0);
    dsn_refresh();
    const int done = pick(dsn_wait_event(), &at, 2);
    if (done) return done < 0 ? -1 : (int)list[at];
  }
}

// Whether Wi-Fi was missing lately: a reader away from home should not wait for
// it at every book.
static int offlineLately(int set) {
  char path[128];
  unsigned at = 0;
  const unsigned now = dsn_time();
  const int n = ownFile("offline", 0, path, sizeof path);
  if (n <= 0) return 0;
  if (set) return dsn_fs_write(path, n, &now, 4) >= 0;
  return dsn_fs_read(path, n, &at, 4) == 4 && now - at < OFFLINE_WAIT;
}

// One book, with nothing drawn unless there is something to choose: the firmware
// keeps the page or Home on the screen until this waits for an answer.
static void syncQuietly(struct Entry *e, enum Trigger why) {
  int have, status;
  openLayout(e, &have);
  if (!have || !token[0]) return;  // its chapters are not known yet, or nobody signed in
  if (why != ON_SLEEP && offlineLately(0)) return;
  if (dsn_wifi_connect() != 0) {
    offlineLately(1);
    return;
  }
  online = 1;
  status = fetchRemote(e);
  if (status < 0) status = fetchRemote(e);  // the first lookup after joining sometimes gets no answer
  if (status != 200) {
    failed(status);
    return;
  }
  struct Baseline b;
  loadBaseline(e->id, &b);
  enum Note note = decide(e);
  if (note == NOTE_SAME) saveBaseline(e->id, &layout, &local, &remote);
  // Read to its end there: a book begun again here is not to be thrown to its end.
  if ((note == NOTE_MOVED || note == NOTE_ASK) && local.known && remote.inBook >= NANO - NANO / 1000) note = NOTE_SENT;
  if (why == ON_OPEN) {
    // A first sync says nothing of a place behind this one: closing the book asks.
    if (note == NOTE_ASK && !b.known && remote.inBook < local.inBook) return;
    if (note != NOTE_MOVED && note != NOTE_ASK) return;
    const int choice = local.known ? askPlace(e, KEEP_LOCAL) : USE_REMOTE;
    if (choice == USE_REMOTE) applyRemote(e);
    // Not asked again until one side moves.
    if (choice == KEEP_LOCAL) saveBaseline(e->id, &layout, &local, &remote);
    return;
  }
  if (note == NOTE_ASK && why == ON_CLOSE) {
    const int choice = askPlace(e, SEND_LOCAL);
    note = choice == USE_REMOTE ? NOTE_MOVED : choice == SEND_LOCAL ? NOTE_SENT : NOTE_ASK;
  }
  // The book that is being read goes on where it is.
  if (note == NOTE_MOVED && why != ON_PROGRESS) applyRemote(e);
  if (note == NOTE_SENT) status = sendPlace(e);
  if (status == 200 || !stops(status)) status = syncRest(e, settings.highlights, why != ON_PROGRESS);
  if (status != 200) failed(status);
}

// Takes the events the firmware left. 1: one of them started the app, and what
// it was for is done. A sleep never says so: the run on the way into it ends as
// soon as it opens another program, and one left from a sleep without Wi-Fi is
// made up for when the app is next opened, which then goes on to its list.
static int automatic(void) {
  char *const path = reply, *const book = reply + DSN_BOOK_PATH_MAX + 1;
  char file[128], name[24];
  const int len = dsn_config_path("app-events.jsonl", file, sizeof file);
  const unsigned now = dsn_time();
  unsigned slept = 0;
  int why = -1, n;
  if (len <= 0) return 0;
  openObjects(&r, file, 0, 1);
  while ((n = nextObject(&r, object, sizeof object)) != 0) {
    if (n < 0) continue;
    const char *const end = object + n;
    const char *const vars = jsonFind(object, end, "vars");
    if (!vars || jsonString(jsonFind(vars, end, "book"), end, path, DSN_BOOK_PATH_MAX + 1) <= 0) continue;
    if (jsonString(jsonFind(object, end, "e"), end, name, sizeof name) <= 0) continue;
    const unsigned at = jsonUint(jsonFind(object, end, "ts"), end);
    for (int i = 0; i < TRIGGERS; i++) {
      if (!same(name, eventName[i])) continue;
      if (i != ON_SLEEP && now - at > FRESH) continue;
      // Leaving the reader for sleep queues both: the sleep is what counts.
      if (i == ON_CLOSE && why == ON_SLEEP && at - slept <= 2 * FRESH) continue;
      if (i == ON_SLEEP) slept = at;
      why = i;
      putText(book, 0, DSN_BOOK_PATH_MAX + 1, path);
    }
  }
  dsn_fs_delete(file, len);
  if (why < 0) return 0;
  setOpen(book);
  if (open.id && isEpub(openPath)) {
    if (why == ON_MENU) syncBook(&open);
    else syncQuietly(&open, (enum Trigger)why);
  }
  return why != ON_SLEEP;
}

int main(void) {
  start();
  if (automatic()) return 0;
  char path[128];
  const int len = dsn_config_path(BOOK_FILE, path, sizeof path);
  const int n = len > 0 ? dsn_fs_read(path, len, reply, DSN_BOOK_PATH_MAX) : 0;
  if (n > 0) {
    dsn_fs_delete(path, len);
    reply[n] = 0;
    setOpen(reply);
    syncBook(&open);
    const unsigned done[2] = {open.id, (unsigned)open.note};
    const int to = dsn_config_path(DONE_FILE, path, sizeof path);
    if (to > 0) dsn_fs_write(path, to, done, sizeof done);
  }
  openProgram("app.bin");
  return 0;
}
