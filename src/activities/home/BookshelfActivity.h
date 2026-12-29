#pragma once

#include <FreeInkApp.h>
#include <FreeInkUIGfxRenderer.h>
#include <LibraryIndexFile.h>

#include <memory>
#include <string>
#include <vector>

#include "HomeTabsStore.h"
#include "RecentBooksStore.h"
#include "SeriesNameOverrideStore.h"
#include "activities/Activity.h"
#include "components/HomeCoverCache.h"
#include "components/OptionLabels.h"
#include "components/OptionPopup.h"
#include "components/media/cover-grid.h"

// Bookshelf home theme: an editable tab bar (HomeTabsStore) over
// girlwithakeyboard/crosspoint-bookshelf's real default architecture (its own
// tab bar is RECENT/HOME/COLLECTIONS by default, with folders and pinned
// series as user-added tab types), not Phase 1's original
// one-tab-per-top-level-folder design, which this replaced. Replaces
// HomeActivity entirely when CrossPointSettings::UI_THEME::BOOKSHELF is
// selected -- see ActivityManager::goHome(), which launches this the same
// way it already launches a dessen Home Launcher app instead of HomeActivity.
//
// Editable tabs (this phase): tabs are a persisted std::vector<TabDef>
// (HomeTabsStore), defaulting to today's fixed Recent/Home/Collections trio
// so an upgrade is invisible. Long-press any tab to rename / move left /
// move right / delete (the last remaining tab can't be deleted). The
// trailing "Menu" tab replaces the old direct Files/Settings icon-tabs with
// a small dropdown (Add Tab / Browse Files / Settings), matching upstream's
// own menu-driven access to those screens -- Add Tab lists top-level folders
// not already added, each becoming its own Source::Folder tab (one folder's
// books, Spines look, title order -- no per-tab Look/Order choice in this
// bounded v1, and no Favourites/Reading/Finished/Unread/user-Collection
// sources yet, all deferred to their own later items per CLAUDE.md). Add Tab
// lives in this dropdown rather than its own trailing tab-bar slot -- a 5th
// textual slot pushed the whole bar's layout into an illegible fallback, see
// drawTabs()'s own comment. MAX_TABS bounds how many tabs can ever be
// stored, independent of how many fit on screen at once.
//
// Home lists every book in the library as compact "spine" rows, grouped and
// labelled by top-level folder via an inline heading before each folder's
// first row (ListItem::sectionHeading), matching upstream's black-pill
// grouping within one continuous shelf. Recent lists RecentBooksStore's own
// chronological list, ungrouped (folders have no meaning there); a Folder
// tab lists just that one folder, also ungrouped (there is nothing else to
// group it by). All three show pinned/currently-reading books face-out
// above the list; tap-to-preview before opening; long-press reuses the
// existing book-action menu. Collections groups every series with 2+ books
// into its own stack (from the book's own series metadata, independent of
// folder membership) in a paginated cover grid, with a drill-down into each
// series' own books -- gated behind CrossPointSettings::seriesCollections.
// Long-press on a drill-down (or Recent/Home/Folder) book reuses the
// existing book-action menu; long-press on a stack itself opens a Rename /
// Reset-to-original-name / Pin-as-a-tab menu (SeriesNameOverrideStore) --
// three of upstream's own 4 stack-menu options (Rename, Reset name,
// Pin-as-a-tab, Delete-a-user-collection); Delete only ever applies to a
// user-made collection in upstream's own design, never a series stack, so
// it still has nothing to attach to here. Pinning a series opens a
// Source::PinnedSeries tab: the exact same drill-down view as Collections,
// permanently showing just that one series, with no stacks grid underneath
// it to back out to.
//
// Still later phases (see the project's own CLAUDE.md for the full phase
// breakdown), not built here: user Collections, the A-Z jump index, and the
// reading calendar.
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
  int simulatorRowCount() const { return rowCount(); }
  int simulatorFeaturedCount() const { return static_cast<int>(featured.size()); }
  void simulatorSelectTab(int tab) { switchTab(tab); }
  void simulatorTapRow(int row) { handleRowTap(row); }
#endif

 private:
  struct ShelfRow {
    RecentBook book;
    std::string folder;  // Home tab only: top-level folder name, for section headings
  };

  // Every series with 2+ books, from the book's own series metadata (not
  // folder membership) -- shown on the Collections tab as a stack, matching
  // girlwithakeyboard/crosspoint-bookshelf's Series-as-Collections feature.
  struct SeriesGroup {
    std::string name;         // the real series metadata string -- grouping/sort key, SeriesNameOverrideStore lookup key
    std::string displayName;  // name, or a user-chosen override from SeriesNameOverrideStore -- what's actually shown
    std::vector<RecentBook> books;            // series order; unknown-position books trail, title order
    std::vector<std::string> positionLabels;  // "1" / "3.5" / "" (unknown), aligned with books
  };

  // 2nd template arg is MaxHandlers: Tab/Row/Featured/Grid, one each.
  using UiApp = freeink::ui::FreeInkApp<28, 4>;

  static void listScreen(UiApp::ScreenType& screen, void* user);
  static void onTabEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onRowEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onFeaturedEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onHeaderEvent(const freeink::ui::ActionEvent& event, void* user);
  static void onGridEvent(const freeink::ui::ActionEvent& event, void* user);
  static void provideRow(void* user, uint16_t row, freeink::ui::ListItem& item);
  static freeink::ui::CoverGridItem provideGridItem(uint16_t index, void* user);
  static bool gridCoverPainter(freeink::ui::DrawTarget& target, freeink::ui::Rect rect,
                               const freeink::ui::CoverGridItem& item, uint16_t index, void* user);

  void buildScreen(UiApp::ScreenType& screen);
  freeink::ui::Rect drawTabs(UiApp::ScreenType& screen, freeink::ui::Rect rect);
  freeink::ui::Rect drawFeatured(UiApp::ScreenType& screen, freeink::ui::Rect rect);
  bool paintFeaturedCover(freeink::ui::DrawTarget& target, freeink::ui::Rect rect, size_t index);
  void drawPreviewCard(UiApp::ScreenType& screen, freeink::ui::Rect rect);
  void drawCollections(UiApp::ScreenType& screen);
  void drawStackVisual(freeink::ui::Rect cover, const SeriesGroup& group, size_t slot);
  void drawSeriesPositionBadge(freeink::ui::Rect cover, const std::string& label);

  bool ensureIndexReady();
  void rebuildRows();
  void rebuildSeriesGroups();
  void rebuildSingleSeriesGroup(const std::string& seriesKey, const std::string& displayName);
  void rebuildCurrentTabContent();
  int rowCount() const { return static_cast<int>(spineBooks.size()); }
  int gridItemCount() const;
  void handleGridSwipe(MappedInputManager::SwipeDir dir);
  bool readRow(int row, RecentBook& out);
  static bool isPinned(const std::string& path);
  bool isCurrentlyReading(const std::string& path) const;
  void switchTab(int index);
  void openBook(const std::string& path);
  void handleRowTap(int row);
  void handleFeaturedTap(int index);
  void handleGridTap(int index);
  void handleGridLongPress(int index);
  void showStackMenu(int groupIndex);
  void promptRenameSeries(const std::string& key);
  void applySeriesNameOverride(const std::string& key);
  void pinSeriesAsTab(const std::string& seriesKey);
  void showBookActionMenu(const std::string& path, const std::string& title, bool isRecent);
  void reloadAfterBookAction();
  void openFileBrowser();
  void showNavMenu();

  // Tab bar editing: rename/move/delete an existing tab, add a new one.
  std::string tabLabel(const HomeTabsStore::TabDef& t) const;
  void persistTabs();
  void showTabEditor(int index);
  void promptRenameTab(int index);
  void moveTab(int index, int delta);
  void deleteTab(int index);
  void showAddTabPicker();
  std::vector<std::string> availableFoldersForNewTab();
  void addFolderTab(const std::string& folder);

  freeink::ui::GfxRendererTarget uiTarget;
  UiApp app;
  freeink::ui::ListNav listNav;
  HomeCoverCache coverCache;
  // Reused for every modal this activity shows (never two at once): a
  // Collections stack's Rename/Reset/Pin-as-a-tab menu, a tab's own
  // Rename/Move/Delete editor, the add-folder-tab picker, and the trailing
  // "Menu" tab's Browse Files/Settings dropdown.
  OptionPopup optionsPopup;

  library::LibraryIndexFile index{true};
  bool indexReady = false;

  std::vector<HomeTabsStore::TabDef> tabs;
  int currentTabIndex = 0;

  std::vector<ShelfRow> spineBooks;  // non-featured rows in the current tab, title order (Home: folder-grouped)
  // provideRow()'s scratch: item.label/subtitle point into this, which must
  // outlive the call (c_str() into a provideRow()-local copy dangles the
  // moment the function returns, before the list actually draws it).
  ShelfRow rowScratch;
  std::vector<RecentBook> featured;    // pinned/currently-reading books for the current tab, face-out
  size_t featuredDrawIndex = 0;        // which `featured` entry drawFeatured()'s current bookCard() call is for

  int previewRow = -1;  // spine row index currently showing a preview card instead of opening on tap
  std::string previewPath;
  std::string previewTitle;
  std::string previewAuthor;

  bool showSelection = false;
  int selection = 0;
  int topIndex = 0;

  std::vector<SeriesGroup> seriesGroups;  // Collections tab: every qualifying series, name order
  int openSeriesGroup = -1;  // -1 = Collections grid of stacks; >=0 = drilled into that group's books
  // CoverGridProps::topIndex and the badge TextStyle, read by the static cover
  // painter -- it has no other way to reach the current draw call's state.
  uint16_t gridTopIndex = 0;
  freeink::ui::TextStyle gridBadgeText{};
  int gridPage = 0;          // current Collections page (stacks or drill-down), swipe-driven
  int gridCellsPerPage = 0;  // how many cells the last drawCollections() call fit on one page

  std::string pathScratch;
  std::unique_ptr<uint32_t[]> folderOffsets;
  uint16_t folderStride = 0;
};
