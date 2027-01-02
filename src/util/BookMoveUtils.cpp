#include "BookMoveUtils.h"

#include <BookKey.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <LibraryBuilder.h>
#include <Logging.h>
#include <Txt.h>
#include <Utf8.h>
#include <Xtc.h>

#include <algorithm>
#include <cstring>

#include "BookmarkStore.h"
#include "ClippingStore.h"
#include "CrossPointState.h"
#include "FavouriteBooksStore.h"
#include "RecentBooksStore.h"
#include "UserCollectionsStore.h"
#include "sync/BookSyncFile.h"
#include "sync/ProgressBookIterator.h"
#include "sync/SyncPending.h"

namespace {
constexpr char READ_FOLDER[] = "/Read";

const char* bookTypeForPath(const std::string& path) {
  if (FsHelpers::hasEpubExtension(path)) return "epub";
  if (FsHelpers::hasXtcExtension(path)) return "xtc";
  if (FsHelpers::hasTxtExtension(path) || FsHelpers::hasMarkdownExtension(path)) return "txt";
  return nullptr;
}

bool getCachePath(const std::string& bookPath, const char* bookType, std::string& cachePath) {
  if (strcmp(bookType, "epub") == 0) {
    cachePath = Epub::cachePathForFilePath(bookPath, "/.crosspoint");
  } else if (strcmp(bookType, "xtc") == 0) {
    cachePath = Xtc(bookPath, "/.crosspoint").getCachePath();
  } else if (strcmp(bookType, "txt") == 0) {
    cachePath = Txt(bookPath, "/.crosspoint").getCachePath();
  } else {
    LOG_ERR("BookMove", "Unknown book type for state migration: %s", bookType);
    return false;
  }
  return true;
}

// Marker recording a book's pre-archive path, written into its OLD cache dir by archiveBook() so it
// rides along (like Ao3ArchiveUtils::archiveFic's own "marked_for_later" marker) to the new cache dir
// once migrateMovedEpubState renames it. Lets restoreBook() find its way back with no index to
// consult -- a plain book has none, unlike AO3's tombstoned-and-rescraped record.
constexpr char ARCHIVED_FROM_MARKER[] = "archived_from";

// Appends the destination's own directory, preserving its filename, dedupes with " (2)", " (3)", ...
// on a same-name collision. Shared by every path that computes where an archived or restored book
// should land.
std::string dedupedDestination(const std::string& desiredPath) {
  if (!Storage.exists(desiredPath.c_str())) return desiredPath;

  const size_t lastSlash = desiredPath.rfind('/');
  const std::string dir = (lastSlash != std::string::npos) ? desiredPath.substr(0, lastSlash) : "";
  const std::string filename = (lastSlash != std::string::npos) ? desiredPath.substr(lastSlash + 1) : desiredPath;
  const size_t dotPos = filename.rfind('.');
  const std::string base = (dotPos != std::string::npos) ? filename.substr(0, dotPos) : filename;
  const std::string ext = (dotPos != std::string::npos) ? filename.substr(dotPos) : "";

  std::string candidate;
  int suffix = 2;
  do {
    candidate = dir + "/" + base + " (" + std::to_string(suffix) + ")" + ext;
    suffix++;
  } while (Storage.exists(candidate.c_str()) && suffix < 100);
  return candidate;
}

void updateSyncAfterRename(const std::string& oldPath, const std::string& newPath) {
  BookSyncFile::onRenamed(oldPath, newPath);
  if (FsHelpers::hasEpubExtension(newPath)) {
    ProgressBookIterator::updateMovedPath(newPath, Epub::cachePathForFilePath(newPath, "/.crosspoint"));
  }
}
}  // namespace

namespace BookMoveUtils {

bool isInArchiveFolder(const std::string& path) {
  constexpr size_t n = sizeof(ARCHIVE_FOLDER) - 1;  // excludes NUL
  return path.size() > n && path.compare(0, n, ARCHIVE_FOLDER) == 0 && path[n] == '/';
}

std::string buildArchiveDestination(const std::string& srcPath) {
  Storage.mkdir(ARCHIVE_FOLDER);
  const size_t lastSlash = srcPath.rfind('/');
  const std::string filename = (lastSlash != std::string::npos) ? srcPath.substr(lastSlash + 1) : srcPath;
  return dedupedDestination(std::string(ARCHIVE_FOLDER) + "/" + filename);
}

RenameMigrationResult renameFilePreservingBookState(const std::string& oldPath, const std::string& newPath) {
  const char* bookType = bookTypeForPath(oldPath);
  if (!bookType) {
    if (!bookkey::moveFile(oldPath, newPath)) {
      LOG_ERR("BookMove", "Failed to rename file: %s -> %s", oldPath.c_str(), newPath.c_str());
      return RenameMigrationResult::RolledBack;
    }
    const bool moveSleepImage = APP_STATE.favoriteSleepImagePath == oldPath;
    const bool moveBootImage = APP_STATE.favoriteBootImagePath == oldPath;
    if (!moveSleepImage && !moveBootImage) return RenameMigrationResult::Success;
    if (moveSleepImage) APP_STATE.favoriteSleepImagePath = newPath;
    if (moveBootImage) APP_STATE.favoriteBootImagePath = newPath;
    if (APP_STATE.saveToFile()) return RenameMigrationResult::Success;
    LOG_ERR("BookMove", "Failed to save renamed favorite image path: %s", newPath.c_str());
    if (!bookkey::moveFile(newPath, oldPath)) {
      LOG_ERR("BookMove", "Failed to restore original favorite image filename: %s", oldPath.c_str());
      return RenameMigrationResult::KeepRenamed;
    }
    if (moveSleepImage) APP_STATE.favoriteSleepImagePath = oldPath;
    if (moveBootImage) APP_STATE.favoriteBootImagePath = oldPath;
    if (!APP_STATE.saveToFile())
      LOG_ERR("BookMove", "Failed to restore favorite image references: %s", oldPath.c_str());
    return RenameMigrationResult::RolledBack;
  }

  const char* newBookType = bookTypeForPath(newPath);
  if (!newBookType || strcmp(bookType, newBookType) != 0) {
    LOG_ERR("BookMove", "Rename would change book format: %s -> %s", oldPath.c_str(), newPath.c_str());
    return RenameMigrationResult::InvalidBookType;
  }

  std::string oldCachePath;
  if (!getCachePath(oldPath, bookType, oldCachePath)) return RenameMigrationResult::RolledBack;

  std::string title = oldPath.substr(oldPath.find_last_of('/') + 1);
  const auto extension = title.rfind('.');
  if (extension != std::string::npos) title.resize(extension);
  utf8ComposeNfcInPlace(title.data());
  title.resize(strlen(title.c_str()));
  std::string author;
  const auto& recentBooks = RECENT_BOOKS.getBooks();
  const auto recent = std::find_if(recentBooks.begin(), recentBooks.end(),
                                   [&oldPath](const RecentBook& book) { return book.path == oldPath; });
  if (recent != recentBooks.end()) {
    if (!recent->title.empty()) title = recent->title;
    author = recent->author;
  }
  return migrateRenamedBookState(oldPath, newPath, oldCachePath, title, author, bookType);
}

std::string buildReadFolderDestination(const std::string& srcPath) {
  const size_t lastSlash = srcPath.rfind('/');
  const std::string filename = (lastSlash != std::string::npos) ? srcPath.substr(lastSlash + 1) : srcPath;

  Storage.mkdir(READ_FOLDER);
  std::string dstPath = std::string(READ_FOLDER) + "/" + filename;
  if (!Storage.exists(dstPath.c_str())) {
    return dstPath;
  }

  const size_t dotPos = filename.rfind('.');
  const std::string base = (dotPos != std::string::npos) ? filename.substr(0, dotPos) : filename;
  const std::string ext = (dotPos != std::string::npos) ? filename.substr(dotPos) : "";
  int suffix = 2;
  do {
    dstPath = std::string(READ_FOLDER) + "/" + base + " (" + std::to_string(suffix) + ")" + ext;
    suffix++;
  } while (Storage.exists(dstPath.c_str()) && suffix < 100);
  return dstPath;
}

std::string archiveBook(const std::string& srcPath) {
  const std::string oldCachePath = Epub::cachePathForFilePath(srcPath, "/.crosspoint");
  const std::string dstPath = buildArchiveDestination(srcPath);

  Epub epub(srcPath, "/.crosspoint");
  const std::string title = epub.getTitle();
  const std::string author = epub.getAuthor();

  // Written before the move so it rides along with the cache dir rename below.
  // A never-opened book has no cache dir yet -- create it first, or the write
  // silently fails on a filesystem that needs the parent to already exist,
  // leaving the book archived with no way back (restoreBook() always fails
  // its own marker check). Bail out before the rename rather than archive a
  // book that could never be restored.
  if ((!Storage.exists(oldCachePath.c_str()) && !Storage.mkdir(oldCachePath.c_str())) ||
      !Storage.writeFile((oldCachePath + "/" + ARCHIVED_FROM_MARKER).c_str(), srcPath.c_str())) {
    LOG_ERR("BookMove", "Could not write archived-from marker for %s", srcPath.c_str());
    return "";
  }

  if (!Storage.rename(srcPath.c_str(), dstPath.c_str())) {
    LOG_ERR("BookMove", "Failed to archive %s -> %s", srcPath.c_str(), dstPath.c_str());
    Storage.remove((oldCachePath + "/" + ARCHIVED_FROM_MARKER).c_str());
    return "";
  }

  if (!migrateMovedEpubState(srcPath, dstPath, oldCachePath, title, author, /*keepInRecents=*/true)) {
    LOG_ERR("BookMove", "State migration failed for %s -> %s, rolling back", srcPath.c_str(), dstPath.c_str());
    if (!Storage.rename(dstPath.c_str(), srcPath.c_str())) {
      LOG_ERR("BookMove", "Rollback rename also failed for %s -> %s; book may be stranded at %s", dstPath.c_str(),
              srcPath.c_str(), dstPath.c_str());
    }
    return "";
  }

  return dstPath;
}

std::string restoreBook(const std::string& archivedPath) {
  const std::string archivedCachePath = Epub::cachePathForFilePath(archivedPath, "/.crosspoint");
  const std::string markerPath = archivedCachePath + "/" + ARCHIVED_FROM_MARKER;
  if (!Storage.exists(markerPath.c_str())) {
    LOG_ERR("BookMove", "No archived-from marker for: %s", archivedPath.c_str());
    return "";
  }
  const std::string originalPath = Storage.readFile(markerPath.c_str()).c_str();
  if (originalPath.empty()) {
    LOG_ERR("BookMove", "Empty archived-from marker for: %s", archivedPath.c_str());
    return "";
  }

  const std::string restoredPath = dedupedDestination(originalPath);
  Epub archivedEpub(archivedPath, "/.crosspoint");
  const std::string title = archivedEpub.getTitle();
  const std::string author = archivedEpub.getAuthor();

  if (!Storage.rename(archivedPath.c_str(), restoredPath.c_str())) {
    LOG_ERR("BookMove", "Failed to restore %s -> %s", archivedPath.c_str(), restoredPath.c_str());
    return "";
  }

  if (!migrateMovedEpubState(archivedPath, restoredPath, archivedCachePath, title, author, /*keepInRecents=*/true)) {
    LOG_ERR("BookMove", "State migration failed for %s -> %s, rolling back", archivedPath.c_str(),
            restoredPath.c_str());
    if (!Storage.rename(restoredPath.c_str(), archivedPath.c_str())) {
      LOG_ERR("BookMove", "Rollback rename also failed for %s -> %s; book may be stranded at %s", restoredPath.c_str(),
              archivedPath.c_str(), restoredPath.c_str());
    }
    return "";
  }

  // The marker rode along to the restored cache dir with the rest of the state; its job is done, so
  // remove it -- a stale marker pointing at a location the book no longer occupies would misdirect a
  // future restore if the book were somehow archived again without archiveBook() rewriting it first.
  Storage.remove((Epub::cachePathForFilePath(restoredPath, "/.crosspoint") + "/" + ARCHIVED_FROM_MARKER).c_str());
  return restoredPath;
}

RenameMigrationResult migrateRenamedBookState(const std::string& oldPath, const std::string& newPath,
                                              const std::string& oldCachePath, const std::string& title,
                                              const std::string& author, const char* bookType) {
  if (!bookType) {
    LOG_ERR("BookMove", "Missing book type for state migration");
    return RenameMigrationResult::RolledBack;
  }

  std::string newCachePath;
  if (!getCachePath(newPath, bookType, newCachePath)) return RenameMigrationResult::RolledBack;

  // A deleted book may leave saved data at this filename. Reject it before
  // staging anything, even if the source book has never created a cache.
  const auto& recentBooks = RECENT_BOOKS.getBooks();
  if (Storage.exists(newCachePath.c_str()) || BookmarkStore::hasStoredStateForFilePath(newPath, bookType) ||
      (strcmp(bookType, "epub") == 0 && ClippingStore::hasStoredStateForFilePath(newPath, bookType)) ||
      std::any_of(recentBooks.begin(), recentBooks.end(),
                  [&newPath](const RecentBook& book) { return book.path == newPath; })) {
    LOG_ERR("BookMove", "Rename target already has saved reader state: %s", newPath.c_str());
    return RenameMigrationResult::DestinationStateExists;
  }

  bool cacheMoved = false;
  bool bookRenamed = false;
  bool recentMoved = false;
  bool openPathMoved = false;
  const bool shouldMoveOpenPath = APP_STATE.openEpubPath == oldPath;
  BookmarkStore::RenameMigration bookmarkMigration;
  ClippingStore::RenameMigration clippingMigration;

  const auto commitMetadata = [&]() {
    if (!BookmarkStore::commitRenameMigration(bookmarkMigration)) {
      LOG_ERR("BookMove", "Renamed book kept stale bookmark rollback files: %s", newPath.c_str());
    }
    if (!ClippingStore::commitRenameMigration(clippingMigration)) {
      LOG_ERR("BookMove", "Renamed book kept stale clipping rollback files: %s", newPath.c_str());
    }
  };

  const auto rollbackMovedReferences = [&]() {
    bool rolledBack = true;
    if (openPathMoved) {
      APP_STATE.openEpubPath = oldPath;
      if (!APP_STATE.saveToFile()) {
        LOG_ERR("BookMove", "Failed to restore open book path after rename: %s", oldPath.c_str());
        rolledBack = false;
      } else {
        openPathMoved = false;
      }
    }
    if (recentMoved) {
      if (!RECENT_BOOKS.updatePath(newPath, oldPath, newCachePath, oldCachePath)) {
        rolledBack = false;
      } else {
        recentMoved = false;
      }
    }
    // Not gated on recentMoved -- a favourite flag is independent of recents
    // membership, and a no-op (oldPath/here newPath was never favourited) is
    // the common case, not an error, so nothing here needs its own rollback
    // bookkeeping the way RECENT_BOOKS does. Collection membership is the
    // same kind of independent, no-op-tolerant flag.
    FAVOURITE_BOOKS.updatePath(newPath, oldPath);
    USER_COLLECTIONS.updatePath(newPath, oldPath);
    return rolledBack;
  };

  const auto rollbackPreparedStorage = [&]() {
    bool rolledBack = true;
    if (!ClippingStore::rollbackRenameMigration(clippingMigration)) {
      LOG_ERR("BookMove", "Failed to restore clipping metadata after rename: %s", newPath.c_str());
      rolledBack = false;
    }
    if (!BookmarkStore::rollbackRenameMigration(bookmarkMigration)) {
      LOG_ERR("BookMove", "Failed to restore bookmark metadata after rename: %s", newPath.c_str());
      rolledBack = false;
    }
    if (cacheMoved && Storage.exists(newCachePath.c_str()) &&
        !Storage.rename(newCachePath.c_str(), oldCachePath.c_str())) {
      LOG_ERR("BookMove", "Failed to roll back cache migration %s -> %s", newCachePath.c_str(), oldCachePath.c_str());
      rolledBack = false;
    }
    return rolledBack;
  };

  const auto keepRenamed = [&]() {
    LOG_ERR("BookMove", "Could not restore the original filename; preserving state at the new path");
    // Both calls are idempotent when that reference is already at newPath,
    // and repair a partially completed rollback when it is still at oldPath.
    if (!RECENT_BOOKS.updatePath(oldPath, newPath, oldCachePath, newCachePath)) {
      LOG_ERR("BookMove", "Failed to recover recent book at new path %s", newPath.c_str());
    }
    FAVOURITE_BOOKS.updatePath(oldPath, newPath);
    USER_COLLECTIONS.updatePath(oldPath, newPath);
    if (shouldMoveOpenPath) {
      APP_STATE.openEpubPath = newPath;
      if (!APP_STATE.saveToFile()) {
        LOG_ERR("BookMove", "Failed to recover open book at new path %s", newPath.c_str());
      }
    }
    commitMetadata();
    if (!SyncPending::renamePath(oldPath, newPath)) LOG_ERR("BookMove", "Pending sync entry not renamed (non-fatal)");
    updateSyncAfterRename(oldPath, newPath);
    return RenameMigrationResult::KeepRenamed;
  };

  const auto recover = [&]() {
    if (bookRenamed) {
      if (!bookkey::moveFile(newPath, oldPath)) {
        return keepRenamed();
      }
      bookRenamed = false;

      if (!rollbackMovedReferences()) {
        if (bookkey::moveFile(oldPath, newPath)) {
          bookRenamed = true;
          return keepRenamed();
        }
        LOG_ERR("BookMove", "Failed to re-establish new book path after incomplete state rollback: %s",
                newPath.c_str());
      }
    }

    if (!rollbackPreparedStorage()) {
      LOG_ERR("BookMove", "Storage rollback was incomplete; the original book path remains available");
    }
    return RenameMigrationResult::RolledBack;
  };

  // Publish the new-path metadata before the book itself is renamed. Until
  // the physical rename succeeds, the old book and its source metadata remain
  // intact; after it succeeds, the new-path metadata is already discoverable.
  if (!BookmarkStore::beginRenameMigration(oldPath, newPath, title, author, bookType, bookmarkMigration)) {
    LOG_ERR("BookMove", "Failed to migrate bookmarks for renamed book %s -> %s", oldPath.c_str(), newPath.c_str());
    return recover();
  }

  if (strcmp(bookType, "epub") == 0) {
    if (!ClippingStore::beginRenameMigration(oldPath, newPath, title, author, bookType, clippingMigration)) {
      LOG_ERR("BookMove", "Failed to migrate clippings for renamed book %s -> %s", oldPath.c_str(), newPath.c_str());
      return recover();
    }
  }

  if (!oldCachePath.empty() && Storage.exists(oldCachePath.c_str())) {
    if (!Storage.rename(oldCachePath.c_str(), newCachePath.c_str())) {
      LOG_ERR("BookMove", "Failed to rename cache dir %s -> %s", oldCachePath.c_str(), newCachePath.c_str());
      return recover();
    }
    cacheMoved = true;
  }

  library::invalidateLibraryIndex();
  if (!bookkey::moveFile(oldPath, newPath)) {
    LOG_ERR("BookMove", "Failed to rename file: %s -> %s", oldPath.c_str(), newPath.c_str());
    return recover();
  }
  bookRenamed = true;

  if (!RECENT_BOOKS.updatePath(oldPath, newPath, oldCachePath, newCachePath)) {
    return recover();
  }
  recentMoved = true;
  FAVOURITE_BOOKS.updatePath(oldPath, newPath);
  USER_COLLECTIONS.updatePath(oldPath, newPath);

  if (shouldMoveOpenPath) {
    APP_STATE.openEpubPath = newPath;
    openPathMoved = true;
    if (!APP_STATE.saveToFile()) {
      LOG_ERR("BookMove", "Failed to save renamed open book path: %s", newPath.c_str());
      return recover();
    }
  }

  commitMetadata();
  // A not-yet-uploaded book keeps its place in the next sync's push.
  if (!SyncPending::renamePath(oldPath, newPath)) LOG_ERR("BookMove", "Pending sync entry not renamed (non-fatal)");
  updateSyncAfterRename(oldPath, newPath);

  return RenameMigrationResult::Success;
}

bool migrateMovedEpubState(const std::string& oldPath, const std::string& newPath, const std::string& oldCachePath,
                           const std::string& title, const std::string& author, const bool keepInRecents) {
  library::invalidateLibraryIndex();

  const std::string newCachePath = Epub::cachePathForFilePath(newPath, "/.crosspoint");
  if (!oldCachePath.empty() && Storage.exists(oldCachePath.c_str())) {
    bool cacheDirMoved = Storage.rename(oldCachePath.c_str(), newCachePath.c_str());
    if (!cacheDirMoved) {
      // A rename failing immediately after the epub file's own rename just
      // succeeded on the same filesystem is almost always transient SD I/O
      // contention -- one retry clears it in practice.
      delay(50);
      cacheDirMoved = Storage.rename(oldCachePath.c_str(), newCachePath.c_str());
    }
    if (!cacheDirMoved) {
      // Reading progress and (for AO3) the library sidecar live in this
      // cache dir -- bail before touching bookmarks/clippings/recents below
      // so the caller can still roll back the epub file's own rename and
      // keep the book at one consistent location, rather than orphaning
      // this state under a path nothing points at anymore.
      LOG_ERR("BookMove", "Failed to rename cache dir %s -> %s (after retry)", oldCachePath.c_str(),
              newCachePath.c_str());
      return false;
    }
  }

  // Bookmarks/clippings are independently path-keyed stores, not part of the
  // cache dir above -- a failure here strands old-path entries rather than
  // orphaning data, so it's logged but doesn't fail the whole migration; no
  // caller has ever needed to roll back for this specifically.
  if (!BookmarkStore::migrateForFilePath(oldPath, newPath, title, author, "epub")) {
    LOG_ERR("BookMove", "Failed to migrate bookmarks for moved book %s -> %s", oldPath.c_str(), newPath.c_str());
  }

  if (!ClippingStore::migrateForFilePath(oldPath, newPath, title, author, "epub")) {
    LOG_ERR("BookMove", "Failed to migrate clippings for moved book %s -> %s", oldPath.c_str(), newPath.c_str());
  }

  if (keepInRecents) {
    (void)RECENT_BOOKS.updatePath(oldPath, newPath, oldCachePath, newCachePath);
  } else {
    RECENT_BOOKS.removeByPath(oldPath);
    RECENT_BOOKS.removeByPath(newPath);
  }
  // Independent of keepInRecents -- a favourite flag has nothing to do with
  // recents membership, so it always follows the book, archived or not. Same
  // reasoning for collection membership.
  FAVOURITE_BOOKS.updatePath(oldPath, newPath);
  USER_COLLECTIONS.updatePath(oldPath, newPath);

  if (APP_STATE.openEpubPath == oldPath) {
    APP_STATE.openEpubPath = newPath;
    APP_STATE.saveToFile();
  }

  // Logged but non-fatal, matching bookmarks/clippings above -- no caller has
  // ever needed to roll back for this specifically.
  if (!SyncPending::renamePath(oldPath, newPath)) {
    LOG_ERR("BookMove", "Failed to move pending sync entry %s -> %s", oldPath.c_str(), newPath.c_str());
  }
  updateSyncAfterRename(oldPath, newPath);

  return true;
}

}  // namespace BookMoveUtils
