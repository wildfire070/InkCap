#include "HomeActivity.h"

#include <Bitmap.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <ImageToneProfile.h>
#include <LibraryScanPolicy.h>
#include <Memory.h>
#include <MemoryBudget.h>
#include <Serialization.h>
#include <Utf8.h>
#include <Xtc.h>
#include <esp_random.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "../reader/BookReadingStats.h"
#include "../reader/BookStatsActivity.h"
#include "../reader/BookStatsTracking.h"
#include "../reader/EpubReaderUtils.h"
#include "../settings/BookFusionSettingsActivity.h"
#include "Ao3LibraryActivity.h"
#include "Ao3ReceivedReviewActivity.h"
#include "BookActions.h"
#include "BookmarkStore.h"
#include "ClippingStore.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "DeviceCapabilities.h"
#include "FilenameFontSystem.h"
#include "GlobalActions.h"
#include "HapticFeedback.h"
#include "KOReaderCredentialStore.h"
#include "MappedInputManager.h"
#include "OpdsServerStore.h"
#include "RecentBookProgress.h"
#include "RecentBooksStore.h"
#include "SavedItemsHomeActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/DownloadReviewActivity.h"
#include "companion/CompanionRenderer.h"
#include "companion/CompanionState.h"
#include "companion/CompanionTracker.h"
#include "components/TouchRegistry.h"
#include "components/UITheme.h"
#include "components/themes/dashboard/DashboardTheme.h"
#include "components/themes/lyra/LyraCarouselTheme.h"
#include "components/themes/minimal/CalibratedThemeLayout.h"
#include "components/themes/minimal/MinimalTheme.h"
#include "fontIds.h"
#include "util/Ao3ReceiveUtils.h"
#include "util/DownloadReview.h"

namespace {
constexpr uint32_t CAROUSEL_CACHE_MAGIC = 0x43434152;  // "CCAR"
// Cached frames contain only carousel artwork. Bump this whenever its
// rendering changes so stale snapshots are rebuilt after OTA.
constexpr uint16_t CAROUSEL_CACHE_VERSION = 7;
constexpr char LEGACY_CAROUSEL_CACHE_PATH[] = "/.crosspoint/home_carousel_cache.bin";
constexpr char CAROUSEL_CACHE_TMP_PATH[] = "/.crosspoint/home_carousel_cache.tmp";
constexpr uint32_t CAROUSEL_FRAME_MIN_FREE_AFTER_ALLOC = 64U * 1024U;
constexpr uint32_t CAROUSEL_FRAME_MIN_MAX_ALLOC_AFTER_ALLOC = 24U * 1024U;
constexpr unsigned long HOME_BOOK_SWAP_LONG_PRESS_MS = 1000;
constexpr int HOME_BOOK_SWAP_RECENT_COUNT = 2;

enum class HomeMenuAction {
  BrowseFiles,
  ContinueReading,
  Library,
  OpdsBrowser,
  Ao3Library,
  BookFusion,
  Plugins,
  ReadingStats,
  Bookmarks,
  FileTransfer,
  Settings,
  COUNT,  // Sentinel only -- not a real action. Must stay last; sizes HomeMenuEntries
          // below. Add new actions above this line, never after it.
};

struct HomeMenuEntry {
  const char* label;
  UIIcon icon;
  HomeMenuAction action;
};

struct HomeMenuEntries {
  // buildSelectableHomeMenuItems()'s worst case is Continue Reading plus every
  // optional entry appendHomeMenuItems() can add (OPDS, AO3, BookFusion, Reading
  // Stats, Bookmarks/Clippings) plus the entries always present (Browse Files,
  // Recent Books, File Transfer, Settings) -- one of every HomeMenuAction value
  // at once. Sized from HomeMenuAction::COUNT instead of a hand-counted literal
  // so a future action added to the enum grows this automatically -- push()
  // silently drops anything past capacity, so undercounting here doesn't fail
  // loudly, it just quietly removes whichever entry was pushed last.
  static constexpr int kCapacity = static_cast<int>(HomeMenuAction::COUNT);
  std::array<HomeMenuEntry, kCapacity> entries{};
  int count = 0;

  void push(const HomeMenuEntry& entry) {
    if (count >= kCapacity) return;
    entries[count++] = entry;
  }

  int size() const { return count; }

  const HomeMenuEntry& operator[](int index) const { return entries[index]; }
};

void buzzAcceptedHomeTouch(const bool fromTouch) {
  if (fromTouch) haptic_feedback::touch();
}

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

struct CarouselCacheHeader {
  uint32_t magic;
  uint16_t version;
  uint16_t frameCount;
  uint32_t frameBufferSize;
  uint64_t keyHash;
  uint16_t screenWidth;
  uint16_t screenHeight;
  uint16_t centerCoverW;
  uint16_t centerCoverH;
  uint16_t sideCoverW;
  uint16_t sideCoverH;
};

uint64_t fnvHash64(const std::string& s) {
  uint64_t hash = 14695981039346656037ull;
  for (char c : s) {
    hash ^= static_cast<uint8_t>(c);
    hash *= 1099511628211ull;
  }
  return hash;
}

bool hasAnyBookStats(const BookReadingStats& stats) {
  return stats.sessionCount > 0 || stats.totalReadingSeconds > 0 || stats.totalPagesTurned > 0 || stats.isCompleted ||
         stats.startDate.isValid() || stats.finishedDate.isValid();
}

bool hasAnyGlobalStats(const GlobalReadingStats& stats) {
  return stats.totalSessions > 0 || stats.totalReadingSeconds > 0 || stats.totalPagesTurned > 0 ||
         stats.completedBooks > 0 || stats.displayLongestReadingStreak() > 0;
}

bool hasHeapForCarouselFrameCache() {
  return ESP.getFreeHeap() >= CAROUSEL_FRAME_MIN_FREE_AFTER_ALLOC &&
         ESP.getMaxAllocHeap() >= CAROUSEL_FRAME_MIN_MAX_ALLOC_AFTER_ALLOC;
}

std::string getRecentBookCachePath(const RecentBook& book) {
  if (FsHelpers::hasEpubExtension(book.path)) {
    return Epub::resolveCachePathForFilePath(book.path, "/.crosspoint");
  }
  if (FsHelpers::hasXtcExtension(book.path)) {
    return "/.crosspoint/xtc_" + std::to_string(std::hash<std::string>{}(book.path));
  }
  if (FsHelpers::hasTxtExtension(book.path) || FsHelpers::hasMarkdownExtension(book.path)) {
    return "/.crosspoint/txt_" + std::to_string(std::hash<std::string>{}(book.path));
  }
  return "";
}

BookReadingStats visibleRecentBookStats(const RecentBook& book, const BookReadingStats& stats) {
  const std::string cachePath = getRecentBookCachePath(book);
  if (!BookStatsTracking::isEnabled(cachePath)) {
    BookReadingStats paceOnly;
    paceOnly.setAverageForwardPageMillis(stats.averageForwardPageMillis());
    paceOnly.paceSampleCount = stats.paceSampleCount;
    paceOnly.estimatedTimeLeftSeconds = stats.estimatedTimeLeftSeconds;
    return paceOnly;
  }
  return stats;
}

BookReadingStats loadRecentBookStats(const RecentBook& book) {
  if (!FsHelpers::hasEpubExtension(book.path) && !FsHelpers::hasXtcExtension(book.path)) {
    return BookReadingStats{};
  }

  return visibleRecentBookStats(book, BookReadingStats::load(getRecentBookCachePath(book)));
}

float loadRecentBookProgress(const RecentBook& book) {
  return FsHelpers::hasEpubExtension(book.path) ? RecentBookProgress::loadCachedEpubPercent(book)
                                                : RecentBookProgress::loadPercent(book);
}

std::string loadEpubHighlightedChapterTitle(const RecentBook& book) {
  const std::string cachePath = getRecentBookCachePath(book);
  EpubReaderUtils::Progress progress;
  if (!EpubReaderUtils::loadProgressPath(cachePath + "/progress.bin", progress, "HOME")) {
    return {};
  }

  // This metadata owner contains several strings and file handles. Keep it off
  // the small activity stack, and never parse/index a book just to paint Home.
  auto metadata = makeUniqueNoThrow<BookMetadataCache>(cachePath);
  if (!metadata) {
    LOG_ERR("HOME", "Cannot allocate chapter metadata");
    return {};
  }
  if (!metadata->load() || progress.spineIndex >= metadata->getSpineCount()) return {};
  const int tocIndex = metadata->getSpineEntry(progress.spineIndex).tocIndex;
  if (tocIndex < 0 || tocIndex >= metadata->getTocCount()) return {};
  return metadata->getTocEntry(tocIndex).title;
}

void updateRecentBookCover(const RecentBook& book) {
  if (!RECENT_BOOKS.updateBook(book.path, book.title, book.author, book.coverBmpPath, book.coverState)) {
    LOG_ERR("HOME", "failed to update recent book metadata: %s", book.path.c_str());
  }
}

void markCoverMissing(RecentBook& book) {
  book.coverBmpPath.clear();
  book.coverState = RecentBook::CoverState::Missing;
  updateRecentBookCover(book);
}

bool hasThumbnailPlaceholder(const std::string& coverBmpPath) {
  return coverBmpPath.find("[WIDTH]") != std::string::npos || coverBmpPath.find("[HEIGHT]") != std::string::npos;
}

std::string getReusableCoverPath(const RecentBook& book) {
  if (FsHelpers::hasEpubExtension(book.path)) {
    return Epub(book.path, "/.crosspoint").getThumbBmpPath();
  }
  if (FsHelpers::hasXtcExtension(book.path)) {
    return Xtc(book.path, "/.crosspoint").getThumbBmpPath();
  }
  return book.coverBmpPath;
}

bool ensureReusableCoverPath(RecentBook& book) {
  if (book.coverState == RecentBook::CoverState::Missing || hasThumbnailPlaceholder(book.coverBmpPath)) {
    return false;
  }

  const std::string reusablePath = getReusableCoverPath(book);
  if (reusablePath.empty() || reusablePath == book.coverBmpPath) {
    return false;
  }

  book.coverBmpPath = reusablePath;
  updateRecentBookCover(book);
  return true;
}

const char* savedItemsLabel(bool hasBookmarks, bool hasClippings) {
  if (hasBookmarks && hasClippings) return tr(STR_BOOKMARKS_AND_CLIPPINGS);
  if (hasClippings) return tr(STR_CLIPPINGS);
  return tr(STR_BOOKMARKS);
}

void appendHomeMenuItems(HomeMenuEntries& items, bool hasOpdsServers, bool hasAo3Library, bool hasBookFusion,
                         bool hasPlugins, bool hasReadingStats, bool hasBookmarks, bool hasClippings) {
  items.push({tr(STR_BROWSE_FILES), Folder, HomeMenuAction::BrowseFiles});
  items.push({tr(STR_LIBRARY), Library, HomeMenuAction::Library});

  if (hasPlugins) {
    items.push({tr(STR_PLUGINS), UIIcon::Plugins, HomeMenuAction::Plugins});
  }
  if (hasAo3Library) {
    items.push({tr(STR_AO3_LIBRARY), Ao3, HomeMenuAction::Ao3Library});
  }
  if (hasBookFusion) {
    items.push({tr(STR_BF_SYNC), BookFusion, HomeMenuAction::BookFusion});
  }
  if (hasBookmarks || hasClippings) {
    items.push({savedItemsLabel(hasBookmarks, hasClippings), BookmarkIcon, HomeMenuAction::Bookmarks});
  }

  items.push({tr(STR_FILE_TRANSFER), Transfer, HomeMenuAction::FileTransfer});
  items.push({tr(STR_SETTINGS_TITLE), Settings, HomeMenuAction::Settings});
  // Least-used entries: pushed last (after Settings) so they're the first to
  // spill onto page 2 when the menu overflows, rather than displacing
  // more-used items.
  if (hasOpdsServers) {
    items.push({tr(STR_OPDS_BROWSER), Opds, HomeMenuAction::OpdsBrowser});
  }
  if (hasReadingStats) {
    items.push({tr(STR_READING_STATS), Chart, HomeMenuAction::ReadingStats});
  }
}

HomeMenuEntries buildHomeMenuItems(bool hasOpdsServers, bool hasAo3Library, bool hasBookFusion, bool hasPlugins,
                                   bool hasReadingStats, bool hasBookmarks, bool hasClippings) {
  HomeMenuEntries items;
  appendHomeMenuItems(items, hasOpdsServers, hasAo3Library, hasBookFusion, hasPlugins, hasReadingStats, hasBookmarks,
                      hasClippings);
  return items;
}

HomeMenuEntries buildMinimalMenuItems(bool hasOpdsServers, bool hasAo3Library, bool hasBookFusion, bool hasPlugins,
                                      bool hasReadingStats, bool hasBookmarks, bool hasClippings) {
  HomeMenuEntries items;
  if (SETTINGS.isLibraryFileBrowserSwapped()) {
    items.push({tr(STR_BROWSE_FILES), Folder, HomeMenuAction::BrowseFiles});
  } else {
    items.push({tr(STR_LIBRARY), Library, HomeMenuAction::Library});
  }

  if (hasPlugins) {
    items.push({tr(STR_PLUGINS), UIIcon::Plugins, HomeMenuAction::Plugins});
  }
  if (hasAo3Library) {
    items.push({tr(STR_AO3_LIBRARY), Ao3, HomeMenuAction::Ao3Library});
  }
  if (hasBookFusion) {
    items.push({tr(STR_BF_SYNC), BookFusion, HomeMenuAction::BookFusion});
  }
  if (hasBookmarks || hasClippings) {
    items.push({savedItemsLabel(hasBookmarks, hasClippings), BookmarkIcon, HomeMenuAction::Bookmarks});
  }

  items.push({tr(STR_FILE_TRANSFER), Transfer, HomeMenuAction::FileTransfer});
  // Least-used entries: pushed to the end so they're the first to spill onto
  // page 2 when the menu overflows, rather than displacing more-used items.
  if (hasOpdsServers) {
    items.push({tr(STR_OPDS_BROWSER), Opds, HomeMenuAction::OpdsBrowser});
  }
  if (hasReadingStats) {
    items.push({tr(STR_READING_STATS), Chart, HomeMenuAction::ReadingStats});
  }
  return items;
}

HomeMenuEntries buildSelectableHomeMenuItems(bool hasOpdsServers, bool hasAo3Library, bool hasBookFusion,
                                             bool hasPlugins, bool hasReadingStats, bool hasBookmarks,
                                             bool hasClippings, bool includeContinueReading) {
  HomeMenuEntries items;
  if (includeContinueReading) {
    items.push({tr(STR_CONTINUE_READING), Book, HomeMenuAction::ContinueReading});
  }
  appendHomeMenuItems(items, hasOpdsServers, hasAo3Library, hasBookFusion, hasPlugins, hasReadingStats, hasBookmarks,
                      hasClippings);
  return items;
}

HomeMenuAction homeActionForInitialMenuItem(HomeMenuItem item) {
  switch (item) {
    case HomeMenuItem::FILE_BROWSER:
      return HomeMenuAction::BrowseFiles;
    case HomeMenuItem::LIBRARY:
      return HomeMenuAction::Library;
    case HomeMenuItem::PLUGINS:
      return HomeMenuAction::Plugins;
    case HomeMenuItem::FILE_TRANSFER:
      return HomeMenuAction::FileTransfer;
    case HomeMenuItem::SETTINGS_MENU:
      return HomeMenuAction::Settings;
    case HomeMenuItem::NONE:
    default:
      return HomeMenuAction::ContinueReading;
  }
}

int findMenuActionIndex(const HomeMenuEntries& items, HomeMenuAction action) {
  for (int i = 0; i < items.size(); ++i) {
    if (items[i].action == action) {
      return i;
    }
  }
  return -1;
}

bool isMinimalTheme() {
  return static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::MINIMAL;
}

bool isDashboardTheme() {
  return static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::DASHBOARD;
}

bool usesMinimalHomeInteraction() { return isMinimalTheme() || isDashboardTheme(); }

bool showMinimalHomeButtonHints(const MappedInputManager& mappedInput) { return !mappedInput.hasTouch(); }

bool isAnyFrontButtonPressed(const MappedInputManager& mappedInput) {
  return mappedInput.isFrontButtonPressed(HalGPIO::BTN_BACK) ||
         mappedInput.isFrontButtonPressed(HalGPIO::BTN_CONFIRM) ||
         mappedInput.isFrontButtonPressed(HalGPIO::BTN_LEFT) || mappedInput.isFrontButtonPressed(HalGPIO::BTN_RIGHT);
}

int minimalHomeNavCount(const bool hasCurrentBook) { return hasCurrentBook ? 4 : 3; }

std::string exactHomeCoverPath(const RecentBook& book, const Rect& coverRect) {
  if (book.coverBmpPath.empty()) {
    return {};
  }
  if (FsHelpers::hasEpubExtension(book.path)) {
    return Epub(book.path, "/.crosspoint").getAdaptiveThumbBmpPath(coverRect.width, coverRect.height);
  }
  return UITheme::getCoverThumbPath(book.coverBmpPath, coverRect.width, coverRect.height, false);
}

void appendCarouselCoverStateToKey(std::string& key, const RecentBook& book) {
  key += book.path;
  key += '\0';
  key += book.title;
  key += '\0';
  key += book.coverBmpPath;
  key += '\0';

  if (book.coverBmpPath.empty()) {
    key += "0:0";
    key += '\0';
    return;
  }

  const std::string centerPath =
      UITheme::getCoverThumbPath(book.coverBmpPath, LyraCarouselTheme::kCenterThumbW, LyraCarouselTheme::kCenterThumbH);
  const std::string sidePath =
      UITheme::getCoverThumbPath(book.coverBmpPath, LyraCarouselTheme::kSideCoverW, LyraCarouselTheme::kSideCoverH);
  key += Storage.exists(centerPath.c_str()) ? '1' : '0';
  key += ':';
  key += Storage.exists(sidePath.c_str()) ? '1' : '0';
  key += '\0';
}

void buildCarouselCacheKey(const std::vector<RecentBook>& recentBooks, const GfxRenderer& renderer, std::string& key,
                           uint64_t& keyHash) {
  key.clear();
  key.reserve(512);
  key += SETTINGS.filenameFallbackFont;
  key += '\0';
  key += std::to_string(filenameFontSystem.fingerprint());
  key += '\0';
  // Artwork includes Dark Mode's image-polarity correction. Progress, stats,
  // headers and menus are drawn live, so reading cannot invalidate this cache.
  key += SETTINGS.screenInverted ? "dark:1" : "dark:0";
  key += "safe-home:1";
  // Cached cover and title positions depend on the orientation and safe viewport.
  key += "centered-carousel:2";
  key += static_cast<char>(renderer.getOrientation());
  key += SETTINGS.displayStatusBar.asReaderConfig().hasTextItems(halClock.isAvailable()) ? '1' : '0';
  for (const auto edge : renderer.getViewableInsets().edges) key += static_cast<char>(edge);
  // Artwork positions follow the global header's reserved space.
  if (SETTINGS.displayStatusBarTextSize != 0) {
    key += "status-size:";
    key += static_cast<char>('0' + SETTINGS.displayStatusBarTextSize);
  }
  key += '\0';
  for (const auto& book : recentBooks) {
    appendCarouselCoverStateToKey(key, book);
  }
  keyHash = fnvHash64(key);
}

std::string carouselCachePath(int bookIdx) {
  char path[64];
  snprintf(path, sizeof(path), "/.crosspoint/home_carousel_cache_%d.bin", bookIdx);
  return path;
}

void invalidateCarouselDiskCache() {
  for (int i = 0; i < HomeActivity::kMaxCachedBooks; ++i) {
    const std::string path = carouselCachePath(i);
    if (Storage.exists(path.c_str())) Storage.remove(path.c_str());
  }
  if (Storage.exists(LEGACY_CAROUSEL_CACHE_PATH)) Storage.remove(LEGACY_CAROUSEL_CACHE_PATH);
  if (Storage.exists(CAROUSEL_CACHE_TMP_PATH)) Storage.remove(CAROUSEL_CACHE_TMP_PATH);
}

bool isCarouselCacheHeaderValid(const CarouselCacheHeader& header, uint64_t cacheKeyHash, int bookCount,
                                const GfxRenderer& renderer) {
  return header.magic == CAROUSEL_CACHE_MAGIC && header.version == CAROUSEL_CACHE_VERSION &&
         header.keyHash == cacheKeyHash && header.frameCount == bookCount &&
         header.frameBufferSize == renderer.getBufferSize() && header.screenWidth == renderer.getScreenWidth() &&
         header.screenHeight == renderer.getScreenHeight() && header.centerCoverW == LyraCarouselTheme::kCenterThumbW &&
         header.centerCoverH == LyraCarouselTheme::kCenterThumbH &&
         header.sideCoverW == LyraCarouselTheme::kSideCoverW && header.sideCoverH == LyraCarouselTheme::kSideCoverH;
}

bool readCarouselCacheHeader(FsFile& file, CarouselCacheHeader& header) {
  CarouselCacheHeader readHeader{};
  if (!serialization::tryReadPod(file, readHeader)) {
    return false;
  }
  header = readHeader;
  return true;
}

bool hasValidCarouselDiskCache(const std::vector<RecentBook>& recentBooks, const GfxRenderer& renderer, int bookIdx) {
  const int bookCount = static_cast<int>(recentBooks.size());
  if (bookIdx < 0 || bookIdx >= bookCount) return false;

  std::string cacheKey;
  uint64_t cacheKeyHash = 0;
  buildCarouselCacheKey(recentBooks, renderer, cacheKey, cacheKeyHash);

  FsFile cacheFile;
  if (!Storage.openFileForRead("HOME", carouselCachePath(bookIdx), cacheFile)) {
    return false;
  }

  CarouselCacheHeader header{};
  const bool readOk = readCarouselCacheHeader(cacheFile, header);
  cacheFile.close();
  return readOk && isCarouselCacheHeaderValid(header, cacheKeyHash, bookCount, renderer);
}

int getVisibleRecentBookCount(const std::vector<RecentBook>& recentBooks) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  return std::min(static_cast<int>(recentBooks.size()), metrics.homeRecentBooksCount);
}

int getHomeMenuSelectionOffset(const std::vector<RecentBook>& recentBooks) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  return metrics.homeContinueReadingInMenu ? 0 : getVisibleRecentBookCount(recentBooks);
}

}  // namespace

// ---------------------------------------------------------------------------
// Static carousel frame cache — survives HomeActivity re-creation so that
// returning to home (e.g. after settings) doesn't re-read covers from SD.
// Freed explicitly in openHomeBook() before entering the reader.
// ---------------------------------------------------------------------------
namespace {
class CarouselCache {
 public:
  // One frame is 48 KB on current panels. Keep it out of the C3's constrained
  // internal heap whenever PSRAM is available; the owning buffers are static
  // because this cache deliberately survives HomeActivity recreation.
  HeapByteBuffer frameStorage[HomeActivity::kCarouselFrameCount];
  uint8_t* frames[HomeActivity::kCarouselFrameCount] = {};
  int frameBookIdx[HomeActivity::kCarouselFrameCount] = {-1};
  int frameCount = 0;
  int lastCenterIdx = -1;
  std::string key;
  uint64_t keyHash = 0;

  int findFrameSlot(int bookIdx) const {
    for (int i = 0; i < HomeActivity::kCarouselFrameCount; ++i) {
      if (frameBookIdx[i] == bookIdx && frames[i] != nullptr) return i;
    }
    return -1;
  }

  void invalidate() {
    for (int i = 0; i < HomeActivity::kCarouselFrameCount; ++i) {
      frameStorage[i].reset();
      frames[i] = nullptr;
      frameBookIdx[i] = -1;
    }
    frameCount = 0;
    lastCenterIdx = -1;
    key.clear();
    keyHash = 0;
  }
};

CarouselCache gCarouselCache;

// One-shot: set by the boot path, consumed by the first home paint.
bool panelHoldsRetainedFrame = false;
}  // namespace

void HomeActivity::notePanelHoldsRetainedFrame() { panelHoldsRetainedFrame = true; }

static_assert(HomeActivity::kMaxCachedBooks >= LyraCarouselMetrics::values.homeRecentBooksCount,
              "kMaxCachedBooks must cover all carousel slots");

int HomeActivity::getMenuItemCount() const {
  if (coverGridUi) return static_cast<int>(recentBooks.size()) + (4 + hasPlugins);
  const auto& metrics = UITheme::getInstance().getMetrics();
  int count = 4;  // File Browser, Library, File transfer, Settings
  if (!metrics.homeContinueReadingInMenu && !recentBooks.empty()) {
    count += getVisibleRecentBookCount();
  } else if (metrics.homeContinueReadingInMenu && !recentBooks.empty()) {
    count++;  // Continue Reading menu item
  }
  if (hasOpdsServers) {
    count++;
  }
  if (hasAo3Library) {
    count++;
  }
  if (hasBookFusion) {
    count++;
  }
  if (hasPlugins) count++;
  if (hasReadingStats) {
    count++;
  }
  if (hasBookmarks || hasClippings) {
    count++;
  }
  return count;
}

void HomeActivity::loadRecentBooks(int maxBooks) {
  recentBooks.clear();
  const auto& books = RECENT_BOOKS.getBooks();
  recentBooks.reserve(coverGridUi ? maxBooks : std::min(static_cast<int>(books.size()), maxBooks));

  for (const RecentBook& storedBook : books) {
    // Limit to maximum number of recent books
    if (recentBooks.size() >= maxBooks) {
      break;
    }

    if (coverGridUi && library::isRootClippingsExport(storedBook.path)) {
      continue;
    }

    // Keep the first available file as Continue Reading, even when it is an export.
    if (!recentBooks.empty() && (library::isRootGeneratedLibraryFile(storedBook.path) ||
                                 library::isLibraryResourceDirectory(storedBook.path))) {
      continue;
    }
    RecentBook book = storedBook;
    if (RecentBooksStore::isMissing(book)) {
      continue;
    }

    ensureReusableCoverPath(book);
    recentBooks.push_back(book);
  }
}

namespace {
// Home is already visible. Keep it on screen for a single missing cover,
// but give feedback when a batch of new thumbnails needs generating.
struct ThumbnailProgress {
  int count = 0;
  Rect popupRect;

  void advance(GfxRenderer& renderer, int percent) {
    if (++count == 1) return;
    if (count == 2) popupRect = GUI.drawPopup(renderer, tr(STR_LOADING));
    GUI.fillPopupProgress(renderer, popupRect, std::clamp(percent, 0, 100));
  }
};
}  // namespace

bool HomeActivity::loadCoverGridThumbnails() {
  recentsLoading = true;
  ThumbnailProgress progress;
  bool pathsChanged = false;
  for (size_t i = 0; i < recentBooks.size(); ++i) {
    auto& book = recentBooks[i];
    if (book.coverState == RecentBook::CoverState::Missing || !Storage.exists(book.path.c_str())) continue;
    const int width = coverGridUi->thumbWidthFor(i);
    const int height = coverGridUi->thumbHeightFor(i);
    if (book.coverBmpPath.empty()) {
      if (FsHelpers::hasEpubExtension(book.path)) {
        auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
        if (epub) book.coverBmpPath = epub->getThumbBmpPath();
      } else if (FsHelpers::hasXtcExtension(book.path)) {
        auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
        if (xtc) book.coverBmpPath = xtc->getThumbBmpPath();
      }
      pathsChanged = pathsChanged || !book.coverBmpPath.empty();
    }
    const std::string thumbPath =
        coverGridThumbnailPath(UITheme::getCoverThumbPath(book.coverBmpPath, width, height, false));
    if (thumbPath.empty()) continue;
    FsFile thumbFile;
    if (Storage.exists(thumbPath.c_str()) && Storage.openFileForRead("HOME", thumbPath, thumbFile)) {
      Bitmap thumb(thumbFile);
      const bool matches =
          thumb.parseHeaders() == BmpReaderError::Ok && thumb.is1Bit() && thumb.getWidth() == width &&
          thumb.getHeight() == height && thumb.rewindToData() == BmpReaderError::Ok &&
          thumbFile.position() + static_cast<uint64_t>(thumb.getRowBytes()) * height <= thumbFile.size();
      thumbFile.close();
      if (matches) continue;
      // An interrupted write may have a correct header but no usable pixels.
      Storage.remove(thumbPath.c_str());
    }
    progress.advance(renderer, static_cast<int>(100 * i / recentBooks.size()));
    if (FsHelpers::hasEpubExtension(book.path)) {
      auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
      if (!epub) {
        LOG_ERR("HOME", "Cannot allocate EPUB for cover grid thumbnail");
        continue;
      }
      if (!epub->generateCoverGridThumbnail(width, height, &renderer, SETTINGS.getReaderFontId())) {
        LOG_ERR("HOME", "Cannot create cover grid thumbnail: %s", book.path.c_str());
      }
    } else if (FsHelpers::hasXtcExtension(book.path)) {
      auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
      if (!xtc) {
        LOG_ERR("HOME", "Cannot allocate XTC for cover grid thumbnail");
        continue;
      }
      if (xtc->load()) xtc->generateThumbBmp(static_cast<uint16_t>(width), static_cast<uint16_t>(height), true);
    }
  }
  recentsLoaded = true;
  recentsLoading = false;
  // The loading popup or newly resolved artwork must be replaced by a repaint.
  return progress.count > 0 || pathsChanged;
}

void HomeActivity::loadAllBookStats() {
#if LOG_LEVEL >= 2
  const auto start = millis();
#endif
  const int count = std::min(static_cast<int>(recentBooks.size()), kMaxCachedBooks);
  for (int i = 0; i < count; ++i) {
    cachedBookStats[i] = loadRecentBookStats(recentBooks[i]);
    cachedBookProgress[i] = loadRecentBookProgress(recentBooks[i]);
  }
  bookStatsCached = true;
  LOG_DBG("HOME", "carousel: cached stats/progress for %d book(s) in %lums", count, millis() - start);
}

void HomeActivity::loadRecentCovers(int coverHeight) {
  recentsLoading = true;
  ThumbnailProgress thumbnails;
  // ThumbnailProgress::advance() draws directly to the shared renderer
  // outside of render()/RenderLock. An ambient requestUpdate() (e.g.
  // main.cpp's USB-plug or battery-percent poll, which fires regardless of
  // the current activity) can wake the render task to call this activity's
  // own render() concurrently with this scan -- two tasks touching the same
  // GfxRenderer with no synchronization otherwise.
  auto prepareThumbnail = [&](int percent) {
    RenderLock lock(*this);
    // Release the redraw cache even when there is no popup. ZIP inflation
    // can require a contiguous 32 KiB allocation on the first cover.
    if (coverBuffer) {
      freeCoverBuffer();
      coverRendered = false;
    }
    thumbnails.advance(renderer, percent);
  };

  const bool isCarouselTheme =
      static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA_CAROUSEL;
  const bool isMinimal = isMinimalTheme();
  const bool isDashboard = isDashboardTheme();
  const Rect homeCover = isDashboard ? DashboardTheme::getHomeCoverRect(renderer)
                                     : (isMinimal ? MinimalTheme::getHomeCoverRect(renderer) : Rect{});
  const size_t recentBookCount = recentBooks.size();
  // Home only loads kMaxCachedBooks recents; fixed storage avoids an aborting std::vector allocation on low heap.
  std::array<char, kMaxCachedBooks> bookUpdated{};
  const int progressIncrement = 90 / static_cast<int>(std::max<size_t>(1, recentBookCount));

  int progress = 0;
  for (size_t bookIdx = 0; bookIdx < recentBooks.size(); ++bookIdx) {
    RecentBook& book = recentBooks[bookIdx];
    if (!Storage.exists(book.path.c_str())) {
      progress++;
      continue;
    }
    ensureReusableCoverPath(book);
    if (!book.coverBmpPath.empty()) {
      if (isCarouselTheme) {
        // For carousel: generate exact-size thumbnails for the center image rect and side slots.
        // Load the source image once even when both sizes are missing.
        const std::string centerPath = UITheme::getCoverThumbPath(book.coverBmpPath, LyraCarouselTheme::kCenterThumbW,
                                                                  LyraCarouselTheme::kCenterThumbH);
        const std::string sidePath = UITheme::getCoverThumbPath(book.coverBmpPath, LyraCarouselTheme::kSideCoverW,
                                                                LyraCarouselTheme::kSideCoverH);
        const bool centerMissing = !Storage.exists(centerPath.c_str());
        const bool sideMissing = !Storage.exists(sidePath.c_str());

        if (centerMissing || sideMissing) {
          if (FsHelpers::hasEpubExtension(book.path)) {
            Epub epub(book.path, "/.crosspoint");
            prepareThumbnail(10 + progress * progressIncrement);
            if (!epub.load(true, true, Epub::XLocationLoadMode::Skip)) {
              LOG_ERR("HOME", "carousel: failed to load EPUB cache for thumb generation: %s", book.path.c_str());
              coverRendered = false;
              requestUpdate();
              progress++;
              continue;
            }
            const int fontId = SETTINGS.getReaderFontId();
            const bool paired = centerMissing && sideMissing &&
                                epub.tryGenerateJpegThumbPair(
                                    LyraCarouselTheme::kCenterThumbW, LyraCarouselTheme::kCenterThumbH,
                                    LyraCarouselTheme::kSideCoverW, LyraCarouselTheme::kSideCoverH, renderer, fontId);
            bool success = true;
            if (!paired && centerMissing)
              success = epub.generateThumbBmp(LyraCarouselTheme::kCenterThumbW, LyraCarouselTheme::kCenterThumbH,
                                              &renderer, fontId);
            if (!paired && sideMissing)
              success = epub.generateThumbBmp(LyraCarouselTheme::kSideCoverW, LyraCarouselTheme::kSideCoverH, &renderer,
                                              fontId) &&
                        success;
            if (!success) {
              if (!epub.hasCoverImage()) markCoverMissing(book);
            } else if (bookIdx < bookUpdated.size()) {
              bookUpdated[bookIdx] = true;
            }
            coverRendered = false;
            requestUpdate();
          } else if (FsHelpers::hasXtcExtension(book.path)) {
            Xtc xtc(book.path, "/.crosspoint");
            if (xtc.load()) {
              prepareThumbnail(10 + progress * progressIncrement);
              bool success = true;
              if (centerMissing)
                success =
                    xtc.generateThumbBmp(LyraCarouselTheme::kCenterThumbW, LyraCarouselTheme::kCenterThumbH) && success;
              if (sideMissing)
                success =
                    xtc.generateThumbBmp(LyraCarouselTheme::kSideCoverW, LyraCarouselTheme::kSideCoverH) && success;
              if (success) {
                if (bookIdx < bookUpdated.size()) bookUpdated[bookIdx] = true;
              }
              coverRendered = false;
              requestUpdate();
            }
          }
        }
      } else {
        // Non-carousel: generate the active theme's thumbnail size.
        const bool supportsExactHomeThumb =
            FsHelpers::hasEpubExtension(book.path) || FsHelpers::hasXtcExtension(book.path);
        const bool useDashboardThumb = isDashboard && supportsExactHomeThumb;
        const bool useMinimalThumb = isMinimal && supportsExactHomeThumb;
        const bool useExactHomeThumb = useDashboardThumb || useMinimalThumb;
        // Never pass fully clipped bounds to converters: zero dimensions select
        // their default thumbnail size instead of the layout's image size.
        if (useExactHomeThumb && (homeCover.width <= 0 || homeCover.height <= 0)) continue;
        // Lyra/RoundedRaff/Lyra3Covers (the remaining themes) previously forced a fixed
        // 2:3 crop here (getCoverThumbPath/generateThumbBmp), silently cropping any cover
        // whose real aspect ratio differs enough -- confirmed on hardware with an AO3-style
        // info-card cover. Same fallback dimensions as before (coverHeight*2/3 x coverHeight),
        // just routed through the adaptive path/generator Dashboard and Minimal already use,
        // which contains-fits instead of cropping once the source is too far from 2:3.
        // Lyra alone now uses a 3:4 box instead (its own render code -- LyraTheme.cpp --
        // computes this same width when looking the generated file back up by path; the two
        // must match, since the width is baked into the cache filename). RoundedRaff and
        // Lyra3Covers keep 2:3 -- not tested/requested yet.
        // Dashboard/Minimal use homeCover (upstream, 2026-11-10 merge: the theme's own
        // getHomeCoverRect(), its real displayed-size layout -- not a fixed metric constant,
        // which could mismatch under some calibrations) via the shared exactHomeCoverPath().
        const bool useAdaptiveDefaultThumb = !useExactHomeThumb && FsHelpers::hasEpubExtension(book.path);
        const bool isLyra = static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA;
        const int defaultThumbWidth = isLyra
                                          ? static_cast<int>((static_cast<int64_t>(coverHeight) * 3 + 2) / 4)
                                          : static_cast<int>((static_cast<int64_t>(coverHeight) * 2 + 1) / 3);
        std::string coverPath =
            useExactHomeThumb
                ? exactHomeCoverPath(book, homeCover)
                : (useAdaptiveDefaultThumb
                       ? Epub(book.path, "/.crosspoint").getAdaptiveThumbBmpPath(defaultThumbWidth, coverHeight)
                       : UITheme::getCoverThumbPath(book.coverBmpPath, coverHeight));
        // Lyra's own cover art isn't always 3:4 -- some of it is genuinely 2:3, the
        // other common portrait ratio. pickCoverThumbWidth() (below, once the EPUB is
        // loaded) picks whichever a given book's art actually is, so a book already
        // thumbed under the other ratio by an earlier run should be found here too,
        // rather than treated as missing and regenerated under the 3:4 assumption.
        if (isLyra && useAdaptiveDefaultThumb && !Storage.exists(coverPath.c_str())) {
          const int altThumbWidth = static_cast<int>((static_cast<int64_t>(coverHeight) * 2 + 1) / 3);
          const std::string altCoverPath =
              Epub(book.path, "/.crosspoint").getAdaptiveThumbBmpPath(altThumbWidth, coverHeight);
          if (Storage.exists(altCoverPath.c_str())) {
            coverPath = altCoverPath;
          }
        }
        // Dashboard's own frame (homeCover, above) is exactly 2:3; same reasoning as Lyra
        // above -- some covers are genuinely 3:4 instead, so check that alternate
        // width too before deciding the thumbnail needs (re)generating.
        if (useDashboardThumb && !Storage.exists(coverPath.c_str())) {
          const int altThumbWidth = static_cast<int>((static_cast<int64_t>(homeCover.height) * 3 + 2) / 4);
          const std::string altCoverPath =
              Epub(book.path, "/.crosspoint").getAdaptiveThumbBmpPath(altThumbWidth, homeCover.height);
          if (Storage.exists(altCoverPath.c_str())) {
            coverPath = altCoverPath;
          }
        }
        // Minimal's frame (homeCover, above) is sized to 3:4; the alternate here is
        // 2:3, the other way round from Dashboard above.
        if (useMinimalThumb && !Storage.exists(coverPath.c_str())) {
          const int altThumbWidth = static_cast<int>((static_cast<int64_t>(homeCover.height) * 2 + 1) / 3);
          const std::string altCoverPath =
              Epub(book.path, "/.crosspoint").getAdaptiveThumbBmpPath(altThumbWidth, homeCover.height);
          if (Storage.exists(altCoverPath.c_str())) {
            coverPath = altCoverPath;
          }
        }
        if (coverPath.empty() || !Storage.exists(coverPath.c_str())) {
          if (FsHelpers::hasEpubExtension(book.path)) {
            Epub epub(book.path, "/.crosspoint");
            prepareThumbnail(10 + progress * progressIncrement);
            if (!epub.load(true, true, Epub::XLocationLoadMode::Skip)) {
              LOG_ERR("HOME", "failed to load EPUB cache for thumb generation: %s", book.path.c_str());
              coverRendered = false;
              requestUpdate();
              progress++;
              continue;
            }
            // Re-derive Lyra's/Dashboard's/Minimal's width from this book's actual cover
            // art now that the EPUB is loaded -- defaultThumbWidth/homeCover.width above
            // were only ever a same-for-every-book guess used to probe the cache path
            // before paying for a load().
            const int lyraThumbWidth = isLyra ? epub.pickCoverThumbWidth(coverHeight) : defaultThumbWidth;
            const int dashboardThumbWidth =
                useDashboardThumb ? epub.pickCoverThumbWidth(homeCover.height) : homeCover.width;
            const int minimalThumbWidth =
                useMinimalThumb ? epub.pickCoverThumbWidth(homeCover.height) : homeCover.width;
            const bool success =
                useDashboardThumb
                    ? epub.generateAdaptiveThumbBmp(dashboardThumbWidth, homeCover.height, &renderer,
                                                    SETTINGS.getReaderFontId())
                    : (useExactHomeThumb
                           ? epub.generateAdaptiveThumbBmp(minimalThumbWidth, homeCover.height, &renderer,
                                                           SETTINGS.getReaderFontId())
                           : epub.generateAdaptiveThumbBmp(lyraThumbWidth, coverHeight, &renderer,
                                                           SETTINGS.getReaderFontId()));
            if (!success) {
              if (!epub.hasCoverImage()) markCoverMissing(book);
            } else if (bookIdx < bookUpdated.size()) {
              bookUpdated[bookIdx] = true;  // non-carousel path reuses same tracking
            }
            coverRendered = false;
            requestUpdate();
          } else if (FsHelpers::hasXtcExtension(book.path)) {
            Xtc xtc(book.path, "/.crosspoint");
            if (xtc.load()) {
              prepareThumbnail(10 + progress * progressIncrement);
              const bool success = useExactHomeThumb ? xtc.generateThumbBmp(static_cast<uint16_t>(homeCover.width),
                                                                            static_cast<uint16_t>(homeCover.height))
                                                     : xtc.generateThumbBmp(coverHeight);
              if (success) {
                if (bookIdx < bookUpdated.size()) bookUpdated[bookIdx] = true;
              }
              coverRendered = false;
              requestUpdate();
            }
          }
        }
      }
    }
    progress++;
  }

  recentsLoaded = true;
  recentsLoading = false;

  if (isCarouselTheme && std::any_of(bookUpdated.begin(), bookUpdated.end(), [](char updated) { return updated; })) {
    // A changed cover affects the centre and side artwork in every position.
    // Rebuild only the viewed position; other positions remain lazy.
    invalidateCarouselDiskCache();
    freeCarouselFrames();
    gCarouselCache.invalidate();
    preRenderCarouselFrames();
    requestUpdate();
  }
}

void HomeActivity::onEnter() {
  {
    RenderLock lock(*this);
    filenameFontSystem.refreshIfLoaded(renderer);
  }

  Activity::onEnter();

  hasOpdsServers = OPDS_STORE.hasServers();
  hasAo3Library = true;
  hasBookFusion = true;
  hasPlugins = SETTINGS.pluginsEnabled != 0;
  if (UITheme::hasCoverGridHome()) {
    coverGridUi = makeUniqueNoThrow<CoverGridHomeUi>(renderer);
    if (!coverGridUi) LOG_ERR("HOME", "Cannot allocate cover grid UI; using standard Home");
  }
  const bool isCarouselTheme =
      static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA_CAROUSEL;

  // Check if any books have bookmarks (directory scan only, no file parsing)
  hasBookmarks = BookmarkStore::hasAnyBookmarks();
  hasClippings = ClippingStore::hasAnyClippings();

  selectorIndex = 0;
  lastCarouselBookIndex = 0;
  carouselCoverTouchDownIndex = -1;
  carouselCoverTouchDownWasSelected = false;
  carouselMenuTouchDownIndex = -1;
  minimalMenuOpen = false;
  minimalSuppressInitialFrontRelease = usesMinimalHomeInteraction();
  backPressSeen = false;
  downloadReviewChecked_ = false;
  ao3ReviewChecked_ = false;
  minimalMenuIndex = 0;
  minimalHomeNavIndex = -1;
  carouselFramesReady = false;
  carouselWarmupPending = isCarouselTheme;

  // Resolve the calendar day once here rather than per render: the companion's
  // mood has to reflect days elapsed since the last reading session, and this
  // is the only screen that shows it outside one.
  COMPANION.refreshForDisplay();
  // Pick the line once per visit, not per render, so it stays put while the
  // menu cursor moves but is fresh every time you come back. Drawn at random
  // rather than in rotation, and never the same one twice running -- a repeat
  // reads as a bug even when it is chance. Not persisted: an SD write is not
  // worth it for flavour text, and a reshuffle after a reboot is harmless.
  {
    // onEnter() runs unlocked by ActivityManager's own design; drawCompanion()
    // (called from render()) reads companionQuoteIndex -- guard the write the
    // same way the dictionary UI onEnter() paths guard their render()-visible
    // state, against a stale pending render notification from before this
    // activity became current.
    RenderLock lock(*this);
    static uint32_t lastQuote = UINT32_MAX;
    const uint8_t quoteCount = companion::quoteCountFor(CompanionTracker::activeId(), COMPANION.currentMood());
    if (quoteCount > 1) {
      uint32_t pick = lastQuote;
      while (pick == lastQuote) pick = esp_random() % quoteCount;
      lastQuote = pick;
      companionQuoteIndex = pick;
    } else {
      companionQuoteIndex = 0;
    }
  }

  const auto& metrics = UITheme::getInstance().getMetrics();
  const int recentBooksToLoad =
      coverGridUi ? CoverGridHomeUi::MAX_BOOKS
                  : std::min(kMaxCachedBooks, std::max(metrics.homeRecentBooksCount, HOME_BOOK_SWAP_RECENT_COUNT));
  RECENT_BOOKS.ensureLoaded();
  loadRecentBooks(recentBooksToLoad);
  gridHasContinueReading = !recentBooks.empty();

  const auto selectInitialBook = [this, &metrics](const std::string& path) {
    if (path.empty()) {
      return false;
    }

    const auto selected =
        std::find_if(recentBooks.begin(), recentBooks.end(), [&](const RecentBook& book) { return book.path == path; });
    if (selected == recentBooks.end()) return false;
    if (metrics.homeRecentBooksCount == 1 && selected != recentBooks.begin() && !coverGridUi) {
      std::rotate(recentBooks.begin(), selected, recentBooks.end());
      selectorIndex = 0;
    } else {
      selectorIndex = static_cast<int>(selected - recentBooks.begin());
    }
    lastCarouselBookIndex = selectorIndex;
    return true;
  };

  if (!selectInitialBook(initialBookPath)) {
    selectInitialBook(APP_STATE.openEpubPath);
  }

  globalStats = GlobalReadingStats::load();
  showAllDevicesStats = GlobalReadingStats::hasSyncedStats();
  allDevicesGlobalStats = showAllDevicesStats ? GlobalReadingStats::loadAggregated(globalStats) : globalStats;
  if (isCarouselTheme) {
    loadAllBookStats();
  }
  // Dashboard needs the saved chapter on its first frame. Other themes
  // can keep skipping the title lookup on entry.
  updateHighlightedBookContext(isDashboardTheme());

  if (coverGridUi) {
    const int base = static_cast<int>(recentBooks.size());
    switch (initialMenuItem) {
      case HomeMenuItem::FILE_BROWSER:
        selectorIndex = base;
        break;
      case HomeMenuItem::LIBRARY:
        selectorIndex = base + 1;
        break;
      case HomeMenuItem::PLUGINS:
        selectorIndex = base + 2;
        break;
      case HomeMenuItem::FILE_TRANSFER:
        selectorIndex = base + 2 + hasPlugins;
        break;
      case HomeMenuItem::SETTINGS_MENU:
        selectorIndex = base + 3 + hasPlugins;
        break;
      case HomeMenuItem::NONE:
        break;
    }
    coverGridUi->begin(recentBooks, hasPlugins, gridHasContinueReading,
                       gridHasContinueReading ? loadRecentBookProgress(recentBooks.front()) : -1.0f);
  } else if (initialMenuItem != HomeMenuItem::NONE) {
    const bool includeContinueReading = metrics.homeContinueReadingInMenu && !recentBooks.empty();
    const auto menuItems =
        buildSelectableHomeMenuItems(hasOpdsServers, hasAo3Library, hasBookFusion, hasPlugins, hasReadingStats,
                                     hasBookmarks, hasClippings, includeContinueReading);
    const int menuIndex = findMenuActionIndex(menuItems, homeActionForInitialMenuItem(initialMenuItem));
    if (menuIndex >= 0) {
      selectorIndex = getHomeMenuSelectionOffset(recentBooks) + menuIndex;
    }
  }

  if (usesMinimalHomeInteraction() && initialMenuItem == HomeMenuItem::PLUGINS && hasPlugins) {
    minimalMenuOpen = true;
    const auto menuItems = buildMinimalMenuItems(hasOpdsServers, hasAo3Library, hasBookFusion, hasPlugins,
                                                 hasReadingStats, hasBookmarks, hasClippings);
    minimalMenuIndex = findMenuActionIndex(menuItems, HomeMenuAction::Plugins);
  }

  if (isCarouselTheme && hasValidCarouselDiskCache(recentBooks, renderer, getHighlightedBookIndex())) {
    preRenderCarouselFrames();
  }

  requestUpdate();
}

int HomeActivity::getHighlightedBookIndex() const {
  if (recentBooks.empty()) {
    return -1;
  }

  if (coverGridUi) {
    return selectorIndex < static_cast<int>(recentBooks.size()) ? selectorIndex : 0;
  }

  const int visibleBookCount = getVisibleRecentBookCount();
  const int highlightedBookIdx = (selectorIndex < visibleBookCount) ? selectorIndex : lastCarouselBookIndex;
  return std::clamp(highlightedBookIdx, 0, visibleBookCount - 1);
}

int HomeActivity::getVisibleRecentBookCount() const {
  return coverGridUi ? static_cast<int>(recentBooks.size()) : ::getVisibleRecentBookCount(recentBooks);
}

bool HomeActivity::canSwapHomeBook() const {
  return !coverGridUi && UITheme::getInstance().getMetrics().homeRecentBooksCount == 1 && recentBooks.size() > 1;
}

void HomeActivity::showNextRecentBookOnHome() {
  if (!canSwapHomeBook()) {
    return;
  }

  // Called from loop() (swipe/long-press); render() reads recentBooks and
  // the highlighted-book fields updateHighlightedBookContext() sets, under
  // its own lock.
  RenderLock lock(*this);
  heldCoverIndex = -1;
  std::rotate(recentBooks.begin(), recentBooks.begin() + 1, recentBooks.end());
  selectorIndex = 0;
  lastCarouselBookIndex = 0;
  bookStatsCached = false;
  updateHighlightedBookContext();
  invalidateCoverCache();
  requestUpdate();
}

std::string HomeActivity::getCurrentBookPath() const {
  const int idx = getHighlightedBookIndex();
  return idx >= 0 ? recentBooks[idx].path : std::string{};
}

std::string HomeActivity::getCurrentBookTitle() const {
  const int idx = getHighlightedBookIndex();
  return idx >= 0 ? recentBooks[idx].title : std::string{};
}

std::unique_ptr<Activity> HomeActivity::createFrontlightReadingStatsActivity() {
  const std::string path = APP_STATE.openEpubPath;
  const bool validEpub = FsHelpers::hasEpubExtension(path) && Storage.exists(path.c_str());
  std::string title = tr(STR_READING_STATS);
  float progress = -1.0f;
  if (validEpub) {
    const auto recent = std::find_if(recentBooks.begin(), recentBooks.end(),
                                     [&path](const RecentBook& book) { return book.path == path; });
    if (recent != recentBooks.end()) {
      title = recent->title;
      progress = RecentBookProgress::loadCachedEpubPercent(*recent);
    } else {
      const size_t slash = path.find_last_of('/');
      title = slash == std::string::npos ? path : path.substr(slash + 1);
    }
  }
  const std::string cachePath = validEpub ? Epub::cachePathForFilePath(path, "/.crosspoint") : std::string{};
  const bool showBookStats = validEpub && BookStatsTracking::isEnabled(cachePath);
  const BookReadingStats bookStats = showBookStats ? BookReadingStats::load(cachePath) : BookReadingStats{};
  if (!SETTINGS.shouldTrackReadingStats()) return {};
  if (!showBookStats) {
    title = tr(STR_READING_STATS);
    progress = -1.0f;
  }
  const GlobalReadingStats deviceStats = GlobalReadingStats::load();
  auto activity = GlobalReadingStats::hasSyncedStats()
                      ? makeUniqueNoThrow<BookStatsActivity>(
                            renderer, mappedInput, title, showBookStats ? cachePath : std::string{}, bookStats,
                            progress, false, 0, deviceStats, GlobalReadingStats::loadAggregated(deviceStats))
                      : makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, title,
                                                             showBookStats ? cachePath : std::string{}, bookStats,
                                                             progress, false, 0, deviceStats);
  if (activity && showBookStats) activity->setSyncBookPath(path);
  return activity;
}

void HomeActivity::onFrontlightPanelOpened() {
  insetsBeforeFrontlightPanel = renderer.getViewableInsets();
  themeBeforeFrontlightPanel = SETTINGS.uiTheme;
  scaleBeforeFrontlightPanel = SETTINGS.uiScale;
  filenameFontBeforeFrontlightPanel = filenameFontSystem.fingerprint();
  statusSizeBeforeFrontlightPanel = SETTINGS.displayStatusBarTextSize;
  // Save the selection before changed theme metrics can reinterpret its index.
  initialBookPath = getCurrentBookPath();
}

void HomeActivity::onFrontlightPanelClosed() {
  if (themeBeforeFrontlightPanel != SETTINGS.uiTheme || scaleBeforeFrontlightPanel != SETTINGS.uiScale ||
      filenameFontBeforeFrontlightPanel != filenameFontSystem.fingerprint() ||
      statusSizeBeforeFrontlightPanel != SETTINGS.displayStatusBarTextSize ||
      insetsBeforeFrontlightPanel != renderer.getViewableInsets()) {
    // Drawer Settings keeps Home alive. Recreate its theme-specific controls,
    // cover snapshots and thumbnail loading state through the normal lifecycle.
    // ActivityManager owns the replacement; its heavy caches allocate onEnter,
    // after the outgoing Home has released its buffers in onExit.
    auto home = makeUniqueNoThrow<HomeActivity>(renderer, mappedInput, HomeMenuItem::NONE, HalDisplay::FAST_REFRESH,
                                                initialBookPath);
    if (home) {
      activityManager.replaceActivity(std::move(home));
      return;
    }
    LOG_ERR("HOME", "Cannot rebuild Home after layout change");
  }
  globalStats = GlobalReadingStats::load();
  showAllDevicesStats = GlobalReadingStats::hasSyncedStats();
  allDevicesGlobalStats = showAllDevicesStats ? GlobalReadingStats::loadAggregated(globalStats) : globalStats;
  bookStatsCached = false;
  updateHighlightedBookContext();
  requestUpdate();
}

bool HomeActivity::handleFrontlightPanelResult(const FrontlightPanelResult& result) {
  if (result.bookPath.empty() || result.action == FrontlightPanelAction::None) return false;
  if (result.action != FrontlightPanelAction::SyncProgress &&
      result.action != FrontlightPanelAction::NearbyPositionSync &&
      result.action != FrontlightPanelAction::SendNearbyBook) {
    return false;
  }

  PendingOverlayResume resume;
  resume.origin = PendingOverlayOrigin::Home;
  resume.overlay = PendingOverlayType::FrontlightDrawer;
  resume.selectedIndex = result.state.selectedAction;
  resume.bookPath = result.bookPath;
  resume.returnHomeAfterReaderFlow = result.action == FrontlightPanelAction::NearbyPositionSync;
  if (result.action == FrontlightPanelAction::SyncProgress) {
    if (KOREADER_STORE.hasCredentials()) APP_STATE.setPendingOverlayResume(resume);
    return startGlobalSyncProgress();
  }
  if (result.action == FrontlightPanelAction::NearbyPositionSync) {
    activityManager.goToReaderAndRunMenuAction(result.bookPath,
                                               static_cast<uint8_t>(EpubReaderMenuAction::NEARBY_POSITION_SYNC));
    APP_STATE.setPendingOverlayResume(std::move(resume));
    return true;
  }
  if (!activityManager.goToNearbyBookSend(result.bookPath, false)) return false;
  APP_STATE.setPendingOverlayResume(std::move(resume));
  return true;
}

void HomeActivity::updateHighlightedBookContext(const bool allowChapterTitleRead) {
  currentBookStats = BookReadingStats{};
  currentBookProgressPercent = -1.0f;
  currentBookChapterTitle.clear();

  const int idx = getHighlightedBookIndex();
  const bool useCachedStats = idx >= 0 && bookStatsCached && idx < kMaxCachedBooks;
  if (idx >= 0) {
    const RecentBook& book = recentBooks[idx];
    const bool isEpub = FsHelpers::hasEpubExtension(book.path);
    const bool loadChapterTitle = isDashboardTheme();
    if (useCachedStats) {
      currentBookStats = visibleRecentBookStats(book, cachedBookStats[idx]);
      currentBookProgressPercent = cachedBookProgress[idx];
      if (allowChapterTitleRead && loadChapterTitle && isEpub) {
        currentBookChapterTitle = loadEpubHighlightedChapterTitle(book);
      }
    } else {
      currentBookStats = loadRecentBookStats(book);
      currentBookProgressPercent = loadRecentBookProgress(book);
      if (isEpub && allowChapterTitleRead && loadChapterTitle) {
        currentBookChapterTitle = loadEpubHighlightedChapterTitle(book);
      }
    }
  }

  hasReadingStats =
      SETTINGS.shouldTrackReadingStats() && (hasAnyBookStats(currentBookStats) || hasAnyGlobalStats(globalStats) ||
                                             (showAllDevicesStats && hasAnyGlobalStats(allDevicesGlobalStats)));
}

void HomeActivity::onExit() {
  Activity::onExit();

  // Consume the milestone once the user has actually been on the screen that
  // shows it. Clearing at render time instead would lose it to the very first
  // repaint, before it had been read.
  if (SETTINGS.companionEnabled && COMPANION_STATE.milestonePending) {
    COMPANION_STATE.milestonePending = false;
    COMPANION_STATE.saveToFile();
  }

  coverGridUi.reset();
  carouselMenuTouchDownIndex = -1;

  // Free the stored cover buffer if any
  freeCoverBuffer();
  gCarouselCache.invalidate();
  freeCarouselFrames();
  carouselWarmupPending = false;
}

bool HomeActivity::storeCoverBuffer() {
  // render() must have already set the cover rect; without it we'd be back to
  // cloning the whole framebuffer.
  if (coverRectW <= 0 || coverRectH <= 0) return false;
  freeCoverBuffer();
  const size_t needed = renderer.getRegionByteSize(coverRectX, coverRectY, coverRectW, coverRectH);
  if (needed == 0) return false;
  if (ESP.getFreeHeap() < needed || ESP.getMaxAllocHeap() < needed) {
    LOG_DBG("HOME", "Skipping cover buffer cache (%zu bytes, free=%u, maxAlloc=%u)", needed, ESP.getFreeHeap(),
            ESP.getMaxAllocHeap());
    return false;
  }
  coverBuffer = static_cast<uint8_t*>(malloc(needed));
  if (!coverBuffer) {
    LOG_ERR("HOME", "OOM: cover buffer (%u bytes)", (unsigned)needed);
    return false;
  }
  coverBufferSize = needed;
  if (!renderer.copyRegionToBuffer(coverRectX, coverRectY, coverRectW, coverRectH, coverBuffer, coverBufferSize)) {
    free(coverBuffer);
    coverBuffer = nullptr;
    coverBufferSize = 0;
    return false;
  }
  coverBufferInverted = SETTINGS.screenInverted != 0;
  return true;
}

void HomeActivity::drawCompanion(const Rect region) const {
  if (!SETTINGS.companionEnabled || !SETTINGS.companionOnHome) return;
  if (region.width <= 0 || region.height <= 0) return;

  const int stripTop = region.y;
  const int stripBottom = region.y + region.height;
  const int pageWidth = region.x + region.width;
  const int leftEdge = region.x;

  constexpr int SIDE_MARGIN = 10;
  constexpr int GAP = 4;          // between the tail tip and the character
  constexpr int BUBBLE_PAD = 10;  // inside the bubble, clear of the rounded corners
  constexpr int TAIL_LENGTH = 12;
  constexpr int MIN_BUBBLE_W = 90;
  constexpr int LABEL_GAP = 2;            // between the character's feet and its status label
  constexpr int SUBLABEL_GAP = 0;         // between the mood label and the streak/progress line
  constexpr int DESCENDER_ALLOWANCE = 3;  // getTextHeight() omits descenders
  constexpr int BOTTOM_MARGIN = 2;        // keeps the last line clear of the button hints
  // Walk cycle. Advanced by redraws rather than a timer: a timer would keep the
  // panel refreshing, block the low-power idle, and accumulate e-ink ghosting.
  // Driving it from input means the character only moves when the screen was
  // going to be repainted anyway, so the motion is free.
  constexpr int WALK_STEPS = 6;
  // Kept to roughly the tail's reach: the bubble has to sit clear of the
  // character's furthest step, so every pixel of pacing pushes the bubble right.
  constexpr int WALK_TRAVEL = 14;
  constexpr int BOB_HEIGHT = 3;
  constexpr int MAX_SCALE = 4;

  const int available = stripBottom - stripTop - BOTTOM_MARGIN;

  // getTextHeight() reports the ascender only, but drawText() takes y as the
  // top and descenders hang below it. Without this allowance the bottom line
  // overruns into the button hints.
  // Same font as the dialogue bubble (SMALL_FONT_ID) so the mood label and
  // status line don't read as a different size than the text right below.
  const int labelH = renderer.getTextHeight(SMALL_FONT_ID) + DESCENDER_ALLOWANCE;
  const int subH = renderer.getTextHeight(SMALL_FONT_ID) + DESCENDER_ALLOWANCE;

  // The mood label, and under it the line answering "why?" and "what next?".
  // A reachable target beats a tally, so progress toward Thriving wins when
  // there is progress to report.
  const auto id = CompanionTracker::activeId();
  const auto mood = COMPANION.currentMood();
  const char* label = companion::moodLabel(mood);
  char sub[40] = "";
  const uint16_t minutes = COMPANION.minutesToday();
  const companion::MoodThresholds thresholds;
  if (minutes >= thresholds.contentMinutes && minutes < thresholds.thrivingMinutes) {
    snprintf(sub, sizeof(sub), tr(STR_COMPANION_TO_THRIVING_FORMAT), thresholds.thrivingMinutes - minutes);
  } else if (COMPANION.hasValidClock() && COMPANION_STATE.ledger.streakDays > 0) {
    snprintf(sub, sizeof(sub), tr(STR_COMPANION_STREAK_FORMAT), COMPANION_STATE.ledger.streakDays);
  }

  // A beaten personal best takes over the bubble once, then reverts to the
  // normal mood lines. The flag is cleared by the caller after the render so a
  // repaint mid-visit does not swallow it before it has been seen.
  const char* quote = COMPANION_STATE.milestonePending ? companion::milestoneQuoteFor(id, companionQuoteIndex)
                                                       : companion::quoteFor(id, mood, companionQuoteIndex);

  // Side by side only works if the widest character this could pick still leaves
  // a bubble wide enough to wrap. A column beside the menu does not, so it
  // stacks the bubble above the character instead. Tested against the largest
  // scale rather than the chosen one because the scale is picked on height, and
  // a tall narrow region would otherwise choose a character that squeezes the
  // bubble out entirely.
  constexpr int SIDE_BY_SIDE_MIN_W =
      SIDE_MARGIN * 2 + WALK_TRAVEL + companion::poseWidth(MAX_SCALE) + GAP + TAIL_LENGTH + MIN_BUBBLE_W;
  if (region.width < SIDE_BY_SIDE_MIN_W) {
    drawCompanionColumn(region, label, sub, quote);
    return;
  }

  // Themes leave very different amounts of room under their menus: Lyra spares
  // ~148px, Lyra Extended 90, Classic 78. Stacking the status under the
  // character only works in the first case. Below the height that fits a
  // scale-3 character over both status lines, the stack starves everything at
  // once -- a 30px character beside a bubble too short to hold a single line --
  // so the layout turns on its side instead: the status moves into a column at
  // the right edge and the character and bubble each take the full strip height.
  const int roomyNeeded = companion::poseHeight(3) + BOB_HEIGHT + LABEL_GAP + labelH + SUBLABEL_GAP + subH;
  if (available < roomyNeeded) {
    drawCompanionCompact(stripTop, available, leftEdge, pageWidth, label, sub, quote);
    return;
  }

  // Whole-pixel scales only: fractional scaling would smear the baked dither.
  const int labelBlock = LABEL_GAP + labelH + SUBLABEL_GAP + subH;
  int scale = MAX_SCALE;
  while (scale > 1 && companion::poseHeight(scale) + BOB_HEIGHT + labelBlock > available) scale--;

  const int spriteW = companion::poseWidth(scale);
  const int spriteH = companion::poseHeight(scale);

  // Character and labels are centred as one block, so the status sits directly
  // under the feet instead of drifting to the bottom of the strip.
  const int blockH = spriteH + BOB_HEIGHT + labelBlock;
  const int blockTop = stripTop + std::max(0, (available - blockH) / 2);
  const int artHeight = spriteH + BOB_HEIGHT;

  // Ping-pong across WALK_TRAVEL, facing the direction of travel.
  const uint32_t phase = companionFrame % (WALK_STEPS * 2);
  const bool walkingBack = phase >= WALK_STEPS;
  const uint32_t step = walkingBack ? (WALK_STEPS * 2 - 1 - phase) : phase;
  const int walkX = static_cast<int>(step) * WALK_TRAVEL / (WALK_STEPS - 1);
  const int bob = (companionFrame % 2) ? BOB_HEIGHT : 0;

  const int spriteX = leftEdge + SIDE_MARGIN + walkX;
  const int spriteY = blockTop + bob;

  // A neglected companion is curled up or powered down: pacing about would
  // undercut the pose, so it stays put and only the quote rotates.
  const bool restless = mood != companion::Mood::Neglected;
  const int drawY = restless ? spriteY : spriteY - bob;
  companion::drawPose(renderer, id, mood, restless ? spriteX : leftEdge + SIDE_MARGIN, drawY, scale,
                      restless && walkingBack);

  // Status lines sit centred under the character's whole pacing range, not
  // under the sprite itself, so they stay put while the character moves.
  const int lane = WALK_TRAVEL + spriteW;
  {
    const int labelW = renderer.getTextWidth(SMALL_FONT_ID, label, EpdFontFamily::BOLD);
    const int subW = sub[0] != '\0' ? renderer.getTextWidth(SMALL_FONT_ID, sub) : 0;

    // Both lines share one centre so they read as a block. That centre starts
    // under the character but is pushed right far enough that the widest line
    // still clears the screen edge -- "27 min to Thriving" is wider than the
    // character it sits under, so centring on the sprite alone runs it off.
    const int widest = std::max(labelW, subW);
    int centreX = leftEdge + SIDE_MARGIN + lane / 2;
    centreX = std::max(centreX, leftEdge + SIDE_MARGIN + widest / 2);
    centreX = std::min(centreX, pageWidth - SIDE_MARGIN - widest / 2);

    const int labelY = blockTop + artHeight + LABEL_GAP;
    renderer.drawText(SMALL_FONT_ID, centreX - labelW / 2, labelY, label, true, EpdFontFamily::BOLD);
    if (subW > 0) {
      renderer.drawText(SMALL_FONT_ID, centreX - subW / 2, labelY + labelH + SUBLABEL_GAP, sub);
    }
  }

  if (!quote) return;

  // Bubble body starts past the character's furthest step plus the tail, so the
  // two can never collide mid-stride.
  const int bubbleX = leftEdge + SIDE_MARGIN + WALK_TRAVEL + spriteW + GAP + TAIL_LENGTH;
  const int bubbleW = pageWidth - bubbleX - SIDE_MARGIN;
  if (bubbleW < MIN_BUBBLE_W) return;  // narrow screen: character only

  // Small font, not UI_10: the quote pool runs up to ~50 characters and the
  // narrower glyphs are what keep a long line to three rows instead of
  // needing a fourth that drawCenteredWrappedText would silently ellipsis
  // away. Measured here (rather than left to drawCenteredWrappedText) so the
  // bubble can be sized to the lines the quote actually needs.
  const int quoteLineH = renderer.getLineHeight(SMALL_FONT_ID);
  const int textW = bubbleW - BUBBLE_PAD * 2;
  std::vector<std::string> lines;
  if (renderer.getTextWidth(SMALL_FONT_ID, quote) <= textW) {
    lines.emplace_back(quote);
  } else {
    lines = renderer.wrappedText(SMALL_FONT_ID, quote, textW, 3);
  }
  if (lines.empty()) return;

  // Anchored to the character's band, not to the bobbing sprite, so the text
  // stays still while the character moves under it. Sized to the measured
  // lines rather than a flat spriteH guess, so it never clips what it drew.
  const int bubbleH = std::min(artHeight, static_cast<int>(lines.size()) * quoteLineH + BUBBLE_PAD * 2);
  const int bubbleY = blockTop + (artHeight - bubbleH) / 2;

  companion::drawSpeechBubble(renderer, bubbleX, bubbleY, bubbleW, bubbleH, TAIL_LENGTH);

  const Rect textBounds{bubbleX + BUBBLE_PAD, bubbleY, textW, bubbleH};
  int textY = bubbleY + BUBBLE_PAD;
  for (const auto& line : lines) {
    UITheme::drawCenteredText(renderer, textBounds, SMALL_FONT_ID, textY, line.c_str());
    textY += quoteLineH;
  }
}

void HomeActivity::drawCompanionCompact(const int stripTop, const int available, const int leftEdge,
                                        const int pageWidth, const char* label, const char* sub,
                                        const char* quote) const {
  constexpr int SIDE_MARGIN = 10;
  constexpr int GAP = 4;
  constexpr int TAIL_LENGTH = 12;
  constexpr int PAD = 6;             // bubble inner padding, tighter than the roomy layout's 10
  constexpr int COL_GAP = 8;         // between the bubble and the status column
  constexpr int MIN_BUBBLE_W = 200;  // below this the quote wraps to nonsense, so the column goes instead
  constexpr int STRIP_INSET = 4;     // keeps the bubble off the menu row above and the hints below
  constexpr int SUBLABEL_GAP = 0;
  constexpr int DESCENDER_ALLOWANCE = 3;
  constexpr int WALK_STEPS = 6;
  constexpr int WALK_TRAVEL = 14;
  constexpr int BOB_HEIGHT = 3;
  constexpr int MAX_SCALE = 4;

  // Nothing is stacked here, so the character is free to take the whole strip.
  int scale = 0;
  for (int candidate = MAX_SCALE; candidate >= 1; candidate--) {
    if (companion::poseHeight(candidate) + BOB_HEIGHT <= available) {
      scale = candidate;
      break;
    }
  }
  if (scale == 0) return;  // theme leaves no usable room

  const int spriteW = companion::poseWidth(scale);
  const int spriteH = companion::poseHeight(scale);
  const int spriteTop = stripTop + (available - spriteH - BOB_HEIGHT) / 2;

  const uint32_t phase = companionFrame % (WALK_STEPS * 2);
  const bool walkingBack = phase >= WALK_STEPS;
  const uint32_t step = walkingBack ? (WALK_STEPS * 2 - 1 - phase) : phase;
  const int walkX = static_cast<int>(step) * WALK_TRAVEL / (WALK_STEPS - 1);
  const int bob = (companionFrame % 2) ? BOB_HEIGHT : 0;

  const auto id = CompanionTracker::activeId();
  const auto mood = COMPANION.currentMood();
  const bool restless = mood != companion::Mood::Neglected;
  companion::drawPose(renderer, id, mood, leftEdge + SIDE_MARGIN + (restless ? walkX : 0),
                      restless ? spriteTop + bob : spriteTop, scale, restless && walkingBack);

  if (!quote) return;

  // The bubble never spans the whole strip: sitting flush under the last menu
  // row reads as a collision even when the arithmetic is right.
  const int usableH = available - STRIP_INSET * 2;
  const int bigLineH = renderer.getLineHeight(UI_10_FONT_ID);

  // On the shortest strips a UI_10 bubble holds one line, which truncates the
  // longer quotes, and a full-size mood label towers over a scale-1 character.
  // Both drop to the small font together, so the text stays subordinate to the
  // companion and every quote survives intact.
  const bool tight = usableH < bigLineH * 2 + PAD * 2;
  const int quoteFont = tight ? SMALL_FONT_ID : UI_10_FONT_ID;
  const int labelFont = tight ? SMALL_FONT_ID : UI_10_FONT_ID;

  const int labelH = renderer.getTextHeight(labelFont) + DESCENDER_ALLOWANCE;
  // Deliberately labelFont, not always SMALL_FONT_ID: on a tight strip the
  // label itself has already dropped to SMALL_FONT_ID above, so this keeps
  // matching it rather than shrinking further -- there isn't room to spare
  // for a font a size smaller than the label it sits under.
  const int subH = renderer.getTextHeight(labelFont) + DESCENDER_ALLOWANCE;
  const int labelW = renderer.getTextWidth(labelFont, label, EpdFontFamily::BOLD);
  const int subW = sub[0] != '\0' ? renderer.getTextWidth(labelFont, sub) : 0;

  const int bubbleX = leftEdge + SIDE_MARGIN + WALK_TRAVEL + spriteW + GAP + TAIL_LENGTH;
  int bubbleRight = pageWidth - SIDE_MARGIN;

  // Status column at the right edge, dropped whole rather than clipped: it only
  // earns its width if the bubble still has room to wrap sensibly.
  const int statusRows = (available >= labelH + SUBLABEL_GAP + subH && subW > 0) ? 2 : (available >= labelH ? 1 : 0);
  const int statusW = statusRows >= 2 ? std::max(labelW, subW) : labelW;
  const bool showStatus = statusRows > 0 && bubbleRight - statusW - COL_GAP - bubbleX >= MIN_BUBBLE_W;
  if (showStatus) bubbleRight -= statusW + COL_GAP;

  const int bubbleW = bubbleRight - bubbleX;
  if (bubbleW < MIN_BUBBLE_W) return;  // narrow screen: character only

  // Wrapped here rather than inside drawCenteredWrappedText so the bubble can be
  // sized to the lines the quote actually needs. Stretching it to the full strip
  // instead just crowds the menu row above.
  const int lineH = renderer.getLineHeight(quoteFont);
  const int textW = bubbleW - PAD * 2;
  const int maxLines = std::max(1, std::min(3, (usableH - PAD * 2) / lineH));
  std::vector<std::string> lines;
  if (renderer.getTextWidth(quoteFont, quote) <= textW) {
    lines.emplace_back(quote);
  } else {
    lines = renderer.wrappedText(quoteFont, quote, textW, maxLines);
  }
  if (lines.empty()) return;

  const int bubbleH = static_cast<int>(lines.size()) * lineH + PAD * 2;
  const int bubbleY = stripTop + (available - bubbleH) / 2;
  companion::drawSpeechBubble(renderer, bubbleX, bubbleY, bubbleW, bubbleH, TAIL_LENGTH);

  const Rect textBounds{bubbleX + PAD, bubbleY, textW, bubbleH};
  int textY = bubbleY + PAD;
  for (const auto& line : lines) {
    UITheme::drawCenteredText(renderer, textBounds, quoteFont, textY, line.c_str());
    textY += lineH;
  }

  if (!showStatus) return;

  const int statusH = statusRows >= 2 ? labelH + SUBLABEL_GAP + subH : labelH;
  const int statusX = pageWidth - SIDE_MARGIN - statusW;
  const int statusTop = stripTop + (available - statusH) / 2;
  renderer.drawText(labelFont, statusX + (statusW - labelW) / 2, statusTop, label, true, EpdFontFamily::BOLD);
  if (statusRows >= 2) {
    renderer.drawText(labelFont, statusX + (statusW - subW) / 2, statusTop + labelH + SUBLABEL_GAP, sub);
  }
}

bool HomeActivity::restoreCoverBuffer() {
  if (!coverBuffer || coverRectW <= 0 || coverRectH <= 0) return false;
  return renderer.copyBufferToRegion(coverRectX, coverRectY, coverRectW, coverRectH, coverBuffer, coverBufferSize);
}

void HomeActivity::freeCoverBuffer() {
  // Called from both loop() (many call sites) and render() (via
  // invalidateCoverCache()/storeCoverBuffer()); render() concurrently reads
  // coverBuffer in restoreCoverBuffer() under its own RenderLock, so this
  // needs the same lock -- RenderLock's underlying mutex is recursive, so
  // re-entering it from render()'s own call sites is safe.
  RenderLock lock(*this);
  if (coverBuffer) {
    free(coverBuffer);
    coverBuffer = nullptr;
  }
  coverBufferSize = 0;
  coverBufferStored = false;
}

void HomeActivity::invalidateCoverCache() {
  coverRendered = false;
  freeCoverBuffer();
}

void HomeActivity::invalidatePolarityMismatchedCaches() {
  const bool darkModeEnabled = SETTINGS.screenInverted != 0;
  if (coverBufferStored && coverBufferInverted != darkModeEnabled) {
    invalidateCoverCache();
  }
  if (carouselFramesReady && carouselFramesInverted != darkModeEnabled) {
    freeCarouselFrames();
    gCarouselCache.invalidate();
    carouselWarmupPending = true;
  }
}

void HomeActivity::freeCarouselFrames() {
  // Instance pointers are aliases into the static cache — do not free here.
  for (int i = 0; i < kCarouselFrameCount; ++i) carouselFrames[i] = nullptr;
  carouselFramesReady = false;
}

bool HomeActivity::allocateCarouselFrameSlots(int targetFrameCount) {
  const size_t bufferSize = renderer.getBufferSize();
  const bool usePsram = psramHeapAvailable();
  int frameCount = 0;
  for (int attemptFrameCount = targetFrameCount; attemptFrameCount >= 1; --attemptFrameCount) {
    bool allocFailed = false;
    for (int i = 0; i < attemptFrameCount; ++i) {
      // This is a full framebuffer-sized cache, too large for stack/static
      // storage. PSRAM keeps the X4 Pro reader-exit path from fragmenting its
      // internal heap; C3 continues to use the guarded default heap path.
      auto frame = usePsram ? makePsramByteBufferNoThrow(bufferSize) : makeHeapByteBufferNoThrow(bufferSize);
      if (!frame) {
        LOG_ERR("HOME", "preRenderCarouselFrames: malloc failed for frame %d while allocating %d frame(s)", i,
                attemptFrameCount);
        allocFailed = true;
        break;
      }
      if (!usePsram && !hasHeapForCarouselFrameCache()) {
        LOG_INF("HOME", "carousel: low heap after frame cache alloc (%u free, %u maxAlloc); skipping cache",
                ESP.getFreeHeap(), ESP.getMaxAllocHeap());
        allocFailed = true;
        break;
      }
      gCarouselCache.frameStorage[i] = std::move(frame);
      gCarouselCache.frames[i] = gCarouselCache.frameStorage[i].get();
      gCarouselCache.frameBookIdx[i] = -1;
    }

    if (!allocFailed) {
      frameCount = attemptFrameCount;
      break;
    }

    for (int i = 0; i < attemptFrameCount; ++i) {
      gCarouselCache.frameStorage[i].reset();
      gCarouselCache.frames[i] = nullptr;
      gCarouselCache.frameBookIdx[i] = -1;
    }
  }

  if (frameCount == 0) {
    gCarouselCache.invalidate();
    return false;
  }

  gCarouselCache.frameCount = frameCount;
  LOG_INF("HOME", "carousel: frame cache capacity %d/%d (%s)", frameCount, targetFrameCount,
          usePsram ? "PSRAM" : "internal heap");
  return true;
}

void HomeActivity::renderCarouselFrameToCurrentBuffer(int bookIdx) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int homeTop = metrics.homeTopPadding + UITheme::getHeaderRect(renderer, 0).y - metrics.topPadding;
  // Frame snapshots are independent of the live Home cover state in the members.
  bool frameCoverRendered = false, frameCoverStored = false, frameBufferRestored = false;
  LyraCarouselTheme::setPreRenderIndex(bookIdx);
  renderer.clearScreen();
  // Snapshot the expensive artwork only. Fresh progress/stats and controls are
  // added after restoring it, without rereading or repainting the covers.
  GUI.drawRecentBookCover(renderer, Rect{safe.x, homeTop, safe.width, metrics.homeCoverTileHeight}, recentBooks,
                          static_cast<int>(recentBooks.size()), frameCoverRendered, frameCoverStored,
                          frameBufferRestored, []() { return true; });
}

bool HomeActivity::saveCarouselFrameToDisk(uint64_t cacheKeyHash, int bookCount, int bookIdx, int slotIdx) {
  if (slotIdx < 0 || slotIdx >= kCarouselFrameCount || !carouselFrames[slotIdx] || bookIdx < 0 ||
      bookIdx >= bookCount) {
    return false;
  }
  const std::string cachePath = carouselCachePath(bookIdx);

  Storage.mkdir("/.crosspoint");
  if (Storage.exists(CAROUSEL_CACHE_TMP_PATH)) {
    Storage.remove(CAROUSEL_CACHE_TMP_PATH);
  }

  FsFile file;
  if (!Storage.openFileForWrite("HOME", CAROUSEL_CACHE_TMP_PATH, file)) {
    return false;
  }

  const CarouselCacheHeader header = {
      CAROUSEL_CACHE_MAGIC,
      CAROUSEL_CACHE_VERSION,
      static_cast<uint16_t>(bookCount),
      static_cast<uint32_t>(renderer.getBufferSize()),
      cacheKeyHash,
      static_cast<uint16_t>(renderer.getScreenWidth()),
      static_cast<uint16_t>(renderer.getScreenHeight()),
      static_cast<uint16_t>(LyraCarouselTheme::kCenterThumbW),
      static_cast<uint16_t>(LyraCarouselTheme::kCenterThumbH),
      static_cast<uint16_t>(LyraCarouselTheme::kSideCoverW),
      static_cast<uint16_t>(LyraCarouselTheme::kSideCoverH),
  };
  if (!serialization::tryWritePod(file, header)) {
    file.close();
    Storage.remove(CAROUSEL_CACHE_TMP_PATH);
    LOG_ERR("HOME", "carousel: failed to write SD cache header");
    return false;
  }

#if LOG_LEVEL >= 2
  const auto start = millis();
#endif
  // Save only the viewed position. Other positions are prepared when selected,
  // so entering Home never renders or writes the entire carousel in advance.
  const bool writeFailed = file.write(carouselFrames[slotIdx], renderer.getBufferSize()) != renderer.getBufferSize();

  const bool syncOk = file.sync();
  file.close();

  if (writeFailed || !syncOk) {
    Storage.remove(CAROUSEL_CACHE_TMP_PATH);
    LOG_ERR("HOME", "carousel: failed to write SD cache snapshot");
    return false;
  }

  if (Storage.exists(cachePath.c_str())) {
    Storage.remove(cachePath.c_str());
  }
  if (!Storage.rename(CAROUSEL_CACHE_TMP_PATH, cachePath.c_str())) {
    Storage.remove(CAROUSEL_CACHE_TMP_PATH);
    LOG_ERR("HOME", "carousel: failed to promote SD cache snapshot");
    return false;
  }

  if (Storage.exists(LEGACY_CAROUSEL_CACHE_PATH)) Storage.remove(LEGACY_CAROUSEL_CACHE_PATH);
  LOG_DBG("HOME", "carousel: saved SD artwork for book %d in %lums", bookIdx, millis() - start);
  return true;
}

bool HomeActivity::loadCarouselFrameFromDisk(uint64_t cacheKeyHash, int bookCount, int bookIdx, int slotIdx) {
  if (slotIdx < 0 || slotIdx >= kCarouselFrameCount || !gCarouselCache.frames[slotIdx] || bookIdx < 0 ||
      bookIdx >= bookCount) {
    return false;
  }

  FsFile file;
  if (!Storage.openFileForRead("HOME", carouselCachePath(bookIdx), file)) {
    return false;
  }

  CarouselCacheHeader header{};
  if (!readCarouselCacheHeader(file, header) ||
      !isCarouselCacheHeaderValid(header, cacheKeyHash, bookCount, renderer)) {
    file.close();
    return false;
  }

  const size_t expectedBytes = renderer.getBufferSize();
  size_t totalBytesRead = 0;
  while (totalBytesRead < expectedBytes) {
    const int bytesRead = file.read(gCarouselCache.frames[slotIdx] + totalBytesRead, expectedBytes - totalBytesRead);
    if (bytesRead <= 0) {
      break;
    }
    totalBytesRead += static_cast<size_t>(bytesRead);
  }
  file.close();
  if (totalBytesRead != expectedBytes) {
    LOG_ERR("HOME", "carousel: short read for slot %d (%zu/%zu bytes)", slotIdx, totalBytesRead, expectedBytes);
    return false;
  }

  gCarouselCache.frameBookIdx[slotIdx] = bookIdx;
  carouselFrames[slotIdx] = gCarouselCache.frames[slotIdx];
  return true;
}

int HomeActivity::chooseCarouselEvictionSlot(int centerIdx, int bookCount, std::optional<int> protectedBookIdx) {
  for (int i = 0; i < kCarouselFrameCount; ++i) {
    if (gCarouselCache.frames[i] && gCarouselCache.frameBookIdx[i] < 0) {
      return i;
    }
  }

  int evictSlot = -1;
  int maxDist = -1;
  for (int i = 0; i < kCarouselFrameCount; ++i) {
    if (!gCarouselCache.frames[i]) continue;
    const int cachedBookIdx = gCarouselCache.frameBookIdx[i];
    if (protectedBookIdx.has_value() && cachedBookIdx == protectedBookIdx.value()) continue;
    const int diff = std::abs(cachedBookIdx - centerIdx);
    const int dist = std::min(diff, bookCount - diff);
    if (dist > maxDist) {
      maxDist = dist;
      evictSlot = i;
    }
  }
  return evictSlot;
}

void HomeActivity::preRenderCarouselFrames() {
  const int bookCount = static_cast<int>(recentBooks.size());
  if (bookCount == 0) return;

  // Build cache key from book paths plus thumb-asset availability so we don't
  // reuse a stale snapshot built before carousel-sized thumbs existed.
  std::string newKey;
  uint64_t newKeyHash = 0;
  buildCarouselCacheKey(recentBooks, renderer, newKey, newKeyHash);

  // Cache hit: same books in same order — reuse without any SD reads
  if (newKey == gCarouselCache.key && gCarouselCache.frameCount > 0) {
    for (int i = 0; i < gCarouselCache.frameCount; ++i) carouselFrames[i] = gCarouselCache.frames[i];
    carouselFramesReady = true;
    carouselFramesInverted = SETTINGS.screenInverted != 0;
    coverRendered = false;
    coverBufferStored = false;
    return;
  }

  // Cache miss: free old cache and re-render
  if (!renderer.getFrameBuffer()) return;
  freeCoverBuffer();  // reclaim 48KB before allocating frames
  gCarouselCache.invalidate();

  if (!allocateCarouselFrameSlots(1)) return;

  const int initialBookIdx = getHighlightedBookIndex();
  const bool loaded = loadCarouselFrameFromDisk(newKeyHash, bookCount, initialBookIdx, 0);
  if (!loaded) renderCarouselFrame(initialBookIdx, 0);
  gCarouselCache.lastCenterIdx = initialBookIdx;
  gCarouselCache.key = newKey;
  gCarouselCache.keyHash = newKeyHash;
  carouselFramesReady = true;
  carouselFramesInverted = SETTINGS.screenInverted != 0;
  coverRendered = false;
  coverBufferStored = false;
  if (!loaded) saveCarouselFrameToDisk(newKeyHash, bookCount, initialBookIdx, 0);
}

bool HomeActivity::handleCoverLongPress() {
  int x = 0;
  int y = 0;
  if (minimalMenuOpen) {
    heldCoverIndex = -1;
    return false;
  }
  if (mappedInput.wasScreenTouchDown(x, y)) {
    heldCoverIndex = -1;
    mappedInput.wasCoverTouchedDown(heldCoverIndex);
    return false;
  }
  if (heldCoverIndex < 0) return false;
  if (!mappedInput.isScreenTouchHeld(x, y)) {
    heldCoverIndex = -1;
    return false;
  }
  if (!mappedInput.wasScreenLongPress(x, y)) return false;

  // Use the book from touch-down. Carousel can move the cover before the hold fires.
  const int bookIndex = std::exchange(heldCoverIndex, -1);
  mappedInput.suppressCurrentTouchContact();
  if (coverGridUi) {
    RenderLock lock(*this);
    coverGridUi->cancelTouch();
  }
  carouselCoverTouchDownIndex = -1;
  carouselCoverTouchDownWasSelected = false;
  carouselMenuTouchDownIndex = -1;
  showBookActionMenu(bookIndex);
  return true;
}

void HomeActivity::reloadAfterBookAction(const std::string& bookPath) {
  auto home =
      makeUniqueNoThrow<HomeActivity>(renderer, mappedInput, HomeMenuItem::NONE, HalDisplay::FAST_REFRESH, bookPath);
  if (!home) {
    LOG_ERR("HOME", "Cannot reload Home after book action");
    return;
  }
  activityManager.replaceActivity(std::move(home));
}

void HomeActivity::showBookActionMenu(const int index) {
  std::string path;
  std::string title;
  {
    RenderLock lock(*this);
    if (index < 0 || index >= getVisibleRecentBookCount()) return;
    path = recentBooks[index].path;
    title = recentBooks[index].title;
  }
  if (title.empty()) title = path.substr(path.find_last_of('/') + 1);

  auto menu = makeUniqueNoThrow<FileBrowserActionActivity>(renderer, mappedInput, title,
                                                           BookActions::buildFileActionItems(path));
  if (!menu) {
    LOG_ERR("HOME", "Cannot allocate book action menu");
    return;
  }
  startActivityForResult(std::move(menu), [this, path, title](const ActivityResult& result) {
    if (result.isCancelled) return;
    const auto* choice = std::get_if<FileBrowserActionResult>(&result.data);
    if (!choice) {
      LOG_ERR("HOME", "Book action result missing");
      return;
    }
    const auto action = static_cast<FileBrowserAction>(choice->action);
    if (BookActions::handleBookAction(*this, renderer, mappedInput, action, path, title,
                                      [this, path] { reloadAfterBookAction(path); })) {
      return;
    }
    switch (action) {
      case FileBrowserAction::Rename:
        BookActions::promptRenameFile(*this, renderer, mappedInput, path,
                                      [this](const std::string& newPath) { reloadAfterBookAction(newPath); });
        break;
      case FileBrowserAction::Delete: {
        auto confirm =
            makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, tr(STR_DELETE_ITEM_CONFIRM), title);
        if (!confirm) {
          LOG_ERR("HOME", "Cannot allocate book deletion confirmation");
          return;
        }
        startActivityForResult(std::move(confirm), [this, path](const ActivityResult& confirmation) {
          if (confirmation.isCancelled || !BookActions::deleteFile(path)) return;
          RECENT_BOOKS.removeByPath(path);
          reloadAfterBookAction({});
        });
        break;
      }
      case FileBrowserAction::SyncProgress: {
        PendingOverlayResume resume;
        resume.origin = PendingOverlayOrigin::Home;
        BookActions::syncProgress(renderer, mappedInput, path, std::move(resume));
        break;
      }
      case FileBrowserAction::SendNearby:
        activityManager.goToNearbyBookSend(path, false);
        break;
      case FileBrowserAction::ToggleCompleted: {
        bool completed = false;
        if (BookActions::toggleBookCompleted(path, title, completed)) {
          {
            RenderLock lock(*this);
            BookActions::drawToast(renderer, completed ? tr(STR_MARKED_FINISHED) : tr(STR_MARKED_UNFINISHED));
          }
          delay(1000);
          reloadAfterBookAction(path);
        }
        break;
      }
      default:
        break;
    }
  });
}

void HomeActivity::loop() {
  // Books downloaded from BookFusion last session: check them for existing copies before anything else.
  if (!downloadReviewChecked_) {
    downloadReviewChecked_ = true;
    if (DownloadReview::hasPending()) {
      startActivityForResult(std::make_unique<DownloadReviewActivity>(renderer, mappedInput),
                             [this](const ActivityResult&) { requestUpdate(); });
      return;
    }
  }

  // Fics received via AO3 Receive last session: name and duplicate-check them here, right after
  // boot, rather than waiting for the user to open the AO3 Library screen on their own -- a
  // received file otherwise sits under whatever raw filename the browser extension sent it as
  // until that happens, which could be a long time (or never).
  if (!ao3ReviewChecked_) {
    ao3ReviewChecked_ = true;
    if (Ao3ReceiveUtils::hasPending()) {
      startActivityForResult(std::make_unique<Ao3ReceivedReviewActivity>(renderer, mappedInput),
                             [this](const ActivityResult&) { requestUpdate(); });
      return;
    }
  }

  if (quickActionsLongPowerHandled) {
    if (!mappedInput.isPressed(MappedInputManager::Button::Power)) {
      quickActionsLongPowerHandled = false;
    }
    return;
  }

  if (SETTINGS.longPwrBtn == CrossPointSettings::SHORT_PWRBTN::QUICK_ACTIONS &&
      mappedInput.isPressed(MappedInputManager::Button::Power) &&
      mappedInput.getPowerHeldTime() >= SETTINGS.getPowerButtonLongPressDuration()) {
    quickActionsLongPowerHandled = true;
    handleShortcutAction(CrossPointSettings::SHORT_PWRBTN::QUICK_ACTIONS);
    return;
  }

  if (quickActionsPopup.handleInput(mappedInput, [this] { requestUpdate(); })) {
    heldCoverIndex = -1;
    return;
  }
  if (handleCoverLongPress()) return;

  if (coverGridUi) {
    const int touched = coverGridUi->selectedAction(mappedInput);
    if (coverGridUi->app.invalidated()) requestUpdate();
    if (touched >= 0 && touched < getMenuItemCount()) {
      selectorIndex = touched;
      activateCoverGridSelection();
      return;
    }
    if (mappedInput.wasPressed(MappedInputManager::Button::Back)) backPressSeen = true;
    if (mappedInput.wasReleased(MappedInputManager::Button::Back) && backPressSeen && gridHasContinueReading) {
      openHomeBook(recentBooks.front().path);
      return;
    }
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      buzzAcceptedHomeTouch(mappedInput.isCapacitiveFrontEdge(MappedInputManager::Button::Confirm, true));
      activateCoverGridSelection();
      return;
    }

    const int bookCount = static_cast<int>(recentBooks.size());
    const auto cycleBand = [this](const int base, const int count, const int dir) {
      if (count <= 0) return;
      const int current = selectorIndex - base;
      selectorIndex =
          base + (current < 0 || current >= count ? (dir > 0 ? 0 : count - 1) : (current + count + dir) % count);
      requestUpdate();
    };
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Up}, [&] { cycleBand(0, bookCount, -1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Down}, [&] { cycleBand(0, bookCount, 1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left}, [this, &cycleBand] {
      cycleBand(static_cast<int>(recentBooks.size()), 4 + hasPlugins, -1);
    });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right}, [this, &cycleBand] {
      cycleBand(static_cast<int>(recentBooks.size()), 4 + hasPlugins, 1);
    });
    return;
  }

  if (usesMinimalHomeInteraction()) {
    const int pressedFrontButton = mappedInput.getPressedFrontButton();
    const int releasedFrontButton = mappedInput.getReleasedFrontButton();

    if (minimalSuppressInitialFrontRelease) {
      if (releasedFrontButton >= 0) {
        minimalSuppressInitialFrontRelease = false;
        return;
      }
      if (isAnyFrontButtonPressed(mappedInput)) {
        return;
      }
      minimalSuppressInitialFrontRelease = false;
    }

    if (homeBookSwapLongPressHandled) {
      if (releasedFrontButton == HalGPIO::BTN_BACK || !mappedInput.isFrontButtonPressed(HalGPIO::BTN_BACK)) {
        homeBookSwapLongPressHandled = false;
      }
      return;
    }

    if (minimalMenuOpen) {
      const auto menuItems = buildMinimalMenuItems(hasOpdsServers, hasAo3Library, hasBookFusion, hasPlugins,
                                                   hasReadingStats, hasBookmarks, hasClippings);
      const int menuCount = static_cast<int>(menuItems.size());
      if (menuCount <= 0) {
        minimalMenuOpen = false;
        minimalHomeNavIndex = -1;
        requestUpdate();
        return;
      }

      if (minimalMenuIndex >= menuCount) {
        minimalMenuIndex = menuCount - 1;
      }

      auto activateMinimalMenuAction = [this, &menuItems](const bool fromTouch) {
        buzzAcceptedHomeTouch(fromTouch);
        switch (menuItems[minimalMenuIndex].action) {
          case HomeMenuAction::BrowseFiles:
            onFileBrowserOpen();
            break;
          case HomeMenuAction::Library:
            onLibraryOpen();
            break;
          case HomeMenuAction::Plugins:
            onPluginsOpen();
            break;
          case HomeMenuAction::OpdsBrowser:
            onOpdsBrowserOpen();
            break;
          case HomeMenuAction::Ao3Library:
            onAo3LibraryOpen();
            break;
          case HomeMenuAction::BookFusion:
            onBookFusionOpen();
            break;
          case HomeMenuAction::ReadingStats:
            onReadingStatsOpen();
            break;
          case HomeMenuAction::Bookmarks:
            onSavedItemsOpen();
            break;
          case HomeMenuAction::FileTransfer:
            onFileTransferOpen();
            break;
          case HomeMenuAction::ContinueReading:
          case HomeMenuAction::Settings:
          case HomeMenuAction::COUNT:
            break;
        }
      };

      int touchedMenuIndex = -1;
      if (mappedInput.wasItemTouchedDown(touchedMenuIndex) && touchedMenuIndex >= 0 && touchedMenuIndex < menuCount) {
        if (!CROSSINK_APP_METALIO_TOUCH_ROUTING && minimalMenuIndex != touchedMenuIndex) {
          minimalMenuIndex = touchedMenuIndex;
          requestUpdate();
        }
        return;
      }
      if (mappedInput.wasItemTapped(touchedMenuIndex) && touchedMenuIndex >= 0 && touchedMenuIndex < menuCount) {
        minimalMenuIndex = touchedMenuIndex;
        activateMinimalMenuAction(true);
        return;
      }

      // Same page-arrow-with-no-touch-target gap as the classic/Lyra/RoundedRaff
      // menu's own swipe handler elsewhere in this function: a swipe is the only
      // way a touch-only device can reach a second page here.
      const auto minimalMenuSwipe = mappedInput.wasSwipe();
      if (minimalMenuSwipe == MappedInputManager::SwipeDir::Up || minimalMenuSwipe == MappedInputManager::SwipeDir::Down) {
        const int delta = minimalMenuSwipe == MappedInputManager::SwipeDir::Up ? homeMenuPageItems : -homeMenuPageItems;
        const int nextIndex = std::clamp(minimalMenuIndex + delta, 0, menuCount - 1);
        if (nextIndex != minimalMenuIndex) {
          minimalMenuIndex = nextIndex;
          requestUpdate();
        }
        return;
      }

      int touchX = 0;
      int touchY = 0;
      if (mappedInput.wasScreenTouchDown(touchX, touchY) &&
          !containsPoint(MinimalTheme::buttonMenuPanelRect(renderer, menuCount), touchX, touchY)) {
        minimalMenuOpen = false;
        minimalHomeNavIndex = -1;
        requestUpdate();
        return;
      }

      buttonNavigator.onPreviousPress([this, menuCount] {
        minimalMenuIndex = ButtonNavigator::previousIndex(minimalMenuIndex, menuCount);
        requestUpdate();
      });
      buttonNavigator.onNextPress([this, menuCount] {
        minimalMenuIndex = ButtonNavigator::nextIndex(minimalMenuIndex, menuCount);
        requestUpdate();
      });
      if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
        minimalMenuOpen = false;
        minimalHomeNavIndex = -1;
        requestUpdate();
        return;
      }
      if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
        activateMinimalMenuAction(mappedInput.isCapacitiveFrontEdge(MappedInputManager::Button::Confirm, true));
      }
      return;
    }

    switch (mappedInput.wasSwipe()) {
      case MappedInputManager::SwipeDir::Down:
        minimalHomeNavIndex = 2;
        onSettingsOpen();
        return;
      case MappedInputManager::SwipeDir::Right:
        minimalHomeNavIndex = 1;
        onMinimalBrowseOpen();
        return;
      case MappedInputManager::SwipeDir::Up:
        minimalHomeNavIndex = 0;
        minimalMenuOpen = true;
        minimalMenuIndex = 0;
        requestUpdate();
        return;
      case MappedInputManager::SwipeDir::Left:
        if (mappedInput.hasTouch() && canSwapHomeBook()) {
          showNextRecentBookOnHome();
          return;
        }
        break;
      case MappedInputManager::SwipeDir::None:
        break;
    }

    if (canSwapHomeBook() && mappedInput.isFrontButtonPressed(HalGPIO::BTN_BACK) &&
        mappedInput.getHeldTime() >= HOME_BOOK_SWAP_LONG_PRESS_MS) {
      homeBookSwapLongPressHandled = true;
      showNextRecentBookOnHome();
      return;
    }

    const int homeNavCount = minimalHomeNavCount(!recentBooks.empty());
    if (minimalHomeNavIndex >= homeNavCount) {
      minimalHomeNavIndex = homeNavCount - 1;
    }

    // Touch readers do not show the front-button hints, so retain their
    // existing side-button handling without moving the non-touch hint focus.
    if (mappedInput.hasTouch()) {
      if (mappedInput.wasPressed(MappedInputManager::Button::Up)) {
        minimalHomeNavIndex = minimalHomeNavIndex < 0
                                  ? homeNavCount - 1
                                  : ButtonNavigator::previousIndex(minimalHomeNavIndex, homeNavCount);
        requestUpdate();
        return;
      }
      if (mappedInput.wasPressed(MappedInputManager::Button::Down)) {
        minimalHomeNavIndex =
            minimalHomeNavIndex < 0 ? 0 : ButtonNavigator::nextIndex(minimalHomeNavIndex, homeNavCount);
        requestUpdate();
        return;
      }
    }

    auto activateMinimalHomeNav = [this](const int index, const bool fromTouch) {
      buzzAcceptedHomeTouch(fromTouch);
      switch (index) {
        case 0:
          minimalMenuOpen = true;
          minimalMenuIndex = 0;
          requestUpdate();
          break;
        case 1:
          onMinimalBrowseOpen();
          break;
        case 2:
          onSettingsOpen();
          break;
        case 3:
          onContinueReading();
          break;
      }
    };

    int touchedHomeNav = -1;
    if (mappedInput.wasItemTouchedDown(touchedHomeNav) && touchedHomeNav >= 0 && touchedHomeNav < homeNavCount) {
      if (!CROSSINK_APP_METALIO_TOUCH_ROUTING && minimalHomeNavIndex != touchedHomeNav) {
        minimalHomeNavIndex = touchedHomeNav;
        requestUpdate();
      }
      return;
    }
    int touchedBookIndex = -1;
    if (mappedInput.wasCoverTouchedDown(touchedBookIndex) && touchedBookIndex >= 0 && !recentBooks.empty()) {
      if (!CROSSINK_APP_METALIO_TOUCH_ROUTING && minimalHomeNavIndex != 3) {
        minimalHomeNavIndex = 3;
        requestUpdate();
      }
      return;
    }
    if (mappedInput.wasItemTapped(touchedHomeNav) && touchedHomeNav >= 0 && touchedHomeNav < homeNavCount) {
      minimalHomeNavIndex = touchedHomeNav;
      activateMinimalHomeNav(minimalHomeNavIndex, true);
      return;
    }
    if (mappedInput.wasCoverTapped(touchedBookIndex) && touchedBookIndex >= 0 && !recentBooks.empty()) {
      minimalHomeNavIndex = 3;
      onContinueReading();
      return;
    }

    if (releasedFrontButton == HalGPIO::BTN_BACK) {
      minimalHomeNavIndex = 0;
      activateMinimalHomeNav(minimalHomeNavIndex, false);
      return;
    }
    if (releasedFrontButton == HalGPIO::BTN_CONFIRM) {
      if (!mappedInput.wasSideShortcutSelectReleased() || minimalHomeNavIndex < 0) minimalHomeNavIndex = 1;
      activateMinimalHomeNav(minimalHomeNavIndex, false);
      return;
    }
    if (releasedFrontButton == HalGPIO::BTN_LEFT) {
      minimalHomeNavIndex = 2;
      activateMinimalHomeNav(minimalHomeNavIndex, deviceUsesMetalioFrontButtons());
      return;
    }
    if (releasedFrontButton == HalGPIO::BTN_RIGHT) {
      if (!recentBooks.empty()) {
        minimalHomeNavIndex = 3;
        activateMinimalHomeNav(minimalHomeNavIndex, deviceUsesMetalioFrontButtons());
      }
      return;
    }
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      onContinueReading();
      return;
    }
    return;
  }

  const bool isCarousel =
      static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA_CAROUSEL;
  const bool carouselTouchOnly = isCarousel && mappedInput.hasTouchHardware();
  const int previousHighlightedBookIdx = getHighlightedBookIndex();
  const int visibleBookCount = getVisibleRecentBookCount();
  const int carouselMenuItemCount =
      isCarousel ? static_cast<int>(
                       buildHomeMenuItems(hasOpdsServers, hasAo3Library, hasBookFusion, hasPlugins, hasReadingStats,
                                         hasBookmarks, hasClippings)
                           .size())
                 : 0;

  MappedInputManager::SwipeDir carouselSwipe = MappedInputManager::SwipeDir::None;
  int carouselSwipeStartX = 0;
  int carouselSwipeStartY = 0;
  int carouselSwipeEndX = 0;
  int carouselSwipeEndY = 0;
  const bool hasCarouselSwipe =
      carouselTouchOnly && mappedInput.wasSwipeWithPoints(carouselSwipe, carouselSwipeStartX, carouselSwipeStartY,
                                                          carouselSwipeEndX, carouselSwipeEndY);
  const bool carouselSwipeStartsInMenu =
      hasCarouselSwipe && containsPoint(LyraCarouselTheme::buttonMenuTouchRect(renderer, carouselMenuItemCount),
                                        carouselSwipeStartX, carouselSwipeStartY);
  if (hasCarouselSwipe && carouselMenuTouchDownIndex >= 0) {
    carouselMenuTouchDownIndex = -1;
    requestUpdate();
  }

  // A touch swipe can also satisfy the generic Back gesture. Keep it in the
  // carousel path so a left-edge swipe cannot open the selected book instead.
  if (!hasCarouselSwipe && mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    backPressSeen = true;
  }

  // Minimal and Dashboard already returned through their dedicated home
  // interaction path above. On other themes, Back opens the most recent book.
  // Requiring a press observed on Home ignores the stale release that can
  // arrive after Back closed the previous activity.
  if (!carouselTouchOnly && !hasCarouselSwipe && mappedInput.wasReleased(MappedInputManager::Button::Back) &&
      backPressSeen && !recentBooks.empty()) {
    onContinueReading();
    return;
  }

  auto activateHomeMenuAction = [this](const HomeMenuAction action, const bool fromTouch) {
    buzzAcceptedHomeTouch(fromTouch);
    switch (action) {
      case HomeMenuAction::BrowseFiles:
        onFileBrowserOpen();
        break;
      case HomeMenuAction::ContinueReading:
        onContinueReading();
        break;
      case HomeMenuAction::Library:
        onLibraryOpen();
        break;
      case HomeMenuAction::Plugins:
        onPluginsOpen();
        break;
      case HomeMenuAction::OpdsBrowser:
        onOpdsBrowserOpen();
        break;
      case HomeMenuAction::Ao3Library:
        onAo3LibraryOpen();
        break;
      case HomeMenuAction::BookFusion:
        onBookFusionOpen();
        break;
      case HomeMenuAction::ReadingStats:
        onReadingStatsOpen();
        break;
      case HomeMenuAction::Bookmarks:
        onSavedItemsOpen();
        break;
      case HomeMenuAction::FileTransfer:
        onFileTransferOpen();
        break;
      case HomeMenuAction::Settings:
        onSettingsOpen();
        break;
      case HomeMenuAction::COUNT:
        break;
    }
  };

  auto activateSelectedHomeItem = [this, visibleBookCount, &activateHomeMenuAction](const bool fromTouch) {
    const auto& metrics = UITheme::getInstance().getMetrics();
    if (!metrics.homeContinueReadingInMenu && selectorIndex < visibleBookCount) {
      buzzAcceptedHomeTouch(fromTouch);
      openHomeBook(recentBooks[selectorIndex].path);
      return;
    }

    auto menuItems =
        buildSelectableHomeMenuItems(hasOpdsServers, hasAo3Library, hasBookFusion, hasPlugins, hasReadingStats,
                                     hasBookmarks, hasClippings,
                                     metrics.homeContinueReadingInMenu && !recentBooks.empty());
    const int menuSelectedIndex = selectorIndex - getHomeMenuSelectionOffset(recentBooks);
    if (menuSelectedIndex < 0 || menuSelectedIndex >= static_cast<int>(menuItems.size())) {
      return;
    }

    activateHomeMenuAction(menuItems[menuSelectedIndex].action, fromTouch);
  };

  if (homeBookSwapLongPressHandled) {
    if (!mappedInput.isPressed(MappedInputManager::Button::Confirm)) {
      homeBookSwapLongPressHandled = false;
    }
    return;
  }

  if (!isCarousel && canSwapHomeBook() && mappedInput.isPressed(MappedInputManager::Button::Confirm) &&
      mappedInput.getHeldTime() >= HOME_BOOK_SWAP_LONG_PRESS_MS) {
    homeBookSwapLongPressHandled = true;
    showNextRecentBookOnHome();
    return;
  }

  if (static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA &&
      mappedInput.hasTouch() && canSwapHomeBook() && mappedInput.wasSwipe() == MappedInputManager::SwipeDir::Left) {
    showNextRecentBookOnHome();
    return;
  }

  if (isCarousel) {
    const int bookCount = visibleBookCount;
    const int menuItemCount = carouselMenuItemCount;
    bool inCarouselRow = (selectorIndex < bookCount);
    const int menuIdx = inCarouselRow ? 0 : (selectorIndex - bookCount);

    auto handleTouch = [&](const bool activate) {
      int touchedMenuIndex = -1;
      if (!activate && mappedInput.wasItemTouchedDown(touchedMenuIndex)) {
        if (touchedMenuIndex < 0 || touchedMenuIndex >= menuItemCount) return false;
        if (!CROSSINK_APP_METALIO_TOUCH_ROUTING) {
          carouselMenuTouchDownIndex = touchedMenuIndex;
          requestUpdate();
        }
        return true;
      }
      if (activate && mappedInput.wasItemTapped(touchedMenuIndex)) {
        if (touchedMenuIndex < 0 || touchedMenuIndex >= menuItemCount) return false;
        carouselMenuTouchDownIndex = -1;
        const auto menuItems = buildHomeMenuItems(hasOpdsServers, hasAo3Library, hasBookFusion, hasPlugins,
                                                  hasReadingStats, hasBookmarks, hasClippings);
        activateHomeMenuAction(menuItems[touchedMenuIndex].action, true);
        return true;
      }

      int bookIndex = -1;
      if (bookCount > 0 &&
          (activate ? mappedInput.wasCoverTapped(bookIndex) : mappedInput.wasCoverTouchedDown(bookIndex))) {
        bookIndex = std::clamp(bookIndex, 0, bookCount - 1);
        const int previousSelectorIndex = selectorIndex;
        if (!activate) {
          // A contact on a neighboring cover might start a swipe, not a tap.
          // Keep the original selection until the gesture is known.
          carouselCoverTouchDownIndex = bookIndex;
          carouselCoverTouchDownWasSelected = inCarouselRow && previousSelectorIndex == bookIndex;
          return true;
        }
        const bool shouldActivateBook =
            activate && ((carouselCoverTouchDownIndex == bookIndex && carouselCoverTouchDownWasSelected) ||
                         (carouselCoverTouchDownIndex < 0 && inCarouselRow && previousSelectorIndex == bookIndex));
        selectorIndex = bookIndex;
        lastCarouselBookIndex = bookIndex;
        carouselCoverTouchDownIndex = -1;
        carouselCoverTouchDownWasSelected = false;
        if (selectorIndex != previousSelectorIndex) {
          invalidateCoverCache();
          updateHighlightedBookContext(false);
        }
        if (shouldActivateBook) {
          activateSelectedHomeItem(true);
        } else if (selectorIndex != previousSelectorIndex) {
          requestUpdate();
        }
        return true;
      }
      return false;
    };

    if (!hasCarouselSwipe && handleTouch(/*activate=*/false)) {
      return;
    }
    if (!hasCarouselSwipe && handleTouch(/*activate=*/true)) {
      return;
    }
    if (hasCarouselSwipe || mappedInput.wasScreenTouchReleased()) {
      carouselCoverTouchDownIndex = -1;
      carouselCoverTouchDownWasSelected = false;
    }
    // A release outside the icon strip (including a cancelled tap) must clear
    // the transient touch highlight without changing carousel selection.
    if (!hasCarouselSwipe && carouselMenuTouchDownIndex >= 0 && mappedInput.wasScreenTouchReleased()) {
      carouselMenuTouchDownIndex = -1;
      requestUpdate();
      return;
    }

    auto moveRight = [&]() {
      if (inCarouselRow && bookCount > 0) {
        selectorIndex = (selectorIndex + 1) % bookCount;
        lastCarouselBookIndex = selectorIndex;
      } else if (!inCarouselRow) {
        selectorIndex = bookCount + (menuIdx + 1) % menuItemCount;
      }
      requestUpdate();
    };
    auto moveLeft = [&]() {
      if (inCarouselRow && bookCount > 0) {
        selectorIndex = (selectorIndex + bookCount - 1) % bookCount;
        lastCarouselBookIndex = selectorIndex;
      } else if (!inCarouselRow) {
        selectorIndex = bookCount + (menuIdx + menuItemCount - 1) % menuItemCount;
      }
      requestUpdate();
    };

    bool handledHorizontalNav = false;
    if (hasCarouselSwipe) {
      // A swipe that starts in the icon strip is consumed. It must not select
      // an icon or turn into carousel navigation as it passes through one.
      if (carouselSwipeStartsInMenu) return;

      switch (carouselSwipe) {
        case MappedInputManager::SwipeDir::Left:
        case MappedInputManager::SwipeDir::Right:
          if (bookCount <= 0) return;
          if (!inCarouselRow) {
            selectorIndex = std::clamp(lastCarouselBookIndex, 0, bookCount - 1);
            lastCarouselBookIndex = selectorIndex;
            inCarouselRow = true;
            invalidateCoverCache();
          }
          if (carouselSwipe == MappedInputManager::SwipeDir::Left) {
            moveRight();
          } else {
            moveLeft();
          }
          handledHorizontalNav = true;
          break;
        case MappedInputManager::SwipeDir::None:
        case MappedInputManager::SwipeDir::Up:
        case MappedInputManager::SwipeDir::Down:
          break;
      }
    }

    if (!carouselTouchOnly) {
      if (!handledHorizontalNav && mappedInput.wasPressed(MappedInputManager::Button::Right)) {
        moveRight();
      }
      if (!handledHorizontalNav && mappedInput.wasPressed(MappedInputManager::Button::Left)) {
        moveLeft();
      }
      if (mappedInput.wasPressed(MappedInputManager::Button::Down)) {
        if (inCarouselRow) {
          lastCarouselBookIndex = selectorIndex;
          selectorIndex = bookCount;
          invalidateCoverCache();
        } else {
          selectorIndex = lastCarouselBookIndex;
          invalidateCoverCache();
        }
        requestUpdate();
      }
      if (mappedInput.wasPressed(MappedInputManager::Button::Up)) {
        if (inCarouselRow) {
          lastCarouselBookIndex = selectorIndex;
          selectorIndex = bookCount;
          invalidateCoverCache();
        } else {
          selectorIndex = lastCarouselBookIndex;
          invalidateCoverCache();
        }
        requestUpdate();
      }
    }
  } else {
    const auto& metrics = UITheme::getInstance().getMetrics();
    const auto menuItems =
        buildSelectableHomeMenuItems(hasOpdsServers, hasAo3Library, hasBookFusion, hasPlugins, hasReadingStats,
                                     hasBookmarks, hasClippings,
                                     metrics.homeContinueReadingInMenu && !recentBooks.empty());
    auto handleTouch = [&](const bool activate) {
      int touchedBookIndex = -1;
      if (activate ? mappedInput.wasCoverTapped(touchedBookIndex) : mappedInput.wasCoverTouchedDown(touchedBookIndex)) {
        if (touchedBookIndex < 0 || touchedBookIndex >= visibleBookCount) return false;
        if (!activate && CROSSINK_APP_METALIO_TOUCH_ROUTING) return true;
        const int previousSelectorIndex = selectorIndex;
        selectorIndex = metrics.homeContinueReadingInMenu ? 0 : touchedBookIndex;
        if (activate) {
          activateSelectedHomeItem(true);
        } else if (selectorIndex != previousSelectorIndex) {
          requestUpdate();
        }
        return true;
      }

      int touchedMenuIndex = -1;
      if (activate ? mappedInput.wasItemTapped(touchedMenuIndex) : mappedInput.wasItemTouchedDown(touchedMenuIndex)) {
        if (touchedMenuIndex < 0 || touchedMenuIndex >= static_cast<int>(menuItems.size())) return false;
        if (!activate && CROSSINK_APP_METALIO_TOUCH_ROUTING) return true;
        const int previousSelectorIndex = selectorIndex;
        selectorIndex = getHomeMenuSelectionOffset(recentBooks) + touchedMenuIndex;
        if (activate) {
          activateSelectedHomeItem(true);
        } else if (selectorIndex != previousSelectorIndex) {
          requestUpdate();
        }
        return true;
      }
      return false;
    };

    if (handleTouch(/*activate=*/false)) {
      return;
    }
    if (handleTouch(/*activate=*/true)) {
      return;
    }

    // The theme's own page-arrow/scrollbar indicator draws no touch target of its
    // own (it's purely a visual cue), so a swipe over the menu is the only way a
    // touch-only device can reach a second page. Swipe up reveals later items
    // (matches Settings' own scroll-by-swipe convention); the selection moves
    // with the page since this menu has no independent scroll offset.
    const auto menuSwipe = mappedInput.wasSwipe();
    if (menuSwipe == MappedInputManager::SwipeDir::Up || menuSwipe == MappedInputManager::SwipeDir::Down) {
      const int menuLocalIndex = selectorIndex - getHomeMenuSelectionOffset(recentBooks);
      if (menuLocalIndex >= 0 && menuLocalIndex < static_cast<int>(menuItems.size())) {
        const int delta = menuSwipe == MappedInputManager::SwipeDir::Up ? homeMenuPageItems : -homeMenuPageItems;
        const int nextLocalIndex = std::clamp(menuLocalIndex + delta, 0, static_cast<int>(menuItems.size()) - 1);
        if (nextLocalIndex != menuLocalIndex) {
          selectorIndex = getHomeMenuSelectionOffset(recentBooks) + nextLocalIndex;
          requestUpdate();
        }
        return;
      }
    }

    const int menuCount = getMenuItemCount();
    buttonNavigator.onNext([this, menuCount] {
      selectorIndex = ButtonNavigator::nextIndex(selectorIndex, menuCount);
      requestUpdate();
    });
    buttonNavigator.onPrevious([this, menuCount] {
      selectorIndex = ButtonNavigator::previousIndex(selectorIndex, menuCount);
      requestUpdate();
    });
  }

  if (getHighlightedBookIndex() != previousHighlightedBookIdx) {
    updateHighlightedBookContext();
  }

  if ((!carouselTouchOnly || mappedInput.wasSideShortcutSelectReleased()) &&
      mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateSelectedHomeItem(mappedInput.isCapacitiveFrontEdge(MappedInputManager::Button::Confirm, true));
  }
}

void HomeActivity::activateCoverGridSelection() {
  if (selectorIndex < 0) return;
  if (selectorIndex < static_cast<int>(recentBooks.size())) {
    openHomeBook(recentBooks[selectorIndex].path);
    return;
  }
  const int tab = selectorIndex - static_cast<int>(recentBooks.size());
  switch (tab) {
    case 0:
      onFileBrowserOpen();
      break;
    case 1:
      onLibraryOpen();
      break;
    case 2:
      if (hasPlugins) {
        onPluginsOpen();
      } else {
        onFileTransferOpen();
      }
      break;
    case 3:
      if (hasPlugins) {
        onFileTransferOpen();
      } else {
        onSettingsOpen();
      }
      break;
    case 4:
      if (hasPlugins) onSettingsOpen();
      break;
  }
}

bool HomeActivity::handleShortcutAction(const CrossPointSettings::SHORT_PWRBTN action) {
  if (action == CrossPointSettings::SHORT_PWRBTN::FILE_BROWSER) {
    onFileBrowserOpen();
    return true;
  }

  if (action != CrossPointSettings::SHORT_PWRBTN::QUICK_ACTIONS) {
    return false;
  }

  if (quickActionsLongPowerHandled && mappedInput.wasReleased(MappedInputManager::Button::Power)) {
    quickActionsLongPowerHandled = false;
    return true;
  }

  QuickActions::showConfiguredPopup(
      quickActionsPopup, [this] { requestUpdate(); },
      [this](const auto selectedAction) {
        if (selectedAction == CrossPointSettings::SHORT_PWRBTN::FORCE_REFRESH) {
          // OptionPopup has already dismissed itself. Repaint Home before flushing
          // so the full refresh cannot preserve the popup in the panel image.
          initialRefreshMode = HalDisplay::FULL_REFRESH;
          requestUpdate();
          return;
        }
        dispatchShortcutAction(selectedAction);
      },
      [](const auto selectedAction) {
        return isPowerButtonActionAvailableOutsideReader(selectedAction) ||
               selectedAction == CrossPointSettings::SHORT_PWRBTN::FILE_BROWSER;
      });
  return true;
}

void HomeActivity::render(RenderLock&&) {
  if (quickActionsPopup.processRender(renderer, mappedInput)) {
    return;
  }

  invalidatePolarityMismatchedCaches();

  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int homeTop = metrics.homeTopPadding + UITheme::getHeaderRect(renderer, 0).y - metrics.topPadding;
  const auto displayHomeBuffer = [this] {
    renderer.displayBuffer(initialRefreshMode);
#if CROSSINK_APP_METALIO_TOUCH_ROUTING
    // The Home frame is on the panel. Publish its targets before thumbnail
    // generation and offscreen artwork-cache rendering, not after all that
    // extra work. Never expose Home targets while the old screen remains.
    TouchRegistry::getInstance().publish();
#endif
    initialRefreshMode = HalDisplay::FAST_REFRESH;
  };

  if (coverGridUi) {
    renderer.clearScreen();
    coverGridUi->setSelection(selectorIndex);
    coverGridUi->render();
    const auto labels = mappedInput.mapLabels(gridHasContinueReading ? tr(STR_READ) : "", tr(STR_SELECT),
                                              tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    displayHomeBuffer();

    // Layout records each slot's thumbnail size, and its cover path, before
    // painting it. New sizes only mean the thumbnails must be checked.
    if (coverGridUi->takeThumbHeightsChanged()) recentsLoaded = false;
    // The panel already shows Home; repaint only for new artwork or to clear
    // the progress popup, rather than repeating an identical frame.
    if (!recentsLoaded && !recentsLoading && loadCoverGridThumbnails()) {
      coverGridUi->refreshCoverPaths();
      requestUpdate();
    }
    return;
  }

  if (usesMinimalHomeInteraction()) {
    renderer.clearScreen();

    if (minimalMenuOpen) {
      GUI.drawHeader(renderer, UITheme::getHeaderRect(renderer, metrics.homeTopPadding), nullptr);
      const auto menuItems = buildMinimalMenuItems(hasOpdsServers, hasAo3Library, hasBookFusion, hasPlugins,
                                                   hasReadingStats, hasBookmarks, hasClippings);
      const Rect minimalMenuRect{safe.x, homeTop, safe.width, std::max(0, safe.y + safe.height - homeTop)};
      homeMenuPageItems = GUI.getButtonMenuPageItems(renderer, minimalMenuRect, static_cast<int>(menuItems.size()));
      GUI.drawButtonMenu(
          renderer, CalibratedThemeLayout::homeMenu(renderer), static_cast<int>(menuItems.size()), minimalMenuIndex,
          [&menuItems](int index) { return menuItems[index].label; },
          [&menuItems](int index) { return menuItems[index].icon; });
      if (showMinimalHomeButtonHints(mappedInput)) {
        const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), tr(STR_SELECT),
                                                  tr(STR_DIR_UP), tr(STR_DIR_DOWN));
        GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
      }
      displayHomeBuffer();
      return;
    }

    bool bufferRestored = coverBufferStored && restoreCoverBuffer();
    GUI.drawHeader(renderer, UITheme::getHeaderRect(renderer, metrics.homeTopPadding), nullptr);

    const Rect tile = CalibratedThemeLayout::homeTile(renderer);
    coverRectX = tile.x;
    coverRectY = tile.y;
    coverRectW = tile.width;
    coverRectH = tile.height;

    GUI.drawRecentBookCover(renderer, tile, recentBooks, selectorIndex, coverRendered, coverBufferStored,
                            bufferRestored, std::bind(&HomeActivity::storeCoverBuffer, this),
                            (isDashboardTheme() || hasAnyBookStats(currentBookStats)) ? &currentBookStats : nullptr,
                            currentBookProgressPercent, &globalStats, currentBookChapterTitle.c_str());

    // Minimal and Dashboard have no persistent menu to narrow, so the theme
    // only ever hands back a below-content region (or an empty one when
    // there's no safe room) -- menuRect/buttonCount/buttonLabel are unused.
    // Title/chapter are resolved with the same fallback drawRecentBookCover's
    // draw path uses (title-or-path, chapter-or-author), so a theme measuring
    // them sees exactly what will land on screen.
    const Rect minimalCoverRect{safe.x, homeTop, safe.width, metrics.homeCoverTileHeight};
    const char* companionBookTitle = nullptr;
    const char* companionChapterTitle = nullptr;
    if (!recentBooks.empty()) {
      const RecentBook& companionBook = recentBooks[0];
      companionBookTitle = companionBook.title.empty() ? companionBook.path.c_str() : companionBook.title.c_str();
      companionChapterTitle =
          !currentBookChapterTitle.empty() ? currentBookChapterTitle.c_str() : companionBook.author.c_str();
    }
    const HomeCompanionContext companionContext{companionBookTitle, companionChapterTitle,
                                                hasAnyBookStats(currentBookStats) ? &currentBookStats : nullptr,
                                                currentBookProgressPercent};
    const auto minimalCompanion =
        GUI.getHomeCompanionLayout(renderer, Rect{}, minimalCoverRect, 0, [](int) { return std::string(); },
                                   safe.y + safe.height, companionContext);
    companionFrame++;
    drawCompanion(minimalCompanion.region);

    const int homeNavCount = minimalHomeNavCount(!recentBooks.empty());
    if (minimalHomeNavIndex >= homeNavCount) {
      minimalHomeNavIndex = homeNavCount - 1;
    }
    if (showMinimalHomeButtonHints(mappedInput)) {
      MinimalTheme::setHomeButtonHintSelection(minimalHomeNavIndex);
      GUI.drawButtonHints(renderer, tr(STR_MENU),
                          SETTINGS.isLibraryFileBrowserSwapped() ? tr(STR_LIBRARY) : tr(STR_BROWSE),
                          tr(STR_SETTINGS_SHORT), recentBooks.empty() ? "" : tr(STR_READ));
    }

    displayHomeBuffer();

    if (!recentsLoaded && !recentsLoading) {
      recentsLoading = true;
      loadRecentCovers(metrics.homeCoverHeight);
    }
    return;
  }

  // Fast path: restore artwork and draw current progress and controls.
  if (carouselFramesReady) {
    uint8_t* frameBuffer = renderer.getFrameBuffer();
    const int bookCount = static_cast<int>(recentBooks.size());
    const bool inCarouselRow = (selectorIndex < bookCount);
    const int centerIdx = inCarouselRow ? selectorIndex : lastCarouselBookIndex;
    int slotIdx = gCarouselCache.findFrameSlot(centerIdx);
    bool saveViewedFrame = false;

    if (frameBuffer && slotIdx < 0 && gCarouselCache.keyHash != 0 && bookCount > 0) {
      const int evictSlot = chooseCarouselEvictionSlot(centerIdx, bookCount);
      if (evictSlot >= 0) {
        if (!loadCarouselFrameFromDisk(gCarouselCache.keyHash, bookCount, centerIdx, evictSlot)) {
          renderCarouselFrame(centerIdx, evictSlot);
          saveViewedFrame = true;
        }
        slotIdx = evictSlot;
      }
    }

    if (frameBuffer && slotIdx >= 0 && carouselFrames[slotIdx]) {
      memcpy(frameBuffer, carouselFrames[slotIdx], renderer.getBufferSize());
      LyraCarouselTheme::setPreRenderIndex(centerIdx);

      // The snapshot contains artwork only; all changing UI uses current state.
      const Rect coverRect{safe.x, homeTop, safe.width, metrics.homeCoverTileHeight};
      const auto& carouselTheme = static_cast<const LyraCarouselTheme&>(GUI);
      GUI.drawHeader(renderer, UITheme::getHeaderRect(renderer, metrics.homeTopPadding), nullptr);
      GUI.drawCarouselBorder(renderer, coverRect, recentBooks, centerIdx, inCarouselRow);
      carouselTheme.drawReadingProgress(renderer, coverRect, recentBooks,
                                        hasAnyBookStats(currentBookStats) ? &currentBookStats : nullptr,
                                        currentBookProgressPercent);
      const auto menuItems =
          buildHomeMenuItems(hasOpdsServers, hasAo3Library, hasBookFusion, hasPlugins, hasReadingStats, hasBookmarks,
                             hasClippings);
      const int menuHighlightIndex = mappedInput.hasTouchHardware()
                                         ? carouselMenuTouchDownIndex
                                         : (inCarouselRow ? -1 : selectorIndex - static_cast<int>(recentBooks.size()));
      GUI.drawButtonMenu(
          renderer, Rect{}, static_cast<int>(menuItems.size()), menuHighlightIndex,
          [&menuItems](int index) { return menuItems[index].label; },
          [&menuItems](int index) { return menuItems[index].icon; });
      const auto labels = mappedInput.mapLabels(tr(STR_READ), tr(STR_SELECT), tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
      GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

      displayHomeBuffer();
      if (saveViewedFrame) saveCarouselFrameToDisk(gCarouselCache.keyHash, bookCount, centerIdx, slotIdx);
      // Mirror the slow path: Home is already on the panel before SD work starts.
      if (!recentsLoaded && !recentsLoading) {
        recentsLoading = true;
        loadRecentCovers(metrics.homeCoverHeight);
      }
      return;
    }
  }

  renderer.clearScreen();
  bool bufferRestored = coverBufferStored && restoreCoverBuffer();

  auto menuItems =
      buildSelectableHomeMenuItems(hasOpdsServers, hasAo3Library, hasBookFusion, hasPlugins, hasReadingStats,
                                   hasBookmarks, hasClippings,
                                   metrics.homeContinueReadingInMenu && !recentBooks.empty());
  int homeCoverTileHeight = metrics.homeCoverTileHeight;
  if (SETTINGS.uiTheme == CrossPointSettings::UI_THEME::CLASSIC) {
    // Keep the four always-present actions clear of the button-hint strip on
    // shorter displays; any optional actions paginate below them.
    const int menuRows = std::min(4, static_cast<int>(menuItems.size()));
    const int requiredMenuHeight =
        metrics.verticalSpacing + menuRows * metrics.menuRowHeight + std::max(0, menuRows - 1) * metrics.menuSpacing;
    const int maxCoverHeight = safe.y + safe.height - homeTop - metrics.homeMenuTopOffset - requiredMenuHeight;
    homeCoverTileHeight = std::clamp(maxCoverHeight, 0, metrics.homeCoverTileHeight);
  } else if (SETTINGS.uiTheme == CrossPointSettings::UI_THEME::LYRA_CAROUSEL) {
    homeCoverTileHeight = std::max(
        0, LyraCarouselTheme::artworkBottom(renderer, Rect{safe.x, homeTop, safe.width, homeCoverTileHeight}) - homeTop);
  }

  GUI.drawHeader(renderer, UITheme::getHeaderRect(renderer, metrics.homeTopPadding),
                 metrics.homeContinueReadingInMenu && !recentBooks.empty() ? recentBooks[0].title.c_str() : nullptr,
                 nullptr, false, true, true);

  // Record the tile rect so storeCoverBuffer (called from the theme) knows
  // which sub-region of the framebuffer to snapshot. ~16 KB in Portrait
  // instead of the 48 KB full framebuffer the previous bind captured.
  // Must match coverRect below (the companion layout and the deferred
  // drawnCover draw both derive from it), not the safe-area-relative
  // coordinates the minimal-interaction branch above uses.
  coverRectX = 0;
  coverRectY = metrics.homeTopPadding;

  const int menuStartY = homeTop + homeCoverTileHeight + metrics.homeMenuTopOffset;
  const int menuEndY = safe.y + safe.height;
  const int menuHeight = std::max(0, menuEndY - menuStartY);
  Rect menuRect{0, menuStartY, safe.width, menuHeight};
  const Rect coverRect{0, metrics.homeTopPadding, safe.width, homeCoverTileHeight};
  const auto labelCStrAt = [&menuItems](int index) { return menuItems[index].label; };
  const auto labelAt = [&menuItems](int index) { return std::string(menuItems[index].label); };

  // The theme decides where the companion goes and what gives up room for it.
  // Deriving it here from the metrics table is only ever right for one theme:
  // each spaces its rows differently, RoundedRaff sizes them from the font, and
  // a theme whose rows are narrower than the screen has more usable space
  // beside its menu than underneath it.
  // Only Dashboard's override reads the context, and Dashboard never reaches
  // this branch (it goes through usesMinimalHomeInteraction() instead), so
  // the default (empty) context is enough here.
  // Skipped (default-constructed, zero width) when the companion won't actually be
  // drawn: narrowing menuRect for a companion that drawCompanion() then declines to
  // draw shrank the menu's touch zone to a dead strip nothing visible marked off.
  const auto companion = (SETTINGS.companionEnabled && SETTINGS.companionOnHome)
                             ? GUI.getHomeCompanionLayout(renderer, menuRect, coverRect,
                                                          static_cast<int>(menuItems.size()), labelAt,
                                                          safe.y + safe.height, HomeCompanionContext{})
                             : HomeCompanionLayout{};
  if (companion.menuWidth > 0) menuRect.width = companion.menuWidth;
  companionMenuWidth = menuRect.width;
  homeMenuPageItems = GUI.getButtonMenuPageItems(renderer, menuRect, static_cast<int>(menuItems.size()));

  // Narrowing the rect is all it takes to move the cover: it centres its book
  // inside whatever it is handed.
  const Rect drawnCover =
      companion.coverWidth > 0 ? Rect{coverRect.x, coverRect.y, companion.coverWidth, coverRect.height} : coverRect;
  coverRectW = drawnCover.width;
  coverRectH = drawnCover.height;
  GUI.drawRecentBookCover(renderer, drawnCover, recentBooks, selectorIndex, coverRendered, coverBufferStored,
                          bufferRestored, std::bind(&HomeActivity::storeCoverBuffer, this),
                          hasAnyBookStats(currentBookStats) ? &currentBookStats : nullptr, currentBookProgressPercent);

  const bool isCarouselTheme =
      static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA_CAROUSEL;
  const int menuSelectedIndex = isCarouselTheme && mappedInput.hasTouchHardware()
                                    ? carouselMenuTouchDownIndex
                                    : selectorIndex - getHomeMenuSelectionOffset(recentBooks);
  GUI.drawButtonMenu(renderer, menuRect, static_cast<int>(menuItems.size()), menuSelectedIndex, labelCStrAt,
                     [&menuItems](int index) { return menuItems[index].icon; });

  companionFrame++;
  drawCompanion(companion.region);

  const char* readLabel = recentBooks.empty() ? "" : tr(STR_READ);
  const auto labels = isCarouselTheme
                          ? mappedInput.mapLabels(readLabel, tr(STR_SELECT), tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT))
                          : mappedInput.mapLabels(readLabel, tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  if (panelHoldsRetainedFrame) {
    // A sleep wake leaves the sleep screen on the panel and skips the clearing
    // pass so resume stays fast, on the assumption the reader repaints next.
    // Landing on home instead, the fast waveform paints over the retained frame
    // without clearing it and the sleep screen ghosts through. HALF_REFRESH
    // requests the resync that clears it; after this the panel is ours and
    // every later paint can stay fast.
    panelHoldsRetainedFrame = false;
    renderer.displayBuffer(HalDisplay::HALF_REFRESH);
  } else {
    displayHomeBuffer();
  }

  // The panel already shows Home, so missing-thumbnail work can start now.
  // loadRecentCovers() requests its own repaint only when artwork changes;
  // repainting the identical first frame cost a full panel refresh.
  if (!recentsLoaded && !recentsLoading) {
    recentsLoading = true;
    loadRecentCovers(metrics.homeCoverHeight);
  }

  if (carouselWarmupPending && !carouselFramesReady) {
    // Resolve any missing cover thumbs first, then warm the carousel snapshot.
    // Cover generation needs more contiguous heap than the frame cache path.
    carouselWarmupPending = false;
    preRenderCarouselFrames();
    if (carouselFramesReady) {
      requestUpdate();
    }
  }
}

void HomeActivity::renderCarouselFrame(int bookIdx, int slotIdx) {
  if (slotIdx < 0 || slotIdx >= kCarouselFrameCount) {
    LOG_ERR("HOME", "carousel: invalid frame slot %d", slotIdx);
    return;
  }
  const uint8_t* frameBuffer = renderer.getFrameBuffer();
  if (!frameBuffer || !gCarouselCache.frames[slotIdx]) return;
  renderCarouselFrameToCurrentBuffer(bookIdx);

  memcpy(gCarouselCache.frames[slotIdx], frameBuffer, renderer.getBufferSize());
  gCarouselCache.frameBookIdx[slotIdx] = bookIdx;
  carouselFrames[slotIdx] = gCarouselCache.frames[slotIdx];
}

void HomeActivity::openHomeBook(const std::string& path) {
  // renderCarouselFrame() uses the same static cache on the render task. Hold
  // its lock while invalidating so a book selection cannot free a destination
  // buffer midway through the snapshot copy.
  {
    RenderLock lock;
    gCarouselCache.invalidate();
    freeCarouselFrames();
  }
  if (Storage.exists(CAROUSEL_CACHE_TMP_PATH)) {
    Storage.remove(CAROUSEL_CACHE_TMP_PATH);
  }
  activityManager.goToSelectedBook(path);
}

void HomeActivity::onMinimalBrowseOpen() {
  if (SETTINGS.isLibraryFileBrowserSwapped()) {
    onLibraryOpen();
  } else {
    onFileBrowserOpen();
  }
}

void HomeActivity::onFileBrowserOpen() { activityManager.goToFileBrowser(); }

void HomeActivity::onContinueReading() {
  if (recentBooks.empty()) return;

  const bool isCarousel =
      static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA_CAROUSEL;
  const int bookIndex = isCarousel ? getHighlightedBookIndex() : 0;
  if (bookIndex >= 0 && bookIndex < static_cast<int>(recentBooks.size())) {
    openHomeBook(recentBooks[bookIndex].path);
  }
}

void HomeActivity::onLibraryOpen() { activityManager.goToLibrary(); }

void HomeActivity::onSettingsOpen() { activityManager.goToSettings(); }

void HomeActivity::onFileTransferOpen() { activityManager.goToFileTransfer(); }

void HomeActivity::onOpdsBrowserOpen() { activityManager.goToBrowser(); }

void HomeActivity::onPluginsOpen() { activityManager.goToPlugins(); }

void HomeActivity::onAo3LibraryOpen() {
  const size_t initialIndex =
      APP_STATE.ao3LibraryReturnIndex >= 0 ? static_cast<size_t>(APP_STATE.ao3LibraryReturnIndex) : 0;
  APP_STATE.ao3LibraryReturnIndex = -1;
  startActivityForResult(std::make_unique<Ao3LibraryActivity>(renderer, mappedInput, initialIndex),
                         [this](const ActivityResult&) { requestUpdate(); });
}

void HomeActivity::onBookFusionOpen() {
  startActivityForResult(std::make_unique<BookFusionSettingsActivity>(renderer, mappedInput),
                         [this](const ActivityResult&) { requestUpdate(); });
}

void HomeActivity::onReadingStatsOpen() {
  if (!SETTINGS.shouldTrackReadingStats()) return;
  const int highlightedBookIdx = getHighlightedBookIndex();
  std::string bookTitle =
      highlightedBookIdx >= 0 ? recentBooks[highlightedBookIdx].title : std::string(tr(STR_READING_STATS));
  const bool hasBookStats =
      highlightedBookIdx >= 0 && (FsHelpers::hasEpubExtension(recentBooks[highlightedBookIdx].path) ||
                                  FsHelpers::hasXtcExtension(recentBooks[highlightedBookIdx].path));
  std::string cachePath = hasBookStats ? getRecentBookCachePath(recentBooks[highlightedBookIdx]) : std::string{};
  const bool showBookStats = !cachePath.empty() && BookStatsTracking::isBookEnabled(cachePath);
  if (!showBookStats) {
    cachePath.clear();
    bookTitle = tr(STR_READING_STATS);
  }
  const BookReadingStats displayBookStats = showBookStats ? currentBookStats : BookReadingStats{};
  const float progress = showBookStats ? currentBookProgressPercent : -1.0f;
  const std::string syncBookPath = showBookStats ? recentBooks[highlightedBookIdx].path : std::string{};
  if (showAllDevicesStats) {
    auto stats = std::make_unique<BookStatsActivity>(renderer, mappedInput, bookTitle, cachePath, displayBookStats,
                                                     progress, false, 0, globalStats, allDevicesGlobalStats, true);
    stats->setSyncBookPath(syncBookPath);
    startActivityForResult(std::move(stats), [this](const ActivityResult& result) {
      mappedInput.suppressNextConfirmRelease();
      const auto* statsResult = std::get_if<ReadingStatsResult>(&result.data);
      if (statsResult && statsResult->changed) {
        globalStats = GlobalReadingStats::load();
        showAllDevicesStats = GlobalReadingStats::hasSyncedStats();
        allDevicesGlobalStats = showAllDevicesStats ? GlobalReadingStats::loadAggregated(globalStats) : globalStats;
        bookStatsCached = false;
        updateHighlightedBookContext();
      }
      requestUpdate();
    });
  } else {
    auto stats = std::make_unique<BookStatsActivity>(renderer, mappedInput, bookTitle, cachePath, displayBookStats,
                                                     progress, false, 0, globalStats, true);
    stats->setSyncBookPath(syncBookPath);
    startActivityForResult(std::move(stats), [this](const ActivityResult& result) {
      mappedInput.suppressNextConfirmRelease();
      const auto* statsResult = std::get_if<ReadingStatsResult>(&result.data);
      if (statsResult && statsResult->changed) {
        globalStats = GlobalReadingStats::load();
        showAllDevicesStats = GlobalReadingStats::hasSyncedStats();
        allDevicesGlobalStats = showAllDevicesStats ? GlobalReadingStats::loadAggregated(globalStats) : globalStats;
        bookStatsCached = false;
        updateHighlightedBookContext();
      }
      requestUpdate();
    });
  }
}

void HomeActivity::onSavedItemsOpen() {
  auto savedItems = makeUniqueNoThrow<SavedItemsHomeActivity>(renderer, mappedInput);
  if (!savedItems) {
    LOG_ERR("HOME", "OOM: saved items activity (%u bytes)", static_cast<unsigned>(sizeof(SavedItemsHomeActivity)));
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(savedItems), [this](const ActivityResult&) { requestUpdate(); });
}

void HomeActivity::drawCompanionColumn(const Rect region, const char* label, const char* sub, const char* quote) const {
  constexpr int PAD = 6;  // bubble inner padding
  constexpr int TAIL_LENGTH = 12;
  constexpr int BUBBLE_GAP = 2;  // between the tail tip and the character's head
  constexpr int LABEL_GAP = 2;
  constexpr int SUBLABEL_GAP = 0;
  constexpr int DESCENDER_ALLOWANCE = 3;
  constexpr int MARGIN = 4;  // keeps the block off the menu pills and the hints
  constexpr int WALK_STEPS = 6;
  constexpr int WALK_TRAVEL = 14;
  constexpr int BOB_HEIGHT = 3;
  constexpr int MAX_SCALE = 4;
  constexpr int MIN_BUBBLE_W = 90;

  const int colX = region.x + MARGIN;
  const int colW = region.width - MARGIN * 2;
  const int colTop = region.y + MARGIN;
  const int colH = region.height - MARGIN * 2;
  if (colW < MIN_BUBBLE_W) return;

  // Small font throughout -- matches the dialogue bubble below, and narrower
  // glyphs mean fewer of the ~50-character quotes need a fourth row, which
  // wrappedText's line cap would otherwise ellipsis away.
  const int labelH = renderer.getTextHeight(SMALL_FONT_ID) + DESCENDER_ALLOWANCE;
  const int subH = renderer.getTextHeight(SMALL_FONT_ID) + DESCENDER_ALLOWANCE;
  const int lineH = renderer.getLineHeight(SMALL_FONT_ID);
  const int textW = colW - PAD * 2;
  const int statusBlock = LABEL_GAP + labelH + SUBLABEL_GAP + (sub[0] != '\0' ? subH : 0);

  // Character scale and bubble line count are chosen together: a fixed
  // scale-1 reservation used to hand the bubble every spare pixel above that
  // floor, which kept the character pinned to its smallest size even on a
  // column with plenty of room to spare, and still didn't leave enough for
  // a full-length quote on the shortest columns. Each candidate scale (large
  // to small) gets scored by how much of the quote it leaves room for --
  // preferring a bigger character is only worth it while at least a couple
  // of lines of dialogue still fit, since a wordless companion isn't the
  // goal either. Capped at 6 lines so a very tall column doesn't stretch the
  // bubble absurdly.
  constexpr int kQuoteMaxLines = 6;
  constexpr int kPreferredMinQuoteLines = 2;
  const int bubbleOverhead = TAIL_LENGTH + BUBBLE_GAP + PAD * 2;

  int scale = 0;
  int maxLines = 0;
  int bestScore = -1;
  for (int candidate = MAX_SCALE; candidate >= 1; candidate--) {
    if (companion::poseWidth(candidate) + WALK_TRAVEL > colW) continue;
    const int characterBlock = companion::poseHeight(candidate) + BOB_HEIGHT;
    if (characterBlock + statusBlock > colH) continue;
    const int bubbleBudget = colH - characterBlock - statusBlock - bubbleOverhead;
    const int candidateMaxLines = std::max(0, std::min(kQuoteMaxLines, bubbleBudget / lineH));
    const int tier = candidateMaxLines >= kPreferredMinQuoteLines ? 2 : (candidateMaxLines >= 1 ? 1 : 0);
    const int score = tier * 100 + candidate;
    if (score > bestScore) {
      bestScore = score;
      scale = candidate;
      maxLines = candidateMaxLines;
    }
  }
  if (scale == 0) return;

  std::vector<std::string> lines;
  if (quote && maxLines > 0) {
    if (renderer.getTextWidth(SMALL_FONT_ID, quote) <= textW) {
      lines.emplace_back(quote);
    } else {
      lines = renderer.wrappedText(SMALL_FONT_ID, quote, textW, maxLines);
    }
  }
  const int bubbleH = lines.empty() ? 0 : static_cast<int>(lines.size()) * lineH + PAD * 2;
  const int bubbleBlock = lines.empty() ? 0 : bubbleH + TAIL_LENGTH + BUBBLE_GAP;

  const int spriteW = companion::poseWidth(scale);
  const int spriteH = companion::poseHeight(scale);
  const int blockH = bubbleBlock + spriteH + BOB_HEIGHT + statusBlock;
  const int blockTop = colTop + (colH - blockH) / 2;

  // Bubble spans the column; the character paces underneath it, centred on the
  // range it walks rather than on its own width so it does not appear to drift.
  if (!lines.empty()) {
    companion::drawSpeechBubble(renderer, colX, blockTop, colW, bubbleH, TAIL_LENGTH, companion::TailSide::Bottom);
    const Rect textBounds{colX + PAD, blockTop, textW, bubbleH};
    int textY = blockTop + PAD;
    for (const auto& line : lines) {
      UITheme::drawCenteredText(renderer, textBounds, SMALL_FONT_ID, textY, line.c_str());
      textY += lineH;
    }
  }

  const uint32_t phase = companionFrame % (WALK_STEPS * 2);
  const bool walkingBack = phase >= WALK_STEPS;
  const uint32_t step = walkingBack ? (WALK_STEPS * 2 - 1 - phase) : phase;
  const int walkX = static_cast<int>(step) * WALK_TRAVEL / (WALK_STEPS - 1);
  const int bob = (companionFrame % 2) ? BOB_HEIGHT : 0;

  const auto id = CompanionTracker::activeId();
  const auto mood = COMPANION.currentMood();
  const bool restless = mood != companion::Mood::Neglected;
  const int laneX = colX + (colW - spriteW - WALK_TRAVEL) / 2;
  const int spriteTop = blockTop + bubbleBlock;
  companion::drawPose(renderer, id, mood, laneX + (restless ? walkX : WALK_TRAVEL / 2),
                      restless ? spriteTop + bob : spriteTop, scale, restless && walkingBack);

  const int labelW = renderer.getTextWidth(SMALL_FONT_ID, label, EpdFontFamily::BOLD);
  const int subW = sub[0] != '\0' ? renderer.getTextWidth(SMALL_FONT_ID, sub) : 0;
  const int labelY = spriteTop + spriteH + BOB_HEIGHT + LABEL_GAP;
  const int centreX = colX + colW / 2;
  renderer.drawText(SMALL_FONT_ID, centreX - labelW / 2, labelY, label, true, EpdFontFamily::BOLD);
  if (subW > 0) {
    renderer.drawText(SMALL_FONT_ID, centreX - subW / 2, labelY + labelH + SUBLABEL_GAP, sub);
  }
}
