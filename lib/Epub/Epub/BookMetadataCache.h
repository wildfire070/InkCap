#pragma once

#include <Arena.h>
#include <ArenaVector.h>
#include <BufferedFile.h>
#include <HalStorage.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>

#include "EpubCancellation.h"
#include "TocSpineMemo.h"

struct ZipDirectoryCache;

class BookMetadataCache {
 public:
  struct BookMetadata {
    std::string title;
    std::string author;
    std::string language;
    std::string tags;  // dc:subject, ", "-joined (Calibre convention)
    // Used by the Library metadata-only scan; the reader cache format remains unchanged.
    std::string series;
    std::string subject;
    std::string coverItemHref;
    std::string textReferenceHref;
    // AO3 Support
    std::string ao3WorkId;
    std::string ao3UpdateDate;
    bool ao3IsCompleted = false;
    // BookFusion "bookshelf" Calibre custom column value (calibre:user_metadata:#bookfusionshelf),
    // read straight out of the EPUB's own OPF metadata -- no network call needed.
    std::string bookshelf;
    std::string seriesName;   // calibre:series
    std::string seriesIndex;  // calibre:series_index
    // User's own Calibre custom column for content rating (Explicit/Mature/General/
    // Teen/-), from calibre:user_metadata:#rating -- separate from Ao3Librarian's
    // own AO3-preface-scraped rating (same values, different pipeline/storage).
    std::string contentRating;
    std::string chapters;          // calibre:user_metadata:#chapters, e.g. "1/1"
    std::string completionStatus;  // calibre:user_metadata:#completionstatus, e.g. "Completed"
    // Story's own last-update date on AO3 (calibre:user_metadata:#updated) -- distinct
    // from ao3UpdateDate above, which is the export timestamp.
    std::string updatedDate;
    bool liked = false;       // calibre:user_metadata:#like
    bool readStatus = false;  // calibre:user_metadata:#readstatus

    // AO3 word count (calibre:user_metadata:#wordcount), author-reported -- distinct
    // from Ao3Librarian's own on-device chapter-text estimate.
    std::string wordCount;
    std::string fictags;    // calibre:user_metadata:#fictags, ", "-joined
    std::string mainShip;   // calibre:user_metadata:#mainship -- absent on older files
    std::string otherShips;  // calibre:user_metadata:#otherships, or #relationships on older files
    std::string characters;  // calibre:user_metadata:#characters -- filtered, excludes paired names
  };

  struct SpineEntry {
    std::string href;
    uint32_t cumulativeSize;  // cumulative size stored as 32-bit for on-disk format compatibility
    int16_t tocIndex;

    SpineEntry() : cumulativeSize(0), tocIndex(-1) {}
    SpineEntry(std::string href, const uint32_t cumulativeSize, const int16_t tocIndex)
        : href(std::move(href)), cumulativeSize(cumulativeSize), tocIndex(tocIndex) {}
  };

  struct TocEntry {
    std::string title;
    std::string href;
    std::string anchor;
    uint8_t level;
    int16_t spineIndex;

    TocEntry() : level(0), spineIndex(-1) {}
    TocEntry(std::string title, std::string href, std::string anchor, const uint8_t level, const int16_t spineIndex)
        : title(std::move(title)),
          href(std::move(href)),
          anchor(std::move(anchor)),
          level(level),
          spineIndex(spineIndex) {}
  };

 private:
  std::string cachePath;
  uint32_t lutOffset;
  uint16_t spineCount;
  uint16_t tocCount;
  bool loaded;
  bool buildMode;
  bool cacheCumulativeSizes;

  // Optional reader-session cache. Lightweight metadata-only callers leave this
  // disabled so Recent Books does not pay steady-state RAM for a few lookups.
  std::unique_ptr<uint32_t[]> cumulativeSizes;
  uint16_t cumulativeSizeCount = 0;

  HalFile bookFile;
  // Temp file handles during build
  HalFile spineFile;
  HalFile tocFile;
  // Buffers the per-entry tmp-file writes during the OPF/TOC passes: those
  // writes interleave with zip-inflate SD reads, and unbuffered they thrash
  // SdFat's shared sector cache (one 512B transaction per 4-byte pod). One
  // wrapper serves whichever pass is active (spine, then toc).
  std::optional<serialization::BufferedFileWriter> passOut;

  // Index for fast href→spineIndex lookup (used only for large EPUBs)
  struct SpineHrefIndexEntry {
    uint64_t hrefHash;  // FNV-1a 64-bit hash
    uint16_t hrefLen;   // length for collision reduction
    int16_t spineIndex;
  };
  Arena spineHrefIndexArena;
  ArenaVector<SpineHrefIndexEntry> spineHrefIndex;
  TocSpineMemo tocSpineMemo;
  // For short spines remember only the prefix actually visited by the TOC.
  // A hash match is always verified against the full path on disk.
  struct SpineHint {
    uint32_t hash;
    uint32_t offset;
  };
  std::unique_ptr<SpineHint[]> spineHints;
  uint16_t hintedSpines = 0;
  uint32_t nextSpineOffset = 0;
  bool useSpineHrefIndex = false;
  bool lowMemoryFailure = false;
  bool buildIoFailure = false;

  static constexpr uint16_t LARGE_SPINE_THRESHOLD = 300;

  // FNV-1a 64-bit hash function
  static uint64_t fnvHash64(const std::string& s) {
    uint64_t hash = 14695981039346656037ull;
    for (char c : s) {
      hash ^= static_cast<uint8_t>(c);
      hash *= 1099511628211ull;
    }
    return hash;
  }

  int16_t findShortSpine(const std::string& href);
  bool readEntryBounds(bool spineEntry, int index, size_t& start, size_t& end, bool& ioFailure);
  void invalidateReadCache(bool discardCache);
  void cacheSpineCumulativeSizes(bool (*interrupted)() = nullptr);

 public:
  BookMetadata coreMetadata;

  explicit BookMetadataCache(std::string cachePath, const bool cacheCumulativeSizes = false)
      : cachePath(std::move(cachePath)),
        lutOffset(0),
        spineCount(0),
        tocCount(0),
        loaded(false),
        buildMode(false),
        cacheCumulativeSizes(cacheCumulativeSizes),
        spineHrefIndex(spineHrefIndexArena) {}
  ~BookMetadataCache() = default;

  // Building phase (stream to disk immediately)
  bool beginWrite();
  bool beginContentOpfPass();
  void createSpineEntry(const std::string& href);
  bool endContentOpfPass();
  bool beginTocPass();
  void createTocEntry(const std::string& title, const std::string& href, const std::string& anchor, uint8_t level);
  bool endTocPass();
  bool endWrite();
  bool cleanupTmpFiles() const;

  // Post-processing to update mappings and sizes
  bool buildBookBin(const std::string& epubPath, const BookMetadata& metadata,
                    const EpubCancellation* cancellation = nullptr, ZipDirectoryCache* directory = nullptr);

  // Cheap check (no parsing) for whether a metadata cache exists at cachePath.
  // Lets callers predict a fast cached open without doing the full load().
  static bool exists(const std::string& cachePath);

  // Reading phase (read mode)
  bool load();
  void warmSpineSizes(bool (*interrupted)()) {
    if (!loaded || cumulativeSizes) return;
    cacheCumulativeSizes = true;
    cacheSpineCumulativeSizes(interrupted);
  }
  bool failedForLowMemory() const { return lowMemoryFailure; }
  SpineEntry getSpineEntry(int index);
  size_t getSpineCumulativeSize(int index);
  TocEntry getTocEntry(int index);
  int getSpineCount() const { return spineCount; }
  int getTocCount() const { return tocCount; }
  bool isLoaded() const { return loaded; }
};
