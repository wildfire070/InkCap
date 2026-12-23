#pragma once
class FontCacheManager {
 public:
  bool scanning = false;
  bool isScanning() const { return scanning; }
  void beginSdLayoutKerning(int) {}
  void releaseSdLayoutKerning() {}
  void releaseSdFontCaches() {}
  void releaseSdFontCachesKeepingAdvances(int) {}
};
