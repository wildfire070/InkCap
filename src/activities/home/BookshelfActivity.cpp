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
constexpr int16_t TAB_BAR_HEIGHT = 44;
constexpr int16_t FEATURED_HEIGHT = 140;
constexpr int16_t PREVIEW_HEIGHT = 96;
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

bool bookIsPinned(const std::string& path) {
  const auto& books = RECENT_BOOKS.getBooks();
  const auto it = std::find_if(books.begin(), books.end(), [&path](const RecentBook& b) { return b.path == path; });
  return it != books.end() && it->pinned;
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
  rebuildRows();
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
  fui::ActionEvent event{};
  const auto snapshot = touchSnapshotFrom(mappedInput);
  if (snapshot.touchPressed || snapshot.touchReleased || snapshot.touchHeld) {
    app.route(snapshot);
  }
}

void BookshelfActivity::render(RenderLock&&) {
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
  } else {
    self->switchTab(event.value == static_cast<int16_t>(HomeTab::Home) ? HomeTab::Home : HomeTab::Recent);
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
  std::array<fui::TabItem, 4> tabItems{};
  int count = 0;
  tabItems[count].label = tr(STR_LIBRARY_RECENTLY_OPENED);
  tabItems[count].value = static_cast<int16_t>(HomeTab::Recent);
  tabItems[count].selected = currentTab == HomeTab::Recent;
  ++count;
  tabItems[count].label = tr(STR_HOME);
  tabItems[count].value = static_cast<int16_t>(HomeTab::Home);
  tabItems[count].selected = currentTab == HomeTab::Home;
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
