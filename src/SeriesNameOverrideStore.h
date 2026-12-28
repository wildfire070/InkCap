#pragma once
#include <ArduinoJson.h>
#include <PersistableStore.h>

#include <string>
#include <vector>

// A user-chosen display name for a Bookshelf Collections series stack,
// independent of the series name read from the book's own metadata (the real
// grouping/sort key, kept untouched everywhere else) -- matches
// girlwithakeyboard/crosspoint-bookshelf's shelf/collection rename feature
// (its own shelf_names.txt), just persisted as JSON like this project's
// other small stores rather than a plain-text file.
class SeriesNameOverrideStore : public PersistableStore<SeriesNameOverrideStore> {
 private:
  struct Override {
    std::string seriesName;   // the real series metadata string -- the lookup key
    std::string displayName;  // the user's chosen replacement
  };
  std::vector<Override> overrides;

  SeriesNameOverrideStore() = default;
  ~SeriesNameOverrideStore() = default;

  friend class PersistableStore<SeriesNameOverrideStore>;

 public:
  static const char* getFilePath() { return "/.crosspoint/series_name_overrides.json"; }
  void toJson(JsonDocument& doc) const;
  bool fromJson(JsonVariantConst doc);

  bool hasOverride(const std::string& seriesName) const;

  // The name to display for seriesName: the override if one is set, else
  // seriesName itself unchanged.
  std::string displayNameFor(const std::string& seriesName) const;

  // Sets seriesName's display override to displayName. A no-op (returns
  // false) if displayName is empty or equals seriesName (same as no
  // override -- callers should resetOverride() for that case instead).
  // Persists on success.
  bool setOverride(const std::string& seriesName, const std::string& displayName);

  // Removes seriesName's override, if any. Returns false (no-op) if none
  // existed. Persists on success.
  bool resetOverride(const std::string& seriesName);
};

#define SERIES_NAME_OVERRIDES SeriesNameOverrideStore::getInstance()
