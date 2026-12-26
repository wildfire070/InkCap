// Narrow link-time stubs for the pieces of the real EPUB pipeline this tool
// deliberately doesn't exercise: image decoding (test content is chosen to
// have no <img> tags), compact-table layout (not the focus of this CSS/
// font-size verification pass), and SD-card drop-cap strikes (no SD-card
// font content here either -- DropCapStrikeCache::select() only reaches
// SdCardFontRegistry::parseFilename() when scanning a real card directory,
// which this tool never does). Everything else -- CssParser,
// ChapterHtmlSlimParser, ParsedText, TextBlock, Page (PageLine/
// PageCssBorderBox/PageHorizontalRule/PageImage), ImageBlock, GfxRenderer,
// BidiUtils -- is the real, production implementation.
#include <Epub/converters/ImageDecoderFactory.h>
#include <Epub/hyphenation/Hyphenator.h>
#include <Epub/parsers/PreviewBlockLocator.h>
#include <Epub/tables/CompactTableLayout.h>
#include <SdCardFontRegistry.h>

bool SdCardFontRegistry::parseFilename(const char*, uint8_t&, uint8_t&) { return false; }

std::vector<Hyphenator::BreakInfo> Hyphenator::breakOffsets(const std::string&, bool) { return {}; }

ImageToFramebufferDecoder* ImageDecoderFactory::getDecoder(const std::string&) { return nullptr; }
bool ImageDecoderFactory::isFormatSupported(const std::string&) { return false; }
bool ImageDecoderFactory::supportsMemorySource(const std::string&) { return false; }

PreviewBlockLocator::PreviewBlockLocator(const char*, IsBlockTagFn) {}
PreviewBlockLocator::~PreviewBlockLocator() = default;
bool PreviewBlockLocator::feed(const char*, int, bool) { return false; }

CompactTableLayout::CompactTableLayout(GfxRenderer& renderer, int, uint16_t, uint16_t, uint16_t, uint8_t,
                                       BlockStyle tableStyle, int8_t characterSpacing, TableColumnLayout::Plan)
    : renderer_(renderer), characterSpacing_(characterSpacing), tableStyle_(tableStyle) {}
bool CompactTableLayout::beginRow() { return true; }
bool CompactTableLayout::beginCell(bool, uint8_t, uint32_t, const BlockStyle&) { return true; }
bool CompactTableLayout::appendWord(std::string_view, EpdFontFamily::Style, bool, bool, uint8_t, uint32_t, bool,
                                    bool) {
  return true;
}
bool CompactTableLayout::endCell(const std::vector<std::pair<int, FootnoteEntry>>&) { return true; }
CompactTableLayout::RowResult CompactTableLayout::finishRow(TableFragmentRow&, uint32_t&) { return RowResult::Ok; }
bool CompactTableLayout::visitCapturedParagraphs(ParagraphVisitor, void*) { return true; }
