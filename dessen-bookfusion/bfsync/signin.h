// Signing in. Part of bfsync.c.

// https://bookfusion.com/device as a QR code, a row of 25 modules a number, the
// leftmost the lowest bit. BookFusion's own answer names a longer address.
#define QR_SIDE 25
static void drawQr(int x, int y, int cell) {
  static const unsigned qr[QR_SIDE] = {0x1fc5d7f, 0x1050641, 0x174245d, 0x175f05d, 0x175625d, 0x1046c41, 0x1fd557f,
                                       0x0007d00, 0x105565b, 0x0f8ca3b, 0x121ed6f, 0x1e1df95, 0x10c9278, 0x091c8bb,
                                       0x1f2d143, 0x16a0e15, 0x0dfa9ed, 0x0d1a100, 0x115287f, 0x191a641, 0x09f935d,
                                       0x186695d, 0x1f23c5d, 0x1da4f41, 0x1211d7f};
  for (int row = 0; row < QR_SIDE; row++)
    for (int at = 0; at < QR_SIDE; at++) {
      int run = 0;
      while (at + run < QR_SIDE && qr[row] >> (at + run) & 1) run++;
      if (run) dsn_fill(x + at * cell, y + row * cell, run * cell, cell, DSN_BLACK);
      at += run;
    }
}

// The device-code sign-in: the code is approved on a phone or computer. An app
// has no timer, so the reader says when that is done.
static int signIn(void) {
  char *const code = object;  // call() leaves it alone
  char user[32];
  if (!connect()) return 0;
  message("Sign in", "Asking BookFusion for a code...");
  dsn_refresh();
  token[0] = 0;
  const int status = call("/api/user/auth/device", addBody(0, "{\"client_id\":\"koreader\"}"));
  if (status != 200 || jsonString(jsonFind(answer, answerEnd, "device_code"), answerEnd, code, 512) <= 0 ||
      jsonString(jsonFind(answer, answerEnd, "user_code"), answerEnd, user, sizeof user) <= 0) {
    message("Sign in", problem(status == 401 || status == 403 ? 500 : status));
    drawHints("Back\nOK", 0);
    dsn_refresh();
    dsn_wait_event();
    return 0;
  }
  const char *note = "";
  for (;;) {
    int y = header("Sign in to BookFusion");
    // The code beside the text, or above it on a tall screen.
    const int wide = screenW > screenH, cell = imax(3, imin(screenW, screenH) / 70), side = QR_SIDE * cell;
    const int x = wide ? pad : (screenW - side) / 2, w = wide ? screenW - side - 4 * pad : screenW - 2 * pad;
    drawQr(wide ? screenW - side - pad : x, y + pad, cell);
    y += wide ? pad : side + 2 * pad;
    line(pad, y, w, "Scan this with your phone, or open", DSN_FONT_BODY, DSN_ALIGN_LEFT, 0);
    line(pad, y += lineBody, w, "bookfusion.com/device", DSN_FONT_BODY, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
    line(pad, y += lineBody + pad, w, "and enter this code:", DSN_FONT_BODY, DSN_ALIGN_LEFT, 0);
    line(pad, y += lineBody + pad, w, user, DSN_FONT_TITLE, DSN_ALIGN_CENTER, DSN_TEXT_BOLD);
    if (wide) y = imax(y, pad + lineTitle + pad / 2 + 2 * pad + side - lineTitle);
    y += lineTitle + pad;
    rowsShown = 0;
    y = option(0, y, "I have entered it", 1);
    line(pad, y, screenW - 2 * pad, note, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
    drawHints("Back\nDone", 0);
    dsn_refresh();
    const unsigned e = dsn_wait_event();
    if (DSN_EV_TYPE(e) == DSN_EV_BACK) return 0;
    if (DSN_EV_TYPE(e) != DSN_EV_CONFIRM && (DSN_EV_TYPE(e) != DSN_EV_TAP || rowAt(DSN_EV_X(e), DSN_EV_Y(e)) < 0)) continue;
    const int n = addBody(0, "{\"grant_type\":\"urn:ietf:params:oauth:grant-type:device_code\",\"client_id\":\"koreader\",\"device_code\":");
    const int got = call("/api/user/auth/token", addBody(addQuoted(n, code), "}"));
    char error[40];
    if (got == 200 && jsonString(jsonFind(answer, answerEnd, "access_token"), answerEnd, token, sizeof token) > 0) {
      saveToken();
      return 1;
    }
    token[0] = 0;
    jsonString(jsonFind(answer, answerEnd, "error"), answerEnd, error, sizeof error);
    // "expired_token", "access_denied"; anything else means not approved yet.
    if (error[0] == 'e' || (error[0] == 'a' && error[1] == 'c')) return signIn();
    note = got < 0 ? "Could not reach BookFusion. Try again." : "Not approved yet. Finish there, then press Done.";
  }
}
static int ready(void) { return (token[0] || signIn()) && connect(); }
