"""
Ssd1677 (X4 Pro/Picco): bound the power-down BUSY wait, and stop silently
downgrading an explicit HALF/FULL refresh on cold start.

powerOffController() closed on bus.waitBusy(" display power-down") with no
ceiling of its own -- only EpdBus's generic 30s bail-out. The power-down
sequence is normally ~200ms, but a panel whose rail is already collapsed
(_isScreenOn desynced true-while-off) leaves BUSY reading HIGH forever;
measured on a real X4, that spent the full 30s on every sleep with the sleep
image already on the glass and the device answering no button presses -- the
"display will not turn on" stall. Bounded to 1500ms (comfortably past the
normal ~200ms, nowhere near 30s) so a stuck BUSY fails fast instead of
hanging the device.

displayImpl()'s cold-start branch (panel asleep -> promote to a warmed HALF
full-clear) fired whenever !_isScreenOn, with no check of what mode the
caller actually asked for -- an explicit HALF or FULL (used by silent-reboot
and sleep screens specifically to kill ghosts; FULL is the *stronger* clean)
could be silently downgraded to HALF here, same as a plain differential FAST
refresh. Gated on mode == RefreshMode::Fast so only a differential FAST gets
upgraded; an explicit HALF/FULL already is an absolute clean and is honored.

This is an InkCap-local patch, not upstream Free-Ink/freeink-sdk -- adapted
from InsiderPhD/freeink-sdk (branch katiepoint/gray16-respread, commit
cf6437e, itself reapplying two earlier fixes onto a later driver rewrite). It
is applied here, at build time, rather than as a submodule commit, so the
freeink-sdk pin can stay on a real, fetchable upstream commit; see
~/.claude/CLAUDE.md's "Patching freeink-sdk at build time" entry for why and
for the general pattern this follows.
"""

from pathlib import Path

Import("env")  # noqa: F821 (SCons-injected global)


PROJECT_DIR = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
SOURCE_PATH = PROJECT_DIR / "freeink-sdk" / "libs" / "display" / "FreeInkDisplay" / "src" / "driver" / "Ssd1677Driver.cpp"

WAIT_CEILING_MARKER = "// InkCap: ceiling for the power-down BUSY wait -- see powerOffController() below."
WAIT_CEILING_ORIGINAL = "void Ssd1677Driver::powerOffController(EpdBus& bus, uint16_t settleMs) {\n"
WAIT_CEILING_PATCHED = f"""{WAIT_CEILING_MARKER}
// The sequence is a ~200ms operation; anything past this means BUSY is stuck
// rather than working.
static constexpr unsigned long POWER_DOWN_WAIT_MS = 1500;

void Ssd1677Driver::powerOffController(EpdBus& bus, uint16_t settleMs) {{
"""

WAIT_BOUND_MARKER = "// InkCap: bounded power-down BUSY wait, not bus.waitBusy()."
WAIT_BOUND_ORIGINAL = """  delay(settleMs);
  bus.waitBusy(" display power-down");
  _isScreenOn = false;
"""
WAIT_BOUND_PATCHED = f"""  delay(settleMs);
  {WAIT_BOUND_MARKER} That call's only ceiling is
  // EpdBus's 30s bail-out, and this is a ~200ms operation. A panel whose rail
  // is already collapsed (_isScreenOn desynced true-while-off) leaves BUSY
  // reading HIGH forever -- measured on a real X4, that spent the full 30s on
  // every sleep with the sleep image already on the glass and the device
  // answering no button presses.
  const unsigned long powerDownStart = millis();
  while (bus.isBusy() && millis() - powerDownStart < POWER_DOWN_WAIT_MS) delay(5);
  _isScreenOn = false;
"""

COLD_START_MARKER = "// InkCap: only upgrade a differential FAST -- see the comment above mode = RefreshMode::Half."
COLD_START_ORIGINAL = """  } else if (!turnOff && !_isScreenOn && _cfg.fullSeqOverride == 0) {
    // X4-class cold start: panel asleep -> a (warmed) HALF full-clear. Override
    // boards skip this — their fast sequence self-powers, so _isScreenOn is false
    // every page and forcing HALF would make every page a slow full-waveform flash.
    // A turnOff caller powers the panel down itself after every refresh, so
    // !_isScreenOn carries no cold-start signal there either; leave it gated.
    mode = RefreshMode::Half;
  }
"""
COLD_START_PATCHED = f"""  }} else if (!turnOff && !_isScreenOn && _cfg.fullSeqOverride == 0 && mode == RefreshMode::Fast) {{
    // X4-class cold start: panel asleep -> a (warmed) HALF full-clear. Override
    // boards skip this — their fast sequence self-powers, so _isScreenOn is false
    // every page and forcing HALF would make every page a slow full-waveform flash.
    // A turnOff caller powers the panel down itself after every refresh, so
    // !_isScreenOn carries no cold-start signal there either; leave it gated.
    {COLD_START_MARKER} An explicit
    // HALF/FULL from the caller is already an absolute clean (a FULL is
    // *stronger* -- silent-reboot and sleep paints request it to kill ghosts)
    // and must not be silently downgraded; only a differential FAST is upgraded.
    mode = RefreshMode::Half;
  }}
"""


def _apply(text: str, marker: str, original: str, patched: str, label: str) -> str:
    if marker in text:
        if text.count(patched) != 1:
            raise RuntimeError(f"Corrupt Ssd1677 {label} patch in {SOURCE_PATH}")
        return text
    if text.count(original) != 1:
        raise RuntimeError(f"Unsupported Ssd1677 {label} shape in {SOURCE_PATH}; refusing an unverified patch")
    return text.replace(original, patched, 1)


def patch_ssd1677_powerdown_coldstart() -> None:
    if not SOURCE_PATH.is_file():
        print(f"WARNING: freeink-sdk submodule not initialized; cannot patch {SOURCE_PATH}")
        return
    original_text = SOURCE_PATH.read_text()
    text = original_text
    text = _apply(text, WAIT_CEILING_MARKER, WAIT_CEILING_ORIGINAL, WAIT_CEILING_PATCHED, "power-down wait ceiling const")
    text = _apply(text, WAIT_BOUND_MARKER, WAIT_BOUND_ORIGINAL, WAIT_BOUND_PATCHED, "bounded power-down wait")
    text = _apply(text, COLD_START_MARKER, COLD_START_ORIGINAL, COLD_START_PATCHED, "cold-start mode gate")
    if text == original_text:
        return
    SOURCE_PATH.write_text(text)
    print(f"Patched Ssd1677Driver power-down/cold-start: {SOURCE_PATH.relative_to(PROJECT_DIR)}")


patch_ssd1677_powerdown_coldstart()
