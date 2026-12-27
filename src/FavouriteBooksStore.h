#pragma once
#include <ArduinoJson.h>
#include <PersistableStore.h>

#include <string>
#include <vector>

// A book the reader has explicitly starred as a favourite from the end-of-book
// menu -- independent of Pin-to-Home (RecentBooksStore::pinned), which requires
// the book to already be in the Recent list and is capped at MAX_PINNED_BOOKS.
// Favouriting works on any book path and has no cap, matching
// girlwithakeyboard/crosspoint-bookshelf's own favourites.txt concept (a flat,
// uncapped per-book flag), just persisted as JSON like this project's other
// small stores rather than a plain-text file.
class FavouriteBooksStore : public PersistableStore<FavouriteBooksStore> {
 private:
  std::vector<std::string> paths;

  FavouriteBooksStore() = default;
  ~FavouriteBooksStore() = default;

  friend class PersistableStore<FavouriteBooksStore>;

 public:
  static const char* getFilePath() { return "/.crosspoint/favourite_books.json"; }
  void toJson(JsonDocument& doc) const;
  bool fromJson(JsonVariantConst doc);

  bool isFavourite(const std::string& path) const;

  // Adds or removes path from the favourites list to match `favourite`. A no-op
  // (returns false) if the path's membership already matches. Persists on success.
  bool setFavourite(const std::string& path, bool favourite);

  // Re-keys an entry to newPath in place after its file was renamed/moved, same
  // as Ao3MarkedForLaterStore::updatePath() -- a no-op (returns false, not an
  // error) when oldPath was never favourited, which is the common case and
  // never blocks the rename it rides along with. Persists on success.
  bool updatePath(const std::string& oldPath, const std::string& newPath);

  // Remove entries whose backing file is no longer on the SD card.
  // Returns true if any entry was removed. Does not persist -- caller decides.
  bool pruneMissing();

  int getCount() const {
    ensureLoaded();
    return static_cast<int>(paths.size());
  }
};

#define FAVOURITE_BOOKS FavouriteBooksStore::getInstance()
