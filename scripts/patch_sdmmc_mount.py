"""
Skip the OEM SD power cycle on the first SDMMC mount attempt.

Every boot here is a deep-sleep wake or a reset, and the sleep path drives the
SD enable pin to its off level and gpio_hold_en()s it for the whole sleep (see
PowerManager::holdRailOff in freeink-sdk) -- so the OEM mountSD sequence's 80ms
"off" leg is already paid before SdmmcBlockDevice::begin() ever runs. Only a
short power-up settle is owed on the first attempt; a failed first attempt
still falls through to the full OEM cycle on the retries, so a cold boot or
any case where the premise doesn't hold self-heals instead of failing.
~200ms of the measured ~269ms X4 Pro SD mount.

This is an InkCap-local patch, not upstream Free-Ink/freeink-sdk -- adapted
from InsiderPhD/freeink-sdk (branch crosspoint, commit f7ecdae7). It is
applied here, at build time, rather than as a submodule commit, so the
freeink-sdk pin can stay on a real, fetchable upstream commit; see
~/.claude/CLAUDE.md's "Patching a vendored/submodule dependency at build
time" entry for why and for the general pattern this follows.
"""

from pathlib import Path

Import("env")  # noqa: F821 (SCons-injected global)


PROJECT_DIR = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
SOURCE_PATH = PROJECT_DIR / "freeink-sdk" / "libs" / "hardware" / "SDCardManager" / "src" / "SdmmcBlockDevice.cpp"

MOUNT_LOOP_MARKER = "// InkCap: first attempt skips the OEM power cycle."
MOUNT_LOOP_ORIGINAL = """  for (int attempt = 0; attempt < 4; attempt++) {
    if (sdPwr >= 0 && BoardConfig::ACTIVE.sd.powerCycleOnMount) {
      digitalWrite(sdPwr, HIGH);
      delay(80);
      digitalWrite(sdPwr, LOW);  // run with the enable held LOW
      delay(120);
    } else if (sdPwr >= 0) {
      digitalWrite(sdPwr, BoardConfig::ACTIVE.sd.powerActiveHigh ? HIGH : LOW);  // keep the rail on
    }
"""
MOUNT_LOOP_PATCHED = f"""  for (int attempt = 0; attempt < 4; attempt++) {{
    if (sdPwr >= 0 && BoardConfig::ACTIVE.sd.powerCycleOnMount && attempt > 0) {{
      digitalWrite(sdPwr, HIGH);
      delay(80);
      digitalWrite(sdPwr, LOW);  // run with the enable held LOW
      delay(120);
    }} else if (sdPwr >= 0 && BoardConfig::ACTIVE.sd.powerCycleOnMount) {{
      {MOUNT_LOOP_MARKER} Every boot here is a deep-sleep
      // wake or a reset, and the sleep path drives this pin to its off level and
      // gpio_hold_en()s it for the whole sleep (PowerManager::holdRailOff), so the
      // 80ms "off" leg above is already paid before begin() ever runs -- only a
      // short power-up settle is owed. ~200 of the X4 Pro's ~269ms SD mount. A
      // failed first attempt falls into the OEM cycle on the retries.
      digitalWrite(sdPwr, LOW);
      delay(20);
    }} else if (sdPwr >= 0) {{
      digitalWrite(sdPwr, BoardConfig::ACTIVE.sd.powerActiveHigh ? HIGH : LOW);  // keep the rail on
    }}
"""

MOUNT_LOG_MARKER = "// InkCap: which attempt mounted -- the short settle or the OEM power cycle."
MOUNT_LOG_ORIGINAL = """    e = sdmmc_read_sectors(card, _dmaBuffer, 0, 1);
    mountErr = e;
    lastFailureWasCardInit = false;
    if (e == ESP_OK) break;
  }
"""
MOUNT_LOG_PATCHED = f"""    e = sdmmc_read_sectors(card, _dmaBuffer, 0, 1);
    mountErr = e;
    lastFailureWasCardInit = false;
    if (e == ESP_OK) {{
      {MOUNT_LOG_MARKER}
      if (Serial && sdPwr >= 0 && BoardConfig::ACTIVE.sd.powerCycleOnMount)
        Serial.printf("[%lu] [SD] SDMMC mounted on attempt %d (%s)\\n", millis(), attempt + 1,
                      attempt == 0 ? "short settle" : "OEM power cycle");
      break;
    }}
  }}
"""


def _apply(text: str, marker: str, original: str, patched: str, label: str) -> str:
    if marker in text:
        if text.count(patched) != 1:
            raise RuntimeError(f"Corrupt SD mount {label} patch in {SOURCE_PATH}")
        return text
    if text.count(original) != 1:
        raise RuntimeError(f"Unsupported SdmmcBlockDevice::begin() {label} shape in {SOURCE_PATH}; "
                            "refusing an unverified patch")
    return text.replace(original, patched, 1)


def patch_sdmmc_mount() -> None:
    if not SOURCE_PATH.is_file():
        print(f"WARNING: freeink-sdk submodule not initialized; cannot patch {SOURCE_PATH}")
        return
    original_text = SOURCE_PATH.read_text()
    text = original_text
    text = _apply(text, MOUNT_LOOP_MARKER, MOUNT_LOOP_ORIGINAL, MOUNT_LOOP_PATCHED, "power-cycle loop")
    text = _apply(text, MOUNT_LOG_MARKER, MOUNT_LOG_ORIGINAL, MOUNT_LOG_PATCHED, "mount-success log")
    if text == original_text:
        return
    SOURCE_PATH.write_text(text)
    print(f"Patched SD mount power cycle: {SOURCE_PATH.relative_to(PROJECT_DIR)}")


patch_sdmmc_mount()
