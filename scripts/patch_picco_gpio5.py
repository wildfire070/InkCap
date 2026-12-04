"""
Picco: GPIO5 is a hall sensor, not Confirm.

The Picco board profile's button array carries GPIO5 as Confirm, the fourth
input in the stock button constructor (2, 5, 21, 9). GPIO5 is actually a hall
sensor that reads LOW whenever a magnet sits on the device's back (a magnetic
stand or cover) -- carried as Confirm, that fires the Power+Confirm RAM-report
chord, blocks sleep, and re-fires the reader's long-press-Confirm action
repeatedly as the device flexes in a stand. Confirm already comes from touch
on Picco, as on the X4 Pro, so leaving GPIO5 unassigned loses nothing.

This is an InkCap-local patch, not upstream Free-Ink/freeink-sdk -- adapted
from InsiderPhD/freeink-sdk (branch katiepoint/gray16-respread, commits
758a164/fc2298b). It is applied here, at build time, rather than as a
submodule commit, so the freeink-sdk pin can stay on a real, fetchable
upstream commit; see ~/.claude/CLAUDE.md's "Patching freeink-sdk at build
time" entry for why and for the general pattern this follows.
"""

from pathlib import Path

Import("env")  # noqa: F821 (SCons-injected global)


PROJECT_DIR = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
SOURCE_PATH = PROJECT_DIR / "freeink-sdk" / "libs" / "hardware" / "BoardConfig" / "include" / "BoardConfig.h"

DOC_MARKER = "// InkCap: GPIO5 is a hall sensor -- see the button-array comment below."
DOC_ORIGINAL = "//   * Buttons — up=21 / down=9 confirmed on hardware; GPIO5's role is not.\n"
DOC_PATCHED = (
    f"//   * Buttons — up=21 / down=9 confirmed on hardware. GPIO5 (the fourth input\n"
    f"//     in the stock button constructor) is NOT a button: it reads LOW whenever a\n"
    f"//     magnet sits on the back (a magnetic stand/cover), so it is a hall sensor.\n"
    f"//     {DOC_MARKER} Left unassigned until it is\n"
    f"//     exposed as a cover/dock sensor.\n"
)

BUTTON_MARKER = "// InkCap: GPIO5 is a hall sensor, not Confirm -- left unassigned."
BUTTON_ORIGINAL = """    // Buttons: power/wake = GPIO2 (active-low, RTC ext0 wake source). Up = GPIO21 and
    // Down = GPIO9 (hardware-confirmed). GPIO5 is the remaining input from the stock
    // button constructor (2, 5, 21, 9); carried as confirm, physical role unconfirmed.
    // Slide switch on GPIO6.
    {PIN_UNASSIGNED, 5, PIN_UNASSIGNED, PIN_UNASSIGNED, 21, 9, 2, false, PIN_UNASSIGNED, 6},
"""
BUTTON_PATCHED = f"""    // Buttons: power/wake = GPIO2 (active-low, RTC ext0 wake source). Up = GPIO21 and
    // Down = GPIO9 (hardware-confirmed). GPIO5, the remaining input from the stock
    // button constructor (2, 5, 21, 9), was carried as confirm until a magnetic stand
    // held it LOW: it is a hall sensor, and as Confirm it fired the Power+Confirm
    // RAM-report chord, blocked sleep, and re-fired the reader's long-press-Confirm
    // action as the device flexed in the stand. {BUTTON_MARKER}
    // Confirm comes from touch here, like the X4 Pro. Slide switch on GPIO6.
    {{PIN_UNASSIGNED, PIN_UNASSIGNED, PIN_UNASSIGNED, PIN_UNASSIGNED, 21, 9, 2, false, PIN_UNASSIGNED, 6}},
"""


def _apply(text: str, marker: str, original: str, patched: str, label: str) -> str:
    if marker in text:
        if text.count(patched) != 1:
            raise RuntimeError(f"Corrupt Picco GPIO5 {label} patch in {SOURCE_PATH}")
        return text
    if text.count(original) != 1:
        raise RuntimeError(f"Unsupported Picco GPIO5 {label} shape in {SOURCE_PATH}; refusing an unverified patch")
    return text.replace(original, patched, 1)


def patch_picco_gpio5() -> None:
    if not SOURCE_PATH.is_file():
        print(f"WARNING: freeink-sdk submodule not initialized; cannot patch {SOURCE_PATH}")
        return
    original_text = SOURCE_PATH.read_text()
    text = original_text
    text = _apply(text, DOC_MARKER, DOC_ORIGINAL, DOC_PATCHED, "doc comment")
    text = _apply(text, BUTTON_MARKER, BUTTON_ORIGINAL, BUTTON_PATCHED, "button array")
    if text == original_text:
        return
    SOURCE_PATH.write_text(text)
    print(f"Patched Picco GPIO5 (hall sensor, not Confirm): {SOURCE_PATH.relative_to(PROJECT_DIR)}")


patch_picco_gpio5()
