// Offline harness shim of src/native_fn.h: only what a spec header needs (no cvars, logging or hooks).
#pragma once
#include <cstdint>
#include <string>
#include <rex/system/xmemory.h>
#define REXCVAR_DECLARE(t, n) inline t FLAGS_##n{}
#define REXCVAR_GET(n) FLAGS_##n
namespace ufc3::native_fn {
enum class Mode : uint8_t { kOff, kVerify, kOn, kLean, kLeanPoison, kVerifyLean };
enum : uint32_t { kR3 = 1, kR4 = 2, kF1 = 4, kV2 = 8, kCr = 16 };
inline uint8_t* Host(uint8_t* base, uint32_t addr) { return rex::memory::GuestPtr(base, addr); }
inline Mode ModeFromCvar(const std::string&) { return Mode::kOff; }
struct Ranges { struct Range { uint32_t addr, size; }; Range r[16]; int n = 0; bool overflow = false;
  void Add(uint32_t a, uint32_t s) { if (s && n < 16) r[n++] = {a, s}; } };
}
