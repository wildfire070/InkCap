#pragma once

#include <ContentProtection.h>
#include <Memory.h>
#include <Print.h>
#include <ZipDirectoryCache.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "../GfxRenderer/ImageToneProfile.h"
#include "Epub/BookMetadataCache.h"
#include "Epub/EpubBodyTextSize.h"
#include "Epub/EpubCancellation.h"
#include "Epub/css/CssParser.h"
#include "Epub/image/PxcV2.h"

class ZipFile;
class ZipFileStreamReader;
class GfxRenderer;

class Epub {
 public:
  struct SyncMetadata {
    std::string isbn, asin, series, seriesIndex;
  };
  bool loadSyncMetadata(SyncMetadata& metadata);

 private:
  const EpubCancellation* cancellation = nullptr;
  bool cancelled() const { return cancellation && cancellation->isCancellationRequested(); }
  mutable std::unique_ptr<freeink::content::ContentDecryptor> decryptor;
  bool openProtection(bool retainDirectory = false) const;
  mutable std::string protectionError;
  // the ncx file (EPUB 2)
  std::string tocNcxItem;
  // the nav file (EPUB 3)
  std::string tocNavItem;
  // the guide TOC page (EPUB 2)
  std::string tocGuideItem;
  // where is the EPUBfile?
  std::string filepath;
  // the base path for items in the EPUB file
  std::string contentBasePath;
  // Stable cache path based on filepath
  std::string cachePath;
  // Spine and TOC cache
  std::unique_ptr<BookMetadataCache> bookMetadataCache;
  // CSS parser for styling
  std::unique_ptr<CssParser> cssParser;
  bool cssCacheReady = false;
  // CSS files
  std::vector<std::string> cssFiles;
  struct LocationSpineEntry {
    uint32_t startLocation = 0;
    uint32_t endLocation = 0;
    uint32_t wordStart = 0;
    uint32_t wordCount = 0;
    uint16_t chapterGroup = UINT16_MAX;
  };
  struct LocationChapterGroupEntry {
    uint16_t firstSpineIndex = 0;
    uint16_t lastSpineIndex = 0;
    bool valid = false;
  };

 public:
  void setCancellation(const EpubCancellation* token) { cancellation = token; }
  bool ensureOptimizerImageIndex();
  // Resolve packaged records before a new section opens the EPUB or an
  // uncached image is extracted. Retry transient I/O once per open so a
  // damaged index cannot trigger a ZIP scan for every image.
  void prepareReaderImageIndex() {
    if (!readerImageIndexAttemptsLeft) return;
    --readerImageIndexAttemptsLeft;
    if (ensureOptimizerImageIndex()) readerImageIndexAttemptsLeft = 0;
  }
  enum class OpenFailure : uint8_t {
    None,
    OutOfMemory,
    InvalidOrUnreadable,
    ProtectedUnavailable,
    LoanExpired,
    LoanClockUnavailable,
  };

  struct SourceChildRange {
    char name[12] = {};
    uint16_t offset = 0;
    uint16_t count = 0;
  };
  struct SourceSpineMapEntry {
    uint16_t sourceSpineIndex = UINT16_MAX;
    uint16_t firstRange = 0;
    uint8_t rangeCount = 0;
    uint8_t containerDepth = 0;
  };

 private:
  std::unique_ptr<LocationSpineEntry[]> locationSpine;
  size_t locationSpineCount = 0;
  mutable OptimizerFormat::Record optimizerLastHit;
  mutable std::unique_ptr<PxcV2Workspace> optimizerWorkspace;
  uint16_t optimizerIndexCount = 0;
  bool optimizerIndexReady = false;
  uint8_t readerImageIndexAttemptsLeft = 0;
  enum class ManifestState : uint8_t { Unknown, Absent, Present, Legacy, SizingSpecified };
  ManifestState optimizerManifest = ManifestState::Unknown;
  bool probeOptimizerManifest(uint32_t& crc, uint32_t& size);
  void readOptimizerSizing(uint32_t crc, uint32_t size);
  void loadReaderManifests();
  bool prepareOptimizerIndex(uint32_t crc, uint32_t size, size_t packagedSize = 0);
  std::array<uint32_t, 9> pendingManifestHeader{};
  void writeManifestCache(const std::array<uint32_t, 9>& header, const uint8_t* data) const;
  bool parseLocations(uint8_t* manifestData, size_t bytesRead);
  bool findOptimizerImage(const std::string& itemHref) const;
  std::unique_ptr<LocationChapterGroupEntry[]> locationChapterGroups;
  size_t locationChapterGroupCount = 0;
  std::unique_ptr<SourceSpineMapEntry[]> sourceSpineMap;
  std::unique_ptr<SourceChildRange[]> sourceChildRanges;
  size_t sourceSpineMapCount = 0;
  size_t sourceChildRangeCount = 0;
  uint16_t sourceSpineCount = 0;
  uint32_t totalLocations = 0;
  uint32_t totalWords = 0;
  uint32_t wordsPerReferencePage = 0;
  uint32_t totalReferencePages = 0;
  bool referencePagesUseCharacters = false;
  bool xLocationsLoaded = false;
  mutable ZipDirectoryCache zipDirectoryCache;
  OpenFailure lastLoadFailure = OpenFailure::None;
  bool sourceSpineMapDeclared = false;
  bool bodyTextMeasured_ = false;
  bool beginBodyTextMeasurement(bool hasPsram) {
    // One attempt per open, so the size cannot change halfway through a session.
    if (bodyTextMeasured_) return false;
    bodyTextMeasured_ = true;
    if (!hasPsram || decryptor) return false;
    // Normal opens already know the choice. Preparation can skip reader manifests.
    if (optimizerManifest == ManifestState::Unknown || optimizerManifest == ManifestState::Present) {
      uint32_t crc, size;
      if (probeOptimizerManifest(crc, size)) readOptimizerSizing(crc, size);
    }
    // An unreadable manifest is retryable. Never guess the user's preference.
    return optimizerManifest == ManifestState::Absent || optimizerManifest == ManifestState::Legacy;
  }
  std::array<uint16_t, EpubBodyTextSize::LOOKUPS> bodyTextScales_{256, 256};
  enum class CssParseStatus : uint8_t {
    Failed,
    Partial,
    RuleLimited,
    Complete,
  };

  bool findContentOpfFile(std::string* contentOpfFile, ZipFile* sharedZip = nullptr) const;
  bool parseContentOpf(BookMetadataCache::BookMetadata& bookMetadata, bool writeSpineEntries = true,
                       bool collectCssFiles = true, bool metadataOnly = false, std::string* seriesIndex = nullptr,
                       SyncMetadata* syncMetadata = nullptr, ZipFile* sharedZip = nullptr);
  bool parseTocNcxFile(ZipFile* sharedZip = nullptr) const;
  bool parseTocNavFile(ZipFile* sharedZip = nullptr) const;
  bool parseChapterStylesheet(CssParser& parser, const std::string& path, const std::string& cacheDir,
                              size_t& remainingImports) const;
  CssParseStatus parseCssFiles(bool forceRebuild = false, bool preserveExistingPartialOnFailure = false) const;
  void discoverCssFilesFromZip(ZipFile* sharedZip = nullptr);
  void releaseCssFileList();
  // A TOC the OPF declares can fail to parse on a fragmented heap (NCX/nav
  // parser setup refused) rather than the book genuinely having none. Tracked
  // in a 1-byte "toc.retry" sidecar so the reader's next open can retry
  // instead of permanently caching a lost TOC. Counted *before* the parse
  // attempt, so a crash mid-attempt still uses up a try; cleared on success.
  // hasPendingTocRetry() is public: callers decide whether a cached-but-
  // TOC-less book should be treated as "uncached" (show the indexing popup,
  // force a rebuild) before calling load().
  void recordLostTocRetryAttempt() const;
  void clearLostTocRetry() const;
  // Resolves every spine item's ZIP central-directory stat in one pass and
  // caches it on zipDirectoryCache (shared across every ZipFile this Epub
  // constructs), so readItemContentsToMemory/Stream for a spine href no
  // longer needs loadFileStatSlim's own per-call scan. Images are not
  // covered (spine items only, bounded by chapter count rather than the
  // book's full, much larger entry count -- see the heap-guard discipline
  // this mirrors). Heap-guarded; skips silently, never aborts, on a tight
  // heap or an already-attempted session.
  void prewarmSpineZipStats() const;

 public:
  enum class XLocationLoadMode : uint8_t {
    Immediate,
    Reader,  // Load both optional reader manifests together.
    Skip,
  };

  explicit Epub(std::string filepath, const std::string& cacheDir);
  ~Epub() = default;
  static uint64_t legacyCachePathHash(const std::string& filepath);
  static std::string cachePathForFilePath(const std::string& filepath, const std::string& cacheDir);
  // Resolve the stable cache path and migrate an older hash-named directory if
  // needed, without opening the EPUB or loading its metadata/location indexes.
  static std::string resolveCachePathForFilePath(const std::string& filepath, const std::string& cacheDir);

  // True when a metadata cache already exists for this book, i.e. load() will
  // hit the fast path instead of rebuilding. Cheap: no parsing, just a stat.
  static bool hasCache(const std::string& filepath, const std::string& cacheDir);
  std::string& getBasePath() { return contentBasePath; }
  // retryLostToc: when true, a cached-but-TOC-less book with a retry still due
  // (hasPendingTocRetry()) is rebuilt instead of reused as-is. Only the
  // reader's own open opts in; metadata-only/background callers do not, so
  // they never pay an unexpected rebuild or show the indexing popup for this.
  // prewarmSpineStats: when true, runs prewarmSpineZipStats() once load()
  // succeeds. Opt-in for the same reason: it's only worth its one-time cost
  // (and its own heap-guarded allocation) for a caller about to actually
  // read the book's chapters, not a metadata-only/background open.
  bool load(bool buildIfMissing = true, bool skipLoadingCss = false,
            XLocationLoadMode xLocationLoadMode = XLocationLoadMode::Immediate, bool cacheCumulativeSpineSizes = false,
            bool skipScraping = false, bool retryLostToc = false, bool prewarmSpineStats = false);
  // True when a prior build's TOC was lost to a fragmented heap and a retry
  // (see load()'s retryLostToc) is still due. Cheap: one sidecar byte, no
  // cache load. Usable right after construction, before load().
  bool hasPendingTocRetry() const;
  // On a fresh Epub, load only the data needed to calculate a saved percentage.
  // Keep protection and location-based progress semantics without creating a CSS parser.
  bool loadCachedProgressMetadata();
  // Title and author only, without building the spine/TOC/CSS/cover caches
  // load() does. Reuses an existing metadata cache when there is one unless
  // allowCachedMetadata is false. Cache invalidation is the caller's job, so
  // metadata reads cannot delete per-book progress or settings. Parsing stops
  // at </metadata>, before the manifest. Used by the
  // Library index builder, which reads every EPUB on the card and cannot
  // afford a full load() per book.
  // fullMetadata, when non-null, receives a copy of the complete internal metadata struct
  // (rating/chapters/completion/updated/wordCount/fictags/ships/characters, everything this
  // function otherwise computes and discards) -- for callers that need more than just
  // title/author/series/genre without paying for a second parse. Forces the fresh-parse path
  // (bypasses the cached book.bin fast path below), since book.bin doesn't persist `subject`/
  // plain `series`, so a cached read would silently hand back an incomplete struct.
  bool loadMetadata(std::string& title, std::string& author, bool allowCachedMetadata = true,
                    std::string* series = nullptr, std::string* genre = nullptr, std::string* seriesIndex = nullptr,
                    BookMetadataCache::BookMetadata* fullMetadata = nullptr);
  // Loads optional stable-page and source-spine metadata after a Skip-mode open.
  // Failure leaves normal size-based progress available.
  bool loadXLocations();
  void finishReaderOpen(bool (*interrupted)()) {
    if (pendingManifestHeader[0]) {
      writeManifestCache(pendingManifestHeader, nullptr);
      pendingManifestHeader = {};
    }
    if (bookMetadataCache) bookMetadataCache->warmSpineSizes(interrupted);
  }
  OpenFailure getLastLoadFailure() const { return lastLoadFailure; }
  bool clearCache() const;
  void setupCacheDir() const;
  const std::string& getCachePath() const;
  const std::string& getPath() const;
  const std::string& getTitle() const;
  const std::string& getAuthor() const;
  const std::string& getLanguage() const;
  // dc:subject tags (Calibre convention), ", "-joined. Distinct from AO3's own
  // fandom/relationship tags.
  const std::string& getTags() const;
  // True when parsed EPUB metadata identifies a cover image. Requires load().
  bool hasCoverImage() const;
  bool hasJpegCover() const;
  std::string getCoverBmpPath(bool cropped = false, ImageToneProfile toneProfile = ImageToneProfile::Legacy) const;
  bool generateCoverBmp(bool cropped = false, const GfxRenderer* renderer = nullptr, int readerFontId = 0,
                        ImageToneProfile toneProfile = ImageToneProfile::Legacy) const;
  std::string getThumbBmpPath() const;
  // Deprecated compatibility wrapper; forwards to getThumbBmpPath(0, height).
  [[deprecated("use getThumbBmpPath(int width, int height)")]]
  std::string getThumbBmpPath(int height) const;
  // Returns the thumbnail cache path. width <= 0 derives the default 3:5
  // (width:height) thumbnail width from height; height <= 0 uses the default
  // thumbnail height.
  std::string getThumbBmpPath(int width, int height) const;
  // Returns a Minimal-style adaptive thumbnail path. Normal cover ratios fill
  // the requested box; unusual ratios are contained inside the box.
  std::string getAdaptiveThumbBmpPath(int width, int height) const;
  // Deprecated compatibility wrapper; forwards to generateThumbBmp(0, height).
  [[deprecated("use generateThumbBmp(int width, int height)")]]
  bool generateThumbBmp(int height, const GfxRenderer* renderer = nullptr, int readerFontId = 0) const;
  // Writes a thumbnail BMP to cache. width <= 0 derives the default 3:5
  // (width:height) thumbnail width from height; height <= 0 uses the default
  // thumbnail height.
  // Returns false on missing cache/cover, unsupported image format, or conversion failure.
  bool generateThumbBmp(int width, int height, const GfxRenderer* renderer = nullptr, int readerFontId = 0) const;
  // Generate a Home thumbnail from the EPUB cover without building reader pages or indexes.
  // Called with two distinct, missing carousel sizes. False requests the single-size fallback.
  bool tryGenerateJpegThumbPair(int width, int height, int secondWidth, int secondHeight, const GfxRenderer& renderer,
                                int readerFontId) const;
  bool generateCoverGridThumbnail(int width, int height, const GfxRenderer* renderer, int readerFontId);
  // Writes a thumbnail that can either crop-to-fill or contain unusual cover
  // ratios, depending on the source image dimensions.
  bool generateAdaptiveThumbBmp(int width, int height, const GfxRenderer* renderer = nullptr,
                                int readerFontId = 0) const;
  // Picks whichever of the two standard portrait cover ratios (3:4 or 2:3) this
  // book's actual embedded cover art is closer to, and returns the width to
  // pair with `height` at that ratio -- e.g. for use with
  // getAdaptiveThumbBmpPath()/generateAdaptiveThumbBmp(), so a cover that's
  // genuinely 2:3 gets a 2:3 box instead of being cropped to fit a 3:4 one.
  // Reads only the cover image's header (no full decode). Requires load() to
  // have already found the cover's item href; falls back to the 3:4 width when
  // there's no cover to peek, or its dimensions can't be read.
  int pickCoverThumbWidth(int height) const;
  uint8_t* readItemContentsToBytes(const std::string& itemHref, size_t* size = nullptr,
                                   bool trailingNullByte = false) const;
  // Probes finish validating protected content. A cancelled extraction can stop
  // immediately because its caller discards the incomplete output.
  enum class StreamEarlyStop { Disabled, Probe, Immediate };
  bool readItemContentsToStream(const std::string& itemHref, Print& out, size_t chunkSize,
                                StreamEarlyStop earlyStop = StreamEarlyStop::Disabled) const;
  // Publisher-font access also reverses declared Adobe font obfuscation.
  bool readFontContentsToStream(const std::string& itemHref, Print& out, size_t chunkSize) const;
  bool extractItemToFile(const std::string& itemHref, const std::string& destPath, size_t chunkSize = 4096) const;
  // Transient image source, PSRAM only; an empty result uses the SD fallback.
  HeapByteBuffer readItemToPsram(const std::string& itemHref, size_t& size) const;
  bool getItemSize(const std::string& itemHref, size_t* size) const;
  bool beginStagedChapter(const std::string& itemHref, ZipFileStreamReader& stream) const;
  struct ItemIdentity {
    uint32_t crc32 = 0;
    uint32_t compressedSize = 0;
    uint32_t uncompressedSize = 0;
    bool encrypted = false;
    bool adobeObfuscated = false;
    std::array<uint8_t, 16> adobeKey{};
  };
  // ZIP identity lets callers reuse extracted, unencrypted resources across
  // reader sessions. Protected resources must include their decryption key in
  // cache identity, so callers should treat them as session-only.
  bool getItemIdentity(const std::string& itemHref, ItemIdentity& identity) const;
  bool getOptimizerImageDimensions(const std::string& itemHref, uint16_t& width, uint16_t& height) const;
  // Seed exact optimizer images or modestly downscale a PXC2 cover.
  bool seedOptimizerImageCache(const std::string& itemHref, int expectedWidth, int expectedHeight,
                               const std::string& destPxcPath, Print* preview = nullptr) const;
  BookMetadataCache::SpineEntry getSpineItem(int spineIndex) const;
  BookMetadataCache::TocEntry getTocItem(int tocIndex) const;
  int getSpineItemsCount() const;
  int getTocItemsCount() const;
  int getSpineIndexForTocIndex(int tocIndex) const;
  int getTocIndexForSpineIndex(int spineIndex) const;
  bool isNavigationDocumentSpine(int spineIndex, bool* scanSucceeded = nullptr) const;
  size_t getCumulativeSpineItemSize(int spineIndex) const;
  int getSpineIndexForTextReference() const;

  size_t getBookSize() const;
  bool hasXLocations() const { return xLocationsLoaded; }
  bool hasStablePageNumbers() const;
  bool resolveReferenceTextProgress(int spineIndex, uint32_t textOffset, uint32_t sectionTextLength,
                                    double& completedUnits, double& totalUnits) const;
  uint32_t getReferencePageCount() const { return hasStablePageNumbers() ? totalReferencePages : 0; }
  float calculateSizeProgress(int currentSpineIndex, float currentSpineRead) const;
  float calculateProgress(int currentSpineIndex, float currentSpineRead) const;
  // percent is 0.0-100.0; callers may pass fractional values from decimal keypad entry.
  bool resolveLocationPercentToSpineProgress(float percent, int& spineIndex, float& spineProgress) const;
  bool resolveReferencePage(int currentSpineIndex, float currentSpineRead, uint32_t& currentPage,
                            uint32_t& pageCount) const;
  bool resolveReferencePageToSpineProgress(uint32_t page, int& spineIndex, float& spineProgress) const;
  bool resolveReferencePageTarget(uint32_t page, int& spineIndex, float& spineProgress, uint32_t& spineUnitOffset,
                                  uint32_t& spineUnitCount, bool& usesCharacters) const;
  bool resolveChapterGroupRange(int currentSpineIndex, int& firstSpineIndex, int& lastSpineIndex) const;
  bool hasChapterGroups() const { return locationChapterGroupCount > 0; }
  bool hasSourceSpineMap() const { return sourceSpineMapCount > 0; }
  bool requiresSourceSpineMap() const { return (hasChapterGroups() || sourceSpineMapDeclared) && !hasSourceSpineMap(); }
  bool getSourceSpineMapEntry(int currentSpineIndex, SourceSpineMapEntry& entry) const;
  const SourceChildRange* getSourceChildRange(const SourceSpineMapEntry& entry, size_t ordinal) const;
  bool findCurrentSpineForSource(int sourceIndex, uint8_t containerDepth, const char* childName,
                                 uint16_t sourceSiblingIndex, int& currentSpineIndex,
                                 uint16_t& currentSiblingIndex) const;
  // Chapter layout must never consult the aggregate book font/size catalog.
  using ExtendChapterCssInput = bool (*)(void*, size_t);
  std::unique_ptr<CssParser> loadChapterCss(const std::string& htmlPath, const std::string& chapterHref,
                                            CssParser::CacheLoadMode mode, size_t fullSize = 0,
                                            ExtendChapterCssInput extend = nullptr, void* context = nullptr) const;
  CssParser* getCssParser() const { return cssParser.get(); }
  // Load or build the CSS rule cache on demand when the reader enables
  // publisher styles after opening a book with CSS loading skipped.
  bool ensureCssCache();
  // Finds the size most of the book's prose is styled at, once per book. Call before
  // layout; until then, and when it cannot be measured, bodyTextScale() is 256.
  void ensureBodyTextScale();
  uint16_t bodyTextScale(const EpubRenderMode mode) const {
    return mode == EpubRenderMode::Light ? 256 : bodyTextScales_[EpubBodyTextSize::lookup(mode)];
  }
  int resolveHrefToSpineIndex(const std::string& href, int sourceSpineIndex) const;

  // AO3 Support
  bool hasAo3Info() const;
  std::string getAo3WorkId() const;
  std::string getAo3UpdateDate() const;
  bool isAo3Completed() const;
  void saveAo3Info(const std::string& workId, const std::string& date, bool completed) const;
  // Records the AO3 work ID / BookFusion ID (book-ids.json) for a cached book that predates that file.
  void backfillBookIds();
  std::string sniffPublisher() const;
  // Story summary, from dc:description in the OPF. FanFicFare (AO3 exports) wraps
  // it as HTML escaped a second level deep -- e.g. "&lt;div class=&quot;userstuff&quot;
  // &gt;&lt;p&gt;...&lt;/p&gt;&lt;/div&gt;" -- so once the outer XML parse decodes that
  // one level, what's left is real markup around the actual text; this strips
  // those tags and collapses whitespace down to plain, single-paragraph text.
  // Empty if the book has no dc:description.
  std::string getDescription() const;

  // BookFusion's "bookshelf" Calibre custom column value, read straight out of the
  // EPUB's own OPF metadata (no network call). Empty if absent or not yet loaded.
  const std::string& getBookshelf() const;

  const std::string& getSeriesName() const;
  // Calibre stores the index as a float ("1.0"); trailing zeros/dot trimmed for display.
  std::string getSeriesIndex() const;
  // User's own Calibre custom column for content rating (Explicit/Mature/General/
  // Teen/-), from calibre:user_metadata:#rating -- distinct from Ao3Librarian's own
  // AO3-preface-scraped rating.
  const std::string& getContentRating() const;

  const std::string& getChapters() const;         // calibre:user_metadata:#chapters, e.g. "1/1"
  const std::string& getCompletionStatus() const;  // calibre:user_metadata:#completionstatus
  // Story's own last-update date on AO3 (calibre:user_metadata:#updated) -- distinct
  // from getAo3UpdateDate() above, which is the export timestamp.
  const std::string& getUpdatedDate() const;
  bool isLiked() const;        // calibre:user_metadata:#like
  bool getReadStatus() const;  // calibre:user_metadata:#readstatus

  // AO3 word count (calibre:user_metadata:#wordcount), author-reported -- distinct from
  // Ao3Librarian's own on-device chapter-text estimate (see Ao3LibraryMetadata::wordCountIsEstimate).
  const std::string& getWordCount() const;
  const std::string& getFicTags() const;    // calibre:user_metadata:#fictags, ", "-joined
  // Primary pairing (calibre:user_metadata:#mainship) -- empty on files exported before this
  // column existed; those older files put the combined ship list in getOtherShips() instead.
  const std::string& getMainShip() const;
  const std::string& getOtherShips() const;  // calibre:user_metadata:#otherships or #relationships
  const std::string& getCharacters() const;  // calibre:user_metadata:#characters -- filtered list

 private:
  // Styles kept from one chapter, for the next one if it links the same stylesheets.
  struct ReusableCss {
    std::unique_ptr<CssParser> parser;
    uint64_t identity = 0;  // Zero when the last chapter linked none.
  };
  std::unique_ptr<CssParser> loadLinkedCss(const std::vector<std::string>& paths, CssParser::CacheLoadMode mode,
                                           ReusableCss* reusable = nullptr) const;
  bool measureBodyText(int spineIndex, size_t sampleBytes, ReusableCss& css, EpubBodyTextSize& size,
                       bool& reachedEnd) const;
  std::string getCachedCoverImagePath(const std::string& coverImageHref) const;
  bool ensureCachedCoverImage(const std::string& coverImageHref, std::string& outPath) const;
  bool generateThumbBmpInternal(int width, int height, bool adaptiveContain, const GfxRenderer* renderer,
                                int readerFontId, const std::string* coverHrefOverride = nullptr,
                                MonoDither monoDither = MonoDither::Atkinson) const;
  // Path of a cover image file that may sit beside the book on the SD card
  // ("/Libby/Title.epub" -> "/Libby/Title.jpg"), for `ext` including the dot.
  std::string sidecarCoverPath(const char* ext) const;
  // Build the thumbnail from that sidecar, if one is there and converts.
  //
  // A book cannot be assumed to carry usable artwork of its own: an encrypted
  // library loan's embedded cover is unreadable, and plenty of sideloaded EPUBs
  // (AO3 downloads included) simply have none. Whoever put the book on the card
  // fetches the artwork from the catalogue that has it and drops it next to the
  // book. Tried only after the embedded cover has failed or is absent, so a
  // book that already has usable artwork of its own keeps using that.
  bool generateThumbBmpFromSidecar(int width, int height, bool adaptiveContain, const std::string& thumbPath,
                                   const GfxRenderer* renderer, int readerFontId,
                                   MonoDither monoDither = MonoDither::Atkinson) const;
};
