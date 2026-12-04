"""
Picco frontlight: a dimmable floor below stock's dimmest LUT row.

Stock's dimmest row still runs the LM3630A driver at a 23-28 mA full-scale
current (I_FS = 5 mA + 0.75 mA * code), which reads as bright in a dark room
-- the slider's lowest setting (1%) was not dim enough for reading at night.
Adds a synthetic floor row below stock's minimum (brightness code 1 at
full-scale code 0, 5 mA, the dimmest setting the driver can hold), keeping
stock's channel on/off pattern; the slider now runs floor -> stock minimum
over roughly 1-22% and stock's own ten rows over the rest, still on a
t^1.5-shaped curve so the dim end keeps its resolution.

This is an InkCap-local patch, not upstream Free-Ink/freeink-sdk -- adapted
from InsiderPhD/freeink-sdk (branch katiepoint/gray16-respread, commit
7c47eb7). It is applied here, at build time, rather than as a submodule
commit, so the freeink-sdk pin can stay on a real, fetchable upstream
commit; see ~/.claude/CLAUDE.md's "Patching freeink-sdk at build time"
entry for why and for the general pattern this follows.
"""

from pathlib import Path

Import("env")  # noqa: F821 (SCons-injected global)


PROJECT_DIR = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
SOURCE_PATH = PROJECT_DIR / "freeink-sdk" / "libs" / "hardware" / "FrontlightManager" / "src" / "FrontlightManager.cpp"

FLOOR_MARKER = "// InkCap: a synthetic floor row below stock's dimmest LUT row."
FLOOR_ORIGINAL = """  // Spend more of the slider on low light, where a change is easiest to see.
  const float brightness = (_brightness - 1) / 99.0f;
  const float step = 9.0f * brightness * std::sqrt(brightness);
  const float warmth = (9 * _warmPercent) / 100.0f;
  const int b = step >= 9 ? 8 : static_cast<int>(step);
  const int w = warmth >= 9 ? 8 : static_cast<int>(warmth);
  const float bf = step - b;
  const float wf = warmth - w;
  const auto blend = [&](int field) {
    const float lo = (1 - bf) * PICCO_FL_LUT[w][b][field] + bf * PICCO_FL_LUT[w][b + 1][field];
    const float hi = (1 - bf) * PICCO_FL_LUT[w + 1][b][field] + bf * PICCO_FL_LUT[w + 1][b + 1][field];
    return static_cast<uint8_t>((1 - wf) * lo + wf * hi + 0.5f);
  };
"""
FLOOR_PATCHED = f"""  // Spend more of the slider on low light, where a change is easiest to see.
  {FLOOR_MARKER} Stock's dimmest row
  // (PICCO_FL_LUT[w][0]) still runs the driver at a 23-28 mA full-scale current
  // (LM3630A: I_FS = 5 mA + 0.75 mA * code), which reads as bright in a dark
  // room. The floor row keeps stock's channel on/off pattern but drops the lit
  // channels to brightness code 1 at full-scale code 0 (5 mA), the dimmest
  // setting the driver can hold. The slider runs floor -> stock minimum over
  // roughly 1-22% (step < 0) and stock's ten rows over the rest, still on a
  // t^1.5 curve so the dim end keeps its resolution.
  const float t = (_brightness - 1) / 99.0f;
  const float step = 10.0f * t * std::sqrt(t) - 1.0f;  // -1 = floor row, 9 = stock maximum
  const float warmth = (9 * _warmPercent) / 100.0f;
  const int b = step >= 9 ? 8 : static_cast<int>(std::floor(step));  // -1..8
  const int w = warmth >= 9 ? 8 : static_cast<int>(warmth);
  const float bf = step - b;
  const float wf = warmth - w;
  const auto row = [](int wi, int bi, int field) -> float {{
    if (bi >= 0) return PICCO_FL_LUT[wi][bi][field];
    return field < 2 ? (PICCO_FL_LUT[wi][0][field] ? 1.0f : 0.0f) : 0.0f;
  }};
  const auto blend = [&](int field) {{
    const float lo = (1 - bf) * row(w, b, field) + bf * row(w, b + 1, field);
    const float hi = (1 - bf) * row(w + 1, b, field) + bf * row(w + 1, b + 1, field);
    return static_cast<uint8_t>((1 - wf) * lo + wf * hi + 0.5f);
  }};
"""


def _apply(text: str, marker: str, original: str, patched: str, label: str) -> str:
    if marker in text:
        if text.count(patched) != 1:
            raise RuntimeError(f"Corrupt Picco frontlight-floor {label} patch in {SOURCE_PATH}")
        return text
    if text.count(original) != 1:
        raise RuntimeError(f"Unsupported Picco frontlight-floor {label} shape in {SOURCE_PATH}; "
                            "refusing an unverified patch")
    return text.replace(original, patched, 1)


def patch_picco_frontlight_floor() -> None:
    if not SOURCE_PATH.is_file():
        print(f"WARNING: freeink-sdk submodule not initialized; cannot patch {SOURCE_PATH}")
        return
    original_text = SOURCE_PATH.read_text()
    text = _apply(original_text, FLOOR_MARKER, FLOOR_ORIGINAL, FLOOR_PATCHED, "applyPicco() brightness curve")
    if text == original_text:
        return
    SOURCE_PATH.write_text(text)
    print(f"Patched Picco frontlight floor: {SOURCE_PATH.relative_to(PROJECT_DIR)}")


patch_picco_frontlight_floor()
