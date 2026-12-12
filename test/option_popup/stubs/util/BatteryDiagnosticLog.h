#pragma once

// Minimal stand-in: this test never enables FREEINK_DEVICE_PICCO, so none of
// OptionPopup.h's real BatteryDiagnosticLog:: calls (all guarded behind
// #if FREEINK_DEVICE_PICCO && CROSSINK_BATTERY_DIAG_LOG) are compiled in.
// Only the unconditional #include needs to resolve.
namespace BatteryDiagnosticLog {
inline bool enabled() { return false; }
}  // namespace BatteryDiagnosticLog
