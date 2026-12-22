// ufc3: the match phase word (0x83578D74; meanings in screen_navi.cpp), in the original game's numbers.
// Undisputed Reborn counts one more: its menus are at 8 (original 7), a fight at A (9), the cinematics at B (A), the end at C (B)
// (phone log 2026-12-22, ufc3_007).
#pragma once

#include <cstdint>

namespace ufc3 {
inline uint32_t MatchPhase(const uint8_t* base) {
  const uint32_t phase = __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + 0x83578D74u));
#if defined(UFC3_REBORN)
  return phase ? phase - 1 : 0;
#else
  return phase;
#endif
}
}  // namespace ufc3
