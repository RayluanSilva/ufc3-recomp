// ufc3 (2026-12-22, diagnostic): a watch over the spring grids (nf/spring_step.h, nf/spring_grid.h) for the corner flag that
// sometimes explodes into huge triangles. Reads only; logs at warning level (the quiet log keeps it). --ufc3_spring_watch.
//   [spring] grid: each grid object once, at its setup. [spring] BAD: a node whose step left it non-finite, over kFar from its
//   anchor or moved over kJump in one step: its state before and after the step, and the collision probe's.
//   Units are the game's; the limits only pick what to log.
#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <string>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "cloth.h"

REXCVAR_DECLARE(bool, ufc3_spring_watch);

namespace ufc3::nf_spring_watch {

using nf_cloth::LoadF;
using nf_cloth::U32;

constexpr float kFar = 1000.f, kJump = 200.f;

struct Vec {
  float x, y, z;
};
inline Vec Get(uint8_t* base, uint32_t a) { return {float(LoadF(base, a)), float(LoadF(base, a + 4)), float(LoadF(base, a + 8))}; }
inline bool Over(const Vec& a, const Vec& b, float limit) {  // (true for NaN)
  return !(std::fabs(a.x - b.x) < limit && std::fabs(a.y - b.y) < limit && std::fabs(a.z - b.z) < limit);
}
inline std::string Text(const Vec& v) { return fmt::format("({:.4g} {:.4g} {:.4g})", v.x, v.y, v.z); }

// Around one step of node o.
class Step {
 public:
  Step(uint8_t* base, uint32_t o, bool probe) : base_(base), o_(o), probe_(probe), on_(REXCVAR_GET(ufc3_spring_watch)) {
    if (on_) pos_ = Get(base, o + 48), vel_ = Get(base, o + 64), acc_ = Get(base, o + 80);
  }
  void Check(double dt) const {
    if (!on_) return;
    const Vec pos = Get(base_, o_ + 48), anchor = Get(base_, o_ + 16);
    if (!Over(pos, anchor, kFar) && !Over(pos, pos_, kJump)) [[likely]] return;
    Report(pos, anchor, dt);
  }

 private:
  [[gnu::noinline]] void Report(const Vec& pos, const Vec& anchor, double dt) const {
    static std::atomic<uint32_t> count{0};
    const uint32_t n = count.fetch_add(1) + 1;
    if (n > 24 && (n & (n - 1))) return;  // the first 24, then the powers of two
    const uint32_t p = U32(base_, o_ + 240);
    REXLOG_WARN("[spring] BAD {} node {:08X} probe {} dt {:.5g}: anchor {} pos {} -> {} vel {} -> {} acc {} -> {}; damping {:.4g} speed limit {:.4g} "
                "reach {:.4g} stiffness {:.4g}", n, o_, probe_, dt, Text(anchor), Text(pos_), Text(pos), Text(vel_), Text(Get(base_, o_ + 64)), Text(acc_),
                Text(Get(base_, o_ + 80)), LoadF(base_, o_ + 132), LoadF(base_, o_ + 136), LoadF(base_, o_ + 140), LoadF(base_, o_ + 160));
    if (p) {
      REXLOG_WARN("[spring] BAD {} probe {:08X}: world {:08X} hit {} origin {} result {} ray {} offset {}", n, p, U32(base_, p + 16), U32(base_, p + 80),
                  Text(Get(base_, p + 32)), Text(Get(base_, p + 48)), Text(Get(base_, p + 64)), Text(Get(base_, o_ + 112)));
    }
  }
  uint8_t* base_;
  uint32_t o_;
  bool probe_, on_;
  Vec pos_{}, vel_{}, acc_{};
};

// At a grid's setup (every step of the grid): the first sight of each.
inline void Grid(uint8_t* base, uint32_t o) {
  if (!REXCVAR_GET(ufc3_spring_watch)) return;
  static std::atomic<uint32_t> seen[32];
  for (auto& s : seen) {
    uint32_t v = s.load(std::memory_order_relaxed);
    if (v == o) return;
    if (v == 0 && s.compare_exchange_strong(v, o)) {
      const uint32_t nodes = U32(base, o + 24), count = U32(base, o + 16);
      const uint32_t last = nodes + (count ? count - 1 : 0) * 256;
      REXLOG_WARN("[spring] grid {:08X}: {} nodes at {:08X}, {}x{} kind {}, first anchor {} last anchor {}, speed limit {:.4g} reach {:.4g}, mode {}", o, count,
                  nodes, U32(base, o + 64), U32(base, o + 68), U32(base, o + 20), Text(Get(base, nodes + 16)), Text(Get(base, last + 16)),
                  LoadF(base, nodes + 136), LoadF(base, nodes + 140), U32(base, 0x8333A0B0u + 5472u));
      return;
    }
    if (v == o) return;
  }
}

}  // namespace ufc3::nf_spring_watch
