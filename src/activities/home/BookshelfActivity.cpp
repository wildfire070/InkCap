#include "BookshelfActivity.h"

#include <Arduino.h>
#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <MemoryBudget.h>

#include <algorithm>

#include "activities/Activity.h"
#include "activities/home/BookActions.h"
#include "activities/home/BookDetailsActivity.h"
#include "activities/home/FileBrowserActionActivity.h"
#include "activities/home/FileBrowserActivity.h"
#include "activities/settings/SettingsActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "Ao3MarkedForLaterStore.h"
#include "CrossPointState.h"
#include "FavouriteBooksStore.h"
#include "components/UIThemeTokens.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "components/icons/listIcons.h"
#include "util/Ao3ArchiveUtils.h"
#include "util/BookMoveUtils.h"

namespace fui = freeink::ui;

namespace {
constexpr fui::ActionId ACTION_TAB = 1;
constexpr fui::ActionId ACTION_ROW = 2;
constexpr fui::ActionId ACTION_FEATURED = 3;
constexpr fui::ActionId ACTION_GRID = 4;
constexpr fui::ActionId ACTION_SELECT_BAR = 5;
constexpr int16_t SELECT_BAR_CANCEL = 0;
constexpr int16_t SELECT_BAR_ADD = 1;
// Registered over the Collections/PinnedSeries grid's own "N / M" page-count
// label (drawCollections()), reusing ACTION_GRID rather than a new handler
// slot -- real cell indices are always >= 0, so a negative sentinel can never
// collide with one; onGridEvent() intercepts it before anything else,
// including the select-mode branch, so it still opens the picker mid-select.
constexpr int16_t GRID_VALUE_JUMP_LETTER = -1;
constexpr int16_t TAB_BAR_HEIGHT = 44;
constexpr int16_t FEATURED_HEIGHT = 140;
constexpr int16_t PREVIEW_HEIGHT = 96;
constexpr int16_t SERIES_HEADER_HEIGHT = 32;
constexpr int16_t PAGE_INDICATOR_HEIGHT = 28;
constexpr int16_t SELECT_BAR_HEIGHT = 56;
constexpr int GRID_COLUMNS = 3;
// drawFeatured() draws at most this many cards in a single row; must match
// exactly what rebuildRows()'s own classify() collects into `featured`, not
// just be >= it -- found via eink-qemu with a 3-pinned-book fixture: the 3rd
// pinned book was collected into `featured` (whose own cap used to be a
// separate, larger "4") but never drawn (drawFeatured() only ever draws
// std::min(count, 2)), and classify() routed it away from spineBooks too,
// so it was invisible on this tab, full stop -- not featured, not listed,
// not tappable from here at all. One shared constant, used by both, so the
// two can't drift apart like this again.
constexpr size_t MAX_FEATURED_SHOWN = 2;
// A trailing, non-content slot on the same TabBarProps row as the real tabs
// (whose own values are plain indices into the tabs vector, 0..size()-1, so
// this sits well outside that range): "Menu" opens a dropdown with Add Tab /
// Browse Files / Settings -- replacing the old direct Files/Settings
// icon-tabs, and folding the add-folder-tab picker in too rather than
// giving it its own tab-bar slot (see drawTabs()'s own comment for why).
constexpr int TAB_VALUE_MENU = 1001;

// Conservative next to upstream's own 2000-book PSRAM-backed cap
// (BookshelfHomeUi::MAX_BOOKS): this list lives in plain heap as
// std::string-holding RecentBook entries, not a packed PSRAM array, and must
// stay safe on non-PSRAM X3/X4 boards too, so a deliberately smaller bound.
constexpr size_t MAX_HOME_BOOKS = 500;
constexpr uint32_t HOME_WALK_MIN_FREE_HEAP = 24576;
constexpr uint32_t HOME_WALK_MIN_MAX_ALLOC_HEAP = 16384;

// A display-name override, not a filename -- generous relative to a real
// series name, no filesystem-length constraint to respect.
constexpr size_t SERIES_NAME_MAX_LENGTH = 96;

// A-Z jump index bucket for one key string: 0 = "#" (digits/symbols, or an
// empty/all-skipped key), 1-26 = A-Z, case-folded. Ported directly from
// girlwithakeyboard/crosspoint-bookshelf's own BookshelfHomeUi::letterSlot()
// (same skip set, same bucketing) -- a leaf classification function with no
// architecture to adapt, unlike how it's actually wired up here.
int letterSlot(const std::string& key) {
  for (const char c : key) {
    if (c == ' ' || c == '"' || c == '\'' || c == '(' || c == '[') continue;
    if (c >= 'a' && c <= 'z') return c - 'a' + 1;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 1;
    return 0;
  }
  return 0;
}

bool bookIsPinned(const std::string& path) {
  const auto& books = RECENT_BOOKS.getBooks();
  const auto it = std::find_if(books.begin(), books.end(), [&path](const RecentBook& b) { return b.path == path; });
  return it != books.end() && it->pinned;
}

// A real cover thumbnail only ever exists for a book RecentBooksStore already
// knows about (opened, pinned, or previously shown in a cover-bearing grid) --
// matching LibraryActivity's own recentBookForPath()/loadGridCover() precedent.
// A book that has never been opened shows the generic placeholder instead,
// the same accepted limitation every other cover-bearing browse screen has.
const RecentBook* recentBookForPath(const std::string& path) {
  const auto& books = RECENT_BOOKS.getBooks();
  const auto it = std::find_if(books.begin(), books.end(), [&path](const RecentBook& b) { return b.path == path; });
  return it == books.end() ? nullptr : &*it;
}

// "4" for a whole-number position, "3.5" for a fractional one -- never rounds,
// so distinct books at e.g. 3.5 and 4.0 never collide onto the same badge
// (the exact bug NextBookFinder's own float-precision series lookup exists to
// avoid, see CLAUDE.md).
std::string formatSeriesPosition(const float position) {
  char buf[16];
  if (position == static_cast<float>(static_cast<int>(position))) {
    snprintf(buf, sizeof(buf), "%d", static_cast<int>(position));
  } else {
    snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(position));
  }
  return buf;
}
}  // namespace

BookshelfActivity::BookshelfActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : Activity("Bookshelf", renderer, mappedInput),
      uiTarget(makeUiTarget(renderer)),
      app(uiTarget, uiTarget.deviceContext()),
      coverCache(renderer) {}

void BookshelfActivity::onEnter() {
  {
    RenderLock lock(*this);
    Activity::onEnter();
    renderer.setOrientation(GfxRenderer::Orientation::Portrait);
    app.setDevice(uiTarget.deviceContext());
    if (RECENT_BOOKS.pruneMissing()) RECENT_BOOKS.saveToFile();
    if (FAVOURITE_BOOKS.pruneMissing()) FAVOURITE_BOOKS.saveToFile();
    if (USER_COLLECTIONS.pruneMissing()) USER_COLLECTIONS.saveToFile();
    applySharedUiTheme(app, uiTarget);
    app.on(ACTION_TAB, &BookshelfActivity::onTabEvent, this);
    app.on(ACTION_ROW, &BookshelfActivity::onRowEvent, this);
    app.on(ACTION_FEATURED, &BookshelfActivity::onFeaturedEvent, this);
    app.on(ACTION_GRID, &BookshelfActivity::onGridEvent, this);
    app.on(ACTION_SELECT_BAR, &BookshelfActivity::onSelectBarEvent, this);
    app.setScreen(&BookshelfActivity::listScreen, this);
  }
  indexReady = false;
  tabs = HOME_TABS.getTabs();
  currentTabIndex = 0;
  rebuildCurrentTabContent();
  requestUpdate();
}

void BookshelfActivity::onExit() {
  Activity::onExit();
  index.close();
}

bool BookshelfActivity::ensureIndexReady() {
  if (indexReady) return true;
  // Phase 1 deliberately does not re-run Library's own scan/progress/cancel
  // flow here -- open the index read-only and, if it is missing or stale,
  // fall back to the Recent tab only. Opening Library once builds/refreshes
  // the index the normal way.
  indexReady = index.open(library::libraryIndexPath());
  return indexReady;
}

void BookshelfActivity::rebuildRows() {
  spineBooks.clear();
  featured.clear();
  previewRow = -1;

  const auto& activeTab = tabs[static_cast<size_t>(currentTabIndex)];
  const auto classify = [this](RecentBook&& book, std::string&& folder) {
    // A pinned/currently-reading book beyond MAX_FEATURED_SHOWN falls through
    // to the regular list instead of being dropped -- still fully visible and
    // tappable there, just not face-out. Up to MAX_PINNED_BOOKS (5) can be
    // pinned at once, well past what any single row of featured cards could
    // show, so this is a real, reachable case, not a defensive-only guard.
    if ((isCurrentlyReading(book.path) || book.pinned) && featured.size() < MAX_FEATURED_SHOWN) {
      featured.push_back(std::move(book));
      return;
    }
    spineBooks.push_back({std::move(book), std::move(folder)});
  };

  if (activeTab.source == HomeTabsStore::Source::Recent) {
    // RECENT_BOOKS.getBooks() is already most-recently-opened-first
    // (addOrUpdateBook() moves the touched entry to the front); classify()'s
    // push_back preserves that order into spineBooks as-is. No re-sort here --
    // an alphabetical std::sort used to run unconditionally on this branch,
    // silently turning "Recently Opened" into an alphabetical list (confirmed
    // live via eink-qemu: a recent.json in Zebra/Yankee/Mango/Apple order
    // rendered as Apple/Mango/Yankee on screen) -- the exact opposite of what
    // this class's own doc comment promises ("RecentBooksStore's own
    // chronological list") and of every other Recently-Opened/Recently-Read
    // view in this codebase (e.g. LibraryActivity's Sort::RecentlyRead, which
    // reads recentHistoryRow() in store order, never re-sorts by title).
    for (const auto& recent : RECENT_BOOKS.getBooks()) classify(RecentBook(recent), std::string());
  } else if (ensureIndexReady()) {
    if (!MemoryBudget::hasHeap(MemoryBudget::snapshot(), HOME_WALK_MIN_FREE_HEAP, HOME_WALK_MIN_MAX_ALLOC_HEAP)) {
      LOG_ERR("BOOKSHELF", "Skipping Home walk: heap too tight");
    } else {
      folderOffsets = makeUniqueNoThrow<uint32_t[]>(library::LibraryIndexFile::FOLDER_CHECKPOINT_COUNT);
      if (folderOffsets && index.buildFolderCheckpoints(folderOffsets.get(), folderStride)) {
        const uint16_t total = index.bookCount();
        std::string title;
        std::string author;
        for (uint16_t row = 0; row < total && spineBooks.size() + featured.size() < MAX_HOME_BOOKS; ++row) {
          if ((row & 31) == 31) delay(1);
          const uint16_t ordinal = index.ordinalForRow(library::SortOrder::TitleAsc, row);
          library::ClixRecord record{};
          if (ordinal == UINT16_MAX || !index.readRecord(ordinal, record)) continue;
          if (!index.readPath(record, pathScratch, folderOffsets.get(), folderStride)) continue;
          if (pathScratch.size() < 2 || pathScratch[0] != '/') continue;
          const size_t secondSlash = pathScratch.find('/', 1);
          if (secondSlash == std::string::npos) continue;  // book sits at the card root: no shelf for it yet
          std::string folder = pathScratch.substr(1, secondSlash - 1);
          if (folder.empty() || folder.front() == '.') continue;
          if (activeTab.source == HomeTabsStore::Source::Folder && folder != activeTab.folder) continue;
          // The index can be stale (a book deleted/renamed/moved since the last
          // library scan -- invalidateLibraryIndex() only sets a dirty flag,
          // it doesn't rebuild on the spot, and ensureIndexReady() never
          // re-checks that flag once already open, unlike LibraryActivity's
          // own refreshIndexIfNeeded()). Confirmed live: deleting a book from
          // this very tab's own long-press menu left it still listed here,
          // tappable, until this activity was torn down and re-entered.
          // Matches NextBookFinder::findNextInSeries()'s identical fix for
          // the same class of bug.
          if (!Storage.exists(pathScratch.c_str())) continue;
          if (!index.readDisplayText(record, title, author)) continue;
          RecentBook book;
          book.path = pathScratch;
          book.title = title;
          book.author = author;
          book.pinned = bookIsPinned(pathScratch);
          classify(std::move(book), std::move(folder));
        }
        // Rows were collected in title order; a stable sort by folder groups them
        // into folder-contiguous runs (for provideRow()'s section headings) while
        // preserving title order within each folder.
        std::stable_sort(spineBooks.begin(), spineBooks.end(),
                         [](const ShelfRow& a, const ShelfRow& b) { return a.folder < b.folder; });
      } else {
        folderOffsets.reset();
        LOG_ERR("BOOKSHELF", "Cannot prepare folder lookup; Home tab stays empty");
      }
    }
  }

  coverCache.invalidate();
  if (!featured.empty()) coverCache.begin();
}

void BookshelfActivity::rebuildSeriesGroups() {
  seriesGroups.clear();
  openSeriesGroup = -1;
  // switchTab() already resets gridPage alongside openSeriesGroup when the
  // user explicitly switches tabs; this function can also run for the
  // CURRENT tab without going through switchTab() at all (deleteTab() on the
  // active Collections tab, or the active tab shifting when an earlier tab is
  // deleted) -- reset it here too so a stale page number from whatever this
  // tab showed before can't carry over (drawCollections()'s own clamp keeps
  // it in range either way, but a fresh rebuild should start at page 1, not
  // wherever the previous content happened to leave gridPage).
  gridPage = 0;
  coverCache.invalidate();

  // User collections always show (unlike series stacking below, never gated
  // behind SETTINGS.seriesCollections, and never dependent on the library
  // index -- membership is the persisted path list itself, and
  // RECENT_BOOKS.getDataFromBook() resolves title/author the same cheap,
  // cached-only way BookActions.cpp already does for an arbitrary path).
  // Placed first so they always appear ahead of series stacks in the grid,
  // matching upstream's own group numbering ([folders][mine][series]).
  size_t collectionBookBudget = MAX_HOME_BOOKS;
  for (const auto& c : USER_COLLECTIONS.getCollections()) {
    SeriesGroup group{c.name, c.name, {}, {}, /*isUserCollection=*/true};
    for (const auto& path : c.paths) {
      if (collectionBookBudget == 0) break;
      if (!Storage.exists(path.c_str())) continue;  // same stale-index guard as every other walk in this file
      RecentBook book = RECENT_BOOKS.getDataFromBook(path);
      book.pinned = bookIsPinned(path);
      group.books.push_back(std::move(book));
      group.positionLabels.emplace_back();  // no series position for a user collection
      --collectionBookBudget;
    }
    seriesGroups.push_back(std::move(group));
  }

  if (SETTINGS.seriesCollections && ensureIndexReady()) {
    if (!MemoryBudget::hasHeap(MemoryBudget::snapshot(), HOME_WALK_MIN_FREE_HEAP, HOME_WALK_MIN_MAX_ALLOC_HEAP)) {
      LOG_ERR("BOOKSHELF", "Skipping Collections walk: heap too tight");
    } else {
      struct Candidate {
        std::string series;
        RecentBook book;
        float position = 0.0f;
        bool hasPosition = false;
      };
      std::vector<Candidate> candidates;

      // Same bounded-walk setup rebuildRows()/availableFoldersForNewTab() already
      // use: without it, readPath()'s 2-arg overload rescans the folder table
      // from folder 0 on every single call, making this whole loop's path-
      // resolution cost scale with folderCount per candidate instead of a small,
      // checkpoint-bounded constant -- real on a library with many folders and
      // many series books, not just theoretical (found via a full source read of
      // LibraryIndexFile.cpp, not assumed). Falls back to the unbounded 2-arg
      // call only if checkpoints can't be built at all (e.g. no folders).
      auto folderCheckpointOffsets = makeUniqueNoThrow<uint32_t[]>(library::LibraryIndexFile::FOLDER_CHECKPOINT_COUNT);
      uint16_t folderCheckpointStride = 0;
      const bool haveFolderCheckpoints =
          folderCheckpointOffsets && index.buildFolderCheckpoints(folderCheckpointOffsets.get(), folderCheckpointStride);

      const uint16_t total = index.bookCount();
      std::string title;
      std::string author;
      std::string seriesScratch;
      for (uint16_t row = 0; row < total && candidates.size() < MAX_HOME_BOOKS; ++row) {
        if ((row & 31) == 31) delay(1);
        const uint16_t ordinal = index.ordinalForRow(library::SortOrder::SeriesAsc, row);
        library::ClixRecord record{};
        if (ordinal == UINT16_MAX || !index.readRecord(ordinal, record)) continue;
        if (!index.readSeries(record, seriesScratch) || seriesScratch.empty()) continue;
        const bool pathOk =
            haveFolderCheckpoints
                ? index.readPath(record, pathScratch, folderCheckpointOffsets.get(), folderCheckpointStride)
                : index.readPath(record, pathScratch);
        if (!pathOk) continue;
        // Same stale-index guard as rebuildRows() -- see its own comment for why.
        if (!Storage.exists(pathScratch.c_str())) continue;
        if (!index.readDisplayText(record, title, author)) continue;
        uint32_t positionBits = library::CLIX_UNKNOWN_SERIES_POSITION;
        const bool hasPosition =
            index.readSeriesPosition(record, positionBits) && positionBits != library::CLIX_UNKNOWN_SERIES_POSITION;
        RecentBook book;
        book.path = pathScratch;
        book.title = title;
        book.author = author;
        book.pinned = bookIsPinned(pathScratch);
        candidates.push_back({seriesScratch, std::move(book),
                              hasPosition ? library::decodeSeriesPosition(positionBits) : 0.0f, hasPosition});
      }

      // Sort once by (series, known-position-first, position-or-title); a single
      // contiguous-run pass below then builds each group in its final book order,
      // the same stable-sort-then-boundary-detect trick rebuildRows() already uses
      // for folder sections. Built into its own vector, not straight into
      // seriesGroups, so the 2+-book threshold and alpha sort just below only
      // ever touch series stacks -- the user collections already appended above
      // must never be dropped for being small, nor reordered away from their
      // creation order.
      std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        if (a.series != b.series) return a.series < b.series;
        if (a.hasPosition != b.hasPosition) return a.hasPosition > b.hasPosition;
        if (a.hasPosition) return a.position < b.position;
        return a.book.title < b.book.title;
      });
      std::vector<SeriesGroup> seriesOnly;
      for (auto& c : candidates) {
        if (seriesOnly.empty() || seriesOnly.back().name != c.series) {
          seriesOnly.push_back(SeriesGroup{c.series, SERIES_NAME_OVERRIDES.displayNameFor(c.series), {}, {}});
        }
        seriesOnly.back().positionLabels.push_back(c.hasPosition ? formatSeriesPosition(c.position) : std::string());
        seriesOnly.back().books.push_back(std::move(c.book));
      }
      seriesOnly.erase(
          std::remove_if(seriesOnly.begin(), seriesOnly.end(), [](const SeriesGroup& g) { return g.books.size() < 2; }),
          seriesOnly.end());
      std::sort(seriesOnly.begin(), seriesOnly.end(),
               [](const SeriesGroup& a, const SeriesGroup& b) { return a.name < b.name; });
      seriesGroups.insert(seriesGroups.end(), std::make_move_iterator(seriesOnly.begin()),
                          std::make_move_iterator(seriesOnly.end()));
    }
  }

  coverCache.invalidate();
  if (!seriesGroups.empty()) coverCache.begin();
}

// A pinned series (HomeTabsStore::Source::PinnedSeries): the exact same
// drill-down a Collections stack opens into, just permanently -- seriesGroups
// ends up holding exactly one group, with openSeriesGroup forced to 0, so
// drawCollections()/handleGridTap()/handleGridLongPress() all work unchanged
// (none of them special-case where openSeriesGroup>=0 came from). Left empty
// (openSeriesGroup stays -1) if the series was renamed or shrank below 2
// books since it was pinned -- drawCollections()'s own gridItemCount()==0
// branch already shows STR_COLLECTIONS_EMPTY for that, same as a real
// Collections tab with no qualifying series at all.
//
// displayName is the caller's already-resolved tabLabel(t) for this tab, not
// re-derived here from SERIES_NAME_OVERRIDES directly -- confirmed live via
// eink-qemu that these can disagree: a PinnedSeries tab's own rename (long-
// press the tab itself) only ever set TabDef::name, while this function used
// to always show SERIES_NAME_OVERRIDES.displayNameFor(seriesKey) regardless,
// so the drill-down header kept showing the OLD/series-level name even after
// the tab bar correctly showed the new one. A pinned tab has no stack tile of
// its own to long-press (see showStackMenu()'s comment), so the series-level
// rename can only ever come from the real Collections tab elsewhere -- using
// tabLabel()'s own name-then-series-override priority here picks up either
// kind of rename correctly, the same single source of truth the tab bar uses.
void BookshelfActivity::rebuildSingleSeriesGroup(const std::string& seriesKey, const std::string& displayName) {
  seriesGroups.clear();
  openSeriesGroup = -1;
  // Same reasoning as rebuildSeriesGroups()'s identical reset -- this can also
  // run for the current tab without going through switchTab() at all (e.g.
  // promptRenameTab() rebuilding the active PinnedSeries tab in place).
  gridPage = 0;
  coverCache.invalidate();
  if (seriesKey.empty() || !ensureIndexReady()) return;
  if (!MemoryBudget::hasHeap(MemoryBudget::snapshot(), HOME_WALK_MIN_FREE_HEAP, HOME_WALK_MIN_MAX_ALLOC_HEAP)) {
    LOG_ERR("BOOKSHELF", "Skipping pinned-series walk: heap too tight");
    return;
  }

  struct Candidate {
    RecentBook book;
    float position = 0.0f;
    bool hasPosition = false;
  };
  std::vector<Candidate> candidates;

  // Same bounded-walk setup as rebuildSeriesGroups() -- the series filter
  // above keeps this one small in practice (one series' worth of books, not
  // the whole library), but there's no reason to pay readPath()'s unbounded
  // from-folder-0 rescan here either when the cheap checkpoint table is
  // already the established way to avoid it.
  auto folderCheckpointOffsets = makeUniqueNoThrow<uint32_t[]>(library::LibraryIndexFile::FOLDER_CHECKPOINT_COUNT);
  uint16_t folderCheckpointStride = 0;
  const bool haveFolderCheckpoints =
      folderCheckpointOffsets && index.buildFolderCheckpoints(folderCheckpointOffsets.get(), folderCheckpointStride);

  const uint16_t total = index.bookCount();
  std::string title;
  std::string author;
  std::string seriesScratch;
  for (uint16_t row = 0; row < total && candidates.size() < MAX_HOME_BOOKS; ++row) {
    if ((row & 31) == 31) delay(1);
    const uint16_t ordinal = index.ordinalForRow(library::SortOrder::SeriesAsc, row);
    library::ClixRecord record{};
    if (ordinal == UINT16_MAX || !index.readRecord(ordinal, record)) continue;
    if (!index.readSeries(record, seriesScratch) || seriesScratch != seriesKey) continue;
    const bool pathOk = haveFolderCheckpoints
                            ? index.readPath(record, pathScratch, folderCheckpointOffsets.get(), folderCheckpointStride)
                            : index.readPath(record, pathScratch);
    if (!pathOk) continue;
    // Same stale-index guard as rebuildRows()/rebuildSeriesGroups() -- see
    // the former's own comment for why.
    if (!Storage.exists(pathScratch.c_str())) continue;
    if (!index.readDisplayText(record, title, author)) continue;
    uint32_t positionBits = library::CLIX_UNKNOWN_SERIES_POSITION;
    const bool hasPosition =
        index.readSeriesPosition(record, positionBits) && positionBits != library::CLIX_UNKNOWN_SERIES_POSITION;
    RecentBook book;
    book.path = pathScratch;
    book.title = title;
    book.author = author;
    book.pinned = bookIsPinned(pathScratch);
    candidates.push_back({std::move(book), hasPosition ? library::decodeSeriesPosition(positionBits) : 0.0f,
                          hasPosition});
  }
  if (candidates.size() < 2) return;

  std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
    if (a.hasPosition != b.hasPosition) return a.hasPosition > b.hasPosition;
    if (a.hasPosition) return a.position < b.position;
    return a.book.title < b.book.title;
  });

  SeriesGroup group{seriesKey, displayName, {}, {}};
  for (auto& c : candidates) {
    group.positionLabels.push_back(c.hasPosition ? formatSeriesPosition(c.position) : std::string());
    group.books.push_back(std::move(c.book));
  }
  seriesGroups.push_back(std::move(group));
  openSeriesGroup = 0;

  coverCache.invalidate();
  coverCache.begin();
}

void BookshelfActivity::rebuildCurrentTabContent() {
  const auto& t = tabs[static_cast<size_t>(currentTabIndex)];
  switch (t.source) {
    case HomeTabsStore::Source::Collections:
      rebuildSeriesGroups();
      break;
    case HomeTabsStore::Source::PinnedSeries:
      rebuildSingleSeriesGroup(t.series, tabLabel(t));
      break;
    case HomeTabsStore::Source::Home:
    case HomeTabsStore::Source::Recent:
    case HomeTabsStore::Source::Folder:
      rebuildRows();
      break;
  }
}

bool BookshelfActivity::readRow(const int row, RecentBook& out) {
  if (row < 0 || row >= static_cast<int>(spineBooks.size())) return false;
  out = spineBooks[static_cast<size_t>(row)].book;
  return true;
}

bool BookshelfActivity::isPinned(const std::string& path) { return bookIsPinned(path); }

bool BookshelfActivity::isCurrentlyReading(const std::string& path) const {
  const auto& books = RECENT_BOOKS.getBooks();
  return !books.empty() && books.front().path == path;
}

void BookshelfActivity::switchTab(const int index) {
  if (index < 0 || index >= static_cast<int>(tabs.size()) || index == currentTabIndex) return;
  currentTabIndex = index;
  selection = 0;
  topIndex = 0;
  showSelection = false;
  openSeriesGroup = -1;
  gridPage = 0;
  // A selection only makes sense against whatever content the user was
  // looking at when they entered select mode -- switching away from it would
  // otherwise leave a stale selectedPaths list the new tab's own content has
  // no visible relationship to.
  if (selectMode) endSelectMode();
  rebuildCurrentTabContent();
  requestUpdate();
}

void BookshelfActivity::openBook(const std::string& path) {
  app.clearTapFlash();
  index.close();
  indexReady = false;
  activityManager.goToReader(path);
}

void BookshelfActivity::handleFeaturedTap(const int featuredIndex) {
  if (featuredIndex < 0 || featuredIndex >= static_cast<int>(featured.size())) return;
  openBook(featured[static_cast<size_t>(featuredIndex)].path);
}

void BookshelfActivity::handleRowTap(const int row) {
  RecentBook book;
  if (!readRow(row, book)) return;
  if (previewRow == row) {
    openBook(book.path);
    return;
  }
  previewRow = row;
  previewPath = book.path;
  previewTitle = book.title;
  previewAuthor = book.author;
  requestUpdate();
}

void BookshelfActivity::reloadAfterBookAction() {
  // Reachable from a Collections/PinnedSeries drill-down's own long-press too
  // (handleGridLongPress() -> showBookActionMenu()), not just a Spines row --
  // a blind rebuildRows() there would leave seriesGroups/openSeriesGroup
  // stale (drawCollections() reads those, never spineBooks/featured) until
  // the tab was re-entered. rebuildCurrentTabContent() dispatches correctly
  // either way.
  rebuildCurrentTabContent();
  requestUpdate();
}

void BookshelfActivity::openFileBrowser() { activityManager.goToFileBrowser(); }

void BookshelfActivity::showBookActionMenu(const std::string& path, const std::string& title, const bool isRecent) {
  auto items = BookActions::buildBookActionItems(path, isRecent);
  items.insert(items.begin(), {FileBrowserAction::Rename, StrId::STR_RENAME});
  if (BookActions::canSendNearby(path)) {
    items.push_back({FileBrowserAction::SendNearby, StrId::STR_SEND_NEARBY_BOOK});
  }
  // Available from every caller of this menu (a plain row, a featured card,
  // or a book inside a Collections/PinnedSeries drill-down) -- any book can
  // be added to a user collection or put into select mode, matching
  // upstream's own book-menu shape exactly. Remove from Collection only
  // applies to the one case where the book is currently shown BECAUSE it's
  // in a user collection's own drill-down (never the stacks grid itself,
  // which has no book long-press at all, and never a series drill-down,
  // which has nothing to remove it from). Captured now, not re-derived
  // inside the result callback below, in case tab/drill-down state has since
  // moved on by the time the user actually picks an action.
  items.push_back({FileBrowserAction::AddToCollection, StrId::STR_ADD_TO_COLLECTION});
  items.push_back({FileBrowserAction::SelectBooks, StrId::STR_SELECT_BOOKS});
  std::string drillDownCollectionName;
  if (openSeriesGroup >= 0 && openSeriesGroup < static_cast<int>(seriesGroups.size()) &&
      seriesGroups[static_cast<size_t>(openSeriesGroup)].isUserCollection) {
    drillDownCollectionName = seriesGroups[static_cast<size_t>(openSeriesGroup)].name;
    items.push_back({FileBrowserAction::RemoveFromCollection, StrId::STR_REMOVE_FROM_COLLECTION});
  }
  startActivityForResult(
      makeUniqueNoThrow<FileBrowserActionActivity>(renderer, mappedInput, title, std::move(items)),
      [this, path, title, drillDownCollectionName](const ActivityResult& result) {
        RenderLock lock;
        if (result.isCancelled) {
          requestUpdate();
          return;
        }
        const auto* actionResult = std::get_if<FileBrowserActionResult>(&result.data);
        if (!actionResult) {
          LOG_ERR("BOOKSHELF", "Book action result missing");
          requestUpdate();
          return;
        }
        if (BookActions::handleBookAction(*this, renderer, mappedInput,
                                          static_cast<FileBrowserAction>(actionResult->action), path, title,
                                          [this] { reloadAfterBookAction(); })) {
          return;
        }
#pragma GCC diagnostic push
#pragma GCC diagnostic error "-Wswitch"
        switch (static_cast<FileBrowserAction>(actionResult->action)) {
          case FileBrowserAction::Rename:
            BookActions::promptRenameFile(*this, renderer, mappedInput, path,
                                          [this](const std::string&) { reloadAfterBookAction(); });
            return;
          case FileBrowserAction::Delete:
            startActivityForResult(
                makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, std::string(tr(STR_DELETE_ITEM_CONFIRM)),
                                                        title),
                [this, path](const ActivityResult& confirmation) {
                  RenderLock innerLock;
                  if (!confirmation.isCancelled) {
                    // BookActions::deleteFile(), not a hand-rolled subset of its
                    // own steps -- FileBrowserActivity::promptDeleteFile()'s
                    // identical case routes through this same shared helper,
                    // which also clears SyncPending/BookSyncFile/ImageFolderIndex/
                    // sdFontSystem state for the deleted path on top of the
                    // remove+invalidateLibraryIndex+clearFileMetadata sequence
                    // this case used to inline (and only that subset of).
                    if (BookActions::deleteFile(path)) RECENT_BOOKS.removeByPath(path);
                  }
                  reloadAfterBookAction();
                });
            return;
          case FileBrowserAction::BookInfo:
            startActivityForResult(
                makeUniqueNoThrow<BookDetailsActivity>(renderer, mappedInput, path, "", "", false, false),
                [this](const ActivityResult&) { reloadAfterBookAction(); });
            return;
          case FileBrowserAction::PinToHome:
            if (!RECENT_BOOKS.setPinned(path, true)) {
              RenderLock toastLock(*this);
              BookActions::drawToast(renderer, tr(STR_PIN_LIMIT_REACHED));
            }
            reloadAfterBookAction();
            return;
          case FileBrowserAction::UnpinFromHome:
            RECENT_BOOKS.setPinned(path, false);
            reloadAfterBookAction();
            return;
          case FileBrowserAction::RemoveFromRecents:
            // Confirmed first, matching LibraryActivity::promptRemoveBook()'s
            // identical case exactly -- this used to be an instant, silent
            // removal with no confirmation of any kind, unlike every other
            // reachable caller of this same action.
            startActivityForResult(
                makeUniqueNoThrow<ConfirmationActivity>(
                    renderer, mappedInput, std::string(tr(STR_REMOVE_FROM_RECENTS_ACTION)) + "?", title),
                [this, path](const ActivityResult& confirmation) {
                  RenderLock innerLock;
                  if (!confirmation.isCancelled && RECENT_BOOKS.removeByPath(path)) {
                    reloadAfterBookAction();
                  }
                });
            return;
          case FileBrowserAction::ToggleCompleted: {
            auto applyToggle = [this, path, title](const bool allowMove) {
              bool completed = false;
              BookActions::toggleBookCompleted(path, title, completed, allowMove);
              reloadAfterBookAction();
            };
            // Finishing a book with "Move Finished Books to Archive Folder" on
            // asks first; declining still marks it finished and leaves the
            // file where it is. Matches FileBrowserActivity's/LibraryActivity's
            // identical gate exactly -- missing here, this case used to pass
            // allowMove=true unconditionally, silently moving the file with no
            // confirmation whenever that setting was on.
            if (BookActions::completingWouldArchive(path)) {
              startActivityForResult(
                  makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, std::string(tr(STR_ARCHIVE_PROMPT_TITLE)),
                                                          std::string(tr(STR_ARCHIVE_PROMPT_BODY))),
                  [applyToggle](const ActivityResult& confirmation) {
                    RenderLock innerLock;
                    applyToggle(!confirmation.isCancelled);
                  });
              return;
            }
            // Symmetric direction: un-finishing a book already in /Archive asks before moving it back out.
            if (BookActions::uncompletingWouldRestore(path)) {
              startActivityForResult(
                  makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, std::string(tr(STR_RESTORE_TITLE)),
                                                          std::string(tr(STR_RESTORE_BODY))),
                  [applyToggle](const ActivityResult& confirmation) {
                    RenderLock innerLock;
                    applyToggle(!confirmation.isCancelled);
                  });
              return;
            }
            applyToggle(true);
            return;
          }
          case FileBrowserAction::SyncProgress: {
            // No reload after: every successful path inside syncProgress()
            // navigates away from this activity entirely (a network reboot
            // for EPUB, a replaced StatsUploadActivity for XTC, or Settings
            // for missing credentials) -- matching HomeActivity's own
            // identical SyncProgress handler, which does the same. Only the
            // early error returns (unsupported file, OOM, failed save) stay
            // here, and those already draw their own toast internally.
            PendingOverlayResume resume;
            resume.origin = PendingOverlayOrigin::Home;
            BookActions::syncProgress(renderer, mappedInput, path, std::move(resume));
            return;
          }
          case FileBrowserAction::SendNearby:
            activityManager.goToNearbyBookSend(path, false);
            return;
          case FileBrowserAction::MarkForLater: {
            const RecentBook data = RECENT_BOOKS.getDataFromBook(path);
            AO3_MARKED_FOR_LATER_STORE.addBook(path, data.title, data.author);
            reloadAfterBookAction();
            return;
          }
          case FileBrowserAction::UnmarkForLater:
            AO3_MARKED_FOR_LATER_STORE.removeByPath(path);
            reloadAfterBookAction();
            return;
          case FileBrowserAction::ArchiveFic: {
            // Archiving moves the file out of its current folder -- less
            // casually reversible than Restore, so confirm first, same as
            // FileBrowserActivity's identical case.
            const RecentBook data = RECENT_BOOKS.getDataFromBook(path);
            startActivityForResult(
                makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, std::string(tr(STR_ARCHIVE_PROMPT_TITLE)),
                                                        std::string(tr(STR_ARCHIVE_PROMPT_BODY))),
                [this, path, data](const ActivityResult& confirmation) {
                  RenderLock innerLock;
                  if (!confirmation.isCancelled) {
                    if (Ao3ArchiveUtils::archiveFic(path, data.title, data.author).empty()) {
                      BookActions::drawToast(renderer, tr(STR_ERROR_GENERAL_FAILURE));
                    }
                  }
                  reloadAfterBookAction();
                });
            return;
          }
          case FileBrowserAction::RestoreFic:
            startActivityForResult(
                makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, std::string(tr(STR_RESTORE_TITLE)),
                                                        std::string(tr(STR_RESTORE_BODY))),
                [this, path](const ActivityResult& confirmation) {
                  RenderLock innerLock;
                  if (!confirmation.isCancelled) {
                    bool reindexFailed = false;
                    if (Ao3ArchiveUtils::restoreFic(path, &reindexFailed).empty()) {
                      BookActions::drawToast(renderer, tr(STR_ERROR_GENERAL_FAILURE));
                    } else if (reindexFailed) {
                      // The move succeeded -- the fic really is back -- but the
                      // re-scrape failed for some other reason (OOM, corrupt
                      // epub, etc.). Surfaced distinctly from a move failure,
                      // same alert FileBrowserActivity's identical case shows.
                      const size_t lastSlash = path.rfind('/');
                      const std::string fileName = lastSlash != std::string::npos ? path.substr(lastSlash + 1) : path;
                      snprintf(APP_STATE.pendingAlertTitle, sizeof(APP_STATE.pendingAlertTitle), "%s",
                              tr(STR_RESTORE_REINDEX_FAILED_TITLE));
                      snprintf(APP_STATE.pendingAlertBody, sizeof(APP_STATE.pendingAlertBody),
                              tr(STR_RESTORE_REINDEX_FAILED_BODY), fileName.c_str());
                      APP_STATE.pendingAlertGoHomeOnBack.store(false, std::memory_order_relaxed);
                      APP_STATE.hasPendingAlert.store(true, std::memory_order_release);
                    }
                  }
                  reloadAfterBookAction();
                });
            return;
          case FileBrowserAction::ArchiveBook:
            // Standalone action, independent of Mark as Finished -- same
            // confirmation as ArchiveFic above, since moving the file out of
            // its current folder is equally not casually reversible.
            startActivityForResult(
                makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, std::string(tr(STR_ARCHIVE_PROMPT_TITLE)),
                                                        std::string(tr(STR_ARCHIVE_PROMPT_BODY))),
                [this, path](const ActivityResult& confirmation) {
                  RenderLock innerLock;
                  if (!confirmation.isCancelled) {
                    const std::string newPath = BookMoveUtils::archiveBook(path);
                    if (newPath.empty()) {
                      BookActions::drawToast(renderer, tr(STR_ERROR_GENERAL_FAILURE));
                    } else {
                      // Two-way sync: archiving also marks the book Finished,
                      // silently -- confirming the archive itself is the only
                      // prompt this needs, same as FileBrowserActivity's case.
                      BookActions::setBookCompletedOnDisk(newPath, true);
                    }
                  }
                  reloadAfterBookAction();
                });
            return;
          case FileBrowserAction::RestoreBook:
            startActivityForResult(
                makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, std::string(tr(STR_RESTORE_TITLE)),
                                                        std::string(tr(STR_RESTORE_BODY))),
                [this, path](const ActivityResult& confirmation) {
                  RenderLock innerLock;
                  if (!confirmation.isCancelled) {
                    const std::string newPath = BookMoveUtils::restoreBook(path);
                    if (newPath.empty()) {
                      BookActions::drawToast(renderer, tr(STR_ERROR_GENERAL_FAILURE));
                    } else {
                      // Two-way sync: restoring also marks the book Unfinished, silently.
                      BookActions::setBookCompletedOnDisk(newPath, false);
                    }
                  }
                  reloadAfterBookAction();
                });
            return;
          case FileBrowserAction::AddToCollection:
            showAddToCollectionPicker({path});
            return;
          case FileBrowserAction::SelectBooks:
            startSelectMode(path);
            return;
          case FileBrowserAction::RemoveFromCollection:
            // drillDownCollectionName was only ever set (and this item only
            // ever offered) when the menu was opened from inside that exact
            // collection's own drill-down -- see showBookActionMenu()'s own
            // comment for why it's captured up front rather than re-derived.
            if (!drillDownCollectionName.empty()) {
              USER_COLLECTIONS.removeBook(drillDownCollectionName, path);
            }
            reloadAfterBookAction();
            return;
          case FileBrowserAction::ToggleBookStatsTracking:
          case FileBrowserAction::ReadingStats:
          case FileBrowserAction::DeleteCache:
          case FileBrowserAction::DeleteStats:
          case FileBrowserAction::EpubRenderMode:
          case FileBrowserAction::ResetReaderSettings:
            // Structurally unreachable here: BookActions::handleBookAction()
            // above already owns every one of these and always returns true
            // for them, so the switch never actually sees them. Kept only to
            // satisfy -Wswitch's exhaustiveness check.
            reloadAfterBookAction();
            return;
          case FileBrowserAction::PinFavorite:
          case FileBrowserAction::UnpinFavorite:
          case FileBrowserAction::PinBootFavorite:
          case FileBrowserAction::UnpinBootFavorite:
          case FileBrowserAction::UploadFolderProgress:
          case FileBrowserAction::SetSleepFolder:
          case FileBrowserAction::ClearSleepFolder:
          case FileBrowserAction::ViewBookmarks:
          case FileBrowserAction::ViewClippings:
          case FileBrowserAction::DeleteBookmarks:
          case FileBrowserAction::DeleteClippings:
            // Structurally unreachable from buildBookActionItems() for a real
            // book -- handled the same way LibraryActivity's own menu does.
            return;
        }
#pragma GCC diagnostic pop
      });
}

void BookshelfActivity::loop() {
  if (RenderLock::peek()) return;
  RenderLock lock(RenderLock::Mode::Try);
  if (!lock.ownsLock()) return;
  if (optionsPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return;
  const auto activeSource = tabs[static_cast<size_t>(currentTabIndex)].source;
  if (activeSource == HomeTabsStore::Source::Collections || activeSource == HomeTabsStore::Source::PinnedSeries) {
    // The grid's own scroll indicator draws no touch target of its own (it's
    // purely a visual cue), so a swipe is the only way a touch-only device
    // reaches a later page -- matching HomeActivity's own paginated-menu
    // swipe convention. Checked (and consumed, by returning) before routing
    // the same gesture's touch-up to app.route(), so a swipe never also
    // fires a tap on whatever cell its release point lands on.
    const auto swipe = mappedInput.wasSwipe();
    if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Down) {
      handleGridSwipe(swipe);
      return;
    }
  } else {
    // Same reasoning as the grid branch above, for the plain spine list
    // (Home/Recent/Folder): screen.list()'s own overflow scroll indicator is
    // a visual cue only, with no touch target of its own -- swiping is the
    // only way to reach rows past the first screenful, matching
    // LibraryActivity's own identical swipe-then-listNav.scrollBy() pattern.
    // This was simply never wired up here at all -- confirmed live via
    // eink-qemu with an 18-book Recent list: the first ~10 rows rendered
    // (with the scroll indicator correctly showing more below), but
    // swipe:up produced a byte-identical screenshot, not a scroll, leaving
    // every row past the first screenful permanently unreachable on any
    // Home/Recent/Folder tab with more books than fit one screen.
    const auto swipe = mappedInput.wasSwipe();
    if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Down) {
      listNav.top = topIndex;
      const int page = listNav.pageRowsFor(rowCount());
      listNav.scrollBy(swipe == MappedInputManager::SwipeDir::Up ? page : -page, rowCount());
      topIndex = listNav.top;
      requestUpdate();
      return;
    }
  }
  fui::ActionEvent event{};
  const auto snapshot = touchSnapshotFrom(mappedInput);
  if (snapshot.touchPressed || snapshot.touchReleased || snapshot.touchHeld) {
    app.route(snapshot);
  }
}

void BookshelfActivity::render(RenderLock&&) {
  if (optionsPopup.processRender(renderer, mappedInput)) return;
  renderer.clearScreen();
  app.render();
  renderer.displayBuffer();
}

void BookshelfActivity::listScreen(UiApp::ScreenType& screen, void* user) {
  static_cast<BookshelfActivity*>(user)->buildScreen(screen);
}

void BookshelfActivity::onTabEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<BookshelfActivity*>(user);
  // The FreeInkUI tap-flash feedback (a brief "focused" gray acknowledgment
  // on whatever was just tapped) outranks TabBarProps::tabStyles.selected in
  // StyleSet::resolve()'s state priority (Active > Focused > Selected), and
  // nothing else triggers a second repaint to let the flash's own 2-tick
  // countdown clear it -- so without this, switching to (or long-pressing,
  // or backing out of a drill-down on) a tab leaves it showing no selected
  // pill at all, indefinitely, until some unrelated interaction happens to
  // repaint again (found via eink-qemu, not assumed). openBook() already
  // calls this same escape hatch when leaving for the reader; a tab tap
  // never leaves this activity, but the tapped tab is exactly the one whose
  // own styling the flash would otherwise mask.
  self->app.clearTapFlash();
  if (event.value == TAB_VALUE_MENU) {
    self->showNavMenu();
    return;
  }
  const int index = event.value;
  if (index < 0 || index >= static_cast<int>(self->tabs.size())) return;
  if (event.longPress) {
    self->showTabEditor(index);
    return;
  }
  const auto& t = self->tabs[static_cast<size_t>(index)];
  if (index == self->currentTabIndex && t.source == HomeTabsStore::Source::Collections && self->openSeriesGroup >= 0) {
    // Already on this Collections tab and drilled into one series: tapping
    // the tab again backs out to the stacks grid instead of being the usual
    // no-op switchTab() gives an already-selected tab. A PinnedSeries tab
    // never reaches this -- rebuildSingleSeriesGroup() always leaves
    // openSeriesGroup at 0 (or -1 on failure, with nothing to back out of
    // either way), since it has no stacks grid to back out to.
    //
    // This is the one other place besides switchTab() that changes what
    // content is on screen -- without the same endSelectMode() call,
    // onGridEvent()'s select-mode intercept (gated on openSeriesGroup>=0)
    // would stop firing the moment openSeriesGroup goes to -1 below, leaving
    // the select bar visibly drawn and "N selected" still nonzero while
    // every tap on a stack tile quietly reverted to its ordinary drill-
    // in/long-press behavior instead of toggling anything (found by auditing
    // every other place openSeriesGroup is reset to -1, not by reproducing
    // it live).
    if (self->selectMode) self->endSelectMode();
    self->openSeriesGroup = -1;
    self->gridPage = 0;
    self->requestUpdate();
    return;
  }
  self->switchTab(index);
}

void BookshelfActivity::onRowEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<BookshelfActivity*>(user);
  if (event.value < 0 || event.value >= self->rowCount()) return;
  self->selection = event.value;
  self->showSelection = false;
  RecentBook book;
  if (!self->readRow(event.value, book)) return;
  // Select mode overrides both tap and long-press into the same toggle,
  // matching upstream's own `selecting` branch in its row/grid tap handler
  // (it fires regardless of hold) -- long-press never opens the book-action
  // menu while selecting.
  if (self->selectMode) {
    self->toggleSelected(book.path);
    self->requestUpdate();
    return;
  }
  if (event.longPress) {
    const bool isRecent = self->tabs[static_cast<size_t>(self->currentTabIndex)].source == HomeTabsStore::Source::Recent;
    self->showBookActionMenu(book.path, book.title, isRecent);
  } else {
    self->handleRowTap(event.value);
  }
}

void BookshelfActivity::onFeaturedEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<BookshelfActivity*>(user);
  if (event.value < 0 || event.value >= static_cast<int>(self->featured.size())) return;
  if (self->selectMode) {
    self->toggleSelected(self->featured[static_cast<size_t>(event.value)].path);
    self->requestUpdate();
    return;
  }
  if (event.longPress) {
    const auto& book = self->featured[static_cast<size_t>(event.value)];
    const bool isRecent = self->tabs[static_cast<size_t>(self->currentTabIndex)].source == HomeTabsStore::Source::Recent;
    self->showBookActionMenu(book.path, book.title, isRecent);
  } else {
    self->handleFeaturedTap(event.value);
  }
}

void BookshelfActivity::onGridEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<BookshelfActivity*>(user);
  if (event.value == GRID_VALUE_JUMP_LETTER) {
    self->showLetterJumpPicker();
    return;
  }
  // Select mode never applies to the stacks grid itself (openSeriesGroup<0):
  // its items are groups, not books, matching upstream's own exclusion of
  // `view == Collections` from the `selecting` branch -- select mode can
  // only ever be entered via a book's own long-press menu, which is never
  // reachable for a stack tile, so this is a defensive check, not a live path.
  if (self->selectMode && self->openSeriesGroup >= 0 &&
      self->openSeriesGroup < static_cast<int>(self->seriesGroups.size())) {
    const auto& group = self->seriesGroups[static_cast<size_t>(self->openSeriesGroup)];
    if (event.value < 0 || event.value >= static_cast<int>(group.books.size())) return;
    self->toggleSelected(group.books[static_cast<size_t>(event.value)].path);
    self->requestUpdate();
    return;
  }
  if (event.longPress) {
    self->handleGridLongPress(event.value);
  } else {
    self->handleGridTap(event.value);
  }
}

void BookshelfActivity::onSelectBarEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<BookshelfActivity*>(user);
  if (event.value == SELECT_BAR_CANCEL) {
    self->endSelectMode();
    self->requestUpdate();
  } else if (event.value == SELECT_BAR_ADD && !self->selectedPaths.empty()) {
    self->showAddToCollectionPicker(self->selectedPaths);
  }
}

int BookshelfActivity::gridItemCount() const {
  if (openSeriesGroup >= 0 && openSeriesGroup < static_cast<int>(seriesGroups.size())) {
    return static_cast<int>(seriesGroups[static_cast<size_t>(openSeriesGroup)].books.size());
  }
  return static_cast<int>(seriesGroups.size());
}

void BookshelfActivity::handleGridTap(const int index) {
  if (openSeriesGroup < 0) {
    if (index < 0 || index >= static_cast<int>(seriesGroups.size())) return;
    openSeriesGroup = index;
    gridPage = 0;  // a different list (this group's own books), its own page count
    requestUpdate();
    return;
  }
  const auto& group = seriesGroups[static_cast<size_t>(openSeriesGroup)];
  if (index < 0 || index >= static_cast<int>(group.books.size())) return;
  openBook(group.books[static_cast<size_t>(index)].path);
}

void BookshelfActivity::handleGridLongPress(const int index) {
  if (openSeriesGroup < 0) {
    showStackMenu(index);
    return;
  }
  const auto& group = seriesGroups[static_cast<size_t>(openSeriesGroup)];
  if (index < 0 || index >= static_cast<int>(group.books.size())) return;
  const auto& book = group.books[static_cast<size_t>(index)];
  showBookActionMenu(book.path, book.title, /*isRecent=*/false);
}

void BookshelfActivity::showStackMenu(const int groupIndex) {
  if (groupIndex < 0 || groupIndex >= static_cast<int>(seriesGroups.size())) return;
  // Only ever reached from the real Collections tab's stacks grid
  // (handleGridLongPress()'s own openSeriesGroup<0 guard) -- a pinned-series
  // tab always shows its one group already drilled in, so it never has a
  // stack tile to long-press here.
  const auto& group = seriesGroups[static_cast<size_t>(groupIndex)];
  const std::string key = group.name;
  const std::string title = group.displayName;

  if (group.isUserCollection) {
    // Rename / Delete only -- no Reset (a user collection's name IS its
    // identity, there is no separate "original" to reset to) and no Pin (a
    // deliberately bounded v1 choice, not built this phase).
    const std::vector<std::string> options = {std::string(tr(STR_RENAME)), std::string(tr(STR_DELETE_COLLECTION))};
    optionsPopup.show(title.c_str(), options, 0, [this, key](const int selected) {
      if (selected == 0) {
        promptRenameCollection(key);
      } else if (selected == 1) {
        confirmDeleteCollection(key);
      } else {
        requestUpdate();
      }
    });
    requestUpdate();
    return;
  }

  std::vector<std::string> options = {std::string(tr(STR_RENAME))};
  if (SERIES_NAME_OVERRIDES.hasOverride(key)) options.emplace_back(tr(STR_RESET_SERIES_NAME));
  const bool alreadyPinned = std::any_of(tabs.begin(), tabs.end(), [&key](const HomeTabsStore::TabDef& t) {
    return t.source == HomeTabsStore::Source::PinnedSeries && t.series == key;
  });
  const bool canPin = !alreadyPinned && tabs.size() < HomeTabsStore::MAX_TABS;
  const int pinOptionIndex = static_cast<int>(options.size());
  if (canPin) options.emplace_back(tr(STR_PIN_AS_TAB));
  optionsPopup.show(title.c_str(), options, 0, [this, key, pinOptionIndex, canPin](const int selected) {
    if (selected == 0) {
      promptRenameSeries(key);
      return;
    }
    if (canPin && selected == pinOptionIndex) {
      pinSeriesAsTab(key);
      return;
    }
    SERIES_NAME_OVERRIDES.resetOverride(key);
    applySeriesNameOverride(key);
    requestUpdate();
  });
  requestUpdate();
}

void BookshelfActivity::promptRenameSeries(const std::string& key) {
  const std::string initial = SERIES_NAME_OVERRIDES.displayNameFor(key);
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_RENAME), initial,
                                                           SERIES_NAME_MAX_LENGTH, InputType::Text, /*minLength=*/0);
  if (!keyboard) {
    LOG_ERR("BOOKSHELF", "Cannot allocate series rename keyboard");
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(keyboard), [this, key](const ActivityResult& result) {
    RenderLock lock;
    if (result.isCancelled) {
      requestUpdate();
      return;
    }
    const auto* input = std::get_if<KeyboardResult>(&result.data);
    if (!input) {
      LOG_ERR("BOOKSHELF", "Series rename returned an unexpected result");
      requestUpdate();
      return;
    }
    if (input->text.empty() || input->text == key) {
      SERIES_NAME_OVERRIDES.resetOverride(key);
    } else {
      SERIES_NAME_OVERRIDES.setOverride(key, input->text);
    }
    applySeriesNameOverride(key);
    requestUpdate();
  });
}

void BookshelfActivity::pinSeriesAsTab(const std::string& seriesKey) {
  if (seriesKey.empty() || tabs.size() >= HomeTabsStore::MAX_TABS) {
    RenderLock lock(*this);
    BookActions::drawToast(renderer, tr(STR_MAX_TABS_REACHED));
    return;
  }
  const bool alreadyPinned = std::any_of(tabs.begin(), tabs.end(), [&seriesKey](const HomeTabsStore::TabDef& t) {
    return t.source == HomeTabsStore::Source::PinnedSeries && t.series == seriesKey;
  });
  if (alreadyPinned) {
    requestUpdate();
    return;
  }
  tabs.push_back({HomeTabsStore::Source::PinnedSeries, "", "", seriesKey});
  persistTabs();
  // Stays on the Collections tab the pin was requested from -- the new tab
  // appears in the bar, not auto-selected, so pinning several series in a
  // row doesn't bounce you away from the stacks grid each time.
  requestUpdate();
}

void BookshelfActivity::applySeriesNameOverride(const std::string& key) {
  for (auto& group : seriesGroups) {
    if (group.name == key) {
      group.displayName = SERIES_NAME_OVERRIDES.displayNameFor(key);
      return;
    }
  }
}

void BookshelfActivity::promptRenameCollection(const std::string& name) {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_COLLECTION_NAME), name,
                                                           SERIES_NAME_MAX_LENGTH, InputType::Text, /*minLength=*/0);
  if (!keyboard) {
    LOG_ERR("BOOKSHELF", "Cannot allocate collection rename keyboard");
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(keyboard), [this, name](const ActivityResult& result) {
    RenderLock lock;
    if (result.isCancelled) {
      requestUpdate();
      return;
    }
    const auto* input = std::get_if<KeyboardResult>(&result.data);
    if (!input) {
      LOG_ERR("BOOKSHELF", "Collection rename returned an unexpected result");
      requestUpdate();
      return;
    }
    // Unlike a series/tab rename, an empty name is never "reset to default"
    // -- a collection's name IS its identity, with no separate underlying
    // key to fall back to -- matching upstream's own identical refusal to
    // act on an empty CollectionName submission.
    if (input->text.empty() || input->text == name) {
      requestUpdate();
      return;
    }
    if (!USER_COLLECTIONS.renameCollection(name, input->text)) {
      // A no-op return here means only a name collision with another
      // collection (renameCollection() already checked name/input->text
      // aren't equal above) -- matches showAddTabPicker()'s/pinSeriesAsTab()'s
      // own toast-then-bare-return convention: the toast's own
      // displayBuffer() is the final paint, cleared by the next interaction.
      RenderLock toastLock(*this);
      BookActions::drawToast(renderer, tr(STR_COLLECTION_NAME_TAKEN));
      return;
    }
    rebuildCurrentTabContent();
    requestUpdate();
  });
}

void BookshelfActivity::confirmDeleteCollection(const std::string& name) {
  startActivityForResult(
      makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, std::string(tr(STR_DELETE_COLLECTION_CONFIRM)),
                                              name),
      [this, name](const ActivityResult& result) {
        RenderLock lock;
        if (!result.isCancelled) {
          USER_COLLECTIONS.deleteCollection(name);
          rebuildCurrentTabContent();
        }
        requestUpdate();
      });
  requestUpdate();
}

void BookshelfActivity::showAddToCollectionPicker(std::vector<std::string> targetPaths) {
  if (targetPaths.empty()) return;
  const bool bulk = targetPaths.size() > 1;
  std::vector<std::string> names;
  for (const auto& c : USER_COLLECTIONS.getCollections()) {
    // Matching upstream: a single target path skips a collection it's
    // already in (nothing to add); bulk mode always lists every collection,
    // since which selected books already belong to it varies per book.
    if (!bulk && std::find(c.paths.begin(), c.paths.end(), targetPaths.front()) != c.paths.end()) continue;
    names.push_back(c.name);
  }
  std::vector<std::string> options = {std::string(tr(STR_NEW_COLLECTION))};
  options.insert(options.end(), names.begin(), names.end());
  optionsPopup.show(tr(STR_ADD_TO_COLLECTION), options, -1, [this, targetPaths, names](const int selected) {
    if (selected == 0) {
      promptNewCollectionName(targetPaths);
      return;
    }
    const size_t nameIndex = selected > 0 ? static_cast<size_t>(selected - 1) : names.size();
    if (nameIndex >= names.size()) {
      requestUpdate();
      return;
    }
    const std::string& collectionName = names[nameIndex];
    for (const auto& path : targetPaths) USER_COLLECTIONS.addBook(collectionName, path);
    if (selectMode) endSelectMode();
    if (tabs[static_cast<size_t>(currentTabIndex)].source == HomeTabsStore::Source::Collections) {
      rebuildCurrentTabContent();
    }
    requestUpdate();
  });
  requestUpdate();
}

void BookshelfActivity::promptNewCollectionName(std::vector<std::string> targetPaths) {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_COLLECTION_NAME), "",
                                                           SERIES_NAME_MAX_LENGTH, InputType::Text, /*minLength=*/0);
  if (!keyboard) {
    LOG_ERR("BOOKSHELF", "Cannot allocate new-collection keyboard");
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(keyboard), [this, targetPaths](const ActivityResult& result) {
    RenderLock lock;
    if (result.isCancelled) {
      requestUpdate();
      return;
    }
    const auto* input = std::get_if<KeyboardResult>(&result.data);
    if (!input || input->text.empty()) {
      // Matching upstream: an empty submission creates nothing and adds
      // nothing -- the picker simply closed with no effect, same as Cancel.
      requestUpdate();
      return;
    }
    const std::string name = USER_COLLECTIONS.getOrCreateCollection(input->text);
    for (const auto& path : targetPaths) USER_COLLECTIONS.addBook(name, path);
    if (selectMode) endSelectMode();
    if (tabs[static_cast<size_t>(currentTabIndex)].source == HomeTabsStore::Source::Collections) {
      rebuildCurrentTabContent();
    }
    requestUpdate();
  });
}

void BookshelfActivity::startSelectMode(const std::string& initialPath) {
  selectMode = true;
  selectedPaths = {initialPath};
  requestUpdate();
}

void BookshelfActivity::endSelectMode() {
  selectMode = false;
  selectedPaths.clear();
}

void BookshelfActivity::toggleSelected(const std::string& path) {
  const auto it = std::find(selectedPaths.begin(), selectedPaths.end(), path);
  if (it == selectedPaths.end()) {
    selectedPaths.push_back(path);
  } else {
    selectedPaths.erase(it);
  }
}

bool BookshelfActivity::isSelected(const std::string& path) const {
  return std::find(selectedPaths.begin(), selectedPaths.end(), path) != selectedPaths.end();
}

void BookshelfActivity::handleGridSwipe(const MappedInputManager::SwipeDir dir) {
  const int count = gridItemCount();
  if (gridCellsPerPage <= 0 || count <= gridCellsPerPage) return;  // everything already fits one page
  const int pageCount = (count + gridCellsPerPage - 1) / gridCellsPerPage;
  const int delta = dir == MappedInputManager::SwipeDir::Up ? 1 : -1;
  const int next = std::clamp(gridPage + delta, 0, pageCount - 1);
  if (next == gridPage) return;
  gridPage = next;
  // HomeCoverCache's slots are keyed by the on-screen cell position
  // (0..pageSize-1, see gridCoverPainter()'s own comment), not by which book
  // is shown there -- a different page reuses the exact same slot indices
  // for completely different books, and HomeCoverCache::paint()'s own
  // cache-hit check only compares the requested rect, never a path/identity.
  // Without this, slot N's cache entry from the page just left (still
  // "valid", same rect, since cell geometry doesn't change between pages)
  // would be blitted back for slot N's new book on this page -- confirmed
  // live via a temporary cache-hit/miss log: every slot on the 2nd page of
  // an 11-series fixture reported a HIT on its very first render there.
  coverCache.invalidate();
  requestUpdate();
}

fui::CoverGridItem BookshelfActivity::provideGridItem(const uint16_t pageIndex, void* user) {
  auto* self = static_cast<BookshelfActivity*>(user);
  // drawCollections() hands coverGrid() only the current page's own slice
  // (never more than HomeCoverCache::MAX_COVERS items), so pageIndex is
  // page-relative; gridTopIndex is that page's first absolute index.
  const uint16_t index = static_cast<uint16_t>(pageIndex + self->gridTopIndex);
  fui::CoverGridItem item;
  item.actionValue = static_cast<int16_t>(index);
  if (self->openSeriesGroup >= 0 && self->openSeriesGroup < static_cast<int>(self->seriesGroups.size())) {
    const auto& group = self->seriesGroups[static_cast<size_t>(self->openSeriesGroup)];
    if (index < group.books.size()) item.title = group.books[index].title.c_str();
  } else if (index < self->seriesGroups.size()) {
    item.title = self->seriesGroups[index].displayName.c_str();
  }
  return item;
}

bool BookshelfActivity::gridCoverPainter(fui::DrawTarget&, const fui::Rect rect, const fui::CoverGridItem&,
                                         const uint16_t pageIndex, void* user) {
  auto* self = static_cast<BookshelfActivity*>(user);
  // pageIndex is already page-relative (0..pageSize-1, always <= MAX_COVERS)
  // -- exactly the slot HomeCoverCache needs; gridTopIndex recovers the
  // absolute index into seriesGroups/group.books for data lookups.
  const uint16_t index = static_cast<uint16_t>(pageIndex + self->gridTopIndex);
  const size_t slot = pageIndex;
  if (self->openSeriesGroup >= 0 && self->openSeriesGroup < static_cast<int>(self->seriesGroups.size())) {
    const auto& group = self->seriesGroups[static_cast<size_t>(self->openSeriesGroup)];
    if (index >= group.books.size()) return false;
    const auto& book = group.books[index];
    const auto* recent = recentBookForPath(book.path);
    const std::string thumbPath =
        recent ? UITheme::getCoverThumbPath(recent->coverBmpPath, rect.width, rect.height, false) : std::string();
    self->coverCache.paint(rect, slot, thumbPath);
    self->drawSeriesPositionBadge(rect, group.positionLabels[index]);
    // A thick double border, not a new badge/icon -- simplest way to mark a
    // selected cover with no font/asset-coverage question to verify, drawn
    // just outside the cover so it never collides with the position badge
    // (top-left) or, on a plain Collections tab, nothing else at all.
    if (self->selectMode && self->isSelected(book.path)) {
      self->renderer.drawRect(rect.x - 3, rect.y - 3, rect.width + 6, rect.height + 6, true);
      self->renderer.drawRect(rect.x - 2, rect.y - 2, rect.width + 4, rect.height + 4, true);
    }
    return true;
  }
  if (index >= self->seriesGroups.size()) return false;
  self->drawStackVisual(rect, self->seriesGroups[index], slot);
  return true;
}

void BookshelfActivity::provideRow(void* user, const uint16_t row, fui::ListItem& item) {
  auto* self = static_cast<BookshelfActivity*>(user);
  if (row >= self->spineBooks.size()) {
    item.label = tr(STR_LIBRARY_UNAVAILABLE);
    item.enabled = false;
    return;
  }
  const bool isNewFolder = self->tabs[static_cast<size_t>(self->currentTabIndex)].source == HomeTabsStore::Source::Home &&
                           !self->spineBooks[row].folder.empty() &&
                           (row == 0 || self->spineBooks[row - 1].folder != self->spineBooks[row].folder);
  self->rowScratch = self->spineBooks[row];
  item.label = self->rowScratch.book.title.c_str();
  if (!self->rowScratch.book.author.empty()) item.subtitle = self->rowScratch.book.author.c_str();
  // Select mode swaps every row's usual completed/file-type icon for a plain
  // checkmark on whichever rows are currently selected -- the same bitmap
  // UIIcon::Check already used elsewhere (e.g. listIconForBookStatus), not a
  // new asset, so there's no new font/glyph-coverage risk to verify.
  item.icon = self->selectMode && self->isSelected(self->rowScratch.book.path)
                  ? listIconFor(UIIcon::Check, 28)
                  : listIconFor(BookActions::isBookCompletedForList(self->rowScratch.book.path) ? UIIcon::BookCheck
                                                                                                 : UITheme::getFileIcon(
                                                                                                       self->rowScratch.book.path),
                                28);
  item.actionValue = static_cast<int16_t>(row);
  // Home tab only: an inline folder-name heading before each new folder's first
  // row, matching upstream's grouped-shelf pill labels -- Recent has no folder
  // concept, so its rows never carry one.
  if (isNewFolder) item.sectionHeading = self->rowScratch.folder.c_str();
}

fui::Rect BookshelfActivity::drawTabs(UiApp::ScreenType& screen, fui::Rect rect) {
  // tabItem.label is a const char* into labelStorage -- safe only because
  // fui::tabBar() below consumes every label synchronously (it draws text
  // directly inside its own loop, unlike the list's rowProvider callback,
  // which is why *that* one needs a persistent rowScratch member instead).
  std::vector<std::string> labelStorage;
  labelStorage.reserve(tabs.size());
  std::vector<fui::TabItem> tabItems;
  tabItems.reserve(tabs.size() + 2);
  for (size_t i = 0; i < tabs.size(); ++i) {
    labelStorage.push_back(tabLabel(tabs[i]));
    fui::TabItem item;
    item.label = labelStorage.back().c_str();
    item.value = static_cast<int16_t>(i);
    item.selected = static_cast<int>(i) == currentTabIndex;
    tabItems.push_back(item);
  }
  // Add Tab lives in the Menu dropdown, not its own trailing slot -- a 5th
  // textual slot (on top of Recent/Home/Collections/Menu) pushed the whole
  // bar's ContentWidth layout past the screen width and into its EqualWidth
  // fallback, truncating "Recently Opened"/"Collections" into illegible
  // "Rece..."/"Colle..." (found via eink-qemu, not assumed).
  fui::TabItem menuItem;
  menuItem.label = tr(STR_MENU);
  menuItem.value = TAB_VALUE_MENU;
  tabItems.push_back(menuItem);

  fui::TabBarProps tabsProps;
  tabsProps.tabs = tabItems.data();
  tabsProps.count = static_cast<uint8_t>(tabItems.size());
  tabsProps.layout = fui::TabBarLayout::ContentWidth;
  tabsProps.action = ACTION_TAB;
  tabsProps.inputMask = fui::InputTouch | fui::InputLongPress;
  tabsProps.gap = 4;
  tabsProps.tabStyles.selected.background = fui::Paint::solid(fui::Color::Black);
  tabsProps.tabStyles.selected.foreground = fui::Paint::solid(fui::Color::White);
  fui::tabBar(screen.frame(), rect, tabsProps);
  return rect;
}

fui::Rect BookshelfActivity::drawFeatured(UiApp::ScreenType& screen, fui::Rect rect) {
  coverCache.prepare();
  const auto& theme = screen.theme();
  const int count = static_cast<int>(featured.size());
  if (count == 0) return rect;
  const int visible = std::min(count, static_cast<int>(MAX_FEATURED_SHOWN));
  const int16_t slotWidth = static_cast<int16_t>(rect.width / visible);
  for (int i = 0; i < visible; ++i) {
    const auto& book = featured[static_cast<size_t>(i)];
    fui::BookCardProps card;
    card.title = book.title.c_str();
    card.author = book.author.empty() ? nullptr : book.author.c_str();
    card.action = ACTION_FEATURED;
    card.value = static_cast<int16_t>(i);
    // Needs the patch_book_card_longpress.py build-time patch: plain
    // fui::bookCard() hardcodes InputDefault (no InputLongPress bit), which
    // left onFeaturedEvent()'s own, already-correct event.longPress branch
    // permanently unreachable -- a pinned/currently-reading book could never
    // open its action menu at all, only ArchiveBook/RestoreBook/the other
    // menu items added once this was the only remaining gap.
    card.inputMask = fui::InputTouch | fui::InputLongPress;
    card.styles = theme.listRow;
    card.titleText = theme.bodyText;
    card.titleText.maxLines = 2;
    card.authorText = theme.smallText;
    card.coverSize = fui::Size{48, 68};
    card.coverPainterUserData = this;
    card.coverPainter = [](fui::DrawTarget& target, fui::Rect coverRect, const fui::BookCardProps&, void* user) {
      return static_cast<BookshelfActivity*>(user)->paintFeaturedCover(target, coverRect, 0);
    };
    const fui::Rect slot{static_cast<int16_t>(rect.x + i * slotWidth), rect.y, slotWidth, rect.height};
    featuredDrawIndex = static_cast<size_t>(i);
    fui::bookCard(screen.frame(), slot, card);
  }
  return rect;
}

bool BookshelfActivity::paintFeaturedCover(fui::DrawTarget&, const fui::Rect rect, const size_t) {
  // card.coverPainter only ever runs for the card currently being drawn by
  // drawFeatured()'s own loop, so the loop index (not the fixed 0 this
  // callback receives) is what actually selects which book's cover shows --
  // tracked via featuredDrawIndex, set right before each fui::bookCard() call.
  if (featuredDrawIndex >= featured.size()) return false;
  const auto& book = featured[featuredDrawIndex];
  const std::string thumbPath = UITheme::getCoverThumbPath(book.coverBmpPath, rect.width, rect.height, false);
  const bool painted = coverCache.paint(rect, featuredDrawIndex, thumbPath);
  // Same selection-outline convention as gridCoverPainter() -- see its own
  // comment for why a border, not a new badge/icon.
  if (selectMode && isSelected(book.path)) {
    renderer.drawRect(rect.x - 3, rect.y - 3, rect.width + 6, rect.height + 6, true);
    renderer.drawRect(rect.x - 2, rect.y - 2, rect.width + 4, rect.height + 4, true);
  }
  return painted;
}

void BookshelfActivity::drawPreviewCard(UiApp::ScreenType& screen, fui::Rect rect) {
  const auto& theme = screen.theme();
  auto title = theme.bodyText;
  title.bold = true;
  title.maxLines = 1;
  auto author = theme.smallText;
  author.maxLines = 1;
  screen.target().text(fui::Rect{rect.x, rect.y, rect.width, screen.target().lineHeight(title.font)},
                       previewTitle.c_str(), title);
  if (!previewAuthor.empty()) {
    screen.target().text(
        fui::Rect{rect.x, static_cast<int16_t>(rect.y + screen.target().lineHeight(title.font)), rect.width,
                 screen.target().lineHeight(author.font)},
        previewAuthor.c_str(), author);
  }
}

void BookshelfActivity::drawStackVisual(const fui::Rect cover, const SeriesGroup& group, const size_t slot) {
  // Two faint, dithered covers peeking out behind the real one, plus a count
  // badge -- matching upstream's drawGridStack(), adapted to this codebase's
  // own GfxRenderer primitives rather than its independently-forked renderer.
  for (int k = 2; k >= 1; --k) {
    const int o = k * 4;
    renderer.fillRectDither(cover.x + o, cover.y + o, cover.width, cover.height, Color::LightGray);
    renderer.drawRect(cover.x + o, cover.y + o, cover.width, cover.height, true);
  }
  renderer.fillRect(cover.x, cover.y, cover.width, cover.height, false);
  const auto* recent = group.books.empty() ? nullptr : recentBookForPath(group.books.front().path);
  const std::string thumbPath =
      recent ? UITheme::getCoverThumbPath(recent->coverBmpPath, cover.width, cover.height, false) : std::string();
  coverCache.paint(cover, slot, thumbPath);
  renderer.drawRect(cover.x, cover.y, cover.width, cover.height, true);

  char label[12];
  snprintf(label, sizeof(label), "\xC3\x97%u", static_cast<unsigned>(group.books.size()));
  const int lh = uiTarget.lineHeight(gridBadgeText.font);
  const int tw = uiTarget.measureText(gridBadgeText.font, label, gridBadgeText).width + 10;
  const int bx = cover.x + cover.width - tw + 4;
  const int by = cover.y - 4;
  renderer.fillRoundedRect(bx, by, tw, lh + 4, 5, Color::White);
  renderer.drawRoundedRect(bx, by, tw, lh + 4, 1, 5, true);
  auto badge = gridBadgeText;
  badge.align = fui::TextAlign::Center;
  uiTarget.text(fui::Rect{static_cast<int16_t>(bx), static_cast<int16_t>(by + 2), static_cast<int16_t>(tw),
                         static_cast<int16_t>(lh)},
               label, badge);
}

void BookshelfActivity::drawSeriesPositionBadge(const fui::Rect cover, const std::string& label) {
  if (label.empty()) return;
  const int lh = uiTarget.lineHeight(gridBadgeText.font);
  const int tw = uiTarget.measureText(gridBadgeText.font, label.c_str(), gridBadgeText).width + 10;
  const int bx = cover.x + 4;
  const int by = cover.y + 4;
  renderer.fillRoundedRect(bx, by, tw, lh + 4, 5, Color::White);
  renderer.drawRoundedRect(bx, by, tw, lh + 4, 1, 5, true);
  auto badge = gridBadgeText;
  badge.align = fui::TextAlign::Center;
  uiTarget.text(fui::Rect{static_cast<int16_t>(bx), static_cast<int16_t>(by + 2), static_cast<int16_t>(tw),
                         static_cast<int16_t>(lh)},
               label.c_str(), badge);
}

void BookshelfActivity::drawSelectBar(UiApp::ScreenType& screen, const fui::Rect rect) {
  const auto& theme = screen.theme();
  constexpr int16_t BAR_HEIGHT = 36;
  constexpr int16_t BUTTON_WIDTH = 130;
  constexpr int16_t PAD = 16;
  const int16_t barY = static_cast<int16_t>(rect.y + (rect.height - BAR_HEIGHT) / 2);
  const fui::Rect cancelRect{static_cast<int16_t>(rect.x + PAD), barY, BUTTON_WIDTH, BAR_HEIGHT};
  const fui::Rect addRect{static_cast<int16_t>(rect.right() - PAD - BUTTON_WIDTH), barY, BUTTON_WIDTH, BAR_HEIGHT};

  auto buttonText = theme.smallText;
  buttonText.align = fui::TextAlign::Center;
  buttonText.maxLines = 1;

  renderer.drawRoundedRect(cancelRect.x, cancelRect.y, cancelRect.width, cancelRect.height, 1, BAR_HEIGHT / 2, true);
  screen.target().text(cancelRect, tr(STR_CANCEL), buttonText);
  screen.frame().hit(cancelRect, ACTION_SELECT_BAR, SELECT_BAR_CANCEL);

  // Matching upstream's own drawSelectBar(): filled and tappable once
  // something is selected, outline-only (no hit registered at all) when the
  // user has toggled their own starting selection back off to zero.
  // The bar's own button stays short ("Add") -- "Add to Collection" (used
  // on the book-menu item that opens this flow) doesn't fit this button's
  // width on one line at theme.smallText, and "N selected" alongside Cancel
  // already gives the short label enough context.
  if (!selectedPaths.empty()) {
    renderer.fillRoundedRect(addRect.x, addRect.y, addRect.width, addRect.height, BAR_HEIGHT / 2, Color::Black);
    auto addText = buttonText;
    addText.inverted = true;  // white ink on the black fill just drawn
    screen.target().text(addRect, tr(STR_ADD), addText);
    screen.frame().hit(addRect, ACTION_SELECT_BAR, SELECT_BAR_ADD);
  } else {
    renderer.drawRoundedRect(addRect.x, addRect.y, addRect.width, addRect.height, 1, BAR_HEIGHT / 2, true);
    screen.target().text(addRect, tr(STR_ADD), buttonText);
  }

  char label[32];
  snprintf(label, sizeof(label), tr(STR_N_SELECTED), static_cast<int>(selectedPaths.size()));
  auto countText = theme.smallText;
  countText.align = fui::TextAlign::Center;
  countText.maxLines = 1;
  const fui::Rect countRect{cancelRect.right(), rect.y, static_cast<int16_t>(addRect.x - cancelRect.right()),
                            rect.height};
  screen.target().text(countRect, label, countText);
}

void BookshelfActivity::drawCollections(UiApp::ScreenType& screen) {
  const auto& theme = screen.theme();
  const int count = gridItemCount();
  if (count == 0) {
    screen.centeredText(tr(STR_COLLECTIONS_EMPTY), theme.bodyText);
    return;
  }
  if (openSeriesGroup >= 0 && openSeriesGroup < static_cast<int>(seriesGroups.size())) {
    const auto& group = seriesGroups[static_cast<size_t>(openSeriesGroup)];
    const auto headerRect = screen.takeTop(SERIES_HEADER_HEIGHT, theme.spaceSm);
    char caption[128];
    snprintf(caption, sizeof(caption), "%s \xC2\xB7 %u book%s", group.displayName.c_str(),
             static_cast<unsigned>(group.books.size()), group.books.size() == 1 ? "" : "s");
    auto headerText = theme.bodyText;
    headerText.bold = true;
    headerText.maxLines = 1;
    screen.target().text(headerRect, caption, headerText);
  }

  coverCache.prepare();
  gridBadgeText = theme.smallText;

  fui::CoverGridProps grid;
  grid.itemProvider = &BookshelfActivity::provideGridItem;
  grid.itemProviderUserData = this;
  grid.action = ACTION_GRID;
  grid.inputMask = fui::InputTouch | fui::InputLongPress;
  grid.columns = GRID_COLUMNS;
  grid.titleText = theme.smallText;
  grid.titleText.maxLines = 1;
  grid.coverPainter = &BookshelfActivity::gridCoverPainter;
  grid.coverPainterUserData = this;

  // A real cover thumbnail is drawn through HomeCoverCache's fixed, small
  // slot table (MAX_COVERS) -- fitCoverGrid's own shrink-to-fit sizing would
  // happily pack far more than that onto one screen (it only cares about
  // physical space, not the cache), silently leaving every slot past
  // MAX_COVERS with no cover art at all. Capping the per-page count at
  // MAX_COVERS, and hitting coverGrid() with only that page's own slice
  // (never the full list + a scrolling topIndex), is what actually bounds
  // it -- not just the swipe/page-index bookkeeping below.
  //
  // Whether pagination is needed at all can ALSO depend on plain geometry,
  // not just the MAX_COVERS cap -- a short bodyRect (e.g. a drill-down's own
  // header eating into it) can leave room for fewer cells than `count` even
  // when count <= MAX_COVERS. So this is computed once against the full
  // body to find the real page count first, and the page-indicator strip
  // (which itself changes the available height) is only reserved -- and the
  // fit redone against the now-smaller rect -- once that trial run actually
  // says more than one page is needed. Deciding this from `count >
  // MAX_COVERS` alone, before ever running fitCoverGrid, would leave
  // pageIndicatorRect a default-constructed {0,0,0,0} whenever geometry, not
  // the cache cap, is what forced a 2nd page -- the "N / M" label would then
  // draw into nothing, with no visible indicator even though the swipe
  // itself still works.
  const auto fitGrid = [&](const fui::Rect rect) {
    fui::fitCoverGrid(rect, std::min(count, static_cast<int>(HomeCoverCache::MAX_COVERS)),
                      screen.target().lineHeight(grid.titleText.font), 200, grid);
    const int visible = static_cast<int>(
        fui::coverGridVisibleCells(rect, grid.columns, grid.rowHeight, grid.rowGap >= 0 ? grid.rowGap : grid.gap));
    return std::max(1, std::min(visible, static_cast<int>(HomeCoverCache::MAX_COVERS)));
  };

  auto bodyRect = screen.body();
  gridCellsPerPage = fitGrid(bodyRect);
  int pageCount = (count + gridCellsPerPage - 1) / gridCellsPerPage;

  fui::Rect pageIndicatorRect{};
  if (pageCount > 1) {
    pageIndicatorRect = screen.takeBottom(PAGE_INDICATOR_HEIGHT, theme.spaceSm);
    bodyRect = screen.body();
    gridCellsPerPage = fitGrid(bodyRect);
    pageCount = (count + gridCellsPerPage - 1) / gridCellsPerPage;
  }

  gridPage = std::clamp(gridPage, 0, std::max(0, pageCount - 1));
  const int pageStart = gridPage * gridCellsPerPage;
  const int pageSize = std::min(gridCellsPerPage, count - pageStart);

  gridTopIndex = static_cast<uint16_t>(pageStart);  // this page's first absolute index
  grid.count = static_cast<uint16_t>(pageSize);     // only this page's items reach coverGrid()
  grid.topIndex = 0;
  grid.scrollIndicator = false;  // discrete fixed-size pages, not a continuous scroll -- our own label below instead

  fui::coverGrid(screen.frame(), bodyRect, grid);

  if (pageCount > 1) {
    char label[24];
    snprintf(label, sizeof(label), "%d / %d", gridPage + 1, pageCount);
    auto labelStyle = theme.smallText;
    labelStyle.align = fui::TextAlign::Center;
    labelStyle.maxLines = 1;
    screen.target().text(pageIndicatorRect, label, labelStyle);
    // Tap the page label to jump to a letter -- mirroring upstream's own
    // trigger here specifically (see this class's own doc comment for why
    // only here: the list tabs have no page-count label of their own to
    // reuse this way, so they get the Menu dropdown entry instead).
    screen.frame().hit(pageIndicatorRect, ACTION_GRID, GRID_VALUE_JUMP_LETTER);
  }
}

void BookshelfActivity::buildScreen(UiApp::ScreenType& screen) {
  const auto& theme = screen.theme();
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, !BoardConfig::hasTouch());
  const int16_t left = static_cast<int16_t>(safe.x);
  const int16_t right = static_cast<int16_t>(renderer.getScreenWidth() - safe.x - safe.width);
  const int16_t top = static_cast<int16_t>(safe.y);
  const int16_t bottom = static_cast<int16_t>(renderer.getScreenHeight() - safe.y - safe.height);
  screen.setContentMarginFromScreen(fui::Insets{top, right, bottom, left});
  // GUI.drawHeader() below draws the battery/status chrome into a band
  // homeTopPadding tall (56px on Lyra), taller than batteryBarHeight (40px) --
  // reserving the shorter value here let the status bar's bottom edge bleed
  // into the tab row drawn right after it.
  screen.takeTop(UITheme::getInstance().getMetrics().homeTopPadding, theme.spaceSm);

  const auto tabRect = screen.takeTop(TAB_BAR_HEIGHT, theme.spaceSm);
  drawTabs(screen, tabRect);

  // Reserved here, before either branch below, so both the Collections/
  // PinnedSeries drill-down grid and the plain spine list shrink to make
  // room for it -- select mode applies to both (see BookshelfActivity.h's
  // own doc comment for where it does and doesn't apply). Drawn once, right
  // before whichever of this function's 3 exit points is actually reached.
  fui::Rect selectBarRect{};
  if (selectMode) selectBarRect = screen.takeBottom(SELECT_BAR_HEIGHT, theme.spaceSm);

  const auto activeSource = tabs[static_cast<size_t>(currentTabIndex)].source;
  if (activeSource == HomeTabsStore::Source::Collections || activeSource == HomeTabsStore::Source::PinnedSeries) {
    drawCollections(screen);
    if (selectMode) drawSelectBar(screen, selectBarRect);
    GUI.drawHeader(renderer, UITheme::getHeaderRect(renderer, UITheme::getInstance().getMetrics().homeTopPadding),
                   nullptr);
    return;
  }

  if (spineBooks.empty() && featured.empty()) {
    const char* emptyMessage = activeSource == HomeTabsStore::Source::Recent ? tr(STR_NO_RECENT_BOOKS)
                               : activeSource == HomeTabsStore::Source::Folder ? tr(STR_FOLDER_EMPTY)
                                                                               : tr(STR_LIBRARY_EMPTY);
    screen.centeredText(emptyMessage, theme.bodyText);
    if (selectMode) drawSelectBar(screen, selectBarRect);
    GUI.drawHeader(renderer, UITheme::getHeaderRect(renderer, UITheme::getInstance().getMetrics().homeTopPadding),
                   nullptr);
    return;
  }

  if (!featured.empty()) {
    const auto featuredRect = screen.takeTop(FEATURED_HEIGHT, theme.spaceSm);
    drawFeatured(screen, featuredRect);
  }
  if (previewRow >= 0) {
    const auto previewRect = screen.takeTop(PREVIEW_HEIGHT, theme.spaceSm);
    drawPreviewCard(screen, previewRect);
  }

  auto props = makeUiListProps();
  props.rowProvider = &BookshelfActivity::provideRow;
  props.rowProviderCtx = this;
  props.count = static_cast<uint16_t>(rowCount());
  props.selectedIndex = showSelection ? static_cast<int16_t>(selection) : -1;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;
  props.iconSize = 28;
  props.labelText = theme.bodyText;
  props.labelText.maxLines = 1;
  props.headerText = theme.bodyText;
  props.rtl = false;
  configureUiList(props, theme, screen.body(), UiListRowType::WithSubtitle);
  listNav.selected = showSelection ? selection : -1;
  listNav.top = topIndex;
  listNav.syncToProps(screen.body(), props.rowHeight, props.rowGap, rowCount(), props);
  topIndex = listNav.top;
  {
    FilenameUiFontScope fonts(uiTarget, renderer);
    screen.list(props);
  }
  if (selectMode) drawSelectBar(screen, selectBarRect);
  GUI.drawHeader(renderer, UITheme::getHeaderRect(renderer, UITheme::getInstance().getMetrics().homeTopPadding),
                 nullptr);
}

std::string BookshelfActivity::tabLabel(const HomeTabsStore::TabDef& t) const {
  if (!t.name.empty()) return t.name;
  switch (t.source) {
    case HomeTabsStore::Source::Recent:
      // A short, tab-bar-only label (matching upstream's own STR_TAB_RECENT) --
      // the full STR_LIBRARY_RECENTLY_OPENED ("Recently Opened") is what every
      // other screen uses and stays untouched; this tab bar alone is crowded
      // enough (4 slots, found via eink-qemu) that the long form fell back to
      // an illegible EqualWidth-truncated "Rece...".
      return tr(STR_TAB_RECENT);
    case HomeTabsStore::Source::Collections:
      return tr(STR_COLLECTIONS);
    case HomeTabsStore::Source::Folder:
      return t.folder;
    case HomeTabsStore::Source::PinnedSeries:
      return SERIES_NAME_OVERRIDES.displayNameFor(t.series);
    case HomeTabsStore::Source::Home:
      break;
  }
  return tr(STR_HOME);
}

void BookshelfActivity::persistTabs() { HOME_TABS.setTabs(tabs); }

void BookshelfActivity::showTabEditor(const int index) {
  if (index < 0 || index >= static_cast<int>(tabs.size())) return;
  const std::string title = tabLabel(tabs[static_cast<size_t>(index)]);
  std::vector<std::string> options = {std::string(tr(STR_RENAME))};
  const bool canMoveLeft = index > 0;
  const bool canMoveRight = index < static_cast<int>(tabs.size()) - 1;
  const bool canDelete = tabs.size() > 1;
  int moveLeftIndex = -1;
  int moveRightIndex = -1;
  int deleteIndex = -1;
  if (canMoveLeft) {
    moveLeftIndex = static_cast<int>(options.size());
    options.emplace_back(tr(STR_MOVE_LEFT));
  }
  if (canMoveRight) {
    moveRightIndex = static_cast<int>(options.size());
    options.emplace_back(tr(STR_MOVE_RIGHT));
  }
  if (canDelete) {
    deleteIndex = static_cast<int>(options.size());
    options.emplace_back(tr(STR_DELETE));
  }
  optionsPopup.show(title.c_str(), options, 0,
                    [this, index, moveLeftIndex, moveRightIndex, deleteIndex](const int selected) {
                      if (selected == 0) {
                        promptRenameTab(index);
                      } else if (selected == moveLeftIndex) {
                        moveTab(index, -1);
                      } else if (selected == moveRightIndex) {
                        moveTab(index, 1);
                      } else if (selected == deleteIndex) {
                        deleteTab(index);
                      } else {
                        requestUpdate();
                      }
                    });
  requestUpdate();
}

void BookshelfActivity::promptRenameTab(const int index) {
  if (index < 0 || index >= static_cast<int>(tabs.size())) {
    requestUpdate();
    return;
  }
  const std::string initial = tabLabel(tabs[static_cast<size_t>(index)]);
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_RENAME), initial,
                                                           SERIES_NAME_MAX_LENGTH, InputType::Text, /*minLength=*/0);
  if (!keyboard) {
    LOG_ERR("BOOKSHELF", "Cannot allocate tab rename keyboard");
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(keyboard), [this, index](const ActivityResult& result) {
    RenderLock lock;
    if (result.isCancelled || index < 0 || index >= static_cast<int>(tabs.size())) {
      requestUpdate();
      return;
    }
    const auto* input = std::get_if<KeyboardResult>(&result.data);
    if (!input) {
      LOG_ERR("BOOKSHELF", "Tab rename returned an unexpected result");
      requestUpdate();
      return;
    }
    // An empty name clears any override, falling back to tabLabel()'s own
    // default for this tab's source -- same convention
    // promptRenameSeries()/SeriesNameOverrideStore already use.
    tabs[static_cast<size_t>(index)].name = input->text;
    persistTabs();
    // A PinnedSeries tab's own drill-down header is built from tabLabel(t)
    // too (see rebuildSingleSeriesGroup()'s own comment for why), but that
    // value is only as fresh as the last rebuild -- renaming the tab you're
    // NOT currently viewing is fine, since switching into it later rebuilds
    // naturally, but renaming the tab you ARE viewing right now needs an
    // explicit rebuild here, or the header would keep showing the old name
    // until some unrelated event happened to trigger one. Confirmed live:
    // without this, the tab bar updated immediately but the header below it
    // did not. Other tab sources have no such content-level name dependency,
    // so skip the real cost of a full rebuild for them.
    if (index == currentTabIndex && tabs[static_cast<size_t>(index)].source == HomeTabsStore::Source::PinnedSeries) {
      rebuildCurrentTabContent();
    }
    requestUpdate();
  });
}

void BookshelfActivity::moveTab(const int index, const int delta) {
  const int target = index + delta;
  if (index < 0 || index >= static_cast<int>(tabs.size()) || target < 0 || target >= static_cast<int>(tabs.size())) {
    requestUpdate();
    return;
  }
  std::swap(tabs[static_cast<size_t>(index)], tabs[static_cast<size_t>(target)]);
  if (currentTabIndex == index) {
    currentTabIndex = target;
  } else if (currentTabIndex == target) {
    currentTabIndex = index;
  }
  persistTabs();
  requestUpdate();
}

void BookshelfActivity::deleteTab(const int index) {
  if (index < 0 || index >= static_cast<int>(tabs.size()) || tabs.size() <= 1) {
    requestUpdate();
    return;
  }
  // Only deleting the active tab itself changes what should be on screen --
  // deleting one before it only shifts currentTabIndex's bookkeeping (handled
  // below), the same still-active tab's own TabDef and already-built content
  // (spineBooks/seriesGroups/etc.) are untouched, so rebuilding there would
  // just re-run the same library-index walk for an identical result.
  const bool affectsCurrent = index == currentTabIndex;
  tabs.erase(tabs.begin() + index);
  persistTabs();
  if (index < currentTabIndex) {
    --currentTabIndex;
  } else if (index == currentTabIndex && currentTabIndex >= static_cast<int>(tabs.size())) {
    currentTabIndex = static_cast<int>(tabs.size()) - 1;
  }
  if (affectsCurrent) rebuildCurrentTabContent();
  requestUpdate();
}

std::vector<std::string> BookshelfActivity::availableFoldersForNewTab() {
  std::vector<std::string> result;
  if (!ensureIndexReady()) return result;
  if (!MemoryBudget::hasHeap(MemoryBudget::snapshot(), HOME_WALK_MIN_FREE_HEAP, HOME_WALK_MIN_MAX_ALLOC_HEAP)) return result;
  auto offsets = makeUniqueNoThrow<uint32_t[]>(library::LibraryIndexFile::FOLDER_CHECKPOINT_COUNT);
  uint16_t stride = 0;
  if (!offsets || !index.buildFolderCheckpoints(offsets.get(), stride)) return result;
  const uint16_t total = index.bookCount();
  std::string path;
  for (uint16_t row = 0; row < total; ++row) {
    if ((row & 31) == 31) delay(1);
    const uint16_t ordinal = index.ordinalForRow(library::SortOrder::TitleAsc, row);
    library::ClixRecord record{};
    if (ordinal == UINT16_MAX || !index.readRecord(ordinal, record)) continue;
    if (!index.readPath(record, path, offsets.get(), stride)) continue;
    if (path.size() < 2 || path[0] != '/') continue;
    const size_t secondSlash = path.find('/', 1);
    if (secondSlash == std::string::npos) continue;
    std::string folder = path.substr(1, secondSlash - 1);
    if (folder.empty() || folder.front() == '.') continue;
    // Same stale-index guard as rebuildRows() -- see its own comment for why.
    // Narrower consequence here (a folder whose only books were all deleted
    // would otherwise still be offered as addable, becoming a real but
    // permanently-empty tab) than the row/grid-item staleness this guards
    // against elsewhere, but the same root cause, so the same fix.
    if (!Storage.exists(path.c_str())) continue;
    if (std::find(result.begin(), result.end(), folder) == result.end()) result.push_back(folder);
  }
  std::sort(result.begin(), result.end());
  // A folder already added as its own tab has nothing new to offer.
  result.erase(std::remove_if(result.begin(), result.end(),
                              [this](const std::string& f) {
                                return std::any_of(
                                    tabs.begin(), tabs.end(), [&f](const HomeTabsStore::TabDef& t) {
                                      return t.source == HomeTabsStore::Source::Folder && t.folder == f;
                                    });
                              }),
              result.end());
  return result;
}

void BookshelfActivity::showAddTabPicker() {
  if (tabs.size() >= HomeTabsStore::MAX_TABS) {
    RenderLock lock(*this);
    BookActions::drawToast(renderer, tr(STR_MAX_TABS_REACHED));
    return;
  }
  auto folders = availableFoldersForNewTab();
  if (folders.empty()) {
    RenderLock lock(*this);
    BookActions::drawToast(renderer, tr(STR_NO_MORE_FOLDERS));
    return;
  }
  optionsPopup.show(tr(STR_ADD_TAB), folders, 0, [this, folders](const int selected) {
    if (selected < 0 || selected >= static_cast<int>(folders.size())) {
      requestUpdate();
      return;
    }
    addFolderTab(folders[static_cast<size_t>(selected)]);
  });
  requestUpdate();
}

void BookshelfActivity::addFolderTab(const std::string& folder) {
  if (folder.empty() || tabs.size() >= HomeTabsStore::MAX_TABS) {
    requestUpdate();
    return;
  }
  tabs.push_back({HomeTabsStore::Source::Folder, "", folder, ""});
  persistTabs();
  // Unlike pinSeriesAsTab(), this switches straight to the new tab -- it was
  // explicitly asked for via the Menu's Add Tab flow, so showing it
  // immediately is the whole point, rather than leaving the user to find it
  // themselves.
  switchTab(static_cast<int>(tabs.size()) - 1);
}

void BookshelfActivity::showNavMenu() {
  std::vector<std::string> options = {std::string(tr(STR_ADD_TAB)), std::string(tr(STR_BROWSE_FILES)),
                                      std::string(tr(STR_JUMP_TO_LETTER)), std::string(tr(STR_SETTINGS_TITLE))};
  optionsPopup.show(tr(STR_MENU), options, -1, [this](const int selected) {
    if (selected == 0) {
      showAddTabPicker();
    } else if (selected == 1) {
      openFileBrowser();
    } else if (selected == 2) {
      showLetterJumpPicker();
    } else if (selected == 3) {
      // SettingsActivity::closeRootSettings() calls onGoHome() -- a full
      // activityManager.goHome(), tearing down and clearing the WHOLE
      // activity stack -- unless constructed with returnToParentOnClose=true,
      // in which case it calls finishToParent() instead, an ordinary pop.
      // Confirmed by tracing a real eink-qemu run with temporary diagnostics:
      // a bare pushActivity()/startActivityForResult() call here still went
      // through onGoHome() on the way out (this activity's own `this` pointer
      // changed across the round trip, proving a fresh instance, not the same
      // one resuming) -- the push/pop-based result handler never even fired.
      // returnToParentOnClose=true is the real escape hatch; FrontlightPanel-
      // Activity::openGlobalSettings() already uses the identical
      // construct-with-true-then-startActivityForResult() pattern for the
      // same reason. With it, returning here correctly resumes this same
      // activity (the tab the user was on stays selected) and the handler
      // below actually runs, re-checking content for anything Settings
      // changed that this tab's own display depends on (e.g.
      // SETTINGS.seriesCollections).
      startActivityForResult(makeUniqueNoThrow<SettingsActivity>(renderer, mappedInput, /*dismissOnUpSwipe=*/false,
                                                                 /*returnToParentOnClose=*/true),
                             [this](const ActivityResult&) {
                               // The fast in-place resume above only covers
                               // content Settings can change WHILE staying on
                               // Bookshelf (e.g. seriesCollections) -- it says
                               // nothing about the UI Theme row itself.
                               // Picking a different theme here used to leave
                               // this same stale BookshelfActivity on screen
                               // (confirmed live via eink-qemu: Display > UI
                               // Theme > Lyra > back still showed Bookshelf's
                               // own Recent/Home/Collections/Menu tab bar, not
                               // Lyra's Home screen) until some later,
                               // unrelated navigation happened to call
                               // goHome() and pick up the change -- every
                               // OTHER Home theme avoids this because its own
                               // Settings entry point (ActivityManager::
                               // goToSettings(), from HomeActivity's Settings
                               // menu item) always tears down via the full
                               // onGoHome() path instead, so it is never
                               // sitting on a stale activity to fall out of
                               // sync with uiTheme to begin with. Re-dispatch
                               // here only if the theme actually changed away
                               // from Bookshelf -- goHome() itself re-checks
                               // SETTINGS.uiTheme and constructs whichever
                               // theme's Home activity is now selected,
                               // replacing this one; staying on Bookshelf
                               // keeps the fast, tab-preserving resume.
                               if (SETTINGS.uiTheme != CrossPointSettings::UI_THEME::BOOKSHELF) {
                                 activityManager.goHome();
                                 return;
                               }
                               rebuildCurrentTabContent();
                               requestUpdate();
                             });
    } else {
      requestUpdate();
    }
  });
  requestUpdate();
}

// --- A-Z jump index ----------------------------------------------------

std::vector<std::pair<int, int>> BookshelfActivity::letterIndex() const {
  // (bucket, position in the current tab's own order) for each visible item.
  std::vector<std::pair<int, int>> out;
  const auto source = tabs[static_cast<size_t>(currentTabIndex)].source;
  if (source == HomeTabsStore::Source::Collections && openSeriesGroup < 0) {
    // The stacks grid itself: keyed by each stack's own displayName (a
    // series' real metadata string, or a user collection's name), matching
    // upstream's own View::Collections key.
    for (size_t i = 0; i < seriesGroups.size(); ++i) {
      out.push_back({letterSlot(seriesGroups[i].displayName), static_cast<int>(i)});
    }
  } else if ((source == HomeTabsStore::Source::Collections || source == HomeTabsStore::Source::PinnedSeries) &&
             openSeriesGroup >= 0 && openSeriesGroup < static_cast<int>(seriesGroups.size())) {
    // Drilled into one group's own books (Collections drill-down, or a
    // PinnedSeries tab, which is always drilled -- see rebuildSingleSeries-
    // Group()'s own doc comment): keyed by title, matching upstream's
    // fallback key for every case that isn't its Collections-stacks view.
    const auto& books = seriesGroups[static_cast<size_t>(openSeriesGroup)].books;
    for (size_t i = 0; i < books.size(); ++i) {
      out.push_back({letterSlot(books[i].title), static_cast<int>(i)});
    }
  } else {
    // Home/Recent/Folder: the plain spine list, keyed by title.
    for (size_t i = 0; i < spineBooks.size(); ++i) {
      out.push_back({letterSlot(spineBooks[i].book.title), static_cast<int>(i)});
    }
  }
  return out;
}

void BookshelfActivity::jumpToLetter(const int slot) {
  for (const auto& [s, pos] : letterIndex()) {
    if (s != slot) continue;
    const auto source = tabs[static_cast<size_t>(currentTabIndex)].source;
    if (source == HomeTabsStore::Source::Collections || source == HomeTabsStore::Source::PinnedSeries) {
      // gridPage = pos / gridCellsPerPage, matching handleGridSwipe()'s own
      // math exactly -- and its same cache-invalidation discipline:
      // HomeCoverCache's slots are keyed by on-screen cell position, not by
      // which book is shown there, so a page jump must invalidate it too or
      // a stale cover from the page just left paints back over the new one.
      if (gridCellsPerPage > 0) gridPage = pos / gridCellsPerPage;
      coverCache.invalidate();
    } else {
      // The list tabs have no discrete page to snap to (this activity's
      // ListNav scrolls continuously -- see this class's own doc comment for
      // why that's a deliberate difference from upstream, not an oversight);
      // jumping here means scrolling the matched row to the top of view.
      topIndex = pos;
    }
    requestUpdate();
    return;
  }
}

void BookshelfActivity::showLetterJumpPicker() {
  // A plain literal array, not per-call std::string construction -- the
  // labels never vary, only which ones are enabled does.
  static constexpr const char* const kLetterLabels[27] = {"#", "A", "B", "C", "D", "E", "F", "G", "H", "I",
                                                            "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S",
                                                            "T", "U", "V", "W", "X", "Y", "Z"};
  bool has[27] = {};
  for (const auto& [s, pos] : letterIndex()) {
    (void)pos;
    has[static_cast<size_t>(s)] = true;
  }
  std::vector<bool> disabled(27);
  for (int i = 0; i < 27; ++i) disabled[static_cast<size_t>(i)] = !has[i];
  optionsPopup.show(tr(STR_JUMP_TO_LETTER), kLetterLabels, 27, -1, [this](const int selected) {
    if (selected < 0 || selected >= 27) {
      requestUpdate();
      return;
    }
    jumpToLetter(selected);
  });
  optionsPopup.setDisabledOptions(disabled);
  requestUpdate();
}
