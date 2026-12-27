#pragma once

#include <string>
#include <vector>

namespace NextBookFinder {

// Collects up to maxCount book files that order after currentBookPath's filename
// (natural sort, same ordering as the file browser) within the same folder.
// Returns bare filenames in sorted order; the current file itself is excluded.
// Single directory pass keeping only the maxCount best matches, so memory stays
// bounded regardless of folder size.
std::vector<std::string> findNextBooks(const std::string& currentBookPath, size_t maxCount);

// Up to maxCount books anywhere in the library that share seriesName and whose
// series position is strictly after seriesIndexValue's, ordered by position
// ascending. Returns full absolute paths (unlike findNextBooks, since a series
// can span folders); the current book itself is excluded. Empty when
// seriesName is blank, seriesIndexValue does not parse to a finite number, or
// the library index is not open/available -- the caller falls back to
// findNextBooks in all of those cases. One linear pass over the index, bounded
// insertion sort, so memory stays bounded regardless of library size.
std::vector<std::string> findNextInSeries(const std::string& currentBookPath, const std::string& seriesName,
                                           const std::string& seriesIndexValue, size_t maxCount);

}  // namespace NextBookFinder
