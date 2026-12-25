#if CROSSPOINT_DESSEN_APPS
#include "CrosspointServices.h"

#include <Epub.h>
#include <FreeInkUIGfxRenderer.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>  // declares the `gpio` singleton (touch/hasTouch)
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <sdk/dessen_abi.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string_view>
#include <vector>

#include "Bitmap.h"
#include "LibraryBuilder.h"
#include "LibraryIndexFile.h"
#include "LibraryText.h"
#include "MappedInputManager.h"
#include "RecentBooksStore.h"
#include "activities/home/RecentBookProgress.h"
#include "components/UITheme.h"
#include "components/icons/cover.h"  // CoverIcon, the fallback-cover glyph

namespace {
bool shelfControl(unsigned char c) { return c < 0x20 || c == 0x7f; }

bool shelfPathValid(std::string_view path) {
  return !path.empty() && path.front() == '/' && path.size() <= DSN_BOOK_PATH_MAX &&
         std::none_of(path.begin(), path.end(), shelfControl);
}

int writeShelfRow(char* out, uint32_t cap, std::string_view path, std::string_view title, std::string_view author) {
  if (!shelfPathValid(path)) {
    if (!cap) return DSN_ERR_TOO_BIG;
    *out = '\n';
    return 1;
  }
  constexpr std::string_view suffix = "\t-1\n";
  const size_t bytes = path.size() + title.size() + author.size() + 2 + suffix.size();
  if (bytes > cap) return DSN_ERR_TOO_BIG;

  char* pos = out;
  memcpy(pos, path.data(), path.size());
  pos += path.size();
  for (std::string_view field : {title, author}) {
    *pos++ = '\t';
    for (char c : field) *pos++ = shelfControl(c) ? ' ' : c;
  }
  memcpy(pos, suffix.data(), suffix.size());
  return static_cast<int>(bytes);
}

int bookProgressPercent(const std::string& path) {
  RecentBook book;
  book.path = path;
  const float p = RecentBookProgress::loadPercent(book);
  return RecentBookProgress::hasPercent(p) ? static_cast<int>(p + 0.5f) : -1;
}
}  // namespace

// Cache the native Recent tab's overlap lookup for this launcher's lifetime.
struct CrosspointServices::ShelfOverlap {
  static constexpr size_t MAX_OPENED = RecentBooksStore::MAX_RECENT_BOOKS;
  uint64_t paths[MAX_OPENED] = {};
  uint16_t rows[MAX_OPENED] = {};
  uint16_t openedCount = 0, bookCount = 0, nextFirstSeen = 0, hiddenCount = 0;
  uint32_t indexSize = 0;

  bool resolve(library::LibraryIndexFile& index, const library::BookIdentity* identities, uint16_t count) {
    const auto& header = index.header();
    if (header.selfSize == indexSize && header.bookCount == bookCount && header.nextFirstSeen == nextFirstSeen &&
        count == openedCount && std::equal(identities, identities + count, paths, [](const auto& book, uint64_t hash) {
          return book.pathHash == hash;
        }))
      return true;

    uint16_t ascending[MAX_OPENED];
    if (!index.recentRowsFor(identities, count, ascending)) return false;

    // An opened file can have changed size since the current index was written.
    library::BookIdentity unresolved[MAX_OPENED];
    uint16_t pending[MAX_OPENED], n = 0;
    for (uint16_t i = 0; i < count; ++i) {
      if (ascending[i] == UINT16_MAX && identities[i].fileSize) {
        pending[n] = i;
        unresolved[n++] = {identities[i].pathHash, 0};
      }
    }
    if (n) {
      uint16_t found[MAX_OPENED];
      if (!index.recentRowsFor(unresolved, n, found)) return false;
      for (uint16_t i = 0; i < n; ++i) ascending[pending[i]] = found[i];
    }

    indexSize = header.selfSize;
    bookCount = header.bookCount;
    nextFirstSeen = header.nextFirstSeen;
    openedCount = count;
    hiddenCount = 0;
    for (uint16_t i = 0; i < count; ++i) {
      paths[i] = identities[i].pathHash;
      if (ascending[i] < bookCount) rows[hiddenCount++] = bookCount - 1 - ascending[i];
    }
    std::sort(rows, rows + hiddenCount);
    hiddenCount = std::unique(rows, rows + hiddenCount) - rows;
    return true;
  }
};

CrosspointServices::CrosspointServices(std::string appName, std::string appDir)
    : appName_(std::move(appName)), appDir_(std::move(appDir)) {}
CrosspointServices::~CrosspointServices() = default;

uint32_t CrosspointServices::timeNow() {
  const time_t t = ::time(nullptr);
  return t > 0 ? static_cast<uint32_t>(t) : 0;
}

// The binding already enforced the path rules. App paths are SD paths as-is:
// apps are user-installed from the owner's own card (whole-card policy).
int CrosspointServices::resolve(const char* path, uint32_t maxLen) {
  if (!path || path[0] != '/' || strlen(path) > maxLen) return DSN_ERR_INVALID;
  return 0;
}

int CrosspointServices::fsRead(const char* path, uint8_t* out, uint32_t cap) {
  if (int e = resolve(path)) return e;
  HalFile f;
  if (!Storage.openFileForRead("DSN", path, f)) return DSN_ERR_IO;
  const size_t size = f.fileSize();
  if (size > cap) return DSN_ERR_TOO_BIG;
  const int got = f.read(out, size);
  return got == static_cast<int>(size) ? static_cast<int>(size) : DSN_ERR_IO;
}

int CrosspointServices::fsReadAt(const char* path, uint32_t offset, uint8_t* out, uint32_t cap) {
  if (int e = resolve(path)) return e;
  HalFile f;
  if (!Storage.openFileForRead("DSN", path, f)) return DSN_ERR_IO;
  if (offset >= f.fileSize()) return 0;
  if (!f.seek(offset)) return DSN_ERR_IO;
  const int got = f.read(out, cap);
  return got < 0 ? DSN_ERR_IO : got;
}

int CrosspointServices::fsWrite(const char* path, const uint8_t* data, uint32_t n) {
  if (int e = resolve(path)) return e;
  HalFile f;
  if (!Storage.openFileForWrite("DSN", path, f)) return DSN_ERR_IO;
  const size_t wrote = f.write(data, n);
  const bool closed = f.close();  // close flushes buffered data; its failure means a short write
  return (wrote == n && closed) ? 0 : DSN_ERR_IO;
}

int CrosspointServices::fsDelete(const char* path) {
  if (int e = resolve(path)) return e;
  return Storage.remove(path) ? 0 : DSN_ERR_IO;
}

int CrosspointServices::fsAppDir(char* out, uint32_t cap) {
  if (appDir_.size() + 1 > cap) return DSN_ERR_TOO_BIG;
  memcpy(out, appDir_.c_str(), appDir_.size() + 1);
  return static_cast<int>(appDir_.size());
}

int CrosspointServices::recents(char* out, uint32_t cap) {
  std::string acc;
  for (const RecentBook& b : RECENT_BOOKS.getBooks()) {
    char pct[8];
    snprintf(pct, sizeof pct, "%d", bookProgressPercent(b.path));  // -1 when unknown
    acc += b.path;
    acc += '\t';
    // Normalize control chars to space (as writeShelfRow does) so a title or
    // author with an embedded tab/newline cannot forge columns or rows.
    for (char c : b.title) acc += shelfControl(c) ? ' ' : c;
    acc += '\t';
    for (char c : b.author) acc += shelfControl(c) ? ' ' : c;
    acc += '\t';
    acc += pct;
    acc += '\n';
  }
  if (acc.size() > cap) return DSN_ERR_TOO_BIG;
  memcpy(out, acc.data(), acc.size());
  return static_cast<int>(acc.size());
}

int CrosspointServices::recentShelf(uint32_t first, uint32_t count, char* out, uint32_t cap) {
  if (count > DSN_SHELF_PAGE_MAX) return DSN_ERR_INVALID;
  if (!count) return 0;

  const RecentBook* opened[ShelfOverlap::MAX_OPENED];
  library::BookIdentity identities[ShelfOverlap::MAX_OPENED];
  uint16_t openedCount = 0;
  for (const RecentBook& book : RECENT_BOOKS.getBooks()) {
    if (openedCount == ShelfOverlap::MAX_OPENED) break;
    if (!shelfPathValid(book.path)) continue;
    auto file = Storage.open(book.path.c_str());
    if (!file || file.isDirectory()) continue;
    identities[openedCount] = {library::clixPathHash(book.path.data(), book.path.size()),
                               static_cast<uint32_t>(file.fileSize())};
    opened[openedCount++] = &book;
  }
  uint32_t used = 0;
  while (first < openedCount && count) {
    const RecentBook& book = *opened[first++];
    const int bytes = writeShelfRow(out + used, cap - used, book.path, book.title, book.author);
    if (bytes < 0) return used ? static_cast<int>(used) : bytes;
    used += bytes;
    --count;
  }
  if (!count) return static_cast<int>(used);

  uint32_t row = first - openedCount;
  library::LibraryIndexFile index;
  const char* indexPath = library::libraryIndexPath();
  if (!index.open(indexPath)) return Storage.exists(indexPath) ? DSN_ERR_IO : static_cast<int>(used);
  if (row >= index.bookCount()) return static_cast<int>(used);
  if (!shelfOverlap_) shelfOverlap_ = makeUniqueNoThrow<ShelfOverlap>();
  if (!shelfOverlap_ || !shelfOverlap_->resolve(index, identities, openedCount)) return DSN_ERR_IO;

  size_t hidden = 0;
  while (hidden < shelfOverlap_->hiddenCount && shelfOverlap_->rows[hidden] <= row) {
    ++hidden;
    ++row;
  }
  uint16_t ordinals[DSN_SHELF_PAGE_MAX];
  uint32_t n = 0;
  for (; n < count && row < index.bookCount(); ++row) {
    if (hidden < shelfOverlap_->hiddenCount && shelfOverlap_->rows[hidden] == row) {
      ++hidden;
      continue;
    }
    ordinals[n++] = index.ordinalForRow(library::SortOrder::RecentDesc, static_cast<uint16_t>(row));
  }
  if (index.ioFailed()) return DSN_ERR_IO;
  if (!n) return static_cast<int>(used);
  auto folders = makeUniqueNoThrow<library::LibraryIndexFile::FolderLookup[]>(n);
  if (!folders) return DSN_ERR_IO;
  library::ClixRecord rec{};
  for (uint32_t i = 0; i < n; ++i) {
    folders[i].id = index.readRecord(ordinals[i], rec) ? rec.folderId : UINT16_MAX;
    if (index.ioFailed()) return DSN_ERR_IO;
  }
  if (!index.readFolders(folders.get(), n)) return DSN_ERR_IO;

  std::string name, title, author;
  for (uint32_t i = 0; i < n; ++i) {
    std::string path;
    if (folders[i].path[0] && index.readRecord(ordinals[i], rec) && index.readName(rec, name)) {
      path = library::joinLibraryPath(folders[i].path, name);
      if (!index.readTitle(rec, title)) title = name;
      index.readAuthor(rec, author);
    }
    if (index.ioFailed()) return DSN_ERR_IO;
    const int bytes = writeShelfRow(out + used, cap - used, path, title, author);
    if (bytes < 0) return used ? static_cast<int>(used) : bytes;
    used += bytes;
  }
  return static_cast<int>(used);
}

int CrosspointServices::bookProgress(const char* path) {
  if (resolve(path, DSN_BOOK_PATH_MAX)) return -1;
  return bookProgressPercent(path);
}

// The firmware's fallback cover (drawCoverPlaceholder) as a 1-bit bitmap: a
// white top band with the book glyph, a black body, and a border. Returned by
// bookCover() whenever a book has no usable cover, so every book shows one.
namespace {
int packPlaceholderCover(uint8_t* out, uint32_t cap, int w, int h) {
  const uint32_t stride = (static_cast<uint32_t>(w) + 7) / 8;
  const uint32_t need = 4 + stride * static_cast<uint32_t>(h);
  if (need > cap) return DSN_ERR_TOO_BIG;
  out[0] = static_cast<uint8_t>(w);
  out[1] = static_cast<uint8_t>(w >> 8);
  out[2] = static_cast<uint8_t>(h);
  out[3] = static_cast<uint8_t>(h >> 8);
  uint8_t* px = out + 4;
  memset(px, 0, stride * static_cast<uint32_t>(h));
  auto set = [&](int x, int y) {
    if (x >= 0 && x < w && y >= 0 && y < h) px[static_cast<uint32_t>(y) * stride + (x >> 3)] |= 0x80 >> (x & 7);
  };
  const int top = h / 3;
  for (int y = top; y < h; ++y)
    for (int x = 0; x < w; ++x) set(x, y);  // black body (bottom two thirds)
  for (int x = 0; x < w; ++x) set(x, 0), set(x, h - 1);
  for (int y = 0; y < h; ++y) set(0, y), set(w - 1, y);  // border
  if (w >= 36 && top >= 36) {                            // book glyph, centred in the top band
    const int ix = (w - 32) / 2, iy = (top - 32) / 2;
    for (int row = 0; row < 32; ++row)
      for (int col = 0; col < 32; ++col)
        if (((CoverIcon[row * 4 + (col >> 3)] >> (7 - (col & 7))) & 1) == 0) set(ix + col, iy + row);  // bit0 = ink
  }
  return static_cast<int>(need);
}
}  // namespace

// A book's cover as a dithered 1-bit bitmap scaled to `height`: writes
// {u16 w, u16 h} then the packed MSB-first rows (the dsn_bitmap BW format).
// Generates and caches the thumbnail on first use (the slow part -- decoding
// the cover image), so apps should request one per redraw, not per instruction.
// A book with no usable cover gets the firmware's placeholder, so it never
// returns 0 for a real book. PSRAM only, same as InkCap's own Home-cover
// pipeline: the decode/scale buffers are too large for a C3's internal RAM.
// Scoped to EPUB only for this port (InkCap's reflowable-book-format check is
// per-format, not unified the way crosspoint-reader's is) -- XTC/TXT/Markdown
// covers fall back to the placeholder, matching this syscall's own documented
// "no usable cover" behavior rather than failing outright.
int CrosspointServices::bookCover(const char* path, uint32_t height, uint8_t* out, uint32_t cap) {
#ifndef BOARD_HAS_PSRAM
  (void)path, (void)height, (void)out, (void)cap;
  return DSN_ERR_UNAVAILABLE;  // covers need PSRAM for the decode/scale buffers
#else
  if (resolve(path, DSN_BOOK_PATH_MAX)) return DSN_ERR_INVALID;
  const std::string full(path);
  if (height < 16 || height > 512) return DSN_ERR_INVALID;
  const int ph = static_cast<int>(height), pw = ph * 2 / 3;  // placeholder size (book aspect)
  if (!FsHelpers::hasEpubExtension(full)) return packPlaceholderCover(out, cap, pw, ph);
  Epub epub(full, "/.crosspoint");
  const std::string thumb = epub.getThumbBmpPath(0, static_cast<int>(height));
  if (!Storage.exists(thumb.c_str())) {  // decode + cache on first use (slow)
    if (!(epub.load() && epub.generateThumbBmp(0, static_cast<int>(height))))
      return packPlaceholderCover(out, cap, pw, ph);  // no cover image in this book
  }
  HalFile file;
  if (!Storage.openFileForRead("DSN", thumb, file)) return packPlaceholderCover(out, cap, pw, ph);
  Bitmap bmp(file);
  if (bmp.parseHeaders() != BmpReaderError::Ok) return packPlaceholderCover(out, cap, pw, ph);
  const int w = bmp.getWidth(), h = bmp.getHeight();
  if (w <= 0 || h <= 0) return packPlaceholderCover(out, cap, pw, ph);
  const uint32_t stride = (static_cast<uint32_t>(w) + 7) / 8;
  const uint32_t need = 4 + stride * static_cast<uint32_t>(h);
  if (need > cap) return DSN_ERR_TOO_BIG;
  out[0] = static_cast<uint8_t>(w);
  out[1] = static_cast<uint8_t>(w >> 8);
  out[2] = static_cast<uint8_t>(h);
  out[3] = static_cast<uint8_t>(h >> 8);
  uint8_t* px = out + 4;
  memset(px, 0, stride * static_cast<uint32_t>(h));
  static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  std::vector<uint8_t> gray(w), rowbuf(static_cast<size_t>(w) * 4 + 16);
  for (int y = 0; y < h; ++y) {
    // A mid-image row failure would otherwise return a half-zeroed bitmap as
    // complete; fall back to the placeholder like every other failure here.
    if (bmp.readRowGray(y, gray.data(), rowbuf.data()) != BmpReaderError::Ok)
      return packPlaceholderCover(out, cap, pw, ph);
    uint8_t* line = px + static_cast<uint32_t>(y) * stride;
    for (int x = 0; x < w; ++x)
      if (gray[x] < BAYER[y & 3][x & 3] * 16 + 8) line[x >> 3] |= 0x80 >> (x & 7);  // dark -> black bit
  }
  return static_cast<int>(need);
#endif
}

int CrosspointServices::buttonHintsHeight() {
  if (!hintRenderer_ || gpio.hasTouch() || hintRenderer_->getOrientation() != GfxRenderer::Orientation::Portrait) {
    return 0;
  }
  return UITheme::getInstance().getMetrics().buttonHintsHeight;
}

void CrosspointServices::drawButtonHints(freeink::ui::DrawTarget&, const freeink::ui::Rect&,
                                         const char* const labels[4]) {
  if (!hintRenderer_ || !hintInput_) return;
  // The same remapping every firmware screen uses: the app names actions,
  // the user's settings say which key each is on.
  const auto keys = hintInput_->mapLabels(labels[0], labels[1], labels[2], labels[3]);
  GUI.drawButtonHints(*hintRenderer_, keys.btn1, keys.btn2, keys.btn3, keys.btn4);
}

// The rect comes from the binding, cut to the safe area in the panel
// coordinates taps are read in; an empty one clears the target. A tap is Back
// exactly inside it, same padding convention as crosspoint-reader's
// HeaderBackTapTarget::contains (12px, halved on a very small rect).
int CrosspointServices::backButton(const freeink::ui::Rect& rect) {
  constexpr int kPad = 12;
  const int padX = rect.width > 2 * kPad ? kPad : (rect.width - 1) / 2;
  const int padY = rect.height > 2 * kPad ? kPad : (rect.height - 1) / 2;
  back_.x = static_cast<int16_t>(rect.x + padX);
  back_.y = static_cast<int16_t>(rect.y + padY);
  back_.w = static_cast<int16_t>(rect.width - 2 * padX);
  back_.h = static_cast<int16_t>(rect.height - 2 * padY);
  return 0;
}

#endif  // CROSSPOINT_DESSEN_APPS
