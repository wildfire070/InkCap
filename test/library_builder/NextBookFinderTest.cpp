#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "CrossPointSettings.h"
#include "HalStorage.h"
#include "LibraryFormat.h"
#include "NextBookFinder.h"

namespace {
class NextBookFinderTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    SETTINGS.showHiddenFiles = false;
  }
};

constexpr char LIBRARY_INDEX[] = "/.crosspoint/library.idx";

struct SeriesFixtureBook {
  std::string name;            // bare filename; the fixture puts every book at root ("/name")
  std::string seriesName;      // may be empty
  std::string seriesIndexText;  // may be empty; encoded via library::encodeSeriesPosition
};

// Builds a minimal, valid CLX1 blob (root-only folder, current format version) with one
// record per book, each carrying a series name + position in its own name blob -- just
// enough for findNextInSeries() to scan; author/title/source-author/genre/fold are all
// empty/zeroed, since nothing under test reads them. Also stages each book's own path as
// a real fake file, matching findNextInSeries()'s Storage.exists() check on a candidate.
std::string buildSeriesIndexBlob(const std::vector<SeriesFixtureBook>& books) {
  for (const auto& book : books) fake::add("/" + book.name);

  library::ClixHeader header{};
  std::memcpy(header.magic, library::CLIX_MAGIC, sizeof(header.magic));
  header.formatVersion = library::CLIX_FORMAT_VERSION;
  header.foldVersion = library::CLIX_FOLD_VERSION;
  header.bookCount = static_cast<uint16_t>(books.size());
  header.folderCount = 1;

  // One root folder entry: pathLen=1, content '/' -- matches the real walk's top-level
  // call, library::buildLibraryIndex(rootPath="/", ...).
  const std::vector<uint8_t> folderBytes{1, '/'};

  std::vector<uint8_t> nameBytes;
  std::vector<uint32_t> nameOffsets;
  for (const auto& book : books) {
    nameOffsets.push_back(static_cast<uint32_t>(nameBytes.size()));
    const uint64_t pathHash = 0;  // not read by findNextInSeries()
    const auto* hashBytes = reinterpret_cast<const uint8_t*>(&pathHash);
    nameBytes.insert(nameBytes.end(), hashBytes, hashBytes + sizeof(pathHash));
    nameBytes.insert(nameBytes.end(), book.name.begin(), book.name.end());
    nameBytes.push_back(0);  // author (field 0), empty
    nameBytes.push_back(0);  // title (field 1), empty
    nameBytes.push_back(0);  // source author (field 2), empty
    nameBytes.push_back(static_cast<uint8_t>(book.seriesName.size()));  // series (field 3)
    nameBytes.insert(nameBytes.end(), book.seriesName.begin(), book.seriesName.end());
    nameBytes.push_back(0);  // genre (field 4), empty
    const uint32_t position = library::encodeSeriesPosition(book.seriesIndexText);
    const auto* positionBytes = reinterpret_cast<const uint8_t*>(&position);
    nameBytes.insert(nameBytes.end(), positionBytes, positionBytes + sizeof(position));
  }

  library::layoutSections(header, static_cast<uint32_t>(folderBytes.size()), static_cast<uint32_t>(nameBytes.size()));
  std::vector<uint8_t> bytes(header.selfSize, 0);
  std::memcpy(bytes.data(), &header, sizeof(header));
  std::memcpy(bytes.data() + header.folderStart, folderBytes.data(), folderBytes.size());
  std::memcpy(bytes.data() + header.nameStart, nameBytes.data(), nameBytes.size());
  for (size_t i = 0; i < books.size(); ++i) {
    library::ClixRecord record{};
    record.nameOff = nameOffsets[i];
    record.nameLen = static_cast<uint8_t>(books[i].name.size());
    std::memcpy(bytes.data() + library::recordOffset(header, static_cast<uint16_t>(i)), &record, sizeof(record));
  }
  return std::string(bytes.begin(), bytes.end());
}

TEST_F(NextBookFinderTest, RootReportsAreNotSuggestedEvenWhenHiddenFilesAreShown) {
  fake::add("/!current.epub");
  fake::add("/.hidden.txt");
  fake::add("/My CLIPPINGS.txt");
  fake::add("/Crash_Report.txt");
  fake::add("/next.epub");

  EXPECT_EQ(NextBookFinder::findNextBooks("/!current.epub", 4), (std::vector<std::string>{"next.epub"}));
  SETTINGS.showHiddenFiles = true;
  EXPECT_EQ(NextBookFinder::findNextBooks("/!current.epub", 4), (std::vector<std::string>{".hidden.txt", "next.epub"}));
}

TEST_F(NextBookFinderTest, NestedNamesRemainEligibleUnlessInsideARootResourceDirectory) {
  fake::add("/books/fonts/!current.epub");
  fake::add("/books/fonts/My Clippings.txt");
  fake::add("/books/fonts/crash_report.txt");
  fake::add("/FoNtS/!current.epub");
  fake::add("/FoNtS/license.txt");

  EXPECT_EQ(NextBookFinder::findNextBooks("/books/fonts/!current.epub", 4),
            (std::vector<std::string>{"My Clippings.txt", "crash_report.txt"}));
  EXPECT_TRUE(NextBookFinder::findNextBooks("/FoNtS/!current.epub", 4).empty());
  EXPECT_EQ(fake::directoryOpensByPath["/FoNtS"], 0u);
}

TEST_F(NextBookFinderTest, FindsLaterVolumesInTheSameSeriesLibraryWideOrderedByPosition) {
  fake::add(LIBRARY_INDEX, buildSeriesIndexBlob({
                                {"vol1.epub", "Earthsea", "1"},
                                {"vol4.epub", "Earthsea", "4"},
                                {"vol2.epub", "Earthsea", "2"},
                                {"other.epub", "A Different Series", "3"},
                            }));

  // Currently reading volume 1 ("1"): volumes 2 and 4 qualify (strictly after), volume 1
  // itself and the other series' volume 3 do not. Ordered by position ascending.
  EXPECT_EQ(NextBookFinder::findNextInSeries("/vol1.epub", "Earthsea", "1", 3),
            (std::vector<std::string>{"/vol2.epub", "/vol4.epub"}));
}

TEST_F(NextBookFinderTest, CapsAtMaxCountKeepingTheLowestOrderingMatches) {
  fake::add(LIBRARY_INDEX, buildSeriesIndexBlob({
                                {"vol5.epub", "Earthsea", "5"},
                                {"vol3.epub", "Earthsea", "3"},
                                {"vol4.epub", "Earthsea", "4"},
                            }));

  EXPECT_EQ(NextBookFinder::findNextInSeries("/vol1.epub", "Earthsea", "1", 2),
            (std::vector<std::string>{"/vol3.epub", "/vol4.epub"}));
}

TEST_F(NextBookFinderTest, SeriesNameMatchIsCaseAndDiacriticInsensitive) {
  fake::add(LIBRARY_INDEX, buildSeriesIndexBlob({{"vol2.epub", "EARTHSEA", "2"}}));

  EXPECT_EQ(NextBookFinder::findNextInSeries("/vol1.epub", "earthsea", "1", 3),
            (std::vector<std::string>{"/vol2.epub"}));
}

TEST_F(NextBookFinderTest, EmptySeriesNameReturnsEmptyWithoutTouchingTheIndex) {
  // No library.idx seeded at all: a crash here would mean the function tried to open it
  // regardless of the empty series name, instead of returning early.
  EXPECT_TRUE(NextBookFinder::findNextInSeries("/vol1.epub", "", "1", 3).empty());
}

TEST_F(NextBookFinderTest, UnparsableSeriesIndexReturnsEmpty) {
  // vol10 sits deliberately far past "4": if a partially-valid prefix were loosely parsed
  // as plain 4.0 instead of being rejected outright, vol10 (position 10) would wrongly
  // qualify as "after" and get returned, so this fixture can actually catch that -- a
  // fixture with nothing past position 4 could pass this test for the wrong reason.
  fake::add(LIBRARY_INDEX, buildSeriesIndexBlob({{"vol2.epub", "Earthsea", "2"}, {"vol10.epub", "Earthsea", "10"}}));

  EXPECT_TRUE(NextBookFinder::findNextInSeries("/vol1.epub", "Earthsea", "", 3).empty());
  EXPECT_TRUE(NextBookFinder::findNextInSeries("/vol1.epub", "Earthsea", "not a number", 3).empty());
  // A partially-valid prefix must be rejected exactly as library::encodeSeriesPosition()
  // rejects it for every other book's own stored position -- not parsed as a bare "4"
  // just because it's the current book's live metadata rather than something already
  // validated and written to disk.
  EXPECT_TRUE(NextBookFinder::findNextInSeries("/vol1.epub", "Earthsea", "4abc", 3).empty());
}

TEST_F(NextBookFinderTest, MissingLibraryIndexReturnsEmpty) {
  // fake::reset() in SetUp() leaves no library.idx on disk.
  EXPECT_TRUE(NextBookFinder::findNextInSeries("/vol1.epub", "Earthsea", "1", 3).empty());
}

TEST_F(NextBookFinderTest, BooksWithNoSeriesPositionAtAllAreSkipped) {
  fake::add(LIBRARY_INDEX, buildSeriesIndexBlob({
                                {"untagged.epub", "Earthsea", ""},  // series set, no position
                                {"vol2.epub", "Earthsea", "2"},
                            }));

  EXPECT_EQ(NextBookFinder::findNextInSeries("/vol1.epub", "Earthsea", "1", 3),
            (std::vector<std::string>{"/vol2.epub"}));
}

TEST_F(NextBookFinderTest, StaleIndexEntryForADeletedFileIsSkipped) {
  // The index can be older than the card: vol2.epub matched every other check (series,
  // position) but was deleted after the last library scan, so it must not be offered.
  fake::add(LIBRARY_INDEX, buildSeriesIndexBlob({
                                {"vol2.epub", "Earthsea", "2"},
                                {"vol3.epub", "Earthsea", "3"},
                            }));
  Storage.remove("/vol2.epub");

  EXPECT_EQ(NextBookFinder::findNextInSeries("/vol1.epub", "Earthsea", "1", 3),
            (std::vector<std::string>{"/vol3.epub"}));
}
}  // namespace
