"""
Let a caller ask fui::bookCard() for long-press, matching every other
FreeInkUI component (TabBarProps/list rows/the grid all expose their own
inputMask field the caller sets -- see e.g. Bookshelf's
tabsProps.inputMask = InputTouch | InputLongPress).

BookCardProps has no such field: bookCard()'s own internal frame.hit() call
hardcodes InputDefault (InputTouch | InputFocus | InputConfirm -- no
InputLongPress bit at all), so a card built from this component can never
dispatch a long-press event no matter what its caller's own onEvent handler
does with event.longPress. This is what left Bookshelf's featured/currently-
reading cards with no long-press book-action menu at all (confirmed:
onFeaturedEvent() already has correct event.longPress handling, calling
showBookActionMenu() exactly like every other long-press site in that file --
it was simply never reached, since no gesture bookCard() recognizes ever sets
event.longPress true).

Adds a BookCardProps::inputMask field (default InputDefault, so every
existing caller -- CoverGridHomeUi's own bookCard() use included -- keeps its
exact current behavior unless it opts in) and threads it through to the one
frame.hit() call in place of the hardcoded constant.

This is an InkCap-local patch, not upstream Free-Ink/freeink-sdk. It is
applied here, at build time, rather than as a submodule commit, so the
freeink-sdk pin can stay on a real, fetchable upstream commit; see
~/.claude/CLAUDE.md's "Patching a vendored/submodule dependency at build
time" entry for why and for the general pattern this follows.
"""

from pathlib import Path

Import("env")  # noqa: F821 (SCons-injected global)


PROJECT_DIR = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
SOURCE_PATH = (PROJECT_DIR / "freeink-sdk" / "libs" / "ui" / "FreeInkUI" / "include" / "components" / "media" /
               "book-card.h")

FIELD_MARKER = "// InkCap: lets a caller opt into long-press (see patch_book_card_longpress.py)."
FIELD_ORIGINAL = """  bool (*coverPainter)(DrawTarget& target, Rect rect, const BookCardProps& props, void* userData) = nullptr;
  void* coverPainterUserData = nullptr;
};
"""
FIELD_PATCHED = f"""  bool (*coverPainter)(DrawTarget& target, Rect rect, const BookCardProps& props, void* userData) = nullptr;
  void* coverPainterUserData = nullptr;
  {FIELD_MARKER}
  uint16_t inputMask = InputDefault;
}};
"""

HIT_MARKER = "// InkCap: props.inputMask, not a hardcoded InputDefault -- see patch_book_card_longpress.py."
HIT_ORIGINAL = """  if (props.action != NO_ACTION && props.enabled) {
    frame.hit(ensureMinTouchRect(rect, frame.device().minTouchSize, frame.screen()), props.action, props.value,
              InputDefault, state);
  }
"""
HIT_PATCHED = f"""  if (props.action != NO_ACTION && props.enabled) {{
    {HIT_MARKER}
    frame.hit(ensureMinTouchRect(rect, frame.device().minTouchSize, frame.screen()), props.action, props.value,
              props.inputMask, state);
  }}
"""


def _apply(text: str, marker: str, original: str, patched: str, label: str) -> str:
    if marker in text:
        if text.count(patched) != 1:
            raise RuntimeError(f"Corrupt BookCardProps {label} patch in {SOURCE_PATH}")
        return text
    if text.count(original) != 1:
        raise RuntimeError(f"Unsupported book-card.h {label} shape in {SOURCE_PATH}; "
                            "refusing an unverified patch")
    return text.replace(original, patched, 1)


def patch_book_card_longpress() -> None:
    if not SOURCE_PATH.is_file():
        print(f"WARNING: freeink-sdk submodule not initialized; cannot patch {SOURCE_PATH}")
        return
    original_text = SOURCE_PATH.read_text()
    text = original_text
    text = _apply(text, FIELD_MARKER, FIELD_ORIGINAL, FIELD_PATCHED, "inputMask field")
    text = _apply(text, HIT_MARKER, HIT_ORIGINAL, HIT_PATCHED, "frame.hit() call")
    if text == original_text:
        return
    SOURCE_PATH.write_text(text)
    print(f"Patched BookCardProps long-press support: {SOURCE_PATH.relative_to(PROJECT_DIR)}")


patch_book_card_longpress()
