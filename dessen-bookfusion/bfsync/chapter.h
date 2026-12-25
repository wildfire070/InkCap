// A highlight's place in a chapter. CrossPoint counts the visible characters
// before it, BookFusion the UTF-16 units of all the body's text. Both are
// counted in one pass over the chapter as the reader unpacked it, which it does
// when the chapter is first opened. Ported from KatiePoint's BodyTextScanner.h.
#pragma once
#include "book.h"

#define NOWHERE 0xffffffffu
#define MAX_SPANS 8
struct Span {
  unsigned from, to;    // to is past the last one
  unsigned start, end;  // the same in the other count, or NOWHERE
};

static struct {
  struct Span *spans;
  int count, toUtf16;
  unsigned units, visible;  // counted so far
  unsigned next;            // the first count that a span is still waiting for
} scan;

static void settle(int ends) {
  unsigned next = NOWHERE;
  const unsigned at = scan.toUtf16 ? scan.visible : scan.units, other = scan.toUtf16 ? scan.units : scan.visible;
  for (int i = 0; i < scan.count; i++) {
    struct Span *const s = &scan.spans[i];
    if (s->start == NOWHERE && at >= s->from && !(scan.toUtf16 && ends)) s->start = other;
    if (s->end == NOWHERE && at >= s->to && (ends || !scan.toUtf16)) s->end = other;
    const unsigned wait = s->start == NOWHERE ? s->from : s->end == NOWHERE ? s->to : NOWHERE;
    if (wait < next) next = wait;
  }
  scan.next = next;
}
static void countChar(unsigned c, int visible) {
  // From visible characters, a span starts at its first character and ends right
  // after its last, so that text which is not shown stays out of it.
  if (scan.toUtf16) {
    if (visible && scan.visible >= scan.next) settle(0);
    scan.units += c >= 0x10000 ? 2 : 1;
    scan.visible += (unsigned)visible;
    if (visible && scan.visible >= scan.next) settle(1);
  } else {
    if (scan.units >= scan.next) settle(1);
    scan.units += c >= 0x10000 ? 2 : 1;
    scan.visible += (unsigned)visible;
  }
}

static int isWord(const char *s, int n, const char *word) {
  int i = 0;
  while (i < n && word[i] && s[i] == word[i]) i++;
  return i == n && !word[i];
}
static unsigned entity(const char *s, int n) {
  static const struct {
    char name[8];
    unsigned short c;
  } known[] = {{"amp", '&'},      {"lt", '<'},       {"gt", '>'},       {"quot", '"'},      {"apos", '\''},
               {"nbsp", 0xa0},    {"shy", 0xad},     {"ndash", 0x2013}, {"mdash", 0x2014},  {"lsquo", 0x2018},
               {"rsquo", 0x2019}, {"ldquo", 0x201c}, {"rdquo", 0x201d}, {"hellip", 0x2026}, {"copy", 0xa9}};
  if (n && s[0] == '#') {
    const int hex = n > 1 && (s[1] | 32) == 'x';
    unsigned v = 0;
    for (int i = 1 + hex; i < n && v < 0x110000; i++) {
      const int digit = s[i] <= '9' ? s[i] - '0' : (s[i] | 32) - 'a' + 10;
      if (digit < 0 || digit >= (hex ? 16 : 10)) break;
      v = v * (hex ? 16 : 10) + (unsigned)digit;
    }
    return v && v < 0x110000 ? v : 0xfffd;
  }
  for (unsigned i = 0; i < sizeof known / sizeof known[0]; i++)
    if (isWord(s, n, known[i].name)) return known[i].c;
  return 0xfffd;
}

// Fills in each span's start and end. 0: the chapter is not on the card yet.
// Overwrites object, which the including file has.
static int scanChapter(const struct Layout *l, unsigned chapter, struct Span *spans, int count, int toUtf16) {
  char path[72];
  int len = cacheFile(l, "/html/", path, sizeof path);
  len = putText(path, putUint(path, len, sizeof path, chapter), sizeof path, ".html");
  enum { TEXT, TAG, COMMENT, ENTITY } mode = TEXT;
  char word[10];  // the name of a tag, or an entity
  int n = 0, inBody = 0, hidden = 0, named = 0, quote = 0, dashes = 0, wasCr = 0, more = 0, done = 0;
  unsigned c = 0, offset = 0;
  char last = 0;
  scan.spans = spans;
  scan.count = count;
  scan.toUtf16 = toUtf16;
  scan.units = scan.visible = scan.next = 0;
  for (int i = 0; i < count; i++) spans[i].start = spans[i].end = NOWHERE;
  for (int got; !done && scan.next != NOWHERE && (got = dsn_fs_read_at(path, len, offset, object, sizeof object)) > 0;) {
    for (int at = 0; at < got && !done; at++) {
      const char b = object[at];
      if (mode == TAG) {
        if (quote) {
          if (b == quote) quote = 0;
          continue;
        }
        if (!named) {
          if (b != '>' && !isSpace(b) && !(b == '/' && n > 0)) {
            if (n < (int)sizeof word) word[n] = (char)(b | 32);
            n++;
            if (n == 3 && word[0] == ('!' | 32) && word[1] == '-' && word[2] == '-') mode = COMMENT, dashes = 0;
            continue;
          }
          named = 1;
        }
        if (b == '"' || b == '\'') {
          quote = b;
        } else if (b == '>') {
          mode = TEXT;
          const int closing = n > 0 && word[0] == '/';
          const char *const name = word + closing;
          const int size = n > (int)sizeof word ? 0 : n - closing;
          if (isWord(name, size, "body")) {
            if (closing) done = 1;
            inBody = 1;
          } else if (inBody && (isWord(name, size, "head") || isWord(name, size, "style") || isWord(name, size, "script") ||
                                isWord(name, size, "title") || isWord(name, size, "rp"))) {
            if (closing) hidden -= hidden > 0;
            else if (last != '/') hidden++;
          }
        }
        last = b;
        continue;
      }
      if (mode == COMMENT) {
        if (b == '>' && dashes >= 2) mode = TEXT;
        dashes = b == '-' ? dashes + 1 : 0;
        continue;
      }
      if (mode == ENTITY) {
        if (b == ';') {
          mode = TEXT;
          countChar(entity(word, n), !hidden);
          continue;
        }
        if (n < (int)sizeof word && b != '<' && b != '&' && b != ' ' && b != '\n') {
          word[n++] = b;
          continue;
        }
        // Not one after all: the '&' and what followed are text.
        mode = TEXT;
        for (int i = -1; i < n; i++) countChar('&', !hidden);
      }
      if (b == '<') {
        mode = TAG;
        n = named = quote = 0;
        last = 0;
        continue;
      }
      if (!inBody) continue;
      if (b == '&') {
        mode = ENTITY;
        n = 0;
        continue;
      }
      const unsigned char u = (unsigned char)b;
      if (more && (u & 0xc0) == 0x80) {
        c = c << 6 | (u & 63);
        if (--more) continue;
      } else if (u < 0x80) {
        more = 0;
        c = u;
      } else if (u >= 0xc0 && u < 0xf8) {
        more = u < 0xe0 ? 1 : u < 0xf0 ? 2 : 3;
        c = u & (0x3fu >> more);
        continue;
      } else {
        more = 0;
        c = 0xfffd;
      }
      // XML makes one line end of "\r\n".
      const int afterCr = wasCr;
      wasCr = c == '\r';
      if (c == '\n' && afterCr) continue;
      countChar(c, !hidden);
    }
    offset += (unsigned)got;
  }
  if (!offset) return 0;
  settle(1);  // an end at the end of the text
  return 1;
}
