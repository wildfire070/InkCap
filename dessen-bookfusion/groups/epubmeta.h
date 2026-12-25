// The series, its number and the tags of one EPUB, read from the metadata of
// its package document (.opf): the ZIP directory to find it, a small inflate
// to unpack it, and a tag reader that stops at </metadata>, so a book costs a
// few reads however long it is. The same forms CrossPoint's own parser takes:
// calibre:series / calibre:series_index, and EPUB 3 belongs-to-collection with
// collection-type "series" and group-position.
#pragma once
#include "clix.h"

#define SERIES_MAX 120
#define TAGS_MAX 480  // all of a book's tags, each {u8 length, bytes}
#define TAG_MAX 80
#define NO_NUMBER 0x7fffffff

static struct {
  char series[SERIES_MAX + 1];
  int seriesLen;
  int number;  // hundredths, or NO_NUMBER
  unsigned char tags[TAGS_MAX];
  int tagsLen, tagCount;
} meta;

static inline char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

static int equalFold(const char *a, int an, const char *b, int bn) {
  if (an != bn) return 0;
  for (int i = 0; i < an; i++)
    if (lower(a[i]) != lower(b[i])) return 0;
  return 1;
}
static int isWord(const char *a, int an, const char *word) { return equalFold(a, an, word, slen(word)); }

// n cut to at most max bytes, never inside a UTF-8 character.
static int cutText(const char *s, int n, int max) {
  if (n <= max) return n;
  n = max;
  while (n > 0 && ((unsigned char)s[n] & 0xc0) == 0x80) n--;
  return n;
}

// ---- the tag reader, fed a byte at a time ----

#define TAG_CAP 700
#define TEXT_CAP 300
#define COLLECTIONS 4

enum { CAP_NONE, CAP_SUBJECT, CAP_COLLECTION, CAP_TYPE, CAP_POSITION };

static struct {
  char tag[TAG_CAP], text[TEXT_CAP];
  int tagLen, textLen;
  char inTag, quote, done, inMetadata;
  char capture;
  char tail[2];  // the last two bytes of a comment
  char id[24];   // of the captured <meta>, or what it refines
  int idLen;
  struct {
    char id[24], name[SERIES_MAX + 1];
    int idLen, nameLen, number;
    char isSeries;
  } col[COLLECTIONS];
  int cols;
  char calibre;
} xml;

// Entities decoded, runs of white space made one space, ends trimmed; in place.
static int cleanText(char *s, int n) {
  int out = 0, space = 0;
  for (int i = 0; i < n;) {
    unsigned c = (unsigned char)s[i++];
    char enc[4];
    int encLen = 1;
    if (c == '&') {
      int e = i;
      while (e < n && e - i < 10 && s[e] != ';') e++;
      if (e < n && s[e] == ';') {
        const char *w = s + i;
        const int wn = e - i;
        unsigned v = 0;
        if (isWord(w, wn, "amp")) v = '&';
        else if (isWord(w, wn, "lt")) v = '<';
        else if (isWord(w, wn, "gt")) v = '>';
        else if (isWord(w, wn, "quot")) v = '"';
        else if (isWord(w, wn, "apos")) v = '\'';
        else if (wn > 1 && w[0] == '#') {
          const int hex = lower(w[1]) == 'x';
          for (int k = hex ? 2 : 1; k < wn && v < 0x110000; k++) {
            const char d = lower(w[k]);
            const int digit = d >= '0' && d <= '9' ? d - '0' : hex && d >= 'a' && d <= 'f' ? d - 'a' + 10 : -1;
            if (digit < 0) { v = 0; break; }
            v = v * (hex ? 16 : 10) + (unsigned)digit;
          }
          if (v >= 0x110000) v = 0;
        }
        if (v) c = v, i = e + 1;
      }
      if (c >= 0x10000) enc[0] = (char)(0xf0 | c >> 18), enc[1] = (char)(0x80 | (c >> 12 & 63)), enc[2] = (char)(0x80 | (c >> 6 & 63)), enc[3] = (char)(0x80 | (c & 63)), encLen = 4;
      else if (c >= 0x800) enc[0] = (char)(0xe0 | c >> 12), enc[1] = (char)(0x80 | (c >> 6 & 63)), enc[2] = (char)(0x80 | (c & 63)), encLen = 3;
      else if (c >= 0x80) enc[0] = (char)(0xc0 | c >> 6), enc[1] = (char)(0x80 | (c & 63)), encLen = 2;
      else enc[0] = (char)c;
    } else {
      enc[0] = (char)c;
    }
    if (encLen == 1 && (unsigned char)enc[0] <= ' ') {
      space = out > 0;
      continue;
    }
    if (space) s[out++] = ' ', space = 0;
    for (int k = 0; k < encLen; k++) s[out++] = enc[k];
  }
  return out;
}

// "12", "2.5", "-1" in hundredths.
static int parseNumber(const char *s, int n) {
  int i = 0, neg = 0, v = 0, digits = 0, scale = 100;
  if (i < n && (s[i] == '-' || s[i] == '+')) neg = s[i++] == '-';
  for (; i < n && s[i] >= '0' && s[i] <= '9'; i++, digits++) v = imin(v * 10 + s[i] - '0', 9999999);
  v *= 100;
  if (i < n && s[i] == '.')
    for (i++; i < n && s[i] >= '0' && s[i] <= '9'; i++, digits++) scale /= 10, v += (s[i] - '0') * scale;
  if (!digits || i < n) return NO_NUMBER;
  return neg ? -v : v;
}

static void addTag(const char *s, int n) {
  while (n > 0 && *s == ' ') s++, n--;
  while (n > 0 && s[n - 1] == ' ') n--;
  n = cutText(s, n, TAG_MAX);
  if (!n || meta.tagCount == 255 || meta.tagsLen + 1 + n > TAGS_MAX) return;
  for (int at = 0; at < meta.tagsLen; at += 1 + meta.tags[at])
    if (equalFold((char *)meta.tags + at + 1, meta.tags[at], s, n)) return;
  meta.tags[meta.tagsLen++] = (unsigned char)n;
  for (int i = 0; i < n; i++) meta.tags[meta.tagsLen++] = (unsigned char)s[i];
  meta.tagCount++;
}

static int copyCut(char *out, const char *s, int n, int max) {
  n = cutText(s, n, max);
  for (int i = 0; i < n; i++) out[i] = s[i];
  out[n] = 0;
  return n;
}

// The collection called xml.id, made when there is room for one more.
static int collection(void) {
  for (int i = 0; i < xml.cols; i++)
    if (xml.idLen && xml.col[i].idLen == xml.idLen && equalFold(xml.col[i].id, xml.idLen, xml.id, xml.idLen)) return i;
  if (xml.cols == COLLECTIONS) return -1;
  const int c = xml.cols++;
  xml.col[c].idLen = copyCut(xml.col[c].id, xml.id, xml.idLen, 23);
  xml.col[c].nameLen = 0;
  xml.col[c].number = NO_NUMBER;
  xml.col[c].isSeries = 0;
  return c;
}

static void endCapture(void) {
  const int what = xml.capture, n = cleanText(xml.text, xml.textLen);
  xml.capture = CAP_NONE;
  if (!n) return;
  if (what == CAP_SUBJECT) {  // "Fantasy, Epic" is two tags
    for (int from = 0, i = 0; i <= n; i++)
      if (i == n || xml.text[i] == ',') addTag(xml.text + from, i - from), from = i + 1;
    return;
  }
  const int c = collection();
  if (c < 0) return;
  if (what == CAP_COLLECTION) xml.col[c].nameLen = copyCut(xml.col[c].name, xml.text, n, SERIES_MAX);
  else if (what == CAP_TYPE) xml.col[c].isSeries = (char)isWord(xml.text, n, "series");
  else xml.col[c].number = parseNumber(xml.text, n);
}

// The attribute's value inside xml.tag, its length in *n, or 0. A prefix on
// the attribute's name (opf:name) is skipped.
static char *attribute(const char *name, int *n) {
  char *s = xml.tag;
  const int len = xml.tagLen;
  int i = 0;
  while (i < len && (unsigned char)s[i] > ' ') i++;
  while (i < len) {
    while (i < len && ((unsigned char)s[i] <= ' ' || s[i] == '/')) i++;
    int from = i;
    while (i < len && s[i] != '=' && (unsigned char)s[i] > ' ') {
      if (s[i] == ':') from = i + 1;
      i++;
    }
    const int to = i;
    while (i < len && (unsigned char)s[i] <= ' ') i++;
    if (i >= len || s[i] != '=') continue;
    i++;
    while (i < len && (unsigned char)s[i] <= ' ') i++;
    if (i >= len || (s[i] != '"' && s[i] != '\'')) return 0;
    const char q = s[i++];
    const int v = i;
    while (i < len && s[i] != q) i++;
    if (isWord(s + from, to - from, name)) {
      *n = i - v;
      return s + v;
    }
    i++;
  }
  return 0;
}

static void endTag(void) {
  const char *s = xml.tag;
  int n = 0, from;
  if (!xml.tagLen || s[0] == '?' || s[0] == '!') return;
  const int closing = s[0] == '/';
  from = n = closing;
  while (n < xml.tagLen && (unsigned char)s[n] > ' ' && s[n] != '/') {
    if (s[n] == ':') from = n + 1;
    n++;
  }
  const char *name = s + from;
  const int nameLen = n - from;
  if (closing) {
    if (xml.capture) endCapture();
    if (isWord(name, nameLen, "metadata")) xml.done = 1;
    return;
  }
  if (isWord(name, nameLen, "manifest")) xml.done = 1;  // past it: there was no metadata to speak of
  const int empty = s[xml.tagLen - 1] == '/';
  xml.capture = CAP_NONE;
  xml.textLen = 0;
  if (isWord(name, nameLen, "subject") && !empty) {
    xml.capture = CAP_SUBJECT;
  } else if (isWord(name, nameLen, "meta")) {
    int kn = 0, vn = 0;
    char *k = attribute("name", &kn), *v = attribute("content", &vn);
    if (k && v) {
      if (isWord(k, kn, "calibre:series") && !xml.calibre) {
        vn = cleanText(v, vn);
        if (vn) meta.seriesLen = copyCut(meta.series, v, vn, SERIES_MAX), xml.calibre = 1;
      } else if (isWord(k, kn, "calibre:series_index") && meta.number == NO_NUMBER) {
        meta.number = parseNumber(v, cleanText(v, vn));
      }
    }
    k = attribute("property", &kn);
    if (!k || empty) return;
    const int own = isWord(k, kn, "belongs-to-collection");
    const int what = own ? CAP_COLLECTION : isWord(k, kn, "collection-type") ? CAP_TYPE
                     : isWord(k, kn, "group-position") ? CAP_POSITION : CAP_NONE;
    if (!what) return;
    v = attribute(own ? "id" : "refines", &vn);
    if (v && !own && vn && *v == '#') v++, vn--;
    xml.idLen = v ? copyCut(xml.id, v, vn, 23) : 0;
    if (own || xml.idLen) xml.capture = (char)what;
  }
}

static void xmlByte(char c) {
  if (!xml.inTag) {
    if (c == '<') xml.inTag = 1, xml.tagLen = 0, xml.quote = 0, xml.tail[0] = xml.tail[1] = 0;
    else if (xml.capture && xml.textLen < TEXT_CAP) xml.text[xml.textLen++] = c;
    return;
  }
  const int comment = xml.tagLen >= 3 && xml.tag[0] == '!' && xml.tag[1] == '-' && xml.tag[2] == '-';
  if (c == '>' && (comment ? xml.tail[0] == '-' && xml.tail[1] == '-' : !xml.quote)) {
    xml.inTag = 0;
    endTag();
    return;
  }
  if (!comment && xml.tag[0] != '?') {
    if (xml.quote) { if (c == xml.quote) xml.quote = 0; }
    else if ((c == '"' || c == '\'') && xml.tagLen) xml.quote = c;
  }
  xml.tail[0] = xml.tail[1];
  xml.tail[1] = c;
  if (xml.tagLen < TAG_CAP) xml.tag[xml.tagLen++] = c;
}

// ---- inflate (RFC 1951), its output window lent by the caller ----
//
// The window is a little under the format's 32 KB: a match reaching further
// back than it holds ends the book's reading, and one can only come after the
// first 24 KB of a package document. Its metadata is long read by then.
#define WINDOW_SIZE 24576

static struct {
  struct Window *in;
  unsigned at, end;  // what is left of the compressed bytes
  unsigned bits;
  int count;
  char bad;
  unsigned char *win;
  unsigned pos;
  unsigned out;
} z;

struct Huffman {
  unsigned short count[16], *symbol;
};

static unsigned zBits(int need) {
  while (z.count < need) {
    const unsigned char *p = z.at < z.end ? peekAt(z.in, z.at, 1) : 0;
    if (!p) {
      z.bad = 1;
      return 0;
    }
    z.at++;
    z.bits |= (unsigned)*p << z.count;
    z.count += 8;
  }
  const unsigned v = z.bits & ((1u << need) - 1);
  z.bits >>= need;
  z.count -= need;
  return v;
}

static int zDecode(const struct Huffman *h) {
  int code = 0, first = 0, index = 0;
  for (int len = 1; len < 16; len++) {
    code |= (int)zBits(1);
    if (z.bad) return -1;
    const int count = h->count[len];
    if (code - count < first) return h->symbol[index + code - first];
    index += count;
    first = (first + count) << 1;
    code <<= 1;
  }
  z.bad = 1;
  return -1;
}

static void zTable(struct Huffman *h, const unsigned char *length, int n) {
  unsigned short offs[16];
  for (int i = 0; i < 16; i++) h->count[i] = 0;
  for (int i = 0; i < n; i++) h->count[length[i]]++;
  int left = 1;
  for (int i = 1; i < 16; i++) {
    left = left * 2 - h->count[i];
    if (left < 0) {
      z.bad = 1;  // more codes than there are
      return;
    }
  }
  offs[1] = 0;
  for (int i = 1; i < 15; i++) offs[i + 1] = (unsigned short)(offs[i] + h->count[i]);
  for (int i = 0; i < n; i++)
    if (length[i]) h->symbol[offs[length[i]]++] = (unsigned short)i;
}

static void zOut(unsigned char b) {
  z.win[z.pos] = b;
  if (++z.pos == WINDOW_SIZE) z.pos = 0;
  z.out++;
  xmlByte((char)b);
}

static void inflate(void) {
  static const unsigned short lenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                             31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static const unsigned char lenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                             2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static const unsigned char order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  static unsigned short litSymbol[288], distSymbol[32];
  static unsigned char length[320];
  static struct Huffman lit, dist;
  lit.symbol = litSymbol;
  dist.symbol = distSymbol;
  int last;
  do {
    last = (int)zBits(1);
    const int type = (int)zBits(2);
    if (z.bad || type == 3) return;
    if (type == 0) {
      z.bits = 0;
      z.count = 0;
      const unsigned n = zBits(16), inverse = zBits(16);
      if (z.bad || n != (inverse ^ 0xffff)) return;
      for (unsigned i = 0; i < n && !xml.done; i++) {
        zOut((unsigned char)zBits(8));
        if (z.bad) return;
      }
      continue;
    }
    if (type == 1) {
      for (int i = 0; i < 288; i++) length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
      for (int i = 0; i < 30; i++) length[288 + i] = 5;
      zTable(&lit, length, 288);
      zTable(&dist, length + 288, 30);
    } else {
      const int nlen = (int)zBits(5) + 257, ndist = (int)zBits(5) + 1, ncode = (int)zBits(4) + 4;
      if (z.bad || nlen > 286 || ndist > 30) return;
      for (int i = 0; i < 19; i++) length[order[i]] = i < ncode ? (unsigned char)zBits(3) : 0;
      zTable(&lit, length, 19);
      for (int i = 0; i < nlen + ndist && !z.bad;) {
        const int s = zDecode(&lit);
        if (s < 0) return;
        if (s < 16) {
          length[i++] = (unsigned char)s;
          continue;
        }
        if (s == 16 && !i) return;
        const unsigned char v = s == 16 ? length[i - 1] : 0;
        int n = s == 16 ? 3 + (int)zBits(2) : s == 17 ? 3 + (int)zBits(3) : 11 + (int)zBits(7);
        if (i + n > nlen + ndist) return;
        while (n--) length[i++] = v;
      }
      if (z.bad) return;
      zTable(&lit, length, nlen);
      zTable(&dist, length + nlen, ndist);
    }
    while (!z.bad && !xml.done) {
      int s = zDecode(&lit);
      if (s < 0) return;
      if (s < 256) {
        zOut((unsigned char)s);
        continue;
      }
      if (s == 256) break;
      s -= 257;
      if (s >= 29) return;
      int n = lenBase[s] + (int)zBits(lenExtra[s]);
      const int d = zDecode(&dist);
      if (d < 0 || d >= 30) return;
      const int extra = d < 4 ? 0 : d / 2 - 1;
      const unsigned back = (d < 4 ? (unsigned)d + 1 : ((2u + (d & 1)) << extra) + 1) + zBits(extra);
      if (z.bad || back > z.out || back > WINDOW_SIZE) return;
      while (n-- && !xml.done) zOut(z.win[z.pos >= back ? z.pos - back : z.pos + WINDOW_SIZE - back]);
    }
  } while (!last && !z.bad && !xml.done);
}

// ---- the ZIP ----

// The .opf's entry in the ZIP directory. The first one is taken: books with a
// second are next to unknown, and what macOS leaves behind is passed over.
static int isPackage(const char *name, int n) {
  if (n < 5 || !equalFold(name + n - 4, 4, ".opf", 4)) return 0;
  int leaf = n;
  while (leaf > 0 && name[leaf - 1] != '/') leaf--;
  return name[leaf] != '.';
}

// Fills `meta`. Returns 0 when the book could not be read, with nothing in it.
// `arena` is WINDOW_SIZE bytes of scratch memory; `size` is the file's.
static int readEpubMeta(const char *path, int pathLen, unsigned size, unsigned char *arena) {
  for (int i = 0; i < (int)sizeof meta; i++) ((unsigned char *)&meta)[i] = 0;
  for (int i = 0; i < (int)sizeof xml; i++) ((unsigned char *)&xml)[i] = 0;
  meta.number = NO_NUMBER;

  // The end record is the file's last 22 bytes, or up to 64 KB earlier when
  // the ZIP has a comment; 8 KB of one are looked through.
  struct Window dir = {path, pathLen, arena, 8192, 0, 0};
  const int tail = size < 8192 ? (int)size : 8192;
  const unsigned char *p = tail >= 22 ? peekAt(&dir, size - (unsigned)tail, tail) : 0;
  if (!p) return 0;
  int e = tail - 22;
  while (e >= 0 && le32(p + e) != 0x06054b50) e--;
  if (e < 0) return 0;
  const int entries = (int)le16(p + e + 10);
  unsigned at = le32(p + e + 16), method = 0, packed = 0, local = 0;
  int found = 0;
  for (int i = 0; i < entries && !found; i++) {
    if (!(p = peekAt(&dir, at, 46)) || le32(p) != 0x02014b50) return 0;
    const int nameLen = (int)le16(p + 28), skip = (int)le16(p + 30) + (int)le16(p + 32);
    if (nameLen <= 1024) {
      if (!(p = peekAt(&dir, at, 46 + nameLen))) return 0;
      if (isPackage((const char *)p + 46, nameLen)) {
        method = le16(p + 10);
        packed = le32(p + 20);
        local = le32(p + 42);
        found = 1;
      }
    }
    at += 46u + (unsigned)(nameLen + skip);
  }
  if (!found || !(p = peekAt(&dir, local, 30)) || le32(p) != 0x04034b50) return 0;

  static unsigned char inBuf[512];
  struct Window in = {path, pathLen, inBuf, sizeof inBuf, 0, 0};
  z.in = &in;
  z.at = local + 30 + le16(p + 26) + le16(p + 28);
  z.end = z.at + packed;
  z.bits = z.out = z.pos = 0;
  z.count = z.bad = 0;
  z.win = arena;
  if (method == 8) inflate();
  else if (method == 0)
    while (z.at < z.end && !xml.done && (p = peekAt(&in, z.at, 1))) z.at++, xmlByte((char)*p);

  if (!meta.seriesLen) {
    meta.number = NO_NUMBER;
    for (int i = 0; i < xml.cols; i++)
      if (xml.col[i].isSeries && xml.col[i].nameLen) {
        meta.seriesLen = copyCut(meta.series, xml.col[i].name, xml.col[i].nameLen, SERIES_MAX);
        meta.number = xml.col[i].number;
        break;
      }
  }
  return xml.done;
}
