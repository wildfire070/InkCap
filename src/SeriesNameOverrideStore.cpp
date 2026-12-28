#include "SeriesNameOverrideStore.h"

#include <algorithm>

void SeriesNameOverrideStore::toJson(JsonDocument& doc) const {
  JsonArray arr = doc["overrides"].to<JsonArray>();
  for (const auto& o : overrides) {
    JsonObject entry = arr.add<JsonObject>();
    entry["series"] = o.seriesName;
    entry["name"] = o.displayName;
  }
}

bool SeriesNameOverrideStore::fromJson(JsonVariantConst doc) {
  overrides.clear();
  JsonArrayConst arr = doc["overrides"].as<JsonArrayConst>();
  overrides.reserve(arr.size());
  for (JsonVariantConst value : arr) {
    const char* series = value["series"].as<const char*>();
    const char* name = value["name"].as<const char*>();
    if (series && series[0] != '\0' && name && name[0] != '\0') {
      overrides.push_back({series, name});
    }
  }
  return true;
}

bool SeriesNameOverrideStore::hasOverride(const std::string& seriesName) const {
  ensureLoaded();
  return std::any_of(overrides.begin(), overrides.end(),
                     [&](const Override& o) { return o.seriesName == seriesName; });
}

std::string SeriesNameOverrideStore::displayNameFor(const std::string& seriesName) const {
  ensureLoaded();
  const auto it = std::find_if(overrides.begin(), overrides.end(),
                               [&](const Override& o) { return o.seriesName == seriesName; });
  return it != overrides.end() ? it->displayName : seriesName;
}

bool SeriesNameOverrideStore::setOverride(const std::string& seriesName, const std::string& displayName) {
  ensureLoaded();
  if (displayName.empty() || displayName == seriesName) return false;
  const auto it = std::find_if(overrides.begin(), overrides.end(),
                               [&](const Override& o) { return o.seriesName == seriesName; });
  if (it != overrides.end()) {
    if (it->displayName == displayName) return false;
    it->displayName = displayName;
  } else {
    overrides.push_back({seriesName, displayName});
  }
  saveToFile();
  return true;
}

bool SeriesNameOverrideStore::resetOverride(const std::string& seriesName) {
  ensureLoaded();
  const auto it = std::find_if(overrides.begin(), overrides.end(),
                               [&](const Override& o) { return o.seriesName == seriesName; });
  if (it == overrides.end()) return false;
  overrides.erase(it);
  saveToFile();
  return true;
}
