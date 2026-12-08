// ufc3 port (shared helper) of wwe2k14 src/run_log.h: this run's log number and capture folder. The logs folder is scanned for
// ReXGlue's sequential "ufc3_NNN.log" (2K14: "wwe2k14_NNN.log"). Our own files use the number, never the "ufc3_" prefix.
// platform/compat.h of 2K14 is not ported: <windows.h> directly on Windows, <unistd.h> elsewhere (Android).

#pragma once

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace wwe2k14 {

inline constexpr const char kLogPrefix[] = "ufc3_";  // UFC: 2K14 "wwe2k14_"
inline constexpr size_t kLogPrefixLen = sizeof(kLogPrefix) - 1;

// This run's log number: the newest logs/ufc3_NNN.log, which ReXGlue creates at startup. -1 if none.
inline int ScanNewestLogNumber() {
  int newest = -1;
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::current_path() / "logs", ec)) {
    const std::string stem = entry.path().stem().string();
    if (entry.path().extension() != ".log" || stem.rfind(kLogPrefix, 0) != 0) continue;
    const std::string digits = stem.substr(kLogPrefixLen);
    if (digits.empty() || digits.find_first_not_of("0123456789") != std::string::npos) continue;
    newest = std::max(newest, std::stoi(digits));
  }
  return newest;
}
// Taken ONCE and kept (a later scan could see another instance's newer log).
inline int CurrentLogNumber() {
  static std::atomic<int> cached{-1};
  int v = cached.load(std::memory_order_acquire);
  if (v >= 0) return v;
  v = ScanNewestLogNumber();
  if (v < 0) return v;
  int expected = -1;
  cached.compare_exchange_strong(expected, v, std::memory_order_acq_rel);
  return cached.load(std::memory_order_acquire);
}

// This run's own capture folder: captures\NNN_pPID. Fixed on first use. Not created here.
inline std::filesystem::path RunCaptureDir() {
  static const std::filesystem::path dir = [] {
#ifdef _WIN32
    const unsigned long pid = GetCurrentProcessId();
#else
    const unsigned long pid = static_cast<unsigned long>(getpid());
#endif
    char name[48];
    std::snprintf(name, sizeof name, "%03d_p%lu", std::max(CurrentLogNumber(), 0), pid);
    return std::filesystem::current_path() / "captures" / name;
  }();
  return dir;
}

}  // namespace wwe2k14
