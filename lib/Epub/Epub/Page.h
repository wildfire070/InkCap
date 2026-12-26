#pragma once
#include <Arduino.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "FootnoteEntry.h"
#include "PageCountEstimator.h"
#include "blocks/ImageBlock.h"
#include "blocks/TextBlock.h"

namespace PageDeserializationBudget {
class HeapBudget;
}

enum PageElementTag : uint8_t {
  TAG_PageLine = 1,
  TAG_PageImage = 2,  // New tag
  TAG_PageTableFragment = 3,
  TAG_PageHorizontalRule = 4,
  TAG_PageCssBorderBox = 5,
  TAG_PageHrSectRule = 6,
  // InkCap keeps its own PageCssBorderBox/PageHrSectRule (above) alongside these two new
  // upstream element types rather than replacing them -- see Page.h's class comments.
  TAG_PageDropCap = 7,
  TAG_PageBorderBox = 8,
};

// represents something that has been added to a page
class PageElement {
 public:
  int16_t xPos;
  int16_t yPos;
  explicit PageElement(const int16_t xPos, const int16_t yPos) : xPos(xPos), yPos(yPos) {}
  virtual ~PageElement() = default;
  virtual void render(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack = true) = 0;
  virtual bool serialize(Print& file) = 0;
  virtual PageElementTag getTag() const = 0;  // Add type identification
};

// a line from a block element
class PageLine final : public PageElement {
  std::shared_ptr<TextBlock> block;

 public:
  PageLine(std::shared_ptr<TextBlock> block, const int16_t xPos, const int16_t yPos)
      : PageElement(xPos, yPos), block(std::move(block)) {}
  const std::shared_ptr<TextBlock>& getBlock() const { return block; }
  void render(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack = true) override;
  bool serialize(Print& file) override;
  PageElementTag getTag() const override { return TAG_PageLine; }
  static std::unique_ptr<PageLine> deserialize(FsFile& file, bool preferPsramText = false);
};

// New PageImage class
class PageImage final : public PageElement {
  std::unique_ptr<ImageBlock> imageBlock;
  bool inlineImage = false;
  uint8_t linkId = 0;

 public:
  PageImage(std::unique_ptr<ImageBlock> block, const int16_t xPos, const int16_t yPos, const bool inlineImage = false,
            const uint8_t linkId = 0)
      : PageElement(xPos, yPos), imageBlock(std::move(block)), inlineImage(inlineImage), linkId(linkId) {}
  void render(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack = true) override;
  bool render(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack, bool imageGrayscale);
  void renderPlaceholder(GfxRenderer& renderer, int xOffset, int yOffset, bool foregroundBlack) const;
  bool serialize(Print& file) override;
  PageElementTag getTag() const override { return TAG_PageImage; }
  static std::unique_ptr<PageImage> deserialize(FsFile& file);
  const ImageBlock& getImageBlock() const { return *imageBlock; }
  bool isInlineImage() const { return inlineImage; }
  uint8_t getLinkId() const { return linkId; }
};

class PageHorizontalRule final : public PageElement {
  uint16_t width;
  uint8_t thickness;

 public:
  PageHorizontalRule(uint16_t width, uint8_t thickness, const int16_t xPos, const int16_t yPos)
      : PageElement(xPos, yPos), width(width), thickness(thickness) {}

  void render(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack = true) override;
  bool serialize(Print& file) override;
  uint8_t getThickness() const { return thickness; }
  PageElementTag getTag() const override { return TAG_PageHorizontalRule; }
  static std::unique_ptr<PageHorizontalRule> deserialize(FsFile& file);
};

// A CSS border rendered around (a fragment of) a block element, e.g.
// blockquote{border-left:...}. Presence-only per side (see CssStyle.h) with a
// fixed thickness, matching PageHorizontalRule's own fixed-thickness approach.
// One block can produce several of these across a page break -- each page's
// box independently covers just that page's fragment of the block; see
// ChapterHtmlSlimParser's borderBoxStack_ for the open/close/page-break
// lifecycle that creates and finalizes them.
class PageCssBorderBox final : public PageElement {
  int16_t width;
  int16_t height;
  bool borderTop;
  bool borderRight;
  bool borderBottom;
  bool borderLeft;

 public:
  static constexpr uint8_t THICKNESS = 2;

  PageCssBorderBox(const int16_t width, const int16_t height, const bool borderTop, const bool borderRight,
                   const bool borderBottom, const bool borderLeft, const int16_t xPos, const int16_t yPos)
      : PageElement(xPos, yPos),
        width(width),
        height(height),
        borderTop(borderTop),
        borderRight(borderRight),
        borderBottom(borderBottom),
        borderLeft(borderLeft) {}

  // Patches the final height once the block (or its fragment on this page) is
  // fully laid out -- the box starts with a placeholder height at open time,
  // since a block's rendered height isn't known until its content/page-break
  // point is reached.
  void setHeight(const int16_t newHeight) { height = newHeight; }
  int16_t getHeight() const { return height; }
  int16_t getWidth() const { return width; }
  bool hasBorderTop() const { return borderTop; }
  bool hasBorderRight() const { return borderRight; }
  bool hasBorderBottom() const { return borderBottom; }
  bool hasBorderLeft() const { return borderLeft; }

  void render(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack = true) override;
  bool serialize(Print& file) override;
  PageElementTag getTag() const override { return TAG_PageCssBorderBox; }
  static std::unique_ptr<PageCssBorderBox> deserialize(FsFile& file);
};

// The FanFicFare ".hr-sect" divider (see BlockStyle::hrSectDivider): two
// short horizontal lines flanking one already-centered line of text, e.g.
// "——— ✦ ———". The real CSS draws this with ::before/::after
// pseudo-elements and flexbox, neither supported here; this reproduces the
// visual result directly from the line's own centering math instead --
// `textGap` (the line's wordXpos(0)) is the distance from this element's
// left edge to where the text starts, and by construction of centering the
// same gap applies symmetrically on the right, so no separate measurement
// of the text's own width is needed.
class PageHrSectRule final : public PageElement {
  int16_t contentWidth;
  int16_t textGap;

 public:
  static constexpr uint8_t MARGIN = 6;  // approximates the CSS's `margin: 0px 8px` around the pseudo-element bars

  PageHrSectRule(const int16_t contentWidth, const int16_t textGap, const int16_t xPos, const int16_t yPos)
      : PageElement(xPos, yPos), contentWidth(contentWidth), textGap(textGap) {}

  int16_t getContentWidth() const { return contentWidth; }
  int16_t getTextGap() const { return textGap; }
  void render(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack = true) override;
  bool serialize(Print& file) override;
  PageElementTag getTag() const override { return TAG_PageHrSectRule; }
  static std::unique_ptr<PageHrSectRule> deserialize(FsFile& file);
};

// An initial letter spanning several lines, drawn scaled up from a font's glyph.
// yPos is the baseline of the last spanned line.
class PageDropCap final : public PageElement {
 public:
  static constexpr size_t MAX_TEXT_BYTES = 12;  // leading punctuation plus the letter

 private:
  uint8_t fontSize;
  uint32_t fontFamily = 0;
  uint16_t scale256;
  EpdFontFamily::Style style;
  char text[MAX_TEXT_BYTES + 1] = {};

 public:
  PageDropCap(uint8_t fontSize, uint16_t scale256, EpdFontFamily::Style style, const char* utf8, int16_t xPos,
              int16_t yPos, uint32_t fontFamily = 0);
  const char* getText() const { return text; }
  uint8_t getFontSize() const { return fontSize; }
  void render(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack = true) override;
  bool serialize(Print& file) override;
  PageElementTag getTag() const override { return TAG_PageDropCap; }
  static std::unique_ptr<PageDropCap> deserialize(FsFile& file);
};

// A CSS border and/or background shade around a block element's slice on this page.
// Sides split off by a page break have zero width.
class PageBorderBox final : public PageElement {
  uint16_t width;
  uint16_t height;
  CssBorderSide sides[4];  // top, right, bottom, left
  bool shaded;

 public:
  PageBorderBox(uint16_t width, uint16_t height, const CssBorderSide (&sides)[4], bool shaded, int16_t xPos,
                int16_t yPos)
      : PageElement(xPos, yPos),
        width(width),
        height(height),
        sides{sides[0], sides[1], sides[2], sides[3]},
        shaded(shaded) {}
  void render(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack = true) override;
  bool serialize(Print& file) override;
  PageElementTag getTag() const override { return TAG_PageBorderBox; }
  static std::unique_ptr<PageBorderBox> deserialize(FsFile& file);
};

struct TableFragmentCell {
  static constexpr uint8_t MAX_SERIALIZED_LINES = 64;
  bool isHeader = false;
  uint8_t colSpan = 1;
  // Fits the implicit alignment padding before the vector. Zero = legacy grid.
  uint16_t rightEdge = 0;
  std::vector<std::shared_ptr<TextBlock>> lines;

  bool serialize(Print& file) const;
  static bool deserialize(FsFile& file, TableFragmentCell& outCell,
                          PageDeserializationBudget::HeapBudget* heapBudget = nullptr);
};

struct TableFragmentRow {
  static constexpr uint8_t MAX_SERIALIZED_CELLS = 8;
  uint16_t height = 0;
  bool headerSeparator = false;
  std::vector<TableFragmentCell> cells;

  bool serialize(Print& file) const;
  static bool deserialize(FsFile& file, TableFragmentRow& outRow,
                          PageDeserializationBudget::HeapBudget* heapBudget = nullptr);
};

struct PageTextLine {
  const TextBlock* block = nullptr;
  int xPos = 0;
  int yPos = 0;
  int clipX = 0;
  int clipY = 0;
  int clipWidth = 0;
  int clipHeight = 0;
  int lineHeight = 0;
  bool isTableText = false;
  // Identifies a logical table column within this page layout. Normal text and
  // unsupported table shapes use the sentinel, so their selection behavior is
  // unchanged.
  uint16_t tableSelection = UINT16_MAX;
};

using PageTextLineVisitor = bool (*)(const PageTextLine& line, void* context);

class PageTableFragment final : public PageElement {
  friend class Page;

 public:
  static constexpr uint8_t MAX_SERIALIZED_ROWS = 64;

 private:
  uint16_t width;
  uint8_t columnCount;
  uint8_t cellPadding;
  uint16_t lineHeight;
  std::vector<TableFragmentRow> rows;

 public:
  PageTableFragment(uint16_t width, uint8_t columnCount, uint8_t cellPadding, uint16_t lineHeight,
                    std::vector<TableFragmentRow> rows, int16_t xPos, int16_t yPos)
      : PageElement(xPos, yPos),
        width(width),
        columnCount(columnCount),
        cellPadding(cellPadding),
        lineHeight(lineHeight),
        rows(std::move(rows)) {}

  void render(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack = true) override;
  bool serialize(Print& file) override;
  PageElementTag getTag() const override { return TAG_PageTableFragment; }
  static std::unique_ptr<PageTableFragment> deserialize(FsFile& file,
                                                        PageDeserializationBudget::HeapBudget* heapBudget = nullptr);
  uint16_t getHeight() const;
};

class Page {
 public:
  struct PublisherPageMarker {
    int16_t yPos = 0;
    char label[16] = {};
  };

  // the list of block index and line numbers on this page
  // Page elements have one owner: their page. Text blocks remain shared by
  // PageLine entries when a laid-out block spans multiple lines or pages.
  std::vector<std::unique_ptr<PageElement>> elements;
  std::vector<FootnoteEntry> footnotes;
  std::vector<PublisherPageMarker> publisherPageMarkers;
  uint16_t fittedLineSpacingTenths = 0;  // 0 if no space was distributed
  static constexpr uint16_t MAX_FOOTNOTES_PER_PAGE = EPUB_MAX_FOOTNOTES_PER_PAGE;
  static constexpr uint8_t INITIAL_FOOTNOTE_RESERVE = 2;
  static constexpr uint8_t MAX_PUBLISHER_PAGE_MARKERS_PER_PAGE = 8;
  static constexpr uint8_t INITIAL_PUBLISHER_PAGE_MARKER_RESERVE = 2;

  void addFootnote(const char* number, const char* href, const uint8_t linkId = 0) {
    if (linkId != 0 && std::any_of(footnotes.begin(), footnotes.end(),
                                   [linkId](const FootnoteEntry& entry) { return entry.linkId == linkId; })) {
      return;
    }
    if (footnotes.size() >= MAX_FOOTNOTES_PER_PAGE) return;  // Cap per-page footnotes
    // Bounded (at most 16 * ~130 bytes), but still a real vector growth under
    // -fno-exceptions: a refused allocation abort()s, not throws. A page
    // simply does without this footnote (its link renders but is not
    // tappable) rather than restart the device over it.
    constexpr uint32_t MIN_FREE_HEAP = 24576;
    constexpr uint32_t MIN_MAX_ALLOC_HEAP = 16384;
    if (ESP.getFreeHeap() < MIN_FREE_HEAP || ESP.getMaxAllocHeap() < MIN_MAX_ALLOC_HEAP) {
      LOG_ERR("PGE", "Skipping footnote: %u free, %u max alloc", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
      return;
    }
    if (footnotes.empty()) {
      footnotes.reserve(INITIAL_FOOTNOTE_RESERVE);
    }
    FootnoteEntry entry;
    std::strncpy(entry.number, number, sizeof(entry.number) - 1);
    entry.number[sizeof(entry.number) - 1] = '\0';
    std::strncpy(entry.href, href, sizeof(entry.href) - 1);
    entry.href[sizeof(entry.href) - 1] = '\0';
    entry.linkId = linkId;
    footnotes.push_back(entry);
  }

  void addPublisherPageMarker(const char* label, const int yPos) {
    if (!label || label[0] == '\0' || publisherPageMarkers.size() >= MAX_PUBLISHER_PAGE_MARKERS_PER_PAGE) return;
    // Same heap-guard rationale as addFootnote() above: a printed page
    // number is left off the page rather than risk an abort() over it.
    constexpr uint32_t MIN_FREE_HEAP = 24576;
    constexpr uint32_t MIN_MAX_ALLOC_HEAP = 16384;
    if (ESP.getFreeHeap() < MIN_FREE_HEAP || ESP.getMaxAllocHeap() < MIN_MAX_ALLOC_HEAP) {
      LOG_ERR("PGE", "Skipping publisher page marker: %u free, %u max alloc", ESP.getFreeHeap(),
              ESP.getMaxAllocHeap());
      return;
    }
    if (publisherPageMarkers.empty()) {
      publisherPageMarkers.reserve(INITIAL_PUBLISHER_PAGE_MARKER_RESERVE);
    }
    PublisherPageMarker marker;
    marker.yPos = static_cast<int16_t>(std::clamp(yPos, static_cast<int>(INT16_MIN), static_cast<int>(INT16_MAX)));
    std::strncpy(marker.label, label, sizeof(marker.label) - 1);
    marker.label[sizeof(marker.label) - 1] = '\0';
    publisherPageMarkers.push_back(marker);
  }

  void render(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack = true,
              bool imageGrayscale = true) const;
  // Optional cancellation is checked between elements; used only by idle font scans.
  bool renderText(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack = true,
                  bool (*shouldStop)(void*) = nullptr, void* context = nullptr) const;
  bool renderImages(GfxRenderer& renderer, int fontId, int xOffset, int yOffset, bool foregroundBlack = true,
                    bool imageGrayscale = true) const;
  // When renderCachedImages is false, draw placeholders without checking or
  // reading image caches. This keeps transient queued pages free of image I/O.
  void renderImagesWithPlaceholders(GfxRenderer& renderer, int fontId, int xOffset, int yOffset,
                                    bool foregroundBlack = true, bool renderCachedImages = true,
                                    bool imageGrayscale = true) const;
  bool forEachTextLine(PageTextLineVisitor visitor, void* context) const;
  bool hasRecoverableUnshapedText(const GfxRenderer& renderer, int fontId) const;
  bool serialize(Print& file) const;
  static std::unique_ptr<Page> deserialize(FsFile& file, bool preferPsramText = false);

  // Return the fixed-point page units protected by images on this page. Text
  // pages return zero; image-only pages are one full page (256 units), while
  // mixed pages contribute their visible image-height fraction.
  uint16_t imageEstimateUnits(uint16_t viewportWidth, uint16_t viewportHeight) const;

  // Check if page contains any images (used to force full refresh)
  bool hasImages() const {
    return std::any_of(elements.begin(), elements.end(),
                       [](const std::unique_ptr<PageElement>& el) { return el->getTag() == TAG_PageImage; });
  }

  bool hasText() const {
    return std::any_of(elements.begin(), elements.end(), [](const std::unique_ptr<PageElement>& element) {
      return element->getTag() == TAG_PageLine || element->getTag() == TAG_PageTableFragment;
    });
  }

  void prepareImageCaches(bool grayscale) const;

  bool hasImagesNeedingDecode(const bool grayscale) const {
    return std::any_of(elements.begin(), elements.end(), [grayscale](const std::unique_ptr<PageElement>& element) {
      return element->getTag() == TAG_PageImage &&
             static_cast<const PageImage&>(*element).getImageBlock().needsDecode(grayscale);
    });
  }

  // Get bounding box of all images on the page (union of image rects)
  // Returns false if no images. Coordinates are relative to page origin.
  bool getImageBoundingBox(int16_t& outX, int16_t& outY, int16_t& outW, int16_t& outH) const {
    bool found = false;
    int16_t minX = INT16_MAX, minY = INT16_MAX, maxX = INT16_MIN, maxY = INT16_MIN;
    for (const auto& el : elements) {
      if (el->getTag() == TAG_PageImage) {
        const auto& img = static_cast<const PageImage&>(*el);
        int16_t x = img.xPos;
        int16_t y = img.yPos;
        int16_t right = x + img.getImageBlock().getWidth();
        int16_t bottom = y + img.getImageBlock().getHeight();
        minX = std::min(minX, x);
        minY = std::min(minY, y);
        maxX = std::max(maxX, right);
        maxY = std::max(maxY, bottom);
        found = true;
      }
    }
    if (found) {
      outX = minX;
      outY = minY;
      outW = maxX - minX;
      outH = maxY - minY;
    }
    return found;
  }
};
