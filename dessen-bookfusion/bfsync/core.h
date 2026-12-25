// What the BookFusion app's two programs share: the sign-in, requests, settings
// and drawing. bfsync.c is the app and its library; sync.c syncs one book.
#pragma once
#include "book.h"
#ifdef LOG_REQUESTS
#include "../tests/log_requests.h"
#endif

#define API "https://www.bookfusion.com"
#define SCAN_PAGE 5  // books whose records fit in reply

static char token[1024];
#ifdef SYNC
#define head object  // which holds nothing that is needed after a request
#else
static char head[1400];
#endif

// An answer is 4 bytes, then its body. A long one runs on from front into the
// rest, which holds something else between requests.
#define PAGE_ITEMS 8
struct Item {
  unsigned id, size;
  int have;  // on the card
  char title[100], by[56], format[8];
};
static _Alignas(4) struct {
  char front[6148];
#ifdef SYNC
  char strings[4104];
#else
  union {
    char strings[5500];
    struct {
      char more[4104];
      struct Item list[PAGE_ITEMS];
    };
  };
#endif
} shared;
#define reply shared.front
#define names shared.strings
#define items shared.list
static int replyCap = sizeof reply;
// The body of the next request.
#ifdef SYNC
#define BODY 3080  // with a highlight's text in it; what is left of names is sendClips()'s
static char *body = names;
static int bodyCap = BODY;
#else
static char body[1400];
enum { bodyCap = sizeof body };
#endif
static char object[2048];
static int screenW, screenH, hintH, pad, lineBody, lineSmall, lineTitle;
static int online;

// ---- small things ----

static int addBody(int n, const char *s) { return putText(body, n, bodyCap, s); }
// s as a JSON string, quotes included.
static int addQuoted(int n, const char *s) {
  static const char hex[] = "0123456789abcdef";
  n = addBody(n, "\"");
  for (; *s && n + 8 < bodyCap; s++) {
    const unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') body[n++] = '\\';
    if (c < 0x20) {
      n = addBody(n, "\\u00");
      body[n++] = hex[c >> 4];
      body[n++] = hex[c & 15];
    } else {
      body[n++] = (char)c;
    }
  }
  return addBody(n, "\"");
}

// ---- files of the app's own ----

// "<name><id>.txt" in the app's folder, or "<name>.txt" for an id of 0.
static int ownFile(const char *name, unsigned id, char *path, int cap) {
  char file[32];
  int n = putText(file, 0, sizeof file, name);
  if (id) n = putUint(file, n, sizeof file, id);
  putText(file, n, sizeof file, ".txt");
  return dsn_config_path(file, path, cap);
}

// What the Settings screen and the web page change.
enum Folder { FOLDER_ROOT, FOLDER_AUTHOR, FOLDER_BOOKFUSION, FOLDER_BOOKFUSION_AUTHOR, FOLDERS };
static struct {
  int highlights, time;  // whether they sync
  int folder;            // where downloads go
  int author;            // in their file names, after the title
  int triggers;          // how device.json was last written, 0 for never: see loadTriggers()
} settings = {1, 1, FOLDER_BOOKFUSION, 0, 0};
static int *const settingAt[] = {&settings.highlights, &settings.time, &settings.folder, &settings.author, &settings.triggers};
static const char *const settingName[] = {"highlights", "time", "folder", "author", "triggers"};
#define SETTINGS 5
static void loadSettings(void) {
  char path[128];
  const int len = dsn_config_path("settings.json", path, sizeof path);
  const int n = len > 0 ? dsn_fs_read(path, len, object, sizeof object) : 0;
  for (int i = 0; n > 0 && i < SETTINGS; i++) {
    const char *const v = jsonFind(object, object + n, settingName[i]);
    if (v && *v >= '0' && *v <= '9') *settingAt[i] = imin((int)jsonUint(v, object + n), i == 2 ? FOLDERS - 1 : 1);
  }
}
static inline int saveSettings(void) {
  char path[128];
  const int len = dsn_config_path("settings.json", path, sizeof path);
  int n = 0;
  for (int i = 0; i < SETTINGS; i++) {
    n = addBody(addQuoted(addBody(n, i ? "," : "{"), settingName[i]), ":");
    n = putUint(body, n, bodyCap, (unsigned)*settingAt[i]);
  }
  return len > 0 && dsn_fs_write(path, len, body, addBody(n, "}")) >= 0;
}

enum Note { NOTE_NONE, NOTE_SAME, NOTE_SENT, NOTE_MOVED, NOTE_ASK, NOTE_UNOPENED, NOTE_FAILED };
// How the two programs call each other: the path of the book to sync, then its id
// and the note of what came of it.
#define BOOK_FILE "sync-book.txt"
#define DONE_FILE "synced.txt"

// What can start the app: the firmware's events, as device.json asks for them.
enum Trigger { ON_CLOSE, ON_SLEEP, ON_OPEN, ON_PROGRESS, ON_MENU, TRIGGERS };
static const char *const eventName[] = {"reader.exit", "sleep.enter", "reader.opening", "reader.progress", "reader.sync"};
static const char *const triggerText[] = {"When I close a book", "When the reader sleeps", "When I open a book", "While I read",
                                          "Sync Progress in the book's menu"};
static const char *const everyText[] = {"every chapter", "every 5%", "every 10%"};
static const unsigned char everyValue[] = {0, 5, 10};

// ---- BookFusion ----

static void saveToken(void) {
  char path[128];
  const int len = dsn_config_path("token.json", path, sizeof path);
  int n = addQuoted(addBody(0, "{\"token\":"), token);
  n = addBody(n, "}");
  if (len > 0) dsn_fs_write(path, len, body, n);
}
static int loadToken(void) {
  static const char *const other[] = {"/.crosspoint/plugins/bookfusion/token.json", "/plugins/bookfusion/token.json",
                                      "/.plugins/bookfusion/token.json"};
  char path[128];
  // Our own sign-in, else the BookFusion plugin's.
  for (int i = -1; i < 3; i++) {
    const int len = i < 0 ? dsn_config_path("token.json", path, sizeof path) : putText(path, 0, sizeof path, other[i]);
    const int n = len > 0 ? dsn_fs_read(path, len, object, sizeof object) : 0;
    // Our own file without a token: signed out here, whatever that plugin has.
    if (i < 0 && n > 0 && jsonString(jsonFind(object, object + n, "token"), object + n, token, sizeof token) == 0) return 0;
    if (n > 0 && jsonString(jsonFind(object, object + n, "token"), object + n, token, sizeof token) > 0) {
      if (i >= 0) saveToken();  // so that plugin can be deleted
      return 1;
    }
  }
  return 0;
}

// One request. Returns the HTTP status, or a DSN_ERR_*; the answer is at
// answer, answerEnd. bodyLen < 0: without a body.
static const char *const answer = reply + 4;
static const char *answerEnd = reply + 4;
static int request(const char *method, const char *path, int bodyLen) {
  char url[160];
  putText(url, putText(url, 0, sizeof url, API), sizeof url, path);
  answerEnd = answer;
  int n = dsn__request_put(head, sizeof head, dsn__request_put(head, sizeof head, 0, method, ' '), url, '\n');
  n = dsn_request_header(head, sizeof head, n, "Accept", "application/json; api_version=10");
  if (bodyLen >= 0) n = dsn_request_header(head, sizeof head, n, "Content-Type", "application/json");
  if (token[0]) n = dsn__request_put(head, sizeof head, dsn__request_put(head, sizeof head, n, "Authorization:Bearer", ' '), token, '\n');
  if (n < 0) return n;
#ifdef LOG_REQUESTS
  if (method[0] == 'D') logRequest(method, "", 0);
  logRequest(url, body, bodyLen);
#endif
  const int got = dsn_net_request(head, n, body, imax(0, bodyLen), reply, replyCap);
  if (got < 0) return got;
  answerEnd = answer + got;
  return (unsigned char)reply[0] << 8 | (unsigned char)reply[1];
}
static int call(const char *path, int bodyLen) { return request(bodyLen < 0 ? "GET" : "POST", path, bodyLen); }
static int bookUrl(char *out, int cap, const char *before, unsigned id, const char *after) {
  return putText(out, putUint(out, putText(out, 0, cap, before), cap, id), cap, after);
}
static const char *problem(int status) {
  if (status == 401 || status == 403) return "BookFusion signed this reader out. Sign in again.";
  if (status < 0) return "Could not reach BookFusion. Try again nearer your Wi-Fi.";
  return "BookFusion could not answer. Try again later.";
}
// The next object in the answer's list from *s on: where it starts, with *s past
// its end, or 0. A list inside an object is found too.
static const char *nextEntry(const char **s) {
  const char *at = *s;
  if (at == answer)
    while (at < answerEnd && *at != '[') at++;
  while (at < answerEnd && *at != '{') at++;
  const char *const from = at;
  for (int depth = 0; at < answerEnd;) {
    if (*at == '"') {
      at = skipString(at, answerEnd);
      continue;
    }
    if (*at == '{' || *at == '[') depth++;
    if ((*at == '}' || *at == ']') && --depth == 0) return *s = at + 1, from;
    at++;
  }
  *s = answerEnd;
  return 0;
}

// The id in a book's sidecar, 0 when it has none. Overwrites object.
static unsigned bookId(const char *path) {
  char file[DSN_BOOK_PATH_MAX + 16];
  const int len = putText(file, putText(file, 0, sizeof file, path), sizeof file, ".meta.json");
  const int n = dsn_fs_read(file, len, object, sizeof object);
  return n > 0 ? jsonUint(jsonFind(object, object + n, "bookfusion_id"), object + n) : 0;
}

static int isEpub(const char *path) {
  const int n = slen(path);
  static const char ext[] = ".epub";
  for (int i = 0; i < 5; i++)
    if (n < 5 || (path[n - 5 + i] | (i ? 32 : 0)) != ext[i]) return 0;
  return 1;
}
static inline int same(const char *a, const char *b) {
  while (*a && *a == *b) a++, b++;
  return *a == *b;
}

// ---- drawing ----

static int fit(const char *s, int w, int font, int flags) {  // how much of s fits in w
  int n = slen(s);
  while (n > 0 && textWidth(s, n, font, flags) > w) {
    n--;
    while (n > 0 && (s[n] & 0xc0) == 0x80) n--;
  }
  return n;
}
static void line(int x, int y, int w, const char *s, int font, int align, int flags) {
  char cut[160];
  int n = fit(s, w, font, flags);
  if (s[n]) {
    n = fit(s, w - textWidth("...", 3, font, flags), font, flags);
    n = imin(n, (int)sizeof cut - 4);
    for (int i = 0; i < n; i++) cut[i] = s[i];
    n = putText(cut, n, sizeof cut, "...");
    s = cut;
  }
  dsn_text_box(x, y, w, dsn_line_height(font), s, n, font, align, 1, flags);
}
static int header(const char *title) {
  dsn_clear();
  line(pad, pad, screenW - 2 * pad, title, DSN_FONT_TITLE, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
  const int y = pad + lineTitle + pad / 2;
  dsn_fill(pad, y, screenW - 2 * pad, 2, DSN_BLACK);
  return y + pad;
}
static void message(const char *title, const char *text) {
  const int y = header(title);
  dsn_text_box(pad, y + pad, screenW - 2 * pad, screenH - hintH - y - 2 * pad, text, slen(text), DSN_FONT_BODY,
               DSN_ALIGN_LEFT, 20, 0);
}

#define MAX_ROWS 10
static struct Rect rows[MAX_ROWS];  // what a tap can hit
static int rowIndex[MAX_ROWS], rowsShown;
static int rowAt(int x, int y) {
  for (int i = 0; i < rowsShown; i++)
    if (contains(rows[i], x, y)) return rowIndex[i];
  return -1;
}
static int option(int i, int y, const char *label, int selected) {
  const struct Rect r = {pad, y, screenW - 2 * pad, lineBody + pad};
  if (selected) dsn_fill_round(r.x, r.y, r.w, r.h, DSN_BLACK, 8, DSN_CORNERS_ALL);
  else dsn_stroke(r.x, r.y, r.w, r.h, DSN_BLACK, 1, 8, DSN_CORNERS_ALL);
  line(r.x + pad, r.y + pad / 2, r.w - 2 * pad, label, DSN_FONT_BODY, DSN_ALIGN_LEFT, selected ? DSN_TEXT_INVERTED : 0);
  rowIndex[rowsShown] = i;
  rows[rowsShown++] = r;
  return y + r.h + pad / 2;
}

// Waits until the reader has read it.
static inline unsigned pause(const char *title, const char *text) {
  message(title, text);
  drawHints("Back\nOK", 0);
  dsn_refresh();
  return DSN_EV_TYPE(dsn_wait_event());
}

// Moves among `count` options by one event. 1: the one at *at was chosen; -1: Back.
static int pick(unsigned e, int *at, int count) {
  switch (DSN_EV_TYPE(e)) {
    case DSN_EV_BACK: return -1;
    case DSN_EV_PREV: *at = (*at + count - 1) % count; isSideways(e); break;
    case DSN_EV_NEXT: *at = (*at + 1) % count; isSideways(e); break;
    case DSN_EV_CONFIRM: return 1;
    case DSN_EV_TAP: {
      const int hit = rowAt(DSN_EV_X(e), DSN_EV_Y(e));
      if (hit >= 0) return *at = hit, 1;
      break;
    }
  }
  return 0;
}

// A list of options under some text. The one chosen, or -1.
static inline int choose(const char *title, const char *text, const char *const *labels, int count) {
  for (int at = 0;;) {
    int y = header(title);
    if (text[0]) {
      const int h = 4 * lineBody;
      dsn_text_box(pad, y, screenW - 2 * pad, h, text, slen(text), DSN_FONT_BODY, DSN_ALIGN_LEFT, 4, 0);
      y += h + pad;
    }
    // A screenful at a time of a list that is longer.
    const int fits = iclamp((screenH - hintH - y) / (lineBody + pad + pad / 2), 1, MAX_ROWS);
    rowsShown = 0;
    for (int i = at / fits * fits; i < count && rowsShown < fits; i++) y = option(i, y, labels[i], i == at);
    drawHints("Back\nSelect", 0);
    dsn_refresh();
    const int done = pick(dsn_wait_event(), &at, count);
    if (done) return done < 0 ? -1 : at;
  }
}

// ---- Wi-Fi ----

static int connect(void) {
  if (online) return 1;
  message("BookFusion", "Connecting to Wi-Fi...");
  dsn_refresh();
  if (dsn_wifi_connect() == 0) return online = 1;
  message("BookFusion",
          "Could not join Wi-Fi. This uses a network saved in CrossPoint's own settings: join one there once, then "
          "try again.");
  drawHints("Back\nOK", 0);
  dsn_refresh();
  dsn_wait_event();
  return 0;
}

// After a failed request. A refused token is dropped, so the next try signs in.
static void failed(int status) {
  if (status == 401 || status == 403) {
    char path[128];
    const int n = dsn_config_path("token.json", path, sizeof path);
    if (n > 0) dsn_fs_delete(path, n);
    token[0] = 0;
  }
  if (status < 0) online = 0;
}

static void start(void) {
#ifdef LOG_REQUESTS
  paintStack(STACK);
#endif
  dsn_device_info info;
  dsn_device(&info, sizeof info);
  screenW = dsn_screen_width();
  screenH = dsn_screen_height();
  hintH = info.hint_height;
  lineSmall = dsn_line_height(DSN_FONT_SMALL);
  lineBody = dsn_line_height(DSN_FONT_BODY);
  lineTitle = dsn_line_height(DSN_FONT_TITLE);
  pad = imax(10, imin(screenW, screenH) / 40);
  loadKeys();
  loadSettings();
  loadToken();
}

// The app's other program. Ends this one.
static void openProgram(const char *file) {
  char path[128];
  const int n = dsn_config_path(file, path, sizeof path);
  if (n > 0) dsn_open_app(path, n);
}
