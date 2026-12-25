// Reads CrossPoint's library index, /.crosspoint/library.idx: every book on
// the card in title order, with its author. The layout is CrossPoint's own
// (docs/file-formats.md, "CLX1"), not part of the app API, so anything but the
// version known here is refused. Nothing is held in memory but small windows
// of the file.
#pragma once
#include "launcher.h"

// InkCap/CrossInk's real on-disk CLX1 format is at version 10 as of this port
// (LibraryFormat.h's CLIX_FORMAT_VERSION) -- confirmed byte-for-byte
// positionally compatible with the fields this file reads (every offset
// clxOpen() parses below matches InkCap's ClixHeader exactly), it has simply
// grown by appending fields into what was originally a reserved tail and
// bumping this version byte, never by inserting/reordering earlier ones.
// Accept 2 (crosspoint-reader's own format) through 10 so this keeps working
// across the version range both known-compatible layouts cover; a future
// InkCap format bump past 10 needs re-checking before raising this further.
#define CLX_VERSION_MIN 2
#define CLX_VERSION_MAX 10
#define CLX_MAX_BOOKS 4096

// A window on a file: peekAt reads from where it is asked when the bytes are
// not in the window already.
struct Window {
  const char *path;
  int pathLen;
  unsigned char *buf;
  int cap, len;
  unsigned at;
};

// n bytes at offset, or 0. Valid until the next call on the same window.
static const unsigned char *peekAt(struct Window *w, unsigned offset, int n) {
  if (offset < w->at || offset - w->at > (unsigned)w->len || (int)(offset - w->at) + n > w->len) {
    w->len = 0;
    if (n > w->cap) return 0;
    const int got = dsn_fs_read_at(w->path, w->pathLen, offset, w->buf, w->cap);
    if (got < n) return 0;
    w->at = offset;
    w->len = got;
  }
  return w->buf + (offset - w->at);
}

static inline unsigned le16(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }
static inline unsigned le32(const unsigned char *p) { return le16(p) | le16(p + 2) << 16; }

struct ClxRecord {  // 128 bytes
  unsigned nameOff, fileSize;
  unsigned short firstSeen, folderId;
  unsigned char nameLen, foldLen, authorKeyLen, metadataStatus;
  unsigned char fold[96], authorKey[12];
  unsigned modified;
};

static unsigned char clxRecordBuf[2048] __attribute__((aligned(4))), clxNameBuf[2048] __attribute__((aligned(4)));
#define CLX_PATH "/.crosspoint/library.idx"
static struct Window clxRecords = {CLX_PATH, sizeof CLX_PATH - 1, clxRecordBuf, sizeof clxRecordBuf, 0, 0};
static struct Window clxNames = {CLX_PATH, sizeof CLX_PATH - 1, clxNameBuf, sizeof clxNameBuf, 0, 0};

static struct {
  int books, folders;
  unsigned folderStart, folderLen, recordStart, permStart, nameStart, nameLen;
} clx;

enum { CLX_OK, CLX_MISSING, CLX_UNKNOWN };

static int clxOpen(void) {
  const unsigned char *h = peekAt(&clxNames, 0, 64);
  if (!h) return CLX_MISSING;
  if (h[0] != 'C' || h[1] != 'L' || h[2] != 'X' || h[3] != '1' || h[4] < CLX_VERSION_MIN || h[4] > CLX_VERSION_MAX)
    return CLX_UNKNOWN;
  clx.books = (int)le16(h + 8);
  clx.folders = (int)le16(h + 10);
  clx.folderStart = le32(h + 16);
  clx.folderLen = le32(h + 20);
  clx.recordStart = le32(h + 24);
  clx.permStart = le32(h + 28);
  clx.nameStart = le32(h + 32);
  clx.nameLen = le32(h + 36);
  const unsigned size = le32(h + 40);
  if (clx.books > CLX_MAX_BOOKS || clx.recordStart % 4 || size != clx.nameStart + clx.nameLen) return CLX_UNKNOWN;
  // A file cut short, by a pulled card, lacks its last byte.
  return size && !peekAt(&clxNames, size - 1, 1) ? CLX_MISSING : CLX_OK;
}

static const struct ClxRecord *clxRecord(int ordinal) {
  const unsigned at = clx.recordStart + (unsigned)ordinal * sizeof(struct ClxRecord);
  // Windows start on a record, so the pointer is aligned.
  return ordinal >= 0 && ordinal < clx.books ? (const void *)peekAt(&clxRecords, at, sizeof(struct ClxRecord)) : 0;
}

// Where a book's strings are. The name (the file's) has no length byte of its
// own; the author and the title each follow one.
struct ClxNames {
  const char *name, *author, *title;
  int nameLen, authorLen, titleLen;
  unsigned authorAt;  // file offset
};

static int clxNamesOf(const struct ClxRecord *r, struct ClxNames *out) {
  const unsigned at = clx.nameStart + r->nameOff + 8, end = clx.nameStart + clx.nameLen;
  if (r->nameOff >= clx.nameLen || at >= end) return 0;
  const int most = r->nameLen + 1 + 255 + 1 + 255, room = end - at < (unsigned)most ? (int)(end - at) : most;
  const unsigned char *p = peekAt(&clxNames, at, room);
  if (!p || room < r->nameLen + 2) return 0;
  const int a = r->nameLen, aLen = p[a], t = a + 1 + aLen;
  if (t >= room || t + 1 + p[t] > room) return 0;
  *out = (struct ClxNames){(const char *)p, (const char *)p + a + 1, (const char *)p + t + 1,
                           r->nameLen, aLen, p[t], at + (unsigned)a + 1};
  return 1;
}

// The k-th newest book's ordinal, or -1.
//
// crosspoint-reader's own CLX1 v2 keeps arrival order in the SECOND
// permutation array (offset permStart + 2*(books + k), oldest first), which
// is what the original formula below read. InkCap/CrossInk's current format
// (v4+, confirmed via LibraryIndexFile.cpp's SortOrder switch) has repurposed
// that same slot for author-first-name order (AuthorFirstAsc/Desc) and moved
// real arrival order ("Recent" sort) to the THIRD permutation array instead
// (offset permStart + 2*(2*books + k), oldest first) -- same byte layout and
// count math, different semantic content. Reading the old slot here would
// silently sort by author first name instead of recency: wrong order, not a
// crash, so worth getting right rather than leaving as a quiet drift.
static int clxNewest(int k) {
  if (k < 0 || k >= clx.books) return -1;
  const unsigned char *p = peekAt(&clxNames, clx.permStart + 2u * (unsigned)(3 * clx.books - 1 - k), 2);
  const int ordinal = p ? (int)le16(p) : -1;
  return ordinal < clx.books ? ordinal : -1;
}
