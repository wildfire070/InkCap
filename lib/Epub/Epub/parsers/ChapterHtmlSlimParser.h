#pragma once
#include <Arena.h>
#include <HalStorage.h>
#include <ZipFile.h>
#include <expat.h>

#include <array>
#include <climits>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "Epub/EpubBodyTextSize.h"
#include "Epub/EpubRenderMode.h"
#include "Epub/FontSizeLadder.h"
#include "Epub/FootnoteEntry.h"
#include "Epub/Page.h"
#include "Epub/ParsedText.h"
#include "Epub/ReaderRenderSpec.h"
#include "Epub/WordSpacing.h"
#include "Epub/blocks/ImageBlock.h"
#include "Epub/blocks/TextBlock.h"
#include "Epub/css/CssParser.h"
#include "Epub/css/CssStyle.h"
#include "Epub/tables/CompactTableLayout.h"

class GfxRenderer;
class Epub;
#define MAX_WORD_SIZE 200

class ChapterHtmlSlimParser {
 public:
  enum class ParseStatus { More, Done, Error };

 private:
  static constexpr uint8_t MAX_SIMPLE_TABLE_COLUMNS = 8;
  static constexpr uint16_t MAX_SIMPLE_TABLE_CELL_WORDS = 160;
  // Dense SD-font table rows retain many TextBlocks on C3. Bound their combined
  // line count per physical page so incremental indexing can keep making progress.
  static constexpr uint16_t MAX_COMPACT_TABLE_TEXT_LINES_PER_PAGE = 48;
  static constexpr uint8_t TABLE_CELL_PADDING = 6;
  static constexpr size_t MAX_INLINE_STYLE_DEPTH = 64;
  static constexpr size_t MAX_PENDING_INLINE_IMAGES = 16;
  static constexpr size_t MAX_BLOCK_STYLE_DEPTH = 16;
  // ancestorStack_ (below) grows one heap-string-holding entry per open tag
  // in the chapter's XHTML, which is fully attacker-controlled EPUB content
  // -- a crafted chapter with a long run of nested tags would otherwise grow
  // it without bound, aborting the device on allocation failure under this
  // build's -fno-exceptions (same bug class as MAX_INLINE_STYLE_DEPTH above,
  // and as DictHtmlRenderer::kMaxTagNesting). Entries past this depth are
  // simply not pushed; the close-tag handler's "pop ancestor entries at or
  // below the new depth" loop needs no matching bookkeeping change, since it
  // pops by comparing each entry's own stored depth against the current
  // depth, not a per-close-tag counter.
  static constexpr size_t MAX_CSS_ANCESTOR_DEPTH = 64;
  // Nested bordered blocks (e.g. a bordered <div> containing a bordered
  // <blockquote>) are rare in real EPUBs; a small cap keeps borderBoxStack_'s
  // footprint negligible while still covering realistic nesting.
  static constexpr size_t MAX_BORDER_BOX_DEPTH = 4;

  Epub* epub;
  const std::string& filepath;
  GfxRenderer& renderer;
  std::function<void(std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t, uint32_t)> completePageFn;
  std::function<void()> popupFn;  // Popup callback
  int depth = 0;
  int skipUntilDepth = INT_MAX;
  int skipEndElementStateUntilDepth = INT_MAX;
  int boldUntilDepth = INT_MAX;
  int italicUntilDepth = INT_MAX;
  int underlineUntilDepth = INT_MAX;
  int strikethroughUntilDepth = INT_MAX;
  int headingDepth = -1;
  int headingGroupDepth = -1;
  bool headingOpenerActive = false;
  // buffer for building up words from characters, will auto break if longer than this
  // leave one char at end for null pointer
  char inlineWordBuffer[MAX_WORD_SIZE + 1] = {};
  // Used only if the normal token limit falls inside an Indic run.
  std::unique_ptr<char[]> extendedWordBuffer;
  int wordBufferCapacity = MAX_WORD_SIZE;
  char* partWordBuffer() { return extendedWordBuffer ? extendedWordBuffer.get() : inlineWordBuffer; }
  bool makeRoomForWordCodepoint(const unsigned char* next);
  int partWordBufferIndex = 0;
  uint32_t partWordVisibleOffset = 0;
  uint32_t visibleTextOffset = 0;
  uint32_t sourceTextOffset = 0;
  uint32_t partWordSourceOffset = 0;
  // Allocated only when hidden source text interrupts one pending visible word.
  std::vector<ParsedText::SourceGap> partWordSourceGaps;
  void recordPartWordSourceGap(uint32_t length);
  uint32_t partWordReferenceOffset = 0;
  int16_t partWordInlinePadding = 0;
  int16_t pendingInlinePadding = 0;
  uint32_t referenceTextOffset = 0;
  bool referenceTextStarted = false;
  bool referenceWhitespacePending = false;
  bool trackReferenceCharacters = false;
  int referenceExcludedUntilDepth = INT_MAX;
  int sourceExcludedUntilDepth = INT_MAX;
  uint16_t currentTextRunBytes = 0;
  bool nextWordContinues = false;  // true when next flushed word attaches to previous (inline element boundary)
  std::unique_ptr<ParsedText> currentTextBlock = nullptr;
  bool emptyTextBlockAfterImage = false;  // Container insets must not leak into following text.
  // Ruby text state
  bool inRuby = false;
  int rubyStartWordIndex = -1;
  bool collectingRubyText = false;
  std::string rubyTextBuffer;
  std::unique_ptr<Page> currentPage = nullptr;
  int16_t currentPageNextY = 0;
  uint32_t currentPageVisibleOffset = 0;
  uint32_t currentPageReferenceOffset = 0;
  bool currentPageVisibleOffsetSet = false;
  int fontId;
  uint16_t rootFontScale = 256;
  float bodyTextZoom = 1.0f;    // Makes the book's main text match the reader's size.
  bool exactFontSizes = false;  // Resolve nested sizes before rounding; other books keep their layout.
  std::array<int, MAX_BLOCK_STYLE_DEPTH> blockStyleDepths_{};
  std::array<uint16_t, MAX_BLOCK_STYLE_DEPTH> imageContainerWidths_{};
  BlockStyle pushBlockStyle(const BlockStyle& own, const CssStyle& css, float emSize);
  int currentTextFontId() const;
  // Returns true only when a smaller body declaration was normalized.
  bool applyBlockFontSize(const CssStyle& cssStyle, const char* tag, BlockStyle& style);
  bool ruled = false;
  bool autoFitLineSpacing = false;
  float lineCompression;
  bool extraParagraphSpacing;
  uint8_t paragraphIndentation;
  uint8_t paragraphAlignment;
  uint16_t viewportWidth;
  uint16_t viewportHeight;
  bool hyphenationEnabled;
  bool focusReadingEnabled;
  bool guideReadingEnabled;
  uint8_t wordSpacing;
  int8_t characterSpacing = 0;
  CssParser* cssParser;
  bool embeddedStyle;
  PublisherFonts publisherFonts = PublisherFonts::Off;
  uint32_t effectiveFontFamily = 0;
  uint32_t bodyFontFamily = 0;
  bool detectBodyFont();
  static bool scanBodyFont(XML_Parser parser, FsFile& file, const CssParser& css, uint32_t& family,
                           bool preferParagraph, bool* lowMemoryAbort = nullptr, bool* inputReadError = nullptr);
  // Measured once per chapter build (see BodySizeProbe/detectBodySizeScale): the factor every
  // block's fontSizeMultiplier is rescaled by in resolveBlockFont(), so a publisher stylesheet
  // that declares every paragraph's font-size away from the nominal 100% reads at the user's
  // actual chosen reading size again. 1.0 (the default, and what a chapter with no detected
  // shrink keeps) is a complete no-op.
  float bodySizeScale_ = 1.0f;
  bool detectBodySizeScale();
  uint8_t imageRendering;
  std::string contentBase;
  std::string imageBasePath;
  int imageCounter = 0;
  struct PendingInlineImage {
    uint16_t id;
    uint8_t linkId;
    std::unique_ptr<ImageBlock> block;
  };
  std::vector<PendingInlineImage> pendingInlineImages;
  uint16_t nextInlineImageId = 1;

  // A floated image (figleft/figright: float:left/right on a div wrapping an <img>, e.g. a
  // Gutenberg chapter-opener ornament) is deferred until the paragraph that is to wrap beside
  // it is known, unlike pendingInlineImages above, which flows a small image into the SAME
  // block's own line as same-paragraph content. See attachPendingFloatImage/makePages.
  struct PendingFloatImage {
    bool active = false;
    std::string cachedImagePath;
    std::string sourcePath;
    int16_t width = 0;
    int16_t height = 0;
    bool isRight = false;
  };
  PendingFloatImage pendingFloatImage_;
  void attachPendingFloatImage(BlockStyle& bs);
  // Raw pointer to the PageImage attachPendingFloatImage just placed (owned by
  // currentPage->elements; stable across vector growth since only the unique_ptr moves, not the
  // heap object it owns -- same pattern as BorderBoxScope::elem). Consumed once by makePages()'s
  // originating-block re-anchor below, which must move the already-drawn image's yPos in lockstep
  // with its float zone, or the two go out of sync whenever the block has its own top inset.
  PageImage* pendingFloatImageElem_ = nullptr;

  // Depth-stack of currently-open float:left/right ancestors, so an <img> nested inside one is
  // recognised as floated (see startElement's IMAGE_TAGS branch) and so the matching close tag
  // (endElement) knows when the float has ended. Separate from blockStyleBuf_'s own depth
  // tracking: a float wrapper's only child is often just the <img>, with no block-style entry
  // of its own.
  static constexpr int kMaxFloatDepth = 4;
  int floatDepth_ = 0;
  int floatOpenDepths_[kMaxFloatDepth] = {};
  bool floatOpenSides_[kMaxFloatDepth] = {};  // true = right float

  // The float zone currently in effect: injected into every block that overlaps it vertically
  // until layout passes its bottom (makePages()). Coordinates are page-relative and are
  // corrected to the originating block's real first-line position once that is known (the
  // provisional guess made when the image is placed, in attachPendingFloatImage, assumes no
  // further top margin intervenes). activeFloatBottom_ == 0 means no float is active.
  int16_t activeFloatTop_ = 0;
  int16_t activeFloatBottom_ = 0;
  int16_t activeFloatWidth_ = 0;
  bool activeFloatIsRight_ = false;
  // Set by attachPendingFloatImage when it attaches a zone to currentTextBlock; read and cleared
  // at the top of makePages() so it knows whether the block it is about to lay out is the one the
  // image was just placed beside (whose zone needs re-anchoring to the block's real first-line
  // position) or a later block the float is merely still propagating into (see makePages()).
  bool floatZoneJustAttached_ = false;
  bool lowMemoryImageFallback = false;
  bool lowMemoryAbort = false;
  bool inputReadError = false;
  bool attemptedTextLayoutFontCacheRelease = false;
  EpubRenderMode renderMode = EpubRenderMode::CrossInkDefault;
  std::string previewAnchor;
  uint16_t previewMaxPages = 0;
  uint16_t relayoutPreviewParagraph = 0;
  uint16_t reflowBreakParagraph = 0;
  int reflowFirstPage = -1;
  uint32_t previewStartOffset = 0;
  bool relayoutSkippedRule = false;
  bool relayoutPreviewInvalid = false;
  bool previewAnchorFound = false;
  bool previewStopRequested = false;
  bool paginateNavigationLinks = false;
  // Element ordinals (1-based, counting every startElement) used to start a footnote preview at the
  // block enclosing the anchor rather than at the anchor itself. 0 means "no block located".
  uint32_t previewStartOrdinal = 0;
  uint32_t previewElementOrdinal = 0;
  bool malformedMarkupTruncated = false;
  bool trackMalformedInputCrc_ = false;
  uint32_t inputCrc_ = 0;
  uint32_t inputCrcLength_ = 0;
  uint32_t malformedInputCrcLength_ = 0;
  uint32_t malformedInputCrc_ = 0;
  bool htmlEnded_ = false;
  bool syntheticCharacterData = false;
  XML_Parser activeParser = nullptr;
  FsFile parseFile_;
  size_t parseFileOffset_ = 0;
  size_t parseFileSize_ = 0;
  size_t stagedTotal_ = 0;
  bool (*extendStagedInput_)(void*, size_t) = nullptr;
  void* stagedInputContext_ = nullptr;
  bool ensureStagedBytes(size_t count);
  uint32_t parseStartTime_ = 0;

  bool ensureInputFileOpen();
  uint32_t consumeReferenceCodepoint(uint32_t codepoint);
  void consumeReferenceCharacters(const XML_Char* text, int length);
  void clearReferenceExclusionIfClosed();

  // Style tracking (replaces depth-based approach)
  struct StyleStackEntry {
    int depth = 0;
    bool hasBold = false, bold = false;
    bool hasItalic = false, italic = false;
    bool hasUnderline = false, underline = false;
    bool hasStrikethrough = false, strikethrough = false;
    bool hasBackgroundBlack = false, backgroundBlack = false;
    bool hasVisibility = false, visibilityHidden = false;
    bool hasDirection = false;
    CssTextDirection direction = CssTextDirection::Ltr;
    bool setsParagraphDirection = false;
    bool hasSup = false, sup = false;
    bool hasSub = false, sub = false;
    CssTextTransform textTransform = CssTextTransform::Unset;
    bool hasSmallCaps = false, smallCaps = false;
    bool hasWhiteSpace = false, preserveWhitespace = false;
    uint8_t fontSize = 0;
    float fontPoints = 0;  // The size before it is matched to an available font.
    bool hasFontFamily = false;
    uint32_t fontFamily = 0;
  };
  // Arena-backed style stacks. Initialized in parseAndBuildPages(); pointers are
  // null before and after each parse. StyleStackEntry and BlockStyle are trivially
  // destructible, so clear() on the arena is sufficient cleanup.
  Arena parseArena_;
  StyleStackEntry* inlineStyleBuf_ = nullptr;
  size_t inlineStyleCount_ = 0;
  BlockStyle* blockStyleBuf_ = nullptr;
  size_t blockStyleCount_ = 0;

  // Tracks CSS border boxes (see PageCssBorderBox in Page.h) currently open
  // across the block-style stack, depth-tagged the same way blockStyleBuf_
  // is. Pushing a scope (beginCssBorderBoxIfNeeded) is pure bookkeeping --
  // it does NOT touch currentPage/currentPageNextY, since a tag-open handler
  // has no guarantee a page exists yet (pages are created lazily). `elem` is
  // null until addLineToPage() actually materializes a PageCssBorderBox the
  // first time this block places a line on a page; on a page break,
  // finalizeOpenBorderBoxesForPageBreak() finalizes the old box's height and
  // clears `elem` back to null so the next addLineToPage() call rematerializes
  // an independent box on the new page -- so a bordered block spanning a page
  // break needs no cross-page height tracking beyond this small fixed stack.
  // MAX_BORDER_BOX_DEPTH=4 entries, plain members rather than arena-backed
  // like the larger inline/block style stacks above, since the footprint is
  // already negligible.
  struct BorderBoxScope {
    int depth = 0;
    int16_t x = 0;
    int16_t y = 0;  // valid only once elem != nullptr
    int16_t width = 0;
    bool borderTop = false;
    bool borderRight = false;
    bool borderBottom = false;
    bool borderLeft = false;
    PageCssBorderBox* elem = nullptr;  // owned by currentPage->elements
    // Set by endCssBorderBoxIfNeeded() when the block's close tag is reached,
    // but the scope is NOT popped yet: this block's text is still sitting
    // unflushed in currentTextBlock at that point (flushed lazily, only once
    // the NEXT startNewTextBlock() call's makePages() runs) -- see
    // finalizePendingCloseBorderBoxes()'s doc comment for why the actual pop
    // has to wait until that flush actually happens.
    bool pendingClose = false;
  };
  BorderBoxScope borderBoxStack_[MAX_BORDER_BOX_DEPTH];
  size_t borderBoxCount_ = 0;

  // The body font's sibling sizes (see FontSizeLadder.h), set via
  // setFontSizeLadder() before parsing starts; empty (all-default) unless the
  // caller supplied one. auxFontId_ is the ONE non-body font this chapter may
  // additionally hold resident, budgeted against FontDecompressor's 4 page
  // slots (body regular/bold/italic + one auxiliary) -- the first block whose
  // resolved font differs from the body claims this slot; any later block
  // that would need a DIFFERENT font just keeps its own body-font rendering
  // instead (no crisp swap, but never a second aux slot).
  FontSizeLadder fontSizeLadder_;
  int32_t auxFontId_ = 0;

  CssStyle currentCssStyle;
  bool effectiveBold = false;
  bool effectiveItalic = false;
  bool effectiveUnderline = false;
  bool effectiveStrikethrough = false;
  bool effectiveBackgroundBlack = false;
  bool effectiveHidden = false;
  bool pendingBackgroundSpace = false;
  bool effectiveDirectionDefined = false;
  CssTextDirection effectiveDirection = CssTextDirection::Ltr;
  bool effectiveSup = false;
  bool effectiveSub = false;
  CssTextTransform effectiveTextTransform = CssTextTransform::None;
  bool capitalizePending = true;
  bool pendingFinalSigma = false;
  bool effectiveSmallCaps = false;
  bool effectivePreserveWhitespace = false;
  bool afterPreservedBreak = false;
  uint8_t effectiveInlineFontSize = 0;
  float effectiveInlineFontPoints = 0;
  void applyInlineFontSize(StyleStackEntry& entry, const CssStyle& css, const char* tag);

  struct BoxScope {
    int depth = 0;
    int16_t left = 0, right = 0, padTop = 0, padBottom = 0;
    CssBorderSide sides[4];
    bool shaded = false, continued = false;
    int16_t top = -1, bottom = -1;
  };
  static constexpr size_t MAX_BOX_SCOPES = 8;
  // Bounded parser-owned state; no extra allocation per open container.
  std::array<BoxScope, MAX_BOX_SCOPES> boxScopes{};
  size_t boxScopeCount = 0;
  void noteContent(int top, int bottom);
  // Returns true iff a BoxScope was actually pushed AND it included a CSS border (not just
  // shading) -- i.e. this element's border has already been taken over by the publisher-styling
  // box mechanism (PageBorderBox), so beginCssBorderBoxIfNeeded's own, independent CSS-border
  // mechanism (PageCssBorderBox) must skip it to avoid drawing two overlapping boxes for the same
  // element. See beginCssBorderBoxIfNeeded's doc comment for the other half of this.
  bool openBoxScope(BlockStyle& style, const CssStyle& css);
  void closeBoxScope();
  void emitBoxSegment(const BoxScope& box, bool closing);
  static constexpr size_t MAX_DROP_CAP_BYTES = 12;
  struct DropCapState {
    char text[MAX_DROP_CAP_BYTES + 1] = {};
    uint8_t length = 0, codepoints = 0, lines = 0;
    bool bold = false, firstLetterPending = false;
    int spanDepth = -1;
    uint32_t visibleOffset = 0, referenceOffset = 0, sourceOffset = 0;
    uint32_t fontFamily = 0;
  } dropCap;
  uint8_t dropCapLines(const CssStyle& style) const;
  bool captureDropCapCodepoint(const char* bytes, int length);
  void cancelDropCapToWord();
  bool layoutText(bool includeLastLine);

  struct BufferedTableCell {
    std::unique_ptr<ParsedText> text;
    std::vector<std::pair<int, FootnoteEntry>> footnotes;
    uint32_t visibleTextOffset = 0;
    bool isHeader = false;
    uint8_t colSpan = 1;
  };

  struct BufferedTableRow {
    std::vector<BufferedTableCell> cells;
    bool hasHeaderCell = false;
    bool hasDataCell = false;
    uint16_t effectiveColumnCount = 0;
  };

  struct BufferedTable {
    BlockStyle blockStyle;
    TableColumnLayout::Plan columnPlan;
    std::vector<BufferedTableRow> rows;
    uint16_t maxCols = 0;
    uint16_t totalCells = 0;
    bool unsupported = false;
    // When the whole-table reservation is unavailable, retain only the current
    // source row plus the render-ready rows that fit on the active page.
    bool streaming = false;
    bool streamingFlattened = false;
    bool streamingTopSpacingApplied = false;
    uint8_t streamingColumnCount = 0;
    uint8_t streamingFragmentColumnCount = 0;
    uint16_t streamingFragmentHeight = 1;
    uint32_t streamingFragmentVisibleOffset = 0;
    std::vector<TableFragmentRow> streamingFragmentRows;
    std::vector<FootnoteEntry> streamingFragmentFootnotes;
  };

  int tableDepth = 0;
  int tableRowIndex = 0;
  int tableColIndex = 0;
  int pendingListMarkerDepth = -1;
  struct ListContext {
    bool ordered = false;
    bool styleNone = false;
    int32_t nextValue = 1;
    int depth = 0;
  };
  std::array<ListContext, MAX_BLOCK_STYLE_DEPTH> listContexts_{};
  size_t listContextCount_ = 0;
  bool currentTableCellIsHeader = false;
  uint8_t currentTableCellColSpan = 1;
  uint32_t currentTableCellVisibleOffset = 0;
  std::unique_ptr<BufferedTable> currentTableBuffer = nullptr;
  std::unique_ptr<CompactTableLayout> currentCompactTable = nullptr;
  bool compactTableFlattened = false;
  bool compactTableUnsupported = false;
  bool compactTableTopSpacingApplied = false;
  bool compactTableParagraphFallback = false;
  bool compactTablePageLineLimitEnabled = false;
  uint16_t compactTablePageLineCount = 0;
  int compactTableFallbackBottomSpacing = 0;
  uint8_t compactFragmentColumnCount = 0;
  uint16_t compactFragmentHeight = 1;
  uint32_t compactFragmentVisibleOffset = 0;
  std::vector<TableFragmentRow> compactFragmentRows;
  std::vector<FootnoteEntry> compactFragmentFootnotes;
  std::vector<CssAncestorEntry> ancestorStack_;

  // Anchor-to-page mapping: tracks which page each HTML id attribute lands on
  // Grow anchors in small chunks instead of reallocating one chapter-sized block (#4040).
  int completedPageCount = 0;
  std::deque<std::pair<std::string, uint16_t>> anchorData;
  std::string pendingAnchorId;  // deferred until after previous text block is flushed
  bool pendingAnchorFromInlineA = false;
  std::vector<std::string> tocAnchors;  // the list of anchors that are TOC chapter boundaries
  uint16_t xpathParagraphIndex = 0;
  uint16_t xpathListItemIndex = 0;
  uint16_t currentTextBlockParagraphIndex = 0;
  uint16_t currentTextBlockListItemIndex = 0;
  uint16_t currentPageParagraphIndex = 0;
  uint16_t currentPageListItemIndex = 0;

  // Footnote link tracking
  bool insideFootnoteLink = false;
  int footnoteLinkDepth = -1;
  FootnoteEntry currentFootnote = {};
  uint8_t nextFootnoteLinkId = 1;
  int currentFootnoteLinkTextLen = 0;
  std::vector<std::pair<int, FootnoteEntry>> pendingFootnotes;  // <wordIndex, entry>
  int wordsExtractedInBlock = 0;

  struct PendingPublisherPageMarker {
    uint32_t wordIndex = 0;
    char label[16] = {};
    std::string anchor;
  };
  // Markers can refer to the first word of the next paragraph.
  uint32_t wordsLaidOut = 0;
  std::vector<PendingPublisherPageMarker> pendingPublisherPageMarkers;

  void updateEffectiveInlineStyle();
  uint32_t publisherFamily(uint32_t family) const;
  void skipCurrentElement();
  void skipDescendantsOfCurrentElement();
  bool shouldAbortForLowMemory(const char* stage);
  bool startNewPage(const char* reason);
  void startNewTextBlock(const BlockStyle& blockStyle);
  void flushPendingAnchor();
  void addPendingPublisherPageMarker(const char* label, const char* anchor);
  void attachPendingPublisherPageMarkers(int yPos, bool includeLineEnd = true);
  void flushPartWordBuffer();
  void queueInlinePadding(const CssStyle& cssStyle);
  void flushLongTextRunIfNeeded(bool force = false, bool flushLastLine = false);
  size_t bufferedWordsBeforeLayoutLimit() const;
  uint16_t textRunBytesBeforeLayoutLimit() const;
  void markCurrentPageFromCurrentTextBlock();
  void markCurrentPageFromCurrentElement();
  void setCurrentPageVisibleOffset(uint32_t offset, uint32_t referenceOffset = UINT32_MAX);
  void completeCurrentPage(bool allowAutoFit = false);
  void fitCurrentPageLineSpacing();
  void makePages(bool completeBlock = true, bool addParagraphSpacing = true);
  int textRowHeight(TextBlock& line, int rowFont) const;
  int effectiveLineHeight() const;
  int effectiveLineHeight(int fontIdForLine) const;
  // Narrows `effectiveWidth` for a block that will render at
  // fontSizeResidualScale != 1.0 (see BlockStyle.h / resolveBlockFont): laying
  // out unscaled text against width/scale, then rendering the result scaled,
  // is exactly equivalent to laying it out at native scale, without touching
  // any of ParsedText's word-wrap/hyphenation/ruby measurement code. A no-op
  // (returns effectiveWidth unchanged) once the block has a real headingFontId
  // or no residual scale is set.
  uint16_t layoutWidthForBlock(const BlockStyle& blockStyle, uint16_t effectiveWidth) const;
  bool isPreviewBuild() const { return previewMaxPages > 0 && (relayoutPreviewParagraph || !previewAnchor.empty()); }
  bool scanningRelayoutPrefix() const { return relayoutPreviewParagraph && !previewAnchorFound; }
  bool isScanningForPreviewAnchor() const {
    return !relayoutPreviewParagraph && isPreviewBuild() && !previewAnchorFound;
  }
  bool handlePreviewScanStart(const XML_Char* name, const XML_Char** atts);
  void locatePreviewBlockStart();
  void startPreviewAtAnchor();
  void stopPreviewIfPageLimitReached();
  bool usesSimpleCssLookup() const { return renderMode != EpubRenderMode::CrossInkDefault; }
  bool flattensTables() const { return renderMode != EpubRenderMode::CrossInkDefault; }
  bool isLightMode() const { return renderMode == EpubRenderMode::Light; }
  bool honorsPublisherDecorations() const { return renderMode != EpubRenderMode::Light; }
  void pushCssAncestor(int depth, const char* tag, std::string_view classAttr, std::string_view idAttr = {});
  void pushBlockFontStyle(const CssStyle& cssStyle);
  static void applyDirectionToEntry(StyleStackEntry& entry, const CssStyle& css);
  static void applyInheritedTextStyle(StyleStackEntry& entry, const CssStyle& css);
  static void applyVerticalAlignToEntry(StyleStackEntry& entry, const CssStyle& css);
  void emitHorizontalRule(const BlockStyle& blockStyle, bool visible);
  void beginCssBorderBoxIfNeeded(const BlockStyle& blockStyle);
  void endCssBorderBoxIfNeeded();
  void resolveBlockFont(BlockStyle& blockStyle);
  void materializeOpenBorderBoxesIfNeeded();
  void finalizeOpenBorderBoxesForPageBreak();
  void finalizePendingCloseBorderBoxes();
  void finalizeCurrentTableCell();
  void emitBufferedTableAsParagraphs(BufferedTable& table);
  void emitBufferedTableAsFragments(BufferedTable& table);
  bool streamCurrentTableRow();
  bool flushStreamingTableFragment(BufferedTable& table);
  void emitStreamingTableRowsAsParagraphs(BufferedTable& table);
  void finishStreamingTable(BufferedTable& table);
  bool flushCompactTableFragment();
  bool emitCompactTableRow(TableFragmentRow& row, uint32_t visibleTextOffset, uint8_t fragmentColumnCount,
                           bool flatten);
  bool emitCompactTableParagraphLine(const std::shared_ptr<TextBlock>& line, uint32_t visibleOffset);
  bool streamCapturedTableParagraphs();
  bool startCompactTableParagraphFallback(const BlockStyle& cellStyle);
  void finishCompactTable();
  void fallbackStreamingTableToParagraphs(const char* reason);
  void emitCurrentTableBuffer();
  void fallbackCurrentTableBufferToParagraphs(const char* reason);
  void flushMalformedPartialContent();
  bool appendMalformedMarkupWarningPage();
  // Whole-section advance prewarm: scan the HTML bytes for unique codepoints, then load
  // their advances. beginParse() runs it in one go; a deferred one runs one bounded
  // slice per background build tick (prewarmSectionAdvanceStep).
  static constexpr size_t SECTION_ADVANCE_PREWARM_FEED_LIMIT = 254;
  static constexpr size_t SECTION_ADVANCE_PREWARM_EAGER_SCAN_BYTES = 16 * 1024;
  struct AdvancePrewarm {
    // Keep the lowest codepoints so the per-style 256-entry font tables receive
    // a useful subset without a 16 KiB chapter-sized scratch allocation.
    std::array<uint32_t, SECTION_ADVANCE_PREWARM_FEED_LIMIT> codepoints{};
    uint32_t asciiSeen[4] = {};
    std::unique_ptr<uint8_t[]> buffer;
    size_t offset = 0;  // next HTML byte to scan
    uint32_t cpCount = 0;
    uint32_t fedCount = 0;  // codepoints already handed to the font
    uint32_t utf8Accumulator = 0;
    uint8_t utf8Remaining = 0;
    bool inTag = false;
    bool inEntity = false;
    bool hitCap = false;
    bool scanLimited = false;
    bool scanned = false;
    uint32_t busyMs = 0;
  };
  std::unique_ptr<AdvancePrewarm> advancePrewarm_;
  bool deferAdvancePrewarm_ = false;
  bool advancePrewarmPending_ = false;
  std::unique_ptr<AdvancePrewarm> startAdvancePrewarm() const;
  void addAdvancePrewarmCodepoint(AdvancePrewarm& state, uint32_t codepoint) const;
  void feedAdvancePrewarmUtf8Byte(uint8_t byte, AdvancePrewarm& state) const;
  void scanAdvancePrewarmChunk(AdvancePrewarm& state, FsFile& file, size_t byteLimit = 0) const;
  void feedAdvancePrewarm(AdvancePrewarm& state, uint32_t maxCount) const;
  bool prewarmSectionAdvanceTable(FsFile& file);
  // XML callbacks
  static void XMLCALL startElement(void* userData, const XML_Char* name, const XML_Char** atts);
  static void XMLCALL characterData(void* userData, const XML_Char* s, int len);
  static void XMLCALL defaultHandlerExpand(void* userData, const XML_Char* s, int len);
  static void XMLCALL endElement(void* userData, const XML_Char* name);

 public:
  explicit ChapterHtmlSlimParser(
      Epub& epub, const std::string& filepath, GfxRenderer& renderer, const int fontId, const float lineCompression,
      const bool extraParagraphSpacing, const uint8_t paragraphIndentation, const uint8_t paragraphAlignment,
      const uint16_t viewportWidth, const uint16_t viewportHeight, const bool hyphenationEnabled,
      const bool focusReadingEnabled, const bool guideReadingEnabled, const uint8_t wordSpacing,
      const std::function<void(std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t, uint32_t)>& completePageFn,
      const bool embeddedStyle, const std::string& contentBase, const std::string& imageBasePath,
      const uint8_t imageRendering = 0, std::vector<std::string> tocAnchors = {},
      const std::function<void()>& popupFn = nullptr, CssParser* cssParser = nullptr,
      const EpubRenderMode renderMode = EpubRenderMode::CrossInkDefault, std::string previewAnchor = {},
      const uint16_t previewMaxPages = 0, const bool trackReferenceCharacters = false,
      const int8_t characterSpacing = 0)

      : epub(&epub),
        filepath(filepath),
        renderer(renderer),
        completePageFn(completePageFn),
        popupFn(popupFn),
        trackReferenceCharacters(trackReferenceCharacters),
        fontId(fontId),
        lineCompression(lineCompression),
        extraParagraphSpacing(extraParagraphSpacing),
        paragraphIndentation(paragraphIndentation),
        paragraphAlignment(paragraphAlignment),
        viewportWidth(viewportWidth),
        viewportHeight(viewportHeight),
        hyphenationEnabled(hyphenationEnabled),
        focusReadingEnabled(focusReadingEnabled),
        guideReadingEnabled(guideReadingEnabled),
        wordSpacing(std::min<uint8_t>(wordSpacing, WordSpacing::MAX_VALUE)),
        characterSpacing(characterSpacing),
        cssParser(cssParser),
        embeddedStyle(embeddedStyle),
        imageRendering(imageRendering),
        contentBase(contentBase),
        imageBasePath(imageBasePath),
        renderMode(renderMode),
        previewAnchor(std::move(previewAnchor)),
        previewMaxPages(previewMaxPages),
        tocAnchors(std::move(tocAnchors)) {}

  ~ChapterHtmlSlimParser();
  void setCharacterSpacing(const int8_t pixels) { characterSpacing = pixels; }
  // Must be called before parsing starts if block-level font-size resolution
  // is wanted (see resolveBlockFont). Deliberately not a constructor
  // parameter -- ReaderRenderSpec::fontSizeLadder is optional, settings-
  // derived data the caller may not always have on hand, and this keeps the
  // already-long positional constructor unchanged.
  void setFontSizeLadder(const FontSizeLadder& ladder) { fontSizeLadder_ = ladder; }
  uint32_t getVisibleTextLength() const { return visibleTextOffset; }
  bool unfinishedPageStartsAfter(uint32_t offset) const {
    return currentPage && currentPageVisibleOffsetSet && currentPageVisibleOffset > offset;
  }
  uint32_t getReferenceTextLength() const { return referenceTextOffset; }
  bool parseAndBuildPages();
  static uint32_t publisherBodyFontFamily(const std::string& path, const CssParser& css);
  // Measures the size most of this chapter text is styled at. False means it could not be read.
  static bool measureBodyText(std::string_view html, const CssParser& css, EpubBodyTextSize& textSize);
  void setBodyTextScale(const uint16_t scale) {
    const auto size = EpubBodyTextSize::size(scale);
    bodyTextZoom = size ? 256.0f / size : 1.0f;
    exactFontSizes = scale != 256;
  }
  void setReflowBreak(uint16_t paragraph) { reflowBreakParagraph = paragraph; }
  int reflowPage() const { return reflowFirstPage; }
  uint16_t reflowBreak() const { return reflowBreakParagraph; }
  void setRelayoutPreviewParagraph(uint16_t paragraph, uint32_t minimumOffset = 0) {
    relayoutPreviewParagraph = paragraph;
    previewStartOffset = minimumOffset;
  }
  void setRuled(bool enabled) { ruled = enabled; }
  void setPaginateNavigationLinks(bool enabled) { paginateNavigationLinks = enabled; }
  void setAutoFitLineSpacing(bool enabled) { autoFitLineSpacing = enabled; }
  void setPublisherFonts(PublisherFonts mode) { publisherFonts = mode; }
  void setTrackMalformedInputCrc(bool enabled) { trackMalformedInputCrc_ = enabled; }
  void setDeferAdvancePrewarm(bool defer) { deferAdvancePrewarm_ = defer; }
  void setStagedInput(size_t total, bool (*extend)(void*, size_t), void* ctx) {
    stagedTotal_ = total;
    extendStagedInput_ = extend;
    stagedInputContext_ = ctx;
  }
  bool prewarmSectionAdvanceStep();
  bool beginParse();
  ParseStatus parseStep();
  bool finishParse();  // flush the trailing page and tear down; returns true
  void abortParse();   // tear down without flushing (error / abandon)
  void releaseInputFile();

  int previousLineGlyphBottom() const;
  void addLineToPage(std::shared_ptr<TextBlock> line, uint32_t visibleOffset, uint32_t referenceOffset);
  const std::deque<std::pair<std::string, uint16_t>>& getAnchors() const { return anchorData; }
  bool wasLowMemoryFallbackTriggered() const { return lowMemoryImageFallback; }
  bool wasLowMemoryAbortTriggered() const { return lowMemoryAbort; }
  bool wasMalformedMarkupTruncated() const;
  uint32_t malformedInputCrcLength() const;
  uint32_t malformedInputCrc() const;

  // Byte progress of the in-flight parse, used to estimate a still-building section's total page
  // count (a giant single-spine book never fully lays out, so its real count is unknown). Valid
  // between beginParse() and finishParse()/abortParse().
  size_t parseBytesConsumed() { return parseFile_ ? parseFile_.position() : parseFileOffset_; }
  size_t parseTotalBytes() { return parseFileSize_; }
};
