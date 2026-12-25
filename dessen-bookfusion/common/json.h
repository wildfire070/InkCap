// A JSON reader for small objects, and for files larger than memory that hold
// a list of them. Integer arithmetic only: an app has no floating point.
#pragma once
#include "launcher.h"

typedef unsigned long long u64;
#define NANO 1000000000u

// n / d. The compiler's own 64-bit division lives in libgcc, which an app does
// not link.
static inline u64 divide(u64 n, unsigned d) {
  u64 q = 0, rest = 0;
  for (int i = 0; i < 64; i++) {
    rest = rest << 1 | n >> 63;
    n <<= 1;
    q <<= 1;
    if (rest >= d) {
      rest -= d;
      q |= 1;
    }
  }
  return q;
}

static inline int isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

// Past the string that starts at s (its quote), or end.
static inline const char *skipString(const char *s, const char *end) {
  for (s++; s < end && *s != '"'; s++)
    if (*s == '\\') s++;
  return s < end ? s + 1 : end;
}

// The value of `key` in the object at s, or 0. Keys of nested objects do not count.
static inline const char *jsonFind(const char *s, const char *end, const char *key) {
  const int keyLen = slen(key);
  int depth = 0;
  while (s < end) {
    if (*s == '"') {
      const char *name = s + 1, *after = skipString(s, end), *v = after;
      while (v < end && isSpace(*v)) v++;
      if (depth == 1 && v < end && *v == ':') {
        int same = after - 1 - name == keyLen;
        for (int i = 0; same && i < keyLen; i++) same = name[i] == key[i];
        for (v++; v < end && isSpace(*v);) v++;
        if (same) return v < end ? v : 0;
        after = v;
      }
      s = after;
      continue;
    }
    if (*s == '{' || *s == '[') depth++;
    if (*s == '}' || *s == ']') depth--;
    s++;
  }
  return 0;
}

static inline int putUtf8(char *out, unsigned c) {
  if (c < 0x80) return out[0] = (char)c, 1;
  if (c < 0x800) return out[0] = (char)(0xc0 | c >> 6), out[1] = (char)(0x80 | (c & 63)), 2;
  if (c < 0x10000)
    return out[0] = (char)(0xe0 | c >> 12), out[1] = (char)(0x80 | (c >> 6 & 63)), out[2] = (char)(0x80 | (c & 63)), 3;
  return out[0] = (char)(0xf0 | c >> 18), out[1] = (char)(0x80 | (c >> 12 & 63)), out[2] = (char)(0x80 | (c >> 6 & 63)),
         out[3] = (char)(0x80 | (c & 63)), 4;
}
static inline unsigned hex4(const char *s) {
  unsigned v = 0;
  for (int i = 0; i < 4; i++) {
    const char c = s[i];
    v = v << 4 | (unsigned)(c >= '0' && c <= '9' ? c - '0' : ((c | 32) - 'a' + 10) & 15);
  }
  return v;
}

// The string at v, decoded and NUL-terminated. Its length, or -1 when v holds
// no string or it does not fit: a path cut short would be another file's.
static inline int jsonString(const char *v, const char *end, char *out, int cap) {
  out[0] = 0;
  if (!v || *v != '"') return -1;
  int n = 0;
  for (v++; v < end && *v != '"'; v++) {
    if (n + 5 > cap) return out[0] = 0, -1;
    if (*v != '\\') {
      out[n++] = *v;
      continue;
    }
    if (++v >= end) break;
    switch (*v) {
      case 'n': out[n++] = '\n'; break;
      case 't': out[n++] = '\t'; break;
      case 'r': out[n++] = '\r'; break;
      case 'b': out[n++] = '\b'; break;
      case 'f': out[n++] = '\f'; break;
      case 'u': {
        if (end - v < 5) return out[0] = 0, -1;
        unsigned c = hex4(v + 1);
        v += 4;
        if (c >= 0xd800 && c < 0xdc00 && end - v > 6 && v[1] == '\\' && v[2] == 'u') {
          c = 0x10000 + ((c - 0xd800) << 10) + (hex4(v + 3) - 0xdc00);
          v += 6;
        }
        n += putUtf8(out + n, c);
        break;
      }
      default: out[n++] = *v;
    }
  }
  out[n] = 0;
  return n;
}

// The number at v in billionths, or as a quoted number; 0 for anything else.
// Negative ones are 0 too: nothing read here is below zero.
static inline u64 jsonNano(const char *v, const char *end) {
  if (!v) return 0;
  if (*v == '"') v++;
  u64 m = 0;
  int scale = 9, digits = 0, point = 0;
  for (; v < end; v++) {
    if (*v >= '0' && *v <= '9') {
      if (digits < 17) {
        m = m * 10 + (unsigned)(*v - '0');
        if (m) digits++;
        if (point) scale--;
      } else if (!point) {
        scale++;
      }
    } else if (*v == '.' && !point) {
      point = 1;
    } else {
      break;
    }
  }
  if (v < end && (*v | 32) == 'e') {
    int exp = 0, minus = 0;
    for (v++; v < end && (*v == '-' || *v == '+'); v++) minus = *v == '-';
    for (; v < end && *v >= '0' && *v <= '9' && exp < 100; v++) exp = exp * 10 + *v - '0';
    scale += minus ? -exp : exp;
  }
  for (; scale > 0 && m < 1000000000000000000ull; scale--) m *= 10;
  for (; scale < 0 && m; scale++) m = divide(m, 10);
  return m;
}
static inline unsigned jsonUint(const char *v, const char *end) {
  unsigned n = 0;
  if (v && *v == '"') v++;
  for (; v && v < end && *v >= '0' && *v <= '9'; v++) n = n * 10 + (unsigned)(*v - '0');
  return n;
}

// Reads a file's objects one at a time through a small window.
struct ObjectReader {
  const char *path;
  unsigned offset;  // of the next byte to read: after an object, just past it
  int level;        // how deep the wanted objects are: 1 for JSON lines, 3 in {"list": [{}]}
  int depth, inString, escaped;
  int have, at;
  char window[384];
};
static inline void openObjects(struct ObjectReader *r, const char *path, unsigned offset, int level) {
  r->path = path;
  r->offset = offset;
  r->level = level;
  r->depth = r->inString = r->escaped = r->have = r->at = 0;
}
// The next object, NUL-terminated, into out: its length, 0 at the end of the
// file (an unfinished object there is left for later), or DSN_ERR_TOO_BIG for
// one that does not fit, after which the next call goes on behind it.
static inline int nextObject(struct ObjectReader *r, char *out, int cap) {
  int n = 0, taking = 0, tooBig = 0;
  for (;;) {
    if (r->at >= r->have) {
      r->have = dsn_fs_read_at(r->path, slen(r->path), r->offset, r->window, sizeof r->window);
      r->at = 0;
      if (r->have <= 0) return r->have = 0, 0;
    }
    const char c = r->window[r->at++];
    r->offset++;
    if (c == '\n' && r->level == 1) {
      // A line a power cut left unfinished must not swallow the next one.
      r->depth = r->inString = r->escaped = n = taking = tooBig = 0;
    } else if (r->inString) {
      if (r->escaped) r->escaped = 0;
      else if (c == '\\') r->escaped = 1;
      else if (c == '"') r->inString = 0;
    } else if (c == '"') {
      r->inString = 1;
    } else if (c == '{' || c == '[') {
      if (++r->depth == r->level && c == '{') taking = 1;
    }
    if (taking) {
      if (n + 1 < cap) out[n++] = c;
      else tooBig = 1;
    }
    if (!r->inString && (c == '}' || c == ']')) {
      if (r->depth-- == r->level && taking) {
        out[n] = 0;
        return tooBig ? DSN_ERR_TOO_BIG : n;
      }
    }
  }
}
