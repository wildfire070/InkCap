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
#include "FavouriteBooksStore.h"
#include "components/UIThemeTokens.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "components/icons/listIcons.h"

namespace fui = freeink::ui;

namespace {
constexpr fui::ActionId ACTION_TAB = 1;
constexpr fui::ActionId ACTION_ROW = 2;
constexpr fui::ActionId ACTION_FEATURED = 3;
constexpr fui::ActionId ACTION_GRID = 4;
constexpr int16_t TAB_BAR_HEIGHT = 44;
constexpr int16_t FEATURED_HEIGHT = 140;
constexpr int16_t PREVIEW_HEIGHT = 96;
constexpr int16_t SERIES_HEADER_HEIGHT = 32;
constexpr int16_t PAGE_INDICATOR_HEIGHT = 28;
constexpr int GRID_COLUMNS = 3;
// Values on top of the two real tab values (HomeTab::Recent=0, HomeTab::Home=1)
// in the tab bar, for the two trailing navigation tabs (Files, Settings) that
// ride the same TabBarProps row.
constexpr int TAB_VALUE_FILES_OFFSET = 1000;
constexpr int TAB_VALUE_SETTINGS_OFFSET = 1001;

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
    applySharedUiTheme(app, uiTarget);
    app.on(ACTION_TAB, &BookshelfActivity::onTabEvent, this);
    app.on(ACTION_ROW, &BookshelfActivity::onRowEvent, this);
    app.on(ACTION_FEATURED, &BookshelfActivity::onFeaturedEvent, this);
    app.on(ACTION_GRID, &BookshelfActivity::onGridEvent, this);
    app.setScreen(&BookshelfActivity::listScreen, this);
  }
  indexReady = false;
  currentTab = HomeTab::Recent;
  rebuildRows();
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

  const auto classify = [this](RecentBook&& book, std::string&& folder) {
    if (isCurrentlyReading(book.path) || book.pinned) {
      if (featured.size() < 4) featured.push_back(std::move(book));
      return;
    }
    spineBooks.push_back({std::move(book), std::move(folder)});
  };

  if (currentTab == HomeTab::Recent) {
    for (const auto& recent : RECENT_BOOKS.getBooks()) classify(RecentBook(recent), std::string());
    std::sort(spineBooks.begin(), spineBooks.end(),
             [](const ShelfRow& a, const ShelfRow& b) { return a.book.title < b.book.title; });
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
  coverCache.invalidate();
  if (!SETTINGS.seriesCollections || !ensureIndexReady()) return;
  if (!MemoryBudget::hasHeap(MemoryBudget::snapshot(), HOME_WALK_MIN_FREE_HEAP, HOME_WALK_MIN_MAX_ALLOC_HEAP)) {
    LOG_ERR("BOOKSHELF", "Skipping Collections walk: heap too tight");
    return;
  }

  struct Candidate {
    std::string series;
    RecentBook book;
    float position = 0.0f;
    bool hasPosition = false;
  };
  std::vector<Candidate> candidates;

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
    if (!index.readPath(record, pathScratch)) continue;
    if (!index.readDisplayText(record, title, author)) continue;
    uint32_t positionBits = library::CLIX_UNKNOWN_SERIES_POSITION;
    const bool hasPosition =
        index.readSeriesPosition(record, positionBits) && positionBits != library::CLIX_UNKNOWN_SERIES_POSITION;
    RecentBook book;
    book.path = pathScratch;
    book.title = title;
    book.author = author;
    book.pinned = bookIsPinned(pathScratch);
    candidates.push_back({seriesScratch, std::move(book), hasPosition ? library::decodeSeriesPosition(positionBits) : 0.0f,
                          hasPosition});
  }

  // Sort once by (series, known-position-first, position-or-title); a single
  // contiguous-run pass below then builds each group in its final book order,
  // the same stable-sort-then-boundary-detect trick rebuildRows() already uses
  // for folder sections.
  std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
    if (a.series != b.series) return a.series < b.series;
    if (a.hasPosition != b.hasPosition) return a.hasPosition > b.hasPosition;
    if (a.hasPosition) return a.position < b.position;
    return a.book.title < b.book.title;
  });
  for (auto& c : candidates) {
    if (seriesGroups.empty() || seriesGroups.back().name != c.series) {
      seriesGroups.push_back(SeriesGroup{c.series, SERIES_NAME_OVERRIDES.displayNameFor(c.series), {}, {}});
    }
    seriesGroups.back().positionLabels.push_back(c.hasPosition ? formatSeriesPosition(c.position) : std::string());
    seriesGroups.back().books.push_back(std::move(c.book));
  }
  seriesGroups.erase(
      std::remove_if(seriesGroups.begin(), seriesGroups.end(), [](const SeriesGroup& g) { return g.books.size() < 2; }),
      seriesGroups.end());
  std::sort(seriesGroups.begin(), seriesGroups.end(),
           [](const SeriesGroup& a, const SeriesGroup& b) { return a.name < b.name; });

  coverCache.invalidate();
  if (!seriesGroups.empty()) coverCache.begin();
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

void BookshelfActivity::switchTab(const HomeTab tab) {
  if (tab == currentTab) return;
  currentTab = tab;
  selection = 0;
  topIndex = 0;
  showSelection = false;
  openSeriesGroup = -1;
  gridPage = 0;
  if (tab == HomeTab::Collections) {
    rebuildSeriesGroups();
  } else {
    rebuildRows();
  }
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
  rebuildRows();
  requestUpdate();
}

void BookshelfActivity::openFileBrowser() { activityManager.goToFileBrowser(); }

void BookshelfActivity::showBookActionMenu(const std::string& path, const std::string& title, const bool isRecent) {
  auto items = BookActions::buildBookActionItems(path, isRecent);
  items.insert(items.begin(), {FileBrowserAction::Rename, StrId::STR_RENAME});
  if (BookActions::canSendNearby(path)) {
    items.push_back({FileBrowserAction::SendNearby, StrId::STR_SEND_NEARBY_BOOK});
  }
  startActivityForResult(
      makeUniqueNoThrow<FileBrowserActionActivity>(renderer, mappedInput, title, std::move(items)),
      [this, path, title](const ActivityResult& result) {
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
                    BookActions::clearFileMetadata(path);
                    Storage.remove(path.c_str());
                    library::invalidateLibraryIndex();
                    RECENT_BOOKS.removeByPath(path);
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
            if (RECENT_BOOKS.removeByPath(path)) reloadAfterBookAction();
            return;
          case FileBrowserAction::ToggleCompleted: {
            bool completed = false;
            BookActions::toggleBookCompleted(path, title, completed, true);
            reloadAfterBookAction();
            return;
          }
          case FileBrowserAction::ArchiveBook:
          case FileBrowserAction::RestoreBook:
          case FileBrowserAction::ArchiveFic:
          case FileBrowserAction::RestoreFic:
          case FileBrowserAction::SyncProgress:
          case FileBrowserAction::SendNearby:
          case FileBrowserAction::MarkForLater:
          case FileBrowserAction::UnmarkForLater:
          case FileBrowserAction::ToggleBookStatsTracking:
          case FileBrowserAction::ReadingStats:
          case FileBrowserAction::DeleteCache:
          case FileBrowserAction::DeleteStats:
          case FileBrowserAction::EpubRenderMode:
          case FileBrowserAction::ResetReaderSettings:
            // Not yet wired into the Bookshelf long-press menu (Phase 1 scope:
            // PinToHome/UnpinFromHome, BookInfo, ToggleCompleted, Rename, Delete,
            // plus RemoveFromRecents when shown). BookActions::handleBookAction()
            // above already owns the first four of these when it applies.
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
  if (stackMenuPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return;
  if (currentTab == HomeTab::Collections) {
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
  }
  fui::ActionEvent event{};
  const auto snapshot = touchSnapshotFrom(mappedInput);
  if (snapshot.touchPressed || snapshot.touchReleased || snapshot.touchHeld) {
    app.route(snapshot);
  }
}

void BookshelfActivity::render(RenderLock&&) {
  if (stackMenuPopup.processRender(renderer, mappedInput)) return;
  renderer.clearScreen();
  app.render();
  renderer.displayBuffer();
}

void BookshelfActivity::listScreen(UiApp::ScreenType& screen, void* user) {
  static_cast<BookshelfActivity*>(user)->buildScreen(screen);
}

void BookshelfActivity::onTabEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<BookshelfActivity*>(user);
  if (event.value == TAB_VALUE_FILES_OFFSET) {
    self->openFileBrowser();
  } else if (event.value == TAB_VALUE_SETTINGS_OFFSET) {
    activityManager.pushActivity(makeUniqueNoThrow<SettingsActivity>(self->renderer, self->mappedInput));
  } else if (event.value == static_cast<int16_t>(HomeTab::Collections) && self->currentTab == HomeTab::Collections &&
            self->openSeriesGroup >= 0) {
    // Already on Collections and drilled into one series: tapping the tab
    // again backs out to the stacks grid instead of being the usual no-op
    // switchTab() gives an already-selected tab.
    self->openSeriesGroup = -1;
    self->gridPage = 0;
    self->requestUpdate();
  } else if (event.value == static_cast<int16_t>(HomeTab::Home)) {
    self->switchTab(HomeTab::Home);
  } else if (event.value == static_cast<int16_t>(HomeTab::Collections)) {
    self->switchTab(HomeTab::Collections);
  } else {
    self->switchTab(HomeTab::Recent);
  }
}

void BookshelfActivity::onRowEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<BookshelfActivity*>(user);
  if (event.value < 0 || event.value >= self->rowCount()) return;
  self->selection = event.value;
  self->showSelection = false;
  RecentBook book;
  if (!self->readRow(event.value, book)) return;
  if (event.longPress) {
    self->showBookActionMenu(book.path, book.title, self->currentTab == HomeTab::Recent);
  } else {
    self->handleRowTap(event.value);
  }
}

void BookshelfActivity::onFeaturedEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<BookshelfActivity*>(user);
  if (event.longPress) {
    if (event.value < 0 || event.value >= static_cast<int>(self->featured.size())) return;
    const auto& book = self->featured[static_cast<size_t>(event.value)];
    self->showBookActionMenu(book.path, book.title, self->currentTab == HomeTab::Recent);
  } else {
    self->handleFeaturedTap(event.value);
  }
}

void BookshelfActivity::onGridEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<BookshelfActivity*>(user);
  if (event.longPress) {
    self->handleGridLongPress(event.value);
  } else {
    self->handleGridTap(event.value);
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
  const auto& group = seriesGroups[static_cast<size_t>(groupIndex)];
  const std::string key = group.name;
  const std::string title = group.displayName;
  std::vector<std::string> options = {std::string(tr(STR_RENAME))};
  if (SERIES_NAME_OVERRIDES.hasOverride(key)) options.emplace_back(tr(STR_RESET_SERIES_NAME));
  stackMenuPopup.show(title.c_str(), options, 0, [this, key](const int selected) {
    if (selected == 0) {
      promptRenameSeries(key);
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

void BookshelfActivity::applySeriesNameOverride(const std::string& key) {
  for (auto& group : seriesGroups) {
    if (group.name == key) {
      group.displayName = SERIES_NAME_OVERRIDES.displayNameFor(key);
      return;
    }
  }
}

void BookshelfActivity::handleGridSwipe(const MappedInputManager::SwipeDir dir) {
  const int count = gridItemCount();
  if (gridCellsPerPage <= 0 || count <= gridCellsPerPage) return;  // everything already fits one page
  const int pageCount = (count + gridCellsPerPage - 1) / gridCellsPerPage;
  const int delta = dir == MappedInputManager::SwipeDir::Up ? 1 : -1;
  const int next = std::clamp(gridPage + delta, 0, pageCount - 1);
  if (next == gridPage) return;
  gridPage = next;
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
  const bool isNewFolder = self->currentTab == HomeTab::Home && !self->spineBooks[row].folder.empty() &&
                           (row == 0 || self->spineBooks[row - 1].folder != self->spineBooks[row].folder);
  self->rowScratch = self->spineBooks[row];
  item.label = self->rowScratch.book.title.c_str();
  if (!self->rowScratch.book.author.empty()) item.subtitle = self->rowScratch.book.author.c_str();
  item.icon = listIconFor(
      BookActions::isBookCompletedForList(self->rowScratch.book.path) ? UIIcon::BookCheck
                                                                        : UITheme::getFileIcon(self->rowScratch.book.path),
      28);
  item.actionValue = static_cast<int16_t>(row);
  // Home tab only: an inline folder-name heading before each new folder's first
  // row, matching upstream's grouped-shelf pill labels -- Recent has no folder
  // concept, so its rows never carry one.
  if (isNewFolder) item.sectionHeading = self->rowScratch.folder.c_str();
}

fui::Rect BookshelfActivity::drawTabs(UiApp::ScreenType& screen, fui::Rect rect) {
  std::array<fui::TabItem, 5> tabItems{};
  int count = 0;
  tabItems[count].label = tr(STR_LIBRARY_RECENTLY_OPENED);
  tabItems[count].value = static_cast<int16_t>(HomeTab::Recent);
  tabItems[count].selected = currentTab == HomeTab::Recent;
  ++count;
  tabItems[count].label = tr(STR_HOME);
  tabItems[count].value = static_cast<int16_t>(HomeTab::Home);
  tabItems[count].selected = currentTab == HomeTab::Home;
  ++count;
  tabItems[count].label = tr(STR_COLLECTIONS);
  tabItems[count].value = static_cast<int16_t>(HomeTab::Collections);
  tabItems[count].selected = currentTab == HomeTab::Collections;
  ++count;
  tabItems[count].value = TAB_VALUE_FILES_OFFSET;
  tabItems[count].icon = fui::bitmapFromIcon(icon_folder_32);
  ++count;
  tabItems[count].value = TAB_VALUE_SETTINGS_OFFSET;
  tabItems[count].icon = fui::bitmapFromIcon(icon_lyra_settings_32);
  ++count;

  fui::TabBarProps tabs;
  tabs.tabs = tabItems.data();
  tabs.count = static_cast<uint8_t>(count);
  tabs.layout = fui::TabBarLayout::ContentWidth;
  tabs.action = ACTION_TAB;
  tabs.inputMask = fui::InputTouch;
  tabs.iconSize = 32;  // matches icon_folder_32 / icon_lyra_settings_32
  tabs.gap = 4;
  tabs.tabStyles.selected.background = fui::Paint::solid(fui::Color::Black);
  tabs.tabStyles.selected.foreground = fui::Paint::solid(fui::Color::White);
  fui::tabBar(screen.frame(), rect, tabs);
  return rect;
}

fui::Rect BookshelfActivity::drawFeatured(UiApp::ScreenType& screen, fui::Rect rect) {
  coverCache.prepare();
  const auto& theme = screen.theme();
  const int count = static_cast<int>(featured.size());
  if (count == 0) return rect;
  const int visible = std::min(count, 2);
  const int16_t slotWidth = static_cast<int16_t>(rect.width / visible);
  for (int i = 0; i < visible; ++i) {
    const auto& book = featured[static_cast<size_t>(i)];
    fui::BookCardProps card;
    card.title = book.title.c_str();
    card.author = book.author.empty() ? nullptr : book.author.c_str();
    card.action = ACTION_FEATURED;
    card.value = static_cast<int16_t>(i);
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
  return coverCache.paint(rect, featuredDrawIndex, thumbPath);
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

  if (currentTab == HomeTab::Collections) {
    drawCollections(screen);
    GUI.drawHeader(renderer, UITheme::getHeaderRect(renderer, UITheme::getInstance().getMetrics().homeTopPadding),
                   nullptr);
    return;
  }

  if (spineBooks.empty() && featured.empty()) {
    screen.centeredText(currentTab == HomeTab::Recent ? tr(STR_NO_RECENT_BOOKS) : tr(STR_LIBRARY_EMPTY),
                        theme.bodyText);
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
  GUI.drawHeader(renderer, UITheme::getHeaderRect(renderer, UITheme::getInstance().getMetrics().homeTopPadding),
                 nullptr);
}
