#include "ContentOpfParser.h"

#include <FsHelpers.h>
#include <Logging.h>
#include <Memory.h>
#include <Serialization.h>
#include <Utf8.h>
#include <XmlParserUtils.h>

#include <cctype>
#include <cstdint>
#include <cstring>
#include <strings.h>

#include <string_view>

#include "Epub/BookIds.h"
#include "Epub/BookMetadataCache.h"

namespace {
// Expat expands namespace prefixes to URIs, so optimizer-generated prefixes
// such as ns0 are equivalent to opf or the default OPF namespace.
constexpr char OPF_NAMESPACE[] = "http://www.idpf.org/2007/opf|";
constexpr char DC_NAMESPACE[] = "http://purl.org/dc/elements/1.1/|";

bool isOpfElement(const char* name, const char* localName) {
  constexpr size_t prefixLength = sizeof(OPF_NAMESPACE) - 1;
  if (strncmp(name, OPF_NAMESPACE, prefixLength) == 0) {
    return strcmp(name + prefixLength, localName) == 0;
  }
  // Keep support for older packages without a declared OPF namespace.
  return strcmp(name, localName) == 0;
}

bool isDcElement(const char* name, const char* localName) {
  constexpr size_t prefixLength = sizeof(DC_NAMESPACE) - 1;
  return strncmp(name, DC_NAMESPACE, prefixLength) == 0 && strcmp(name + prefixLength, localName) == 0;
}

constexpr char MEDIA_TYPE_NCX[] = "application/x-dtbncx+xml";
constexpr char MEDIA_TYPE_CSS[] = "text/css";
constexpr char MEDIA_TYPE_IMAGE_PREFIX[] = "image/";
constexpr char itemCacheFile[] = "/.items.bin";
constexpr size_t ITEM_INDEX_ARENA_SLAB_BYTES = 4096;
constexpr size_t ITEM_STORE_BUFFER_BYTES = 2048;

bool startsWithImageMediaType(const std::string& mediaType) {
  constexpr size_t prefixLen = sizeof(MEDIA_TYPE_IMAGE_PREFIX) - 1;
  if (mediaType.size() < prefixLen) {
    return false;
  }

  for (size_t i = 0; i < prefixLen; ++i) {
    const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(mediaType[i])));
    if (c != MEDIA_TYPE_IMAGE_PREFIX[i]) {
      return false;
    }
  }

  return true;
}

// AO3 support: pulls the numeric work ID out of an AO3 work URL, e.g.
// "https://archiveofourown.org/works/12345678" -> "12345678".
std::string extractAo3WorkId(const std::string& text) {
  const size_t pos = text.find("archiveofourown.org/works/");
  if (pos == std::string::npos) {
    return "";
  }
  const std::string rawId = text.substr(pos + sizeof("archiveofourown.org/works/") - 1);
  std::string cleanId;
  for (const char c : rawId) {
    if (isdigit(static_cast<unsigned char>(c))) {
      cleanId += c;
    } else if (!cleanId.empty()) {
      break;
    }
  }
  return cleanId;
}

bool isXmlWhitespace(const char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// Metadata text comes straight from the (untrusted) OPF; unbounded growth on a
// maliciously large title would exhaust the heap. Downstream consumers
// truncate far below this anyway, so overflow is clamped, not fatal.
constexpr size_t MAX_METADATA_TEXT = 512;

// Appends one characterData() chunk to a metadata field, collapsing XML
// whitespace runs to a single space and (for multi-author dc:creator) joining
// entries with ", " — done here rather than per-callback because expat can
// split one text node into several write() calls, notably around entity
// references, and title/author must read the same either way.
void appendMetadataText(std::string& out, const XML_Char* text, const int len, bool& spacePending, bool& truncated,
                        bool* separatorPending = nullptr) {
  if (truncated) return;
  if (out.size() >= MAX_METADATA_TEXT) {
    out.resize(static_cast<size_t>(utf8SafeTruncateBuffer(out.data(), static_cast<int>(out.size()))));
    truncated = true;
    return;
  }
  for (int i = 0; i < len; i++) {
    const char c = text[i];
    if (isXmlWhitespace(c)) {
      spacePending = true;
      continue;
    }

    // Check capacity against the WHOLE unit about to be appended (separator
    // or space, plus the character), not just the character: checking the
    // character alone let a pending ", " or ' ' push `out` a byte or two past
    // the cap right at a multi-<dc:creator> boundary.
    const bool useSeparator = separatorPending != nullptr && *separatorPending;
    const bool useSpace = !useSeparator && spacePending && !out.empty();
    const size_t prefixLen = useSeparator ? 2 : (useSpace ? 1 : 0);
    if (out.size() + prefixLen + 1 > MAX_METADATA_TEXT) {
      LOG_DBG("COF", "Metadata text exceeds %u bytes; truncating", static_cast<unsigned>(MAX_METADATA_TEXT));
      out.resize(static_cast<size_t>(utf8SafeTruncateBuffer(out.data(), static_cast<int>(out.size()))));
      truncated = true;
      return;
    }
    if (useSeparator) {
      out.append(", ");
      *separatorPending = false;
    } else if (useSpace) {
      out.push_back(' ');
    }
    spacePending = false;
    out.push_back(c);
  }
}

bool readItemIdMatches(HalFile& file, const std::string& targetId, bool& matches) {
  uint32_t storedLength = 0;
  if (!serialization::tryReadPod(file, storedLength)) {
    return false;
  }

  const uint64_t idEnd = static_cast<uint64_t>(file.position()) + storedLength;
  if (idEnd > file.size()) {
    return false;
  }

  matches = storedLength == targetId.size();
  if (!matches) {
    return file.seekCur(static_cast<int64_t>(storedLength));
  }

  constexpr size_t COMPARE_BUFFER_SIZE = 64;
  uint8_t compareBuffer[COMPARE_BUFFER_SIZE];
  size_t compared = 0;
  while (compared < storedLength) {
    const size_t chunkSize = std::min(COMPARE_BUFFER_SIZE, static_cast<size_t>(storedLength) - compared);
    if (file.read(compareBuffer, chunkSize) != chunkSize) {
      return false;
    }
    if (std::memcmp(compareBuffer, targetId.data() + compared, chunkSize) != 0) {
      matches = false;
    }
    compared += chunkSize;
  }
  return true;
}

// Calibre embeds custom-column data as a JSON blob in a <meta> content attribute.
// Pull out just the "#value#" field without a full JSON parser: handles a quoted
// string ("#value#": "Shelf"), a list ("#value#": ["A","B"] -> "A, B"), a bare number
// ("#value#": 65450, an int-datatype column like #wordcount -- never quoted, unlike
// every other column this function handles), or a datetime-type column's wrapped
// object ("#value#": {"__class__": "datetime.datetime",
// "__value__": "2026-07-06T04:00:00+00:00"} -> the ISO string, __class__ ignored).
// Returns empty for null/absent. Bounded -- only the extracted value is copied out,
// not the blob.
std::string extractCalibreCustomValue(const char* json) {
  if (!json) return {};
  const std::string_view sv{json};
  const auto key = sv.find("\"#value#\"");
  if (key == std::string_view::npos) return {};

  size_t i = key + 9;  // past the key token
  while (i < sv.size() && (sv[i] == ' ' || sv[i] == ':' || sv[i] == '\t')) i++;
  if (i >= sv.size()) return {};

  const auto readQuoted = [&](size_t pos, std::string& out) -> size_t {
    // pos points at the opening quote; appends unescaped contents to out, returns
    // index just past the closing quote (or npos on malformed input).
    pos++;
    while (pos < sv.size()) {
      const char c = sv[pos];
      if (c == '\\' && pos + 1 < sv.size()) {
        out.push_back(sv[pos + 1]);
        pos += 2;
        continue;
      }
      if (c == '"') return pos + 1;
      out.push_back(c);
      pos++;
    }
    return std::string_view::npos;
  };

  std::string value;
  if (sv[i] == '"') {
    readQuoted(i, value);
  } else if (sv[i] == '[') {
    i++;
    while (i < sv.size() && sv[i] != ']') {
      if (sv[i] == '"') {
        std::string item;
        i = readQuoted(i, item);
        if (i == std::string_view::npos) break;
        if (!value.empty()) value.append(", ");
        value.append(item);
      } else {
        i++;
      }
    }
  } else if (sv[i] == '{') {
    // Datetime-type custom column: {"__class__": "datetime.datetime", "__value__": "..."}.
    // Pull just __value__'s ISO string, ignoring __class__ and any other keys.
    const auto valueKey = sv.find("\"__value__\"", i);
    if (valueKey != std::string_view::npos) {
      size_t j = valueKey + 11;  // past the key token
      while (j < sv.size() && (sv[j] == ' ' || sv[j] == ':' || sv[j] == '\t')) j++;
      if (j < sv.size() && sv[j] == '"') {
        readQuoted(j, value);
      }
    }
  } else if (isdigit(static_cast<unsigned char>(sv[i])) || sv[i] == '-') {
    // int-datatype custom column (e.g. #wordcount): the value is a bare, unquoted
    // JSON number -- copy digits (and a leading '-', though word counts are never
    // negative in practice) until the first non-digit terminator (',' or '}').
    size_t j = i;
    if (sv[j] == '-') j++;
    while (j < sv.size() && isdigit(static_cast<unsigned char>(sv[j]))) j++;
    value.assign(sv.substr(i, j - i));
  }
  return value;
}

// Same "#value#" lookup as above, but for a bool-datatype custom column: Calibre writes
// a bare JSON true/false/null literal there, not a quoted string or object. Returns true
// only if the literal is exactly "true"; false for null, false, or an absent column/key.
bool extractCalibreBoolValue(const char* json) {
  if (!json) return false;
  const std::string_view sv{json};
  const auto key = sv.find("\"#value#\"");
  if (key == std::string_view::npos) return false;

  size_t i = key + 9;
  while (i < sv.size() && (sv[i] == ' ' || sv[i] == ':' || sv[i] == '\t')) i++;
  return sv.compare(i, 4, "true") == 0;
}
}  // namespace

void ContentOpfParser::finishItemStore() {
  if (itemsOut && !itemsOut->flush()) {
    LOG_ERR("COF", "Failed writing manifest items");
    parseFailed = true;
    if (parser) XML_StopParser(parser, XML_FALSE);
  }
  itemsOut.reset();
}

bool ContentOpfParser::appendItemIndexEntry(const ItemIndexEntry& entry) {
  if (!itemIndexTail || itemIndexTail->count == ITEM_INDEX_CHUNK_CAPACITY) {
    auto* const chunk = arenaNew<ItemIndexChunk>(itemIndexArena);
    if (!chunk) {
      return false;
    }
    if (itemIndexTail) {
      itemIndexTail->next = chunk;
    } else {
      itemIndexHead = chunk;
    }
    itemIndexTail = chunk;
    ++itemIndexChunkCount;
  }

  itemIndexTail->entries[itemIndexTail->count++] = entry;
  ++itemIndexCount;
  return true;
}

void ContentOpfParser::sortItemIndexChunks() {
  for (auto* chunk = itemIndexHead; chunk; chunk = chunk->next) {
    std::sort(chunk->entries, chunk->entries + chunk->count, itemIndexEntryLess);
  }
}

bool ContentOpfParser::findItemHref(const std::string& idref, std::string& href) {
  if (!tempItemStore) {
    return false;
  }

  const uint64_t targetHash = fnvHash(idref);
  const uint16_t targetLen = static_cast<uint16_t>(idref.size());
  const ItemIndexEntry target{targetHash, targetLen, 0};
  for (auto* chunk = itemIndexHead; chunk; chunk = chunk->next) {
    auto* const begin = chunk->entries;
    auto* const end = begin + chunk->count;
    auto* it = std::lower_bound(begin, end, target, itemIndexEntryLess);
    while (it != end && it->idHash == targetHash && it->idLen == targetLen) {
      if (!tempItemStore.seek(it->fileOffset)) {
        LOG_ERR("COF", "Failed seeking manifest index row at %u", static_cast<unsigned>(it->fileOffset));
        return false;
      }

      uint64_t rowHash = 0;
      uint16_t rowLen = 0;
      if (!serialization::tryReadPod(tempItemStore, rowHash) || !serialization::tryReadPod(tempItemStore, rowLen)) {
        LOG_ERR("COF", "Failed reading manifest index row at %u", static_cast<unsigned>(it->fileOffset));
        return false;
      }

      if (rowHash == targetHash && rowLen == targetLen) {
        bool idMatches = false;
        if (!readItemIdMatches(tempItemStore, idref, idMatches)) {
          LOG_ERR("COF", "Failed reading manifest item ID at %u", static_cast<unsigned>(it->fileOffset));
          return false;
        }
        if (idMatches && !serialization::tryReadString(tempItemStore, href)) {
          LOG_ERR("COF", "Failed reading manifest item href at %u", static_cast<unsigned>(it->fileOffset));
          return false;
        }
        if (idMatches) {
          return true;
        }
      }
      ++it;
    }
  }
  return false;
}

uint16_t ContentOpfParser::storeCollectionText(const char* text, const size_t length) {
  if (!collectionArena || length + 1 > COLLECTION_ARENA_BYTES - collectionBytes) {
    LOG_DBG("COF", "Collection metadata exceeds bounded arena; ignoring candidate");
    return 0;
  }
  const uint16_t offset = collectionBytes;
  memcpy(collectionArena.get() + offset, text, length);
  collectionArena[offset + length] = '\0';
  collectionBytes += length + 1;
  return offset + 1;
}

int8_t ContentOpfParser::findCollection(const char* id) {
  // IDs must match exactly: rejecting oversized IDs avoids truncated-prefix aliases.
  if (!id || !*id || strlen(id) > MAX_METADATA_TEXT) return -1;
  for (uint8_t i = 0; i < collectionCount; ++i) {
    if (strcmp(collectionArena.get() + collections[i].id - 1, id) == 0) return i;
  }
  if (collectionCount == MAX_COLLECTIONS) return -1;
  if (!collectionArena) {
    // Lazy 2 KiB allocation, held only through metadata; too large for C3 task stacks.
    collectionArena = makeUniqueNoThrow<char[]>(COLLECTION_ARENA_BYTES);
    if (!collectionArena) {
      LOG_ERR("COF", "Failed to allocate collection metadata arena");
      return -1;
    }
  }
  const uint16_t offset = storeCollectionText(id, strlen(id));
  if (!offset) return -1;
  collections[collectionCount] = Collection{};
  collections[collectionCount].id = offset;
  return collectionCount++;
}

bool ContentOpfParser::setup() {
  if (!metadataOnly && !itemIndexArena.init(ITEM_INDEX_ARENA_SLAB_BYTES)) {
    LOG_ERR("COF", "Failed to allocate manifest index arena (%u bytes)",
            static_cast<unsigned>(ITEM_INDEX_ARENA_SLAB_BYTES));
    lowMemoryFailure = true;
    return false;
  }

  parser = XML_ParserCreateNS(nullptr, '|');
  if (!parser) {
    LOG_DBG("COF", "Couldn't allocate memory for parser");
    lowMemoryFailure = true;
    return false;
  }

  XML_SetUserData(parser, this);
  XML_SetElementHandler(parser, startElement, endElement);
  XML_SetCharacterDataHandler(parser, characterData);
  return true;
}

ContentOpfParser::~ContentOpfParser() {
  destroyXmlParser(parser);
  // metadataOnly stops before <manifest>/<spine>/<guide> ever open the item
  // cache file, so there is nothing below to close or remove.
  if (metadataOnly) {
    return;
  }
  finishItemStore();
  if (tempItemStore) {
    tempItemStore.close();
  }
  const auto itemCachePath = cachePath + itemCacheFile;
  if (Storage.exists(itemCachePath.c_str())) {
    Storage.remove(itemCachePath.c_str());
  }
}

size_t ContentOpfParser::write(const uint8_t data) { return write(&data, 1); }

size_t ContentOpfParser::write(const uint8_t* buffer, const size_t size) {
  if (!parser || parseFailed) return 0;

  const uint8_t* currentBufferPos = buffer;
  auto remainingInBuffer = size;

  while (remainingInBuffer > 0) {
    void* const buf = XML_GetBuffer(parser, 1024);

    if (!buf) {
      LOG_ERR("COF", "Couldn't allocate memory for buffer");
      lowMemoryFailure = true;
      destroyXmlParser(parser);
      return 0;
    }

    const auto toRead = remainingInBuffer < 1024 ? remainingInBuffer : 1024;
    memcpy(buf, currentBufferPos, toRead);

    // remainingSize is the declared size from the zip entry -- a corrupted/
    // malicious entry could feed more actual bytes than that, so compare
    // with <= (not ==) and clamp the subtraction below to avoid underflowing
    // this size_t, which would otherwise wrap and never report isFinal again.
    const bool isFinalChunk = remainingSize <= toRead;
    const XML_Status parseStatus = XML_ParseBuffer(parser, static_cast<int>(toRead), isFinalChunk);
    if (parseStatus != XML_STATUS_OK) {
      if (!parseFailed) {
        LOG_DBG("COF", "Parse error at line %lu: %s", XML_GetCurrentLineNumber(parser),
                XML_ErrorString(XML_GetErrorCode(parser)));
      }
      destroyXmlParser(parser);
      return 0;
    }

    currentBufferPos += toRead;
    remainingInBuffer -= toRead;
    remainingSize -= toRead;

    if (metadataOnly && metadataComplete) {
      // Signal the caller to stop feeding bytes (Epub::readItemContentsToStream's
      // allowEarlyStop) with a short count. `size - remainingInBuffer` is how
      // much of THIS call was actually consumed; if that happens to equal the
      // full `size` (metadata ended exactly on a chunk boundary), report one
      // byte short instead so the return value is unambiguously "not all of it".
      const size_t processed = size - remainingInBuffer;
      return processed < size ? processed : size - 1;
    }
  }

  return size;
}

void XMLCALL ContentOpfParser::startElement(void* userData, const XML_Char* name, const XML_Char** atts) {
  auto* self = static_cast<ContentOpfParser*>(userData);

  if (self->metadataOnly && self->metadataComplete) {
    return;
  }
  // A metadata-only read is done the moment any of these open: well-formed
  // EPUB2/3 already closed </metadata> first (handled in endElement below),
  // but a malformed package that jumps straight to the manifest must not open
  // the item-cache file just to have this same check discard it a level down.
  if (self->metadataOnly &&
      (isOpfElement(name, "manifest") || isOpfElement(name, "spine") || isOpfElement(name, "guide"))) {
    self->metadataComplete = true;
    return;
  }

  if (self->state == START && isOpfElement(name, "package")) {
    self->state = IN_PACKAGE;
    return;
  }

  if (self->state == IN_PACKAGE && isOpfElement(name, "metadata")) {
    self->state = IN_METADATA;
    return;
  }

  if (self->state == IN_METADATA && isDcElement(name, "title")) {
    // Only capture the first dc:title element; subsequent ones are subtitles
    if (self->title.empty()) {
      self->state = IN_BOOK_TITLE;
      self->metadataSpacePending = false;
    }
    return;
  }

  if (self->state == IN_METADATA && isDcElement(name, "creator")) {
    // Once per <dc:creator> element, not per characterData() chunk -- expat
    // can deliver one author's text across multiple chunks (buffer-boundary
    // splits, entity references), and checking "is author non-empty" in
    // characterData() itself would splice a spurious separator into the
    // middle of that name instead of only between distinct authors.
    // The actual ", " is appended lazily by appendMetadataText() (via
    // authorSeparatorPending below), once real text for this creator
    // arrives -- appending it here too double-separated multi-author books.
    self->state = IN_BOOK_AUTHOR;
    self->metadataSpacePending = false;
    self->authorSeparatorPending = !self->author.empty();
    return;
  }

  if (self->state == IN_METADATA && isDcElement(name, "identifier")) {
    self->state = IN_DC_IDENTIFIER;
    self->identifierText.clear();
    self->identifierKind = 0;
    self->identifierTruncated = false;
    self->identifierIsBookFusion = false;
    self->metadataSpacePending = false;
    for (int i = 0; atts && atts[i]; i += 2) {
      // isOpfElement does plain name matching, so it works for the opf:scheme
      // attribute too: expat expands it to the same namespace-prefixed form.
      if (!isOpfElement(atts[i], "scheme") || !atts[i + 1]) continue;
      if (strcasecmp(atts[i + 1], "ISBN") == 0)
        self->identifierKind = 1;
      else if (strcasecmp(atts[i + 1], "ASIN") == 0 || strcasecmp(atts[i + 1], "MOBI-ASIN") == 0 ||
               strcasecmp(atts[i + 1], "AMAZON") == 0)
        self->identifierKind = 2;
      else if (strcasecmp(atts[i + 1], "BOOKFUSION") == 0)
        self->identifierIsBookFusion = true;
    }
    return;
  }

  if (self->state == IN_METADATA && isDcElement(name, "language")) {
    self->state = IN_BOOK_LANGUAGE;
    self->metadataSpacePending = false;
    return;
  }

  if (self->state == IN_METADATA && isDcElement(name, "publisher")) {
    self->state = IN_DC_PUBLISHER;
    return;
  }

  if (self->state == IN_METADATA && isDcElement(name, "subject")) {
    self->state = IN_DC_SUBJECT;
    return;
  }

  if (self->state == IN_METADATA && isDcElement(name, "source")) {
    self->state = IN_DC_SOURCE;
    return;
  }

  if (self->state == IN_PACKAGE && isOpfElement(name, "manifest")) {
    self->state = IN_MANIFEST;
    self->finishItemStore();
    if (!Storage.openFileForWrite("COF", self->cachePath + itemCacheFile, self->tempItemStore)) {
      LOG_ERR("COF", "Couldn't open temp items file for writing");
      self->parseFailed = true;
      XML_StopParser(self->parser, XML_FALSE);
    } else {
      self->itemsOut.emplace(self->tempItemStore, ITEM_STORE_BUFFER_BYTES);
    }
    return;
  }

  if (self->state == IN_PACKAGE && isOpfElement(name, "spine")) {
    self->state = IN_SPINE;
    self->finishItemStore();
    if (!Storage.openFileForRead("COF", self->cachePath + itemCacheFile, self->tempItemStore)) {
      LOG_ERR("COF", "Couldn't open temp items file for reading. This is probably going to be a fatal error.");
    }

    // Sort each fixed-capacity chunk so every idref lookup can use binary search.
    self->sortItemIndexChunks();
    LOG_DBG("COF", "Using chunked manifest index for %zu items in %zu chunks (arena high-water=%u bytes)",
            self->itemIndexCount, self->itemIndexChunkCount, static_cast<unsigned>(self->itemIndexArena.used()));
    return;
  }

  if (self->state == IN_PACKAGE && isOpfElement(name, "guide")) {
    self->state = IN_GUIDE;
    self->finishItemStore();
    // TODO Remove print
    if (!Storage.openFileForRead("COF", self->cachePath + itemCacheFile, self->tempItemStore)) {
      LOG_ERR("COF", "Couldn't open temp items file for reading. This is probably going to be a fatal error.");
    }
    return;
  }

  if (self->state == IN_METADATA && isOpfElement(name, "meta")) {
    const char* nameAttr = nullptr;
    const char* contentAttr = nullptr;
    bool isCollection = false;
    bool isCollectionType = false;
    bool isCollectionPosition = false;
    const char* id = nullptr;
    const char* refines = nullptr;

    for (int i = 0; atts[i]; i += 2) {
      if (strcmp(atts[i], "name") == 0) {
        nameAttr = atts[i + 1];
      } else if (strcmp(atts[i], "content") == 0) {
        contentAttr = atts[i + 1];
      } else if (strcmp(atts[i], "property") == 0 && strcmp(atts[i + 1], "belongs-to-collection") == 0) {
        isCollection = true;
      } else if (strcmp(atts[i], "property") == 0 && strcmp(atts[i + 1], "collection-type") == 0) {
        isCollectionType = true;
      } else if (strcmp(atts[i], "property") == 0 && strcmp(atts[i + 1], "group-position") == 0) {
        isCollectionPosition = true;
      } else if (strcmp(atts[i], "id") == 0) {
        id = atts[i + 1];
      } else if (strcmp(atts[i], "refines") == 0) {
        refines = atts[i + 1];
      }
    }

    if (nameAttr && contentAttr) {
      if (strcmp(nameAttr, "cover") == 0) {
        self->coverItemId = contentAttr;
      } else if (strcmp(nameAttr, "calibre:timestamp") == 0) {
        // AO3 support: FanFicFare/Calibre stamp the export date here; take the date portion.
        std::string ts = contentAttr;
        self->ao3UpdateDate = (ts.size() >= 10) ? ts.substr(0, 10) : ts;
      } else if (strcmp(nameAttr, "calibre:user_metadata:#bookfusionshelf") == 0) {
        // BookFusion's "bookshelf" Calibre custom column -- confirmed against this
        // library's own column name/label ("BF Shelf"), which differs from the
        // "#bookshelf" name InsiderPhD's fork assumes. The content is a JSON blob
        // describing the column; pull only the "#value#" out (string or list).
        self->bookshelf = extractCalibreCustomValue(contentAttr);
      } else if (strcmp(nameAttr, "calibre:series") == 0) {
        // Calibre's custom series metadata (Calibre always writes the calibre:* pair for
        // back-compat); EPUB3 belongs-to-collection is handled after this chain.
        self->seriesName = contentAttr;
        if (self->series.empty()) {
          const size_t bytes = std::min(strlen(contentAttr), MAX_METADATA_TEXT);
          self->series.assign(contentAttr,
                              static_cast<size_t>(utf8SafeTruncateBuffer(contentAttr, static_cast<int>(bytes))));
        }
      } else if (strcmp(nameAttr, "calibre:series_index") == 0) {
        self->seriesIndex = contentAttr;
      } else if (strcmp(nameAttr, "calibre:user_metadata:#rating") == 0) {
        // User's own custom column for content rating (Explicit/Mature/General/
        // Teen/-), same "#value#" JSON-blob shape as the bookshelf column above.
        self->contentRating = extractCalibreCustomValue(contentAttr);
      } else if (strcmp(nameAttr, "calibre:user_metadata:#chapters") == 0) {
        // FanFicFare's posted/total chapter count, e.g. "1/1" or "3/7".
        self->chapters = extractCalibreCustomValue(contentAttr);
      } else if (strcmp(nameAttr, "calibre:user_metadata:#completionstatus") == 0) {
        self->completionStatus = extractCalibreCustomValue(contentAttr);
      } else if (strcmp(nameAttr, "calibre:user_metadata:#updated") == 0) {
        // The story's own last-update date on AO3 -- distinct from ao3UpdateDate
        // above, which is the Calibre/FanFicFare *export* timestamp. Datetime-type
        // column; extractCalibreCustomValue unwraps the __value__ ISO string.
        const std::string val = extractCalibreCustomValue(contentAttr);
        self->updatedDate = (val.size() >= 10) ? val.substr(0, 10) : val;
      } else if (strcmp(nameAttr, "calibre:user_metadata:#like") == 0) {
        self->liked = extractCalibreBoolValue(contentAttr);
      } else if (strcmp(nameAttr, "calibre:user_metadata:#readstatus") == 0) {
        self->readStatus = extractCalibreBoolValue(contentAttr);
      } else if (strcmp(nameAttr, "calibre:user_metadata:#wordcount") == 0) {
        self->wordCount = extractCalibreCustomValue(contentAttr);
      } else if (strcmp(nameAttr, "calibre:user_metadata:#fictags") == 0) {
        self->fictags = extractCalibreCustomValue(contentAttr);
      } else if (strcmp(nameAttr, "calibre:user_metadata:#mainship") == 0) {
        self->mainShip = extractCalibreCustomValue(contentAttr);
      } else if (strcmp(nameAttr, "calibre:user_metadata:#otherships") == 0 ||
                 strcmp(nameAttr, "calibre:user_metadata:#relationships") == 0) {
        // Both names recognized: #otherships is the current name, #relationships is the
        // same underlying Calibre column (custom_column_15) under its pre-rename name on
        // older files. Never both present on the same file, so last-write-wins is moot.
        self->otherShips = extractCalibreCustomValue(contentAttr);
      } else if (strcmp(nameAttr, "calibre:user_metadata:#characters") == 0) {
        self->characters = extractCalibreCustomValue(contentAttr);
      }
    }
    // EPUB3 series/collections: <meta property="belongs-to-collection" id="x">Name</meta>
    // refined by collection-type/group-position metas via refines="#x". Text arrives
    // through characterData(). A book can declare several collections (CrossInk #3804);
    // findCollection() resolves which bounded-arena slot this element refers to.
    if (isCollection || isCollectionType || isCollectionPosition) {
      const char* target = isCollection ? id : (refines && refines[0] == '#' ? refines + 1 : nullptr);
      self->activeCollection = self->findCollection(target);
      if (self->activeCollection >= 0) {
        self->collectionText.clear();
        self->seriesTruncated = false;
        self->collectionTypeTruncated = false;
        self->collectionPositionTruncated = false;
        self->metadataSpacePending = false;
        self->state = isCollection ? IN_BOOK_COLLECTION
                                   : (isCollectionType ? IN_BOOK_COLLECTION_TYPE : IN_BOOK_COLLECTION_POSITION);
      }
    }
    return;
  }

  if (self->state == IN_MANIFEST && isOpfElement(name, "item")) {
    std::string itemId;
    std::string href;
    std::string mediaType;
    std::string properties;

    for (int i = 0; atts[i]; i += 2) {
      if (strcmp(atts[i], "id") == 0) {
        itemId = atts[i + 1];
      } else if (strcmp(atts[i], "href") == 0) {
        href = FsHelpers::normalisePath(FsHelpers::decodeUriEscapes(self->baseContentPath + atts[i + 1]));
      } else if (strcmp(atts[i], "media-type") == 0) {
        mediaType = atts[i + 1];
      } else if (strcmp(atts[i], "properties") == 0) {
        properties = atts[i + 1];
      }
    }

    // Record index entry for fast lookup later
    if (self->itemsOut) {
      ItemIndexEntry entry;
      entry.idHash = fnvHash(itemId);
      entry.idLen = static_cast<uint16_t>(itemId.size());
      entry.fileOffset = static_cast<uint32_t>(self->itemsOut->position());
      if (!self->appendItemIndexEntry(entry)) {
        LOG_ERR("COF", "Manifest index arena OOM at %zu items", self->itemIndexCount);
        self->parseFailed = true;
        self->lowMemoryFailure = true;
        if (self->parser) {
          XML_StopParser(self->parser, XML_FALSE);
        }
        return;
      }
    }

    // Write manifest rows down to SD card. The full ID makes hash collisions
    // safe while the in-memory index keeps idref lookup fast.
    if (self->itemsOut) {
      serialization::writePod(*self->itemsOut, fnvHash(itemId));
      serialization::writePod(*self->itemsOut, static_cast<uint16_t>(itemId.size()));
      serialization::writeString(*self->itemsOut, itemId);
      serialization::writeString(*self->itemsOut, href);
    }

    if (itemId == self->coverItemId) {
      // Some EPUBs set meta name="cover" to an XHTML wrapper item.
      // Only treat it as a cover image when the manifest media-type is image/*.
      if (startsWithImageMediaType(mediaType)) {
        self->coverItemHref = href;
      } else {
        LOG_DBG("COF", "Ignoring meta cover item '%s' with non-image media type: %s", itemId.c_str(),
                mediaType.c_str());
      }
    }

    if (mediaType == MEDIA_TYPE_NCX) {
      if (self->tocNcxPath.empty()) {
        self->tocNcxPath = href;
      } else {
        LOG_DBG("COF", "Warning: Multiple NCX files found in manifest. Ignoring duplicate: %s", href.c_str());
      }
    }

    // Collect CSS files. Bounded at the same UINT16_MAX ceiling
    // Epub::discoverCssFilesFromZip()'s equivalent push_back already
    // enforces for this same cssFiles vector via a different code path --
    // without this, a crafted manifest with an attacker-controlled number of
    // <item> entries can grow it without limit before that check (or the
    // UINT16_MAX-sized allocations Epub.cpp makes once cssFiles is populated)
    // ever runs.
    if (self->collectCssFiles && mediaType == MEDIA_TYPE_CSS && self->cssFiles.size() < UINT16_MAX) {
      self->cssFiles.push_back(href);
    }

    // EPUB 3: Check for nav document (properties contains "nav")
    if (!properties.empty() && self->tocNavPath.empty()) {
      // Properties is space-separated, check if "nav" is present as a word
      if (properties == "nav" || properties.find("nav ") == 0 || properties.find(" nav") != std::string::npos) {
        self->tocNavPath = href;
      }
    }

    // EPUB 3: Check for cover image (properties contains "cover-image")
    if (!properties.empty() && self->coverItemHref.empty()) {
      if (properties == "cover-image" || properties.find("cover-image ") == 0 ||
          properties.find(" cover-image") != std::string::npos) {
        self->coverItemHref = href;
      }
    }
    return;
  }

  // NOTE: This relies on spine appearing after item manifest (which is pretty safe as it's part of the EPUB spec)
  // Only run the spine parsing if there's a cache to add it to
  if (self->cache) {
    if (self->state == IN_SPINE && isOpfElement(name, "itemref")) {
      for (int i = 0; atts[i]; i += 2) {
        if (strcmp(atts[i], "idref") == 0) {
          const std::string idref = atts[i + 1];
          std::string href;
          if (self->findItemHref(idref, href)) {
            self->cache->createSpineEntry(href);
          }
        }
      }
      return;
    }
  }
  // parse the guide
  if (self->state == IN_GUIDE && isOpfElement(name, "reference")) {
    std::string type;
    std::string guideHref;
    for (int i = 0; atts[i]; i += 2) {
      if (strcmp(atts[i], "type") == 0) {
        type = atts[i + 1];
      } else if (strcmp(atts[i], "href") == 0) {
        guideHref = FsHelpers::normalisePath(FsHelpers::decodeUriEscapes(self->baseContentPath + atts[i + 1]));
      }
    }
    if (!guideHref.empty()) {
      // EPUB 2 guides often mark every content file as "text", so that type
      // does not identify a reliable first-reading location. Only use the
      // explicit "start" semantic; otherwise the reader opens at spine index 0.
      if (type == "start" && !self->hasExplicitStartReference) {
        LOG_DBG("COF", "Found %s reference in guide: %s", type.c_str(), guideHref.c_str());
        self->textReferenceHref = guideHref;
        self->hasExplicitStartReference = true;
      } else if (type == "toc" && self->guideTocPageHref.empty()) {
        const auto fragmentPos = guideHref.find('#');
        self->guideTocPageHref = guideHref.substr(0, fragmentPos);
      } else if ((type == "cover" || type == "cover-page") && self->guideCoverPageHref.empty()) {
        self->guideCoverPageHref = guideHref;
      }
    }
    return;
  }
}

namespace {
// Appends up to kMaxFieldBytes total into `field`, silently truncating any
// excess -- same bounded-append shape as Epub.cpp's DescriptionParser.
void appendBounded(std::string& field, const XML_Char* s, const int len) {
  if (field.size() >= ContentOpfParser::kMaxFieldBytes) return;
  const size_t room = ContentOpfParser::kMaxFieldBytes - field.size();
  const size_t toCopy = std::min(static_cast<size_t>(len), room);
  field.append(s, toCopy);
  if (toCopy < static_cast<size_t>(len)) {
    // Truncated mid-chunk -- back up to the last complete UTF-8 codepoint.
    field.resize(utf8SafeTruncateBuffer(field.data(), static_cast<int>(field.size())));
  }
}
}  // namespace

void XMLCALL ContentOpfParser::characterData(void* userData, const XML_Char* s, const int len) {
  auto* self = static_cast<ContentOpfParser*>(userData);

  if (self->metadataOnly && self->metadataComplete) {
    return;
  }

  if (self->state == IN_BOOK_TITLE) {
    appendMetadataText(self->title, s, len, self->metadataSpacePending, self->titleTruncated);
    return;
  }

  if (self->state == IN_BOOK_AUTHOR) {
    appendMetadataText(self->author, s, len, self->metadataSpacePending, self->authorTruncated,
                       &self->authorSeparatorPending);
    return;
  }

  if (self->state == IN_BOOK_LANGUAGE) {
    appendMetadataText(self->language, s, len, self->metadataSpacePending, self->languageTruncated);
    return;
  }

  if (self->state == IN_BOOK_COLLECTION) {
    appendMetadataText(self->collectionText, s, len, self->metadataSpacePending, self->seriesTruncated);
    return;
  }
  if (self->state == IN_BOOK_COLLECTION_TYPE) {
    appendMetadataText(self->collectionText, s, len, self->metadataSpacePending, self->collectionTypeTruncated);
    return;
  }
  if (self->state == IN_BOOK_COLLECTION_POSITION) {
    appendMetadataText(self->collectionText, s, len, self->metadataSpacePending, self->collectionPositionTruncated);
    return;
  }

  // Fed to both consumers of IN_DC_IDENTIFIER's text: identifierBuffer for BookFusion/AO3
  // scheme handling, identifierText for upstream's ISBN/ASIN extraction.
  if (self->state == IN_DC_IDENTIFIER) {
    appendBounded(self->identifierBuffer, s, len);
    appendMetadataText(self->identifierText, s, len, self->metadataSpacePending, self->identifierTruncated);
    return;
  }
  if (self->state == IN_DC_SOURCE) {
    appendBounded(self->identifierBuffer, s, len);
    return;
  }

  if (self->state == IN_DC_SUBJECT) {
    const std::string val(s, len);
    if (val.find("Completed") != std::string::npos) {
      self->ao3IsCompleted = true;
    }
    appendBounded(self->subjectBuffer, s, len);
    return;
  }
}

void XMLCALL ContentOpfParser::endElement(void* userData, const XML_Char* name) {
  auto* self = static_cast<ContentOpfParser*>(userData);
  (void)name;

  if (self->metadataOnly && self->metadataComplete) {
    return;
  }

  if (self->state == IN_SPINE && isOpfElement(name, "spine")) {
    self->state = IN_PACKAGE;
    self->tempItemStore.close();
    return;
  }

  if (self->state == IN_GUIDE && isOpfElement(name, "guide")) {
    self->state = IN_PACKAGE;
    self->tempItemStore.close();
    return;
  }

  if (self->state == IN_MANIFEST && isOpfElement(name, "manifest")) {
    self->state = IN_PACKAGE;
    self->finishItemStore();
    self->tempItemStore.close();
    return;
  }

  if (self->state == IN_BOOK_TITLE && isDcElement(name, "title")) {
    self->state = IN_METADATA;
    return;
  }

  if (self->state == IN_BOOK_AUTHOR && isDcElement(name, "creator")) {
    self->state = IN_METADATA;
    return;
  }

  // IN_DC_IDENTIFIER covers both this branch's BookFusion/AO3 dc:identifier scheme detection and
  // upstream's ISBN/ASIN extraction -- both bodies run on the exact same closing tag now; see
  // IN_DC_IDENTIFIER's declaration in the header for why they were unified instead of kept as two
  // separate states.
  if (self->state == IN_DC_IDENTIFIER && isDcElement(name, "identifier")) {
    if (self->identifierIsBookFusion) {
      const uint32_t bookFusionId = BookIds::parseBookFusionId(self->identifierBuffer);
      if (bookFusionId != 0) {
        self->bookFusionId = bookFusionId;
      }
    } else {
      const std::string workId = extractAo3WorkId(self->identifierBuffer);
      if (!workId.empty()) {
        self->ao3WorkId = workId;
      }
    }
    self->identifierIsBookFusion = false;
    self->identifierBuffer.clear();

    const char* value = self->identifierText.c_str();
    if (strncasecmp(value, "urn:", 4) == 0) value += 4;
    if (strncasecmp(value, "isbn:", 5) == 0) {
      self->identifierKind = 1;
      value += 5;
    } else if (strncasecmp(value, "asin:", 5) == 0) {
      self->identifierKind = 2;
      value += 5;
    } else
      value = self->identifierText.c_str();
    while (*value == ' ') ++value;
    if (!self->identifierTruncated) {
      if (self->identifierKind == 1 && self->isbn.empty()) self->isbn = value;
      if (self->identifierKind == 2 && self->asin.empty()) self->asin = value;
    }
    self->state = IN_METADATA;
    return;
  }
  if (self->state == IN_BOOK_LANGUAGE && isDcElement(name, "language")) {
    self->state = IN_METADATA;
    return;
  }

  if (self->state == IN_DC_PUBLISHER && isDcElement(name, "publisher")) {
    self->state = IN_METADATA;
    return;
  }

  if (self->state == IN_DC_SUBJECT && isDcElement(name, "subject")) {
    if (!self->subjectBuffer.empty()) {
      if (!self->tags.empty()) self->tags += ", ";
      self->tags += self->subjectBuffer;
      // The Library's "genre" is the first subject, with XML whitespace collapsed like the
      // other single-value metadata fields (title, author, ...).
      if (self->subject.empty()) {
        bool pendingSpace = false;
        for (const char c : self->subjectBuffer) {
          if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            pendingSpace = !self->subject.empty();
            continue;
          }
          if (pendingSpace) self->subject += ' ';
          pendingSpace = false;
          self->subject += c;
        }
      }
    }
    self->subjectBuffer.clear();
    self->state = IN_METADATA;
    return;
  }

  if (self->state == IN_DC_SOURCE && isDcElement(name, "source")) {
    const std::string workId = extractAo3WorkId(self->identifierBuffer);
    if (!workId.empty()) {
      self->ao3WorkId = workId;
    }
    self->identifierBuffer.clear();
    self->state = IN_METADATA;
    return;
  }

  if (self->state == IN_BOOK_LANGUAGE && isDcElement(name, "language")) {
    self->state = IN_METADATA;
    return;
  }
  if ((self->state == IN_BOOK_COLLECTION || self->state == IN_BOOK_COLLECTION_TYPE ||
       self->state == IN_BOOK_COLLECTION_POSITION) &&
      isOpfElement(name, "meta")) {
    if (self->activeCollection >= 0) {
      auto& c = self->collections[self->activeCollection];
      if (self->state == IN_BOOK_COLLECTION_TYPE) {
        c.isSeries = self->collectionText == "series";
      } else {
        const uint16_t offset = self->storeCollectionText(self->collectionText.data(), self->collectionText.size());
        if (!offset)
          c.invalid = true;  // never publish an incomplete or mismatched pair
        else if (self->state == IN_BOOK_COLLECTION)
          c.title = offset;
        else
          c.position = offset;
      }
    }
    self->activeCollection = -1;
    self->state = IN_METADATA;
    return;
  }

  if (self->state == IN_METADATA && isOpfElement(name, "metadata")) {
    // Calibre title and index are one source; do not mix in an EPUB3 index.
    if (self->series.empty()) {
      self->seriesIndex.clear();
      for (uint8_t i = 0; i < self->collectionCount; ++i) {
        const auto& c = self->collections[i];
        if (!c.isSeries || c.invalid || !c.title || self->collectionArena[c.title - 1] == '\0') continue;
        self->series = self->collectionArena.get() + c.title - 1;
        if (c.position) self->seriesIndex = self->collectionArena.get() + c.position - 1;
        break;
      }
    }
    self->collectionArena.reset();
    self->collectionCount = 0;
    self->collectionBytes = 0;
    self->state = IN_PACKAGE;
    if (self->metadataOnly) {
      self->metadataComplete = true;
    }
    return;
  }

  if (self->state == IN_PACKAGE && isOpfElement(name, "package")) {
    self->state = START;
    return;
  }
}
