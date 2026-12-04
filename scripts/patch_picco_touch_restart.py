"""
Picco TMA525C: a missed lift-off no longer turns the next tap into an
instant long-press.

The TMA525C controller can go quiet while a finger rests, so pollTma525c()'s
lift-off hold-over exists as a long safety net for a missed lift-off report.
If a genuinely new touch-down arrives while that hold-over is still open,
touchPressed is already true, so the `if (!touchPressed)` branch that resets
touchDownPoint/the tap-slop flags for a new touch never runs -- the new tap
inherits the old, stale touchDownPoint timestamp, and its very first poll
already looks like it has been held for the whole hold-over window. Real
symptom: a plain page-turn tap opened the word selector.

Fix: a touch-down event record (not a move/lift-off record) arriving while a
contact is still tracked restarts the contact -- touchPressed/
touchLongPressFired/touchSuppressed are cleared so the normal new-touch
handling below runs as if this were the first poll of a fresh finger. No
release is synthesized for the old contact: a release and a press in the
same frame would route the old tap's data to the new point.

This is an InkCap-local patch, not upstream Free-Ink/freeink-sdk -- adapted
from InsiderPhD/freeink-sdk (branch katiepoint/gray16-respread, commit
02454d6). It is applied here, at build time, rather than as a submodule
commit, so the freeink-sdk pin can stay on a real, fetchable upstream commit;
see ~/.claude/CLAUDE.md's "Patching freeink-sdk at build time" entry for why
and for the general pattern this follows.
"""

from pathlib import Path

Import("env")  # noqa: F821 (SCons-injected global)


PROJECT_DIR = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
SOURCE_PATH = PROJECT_DIR / "freeink-sdk" / "libs" / "hardware" / "InputManager" / "src" / "InputManager.cpp"

LOOP_MARKER = "// InkCap: touchdownSeen -- a record carrying the touch-down event."
LOOP_ORIGINAL = """  TouchSnapshot next{};
  next.idsStable = true;
  for (uint8_t i = 0; i < count; ++i) {
    const uint8_t* rec = &buf[headerBytes + i * recordBytes];
    if (((rec[1] >> 5) & 0x03) == 3) continue;  // explicit lift-off record
    const uint8_t id = rec[1] & 0x1F;
"""
LOOP_PATCHED = f"""  TouchSnapshot next{{}};
  next.idsStable = true;
  {LOOP_MARKER}
  bool touchdownSeen = false;  // a contact's first report, not a move/lift-off
  for (uint8_t i = 0; i < count; ++i) {{
    const uint8_t* rec = &buf[headerBytes + i * recordBytes];
    const uint8_t event = (rec[1] >> 5) & 0x03;  // 1 = touch-down, 2 = move, 3 = lift-off
    if (event == 3) continue;                    // explicit lift-off record
    if (event == 1) touchdownSeen = true;
    const uint8_t id = rec[1] & 0x1F;
"""

RESTART_MARKER = "// InkCap: a touch-down record while a contact is still tracked means"
RESTART_ORIGINAL = """  touchPoint = next.points[0].point;
  if (!touchPressed) {
    touchPressedEvent = true;
    touchDownPoint = touchPoint;
    touchMovedBeyondTapSlop = false;
    touchMovedBeyondTapReleaseSlop = false;
  }
"""
RESTART_PATCHED = f"""  touchPoint = next.points[0].point;
  {RESTART_MARKER}
  // the previous finger's lift-off report was never seen (the controller goes
  // quiet while a finger rests, so the hold-over above is long). Start the new
  // contact afresh: left to inherit the old down point and timestamp, a plain
  // tap fires as a long press at once. No release is synthesized for the old
  // contact, since a release and a press in one frame would route the old tap
  // to the new point.
  if (touchPressed && touchdownSeen && next.count == 1) {{
    LOG_INF("INPUT", "Picco touch: new contact %u before the last lift-off; restarting the contact",
            next.points[0].id);
    touchPressed = false;
    touchLongPressFired = false;
    touchSuppressed = false;
  }}
  if (!touchPressed) {{
    touchPressedEvent = true;
    touchDownPoint = touchPoint;
    touchMovedBeyondTapSlop = false;
    touchMovedBeyondTapReleaseSlop = false;
  }}
"""


def _apply(text: str, marker: str, original: str, patched: str, label: str) -> str:
    if marker in text:
        if text.count(patched) != 1:
            raise RuntimeError(f"Corrupt Picco touch-restart {label} patch in {SOURCE_PATH}")
        return text
    if text.count(original) != 1:
        raise RuntimeError(f"Unsupported Picco touch-restart {label} shape in {SOURCE_PATH}; "
                            "refusing an unverified patch")
    return text.replace(original, patched, 1)


def patch_picco_touch_restart() -> None:
    if not SOURCE_PATH.is_file():
        print(f"WARNING: freeink-sdk submodule not initialized; cannot patch {SOURCE_PATH}")
        return
    original_text = SOURCE_PATH.read_text()
    text = original_text
    text = _apply(text, LOOP_MARKER, LOOP_ORIGINAL, LOOP_PATCHED, "touchdownSeen loop")
    text = _apply(text, RESTART_MARKER, RESTART_ORIGINAL, RESTART_PATCHED, "contact-restart check")
    if text == original_text:
        return
    SOURCE_PATH.write_text(text)
    print(f"Patched Picco touch-down contact restart: {SOURCE_PATH.relative_to(PROJECT_DIR)}")


patch_picco_touch_restart()
