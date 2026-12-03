#pragma once

#include <cstdint>

#include "ButtonInputBuffer.h"

class InputManager;

// Firmware-owned wake signal and physical-button capture. Call begin() after
// selecting the board and finishing input/touch pin initialization. No decoding or
// input-state mutation happens in the interrupt; HalGPIO delivers queued frames.
// The signal and handlers live for the lifetime of the firmware.
class InputWake {
 public:
  // Digital and shared buttons, plus toggle switches. GT911's IRQ wakes touch; other
  // touch backends retain their existing IRQ ownership and periodic polling.
  // deferTouchWake: the touch controller's own bring-up is itself deferred (see
  // InputManager::begin(deferTouch)), so its IRQ pin hasn't been through its
  // final reset-dance pinMode transitions yet -- skip registering it as a wake
  // source here and call beginTouchWake() once that real bring-up completes,
  // so the ANYEDGE interrupt is never attached while the pin is still being
  // toggled as an output mid-probe.
  // Failure leaves wait() using its timed polling fallback.
  static bool begin(bool deferTouchWake = false);

  // The GT911 touch-wake registration begin(deferTouchWake=true) skipped. Call
  // once, after the real touch bring-up (InputManager::beginTouch(), via
  // HalGPIO::beginTouch()) returns. A no-op (returns true) on a board with no
  // GT911 touch wake to register, or if it's already registered.
  static bool beginTouchWake();

  // Wait at most timeoutMs, returning true if an input line changed. Changes
  // before the wait remain latched, including between update() and wait().
  // X3/X4 ADC ladders use short raw checks against the last decoded state,
  // without running the full reader loop or consuming input/gesture events.
  static bool wait(uint32_t timeoutMs, InputManager& input);

  // Start after board setup and wake verification. A button-only SDK decoder
  // keeps capturing while the UI is busy; touch remains main-loop owned.
  static bool startCapture();
  static void stopCapture();
  static bool capturing();
  static bool hasQueuedFrames();
  // Non-consuming snapshot for optional work that should yield to button input.
  static bool hasPendingButtons();
  // Non-consuming IRQ latch, including GT911 touch arriving during optional work.
  static bool hasPendingEdge();
  static ButtonInputBuffer::Frame takeFrame();
  static void setSharedConfirmPowerShortPressEmitsPower(bool enabled);
};
