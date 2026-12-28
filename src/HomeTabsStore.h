#pragma once
#include <ArduinoJson.h>
#include <PersistableStore.h>

#include <string>
#include <vector>

// The Bookshelf home theme's tab bar: which content each tab shows, kept in
// /.crosspoint/home_tabs.json. girlwithakeyboard/crosspoint-bookshelf's own
// TabDef concept (Source/Look/Order/hidden/name/folder, kept in
// home_tabs.txt) is much larger than this -- this is CrossInk's own bounded
// v1 (see BookshelfActivity.h's own doc comment and CLAUDE.md's Bookshelf
// entry for the full phase breakdown): no per-tab Look/Order, no
// Favourites/Reading/Finished/Unread/user-Collection sources yet, no
// hidden-but-not-deleted tabs (deleting a tab is the only way to remove it;
// re-adding is cheap enough that a separate hide concept wasn't worth the
// extra state). Persisted as JSON like this project's other small stores,
// not upstream's flat text file.
class HomeTabsStore : public PersistableStore<HomeTabsStore> {
 public:
  enum class Source : uint8_t { Home, Recent, Collections, Folder, PinnedSeries };

  struct TabDef {
    Source source = Source::Home;
    std::string name;    // user rename; empty = the source's own default label
    std::string folder;  // Source::Folder only: the top-level folder name
    std::string series;  // Source::PinnedSeries only: the real series key (SeriesNameOverrideStore's lookup key)
  };

  // Stored tabs == visible tabs (nothing is hidden-but-kept) -- this bounds
  // how crowded the tab bar can get, same spirit as upstream's own
  // MAX_VISIBLE_TABS, just counted differently since Files/Settings live in
  // a separate menu rather than occupying tab-bar slots here.
  static constexpr size_t MAX_TABS = 6;

 private:
  std::vector<TabDef> tabs;

  HomeTabsStore() = default;
  ~HomeTabsStore() = default;

  friend class PersistableStore<HomeTabsStore>;

  static std::vector<TabDef> defaultTabs();

 public:
  static const char* getFilePath() { return "/.crosspoint/home_tabs.json"; }
  void toJson(JsonDocument& doc) const;
  bool fromJson(JsonVariantConst doc);

  // Never empty: falls back to the default Recent/Home/Collections trio
  // (today's fixed tab bar) when nothing has been configured yet -- a
  // missing file, or a file that never saved a real tab.
  const std::vector<TabDef>& getTabs() const;

  // Replaces the whole list and persists. BookshelfActivity owns every edit
  // (add/remove/reorder/rename) on its own in-memory copy and calls this
  // once per edit; silently caps at MAX_TABS if the caller somehow exceeds it.
  void setTabs(std::vector<TabDef> newTabs);
};

#define HOME_TABS HomeTabsStore::getInstance()
