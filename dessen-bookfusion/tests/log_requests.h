// Built in by tests with -include: every request's url and body, to requests.txt.
#pragma once
static char requestLog[40000];
static int requestLogLen;
// How much of the stack was ever used, to stack.txt: what start() painted and
// nothing has written over since is free.
extern char __mem_size[];
static char *stackEnd;
static int stackFree;
static inline __attribute__((always_inline)) void paintStack(int size) {
  volatile char *const sp = __builtin_frame_address(0);
  stackEnd = (char *)((unsigned long)__mem_size - (unsigned)size);
  for (volatile char *p = stackEnd; p < sp - 64; p++) *p = 0x5a;
}
static inline void checkStack(void) {
  char text[16];
  int n = 0;
  while (stackEnd && stackEnd[n] == 0x5a) n++;
  if (!stackEnd || (stackFree && n >= stackFree)) return;
  stackFree = n;
  dsn_fs_write("/stack.txt", 10, text, putUint(text, 0, sizeof text, (unsigned)n));
}
static inline unsigned testWait(void) {
  checkStack();
  return dsn_wait_event();
}
#define dsn_wait_event() testWait()
static inline void logRequest(const char *url, const char *body, int n) {
  while (*url && requestLogLen < 39990) requestLog[requestLogLen++] = *url++;
  requestLog[requestLogLen++] = n < 0 ? '<' : ' ';
  for (int i = 0; i < n && requestLogLen < 39990; i++) requestLog[requestLogLen++] = body[i];
  requestLog[requestLogLen++] = '\n';
  checkStack();
  dsn_fs_write("/requests.txt", 13, requestLog, requestLogLen);
}
// No Wi-Fi while the card has /no-wifi.
static inline int testWifi(void) {
  char b[1];
  return dsn_fs_read("/no-wifi", 8, b, 1) >= 0 ? -1 : dsn_wifi_connect();
}
#define dsn_wifi_connect() testWifi()
// The desktop answers a url with one file whatever the body asks, so a search
// ({"page":P,"per_page":N...) asks for ".../search-P-N" here. The
// highlights it is given get the answers "highlights/new-1", "-2" and so on.
static inline int testRequest(const char *request, int n, const char *body, int bodyLen, void *out, int cap) {
  static char changed[1600];
  int at = 0, lines = 0;
  for (int i = 0; i < n && at < 1500; i++) {
    // Bookmarks too: ".../new-1", and ".../sync-30" or, for what came later, "sync-more-30".
    if (request[i] == '\n' && lines == 0 && i > 16 && request[0] == 'P' && request[i - 1] == 's' && request[i - 9] == 'b' && request[i - 10] == '/' && request[i - 11] == 'r') {
      static unsigned count;
      at = putUint(changed, putText(changed, at, sizeof changed, "/new-"), sizeof changed, ++count);
    }
    if (request[i] == '\n' && lines == 0 && i > 16 && request[i - 1] == 'c' && request[i - 2] == 'n' && request[i - 3] == 'y') {
      const char *const end = body + bodyLen;
      if (jsonFind(body, end, "since")) at = putText(changed, at, sizeof changed, "-more");
      at = putUint(changed, putText(changed, at, sizeof changed, "-"), sizeof changed, jsonUint(jsonFind(body, end, "per_page"), end));
    }
    if (request[i] == '\n' && lines == 0 && i > 16 && request[0] == 'P' && request[i - 1] == 's' && request[i - 10] == 'h' && request[i - 11] == '/' && request[i - 12] == 'r') {
      static const char made[] = "/new-";
      static unsigned count;
      for (int k = 0; made[k]; k++) changed[at++] = made[k];
      at = putUint(changed, at, sizeof changed, ++count);
    }
    if (request[i] == '\n' && ++lines == 1 && request[i - 1] == 'h' && request[i - 2] == 'c')
      for (int k = 0, commas = 0; k < bodyLen && commas < 2; k++) {
        if (body[k] == ':') changed[at++] = '-';
        if (body[k] >= '0' && body[k] <= '9') changed[at++] = body[k];
        commas += body[k] == ',';
      }
    changed[at++] = request[i];
  }
  return dsn_net_request(changed, at, body, bodyLen, out, cap);
}
#define dsn_net_request testRequest
// A signed link is longer than a file name here can be: its query is checked
// for length and order, then left out.
static inline int testFetch(const char *request, int n, const char *dest, int destLen) {
  int at = 0;
  while (at < n && request[at] != '?') at++;
  char length[16];
  putUint(length, 0, sizeof length, (unsigned)n);
  logRequest(length, request + n - 12, 12);
  return dsn_fetch_to_sd(request, at, dest, destLen);
}
#define dsn_fetch_to_sd testFetch
