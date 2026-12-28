#include "HomeTabsStore.h"

#include <cstring>

namespace {
const char* sourceKey(const HomeTabsStore::Source s) {
  switch (s) {
    case HomeTabsStore::Source::Recent:
      return "recent";
    case HomeTabsStore::Source::Collections:
      return "collections";
    case HomeTabsStore::Source::Folder:
      return "folder";
    case HomeTabsStore::Source::PinnedSeries:
      return "pinned_series";
    case HomeTabsStore::Source::Home:
      break;
  }
  return "home";
}

HomeTabsStore::Source sourceFromKey(const char* key) {
  if (!key) return HomeTabsStore::Source::Home;
  if (strcmp(key, "recent") == 0) return HomeTabsStore::Source::Recent;
  if (strcmp(key, "collections") == 0) return HomeTabsStore::Source::Collections;
  if (strcmp(key, "folder") == 0) return HomeTabsStore::Source::Folder;
  if (strcmp(key, "pinned_series") == 0) return HomeTabsStore::Source::PinnedSeries;
  return HomeTabsStore::Source::Home;
}
}  // namespace

std::vector<HomeTabsStore::TabDef> HomeTabsStore::defaultTabs() {
  return {
      {Source::Recent, "", "", ""},
      {Source::Home, "", "", ""},
      {Source::Collections, "", "", ""},
  };
}

void HomeTabsStore::toJson(JsonDocument& doc) const {
  JsonArray arr = doc["tabs"].to<JsonArray>();
  for (const auto& t : tabs) {
    JsonObject entry = arr.add<JsonObject>();
    entry["source"] = sourceKey(t.source);
    if (!t.name.empty()) entry["name"] = t.name;
    if (!t.folder.empty()) entry["folder"] = t.folder;
    if (!t.series.empty()) entry["series"] = t.series;
  }
}

bool HomeTabsStore::fromJson(JsonVariantConst doc) {
  tabs.clear();
  JsonArrayConst arr = doc["tabs"].as<JsonArrayConst>();
  tabs.reserve(arr.size());
  for (JsonVariantConst value : arr) {
    TabDef t;
    t.source = sourceFromKey(value["source"].as<const char*>());
    if (const char* name = value["name"].as<const char*>()) t.name = name;
    if (const char* folder = value["folder"].as<const char*>()) t.folder = folder;
    if (const char* series = value["series"].as<const char*>()) t.series = series;
    // A Folder tab with no folder, or a PinnedSeries tab with no series, is
    // meaningless -- drop it rather than carry a dead tab forward.
    if (t.source == Source::Folder && t.folder.empty()) continue;
    if (t.source == Source::PinnedSeries && t.series.empty()) continue;
    if (tabs.size() < MAX_TABS) tabs.push_back(std::move(t));
  }
  return true;
}

const std::vector<HomeTabsStore::TabDef>& HomeTabsStore::getTabs() const {
  ensureLoaded();
  if (!tabs.empty()) return tabs;
  static const std::vector<TabDef> defaults = defaultTabs();
  return defaults;
}

void HomeTabsStore::setTabs(std::vector<TabDef> newTabs) {
  ensureLoaded();
  if (newTabs.size() > MAX_TABS) newTabs.resize(MAX_TABS);
  tabs = std::move(newTabs);
  saveToFile();
}
