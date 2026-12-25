// A book as the reader keeps it under /.crosspoint: where its files are, the
// saved place, and the chapter sizes a whole-book position is worked out from.
#pragma once
#include "json.h"

// std::hash<std::string> on a 32-bit CrossPoint (libstdc++'s _Hash_bytes): what
// names a book's cache folder.
static unsigned stdHash(const char *s, int n) {
  const unsigned m = 0x5bd1e995;
  unsigned h = 0xc70f6907u ^ (unsigned)n;
  for (; n >= 4; s += 4, n -= 4) {
    unsigned k = dsn__le((const unsigned char *)s, 4) * m;
    k ^= k >> 24;
    h = h * m ^ k * m;
  }
  if (n) h = (h ^ dsn__le((const unsigned char *)s, n)) * m;
  h = (h ^ h >> 13) * m;
  return h ^ h >> 15;
}

static int putText(char *out, int n, int cap, const char *s) {
  while (*s && n + 1 < cap) out[n++] = *s++;
  out[n] = 0;
  return n;
}
static int putUint(char *out, int n, int cap, unsigned v) {
  char digits[11];
  int at = 10;
  digits[10] = 0;
  do digits[--at] = (char)('0' + v % 10);
  while (v /= 10);
  return putText(out, n, cap, digits + at);
}
// nano billionths with `places` decimals, cut rather than rounded.
static inline int putNano(char *out, int n, int cap, u64 nano, int places) {
  const unsigned whole = (unsigned)divide(nano, NANO);
  unsigned rest = (unsigned)(nano - (u64)whole * NANO);
  n = putUint(out, n, cap, whole);
  if (places && n + 1 < cap) out[n++] = '.';
  for (unsigned unit = NANO / 10; places-- > 0 && n + 1 < cap; unit /= 10) {
    out[n++] = (char)('0' + rest / unit);
    rest %= unit;
  }
  out[n] = 0;
  return n;
}

struct Place {
  int known;
  unsigned chapter;   // spine index
  u64 intra;          // how far into it, in billionths
  u64 fraction;       // of the book by chapter sizes: the percentage shown
  u64 inBook;         // BookFusion's page_position_in_book: (chapter + intra) / chapters
};

struct Layout {
  char cache[40];  // the book's folder
  unsigned lut, chapters, tocs, size;
  unsigned page, pages;  // as the saved place has them
};

static int cacheFile(const struct Layout *l, const char *name, char *out, int cap) {
  return putText(out, putText(out, 0, cap, l->cache), cap, name);
}
static int readLayoutBytes(const struct Layout *l, unsigned offset, void *out, int n) {
  char path[64];
  return dsn_fs_read_at(path, cacheFile(l, "/book.bin", path, sizeof path), offset, out, n) == n;
}
static unsigned readWord(const struct Layout *l, unsigned offset, int *ok) {
  unsigned char b[4];
  if (!readLayoutBytes(l, offset, b, 4)) return *ok = 0;
  return dsn__le(b, 4);
}

// The size of the book up to and through a chapter; its table of contents
// entry, or -1, in *toc.
static unsigned sizeThrough(const struct Layout *l, unsigned chapter, int *toc, int *ok) {
  const unsigned at = readWord(l, l->lut + 4 * chapter, ok);
  const unsigned name = *ok ? readWord(l, at, ok) : 0;
  unsigned char b[6];
  if (!*ok || name > 4096 || !readLayoutBytes(l, at + 4 + name, b, 6)) return *ok = 0;
  if (toc) *toc = (short)dsn__le(b + 4, 2);
  return dsn__le(b, 4);
}

// Finds the book's cached layout. 0 until it was opened once, or when its
// file does not read as the layout this app knows (book.bin v10 and v11: a
// later one passes as long as the parts used here have not moved).
static inline int loadLayout(const char *book, struct Layout *l) {
  unsigned char head[9];
  putUint(l->cache, putText(l->cache, 0, sizeof l->cache, "/.crosspoint/epub_"), sizeof l->cache,
          stdHash(book, slen(book)));
  if (!readLayoutBytes(l, 0, head, 9) || head[0] < 10) return 0;
  l->lut = dsn__le(head + 1, 4);
  l->chapters = dsn__le(head + 5, 2);
  l->tocs = dsn__le(head + 7, 2);
  // Five strings (title to text reference) end where the tables begin.
  unsigned at = 9;
  int ok = l->chapters > 0;
  for (int i = 0; ok && i < 5; i++) {
    const unsigned len = readWord(l, at, &ok);
    if (len > 65535) return 0;
    at += 4 + len;
  }
  if (!ok || at != l->lut) return 0;
  l->size = sizeThrough(l, l->chapters - 1, 0, &ok);
  return ok && l->size > 0;
}

// Fills in fraction and inBook from chapter and intra.
static int locate(const struct Layout *l, struct Place *p) {
  int ok = 1;
  const unsigned before = p->chapter ? sizeThrough(l, p->chapter - 1, 0, &ok) : 0;
  const unsigned through = ok ? sizeThrough(l, p->chapter, 0, &ok) : 0;
  if (!ok || through < before) return p->known = 0;
  p->fraction = divide((u64)before * NANO + p->intra * (through - before), l->size);
  p->inBook = divide((u64)p->chapter * NANO + p->intra, l->chapters);
  return p->known = 1;
}

// The place the reader saved.
static inline int loadPlace(struct Layout *l, struct Place *p) {
  unsigned char b[10];
  char path[64];
  p->known = 0;
  const int n = dsn_fs_read(path, cacheFile(l, "/progress.bin", path, sizeof path), b, sizeof b);
  if (n != 4 && n != 6 && n != 10) return 0;
  p->chapter = dsn__le(b, 2);
  l->page = dsn__le(b + 2, 2);
  l->pages = n >= 6 ? dsn__le(b + 4, 2) : 0;
  p->intra = 0;
  if (p->chapter > l->chapters) return 0;
  if (p->chapter == l->chapters) {  // the end-of-book screen, one past the last chapter
    p->chapter--;
    p->intra = NANO;
  } else if (l->pages && l->page != 0xffff) {
    p->intra = divide((u64)(unsigned)imin((int)l->page, (int)l->pages - 1) * NANO, l->pages);
  }
  return locate(l, p);
}

// Moves the reader's saved place. It stores a page, and counts a chapter's
// pages only by laying it out: in the chapter it is already in the count is
// known. In another it is guessed from the sizes, and the chapter's laid-out
// pages are deleted, as the reader then lays it out again and scales the page
// to the real count.
static inline int savePlace(const struct Layout *l, const struct Place *from, const struct Place *to) {
  char path[64];
  unsigned pages = l->pages;
  if (!from->known || !pages || from->chapter != to->chapter) {
    int ok = 1;
    const unsigned size = sizeThrough(l, to->chapter, 0, &ok) - (to->chapter ? sizeThrough(l, to->chapter - 1, 0, &ok) : 0);
    unsigned perPage = 1500;
    if (from->known && pages > 1) {
      const unsigned here = sizeThrough(l, from->chapter, 0, &ok) -
                            (from->chapter ? sizeThrough(l, from->chapter - 1, 0, &ok) : 0);
      perPage = here / pages;
    }
    if (!ok) return 0;
    pages = (unsigned)iclamp((int)(size / (unsigned)imax(200, (int)perPage)), 1, 5000);
    int n = cacheFile(l, "/sections/", path, sizeof path);
    n = putUint(path, n, sizeof path, to->chapter);
    dsn_fs_delete(path, putText(path, n, sizeof path, ".bin"));
  }
  // A fiftieth of a page up, so that a page sent and fetched back is that page.
  unsigned page = (unsigned)divide(to->intra * pages + NANO / 50, NANO);
  if (page >= pages) page = pages - 1;
  const unsigned char b[6] = {(unsigned char)to->chapter, (unsigned char)(to->chapter >> 8),
                              (unsigned char)page,        (unsigned char)(page >> 8),
                              (unsigned char)pages,       (unsigned char)(pages >> 8)};
  return dsn_fs_write(path, cacheFile(l, "/progress.bin", path, sizeof path), b, sizeof b) >= 0;
}

// A chapter's name from the table of contents, or "Section 4".
static inline void chapterName(const struct Layout *l, unsigned chapter, char *out, int cap) {
  int toc = -1, ok = 1;
  sizeThrough(l, chapter, &toc, &ok);
  if (ok && toc >= 0 && toc < (int)l->tocs) {
    const unsigned at = readWord(l, l->lut + 4 * (l->chapters + (unsigned)toc), &ok);
    const unsigned len = ok ? readWord(l, at, &ok) : 0;
    int n = imin((int)len, cap - 1);
    if (ok && n > 0 && len < 4096 && readLayoutBytes(l, at + 4, out, n)) {
      while (n < (int)len && n > 0 && (out[n - 1] & 0x80)) n--;  // cut: no half character at the end
      out[n] = 0;
      return;
    }
  }
  putUint(out, putText(out, 0, cap, "Section "), cap, chapter + 1);
}
