#include "EndOfBookOptions.h"

#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include "CrossPointSettings.h"
#include "FavouriteBooksStore.h"
#include "ReaderUtils.h"
#include "activities/home/BookActions.h"
#include "components/UITheme.h"
#include "components/UIThemeTokens.h"
#include "components/UiAppHelpers.h"
#include "fontIds.h"
#include "util/ButtonNavigator.h"
#include "util/NextBookFinder.h"

namespace fui = freeink::ui;

namespace {
constexpr fui::ActionId ACTION_ROW = 1;

// Display name without the directory or file extension, mirroring the file browser rows
std::string displayName(const std::string& path) {
  const auto slash = path.find_last_of('/');
  const std::string base = slash == std::string::npos ? path : path.substr(slash + 1);
  const auto dot = base.rfind('.');
  return base.substr(0, dot);
}
}  // namespace

EndOfBookOptions::EndOfBookOptions(GfxRenderer& renderer)
    : renderer(renderer), uiTarget(makeUiTarget(renderer)), app(uiTarget, uiTarget.deviceContext()) {}

void EndOfBookOptions::loadOnce(const std::string& currentBookPath_, const std::string& seriesName,
                                 const std::string& seriesIndexValue) {
  if (isLoaded.load(std::memory_order_acquire)) {
    return;
  }

  currentBookPath = currentBookPath_;
  currentBookTitle = displayName(currentBookPath);

  auto seriesMatch = NextBookFinder::findNextInSeries(currentBookPath, seriesName, seriesIndexValue, 1);
  if (!seriesMatch.empty()) {
    nextPath = std::move(seriesMatch.front());
  } else {
    const std::string folder = FsHelpers::extractFolderPath(currentBookPath);
    const auto siblings = NextBookFinder::findNextBooks(currentBookPath, 1);
    if (!siblings.empty()) {
      nextPath = folder == "/" ? "/" + siblings.front() : folder + "/" + siblings.front();
    }
  }

  markedRead = BookActions::isBookCompletedForList(currentBookPath);
  favourited = FAVOURITE_BOOKS.isFavourite(currentBookPath);
  buildRowItems();

  selector.store(0, std::memory_order_relaxed);
  // One-time app setup on the render task, before the first render/route.
  applySharedUiTheme(app, uiTarget);
  app.on(ACTION_ROW, &EndOfBookOptions::onRowEvent, this);
  app.setScreen(&EndOfBookOptions::listScreen, this);

  // Release-publish so the main task, which gates all access on isLoaded, never
  // observes a partially built menu.
  isLoaded.store(true, std::memory_order_release);
}

bool EndOfBookOptions::loaded() const { return isLoaded.load(std::memory_order_acquire); }

bool EndOfBookOptions::menuActive() const { return loaded(); }

void EndOfBookOptions::buildRowItems() {
  nextLabel = nextPath.empty() ? std::string() : displayName(nextPath);
  markReadLabel = markedRead ? tr(STR_EOB_MARKED_READ) : tr(STR_EOB_MARK_READ);
  favouriteLabel = favourited ? tr(STR_EOB_REMOVE_FAVOURITE) : tr(STR_EOB_ADD_FAVOURITE);

  rowItems = {};
  rowCount = 0;
  if (!nextPath.empty()) {
    rowItems[rowCount].label = nextLabel.c_str();
    rowItems[rowCount].actionValue = ROW_NEXT;
    ++rowCount;
  }
  rowItems[rowCount].label = markReadLabel.c_str();
  rowItems[rowCount].actionValue = ROW_MARK_READ;
  ++rowCount;
  rowItems[rowCount].label = favouriteLabel.c_str();
  rowItems[rowCount].actionValue = ROW_FAVOURITE;
  ++rowCount;
  rowItems[rowCount].label = tr(STR_HOME);
  rowItems[rowCount].actionValue = ROW_HOME;
  ++rowCount;
}

void EndOfBookOptions::toggleMarkRead() {
  markedRead = !markedRead;
  BookActions::setBookCompletedOnDisk(currentBookPath, markedRead);
  buildRowItems();
}

void EndOfBookOptions::toggleFavourite() {
  favourited = !favourited;
  FAVOURITE_BOOKS.setFavourite(currentBookPath, favourited);
  buildRowItems();
}

void EndOfBookOptions::onRowEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<EndOfBookOptions*>(user);
  // selector tracks a PACKED POSITION in rowItems (0..rowCount-1), not the row's
  // semantic RowId directly -- the two only coincide when "Next" is present
  // (position == RowId for every row), so this finds the position whose row
  // actually carries the tapped id.
  for (uint16_t i = 0; i < self->rowCount; ++i) {
    if (self->rowItems[i].actionValue == event.value) {
      self->selector.store(i, std::memory_order_relaxed);
      break;
    }
  }
  // The tapped row may leave this screen (open book or home) or just relabel
  // itself in place (mark read/favourite); either way a lingering flash would
  // gray an unrelated element on the next render.
  self->app.clearTapFlash();
}

EndOfBookOptions::Action EndOfBookOptions::handleMenuInput(const MappedInputManager& input, const bool confirmReleased,
                                                           std::string* openPath) {
  const auto activateRow = [this, openPath](const int16_t rowId) -> Action {
    switch (rowId) {
      case ROW_NEXT:
        if (nextPath.empty()) return Action::None;
        if (openPath) *openPath = nextPath;
        return Action::OpenBook;
      case ROW_MARK_READ:
        toggleMarkRead();
        return Action::Redraw;
      case ROW_FAVOURITE:
        toggleFavourite();
        return Action::Redraw;
      case ROW_HOME:
        return Action::GoHome;
      default:
        return Action::None;
    }
  };

  // Touch goes through the FreeInkApp: render() registered the row hit rects;
  // route the snapshot and dispatch straight off the returned event's RowId.
  if (uiReady.load(std::memory_order_acquire)) {
    const fui::InputSnapshot snap = touchSnapshotFrom(input);
    if (snap.touchPressed || snap.touchReleased) {
      const auto event = routeUiWithHaptics(app, snap);
      if (event.action == ACTION_ROW) {
        return activateRow(event.value);
      }
      if (app.invalidated()) {
        return Action::Redraw;
      }
    }
  }

  const int selectedIndex = selector.load(std::memory_order_relaxed);
  if (confirmReleased) {
    if (selectedIndex >= 0 && selectedIndex < static_cast<int>(rowCount)) {
      return activateRow(rowItems[selectedIndex].actionValue);
    }
    return Action::None;
  }

  // Short-press Back returns to the last page; a long press falls through to the
  // reader's own handler (file browser). Home is reached through the list's Home entry.
  if (input.wasReleased(MappedInputManager::Button::Back) &&
      input.getHeldTime() < SETTINGS.getReaderBackLongPressDuration()) {
    return Action::LastPage;
  }

  // The menu is a fixed row list: use spatial directions rather than reader page-turn actions.
  if (input.wasReleased(MappedInputManager::Button::Up) || input.wasReleased(MappedInputManager::Button::Left)) {
    selector.store(ButtonNavigator::previousIndex(selectedIndex, static_cast<int>(rowCount)),
                   std::memory_order_relaxed);  // wraps to the bottom
    return Action::Redraw;
  }
  if (input.wasReleased(MappedInputManager::Button::Down) || input.wasReleased(MappedInputManager::Button::Right)) {
    selector.store(ButtonNavigator::nextIndex(selectedIndex, static_cast<int>(rowCount)),
                   std::memory_order_relaxed);  // wraps to the top
    return Action::Redraw;
  }
  return Action::None;
}

void EndOfBookOptions::listScreen(UiApp::ScreenType& screen, void* user) {
  static_cast<EndOfBookOptions*>(user)->buildListScreen(screen);
}

void EndOfBookOptions::buildListScreen(UiApp::ScreenType& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  // Same layout math as render(): the list band starts under the title it draws,
  // and stops above the button hints (the safe-area bottom edge). No subtitle
  // line any more -- the menu always shows Mark as read/Add to favourites/Home,
  // not just "Continue with", so a book-suggestion-flavored subtitle no longer
  // fits every row.
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int titleY = safe.y + safe.height / 8;
  const int listTop = titleY + renderer.getLineHeight(UI_12_FONT_ID) + metrics.verticalSpacing * 2;
  setUiContentMargin(
      screen, renderer,
      fui::Insets{static_cast<int16_t>(listTop),
                  static_cast<int16_t>(renderer.getScreenWidth() - (safe.x + safe.width)),
                  static_cast<int16_t>(renderer.getScreenHeight() - (safe.y + safe.height) + metrics.verticalSpacing),
                  static_cast<int16_t>(safe.x)});

  auto props = makeUiListProps();
  props.items = rowItems.data();
  props.count = rowCount;
  props.selectedIndex = static_cast<int16_t>(selector.load(std::memory_order_relaxed));
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in handleMenuInput()
  screen.list(props);
}

void EndOfBookOptions::render(GfxRenderer& renderer, const MappedInputManager& input) {
  if (!menuActive()) {
    // Not loaded yet (should be brief): the historical plain end screen. 3/8 of the
    // screen height matches the previous fixed position on the 480x800 panel and
    // scales to other resolutions.
    renderer.drawCenteredText(UI_12_FONT_ID, renderer.getScreenHeight() * 3 / 8, tr(STR_END_OF_BOOK), true,
                              EpdFontFamily::BOLD);
    return;
  }

  // The menu is always shown once loaded: title, the fixed row list, and button
  // hints. The hints are drawn at the physical front buttons, which is a logical
  // side/top edge in the rotated orientations -- lay out inside the safe area so
  // nothing hides behind them. Vertical positions derive from the safe-area
  // height and font line heights so other panel resolutions scale (review
  // request on #2532).
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int titleY = safe.y + safe.height / 8;

  UITheme::drawCenteredText(renderer, safe, UI_12_FONT_ID, titleY, tr(STR_END_OF_BOOK), true, EpdFontFamily::BOLD);

  // The list renders through the FreeInkApp so its rows register touch hit rects. The
  // orientation can have changed since construction (reader menu rotate), so re-derive
  // the device context before laying out.
  uiReady.store(false, std::memory_order_release);
  renderUiApp(app, uiTarget);
  uiReady.store(true, std::memory_order_release);

  const auto labels =
      input.mapLabels(input.withBackArrow(tr(STR_BACK)), tr(STR_OPEN), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}
