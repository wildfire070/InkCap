#include "NextBookFinder.h"

#include <FsHelpers.h>
#include <HalStorage.h>
#include <LibraryFormat.h>
#include <LibraryIndexFile.h>
#include <LibraryScanPolicy.h>
#include <LibraryText.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <string_view>

#include "CrossPointSettings.h"

namespace {
constexpr size_t NAME_BUFFER_SIZE = 500;

bool isSupportedBookFile(const std::string_view name) {
  // Formats ReaderActivity can open (bmp is a viewer, not a book, so it is excluded)
  return FsHelpers::hasEpubExtension(name) || FsHelpers::hasXtcExtension(name) || FsHelpers::hasTxtExtension(name) ||
         FsHelpers::hasMarkdownExtension(name);
}

// Mirrors LibraryBuilder.cpp's own private INDEX_PATH (kept duplicated here
// rather than exposed from there, matching this codebase's established
// convention for a small, stable constant -- see
// library::libraryIndexPath()). Only the path string is shared; nothing here
// depends on LibraryBuilder.cpp itself.
constexpr char LIBRARY_INDEX_PATH[] = "/.crosspoint/library.idx";

// One candidate from the series scan: enough to recover its path afterward
// without holding every matching record's full blob in memory at once.
struct SeriesCandidate {
  uint16_t ordinal;
  float position;
};
}  // namespace

std::vector<std::string> NextBookFinder::findNextBooks(const std::string& currentBookPath, const size_t maxCount) {
  std::vector<std::string> result;
  if (maxCount == 0 || currentBookPath.empty()) {
    return result;
  }

  const std::string folder = FsHelpers::extractFolderPath(currentBookPath);
  if (library::isLibraryResourceDirectory(folder)) return result;
  const bool isRootFolder = library::normalizeLibraryRootAliases(folder).empty();
  const auto lastSlash = currentBookPath.find_last_of('/');
  const std::string currentName =
      lastSlash == std::string::npos ? currentBookPath : currentBookPath.substr(lastSlash + 1);

  auto dir = Storage.open(folder.c_str());
  if (!dir || !dir.isDirectory()) {
    LOG_ERR("NBF", "Cannot open folder: %s", folder.c_str());
    return result;
  }
  dir.rewindDirectory();

  const auto nameBuffer = makeUniqueNoThrow<char[]>(NAME_BUFFER_SIZE);
  if (!nameBuffer) {
    LOG_ERR("NBF", "OOM: %d bytes", static_cast<int>(NAME_BUFFER_SIZE));
    dir.close();
    return result;
  }

  // Heap use is bounded: at most maxCount+1 short filename strings live at once (the
  // file browser holds a whole folder in the same std::string form). A failed
  // allocation here would abort like any STL growth in this codebase; the reserve
  // below makes vector growth a single up-front allocation.
  result.reserve(maxCount + 1);
  const auto less = [](const std::string& a, const std::string& b) { return FsHelpers::naturalLess(a, b); };

  for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
    if (file.isDirectory()) {
      continue;
    }
    file.getName(nameBuffer.get(), NAME_BUFFER_SIZE);
    if (!SETTINGS.showHiddenFiles && nameBuffer[0] == '.') {
      continue;
    }
    if (!isSupportedBookFile(nameBuffer.get()) ||
        (isRootFolder && library::isGeneratedLibraryFileName(nameBuffer.get()))) {
      continue;
    }
    std::string name{nameBuffer.get()};
    // Keep only files ordering strictly after the current one; equal names (the book
    // itself, or a case-variant of it) compare "not less" both ways and drop out here.
    if (!FsHelpers::naturalLess(currentName, name)) {
      continue;
    }
    // Bounded insertion sort: keep the maxCount lowest-ordering candidates
    if (result.size() >= maxCount && !less(name, result.back())) {
      continue;
    }
    const auto pos = std::lower_bound(result.begin(), result.end(), name, less);
    result.insert(pos, std::move(name));
    if (result.size() > maxCount) {
      result.pop_back();
    }
  }
  dir.close();

  return result;
}

std::vector<std::string> NextBookFinder::findNextInSeries(const std::string& currentBookPath,
                                                            const std::string& seriesName,
                                                            const std::string& seriesIndexValue,
                                                            const size_t maxCount) {
  std::vector<std::string> result;
  if (maxCount == 0 || seriesName.empty()) return result;

  // Parsed through the same encode/decode pair every other book's stored position goes
  // through (not a separate strtof call here), so a value LibraryBuilder would have
  // rejected as unusable for this very book is rejected identically here -- a looser
  // local check could accept something like "4abc" as 4.0 while the rest of the library
  // would never have indexed that same book with a usable position at all.
  const uint32_t currentPositionBits = library::encodeSeriesPosition(seriesIndexValue);
  if (currentPositionBits == library::CLIX_UNKNOWN_SERIES_POSITION) return result;
  const float currentPosition = library::decodeSeriesPosition(currentPositionBits);

  library::LibraryIndexFile index;
  if (!index.open(LIBRARY_INDEX_PATH)) return result;

  const std::string foldedSeries = library::fold(seriesName);

  // Bounded insertion sort over every record whose series matches and whose
  // position orders after the current book's, same shape as findNextBooks()
  // above. Only an ordinal + decoded position (6 bytes) is kept per candidate
  // until the scan finishes, so a large library's worth of matches never sits
  // resident at once -- the final small handful's paths are resolved after.
  std::vector<SeriesCandidate> candidates;
  candidates.reserve(maxCount + 1);
  const auto less = [](const SeriesCandidate& a, const SeriesCandidate& b) { return a.position < b.position; };

  library::ClixRecord record{};
  std::string seriesScratch;
  for (uint16_t ordinal = 0; ordinal < index.bookCount(); ++ordinal) {
    if (!index.readRecord(ordinal, record)) continue;
    if (!index.readSeries(record, seriesScratch) || seriesScratch.empty()) continue;
    if (library::fold(seriesScratch) != foldedSeries) continue;
    uint32_t positionBits = 0;
    if (!index.readSeriesPosition(record, positionBits) || positionBits == library::CLIX_UNKNOWN_SERIES_POSITION)
      continue;
    const float position = library::decodeSeriesPosition(positionBits);
    if (!(position > currentPosition)) continue;  // strictly after the current volume, ties excluded
    const SeriesCandidate candidate{ordinal, position};
    if (candidates.size() >= maxCount && !less(candidate, candidates.back())) continue;
    const auto pos = std::lower_bound(candidates.begin(), candidates.end(), candidate, less);
    candidates.insert(pos, candidate);
    if (candidates.size() > maxCount) candidates.pop_back();
  }

  result.reserve(candidates.size());
  std::string pathScratch;
  for (const auto& candidate : candidates) {
    if (!index.readRecord(candidate.ordinal, record)) continue;
    if (!index.readPath(record, pathScratch) || pathScratch.empty() || pathScratch == currentBookPath) continue;
    // The index can be stale (a book moved or was deleted since the last library scan);
    // unlike findNextBooks()'s live directory walk, this path comes from a cache, so it
    // is checked against the real card before being offered as something to open.
    if (!Storage.exists(pathScratch.c_str())) continue;
    result.push_back(pathScratch);
  }
  index.close();

  return result;
}
