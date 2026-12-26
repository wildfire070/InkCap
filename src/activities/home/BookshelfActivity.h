#pragma once

#include <FreeInkApp.h>
#include <FreeInkUIGfxRenderer.h>
#include <LibraryIndexFile.h>

#include <memory>
#include <string>
#include <vector>

#include "RecentBooksStore.h"
#include "activities/Activity.h"
#include "components/HomeCoverCache.h"
#include "components/OptionLabels.h"

// Bookshelf home theme: library folders become shelf tabs, books list as
// compact "spine" rows within a shelf, and the pinned/currently-reading
// book(s) for that shelf show face-out with a real cover above the list.
// Replaces HomeActivity entirely when CrossPointSettings::UI_THEME::BOOKSHELF
// is selected -- see ActivityManager::goHome(), which launches this the same
// way it already launches a dessen Home Launcher app instead of HomeActivity.
//
// Phase 1 of a staged build (see the project's own CLAUDE.md for the full
// phase breakdown): one fixed "Recent" shelf plus every top-level library
// folder, tap-to-preview before opening, the existing long-press book-action
// menu, and Browse Files from a header button. Editable tabs, user
// Collections, series stacking, the A-Z jump index and the reading calendar
// are later phases, not built here.
class BookshelfActivity final : public Activity {
 public:
  BookshelfActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isHomeActivity() const override { return true; }
  bool isUsableBootScreen() const override { return true; }

#ifdef SIMULATOR
  int simulatorShelfCount() const { return static_cast<int>(shelves.size()); }
  int simulatorCurrentShelf() const { return currentShelf; }
  int simulatorRowCount() const { return rowCount(); }
  int simulatorFeaturedCount() const { return static_cast<int>(featured.size()); }
  void simulatorSelectShelf(int index) { switchShelf(index); }
  void simulatorTapRow(int row) { handleRowTap(row); }
#endif

 private:
  struct Shelf {
    std::string name;
    bool isRecent = false;
    uint16_t bookCount = 0;
  };

  using UiApp = freeink::ui::FreeInkApp<28, 3>;

  static void listScreen(UiApp::ScreenType& screen, void* user);
  static void onTabEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onRowEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onFeaturedEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onHeaderEvent(const freeink::ui::ActionEvent& event, void* user);
  static void provideRow(void* user, uint16_t row, freeink::ui::ListItem& item);

  void buildScreen(UiApp::ScreenType& screen);
  freeink::ui::Rect drawTabs(UiApp::ScreenType& screen, freeink::ui::Rect rect);
  freeink::ui::Rect drawFeatured(UiApp::ScreenType& screen, freeink::ui::Rect rect);
  bool paintFeaturedCover(freeink::ui::DrawTarget& target, freeink::ui::Rect rect, size_t index);
  void drawPreviewCard(UiApp::ScreenType& screen, freeink::ui::Rect rect);

  bool ensureIndexReady();
  void rebuildShelves();
  void rebuildShelfRows();
  int rowCount() const { return static_cast<int>(spineBooks.size()); }
  bool readRow(int row, RecentBook& out);
  static bool isPinned(const std::string& path);
  bool isCurrentlyReading(const std::string& path) const;
  void switchShelf(int index);
  void openBook(const std::string& path);
  void handleRowTap(int row);
  void handleFeaturedTap(int index);
  void showBookActionMenu(const std::string& path, const std::string& title, bool isRecent);
  void reloadAfterBookAction();
  void openFileBrowser();

  freeink::ui::GfxRendererTarget uiTarget;
  UiApp app;
  freeink::ui::ListNav listNav;
  HomeCoverCache coverCache;

  library::LibraryIndexFile index{true};
  bool indexReady = false;

  std::vector<Shelf> shelves;  // [0] is always "Recent"
  int currentShelf = 0;

  std::vector<RecentBook> spineBooks;  // non-featured books in currentShelf, title order
  // provideRow()'s scratch: item.label/subtitle point into this, which must
  // outlive the call (c_str() into a provideRow()-local RecentBook dangles
  // the moment the function returns, before the list actually draws it).
  RecentBook rowScratch;
  std::vector<RecentBook> featured;    // pinned/currently-reading books for currentShelf, face-out
  size_t featuredDrawIndex = 0;        // which `featured` entry drawFeatured()'s current bookCard() call is for

  int previewRow = -1;  // spine row index currently showing a preview card instead of opening on tap
  std::string previewPath;
  std::string previewTitle;
  std::string previewAuthor;

  bool showSelection = false;
  int selection = 0;
  int topIndex = 0;

  std::string pathScratch;
  std::unique_ptr<uint32_t[]> folderOffsets;
  uint16_t folderStride = 0;
};
