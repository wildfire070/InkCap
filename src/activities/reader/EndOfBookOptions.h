#pragma once

#include <FreeInkApp.h>
#include <FreeInkUIGfxRenderer.h>

#include <array>
#include <atomic>
#include <string>

class GfxRenderer;
class MappedInputManager;

// Shared End-of-Book menu for the EPUB and XTC readers -- a fixed action menu
// (matching girlwithakeyboard/crosspoint-bookshelf's real design, which
// replaced this feature's earlier variable-length book-suggestion list; see
// the project's own CLAUDE.md for the comparison that prompted the change):
// "Next" (shown only when NextBookFinder found a book to continue with),
// "Mark as read"/"Marked as read" (toggle, BookActions::setBookCompletedOnDisk),
// "Add to favourites"/"Remove from favourites" (toggle, FavouriteBooksStore --
// a new, independent flag, not the same thing as Pin-to-Home), and "Home".
class EndOfBookOptions {
 public:
  enum class Action { None, Redraw, OpenBook, GoHome, LastPage };

  explicit EndOfBookOptions(GfxRenderer& renderer);

  // Collects the "Next" candidate and the current Mark-as-read/Favourite state;
  // no-op when already loaded. Call while serialized by RenderLock. The loaded
  // flag is the release/acquire publication point that lets the other task read
  // the finished menu safely.
  //
  // When seriesName is non-empty and seriesIndexValue parses as a finite number, a
  // library-wide scan for the next book in the same series is tried first
  // (NextBookFinder::findNextInSeries) -- the real "next volume" signal, since
  // filename order is not. If that finds nothing, a same-folder sibling
  // (NextBookFinder::findNextBooks) fills the Next row instead. With no usable
  // series info (either argument blank or unparsable, as for the XTC reader,
  // which has no series concept at all), only the folder-sibling fallback runs.
  void loadOnce(const std::string& currentBookPath, const std::string& seriesName = {},
                const std::string& seriesIndexValue = {});

  // True once the original scan has completed, including when it found no "next" book.
  bool loaded() const;

  // True once loaded() -- the menu (Mark as read/Add to favourites/Home, plus Next
  // when found) is always shown once loading finishes. Unlike the earlier
  // variable-length suggestion list, there is no "fall back to a bare title
  // screen" case: every book can be marked read or favourited from here.
  bool menuActive() const;

  // Menu input handling: a tap on a row activates it, side Up/Down and front
  // Left/Right move the selection (wrapping), Confirm activates the selection, and
  // a short Back press returns to the last page of the book. Mark as read/Add to
  // favourites are handled entirely inside this class (toggled in place, then
  // Action::Redraw repaints the updated label); only opening the next book or
  // going Home need to reach the caller, via openPath + Action::OpenBook/GoHome.
  // Returns Action::None when nothing relevant was pressed; callers continue their
  // normal input path (keeping long-press Back to the file browser working).
  Action handleMenuInput(const MappedInputManager& input, bool confirmReleased, std::string* openPath);

  // Draws the full end screen onto a cleared buffer.
  void render(GfxRenderer& renderer, const MappedInputManager& input);

 private:
  // Row identity, carried directly as each ListItem's actionValue -- stable
  // regardless of which rows are actually visible (Next is omitted when no
  // candidate was found), so dispatch is a plain switch with no separate
  // visible-index-to-row-kind translation.
  enum RowId : int16_t { ROW_NEXT = 0, ROW_MARK_READ = 1, ROW_FAVOURITE = 2, ROW_HOME = 3 };
  static constexpr size_t MAX_ROWS = 4;

  using UiApp = freeink::ui::FreeInkApp<MAX_ROWS, 2>;

  static void listScreen(UiApp::ScreenType& screen, void* user);
  static void onRowEvent(const freeink::ui::ActionEvent& event, void* user);
  void buildListScreen(UiApp::ScreenType& screen);
  void buildRowItems();
  void toggleMarkRead();
  void toggleFavourite();

  GfxRenderer& renderer;
  std::string currentBookPath;
  std::string currentBookTitle;
  // Full absolute path of the "Next" candidate (a series match, or else a
  // folder sibling), or empty when neither found anything. Written by the
  // render task in loadOnce(), immutable afterwards; the main task only reads
  // it after isLoaded is observed true (acquire), so no further locking is
  // needed.
  std::string nextPath;
  std::string nextLabel;
  bool markedRead = false;
  bool favourited = false;
  std::string markReadLabel;
  std::string favouriteLabel;
  std::array<freeink::ui::ListItem, MAX_ROWS> rowItems{};
  uint16_t rowCount = 0;
  // Input updates may overlap a repaint on the render task.
  std::atomic<int> selector{0};
  std::atomic<bool> isLoaded{false};

  freeink::ui::GfxRendererTarget uiTarget;  // must precede `app`: the app holds a reference to it
  UiApp app;
  // render() rebuilds the app's interaction table; handleMenuInput() only routes touch
  // snapshots against it while this is true (the two run on different tasks).
  std::atomic<bool> uiReady{false};
};
