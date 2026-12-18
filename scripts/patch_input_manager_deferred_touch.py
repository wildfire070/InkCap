"""
Defer the touch controller's fixed reset/probe waits off the critical boot path.

InputManager::begin() runs the touch controller's full bring-up --
beginTouch(), ~170-250ms of fixed delay()s on the X4 Pro's GT911 and Picco's
TMA525C -- synchronously, before anything has painted. Splitting it into
begin(deferTouch) (buttons + the I2C bus/power-rail the touch controller
shares with the RTC/gauge/charger/frontlight, no waits) and a public
beginTouch() the firmware calls once the first activity has entered lets those
waits run under the first page's render instead of in front of it.

This is an InkCap-local patch, not upstream Free-Ink/freeink-sdk -- adapted
from InsiderPhD/freeink-sdk (branch crosspoint, commit f7ecdae7). It is
applied here, at build time, rather than as a submodule commit, so the
freeink-sdk pin can stay on a real, fetchable upstream commit; see
~/.claude/CLAUDE.md's "Patching freeink-sdk at build time" entry for why and
for the general pattern this follows.

Also closes the race this split would otherwise open: hasTouch() is dynamic
(touchDataEnabled flips true only once the real probe finishes), not a
static "this board has touch" check, and is read throughout the app for
touch-affordance layout decisions. Without touchInitPending_, a render that
happens to run during the deferred window (before the real beginTouch() on
the main task returns) would see hasTouch() == false on a board that does
have touch. touchInitPending_ is set once beginTouchBus() confirms a real
controller is present and cleared, via an RAII guard, however beginTouch()
later exits -- so hasTouch() stays true for the whole deferred window, the
same way gslInitRunning already does for the EEGO A4's own async bring-up.
"""

from pathlib import Path

Import("env")  # noqa: F821 (SCons-injected global)


PROJECT_DIR = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
INPUT_MANAGER_DIR = PROJECT_DIR / "freeink-sdk" / "libs" / "hardware" / "InputManager"
HEADER_PATH = INPUT_MANAGER_DIR / "include" / "InputManager.h"
SOURCE_PATH = INPUT_MANAGER_DIR / "src" / "InputManager.cpp"

HEADER_PUBLIC_MARKER = "// InkCap: deferTouch -- see beginTouchBus()."
HEADER_PUBLIC_ORIGINAL = """  InputManager();
  ~InputManager();
  void begin();
"""
HEADER_PUBLIC_PATCHED = f"""  InputManager();
  ~InputManager();
  {HEADER_PUBLIC_MARKER}
  // deferTouch: configure the buttons only; the caller runs beginTouch() itself
  // later (e.g. once the first screen is painting), so a controller's fixed
  // power-on waits overlap the first frame instead of preceding it.
  void begin(bool deferTouch = false);
  // The touch controller's bring-up; begin() runs it unless deferTouch was set.
  void beginTouch();
  // The part of that bring-up other bus users depend on: begin the controller's
  // I2C bus (shared with the RTC / gauge / charger / frontlight on the X4 Pro and
  // Picco) and switch its power rail on. No waits. begin(deferTouch = true) runs
  // this so a deferred beginTouch() leaves nothing else without a bus.
  void beginTouchBus();
"""

HEADER_PRIVATE_MARKER = "// InkCap: beginTouch() moved public, for deferTouch callers."
HEADER_PRIVATE_ORIGINAL = """  // Touch backend. Compiled only when FREEINK_CAP_TOUCH is set; dispatches on
  // BoardConfig::ACTIVE.touch.controller (CHSC6x, GT911, or FT5x06/FT6336).
  // Each driver's definitions exist only when its FREEINK_TOUCH_* flag is set.
  void beginTouch();
  uint8_t serviceTouch();  // runs the machine; returns synthesized button mask
"""
HEADER_PRIVATE_PATCHED = f"""  // Touch backend. Compiled only when FREEINK_CAP_TOUCH is set; dispatches on
  // BoardConfig::ACTIVE.touch.controller (CHSC6x, GT911, or FT5x06/FT6336).
  // Each driver's definitions exist only when its FREEINK_TOUCH_* flag is set.
  {HEADER_PRIVATE_MARKER}
  uint8_t serviceTouch();  // runs the machine; returns synthesized button mask
"""

BEGIN_FN_MARKER = "// InkCap: deferTouch splits begin() from beginTouch()."
BEGIN_FN_ORIGINAL = """void InputManager::begin() {
#if FREEINK_DEVICE_PICCO
  // pinMode preserves wake interrupt types; a held polled button must not trigger a level ISR.
  if (BoardConfig::isPicco() && BoardConfig::ACTIVE.input.power >= 0) {
    detachInterrupt(BoardConfig::ACTIVE.input.power);
  }
#endif
#if FREEINK_DEVICE_METALIO_EINK4
  if (BoardConfig::isMetalioEInk4()) freeink::metalio::ensureBooted(METALIO_BOOT_WAIT_MS);
#endif
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  if (BoardConfig::isMetalioEInk4Plus()) freeink::metalioplus::ensureBooted(METALIO_BOOT_WAIT_MS);
#endif
  if (hasToggleSwitch()) {
    pinMode(BoardConfig::ACTIVE.input.toggleSwitch, INPUT_PULLUP);
    toggleSwitchOn = toggleSwitchRaw = digitalRead(BoardConfig::ACTIVE.input.toggleSwitch) == LOW;
  }
  if (BoardConfig::ACTIVE.inputStyle == BoardConfig::InputStyle::XteinkAdcLadder) {
    pinMode(BUTTON_ADC_PIN_1, INPUT);
    pinMode(BUTTON_ADC_PIN_2, INPUT);
    pinMode(BoardConfig::ACTIVE.input.power, BoardConfig::ACTIVE.input.powerActiveHigh ? INPUT_PULLDOWN : INPUT_PULLUP);
    analogSetAttenuation(ADC_11db);
    beginTouch();
    return;
  }

  if (BoardConfig::ACTIVE.inputStyle == BoardConfig::InputStyle::OnePageAdcLadder) {
    if (BoardConfig::ACTIVE.input.adcLadderPin >= 0) {
      pinMode(BoardConfig::ACTIVE.input.adcLadderPin, INPUT);
    }
    analogSetAttenuation(ADC_11db);
    if (BoardConfig::ACTIVE.input.up >= 0) pinMode(BoardConfig::ACTIVE.input.up, INPUT_PULLUP);
    if (BoardConfig::ACTIVE.input.down >= 0) pinMode(BoardConfig::ACTIVE.input.down, INPUT_PULLUP);
    if (BoardConfig::ACTIVE.input.power >= 0) {
      pinMode(BoardConfig::ACTIVE.input.power,
              BoardConfig::ACTIVE.input.powerActiveHigh ? INPUT_PULLDOWN : INPUT_PULLUP);
    }
    beginTouch();
    return;
  }

  const int8_t pins[] = {BoardConfig::ACTIVE.input.back, BoardConfig::ACTIVE.input.confirm,
                         BoardConfig::ACTIVE.input.left, BoardConfig::ACTIVE.input.right,
                         BoardConfig::ACTIVE.input.up,   BoardConfig::ACTIVE.input.down};
  for (const int8_t pin : pins) {
    if (pin >= 0) {
      pinMode(pin, INPUT_PULLUP);
    }
  }
  // Power follows its declared polarity, as in the ladder branch above. An
  // active-high button (EEGO A4) needs INPUT_PULLDOWN: the unconditional
  // pull-up fights its weak external pull-down into mid-rail phantom presses.
  // Configured after the loop so a pin shared with a button (all such boards
  // are active-low) resolves to the same INPUT_PULLUP either way.
  if (BoardConfig::ACTIVE.input.power >= 0) {
    pinMode(BoardConfig::ACTIVE.input.power, BoardConfig::ACTIVE.input.powerActiveHigh ? INPUT_PULLDOWN : INPUT_PULLUP);
  }
  beginTouch();
}
"""
BEGIN_FN_PATCHED = f"""{BEGIN_FN_MARKER}
void InputManager::begin(const bool deferTouch) {{
#if FREEINK_DEVICE_PICCO
  // pinMode preserves wake interrupt types; a held polled button must not trigger a level ISR.
  if (BoardConfig::isPicco() && BoardConfig::ACTIVE.input.power >= 0) {{
    detachInterrupt(BoardConfig::ACTIVE.input.power);
  }}
#endif
#if FREEINK_DEVICE_METALIO_EINK4
  if (BoardConfig::isMetalioEInk4()) freeink::metalio::ensureBooted(METALIO_BOOT_WAIT_MS);
#endif
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  if (BoardConfig::isMetalioEInk4Plus()) freeink::metalioplus::ensureBooted(METALIO_BOOT_WAIT_MS);
#endif
  if (hasToggleSwitch()) {{
    pinMode(BoardConfig::ACTIVE.input.toggleSwitch, INPUT_PULLUP);
    toggleSwitchOn = toggleSwitchRaw = digitalRead(BoardConfig::ACTIVE.input.toggleSwitch) == LOW;
  }}
  if (BoardConfig::ACTIVE.inputStyle == BoardConfig::InputStyle::XteinkAdcLadder) {{
    pinMode(BUTTON_ADC_PIN_1, INPUT);
    pinMode(BUTTON_ADC_PIN_2, INPUT);
    pinMode(BoardConfig::ACTIVE.input.power, BoardConfig::ACTIVE.input.powerActiveHigh ? INPUT_PULLDOWN : INPUT_PULLUP);
    analogSetAttenuation(ADC_11db);
    if (deferTouch) beginTouchBus(); else beginTouch();
    return;
  }}

  if (BoardConfig::ACTIVE.inputStyle == BoardConfig::InputStyle::OnePageAdcLadder) {{
    if (BoardConfig::ACTIVE.input.adcLadderPin >= 0) {{
      pinMode(BoardConfig::ACTIVE.input.adcLadderPin, INPUT);
    }}
    analogSetAttenuation(ADC_11db);
    if (BoardConfig::ACTIVE.input.up >= 0) pinMode(BoardConfig::ACTIVE.input.up, INPUT_PULLUP);
    if (BoardConfig::ACTIVE.input.down >= 0) pinMode(BoardConfig::ACTIVE.input.down, INPUT_PULLUP);
    if (BoardConfig::ACTIVE.input.power >= 0) {{
      pinMode(BoardConfig::ACTIVE.input.power,
              BoardConfig::ACTIVE.input.powerActiveHigh ? INPUT_PULLDOWN : INPUT_PULLUP);
    }}
    if (deferTouch) beginTouchBus(); else beginTouch();
    return;
  }}

  const int8_t pins[] = {{BoardConfig::ACTIVE.input.back, BoardConfig::ACTIVE.input.confirm,
                         BoardConfig::ACTIVE.input.left, BoardConfig::ACTIVE.input.right,
                         BoardConfig::ACTIVE.input.up,   BoardConfig::ACTIVE.input.down}};
  for (const int8_t pin : pins) {{
    if (pin >= 0) {{
      pinMode(pin, INPUT_PULLUP);
    }}
  }}
  // Power follows its declared polarity, as in the ladder branch above. An
  // active-high button (EEGO A4) needs INPUT_PULLDOWN: the unconditional
  // pull-up fights its weak external pull-down into mid-rail phantom presses.
  // Configured after the loop so a pin shared with a button (all such boards
  // are active-low) resolves to the same INPUT_PULLUP either way.
  if (BoardConfig::ACTIVE.input.power >= 0) {{
    pinMode(BoardConfig::ACTIVE.input.power, BoardConfig::ACTIVE.input.powerActiveHigh ? INPUT_PULLDOWN : INPUT_PULLUP);
  }}
  if (deferTouch) beginTouchBus(); else beginTouch();
}}

void InputManager::beginTouchBus() {{
#if FREEINK_CAP_TOUCH
  const auto& t = BoardConfig::ACTIVE.touch;
  if (t.controller == BoardConfig::TouchController::None) return;
  // hasTouch() reads this while the real probe is still deferred, so a render
  // that lands during the window sees "has touch, still arriving" rather than
  // "no touch" -- cleared by beginTouch()'s own RAII guard however it exits.
  touchInitPending_ = true;
  // GT911 (X4 Pro): the rail is active-low GPIO2; drive it now so the controller
  // powers up while the rest of boot runs, and beginTouch()'s 50ms wait is spent.
  if (t.controller == BoardConfig::TouchController::Gt911 && t.powerEnable >= 0) {{
    gpio_hold_dis(static_cast<gpio_num_t>(t.powerEnable));
    pinMode(t.powerEnable, OUTPUT);
    digitalWrite(t.powerEnable, t.powerEnableActiveHigh ? HIGH : LOW);
  }}
  if (t.sda >= 0 && t.scl >= 0) {{
    Wire.begin(t.sda, t.scl, 400000);
    Wire.setTimeOut(10);
  }}
#endif
}}
"""

GT911_WIRE_MARKER = "// InkCap: a deferred beginTouchBus() (GT911) may have already begun this bus."
GT911_WIRE_ORIGINAL = """  if (t.sda >= 0 && t.scl >= 0) {
    Wire.begin(t.sda, t.scl, 400000);
    Wire.setTimeOut(10);
  }
"""
GT911_WIRE_PATCHED = f"""  if (t.sda >= 0 && t.scl >= 0) {{
    Wire.begin(t.sda, t.scl, 400000);
    {GT911_WIRE_MARKER} Wire.begin() on an already-begun
    // bus keeps its clock, so set it explicitly -- both ask for the same 400kHz.
    Wire.setClock(400000);
    Wire.setTimeOut(10);
  }}
"""

TMA525C_WIRE_MARKER = "// InkCap: a deferred beginTouchBus() (TMA525C) may have already begun this bus."
TMA525C_WIRE_ORIGINAL = """  if (t.irq >= 0) pinMode(t.irq, INPUT_PULLUP);  // active-low data-ready

  Wire.begin(t.sda, t.scl, 400000);
  Wire.setTimeOut(10);
"""
TMA525C_WIRE_PATCHED = f"""  if (t.irq >= 0) pinMode(t.irq, INPUT_PULLUP);  // active-low data-ready

  Wire.begin(t.sda, t.scl, 400000);
  {TMA525C_WIRE_MARKER} Wire.begin() on an already-begun
  // bus keeps its clock, so set it explicitly -- both ask for the same 400kHz.
  Wire.setClock(400000);
  Wire.setTimeOut(10);
"""

HEADER_FIELD_MARKER = "// InkCap: deferTouch -- set by beginTouchBus(), cleared by beginTouch()."
HEADER_FIELD_ORIGINAL = """  bool touchDataEnabled = false;         // I2C up, controller present
  bool touchWakeIrqUsable = false;       // INT held in a level mode (touchWakeIrqPin)
"""
HEADER_FIELD_PATCHED = f"""  bool touchDataEnabled = false;         // I2C up, controller present
  {HEADER_FIELD_MARKER}
  bool touchInitPending_ = false;        // deferTouch: bring-up started, hasTouch() stays true
  bool touchWakeIrqUsable = false;       // INT held in a level mode (touchWakeIrqPin)
"""

BEGIN_TOUCH_GUARD_MARKER = "// InkCap: clears touchInitPending_ however beginTouch() exits."
BEGIN_TOUCH_GUARD_ORIGINAL = """void InputManager::beginTouch() {
#if FREEINK_CAP_TOUCH
  const auto& t = BoardConfig::ACTIVE.touch;
  if (t.controller == BoardConfig::TouchController::None) {
    return;
  }
"""
BEGIN_TOUCH_GUARD_PATCHED = f"""void InputManager::beginTouch() {{
#if FREEINK_CAP_TOUCH
  {BEGIN_TOUCH_GUARD_MARKER} A deferred
  // begin(deferTouch=true) left touchInitPending_ set so hasTouch() stayed
  // true for the window; this clears it on every return path below, even
  // one taken before any driver actually begins (e.g. None/compiled-out).
  struct ClearTouchInitPendingOnReturn {{
    InputManager* self;
    ~ClearTouchInitPendingOnReturn() {{ self->touchInitPending_ = false; }}
  }} clearTouchInitPendingOnReturn_{{this}};
  const auto& t = BoardConfig::ACTIVE.touch;
  if (t.controller == BoardConfig::TouchController::None) {{
    return;
  }}
"""

HAS_TOUCH_MARKER = "// InkCap: deferTouch -- touchInitPending_ keeps this true during bring-up."
HAS_TOUCH_ORIGINAL = """bool InputManager::hasTouch() const {
#if FREEINK_CAP_TOUCH
  // The EEGO A4's controller boots in a background task. The board still has
  // touch while that runs, so a screen laid out during boot must not be told
  // otherwise; points only start arriving once the boot finishes.
  return touchDataEnabled || __atomic_load_n(&gslInitRunning, __ATOMIC_ACQUIRE);
#else
  return false;  // touch code not compiled in (FREEINK_CAP_TOUCH=0)
#endif
}
"""
HAS_TOUCH_PATCHED = f"""bool InputManager::hasTouch() const {{
#if FREEINK_CAP_TOUCH
  // The EEGO A4's controller boots in a background task. The board still has
  // touch while that runs, so a screen laid out during boot must not be told
  // otherwise; points only start arriving once the boot finishes.
  {HAS_TOUCH_MARKER}
  return touchDataEnabled || touchInitPending_ || __atomic_load_n(&gslInitRunning, __ATOMIC_ACQUIRE);
#else
  return false;  // touch code not compiled in (FREEINK_CAP_TOUCH=0)
#endif
}}
"""


def _apply(text: str, path: Path, marker: str, original: str, patched: str, label: str) -> str:
    if marker in text:
        if text.count(patched) != 1:
            raise RuntimeError(f"Corrupt deferred-touch {label} patch in {path}")
        return text
    if text.count(original) != 1:
        raise RuntimeError(f"Unsupported {label} shape in {path}; refusing an unverified patch")
    return text.replace(original, patched, 1)


def _patch_file(path: Path, edits) -> bool:
    if not path.is_file():
        print(f"WARNING: freeink-sdk submodule not initialized; cannot patch {path}")
        return False
    original_text = path.read_text()
    text = original_text
    for marker, original, patched, label in edits:
        text = _apply(text, path, marker, original, patched, label)
    if text == original_text:
        return False
    path.write_text(text)
    return True


def patch_input_manager_deferred_touch() -> None:
    header_changed = _patch_file(
        HEADER_PATH,
        [
            (HEADER_PUBLIC_MARKER, HEADER_PUBLIC_ORIGINAL, HEADER_PUBLIC_PATCHED, "InputManager.h public section"),
            (HEADER_PRIVATE_MARKER, HEADER_PRIVATE_ORIGINAL, HEADER_PRIVATE_PATCHED, "InputManager.h private section"),
            (HEADER_FIELD_MARKER, HEADER_FIELD_ORIGINAL, HEADER_FIELD_PATCHED, "InputManager.h touchInitPending_ field"),
        ],
    )
    source_changed = _patch_file(
        SOURCE_PATH,
        [
            # GT911/TMA525C's Wire.begin() edits run before begin() itself: the new
            # beginTouchBus() the begin() edit inserts contains the same 4-line
            # "if (sda/scl) { Wire.begin(...400000); setTimeOut(10); }" shape
            # beginGt911()'s own edit searches for -- matching it there first, while
            # it still appears exactly once in the file, avoids a false "appears
            # twice" failure once that shape is duplicated into the new function.
            (GT911_WIRE_MARKER, GT911_WIRE_ORIGINAL, GT911_WIRE_PATCHED, "beginGt911() Wire.begin()"),
            (TMA525C_WIRE_MARKER, TMA525C_WIRE_ORIGINAL, TMA525C_WIRE_PATCHED, "beginTma525c() Wire.begin()"),
            (BEGIN_FN_MARKER, BEGIN_FN_ORIGINAL, BEGIN_FN_PATCHED, "InputManager::begin()"),
            (BEGIN_TOUCH_GUARD_MARKER, BEGIN_TOUCH_GUARD_ORIGINAL, BEGIN_TOUCH_GUARD_PATCHED, "beginTouch() RAII guard"),
            (HAS_TOUCH_MARKER, HAS_TOUCH_ORIGINAL, HAS_TOUCH_PATCHED, "hasTouch()"),
        ],
    )
    if header_changed or source_changed:
        print(f"Patched deferred touch-controller init: {INPUT_MANAGER_DIR.relative_to(PROJECT_DIR)}")


patch_input_manager_deferred_touch()
