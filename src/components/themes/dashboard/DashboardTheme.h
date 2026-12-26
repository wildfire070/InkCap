#pragma once

#include <cstdint>

#include "components/themes/minimal/MinimalTheme.h"

namespace DashboardMetrics {
constexpr ThemeMetrics makeValues() {
  ThemeMetrics v = MinimalMetrics::rawDef;
  v.homeTopPadding = 50;
  v.homeCoverHeight = 445;
  v.homeCoverTileHeight = 690;
  v.homeRecentBooksCount = 1;
  v.homeContinueReadingInMenu = false;
  v.homeMenuTopOffset = 0;
  return v;
}

constexpr ThemeMetrics rawDef = makeValues();
constexpr ThemeMetrics values = scaleDeviceUiMetrics(rawDef);
constexpr int homeCoverImageWidth = 296;
constexpr int homeCoverImageHeight = 444;
}  // namespace DashboardMetrics

class DashboardTheme : public MinimalTheme {
 public:
  static Rect getHomeCoverRect(const GfxRenderer& renderer);
  static Rect getSleepCoverRect(const GfxRenderer& renderer);

  void drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                           int selectorIndex, bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                           const std::function<bool()>& storeCoverBuffer, const BookReadingStats* stats = nullptr,
                           float progressPercent = -1.0f, const GlobalReadingStats* globalStats = nullptr,
                           const char* currentChapterTitle = nullptr) const override;
  void drawSleepScreen(const GfxRenderer& renderer, const RecentBook& book, const BookReadingStats* stats,
                       const GlobalReadingStats* globalStats, float progressPercent = -1.0f,
                       const char* currentChapterTitle = nullptr, bool inverted = false) const;
  // Lives right of the (now cover-width) title/chapter text, from the
  // cover's right edge to the screen edge, and from under the stats block
  // down to the button-hint reserve -- the footer's two rows are both
  // left-anchored, so the whole right side is free for the companion, not
  // just the strip above the footer. A fixed-size column bounded only by
  // the cover and the button-hint reserve, so unlike the old
  // below-title-chapter strip it never shrinks with how long a given book's
  // title happens to be.
  HomeCompanionLayout getHomeCompanionLayout(const GfxRenderer& renderer, Rect menuRect, Rect coverRect,
                                             int buttonCount, const std::function<std::string(int index)>& buttonLabel,
                                             int hintsTop, const HomeCompanionContext& context) const override;
};
