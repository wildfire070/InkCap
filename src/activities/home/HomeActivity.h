#pragma once
#include <HalDisplay.h>
#include <ScreenInsets.h>

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "./FileBrowserActivity.h"
#include "QuickActions.h"
#include "activities/Activity.h"
#include "activities/reader/BookReadingStats.h"
#include "activities/reader/GlobalReadingStats.h"
#include "components/CoverGridHomeUi.h"
#include "components/OptionPopup.h"
#include "util/ButtonNavigator.h"

struct RecentBook;
struct Rect;

class HomeActivity final : public Activity {
 public:
  // Keep one rendered carousel frame in RAM. Additional frames remain available
  // through the SD snapshot cache and are paged in on demand.
  static constexpr int kCarouselFrameCount = 1;
  // Must be >= LyraCarouselMetrics::values.homeRecentBooksCount (asserted in .cpp)
  static constexpr int kMaxCachedBooks = 3;

 private:
#ifdef SIMULATOR
  friend struct BookmarkListSmokeTest;
  friend struct EpubReaderCompletionSmokeTest;
  friend struct PluginCatalogSmokeTest;
  friend struct ScreenCalibrationSmokeTest;
#endif
  ButtonNavigator buttonNavigator;
  std::unique_ptr<CoverGridHomeUi> coverGridUi;
  bool gridHasContinueReading = false;
  int selectorIndex = 0;
  int lastCarouselBookIndex = 0;  // remembered position when leaving carousel row
  int heldCoverIndex = -1;
  int carouselCoverTouchDownIndex = -1;
  bool carouselCoverTouchDownWasSelected = false;
  // Touch menus use a momentary pressed state. Keep it separate from the
  // keyboard selection so a returned Home screen cannot retain an icon tint.
  int carouselMenuTouchDownIndex = -1;
  bool recentsLoading = false;
  bool recentsLoaded = false;
  // Silent restarts keep the panel's previous frame. The first Home paint may
  // need a clean waveform so X4 panels do not diff against a WiFi screen.
  HalDisplay::RefreshMode initialRefreshMode = HalDisplay::FAST_REFRESH;
  bool hasReadingStats = false;
  bool hasBookmarks = false;
  bool hasClippings = false;
  bool hasOpdsServers = false;
  bool hasAo3Library = false;
  bool hasBookFusion = false;
  bool hasPlugins = false;
  bool minimalMenuOpen = false;
  bool minimalSuppressInitialFrontRelease = false;
  bool homeBookSwapLongPressHandled = false;
  bool quickActionsLongPowerHandled = false;
  int minimalMenuIndex = 0;
  int minimalHomeNavIndex = -1;
  bool coverRendered = false;      // Track if cover has been rendered once
  bool coverBufferStored = false;  // Track if cover buffer is stored
  // Cached cover pixels already include Dark Mode's image-polarity correction.
  // They must be redrawn rather than reused when the output polarity changes.
  bool coverBufferInverted = false;
  // Home can be entered while Back is still held (e.g. leaving Settings with
  // Back): ignore that stale release until a fresh press is seen here.
  bool backPressSeen = false;
  // BookFusion downloads awaiting a duplicate check are reviewed once per Home entry.
  bool downloadReviewChecked_ = false;
  // AO3 Receive uploads awaiting naming/duplicate review are reviewed once per Home entry,
  // right after boot -- so a received fic gets its "<title> - <author>" name within
  // seconds of the post-receive restart, not whenever the user next happens to open
  // the AO3 Library screen.
  bool ao3ReviewChecked_ = false;
  OptionPopup quickActionsPopup;
  uint8_t* coverBuffer = nullptr;  // HomeActivity's own buffer for cover image
  size_t coverBufferSize = 0;      // Bytes allocated to coverBuffer
  // Logical rect last passed to drawRecentBookCover. The cover snapshot only
  // needs to cover this region, not the entire framebuffer, so we cache the
  // tile instead of all 48 KB. Set in render() before the call.
  int coverRectX = 0;
  int coverRectY = 0;
  int coverRectW = 0;
  int coverRectH = 0;
  float currentBookProgressPercent = -1.0f;
  std::string currentBookChapterTitle;
  BookReadingStats currentBookStats;
  GlobalReadingStats globalStats;
  GlobalReadingStats allDevicesGlobalStats;
  bool showAllDevicesStats = false;

  // Per-book stats and progress cached at onEnter() to avoid SD reads during navigation.
  std::array<BookReadingStats, kMaxCachedBooks> cachedBookStats{};
  std::array<float, kMaxCachedBooks> cachedBookProgress{};
  bool bookStatsCached = false;

  uint8_t* carouselFrames[kCarouselFrameCount] = {};
  bool carouselFramesReady = false;
  bool carouselFramesInverted = false;
  bool carouselWarmupPending = false;
  ScreenInsets insetsBeforeFrontlightPanel;
  uint8_t themeBeforeFrontlightPanel = 0;
  uint8_t scaleBeforeFrontlightPanel = 0;
  uint32_t filenameFontBeforeFrontlightPanel = 0;
  uint8_t statusSizeBeforeFrontlightPanel = 0;

  std::vector<RecentBook> recentBooks;
  const HomeMenuItem initialMenuItem;
  std::string initialBookPath;

  // Rotates the companion's line so each visit to Home gets a different one
  // while it stays stable as the cursor moves around the menu.
  uint32_t companionQuoteIndex = 0;
  // Advances on every home repaint to drive the companion's walk cycle.
  uint32_t companionFrame = 0;
  // Width the menu was last drawn at. The companion can sit in the space beside
  // a narrowed menu, so touch must not claim the full row width there.
  int companionMenuWidth = 0;
  // How many menu rows fit on one page at the size the menu was last drawn,
  // per the active theme's own drawButtonMenu() layout. A swipe over the menu
  // uses this to jump a full page, since the theme's page-arrow/scrollbar
  // indicator implies that's possible but draws no touch target of its own.
  int homeMenuPageItems = 1;
  // Draws the companion and its speech bubble in the region the theme set aside
  // for it. No-op unless enabled.
  void drawCompanion(Rect region) const;
  // Side-by-side fallback for themes whose menu leaves too little height to
  // stack the status under the character.
  void drawCompanionCompact(int stripTop, int available, int leftEdge, int pageWidth, const char* label,
                            const char* sub, const char* quote) const;
  // Stacked fallback for a region taller than it is wide: a column beside the
  // menu rather than a strip beneath it.
  void drawCompanionColumn(Rect region, const char* label, const char* sub, const char* quote) const;
  void openHomeBook(const std::string& path);
  static void onFileBrowserOpen();
  static void onMinimalBrowseOpen();
  void onContinueReading();
  static void onLibraryOpen();
  static void onSettingsOpen();
  static void onFileTransferOpen();
  void onOpdsBrowserOpen();
  void onAo3LibraryOpen();
  void onBookFusionOpen();
  static void onPluginsOpen();
  void onReadingStatsOpen();
  void onSavedItemsOpen();

  int getMenuItemCount() const;
  bool storeCoverBuffer();    // Store frame buffer for cover image
  bool restoreCoverBuffer();  // Restore frame buffer from stored cover
  void freeCoverBuffer();     // Free the stored cover buffer
  void invalidateCoverCache();
  void invalidatePolarityMismatchedCaches();
  void preRenderCarouselFrames();
  void freeCarouselFrames();
  bool allocateCarouselFrameSlots(int targetFrameCount);
  bool saveCarouselFrameToDisk(uint64_t cacheKeyHash, int bookCount, int bookIdx, int slotIdx);
  bool loadCarouselFrameFromDisk(uint64_t cacheKeyHash, int bookCount, int bookIdx, int slotIdx);
  static int chooseCarouselEvictionSlot(int centerIdx, int bookCount,
                                        std::optional<int> protectedBookIdx = std::nullopt);
  void renderCarouselFrameToCurrentBuffer(int bookIdx);
  void renderCarouselFrame(int bookIdx, int slotIdx);
  int getHighlightedBookIndex() const;
  int getVisibleRecentBookCount() const;
  bool canSwapHomeBook() const;
  void showNextRecentBookOnHome();
  void updateHighlightedBookContext(bool allowChapterTitleRead = true);
  void loadRecentBooks(int maxBooks);
  // Returns true when Home needs a repaint for new artwork or to clear progress.
  bool loadCoverGridThumbnails();
  void activateCoverGridSelection();
  bool handleCoverLongPress();
  void showBookActionMenu(int index);
  void reloadAfterBookAction(const std::string& bookPath);
  void loadAllBookStats();
  void loadRecentCovers(int coverHeight);

 public:
  explicit HomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                        HomeMenuItem initialMenuItemValue = HomeMenuItem::NONE,
                        HalDisplay::RefreshMode initialRefreshModeValue = HalDisplay::FAST_REFRESH,
                        std::string initialBookPathValue = {})
      : Activity("Home", renderer, mappedInput),
        initialRefreshMode(initialRefreshModeValue),
        initialMenuItem(initialMenuItemValue),
        initialBookPath(std::move(initialBookPathValue)) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isHomeActivity() const override { return true; }
  bool allowPowerAsConfirmInReaderMode() const override { return quickActionsPopup.isActive(); }
  bool blocksGlobalInput() const override { return quickActionsPopup.isActive(); }
  bool handleShortcutAction(CrossPointSettings::SHORT_PWRBTN action) override;
  std::string getCurrentBookPath() const override;
  std::string getCurrentBookTitle() const override;
  std::unique_ptr<Activity> createFrontlightReadingStatsActivity() override;
  void onFrontlightPanelOpened() override;
  void onFrontlightPanelClosed() override;
  bool handleFrontlightPanelResult(const FrontlightPanelResult& result) override;

  // Called by the boot path when the panel still shows a frame this activity did
  // not draw, so the first paint clears it instead of ghosting through it.
  static void notePanelHoldsRetainedFrame();
};
