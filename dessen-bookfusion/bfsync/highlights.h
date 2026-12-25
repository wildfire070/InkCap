// Highlights, both ways. Part of sync.c.
//
// CrossPoint keeps a book's clips in one file; BookFusion keeps highlights, each
// with an id. Which clip is which highlight is this app's to remember, in
// highlights-<book>.txt. A clip that is gone from the file was deleted here, so
// its highlight is deleted there; a highlight that is gone from BookFusion takes
// its clip with it. Nothing is deleted on a doubt: not there when the whole file
// is missing, not here unless the whole list was read, twice past its end.
#include "chapter.h"

#define MAX_CLIPS 256     // as the reader has it without PSRAM
#define MAX_QUOTE 1200    // bytes sent, so that the answer, which repeats them, fits
#define CLIP_TEXT 4096    // the longest the reader takes
#define RECORD 154        // a clip as the reader writes it, up to its text's length
#define AT_PAGES 2        // in a record: start, end and page count
#define AT_STAMP 16
#define AT_OFFSETS 24
#define AT_TITLE 106

enum State {
  LINK_DONE,
  LINK_FAR,      // from BookFusion, its place in the text not worked out: start and length are UTF-16
  LINK_PLACED,   // it now is, and the clip has yet to be told: they are the reader's
  LINK_GONE,     // to be deleted here
  LINK_REFUSED,  // BookFusion would not have it
  LINK_UNSURE,   // sent, but the answer with its id was too long
};
struct Link {
  unsigned key, id, start;
  unsigned short length, chapter;  // the state is in the chapter's top bits
};
#define STATE(link) ((enum State)((link)->chapter >> 13))
#define CHAPTER(link) ((link)->chapter & 0x1fffu)
static struct {
  unsigned short magic, count;
  int remote;  // how many BookFusion had, or -1
  struct Link link[MAX_CLIPS];
} links;
#define LINKS_MAGIC 0x4831

static int clipsSent, clipsTaken, clipsRemoved, clipsDeleted, clipsFailed;

static void setState(struct Link *l, enum State s) { l->chapter = (unsigned short)(CHAPTER(l) | (unsigned)s << 13); }
static void loadLinks(unsigned id) {
  char path[128];
  const int n = ownFile("highlights-", id, path, sizeof path);
  const int got = n > 0 ? dsn_fs_read(path, n, &links, sizeof links) : 0;
  if (got < 8 || links.magic != LINKS_MAGIC || links.count > MAX_CLIPS || got != 8 + (int)sizeof links.link[0] * links.count) {
    links.count = 0;
    links.remote = -1;
  }
}
static int saveLinks(unsigned id) {
  char path[128];
  const int n = ownFile("highlights-", id, path, sizeof path);
  links.magic = LINKS_MAGIC;
  return n > 0 && dsn_fs_write(path, n, &links, 8 + (int)sizeof links.link[0] * links.count) >= 0;
}
static void dropLink(int i) {
  for (links.count--; i < links.count; i++) links.link[i] = links.link[i + 1];
}
static struct Link *addLink(unsigned key, unsigned id, unsigned start, unsigned end, unsigned chapter, enum State s) {
  struct Link *const l = &links.link[links.count++];
  *l = (struct Link){key, id, start, (unsigned short)imin((int)(end - start), 65535), (unsigned short)(chapter & 0x1fff)};
  setState(l, s);
  return l;
}
static int linkOf(unsigned key) {
  for (int i = 0; i < links.count; i++)
    if (links.link[i].key == key) return i;
  return -1;
}

// ---- the reader's file ----

static struct ClipFile {
  char path[128];
  int len, version, count;
  unsigned first;  // where its records start
} clips;
struct Clip {
  unsigned char raw[RECORD + 2];
  unsigned text, textLen, next;
};

static int clipPath(const char *book, const char *after, char *out, int cap) {
  int n = putText(out, 0, cap, "/.crosspoint/clippings/epub_");
  n = putUint(out, n, cap, stdHash(book, slen(book)));
  return putText(out, putText(out, n, cap, ".bin"), cap, after);
}
static int readClips(const struct ClipFile *f, unsigned at, void *out, int n) {
  return dsn_fs_read_at(f->path, f->len, at, out, n) == n;
}
// Opens the book's clips. 1: there is a file (or the backup the reader would go
// back to, put in its place); 0: none; -1: not one this app can read.
static int openClips(const char *book) {
  unsigned char b[4];
  char backup[72];
  clips.len = clipPath(book, "", clips.path, sizeof clips.path);
  clips.count = 0;
  if (!readClips(&clips, 0, b, 3)) {
    const int n = clipPath(book, ".bak", backup, sizeof backup);
    if (dsn_fs_rename(backup, n, clips.path, clips.len) < 0) return 0;
    if (!readClips(&clips, 0, b, 3)) return -1;
  }
  clips.version = b[0];
  clips.count = b[1] | b[2] << 8;
  clips.first = 3;
  for (int i = 0; i < 3; i++) {  // title, author, path
    if (!readClips(&clips, clips.first, b, 4)) return -1;
    const unsigned n = dsn__le(b, 4);
    if (n > CLIP_TEXT) return -1;
    clips.first += 4 + n;
  }
  return clips.version >= 1 && clips.version <= 4 && clips.count <= MAX_CLIPS ? 1 : -1;
}
static int readClip(const struct ClipFile *f, unsigned at, struct Clip *c) {
  const int fixed = f->version >= 4 ? RECORD - 48 : f->version == 3 ? 24 : 20, tail = 48 + (f->version == 1 ? 4 : 2);
  for (int i = 0; i < (int)sizeof c->raw; i++) c->raw[i] = 0;
  for (int i = 0; i < 8; i++) c->raw[AT_OFFSETS + i] = 0xff;
  c->raw[40] = 1;  // still to go to a sync server, as the reader takes an older file's
  unsigned char end[4];
  if (!readClips(f, at, c->raw, fixed) || !readClips(f, at + (unsigned)fixed, c->raw + AT_TITLE, 48) ||
      !readClips(f, at + (unsigned)fixed + 48, end, tail - 48))
    return 0;
  const unsigned stored = dsn__le(end, tail - 48);
  c->text = at + (unsigned)(fixed + tail);
  c->textLen = stored > CLIP_TEXT ? CLIP_TEXT : stored;
  c->next = c->text + stored;
  c->raw[RECORD] = (unsigned char)c->textLen;
  c->raw[RECORD + 1] = (unsigned char)(c->textLen >> 8);
  return 1;
}
static unsigned hashMore(unsigned h, const void *data, int n) {
  for (int i = 0; i < n; i++) h = (h ^ ((const unsigned char *)data)[i]) * 16777619u;
  return h;
}
// What tells clips apart: their text, chapter and time.
static unsigned clipKey(const struct ClipFile *f, const struct Clip *c, int *ok) {
  char part[256];
  unsigned h = hashMore(hashMore(2166136261u, c->raw, 2), c->raw + AT_STAMP, 4);
  for (unsigned at = 0; at < c->textLen;) {
    const int n = imin((int)(c->textLen - at), sizeof part);
    if (!readClips(f, c->text + at, part, n)) return *ok = 0;
    h = hashMore(h, part, n);
    at += (unsigned)n;
  }
  return h;
}

// A new file is gathered in memory and added to the card a block at a time.
static struct {
  char path[128];
  int len, have, ok;
} out;
static void put(const void *data, int n) {
  for (int i = 0; i < n; i++) {
    reply[out.have++] = ((const char *)data)[i];
    if (out.have == 4096) {
      out.ok = out.ok && dsn_fs_append(out.path, out.len, reply, out.have) >= 0;
      out.have = 0;
    }
  }
}
static int putDone(void) {
  if (out.have) out.ok = out.ok && dsn_fs_append(out.path, out.len, reply, out.have) >= 0;
  out.have = 0;
  return out.ok;
}
static void putClipText(const struct ClipFile *f, const struct Clip *c) {
  char part[256];
  for (unsigned at = 0; at < c->textLen && out.ok;) {
    const int n = imin((int)(c->textLen - at), sizeof part);
    out.ok = readClips(f, c->text + at, part, n);
    put(part, n);
    at += (unsigned)n;
  }
}
static void putString(const char *s) {
  const unsigned n = (unsigned)slen(s);
  put(&n, 4);
  put(s, (int)n);
}

// Writes the book's clips anew: without those gone, with the places found, and
// with those in `taken`, the ones from BookFusion. The old file stays until the
// new one is whole, as when the reader itself writes it.
static int rewriteClips(const struct Entry *e, int had, int added, const char *takenPath) {
  struct Clip c;
  int gone = 0, ok = 1;
  for (int i = 0; i < links.count; i++) gone += STATE(&links.link[i]) == LINK_GONE;
  out.len = clipPath(e->path, ".tmp", out.path, sizeof out.path);
  out.have = 0;
  out.ok = 1;
  dsn_fs_delete(out.path, out.len);
  const int total = clips.count - gone + added;
  const unsigned char start[3] = {4, (unsigned char)total, (unsigned char)(total >> 8)};
  put(start, 3);
  if (had) {
    char part[64];
    for (unsigned at = 3; at < clips.first && out.ok;) {
      const int n = imin((int)(clips.first - at), sizeof part);
      out.ok = readClips(&clips, at, part, n);
      put(part, n);
      at += (unsigned)n;
    }
  } else {
    putString(e->title);
    putString("");
    putString(e->path);
  }
  struct ClipFile taken = {.version = 4, .count = added};
  taken.len = putText(taken.path, 0, sizeof taken.path, takenPath);
  int written = 0;
  for (int pass = 0; pass < 2; pass++) {
    const struct ClipFile *const f = pass ? &taken : &clips;
    unsigned at = f->first;
    for (int i = 0; i < f->count && out.ok; i++) {
      if (!readClip(f, at, &c)) return 0;
      at = c.next;
      const int which = linkOf(clipKey(f, &c, &ok));
      if (!ok) return 0;
      const struct Link *const l = which < 0 ? 0 : &links.link[which];
      if (l && STATE(l) == LINK_GONE) continue;
      if (l && STATE(l) == LINK_PLACED)
        for (int k = 0; k < 4; k++) {
          c.raw[AT_OFFSETS + k] = (unsigned char)(l->start >> 8 * k);
          c.raw[AT_OFFSETS + 4 + k] = (unsigned char)((l->start + l->length) >> 8 * k);
        }
      put(c.raw, sizeof c.raw);
      putClipText(f, &c);
      written++;
    }
  }
  if (!putDone() || written != total) return 0;
  char backup[72];
  const int n = clipPath(e->path, ".bak", backup, sizeof backup);
  if (had) {
    dsn_fs_delete(backup, n);
    if (dsn_fs_rename(clips.path, clips.len, backup, n) < 0) return 0;
  }
  if (dsn_fs_rename(out.path, out.len, clips.path, clips.len) >= 0) {
    // Left there, it would come back should the file ever go.
    if (had) dsn_fs_delete(backup, n);
    return 1;
  }
  if (had) dsn_fs_rename(backup, n, clips.path, clips.len);
  return 0;
}

// ---- BookFusion's ----

static unsigned isoTime(const char *s) {  // "2026-12-19T21:49:27.000Z"
  unsigned v[6];
  if (slen(s) < 19) return 0;
  for (int i = 0, at = 0; i < 6; i++) {
    const int digits = i ? 2 : 4;
    v[i] = 0;
    for (int k = 0; k < digits; k++) v[i] = v[i] * 10 + (unsigned)(s[at++] - '0');
    at++;
  }
  const unsigned y = v[0] - (v[1] <= 2), era = y / 400, yoe = y - era * 400;
  const unsigned doy = (153 * (v[1] > 2 ? v[1] - 3 : v[1] + 9) + 2) / 5 + v[2] - 1;
  return (era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 86400 + v[3] * 3600 + v[4] * 60 + v[5];
}

// Sends one clip. Its status, with what came of it in a new link.
static int sendClip(const struct Entry *e, const struct Clip *c, unsigned key, const struct Span *s) {
  const unsigned chapter = dsn__le(c->raw, 2), page = dsn__le(c->raw + AT_PAGES, 2), pages = dsn__le(c->raw + 6, 2);
  struct Place at = {0, chapter, 0, 0, 0};
  if (pages) at.intra = divide((u64)(unsigned)imin((int)page, (int)pages) * NANO, pages);
  locate(&layout, &at);
  int len = imin((int)c->textLen, MAX_QUOTE);
  if (!readClips(&clips, c->text, object, len)) return DSN_ERR_IO;
  if (len < (int)c->textLen)
    while (len > 0 && (object[len - 1] & 0xc0) == 0x80) len--;
  if (len && len < (int)c->textLen && (object[len - 1] & 0x80)) len--;
  object[len] = 0;
  int n = putUint(body, addBody(0, "{\"book_id\":"), bodyCap, e->id);
  n = putUint(body, addBody(n, ",\"chapter_index\":"), bodyCap, chapter);
  n = putNano(body, addBody(n, ",\"position_percentage\":"), bodyCap, at.fraction * 100, 4);
  n = addBody(n, ",\"color\":\"#f7ce46\"");
  if (s) {
    n = putUint(body, addBody(n, ",\"start_offset\":"), bodyCap, s->start);
    n = putUint(body, addBody(n, ",\"end_offset\":"), bodyCap, s->end);
  }
  char title[49];
  for (int i = 0; i < 48; i++) title[i] = (char)c->raw[AT_TITLE + i];
  title[48] = 0;
  if (title[0]) {
    n = addQuoted(addBody(n, ",\"chapter_title\":"), title);
    n = addBody(addQuoted(addBody(n, ",\"chapter_path\":["), title), "]");
  }
  n = addBody(addQuoted(addBody(n, ",\"quote_text\":"), object), "}");
  const int status = call("/api/user/highlights", n);
  const unsigned id = status == 200 || status == 201 ? jsonUint(jsonFind(answer, answerEnd, "id"), answerEnd) : 0;
  const unsigned start = s ? s->start : 0, end = s ? s->end : 0;
  if (id) {
    addLink(key, id, start, end, chapter, LINK_DONE);
    clipsSent++;
  } else if (status == 200 || status == 201 || status == DSN_ERR_TOO_BIG) {
    addLink(key, 0, start, end, chapter, LINK_UNSURE);
    clipsSent++;
  } else if (stops(status)) {
    return status;
  } else {
    addLink(key, 0, start, end, chapter, LINK_REFUSED);
    clipsFailed++;
  }
  // At once: one sent and forgotten would be sent twice.
  saveLinks(e->id);
  return 200;
}

static int sendClips(const struct Entry *e, const unsigned *keys) {
  unsigned char tried[MAX_CLIPS / 8] = {0};
  for (;;) {
    struct Clip c;
    struct Span spans[MAX_SPANS];
    int which[MAX_SPANS], count = 0;
    unsigned chapter = 0, at = clips.first;
    // The next few of one chapter, which is then read once for all of them.
    for (int i = 0; i < clips.count && count < MAX_SPANS; i++) {
      if (!readClip(&clips, at, &c)) return 200;
      at = c.next;
      if (tried[i >> 3] & 1 << (i & 7)) continue;
      const unsigned in = dsn__le(c.raw, 2);
      if (linkOf(keys[i]) >= 0 || !c.textLen || in >= layout.chapters) {
        tried[i >> 3] |= (unsigned char)(1 << (i & 7));
        continue;
      }
      if (count && in != chapter) continue;
      chapter = in;
      which[count] = i;
      spans[count].from = dsn__le(c.raw + AT_OFFSETS, 4);
      spans[count++].to = dsn__le(c.raw + AT_OFFSETS + 4, 4);
    }
    if (!count) return 200;
    const int here = scanChapter(&layout, chapter, spans, count, 1);
    at = clips.first;
    for (int i = 0, k = 0; k < count; i++) {
      if (!readClip(&clips, at, &c)) return 200;
      at = c.next;
      if (i != which[k]) continue;
      const struct Span *const s = &spans[k++];
      tried[i >> 3] |= (unsigned char)(1 << (i & 7));
      // The same clip twice over is sent once. One whose chapter was cleared from
      // the card waits until the reader has opened it again.
      if (linkOf(keys[i]) >= 0 || links.count >= MAX_CLIPS || (s->from != NOWHERE && !here)) continue;
      const int status = sendClip(e, &c, keys[i], s->start < s->end && s->end != NOWHERE ? s : 0);
      if (status != 200) return status;
    }
  }
}

// A highlight of BookFusion's that is not here yet, from the list: a clip added
// to the file of those taken. Its quote is decoded where it stands.
static int takeHighlight(const char *from, const char *end, unsigned id) {
  struct Clip c;
  char text[49];
  const unsigned chapter = jsonUint(jsonFind(from, end, "chapter_index"), end);
  const char *const first = jsonFind(from, end, "start_offset"), *const last = jsonFind(from, end, "end_offset");
  const unsigned start = jsonUint(first, end), stop = jsonUint(last, end);
  for (int i = 0; i < links.count; i++) {
    struct Link *const l = &links.link[i];
    if (STATE(l) != LINK_UNSURE || CHAPTER(l) != chapter || l->start != start || l->start + l->length != stop) continue;
    l->id = id;
    setState(l, LINK_DONE);
    return i;
  }
  const char *const quoted = jsonFind(from, end, "quote_text");
  if (!quoted || *quoted != '"' || chapter >= layout.chapters || links.count >= MAX_CLIPS) return -1;
  for (int i = 0; i < (int)sizeof c.raw; i++) c.raw[i] = 0;
  c.raw[0] = (unsigned char)chapter;
  c.raw[1] = (unsigned char)(chapter >> 8);
  // About where, until its place in the text is known: a hundredth of the chapter.
  int ok = 1;
  const unsigned before = chapter ? sizeThrough(&layout, chapter - 1, 0, &ok) : 0;
  const unsigned size = ok ? sizeThrough(&layout, chapter, 0, &ok) - before : 0;
  const unsigned through = (unsigned)divide(divide(jsonNano(jsonFind(from, end, "position_percentage"), end), 100) * layout.size, NANO);
  c.raw[AT_PAGES] = c.raw[AT_PAGES + 2] =
      (unsigned char)(ok && size && through > before ? imin((int)divide((u64)(through - before) * 100, size), 99) : 0);
  c.raw[6] = 100;
  c.raw[14] = c.raw[15] = 0xff;  // no paragraph
  jsonString(jsonFind(from, end, "added_at"), end, text, sizeof text);
  const unsigned stamp = isoTime(text);
  for (int i = 0; i < 8; i++) c.raw[AT_OFFSETS + i] = 0xff;
  c.raw[40] = 1;
  chapterName(&layout, chapter, text, 48);
  for (int i = 0; text[i]; i++) c.raw[AT_TITLE + i] = (unsigned char)text[i];
  // From the byte before it on: jsonString() ends what it writes first.
  char *const quote = (char *)quoted - 1;
  int n = jsonString(quoted, end, quote, (int)(end - quote) + 5);
  if (n > CLIP_TEXT) {
    n = CLIP_TEXT;
    while (n > 0 && (quote[n] & 0xc0) == 0x80) n--;
  }
  if (n <= 0) return -1;
  unsigned words = 1;
  for (int i = 0; i < n; i++) words += quote[i] == ' ';
  c.raw[12] = (unsigned char)words;
  c.raw[13] = (unsigned char)(words >> 8);
  c.raw[RECORD] = (unsigned char)n;
  c.raw[RECORD + 1] = (unsigned char)(n >> 8);
  unsigned key, later = 0;
  do {  // two of one text and time are told apart by a second
    for (int i = 0; i < 4; i++) c.raw[AT_STAMP + i] = (unsigned char)((stamp + later) >> 8 * i);
    key = hashMore(hashMore(hashMore(2166136261u, c.raw, 2), c.raw + AT_STAMP, 4), quote, n);
    later++;
  } while (linkOf(key) >= 0);
  if (dsn_fs_append(out.path, out.len, c.raw, sizeof c.raw) < 0 || dsn_fs_append(out.path, out.len, quote, n) < 0) {
    out.ok = 0;
    return -1;
  }
  addLink(key, id, start, stop, chapter, first && last && *first != 'n' && stop > start && stop - start < 65536 ? LINK_FAR : LINK_DONE);
  clipsTaken++;
  return links.count - 1;
}

// Reads BookFusion's whole list. Those not here go to the file of those taken,
// those here and no longer there are marked gone, but for the links from `before`
// on: just sent, they may not be in the list yet. *added is how many were taken.
static int takeHighlights(const struct Entry *e, int before, int *added) {
  unsigned char seen[MAX_CLIPS / 8 + 1] = {0};
  int per = 8, done = 0, sure = 1, total = 0, pageNo = 0, ownPages = 0, missing = 0, tooLong = 0, status = 200;
  unsigned firstId = 0;
  char question[80];  // the answer goes where a body otherwise is
  replyCap = sizeof shared;
  body = question;
  bodyCap = sizeof question;
  for (int asked = 0; asked < 400; asked++) {
    if (!ownPages) pageNo = done / per;
    int n = putUint(body, addBody(0, "{\"page\":"), bodyCap, (unsigned)pageNo + 1);
    n = putUint(body, addBody(n, ",\"per_page\":"), bodyCap, (unsigned)per);
    n = putUint(body, addBody(n, ",\"book_id\":"), bodyCap, e->id);
    status = call("/api/user/highlights/search", addBody(n, "}"));
    if ((status == DSN_ERR_TOO_BIG || (status == DSN_ERR_IO && per == 8)) && per > 1 && !ownPages) {
      per /= 2;
      continue;
    }
    if (status == DSN_ERR_TOO_BIG) {  // one that does not fit by itself
      sure = 0;
      status = 200;
      if (ownPages || ++tooLong > 3) {  // or the server sends them all at once
        clipsFailed = -1;
        break;
      }
      done++;
      total++;
      continue;
    }
    if (status != 200) break;
    const char *s = answer, *from;
    int got = 0;
    for (; (from = nextEntry(&s)); got++) {
      const unsigned id = jsonUint(jsonFind(from, s, "id"), s);
      if (!id) {
        sure = 0;
        continue;
      }
      if (!got && id == firstId) break;  // the first page again: it does not go by pages
      if (!firstId) firstId = id;
      int at = -1;
      for (int i = 0; i < links.count && at < 0; i++)
        if (links.link[i].id == id) at = i;
      if (at < 0) at = takeHighlight(from, s, id);
      if (at >= 0) seen[at >> 3] |= (unsigned char)(1 << (at & 7));
      total++;
    }
    done += got;
    missing = 0;
    for (int i = 0; i < before; i++) missing += !(seen[i >> 3] & 1 << (i & 7)) && STATE(&links.link[i]) != LINK_REFUSED;
    if (!got || (got < per && !missing)) break;
    // Fewer than asked for may be the end, or a server with pages of its own size:
    // only an empty page is proof.
    if (got != per) ownPages = 1;
    pageNo++;
  }
  replyCap = sizeof shared.front;
  body = names;
  bodyCap = BODY;
  *added = clipsTaken;
  if (status != 200) return status;
  links.remote = total;
  if (sure && total > 0)
    for (int i = before - 1; i >= 0; i--) {
      if (seen[i >> 3] & 1 << (i & 7)) continue;
      if (STATE(&links.link[i]) == LINK_UNSURE) dropLink(i);  // it never arrived: to be sent again
      else if (STATE(&links.link[i]) != LINK_REFUSED) setState(&links.link[i], LINK_GONE);
    }
  return 200;
}

// Works out where in the reader's text BookFusion's highlights are.
static int placeHighlights(void) {
  int placed = 0;
  unsigned char tried[MAX_CLIPS / 8] = {0};
  for (;;) {
    struct Span spans[MAX_SPANS];
    int which[MAX_SPANS], count = 0;
    for (int i = 0; i < links.count && count < MAX_SPANS; i++) {
      const struct Link *const l = &links.link[i];
      if (STATE(l) != LINK_FAR || tried[i >> 3] & 1 << (i & 7)) continue;
      if (count && CHAPTER(l) != CHAPTER(&links.link[which[0]])) continue;
      tried[i >> 3] |= (unsigned char)(1 << (i & 7));
      spans[count].from = l->start;
      spans[count].to = l->start + l->length;
      which[count++] = i;
    }
    if (!count) return placed;
    if (!scanChapter(&layout, CHAPTER(&links.link[which[0]]), spans, count, 0)) continue;  // not opened yet
    for (int i = 0; i < count; i++) {
      struct Link *const l = &links.link[which[i]];
      const struct Span *const s = &spans[i];
      if (s->end == NOWHERE || s->start >= s->end) {  // past the text: of another edition
        setState(l, LINK_DONE);
        continue;
      }
      l->start = s->start;
      l->length = (unsigned short)(s->end - s->start);
      setState(l, LINK_PLACED);
      placed++;
    }
  }
}

// How many highlights the book has here, or 0.
static int countClips(const char *book) { return openClips(book) > 0 ? clips.count : 0; }

// Deletions, then new clips, then (pull) BookFusion's. The layout is e's.
// 200, or the status that stopped it.
static int syncHighlights(const struct Entry *e, int pull) {
  unsigned *const keys = (unsigned *)(names + BODY);  // of every clip, until they are sent
  _Static_assert(sizeof names - BODY >= sizeof(unsigned) * MAX_CLIPS, "");
  unsigned char seen[MAX_CLIPS / 8] = {0};
  struct Clip c;
  int status = 200, ok = 1;
  const int had = openClips(e->path);
  if (had < 0) {
    clipsFailed = -1;
    return 200;
  }
  loadLinks(e->id);
  // Without its file the book lost its clips some other way than by deleting them.
  if (!had && links.count) links.count = 0, saveLinks(e->id);
  unsigned at = clips.first;
  for (int i = 0; i < clips.count; i++) {
    if (!readClip(&clips, at, &c)) ok = 0;
    if (ok) keys[i] = clipKey(&clips, &c, &ok);
    if (!ok) {
      clipsFailed = -1;
      return 200;
    }
    at = c.next;
    const int l = linkOf(keys[i]);
    if (l >= 0) seen[l >> 3] |= (unsigned char)(1 << (l & 7));
  }

  for (int i = links.count - 1; i >= 0; i--) {
    if (seen[i >> 3] & 1 << (i & 7)) continue;
    if (links.link[i].id) {
      char path[64];
      bookUrl(path, sizeof path, "/api/user/highlights/", links.link[i].id, "");
      status = request("DELETE", path, -1);
      if (stops(status)) return status;
      clipsDeleted++;
    }
    dropLink(i);
    saveLinks(e->id);
  }
  const int before = links.count;
  if ((status = sendClips(e, keys)) != 200 || !pull) return status;

  char takenPath[128];
  const int takenLen = dsn_config_path("taken.txt", takenPath, sizeof takenPath);
  int added = 0;
  if (takenLen <= 0) return 200;
  dsn_fs_delete(takenPath, takenLen);
  out.len = putText(out.path, 0, sizeof out.path, takenPath);
  out.ok = 1;
  clipsTaken = 0;
  status = takeHighlights(e, before, &added);
  if (status != 200 || !out.ok) {
    // Nothing is kept of half a list.
    dsn_fs_delete(takenPath, takenLen);
    loadLinks(e->id);
    clipsTaken = 0;
    if (status == 200) clipsFailed = -1;
    return status;
  }
  int gone = 0;
  for (int i = 0; i < links.count; i++) gone += STATE(&links.link[i]) == LINK_GONE;
  if (placeHighlights() + added + gone > 0) {
    if (!rewriteClips(e, had, added, takenPath)) {
      dsn_fs_delete(takenPath, takenLen);
      clipsTaken = 0;
      clipsFailed = -1;
      return 200;  // the links stay as they were saved
    }
    for (int i = links.count - 1; i >= 0; i--) {
      if (STATE(&links.link[i]) == LINK_GONE) dropLink(i), clipsRemoved++;
      else if (STATE(&links.link[i]) == LINK_PLACED) setState(&links.link[i], LINK_DONE);
    }
  }
  dsn_fs_delete(takenPath, takenLen);
  saveLinks(e->id);
  return 200;
}
