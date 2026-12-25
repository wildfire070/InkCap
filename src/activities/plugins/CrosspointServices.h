#pragma once
#if CROSSPOINT_DESSEN_APPS

#include <freeink/DessenServices.h>

#include <cstdint>
#include <memory>
#include <string>

class GfxRenderer;
class MappedInputManager;

// Firmware implementation of the dessen capability services: the thin adapter
// between the sandbox's syscall ABI and InkCap's own C++ APIs. It reuses what
// the firmware already has -- HalStorage, RecentBooksStore, Epub's cover
// pipeline, UITheme's button hints -- and performs no crypto or network I/O.
//
// Ported from crosspoint-reader's "feat: Adds dessen runtime for custom home
// launchers" (#4559, a7821a29), scoped to what Reading Now / Authors & Series
// actually call (no crypto, network, keygen or keyboard-text syscalls are
// implemented here -- those stay on the base class's DSN_ERR_UNAVAILABLE
// default, which is how an app feature-detects at runtime). If a future port
// of a BookFusion-style dessen app needs them, extend this class then --
// per project policy, keep InkCap's own existing BookFusion sync logic rather
// than adopting a third-party app's sync implementation wholesale.
class CrosspointServices : public dessen::Services {
 public:
  // `appName` scopes the key store (unused here); `appDir` is the plugin folder.
  CrosspointServices(std::string appName, std::string appDir);
  ~CrosspointServices() override;

  // ---- core ----
  uint32_t timeNow() override;

  // ---- storage ----
  int fsRead(const char* path, uint8_t* out, uint32_t cap) override;
  int fsReadAt(const char* path, uint32_t offset, uint8_t* out, uint32_t cap) override;
  int fsWrite(const char* path, const uint8_t* data, uint32_t n) override;
  int fsDelete(const char* path) override;
  int fsAppDir(char* out, uint32_t cap) override;

  // ---- launcher / home ----
  int recents(char* out, uint32_t cap) override;
  int recentShelf(uint32_t first, uint32_t count, char* out, uint32_t cap) override;
  int bookProgress(const char* path) override;
  int bookCover(const char* path, uint32_t height, uint8_t* out, uint32_t cap) override;

  // ---- button hints ---- the active theme's own, over the keys as the user
  // mapped them. Without a renderer (or on a touch board, or turned) none.
  void setHintContext(GfxRenderer* renderer, const MappedInputManager* input) {
    hintRenderer_ = renderer;
    hintInput_ = input;
  }
  int buttonHintsHeight() override;
  void drawButtonHints(freeink::ui::DrawTarget& target, const freeink::ui::Rect& band,
                       const char* const labels[4]) override;

  // ---- back button ---- the rect the app says its own back-arrow lives at
  // (panel pixels, already cut to the safe area). An empty rect clears it.
  // Unlike crosspoint-reader's HeaderBackTapTarget (a global singleton wired
  // into MappedInputManager's own Back translation), this stays private to
  // the app that registered it -- DessenAppActivity reads backRect() itself
  // and folds a tap inside it into the app's own Back event, so nothing in
  // the shared input-handling code changes for this port.
  int backButton(const freeink::ui::Rect& rect) override;
  struct BackRect {
    int16_t x = 0, y = 0, w = 0, h = 0;
    bool contains(int tx, int ty) const {
      return w > 0 && tx >= x && tx < x + w && ty >= y && ty < y + h;
    }
  };
  const BackRect& backRect() const { return back_; }

 private:
  static int resolve(const char* path, uint32_t maxLen = 255);  // validates an app path (already the SD path)

  std::string appName_, appDir_;
  GfxRenderer* hintRenderer_ = nullptr;
  const MappedInputManager* hintInput_ = nullptr;
  BackRect back_;
  struct ShelfOverlap;
  std::unique_ptr<ShelfOverlap> shelfOverlap_;
};

#endif  // CROSSPOINT_DESSEN_APPS
