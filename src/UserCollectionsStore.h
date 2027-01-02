#pragma once
#include <ArduinoJson.h>
#include <PersistableStore.h>

#include <string>
#include <vector>

// The Bookshelf home theme's user-created Collections: arbitrary book
// groupings independent of series/folder membership, kept in
// /.crosspoint/user_collections.json. Matches
// girlwithakeyboard/crosspoint-bookshelf's own collections.txt concept (a
// flat name<TAB>path text file; a collection with no books yet is a line
// with its name alone) -- persisted as JSON like this project's other small
// stores, not upstream's flat text file. A book's membership is independent
// of its file location: the path is all that's stored, nothing moves.
//
// Collections are keyed by name, case-insensitively unique (matching
// upstream's own strcasecmp dedupe on creation and on rename) -- callers
// address a collection by its current name, the same way SeriesNameOverride-
// Store is keyed by the series name rather than an index that could shift
// across a rebuild.
class UserCollectionsStore : public PersistableStore<UserCollectionsStore> {
 public:
  struct Collection {
    std::string name;
    std::vector<std::string> paths;
  };

 private:
  std::vector<Collection> collections;

  UserCollectionsStore() = default;
  ~UserCollectionsStore() = default;

  friend class PersistableStore<UserCollectionsStore>;

  int indexOfNameCi(const std::string& name) const;

 public:
  static const char* getFilePath() { return "/.crosspoint/user_collections.json"; }
  void toJson(JsonDocument& doc) const;
  bool fromJson(JsonVariantConst doc);

  // Always shown in Collections, even empty -- the user explicitly made one,
  // unlike a series stack, which only appears once it genuinely has 2+ books.
  const std::vector<Collection>& getCollections() const;

  // Case-insensitive: reuses an existing collection of the same name instead
  // of creating a duplicate (matching upstream's own "New Collection" dedupe
  // on create). Returns the collection's real stored name (the existing
  // one's actual casing if it already existed, else `name` itself). Persists
  // only when it actually created one.
  std::string getOrCreateCollection(const std::string& name);

  // No-op (returns false) if name doesn't exist, path is already a member, or
  // path is empty. Persists on success.
  bool addBook(const std::string& name, const std::string& path);
  // No-op (returns false) if name doesn't exist or path isn't a member.
  // Persists on success.
  bool removeBook(const std::string& name, const std::string& path);
  bool containsBook(const std::string& name, const std::string& path) const;

  // Removes path from every collection that has it, in one save -- the
  // delete-time sweep, matching FavouriteBooksStore's own
  // setFavourite(path, false) call in BookMetadataUtils::clearFileMetadata().
  // Returns true if anything was removed.
  bool removePathEverywhere(const std::string& path);

  // Case-insensitive collision check against every OTHER collection -- a
  // no-op (returns false) if taken, newName is empty, or name doesn't exist
  // (unlike a series/tab rename, an empty new name is never treated as "reset
  // to default": a collection's name IS its identity, there is no underlying
  // key distinct from it to fall back to). Persists on success.
  bool renameCollection(const std::string& name, const std::string& newName);
  // Persists on success. A no-op (returns false) if name doesn't exist.
  bool deleteCollection(const std::string& name);

  // Re-keys every occurrence of oldPath to newPath across every collection,
  // after the file is renamed/moved -- same convention as
  // FavouriteBooksStore::updatePath()/Ao3MarkedForLaterStore::updatePath().
  // Does not persist if nothing changed.
  void updatePath(const std::string& oldPath, const std::string& newPath);

  // Removes paths whose backing file is no longer on the SD card, across
  // every collection. Returns true if anything was removed. Does not persist
  // -- caller decides (matching FavouriteBooksStore::pruneMissing()).
  bool pruneMissing();
};

#define USER_COLLECTIONS UserCollectionsStore::getInstance()
