// The BookFusion library: shelves, search, and downloading a book with the id
// that syncing needs beside it. Part of bfsync.c.

#define LIBRARY_REPLY ((int)(sizeof shared.front + sizeof shared.more))
#define BIG (10u * 1024 * 1024)  // a download to ask about first
#define PATH_CAP 256

enum Kind { BOOKS, SHELVES };
struct View {
  enum Kind kind;
  const char *title;
  const char *list, *sort;  // BookFusion's own lists; 0: none, newest first
  unsigned shelf;           // a shelf of the user's, or 0
  const char *query;
};

static int itemCount;
static int batch = PAGE_ITEMS;  // items a request asks for: fewer once that many did not fit

static void cutCopy(char *out, int cap, const char *s) {  // no half character at the end
  int n = 0;
  while (s[n] && n + 1 < cap) n++;
  while (s[n] && n > 0 && (s[n] & 0xc0) == 0x80) n--;
  for (int i = 0; i < n; i++) out[i] = (s[i] & 0xe0) ? s[i] : ' ';
  out[n] = 0;
}
// The text at v, cut to fit. Overwrites object.
static void jsonCut(const char *v, const char *end, char *out, int cap) {
  jsonString(v, end, object, sizeof object);
  cutCopy(out, cap, object);
}

// ---- where a book is on the card ----

// A name as part of a path, n on: at most `most` bytes of it.
static int putName(char *out, int n, const char *s, int most) {
  const int from = n;
  while (*s == ' ' || *s == '.') s++;
  for (; *s; s++) {
    const unsigned char c = (unsigned char)*s;
    const int bad = c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|';
    if (c == 0x7f) continue;
    const int size = c < 0x80 ? 1 : c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : 2;
    if ((c & 0xc0) != 0x80 && n + size > from + most) break;
    out[n++] = bad ? '_' : (char)c;
  }
  while (n > from && (out[n - 1] == ' ' || out[n - 1] == '.')) n--;
  out[n] = 0;
  return n;
}
// Where a download goes by these settings; with the id in its name, for two
// books of one title.
static int bookPath(const struct Item *it, enum Folder folder, int author, int withId, char *out, int cap) {
  int n = putText(out, 0, cap, folder >= FOLDER_BOOKFUSION ? "/BookFusion/" : "/");
  if ((folder == FOLDER_AUTHOR || folder == FOLDER_BOOKFUSION_AUTHOR) && it->by[0]) {
    const int from = n;
    n = putName(out, n, it->by, 55);
    if (n > from) n = putText(out, n, cap, "/");
  }
  const int from = n;
  n = putName(out, n, it->title, 95);
  if (n == from) n = putText(out, n, cap, "book");
  if (author && it->by[0]) n = putName(out, putText(out, n, cap, " - "), it->by, 55);
  if (withId) n = putText(out, putUint(out, putText(out, n, cap, " ("), cap, it->id), cap, ")");
  return putText(out, n, cap, ".epub");
}
static int fileExists(const char *path) {
  char c;
  return dsn_fs_read_at(path, slen(path), 0, &c, 1) == 1;
}
// Remembers where a book is: it may have been linked, or the settings changed.
static void rememberCopy(unsigned id, const char *book) {
  char path[128];
  const int n = ownFile("book-", id, path, sizeof path);
  if (n <= 0) return;
  if (book) dsn_fs_write(path, n, book, slen(book));
  else dsn_fs_delete(path, n);
}
// The copy of it on the card, if there is one.
static int findCopy(const struct Item *it, char *out, int cap) {
  char path[128];
  const int len = ownFile("book-", it->id, path, sizeof path);
  const int n = len > 0 ? dsn_fs_read(path, len, out, cap - 1) : 0;
  if (n > 0) {
    out[n] = 0;
    if (bookId(out) == it->id && fileExists(out)) return 1;
  }
  // Or where the BookFusion plugin, or an older version of this app, put it.
  for (int i = 0; i < 4; i++) {
    bookPath(it, i & 2 ? FOLDER_ROOT : FOLDER_BOOKFUSION, 0, i & 1, out, cap);
    if (bookId(out) == it->id && fileExists(out)) return 1;
  }
  return 0;
}
// Writes the id into the book's sidecar, and leaves what others keep there. An
// id of 0 takes it out.
static int writeId(unsigned id, const char *book) {
  char path[PATH_CAP + 16], value[16] = "\"";
  const int len = putText(path, putText(path, 0, sizeof path, book), sizeof path, ".meta.json");
  const int got = dsn_fs_read(path, len, object, sizeof object);
  if (id) putUint(value, 1, sizeof value, id);
  putText(value, slen(value), sizeof value, "\"");
  char *const all = reply;
  const int cap = sizeof reply;
  if (got == (int)sizeof object) return 0;  // longer than the reader itself would take
  const char *const end = object + imax(0, got), *open = object;
  while (open < end && *open != '{') open++;
  int n;
  if (open == end) {
    n = putText(all, putText(all, putText(all, 0, cap, "{\"bookfusion_id\":"), cap, value), cap, ",\"source\":\"bookfusion\"}");
    return dsn_fs_write(path, len, all, n) >= 0;
  }
  const char *from = jsonFind(open, end, "bookfusion_id"), *rest;
  object[got] = 0;
  if (from) {
    if (*from == '"') rest = skipString(from, end);
    else for (rest = from; rest < end && *rest != ',' && *rest != '}';) rest++;
    n = (int)(from - object);
    for (int i = 0; i < n; i++) all[i] = object[i];
    n = putText(all, putText(all, n, cap, value), cap, rest);
  } else {
    for (rest = open + 1; rest < end && isSpace(*rest);) rest++;
    n = putText(all, putText(all, 0, cap, "{\"bookfusion_id\":"), cap, value);
    n = putText(all, *rest == '}' ? n : putText(all, n, cap, ","), cap, rest);
  }
  return dsn_fs_write(path, len, all, n) >= 0;
}

// ---- asking BookFusion ----

static void readItem(enum Kind kind, const char *s, const char *end, struct Item *it) {
  it->id = jsonUint(jsonFind(s, end, "id"), end);
  it->have = 0;
  it->size = jsonUint(jsonFind(s, end, "download_size"), end);
  it->by[0] = it->format[0] = 0;
  jsonCut(jsonFind(s, end, kind == BOOKS ? "title" : "name"), end, it->title, sizeof it->title);
  if (!it->title[0]) putText(it->title, 0, sizeof it->title, "Untitled");
  if (kind != BOOKS) return;
  jsonCut(jsonFind(s, end, "format"), end, it->format, sizeof it->format);
  const char *authors = jsonFind(s, end, "authors");
  if (authors && *authors == '[') {
    while (authors < end && *authors != '{' && *authors != ']') authors++;
    if (authors < end && *authors == '{') jsonCut(jsonFind(authors, end, "name"), end, it->by, sizeof it->by);
  }
}

// The answer's objects into items, `most` of them at the most. Their number.
static int readItems(enum Kind kind, int most) {
  const char *s = answer, *from;
  int n = 0;
  for (; n < most && (from = nextEntry(&s)); n++) readItem(kind, from, s, &items[itemCount + n]);
  return n;
}

// Asks for `per` items of a view from `first` on, a multiple of it.
static int askItems(const struct View *v, int first, int per) {
  int n = putUint(body, addBody(0, "{\"page\":"), bodyCap, (unsigned)(first / per + 1));
  n = putUint(body, addBody(n, ",\"per_page\":"), bodyCap, (unsigned)per);
  if (v->kind == BOOKS) n = addQuoted(addBody(n, ",\"sort\":"), v->sort ? v->sort : "added_at-desc");
  if (v->list) n = addQuoted(addBody(n, ",\"list\":"), v->list);
  if (v->shelf) n = putUint(body, addBody(n, ",\"bookshelf_id\":"), bodyCap, v->shelf);
  if (v->query) n = addQuoted(addBody(n, ",\"query\":"), v->query);
  replyCap = LIBRARY_REPLY;
  const int status = call(v->kind == BOOKS ? "/api/user/books/search" : "/api/user/bookshelves/search", addBody(n, "}"));
  replyCap = sizeof reply;
  return status;
}

// One screen of a view: `want` items (a power of two) from page * want on. A
// book's entry carries its description, so how many fit in memory is only known
// by trying: after one that does not, half as many are asked for at a time.
static int loadItems(const struct View *v, int page, int want) {
  int retried = 0;
  itemCount = 0;
  if (batch > want) batch = want;
  if (batch == 1) batch = 2;  // one long entry does not slow down the rest
  while (itemCount < want) {
    const int status = askItems(v, page * want + itemCount, batch);
    if ((status == DSN_ERR_TOO_BIG || (status == DSN_ERR_IO && !retried)) && batch > 1) {
      retried = status == DSN_ERR_IO;  // an X4 may lack the memory for an answer that would fit here
      batch /= 2;
      continue;
    }
    if (status == DSN_ERR_TOO_BIG) {
      struct Item *it = &items[itemCount++];
      it->id = 0;
      it->have = 0;
      it->by[0] = it->format[0] = 0;
      putText(it->title, 0, sizeof it->title, "(too much detail to show)");
      continue;
    }
    if (status != 200) return status;
    const int got = readItems(v->kind, batch);
    itemCount += got;
    if (got < batch) break;
  }
  if (v->kind == BOOKS) {
    char path[PATH_CAP];
    for (int i = 0; i < itemCount; i++) items[i].have = items[i].id && findCopy(&items[i], path, sizeof path);
  }
  return 200;
}

// ---- screens ----

// An EPUB is a ZIP: cut short, it lacks the record that ends one.
static int wholeZip(const char *path, int size) {
  const int n = imin(size, (int)sizeof object), from = size - n;
  if (n < 22 || dsn_fs_read_at(path, slen(path), (unsigned)from, object, n) != n) return 0;
  for (int i = n - 22; i >= 0; i--)
    if (object[i] == 'P' && object[i + 1] == 'K' && object[i + 2] == 5 && object[i + 3] == 6) return 1;
  return 0;
}

// The book's file to dest. The bytes, or a DSN_ERR_*, or an HTTP status negated
// and 1000 less, so that the two cannot be mistaken.
#define HTTP_ERROR(status) (-1000 - (status))
static int fetchBook(const struct Item *it, const char *dest) {
  char path[80];
  bookUrl(path, sizeof path, "/api/user/books/", it->id, "/download");
  const int status = call(path, addBody(0, "{}"));
  if (status < 0) return status;
  if (status != 200) return HTTP_ERROR(status);
  // The link is signed, and long: it is decoded next to the answer it came in.
  char *const request = shared.more;
  const int n = jsonString(jsonFind(answer, answerEnd, "url"), answerEnd, request + 4, sizeof shared.more - 4);
  if (n <= 0) return HTTP_ERROR(500);
  request[0] = 'G', request[1] = 'E', request[2] = 'T', request[3] = ' ';
#ifdef LOG_REQUESTS
  logRequest("fetch ", dest, slen(dest));
#endif
  return dsn_fetch_to_sd(request, n + 4, dest, slen(dest));
}

static void besides(char *out, const char *path, const char *after) { putText(out, putText(out, 0, PATH_CAP, path), PATH_CAP, after); }

// The book in place of the copy at `path`, which stays until the new one is whole.
static int replaceBook(const char *path, const char *fresh) {
  char old[PATH_CAP];
  besides(old, path, ".old");
  dsn_fs_delete(old, slen(old));
  if (dsn_fs_rename(path, slen(path), old, slen(old)) < 0) return 0;
  if (dsn_fs_rename(fresh, slen(fresh), path, slen(path)) < 0) {
    dsn_fs_rename(old, slen(old), path, slen(path));
    return 0;
  }
  dsn_fs_delete(old, slen(old));
  return 1;
}

// 1: the book is on the card, at path, where a copy already was if `again`.
static int download(const struct Item *it, char *path, int cap, int again) {
  enum Folder folder = (enum Folder)settings.folder;
  char fresh[PATH_CAP];
  int got = DSN_ERR_IO;
  message(it->title, "Downloading from BookFusion... A large book can take a few minutes. Press Back to stop.");
  drawHints("Stop\n", 0);
  dsn_refresh();
  for (int attempt = 0; attempt < 3; attempt++) {
    if (!again) {
      bookPath(it, folder, settings.author, 0, path, cap);
      // Another book of that title stays what it is.
      if (fileExists(path) && bookId(path) != it->id) bookPath(it, folder, settings.author, 1, path, cap);
    }
    besides(fresh, path, again ? ".new" : "");
    got = fetchBook(it, fresh);
    if (got > 0 && wholeZip(fresh, got)) break;
    if (got > 0) {
      dsn_fs_delete(fresh, slen(fresh));
      got = DSN_ERR_FORMAT;
    } else if (got != DSN_ERR_IO) {
      break;
    } else if (folder != FOLDER_ROOT && !again) {
      int slash = slen(path);
      while (slash > 1 && path[slash - 1] != '/') slash--;
      // No such folder, and a firmware that does not make it.
      if (dsn_fs_list(path, slash - 1, object, sizeof object) == DSN_ERR_IO) folder = FOLDER_ROOT;
    }
  }
  if (got > 0 && again && !replaceBook(path, fresh)) {
    dsn_fs_delete(fresh, slen(fresh));
    pause(it->title, "The new copy could not take the old one's place, so the old one stays. This may need a newer CrossPoint.");
    return 0;
  }
  if (got > 0) {
    rememberCopy(it->id, path);
    if (!writeId(it->id, path))
      pause(it->title, "The book is on the card, but its BookFusion id could not be saved, so it will not sync. Is the card full?");
    return 1;
  }
  if (got == DSN_ERR_CANCELLED) {
    pause(it->title, "Stopped. Nothing was kept.");  // takes the Back that stopped it
    return 0;
  }
  const int status = got <= -1000 ? -1000 - got : got;
  if (status == 401) failed(status);
  pause(it->title, status == DSN_ERR_INVALID  ? "This CrossPoint cannot use BookFusion's download links yet. It needs a newer version."
                   : status == DSN_ERR_FORMAT ? "The book arrived incomplete. Try again."
                   : status == DSN_ERR_IO     ? "The download failed. Check the Wi-Fi and the space on the card, then try again."
                   : status == 403 || status == 404 || status == DSN_ERR_DENIED ? "BookFusion does not offer this book for download."
                                                                                : problem(status));
  return 0;
}

static int isEpubFormat(const char *f) {
  return !f[0] || ((f[0] | 32) == 'e' && (f[1] | 32) == 'p' && (f[2] | 32) == 'u' && (f[3] | 32) == 'b');
}

// The book's cover from BookFusion, in the sizes the reader has made so far.
// BookFusion has no request for one book: its entry is asked for where it was.
static void refreshCover(const struct View *v, int position, const struct Item *it, const char *book) {
  char image[128], folder[48], url[1024], text[4];
  int imageLen = dsn_config_path("cover.jpg", image, sizeof image);
  message(it->title, "Getting the cover from BookFusion...");
  dsn_refresh();
  const int status = askItems(v, position, 1);
  const char *s = answer, *const from = status == 200 ? nextEntry(&s) : 0;
  if (status != 200 && status != DSN_ERR_TOO_BIG) {
    failed(status);
    pause(it->title, problem(status));
    return;
  }
  if (!from || jsonUint(jsonFind(from, s, "id"), s) != it->id) {
    pause(it->title, "BookFusion's list has changed. Go back and open the book again.");
    return;
  }
  const char *const cover = jsonFind(from, s, "cover");
  if (!cover || *cover != '{' || jsonString(jsonFind(cover, s, "url"), s, url + 4, sizeof url - 4) <= 0) {
    pause(it->title, "BookFusion has no cover for this book.");
    return;
  }
  url[0] = 'G', url[1] = 'E', url[2] = 'T', url[3] = ' ';
#ifdef LOG_REQUESTS
  logRequest("fetch ", image, slen(image));
#endif
  if (imageLen <= 0 || dsn_fetch_to_sd(url, slen(url), image, imageLen) <= 0) {
    pause(it->title, "The cover could not be downloaded.");
    return;
  }
  // The reader goes by the name to tell the two kinds apart.
  if (dsn_fs_read_at(image, imageLen, 0, text, 4) == 4 && text[1] == 'P' && text[2] == 'N' && text[3] == 'G') {
    char png[128];
    const int len = dsn_config_path("cover.png", png, sizeof png);
    dsn_fs_delete(png, len);
    if (dsn_fs_rename(image, imageLen, png, len) >= 0) imageLen = putText(image, 0, sizeof image, png);
  }
  int made = 0, wrong = 0;
  const int n = putUint(folder, putText(folder, 0, sizeof folder, "/.crosspoint/epub_"), sizeof folder, stdHash(book, slen(book)));
  const int listed = dsn_fs_list(folder, n, object, sizeof object - 1);
  object[iclamp(listed, 0, sizeof object - 1)] = 0;
  for (const char *p = object; *p; p++) {
    static const char start[] = "thumb_";
    int at = 0;
    while (start[at] && p[at] == start[at]) at++;
    if (!start[at]) {
      const unsigned height = jsonUint(p + at, object + sizeof object);
      char thumb[80];
      const int len = putText(thumb, putUint(thumb, putText(thumb, putText(thumb, 0, sizeof thumb, folder), sizeof thumb, "/thumb_"),
                                             sizeof thumb, height), sizeof thumb, ".bmp");
      while (*p && *p != '\n') p++;
      // Those of a size of its own ("thumb_200x300.bmp") keep the old cover.
      if (fileExists(thumb) && height >= 16 && height <= 1000) {
        if (dsn_image_convert(image, imageLen, thumb, len, (int)height) == 0) made++;
        else wrong++;
      }
    }
    while (*p && *p != '\n') p++;
    if (!*p) break;
  }
  dsn_fs_delete(image, imageLen);
  pause(it->title, made    ? "The cover was replaced."
                   : wrong ? "The cover could not be turned into a picture this reader can draw."
                           : "The reader has drawn no cover of this book yet. Show it on the home screen once, then try again.");
}

// Links a book that is already on the card: one opened lately, without an id.
static int linkCopy(const struct Item *it) {
  static const char *labels[8];
  const char *paths[8];
  char *const kept = shared.more;
  int count = 0, used = 0;
  for (int page = 0; page < 8 && count < 8; page++) {
    const int n = dsn_recent_shelf((unsigned)page * SCAN_PAGE, SCAN_PAGE, reply, sizeof reply - 1);
    if (n <= 0) break;
    reply[n] = 0;
    for (char *p = reply; *p && count < 8;) {
      char *const path = p, *title = 0;
      for (; *p && *p != '\n'; p++)
        if (*p == '\t') {
          *p = 0;
          if (!title) title = p + 1;
        }
      if (*p) *p++ = 0;
      if (!isEpub(path) || slen(path) >= PATH_CAP - 8 || bookId(path) || !fileExists(path)) continue;
      if (used + slen(path) + (title ? slen(title) : 0) + 2 > (int)sizeof shared.more) break;
      paths[count] = kept + used;
      used = putText(kept, used, sizeof shared.more, path) + 1;
      labels[count] = title && title[0] ? kept + used : paths[count];
      if (title && title[0]) used = putText(kept, used, sizeof shared.more, title) + 1;
      count++;
    }
  }
  if (!count) {
    pause(it->title, "None of the books you opened lately can be linked. Open your copy once, then come back.");
    return 0;
  }
  const int at = choose("Which one is it?", "These are the books you opened lately. The one you choose then syncs as this one.", labels, count);
  if (at < 0) return 0;
  if (!writeId(it->id, paths[at])) {
    pause(it->title, "Could not save this to the card.");
    return 0;
  }
  rememberCopy(it->id, paths[at]);
  return 1;
}

static void openItem(const struct View *v, int position, struct Item *it) {
  static const char *const missing[] = {"Download", "It is already on this reader"};
  static const char *const have[] = {"Read now", "Refresh the cover", "Download again", "Unlink from BookFusion"};
  static const char *const done[] = {"Read now", "Back to the library"};
  static const char *const sure[] = {"Download", "Not now"};
  char path[PATH_CAP], text[120];
  if (!it->id) return;
  if (!isEpubFormat(it->format)) {
    pause(it->title, "This one is not an EPUB, and only EPUBs can be downloaded here.");
    return;
  }
  for (;;) {
    it->have = findCopy(it, path, sizeof path);
    int n = putText(text, 0, sizeof text, it->have ? "On this reader." : it->by);
    if (!it->have && it->size) {
      // In tenths of a megabyte, rounded.
      const unsigned tenths = (it->size / 1024 * 10 + 512) / 1024;
      n = putUint(text, n ? putText(text, n, sizeof text, "\n") : 0, sizeof text, tenths / 10);
      n = putUint(text, putText(text, n, sizeof text, "."), sizeof text, tenths % 10);
      putText(text, n, sizeof text, " MB");
    }
    const int at = choose(it->title, text, it->have ? have : missing, it->have ? 4 : 2);
    if (at < 0) return;
    if (!it->have && at == 1) {
      if (linkCopy(it)) pause(it->title, "Linked. Its place, bookmarks and highlights now sync.");
      continue;
    }
    if (it->have && at == 0) {
      dsn_open_book(path, slen(path));
      return;
    }
    if (it->have && at == 1) {
      refreshCover(v, position, it, path);
      if (!token[0]) return;
      continue;
    }
    if (it->have && at == 3) {
      if (writeId(0, path)) rememberCopy(it->id, 0);
      else pause(it->title, "Could not save this to the card.");
      continue;
    }
    if (it->size > BIG &&
        choose(it->title, "This is a large book. It can take long to download, and may be slow to open on this reader.", sure, 2) != 0)
      continue;
    if (!download(it, path, sizeof path, it->have)) {
      if (!token[0]) return;
      continue;
    }
    it->have = 1;
    if (choose(it->title, "Downloaded. Your place syncs once you have opened it.", done, 2) == 0) dsn_open_book(path, slen(path));
    return;
  }
}

static void drawItems(const struct View *v, int page, int more, int selected, int rowH) {
  char text[24];
  int y = header(v->title);
  rowsShown = 0;
  for (int i = 0; i < itemCount; i++, y += rowH) {
    const struct Item *it = &items[i];
    const int on = selected == i, ink = on ? DSN_TEXT_INVERTED : 0, x = 2 * pad, w = screenW - 4 * pad;
    if (on) dsn_fill_round(pad, y, screenW - 2 * pad, rowH, DSN_BLACK, 8, DSN_CORNERS_ALL);
    if (v->kind == SHELVES) {
      line(x, y + (rowH - lineBody) / 2, w, it->title, DSN_FONT_BODY, DSN_ALIGN_LEFT, ink);
    } else {
      line(x, y + pad / 2, w, it->title, DSN_FONT_BODY, DSN_ALIGN_LEFT, ink);
      line(x, y + pad / 2 + lineBody, w * 2 / 3, it->by, DSN_FONT_SMALL, DSN_ALIGN_LEFT, ink);
      line(x + w * 2 / 3, y + pad / 2 + lineBody, w - w * 2 / 3, it->have ? "On this reader" : isEpubFormat(it->format) ? "" : it->format,
           DSN_FONT_SMALL, DSN_ALIGN_RIGHT, ink);
    }
    rowIndex[rowsShown] = i;
    rows[rowsShown++] = (struct Rect){pad, y, screenW - 2 * pad, rowH};
  }
  y += pad / 2;
  if (more) y = option(itemCount, y, "Next page", selected == itemCount);
  putUint(text, putText(text, 0, sizeof text, "Page "), sizeof text, (unsigned)page + 1);
  if (more || page) line(pad, y, screenW - 2 * pad, text, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  drawHints(selected == itemCount || v->kind == SHELVES || items[selected].have ? "Back\nOpen" : "Back\nGet", 0);
}

static void browse(const struct View *v) {
  int page = 0, at = 0, loaded = -1, more = 0;
  const int rowH = lineBody + lineSmall + pad;
  const int room = (screenH - hintH - (pad + lineTitle + pad / 2 + pad) - (lineBody + 2 * pad) - lineSmall) / rowH;
  const int want = room >= 8 ? 8 : room >= 4 ? 4 : 2;
  for (;;) {
    if (loaded != page) {
      message(v->title, "Loading...");
      dsn_refresh();
      const int status = loadItems(v, page, want);
      if (status != 200) {
        failed(status);
        pause(v->title, problem(status));
        return;
      }
      if (!itemCount && page) {  // the page before ended exactly at the last one
        pause(v->title, "That was the last page.");
        page--, at = 0;
        continue;
      }
      if (!itemCount) {
        pause(v->title, v->query ? "Nothing found." : v->kind == SHELVES ? "You have no shelves of your own on BookFusion." : "Nothing here yet.");
        return;
      }
      loaded = page;
      more = itemCount == want;
      at = at < 0 ? itemCount - 1 : 0;
    }
    drawItems(v, page, more, at, rowH);
    dsn_refresh();
    const unsigned e = dsn_wait_event();
    const int last = itemCount - 1 + more;
    int run = 0, turn = 0;
    switch (DSN_EV_TYPE(e)) {
      case DSN_EV_BACK: return;
      case DSN_EV_PREV:
        if (isSideways(e)) turn = -1;
        else if (at) at--;
        else if (page) page--, at = -1;
        break;
      case DSN_EV_NEXT:
        if (isSideways(e)) turn = 1;
        else at = at < last ? at + 1 : more ? last : 0;
        break;
      case DSN_EV_SWIPE_UP:
      case DSN_EV_SWIPE_LEFT: turn = 1; break;
      case DSN_EV_SWIPE_DOWN:
      case DSN_EV_SWIPE_RIGHT: turn = -1; break;
      case DSN_EV_CONFIRM: run = 1; break;
      case DSN_EV_TAP: {
        const int hit = rowAt(DSN_EV_X(e), DSN_EV_Y(e));
        if (hit >= 0) at = hit, run = 1;
        break;
      }
    }
    if (run && at == itemCount) turn = 1, run = 0;
    if (turn > 0 && more) page++, at = 0;
    if (turn < 0 && page) page--, at = 0;
    if (!run) continue;
    if (v->kind == BOOKS) {
      openItem(v, page * want + at, &items[at]);
      if (!token[0]) return;
    } else {
      char title[sizeof items[0].title];
      putText(title, 0, sizeof title, items[at].title);
      const struct View shelf = {BOOKS, title, 0, 0, items[at].id, 0};
      browse(&shelf);
      if (!token[0]) return;
      loaded = -1;  // its books took the place of the shelves
      at = 0;
    }
  }
}

static void library(void) {
  static const struct View lists[] = {
      {BOOKS, "All books", 0, 0, 0, 0},
      {BOOKS, "Currently reading", "currently_reading", "last_read_at-desc", 0, 0},
      {BOOKS, "Favorites", "favorites", 0, 0, 0},
      {BOOKS, "Plan to read", "planned_to_read", 0, 0, 0},
      {BOOKS, "Completed", "completed", 0, 0, 0},
      {SHELVES, "My shelves", 0, 0, 0, 0},
  };
  static const char *const labels[] = {"Search",       "All books", "Currently reading", "Favorites",
                                       "Plan to read", "Completed", "My shelves"};
  if (!ready()) return;
  while (token[0]) {
    const int at = choose("My library", "", labels, 7);
    if (at < 0) return;
    if (at) {
      browse(&lists[at - 1]);
      continue;
    }
    char query[80];
    static const char prompt[] = "Search BookFusion";
    const int n = dsn_text_input(prompt, sizeof prompt - 1, query, sizeof query);
    if (n <= 0 || n >= (int)sizeof query) continue;
    query[n] = 0;
    const struct View found = {BOOKS, query, 0, 0, 0, query};
    browse(&found);
  }
}
