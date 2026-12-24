#pragma once

#include <algorithm>
#include <cstdint>

#include "GlyphBlit.h"
#include "TextDarkness.h"

// Glyph rasterizer that resolves orientation, clipping and framebuffer
// addressing once per glyph instead of once per pixel. It has no dependency
// on GfxRenderer so it can be unit-tested on the host.
namespace glyphBitmap {

// Draw a whole, unclipped 1- or 2-bit glyph eight pixels at a time (GlyphBlit.h) instead of one read-modify-write
// per pixel. Left on so the fast path is exercised by default; undefine (or set to 0) to force every glyph back
// onto the scalar loop below, e.g. while bisecting a rendering regression.
#ifndef GLYPHBITMAP_USE_BYTE_BLIT
#define GLYPHBITMAP_USE_BYTE_BLIT 1
#endif

// Framebuffer plane a glyph is painted into.
enum class Plane : uint8_t { BW, GrayLSB, GrayMSB };

// Position of glyph pixel (0, 0) plus the step for one move along the glyph's
// x and y axes, all in one coordinate space. The axes must describe an
// orthogonal unit rotation: each is +/-1 on exactly one component.
struct Frame {
  int x;
  int y;
  int dxX;
  int dxY;
  int dyX;
  int dyY;
};

// Where a glyph lands in physical framebuffer space.
struct Target {
  uint8_t* buffer;  // First byte of row originY (framebuffer or strip scratch)
  int width;        // Physical panel width in pixels
  int stride;       // Bytes per physical row
  int originY;      // First physical row held by buffer
  int rows;         // Number of physical rows held by buffer
  Frame frame;      // Physical placement of the glyph
};

// Half-open rectangle in glyph-local pixel coordinates.
struct Clip {
  int left;
  int top;
  int right;
  int bottom;
};

// Narrow [start, end) on one glyph axis so that base + i * step stays within
// [lower, upper). step is +1 or -1 because the transform is orthogonal.
inline void clipAxis(int base, int step, int lower, int upper, int& start, int& end) {
  if (step > 0) {
    start = std::max(start, lower - base);
    end = std::min(end, upper - base);
  } else {
    start = std::max(start, base - upper + 1);
    end = std::min(end, base - lower + 1);
  }
}

// Narrow a glyph-local clip so every kept pixel maps inside the half-open
// rectangle [left, right) x [top, bottom) of the space frame is expressed in.
// Which glyph axis runs along that space's x depends on the rotation:
// dxX != 0 means glyph x does. Runs twice per glyph, so it stays inline
// under -Os.
__attribute__((always_inline)) inline void clipToRect(const Frame& frame, int left, int top, int right, int bottom,
                                                      Clip& clip) {
  if (frame.dxX != 0) {
    clipAxis(frame.x, frame.dxX, left, right, clip.left, clip.right);
    clipAxis(frame.y, frame.dyY, top, bottom, clip.top, clip.bottom);
  } else {
    clipAxis(frame.x, frame.dyX, left, right, clip.top, clip.bottom);
    clipAxis(frame.y, frame.dxY, top, bottom, clip.left, clip.right);
  }
}

// Keep pixel writes inline when decoding a group of four pixels.
__attribute__((always_inline)) inline void paint(uint8_t* buffer, int destination, uint8_t ink, uint8_t levels,
                                                 uint8_t clearLevels) {
  if ((levels & (1u << ink)) == 0) return;
  const uint8_t mask = 0x80u >> (destination & 7);
  if (clearLevels & (1u << ink))
    buffer[destination >> 3] &= static_cast<uint8_t>(~mask);
  else
    buffer[destination >> 3] |= mask;
}

struct InkPaint {
  uint8_t levels;
  uint8_t clearLevels;
};

inline InkPaint inkPaint(bool twoBit, Plane plane, bool state, bool absolute, uint8_t darkness) {
  // Bit n of levels set means source value n is painted.
  uint8_t levels = 0x02;
  uint8_t clearLevels = state ? 0xff : 0;
  if (twoBit) {
    levels = plane == Plane::BW ? 0x0e : plane == Plane::GrayMSB ? 0x06 : 0x04;
    if (plane != Plane::BW) {
      clearLevels = 0;
      if (absolute) {
        // Glyph 0 is transparent, even on a seeded absolute plane. Other
        // coverage values replace both bits, reversing coverage for white ink.
        levels = 0x0e;
        clearLevels = plane == Plane::GrayMSB ? (state ? 0x0c : 0x02) : (state ? 0x0a : 0x04);
      }
    }
  }

  // Remap the four source-level masks once per glyph, keeping the pixel
  // loop unchanged. BW and one-bit fonts retain their existing output.
  if (twoBit && plane != Plane::BW && darkness != 0) {
    const uint8_t originalLevels = levels;
    const uint8_t originalClearLevels = clearLevels;
    levels = clearLevels = 0;
    for (uint8_t ink = 1; ink <= 3; ++ink) {
      const uint8_t mapped = textDarkness::coverage(ink, darkness);
      if (originalLevels & (1u << mapped)) levels |= 1u << ink;
      if (originalClearLevels & (1u << mapped)) clearLevels |= 1u << ink;
    }
  }

  return {levels, clearLevels};
}

// Paint a packed glyph into target.
//
// bitmap: rows are contiguous, MSB first, 1 or 2 bits per pixel; widths need
//   not be byte-aligned. 2bpp values are 0=white, 1=light gray, 2=dark gray,
//   3=black. 1bpp value 1 is ink.
// plane: which 2bpp values are painted. BW paints every non-white value and
//   honours state (true clears the bit, i.e. black). The gray planes only ever
//   set bits, because there 0 means leave alone and 1 means update: MSB paints
//   both grays, LSB paints dark gray only. 1bpp glyphs paint ink with state on
//   every plane.
// Absolute gray planes replace nonzero coverage with the complete shade;
// zero coverage leaves the seeded background untouched.
// Clipping happens before pixel decoding, so fully hidden glyphs cost nothing.
template <bool Paired, bool AllowByteBlit = true>
inline void drawImpl(const uint8_t* bitmap, int width, int height, bool twoBit, Plane plane, bool state,
                     const Target& target, Clip clip, bool absolute, uint8_t darkness, uint8_t* msb) {
  const auto [levels, clearLevels] = inkPaint(twoBit, plane, state, absolute, darkness);
  [[maybe_unused]] const auto second =
      Paired ? inkPaint(twoBit, Plane::GrayMSB, state, absolute, darkness) : InkPaint{};
  const auto paintPixel = [&](int destination, uint8_t ink) __attribute__((always_inline)) {
    paint(target.buffer, destination, ink, levels, clearLevels);
    if constexpr (Paired) paint(msb, destination, ink, second.levels, second.clearLevels);
  };

  // Intersect with the glyph bounds, then with the panel width and the
  // buffered row band.
  clip.left = std::max(clip.left, 0);
  clip.top = std::max(clip.top, 0);
  clip.right = std::min(clip.right, width);
  clip.bottom = std::min(clip.bottom, height);
  clipToRect(target.frame, 0, target.originY, target.width, target.originY + target.rows, clip);
  if (clip.left >= clip.right || clip.top >= clip.bottom) return;

#if GLYPHBITMAP_USE_BYTE_BLIT
  // A whole glyph that the logical clip, the panel width and the strip band
  // all leave fully intact (the common case for body text) is drawn eight
  // pixels at a time instead of one read-modify-write per pixel. Checking
  // against the clip computed above, not the caller's original clip
  // argument, is what keeps this band-aware: a glyph that is logically
  // unclipped but falls partly outside the current strip band has already
  // been narrowed by clipToRect() just above and takes the scalar path.
  // Paired (grayscale overlay) glyphs share this same fast path: both
  // planes' pens are derived here and the shared decode happens once inside
  // glyphBlit::blitPaired(). AllowByteBlit is a test-only escape hatch (see
  // drawScalarOnly() / drawGrayPairScalarOnly() below) for a direct
  // differential check against the scalar loop; production callers never
  // set it false.
  if constexpr (AllowByteBlit) {
    if (clip.left == 0 && clip.top == 0 && clip.right == width && clip.bottom == height) {
      const auto setBits = static_cast<uint8_t>(levels & static_cast<uint8_t>(~clearLevels) & 0x0Fu);
      const auto clearBits = static_cast<uint8_t>(levels & clearLevels & 0x0Fu);
      const glyphBlit::Placement placement{target.buffer,    target.width,     target.stride,    target.originY,
                                           target.rows,      target.frame.x,   target.frame.y,   target.frame.dxX,
                                           target.frame.dxY, target.frame.dyX, target.frame.dyY};
      if constexpr (Paired) {
        const auto setBitsB = static_cast<uint8_t>(second.levels & static_cast<uint8_t>(~second.clearLevels) & 0x0Fu);
        const auto clearBitsB = static_cast<uint8_t>(second.levels & second.clearLevels & 0x0Fu);
        glyphBlit::blitPaired(bitmap, width, height, twoBit ? 2 : 1, setBits, clearBits, target.buffer, setBitsB,
                              clearBitsB, msb, placement);
      } else {
        glyphBlit::blit(bitmap, width, height, twoBit ? 2 : 1, setBits, clearBits, placement);
      }
      return;
    }
  }
#endif

  // Walk the framebuffer as a flat bit index. One glyph column advances
  // stepX bits and one glyph row advances stepY bits; each is +/-1 for the
  // axis that maps to physical x, or +/-strideBits for physical y.
  const Frame& frame = target.frame;
  const int strideBits = target.stride * 8;
  const int stepX = frame.dxY * strideBits + frame.dxX;
  const int stepY = frame.dyY * strideBits + frame.dyX;
  int rowBit = (frame.y - target.originY) * strideBits + frame.x + clip.left * stepX + clip.top * stepY;
  for (int y = clip.top; y < clip.bottom; ++y, rowBit += stepY) {
    int source = y * width + clip.left;
    int destination = rowBit;
    int remaining = clip.right - clip.left;
    if (twoBit) {
      // Rows are bit-contiguous, not byte-padded. Align after any clipped prefix.
      while (remaining && (source & 3)) {
        paintPixel(destination, (bitmap[source >> 2] >> (6 - (source & 3) * 2)) & 3);
        ++source;
        destination += stepX;
        --remaining;
      }
      while (remaining >= 4) {
        const uint8_t packed = bitmap[source >> 2];
        paintPixel(destination, packed >> 6);
        paintPixel(destination + stepX, (packed >> 4) & 3);
        paintPixel(destination + 2 * stepX, (packed >> 2) & 3);
        paintPixel(destination + 3 * stepX, packed & 3);
        source += 4;
        destination += 4 * stepX;
        remaining -= 4;
      }
    }
    // One-bit glyphs and the clipped tail use scalar decoding.
    while (remaining--) {
      const uint8_t ink = twoBit ? ((bitmap[source >> 2] >> (6 - (source & 3) * 2)) & 3)
                                 : ((bitmap[source >> 3] >> (7 - (source & 7))) & 1);
      paintPixel(destination, ink);
      ++source;
      destination += stepX;
    }
  }
}

inline void draw(const uint8_t* bitmap, int width, int height, bool twoBit, Plane plane, bool state,
                 const Target& target, Clip clip, bool absolute = false, uint8_t darkness = 0) {
  drawImpl<false>(bitmap, width, height, twoBit, plane, state, target, clip, absolute, darkness, nullptr);
}

inline void drawGrayPair(const uint8_t* bitmap, int width, int height, bool twoBit, bool state, const Target& lsb,
                         uint8_t* msb, Clip clip, uint8_t darkness) {
  drawImpl<true>(bitmap, width, height, twoBit, Plane::GrayLSB, state, lsb, clip, false, darkness, msb);
}

// Test-only: forces the per-pixel scalar loop even for a whole, unclipped
// glyph that draw() would otherwise hand to glyphBlit::blit(). Never called
// from firmware code; exists so a host test can assert the two paths agree
// pixel-for-pixel, not just that each separately matches an oracle.
inline void drawScalarOnly(const uint8_t* bitmap, int width, int height, bool twoBit, Plane plane, bool state,
                           const Target& target, Clip clip, bool absolute = false, uint8_t darkness = 0) {
  drawImpl<false, false>(bitmap, width, height, twoBit, plane, state, target, clip, absolute, darkness, nullptr);
}

// Test-only: the drawGrayPair() counterpart to drawScalarOnly() - forces the per-pixel scalar loop for the paired
// (grayscale overlay) draw so a host test can assert the byte-blit fast path and the scalar loop agree pixel-for-
// pixel on both planes. Never called from firmware code.
inline void drawGrayPairScalarOnly(const uint8_t* bitmap, int width, int height, bool twoBit, bool state,
                                   const Target& lsb, uint8_t* msb, Clip clip, uint8_t darkness) {
  drawImpl<true, false>(bitmap, width, height, twoBit, Plane::GrayLSB, state, lsb, clip, false, darkness, msb);
}

}  // namespace glyphBitmap
