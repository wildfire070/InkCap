#pragma once
#include <Epub.h>
#include <FreeInkApp.h>
#include <HalStorage.h>
#include <FreeInkUIGfxRenderer.h>
#include <FreeInkUIIcon.h>
#include <components/lists/toggle-row.h>

#include <algorithm>
#include <atomic>
#include <cstdint>

#include "BookFusionBookIdStore.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "components/UIScale.h"
#include "components/UITheme.h"
#include "components/UIThemeTokens.h"
#include "components/UiIconScale.h"
#include "components/icons/icon_ao3.h"
#include "components/icons/icon_bookfusion.h"
#include "components/icons/bookStatusIcons.h"
#include "components/icons/listIcons.h"
#include "BookStatus.h"

// Shared glue for activities hosting a FreeInkApp: the font-bound render
// target and the touch snapshot FreeInkApp routing consumes.

// The UI reports only actions accepted by the published hit regions. Do not
// buzz for missed taps, scrolling, or continuous slider-drag frames.
template <class App>
inline freeink::ui::ActionEvent routeUiWithHaptics(App& app, const freeink::ui::InputSnapshot& snapshot) {
  const auto event = app.route(snapshot);
  if (haptic_feedback::shouldBuzzOnTouch(static_cast<bool>(event), snapshot.touchReleased, event.dragPermille)) {
    haptic_feedback::touch(event.longPress);
  }
  return event;
}

// Bind the uiScale fonts before FreeInkApp's constructor derives its theme
// metrics from the body font's line height.
inline freeink::ui::GfxRendererTarget makeUiTarget(const GfxRenderer& renderer) {
  freeink::ui::GfxRendererTarget target(renderer);
  const auto spec = uiScaleSpec();
  target.setFont(freeink::ui::GfxRendererTarget::FONT_SMALL, spec.smallFontId);
  target.setFont(freeink::ui::GfxRendererTarget::FONT_BODY, spec.bodyFontId);
  target.setFont(freeink::ui::GfxRendererTarget::FONT_TITLE, spec.titleFontId);
  return target;
}

// Legacy metadata slots share the same per-glyph fallbacks as the base UI
// families. Keep their aliases stable for existing screens and cached layouts.
class FilenameUiFontScope {
 public:
  FilenameUiFontScope(freeink::ui::GfxRendererTarget& target, const GfxRenderer& renderer) : target_(target) {
    const auto spec = uiScaleSpec();
    target_.setFont(freeink::ui::GfxRendererTarget::FONT_SMALL, renderer.filenameFontId(spec.smallFontId));
    target_.setFont(freeink::ui::GfxRendererTarget::FONT_BODY, renderer.filenameFontId(spec.bodyFontId));
    target_.setFont(freeink::ui::GfxRendererTarget::FONT_TITLE, renderer.filenameFontId(spec.titleFontId));
  }
  ~FilenameUiFontScope() {
    const auto spec = uiScaleSpec();
    target_.setFont(freeink::ui::GfxRendererTarget::FONT_SMALL, spec.smallFontId);
    target_.setFont(freeink::ui::GfxRendererTarget::FONT_BODY, spec.bodyFontId);
    target_.setFont(freeink::ui::GfxRendererTarget::FONT_TITLE, spec.titleFontId);
  }
  FilenameUiFontScope(const FilenameUiFontScope&) = delete;
  FilenameUiFontScope& operator=(const FilenameUiFontScope&) = delete;

 private:
  freeink::ui::GfxRendererTarget& target_;
};
// Absolute content bounds always include calibration. Existing edge reserves
// are minimum distances from the screen, so count each physical edge only once.
template <size_t MaxInteractions>
inline void setUiContentMargin(freeink::ui::Screen<MaxInteractions>& screen, const GfxRenderer& renderer,
                               freeink::ui::Insets margins, bool hasSideButtonHints = false) {
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, hasSideButtonHints);
  margins.top = std::max<int>(margins.top, safe.y);
  margins.right = std::max<int>(margins.right, renderer.getScreenWidth() - safe.x - safe.width);
  margins.bottom = std::max<int>(margins.bottom, renderer.getScreenHeight() - safe.y - safe.height);
  margins.left = std::max<int>(margins.left, safe.x);
  screen.setContentMarginFromScreen(margins);
}

// A child Settings screen can change calibration while this activity remains
// suspended. Refresh the standard renderer-backed device bounds on every render.
// Fixed-safe calibration contexts intentionally render directly instead.
template <size_t MaxInteractions, size_t MaxHandlers>
inline void renderUiApp(freeink::ui::FreeInkApp<MaxInteractions, MaxHandlers>& app,
                        const freeink::ui::GfxRendererTarget& target) {
  app.setDevice(target.deviceContext());
  app.render();
}

// Activities share two static token generations rather than each retaining an
// identical ~1.5KB copy. A render task always reads the published generation;
// live configuration changes build the other generation before swapping the
// atomic pointer, so no reader can observe a partially updated token object.
namespace UiAppThemeDetail {
struct ConfigKey {
  uint8_t uiTheme = UINT8_MAX;
  uint8_t uiScale = UINT8_MAX;
  bool hasTouch = false;
  int16_t bodyLineHeight = -1;

  bool operator==(const ConfigKey& other) const {
    return uiTheme == other.uiTheme && uiScale == other.uiScale && hasTouch == other.hasTouch &&
           bodyLineHeight == other.bodyLineHeight;
  }
};

inline freeink::ui::ThemeTokens* tokenSlots() {
  static freeink::ui::ThemeTokens slots[2];
  return slots;
}

inline std::atomic<const freeink::ui::ThemeTokens*>& publishedTokens() {
  static std::atomic<const freeink::ui::ThemeTokens*> published{nullptr};
  return published;
}

inline ConfigKey& lastConfig() {
  static ConfigKey config;
  return config;
}
}  // namespace UiAppThemeDetail

template <size_t MaxInteractions, size_t MaxHandlers>
inline void applySharedUiTheme(freeink::ui::FreeInkApp<MaxInteractions, MaxHandlers>& app,
                               const freeink::ui::GfxRendererTarget& target) {
  const UiAppThemeDetail::ConfigKey config{SETTINGS.uiTheme, SETTINGS.uiScale, gpio.hasTouch(),
                                           target.lineHeight(freeink::ui::GfxRendererTarget::FONT_BODY)};
  auto& published = UiAppThemeDetail::publishedTokens();
  const auto current = published.load(std::memory_order_acquire);
  if (current == nullptr || !(config == UiAppThemeDetail::lastConfig())) {
    auto* slots = UiAppThemeDetail::tokenSlots();
    auto* next = current == &slots[0] ? &slots[1] : &slots[0];
    *next = uiThemeTokens(target);
    published.store(next, std::memory_order_release);
    UiAppThemeDetail::lastConfig() = config;
  }
  app.setThemeRef(&published);
}

// Tap release with coords, plus the raw release the tap classifier never
// reports (swipe end, drag-off) delivered off-target: nothing dispatches,
// but routing drops its pressed-element state instead of ghosting it onto
// the next render.
// Firmware UIIcon -> FreeInkUI bitmap for list rows (SDK-format icons only;
// the legacy drawIcon assets use a different bit layout). Two crisp sizes:
// 24 for single-line rows, 32 for label+subtitle rows, before device scaling.
inline freeink::ui::BitmapRef listIconFor(const UIIcon icon, const int size = 24, const int maxSide = 32767) {
  if (size >= 32) {
    switch (icon) {
      case UIIcon::Folder:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_folder_32, maxSide));
      case UIIcon::Text:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_file_text_32, maxSide));
      case UIIcon::Image:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_image_32, maxSide));
      case UIIcon::Book:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_book_32, maxSide));
      case UIIcon::BookCheck:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_book_check_32, maxSide));
      case UIIcon::File:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_file_32, maxSide));
      case UIIcon::Wifi:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_wifi_32, maxSide));
      case UIIcon::Library:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_landmark_32, maxSide));
      case UIIcon::Opds:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_lyra_library_32, maxSide));
      case UIIcon::Hotspot:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_radio_tower_32, maxSide));
      case UIIcon::BookFusion:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_bookfusion_32, maxSide));
      case UIIcon::Ao3:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_ao3_32, maxSide));
      case UIIcon::Star:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_star_32, maxSide));
      case UIIcon::Check:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_check_32, maxSide));
      case UIIcon::Arrow:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_corner_down_right_32, maxSide));
      case UIIcon::Files:
        return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_files_32, maxSide));
      default:
        return {};
    }
  }
  switch (icon) {
    case UIIcon::Folder:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_folder_24, maxSide));
    case UIIcon::Text:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_file_text_24, maxSide));
    case UIIcon::Image:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_image_24, maxSide));
    case UIIcon::Book:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_book_24, maxSide));
    case UIIcon::BookCheck:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_book_check_24, maxSide));
    case UIIcon::File:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_file_24, maxSide));
    case UIIcon::Wifi:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_wifi_24, maxSide));
    case UIIcon::Library:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_landmark_24, maxSide));
    case UIIcon::Opds:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_lyra_library_24, maxSide));
    case UIIcon::Hotspot:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_radio_tower_24, maxSide));
    case UIIcon::BookFusion:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_bookfusion_24, maxSide));
    case UIIcon::Ao3:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_ao3_24, maxSide));
    case UIIcon::Star:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_star_24, maxSide));
    case UIIcon::Check:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_check_24, maxSide));
    case UIIcon::Arrow:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_corner_down_right_24, maxSide));
    case UIIcon::Files:
      return freeink::ui::bitmapFromIcon(uiLucideIcon(icon_files_24, maxSide));
    default:
      return {};
  }
}

// listIconFor(), but for a Book icon specifically, swaps in a pre-composited
// status-badge variant (ported from AvesO3's LyraTheme.cpp status overlay --
// our fui::ListItem has only one flat icon slot, no overlay layer, so these
// are baked composites rather than a second draw pass). Falls back to the
// plain book icon for START (no badge) and to listIconFor() entirely for any
// non-Book icon. markedForLater takes priority over status, matching
// AvesO3's own renderStatusSymbol precedence -- a queue position is more
// useful at a glance than a reading status the reader hasn't acted on yet.
inline freeink::ui::BitmapRef listIconForBookStatus(const UIIcon icon, const BookStatus status,
                                                    const bool markedForLater = false, const int size = 24) {
  if (icon == UIIcon::Book) {
    if (markedForLater) {
      return freeink::ui::bitmapFromIcon(size >= 32 ? icon_book_markedforlater_32 : icon_book_markedforlater_24);
    }
    if (size >= 32) {
      switch (status) {
        case BookStatus::READING:
          return freeink::ui::bitmapFromIcon(icon_book_reading_32);
        case BookStatus::FINISHED:
          return freeink::ui::bitmapFromIcon(icon_book_finished_32);
        case BookStatus::WAITING_FOR_CHAPTER:
          return freeink::ui::bitmapFromIcon(icon_book_waiting_32);
        case BookStatus::NEW_CHAPTER_AVAILABLE:
          return freeink::ui::bitmapFromIcon(icon_book_newchapter_32);
        default:
          break;
      }
    } else {
      switch (status) {
        case BookStatus::READING:
          return freeink::ui::bitmapFromIcon(icon_book_reading_24);
        case BookStatus::FINISHED:
          return freeink::ui::bitmapFromIcon(icon_book_finished_24);
        case BookStatus::WAITING_FOR_CHAPTER:
          return freeink::ui::bitmapFromIcon(icon_book_waiting_24);
        case BookStatus::NEW_CHAPTER_AVAILABLE:
          return freeink::ui::bitmapFromIcon(icon_book_newchapter_24);
        default:
          break;
      }
    }
  }
  return listIconFor(icon, size);
}

// Legacy GfxRenderer icon arrays are pre-rotated. Render SDK Lucide assets through
// its adapter instead so the same bitmap remains correct in every orientation.
inline void drawLucideIcon(const GfxRenderer& renderer, const freeink::Icon& icon, const int x, const int y,
                           const bool foregroundBlack = true) {
  freeink::ui::GfxRendererTarget target(renderer);
  target.bitmap(freeink::ui::Rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(icon.w),
                                  static_cast<int16_t>(icon.h)},
                freeink::ui::bitmapFromIcon(icon), freeink::ui::BitmapMode::Center,
                freeink::ui::Paint::solid(foregroundBlack ? freeink::ui::Color::Black : freeink::ui::Color::White));
}

// BookFusion-linked books get a bottom-left badge: a white padding square
// around the BookFusion mark, inset from the cover's corner. coverX/coverY/
// coverHeight describe the actual drawn cover rect, which every theme that
// draws this badge computes differently (tile math, a carousel's focused
// outRect, a bitmap rect) -- that anchor is the only thing that varies
// between themes, so it's the only thing this helper takes as input. iconY
// is snapped to a multiple of 8 because drawImageTransparent truncates the
// display-y via integer divide by 8; a non-aligned value shifts the icon
// relative to the white fill. Ported from InsiderPhD's fork (LyraTheme),
// then hand-copied into 5 more themes as the badge was extended to match --
// this is the one copy, not a new design.
inline void drawBookFusionBadgeIfLinked(const GfxRenderer& renderer, const std::string& bookPath, const int coverX,
                                        const int coverY, const int coverHeight) {
  if (!BookFusionBookIdStore::hasBookId(bookPath)) return;
  constexpr int BF_ICON_SIZE = 24;
  constexpr int BF_PADDING = 4;
  constexpr int BF_MARGIN = 4;
  constexpr int BF_BADGE_SIZE = BF_ICON_SIZE + 2 * BF_PADDING;
  const int iconY = ((coverY + coverHeight - BF_MARGIN - BF_PADDING - BF_ICON_SIZE) / 8) * 8;
  const int badgeX = coverX + BF_MARGIN;
  const int badgeY = iconY - BF_PADDING;
  const int iconX = badgeX + BF_PADDING;
  renderer.fillRect(badgeX, badgeY, BF_BADGE_SIZE, BF_BADGE_SIZE, false);
  drawLucideIcon(renderer, icon_bookfusion_24, iconX, iconY);
}

// True for AO3 fics: an indexed ao3_library_info sidecar or ao3-info.bin in the
// book's cache dir.
inline bool isAo3FicPath(const std::string& bookPath) {
  const std::string cachePath = Epub::cachePathForFilePath(bookPath, "/.crosspoint");
  return Storage.exists((cachePath + "/ao3_library_info").c_str()) ||
         Storage.exists((cachePath + "/ao3-info.bin").c_str());
}

// Blank-cover placeholder mark: AO3 fics get the AO3 logo, other books the open book.
inline const freeink::Icon& blankCoverIconFor(const std::string& bookPath) {
  return isAo3FicPath(bookPath) ? icon_ao3_32 : icon_book_open_32;
}

// The caller resolves and lays out the physical mask before drawing.
inline void drawLucideUiIcon(const GfxRenderer& renderer, const freeink::Icon& physical, const int x, const int y,
                             const bool foregroundBlack = true) {
  drawLucideIcon(renderer, physical, x, y, foregroundBlack);
}

// Keep the switch and label in separate horizontal lanes on dense screens.
template <typename Screen>
inline void drawUiToggleRow(Screen& screen, freeink::ui::ToggleRowProps toggle, const int16_t height = 0) {
  if constexpr (device_ui::scaled) {
    const int actualHeight = height > 0 ? height : screen.theme().rowHeight;
    toggle.toggleWidth = device_ui::pixels(toggle.toggleWidth);
    toggle.toggleHeight = std::min(device_ui::pixels(toggle.toggleHeight), actualHeight);
    toggle.knobInset = device_ui::pixels(toggle.knobInset);
    toggle.borderWidth = device_ui::pixels(toggle.borderWidth);
    const auto& row = toggle.row;
    const int labelWidth = screen.body().width - 2 * row.sidePadding - toggle.toggleWidth - row.textGap;
    if (row.label && labelWidth <= 0) {
      toggle.row.label = nullptr;
    } else if (row.label &&
               screen.target().measureText(row.labelText.font, row.label, row.labelText).width > labelWidth) {
      // Reuse the SDK's UTF-8-aware ellipsis; consume its buffer synchronously.
      auto style = row.labelText;
      style.maxLines = 1;
      bool drawn = false;
      freeink::ui::layoutText(
          screen.target(),
          freeink::ui::Rect{0, 0, static_cast<int16_t>(labelWidth), static_cast<int16_t>(actualHeight)}, row.label,
          style, [&](const char* label, freeink::ui::Rect) {
            toggle.row.label = label;
            screen.toggleRow(toggle, height);
            drawn = true;
          });
      if (drawn) return;
      toggle.row.label = nullptr;
    }
  }
  screen.toggleRow(toggle, height);
}

// Scroll semantics shared by every FreeInkUI list screen: swipes move the
// viewport (topIndex) without touching the selection; button navigation moves
// the selection and pulls the viewport along just enough to keep it visible.

inline int scrollListBy(const int topIndex, const int delta, const int visibleRows, const int count) {
  int maxTop = count - visibleRows;
  if (maxTop < 0) maxTop = 0;
  int next = topIndex + delta;
  if (next > maxTop) next = maxTop;
  if (next < 0) next = 0;
  return next;
}

inline int followListSelection(const int selectedIndex, const int topIndex, const int visibleRows, const int count) {
  return static_cast<int>(freeink::ui::listTopIndexFor(
      static_cast<int16_t>(selectedIndex), static_cast<uint16_t>(topIndex),
      static_cast<uint16_t>(visibleRows > 0 ? visibleRows : 1), static_cast<uint16_t>(count)));
}

template <size_t MaxInteractions>
inline void drawUiTabBar(freeink::ui::Screen<MaxInteractions>& screen, freeink::ui::TabBarProps props,
                         const freeink::ui::Rect rect, const ThemeTabBarAppearance appearance) {
  namespace fui = freeink::ui;
  if (props.tabs == nullptr || props.count == 0) return;
  if (fui::textStyleUnset(props.text)) props.text = screen.theme().smallText;
  props.minTouchSize = screen.theme().minTouchSize;

  switch (appearance) {
    case ThemeTabBarAppearance::Pill:
      fui::tabBar(screen.frame(), rect, props);
      return;
    case ThemeTabBarAppearance::BorderedText:
      break;
  }

  props.tabInset = fui::Insets{};
  props.contentInset = fui::Insets{};
  props.tabStyles = fui::plainStyles();

  const int16_t gap = props.gap > 0 ? props.gap : 0;
  const int16_t slotWidth = static_cast<int16_t>((rect.width - gap * (props.count - 1)) / props.count);
  const int16_t contentHeight = static_cast<int16_t>(rect.height - (props.divider ? 1 : 0));
  for (uint8_t i = 0; i < props.count; ++i) {
    const int16_t slotX = static_cast<int16_t>(rect.x + i * (slotWidth + gap));
    const int16_t width = static_cast<int16_t>(i == props.count - 1 ? rect.right() - slotX : slotWidth);
    fui::TabBarProps tab = props;
    tab.tabs = &props.tabs[i];
    tab.count = 1;
    tab.gap = 0;
    tab.divider = false;
    tab.text.bold = props.tabs[i].selected;
    fui::tabBar(screen.frame(), fui::Rect{slotX, rect.y, width, contentHeight}, tab);
  }

  screen.target().fill(fui::Rect{rect.x, rect.y, rect.width, 1}, props.dividerPaint);
  if (props.divider) {
    screen.target().fill(fui::Rect{rect.x, static_cast<int16_t>(rect.bottom() - 1), rect.width, 1}, props.dividerPaint);
  }
}

inline freeink::ui::InputSnapshot touchSnapshotFrom(const MappedInputManager& mappedInput) {
  freeink::ui::InputSnapshot snap{};
  int tx = 0;
  int ty = 0;
  if (mappedInput.wasScreenLongPress(tx, ty)) {
    snap.touchReleased = true;
    snap.longPress = true;
    snap.touchX = static_cast<int16_t>(tx);
    snap.touchY = static_cast<int16_t>(ty);
    return snap;
  }
  // Live contact position: only InputDrag-masked elements (sliders) react, so
  // carrying it in every snapshot is free for ordinary screens.
  if (mappedInput.isScreenTouchHeld(tx, ty)) {
    snap.touchHeld = true;
    snap.touchX = static_cast<int16_t>(tx);
    snap.touchY = static_cast<int16_t>(ty);
  }
  if (mappedInput.wasScreenTouchDown(tx, ty)) {
    snap.touchPressed = true;
    snap.touchX = static_cast<int16_t>(tx);
    snap.touchY = static_cast<int16_t>(ty);
  }
  if (mappedInput.wasScreenTapped(tx, ty)) {
    snap.touchReleased = true;
    snap.touchX = static_cast<int16_t>(tx);
    snap.touchY = static_cast<int16_t>(ty);
  } else if (mappedInput.wasScreenTouchReleased()) {
    snap.touchReleased = true;
    snap.touchX = -1;
    snap.touchY = -1;
  }
  // A swipe is also a cancelled row press. Some touch backends report the
  // gesture before exposing their raw release edge, so clear it explicitly
  // before list code repaints the new viewport.
  if (!snap.touchReleased && mappedInput.wasSwipe() != MappedInputManager::SwipeDir::None) {
    snap.touchReleased = true;
    snap.touchX = -1;
    snap.touchY = -1;
  }
  return snap;
}
