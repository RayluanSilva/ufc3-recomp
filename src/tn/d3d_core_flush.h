// ufc3 port (copy group), NEW (no 2K14 file): the dirty-state flush UFC inlined into its clear core 0x8238E000 and its resolve
// core 0x8238C3A0. In 2K14 these cores left the flush to the draw writer's helpers; in UFC each carries a PARTIAL copy of the
// draw writer's flush, read instruction by instruction (the two copies are identical):
//
//   clear core   0x8238E14C-0x8238E2F0 (after the empty-rectangle exit 0x8238E13C-E148, before the clear's own packets)
//   resolve core 0x8238C95C-0x8238CB00 (after the front half, only when the parameter block, entry+116 / 436(r1), is 0)
//
//   main  = +16:  if (+40 & main) the HiZ pre-pass 0x8237E230 (r4 = main, r5 = +10560; its result is stored back to +16)
//                 if main & 0xFFF               runs 0x2200 from +10548, rldicr(main,52,11);   main &= ~0xFFF
//                 if main & 0x1F000             runs 0x2180 from +10528, rldicr(main,47,4);    main &= ~0x1F000
//                 if main & (0xFFFF << 42)      runs 0x2000 from +10368, rldicr(main,6,15);    main &= ~(0xFFFF << 42)
//                 if main & 0x3FFFFE00000       runs 0x2100 from +10444, rldicr(main,22,20);   main &= ~0x3FFFFE00000
//   fetch = +24:  if fetch & (0x1FFFFF << 34)   runs 0x2280 from +10596, rldicr(fetch,9,20);   fetch &= ~(0x1FFFFF << 34)
//   misc  = +32:  if misc & 0x3FFFFFFFFF        runs 0x2300 from +10680, rldicr(misc,26,37);   misc &= ~0x3FFFFFFFFF
//   (each run through the run former 0x8237E5C8: r4 the rotated mask, r5 the first register, r6 the shadow)
//
// NOT flushed by the cores (left pending for the next draw, as the original leaves them): the VS / PS float masks +0 / +8,
// the shader bind (main bits 17-20), the fetch constants (fetch low word), the misc groups 0x2380 / clip planes / 0x4900.
// These are exactly the blocks F1's IndexedDraw builds (d3d_layer.h) with the same rotations, so the runs below are written as
// an F1 token packet (opcode 0x7C, magic 0xD3D10002, F1's sequence counter) ahead of the copy record: the SDK applies them to
// its register file in the same order as the original's packets. Then the masks are cleared as the listing clears them.
//
// The state-dependent pending flush 0x82374A08 (2K14 0x82CB21F8) that the clear pass (0x8238DD00-DD28) and the resolve core
// (0x8238CE68) call: writes 0x5C8 = 0x20000, and when byte 11072 & 0x40 also 0xE00 = 1, 0xE40 = 1 (listing 0x82374A34-A74),
// then byte 11072 &= 0x3F, byte 11071 &= 0xFC, +32 top two bits cleared (0x82374A7C-AA0). F1 writes the same three runs.
//
// The HiZ pre-pass case is not described (F1's IndexedDraw falls back on it too): Build() returns false, the caller runs the
// original.
#pragma once

#include <atomic>
#include <bit>
#include <cstdint>
#include <vector>

#include <rex/ppc/context.h>

#include "d3d_layer.h"  // the draw porter's: wwe2k14::d3d_layer::{Ld32, Ld64, St64, WriteRing, g_seq, kTokenOpcode, kTokenMagic}

namespace wwe2k14::d3d_core_flush {

namespace dl = wwe2k14::d3d_layer;

inline uint64_t Rldicr(uint64_t v, unsigned sh, unsigned me) { return std::rotl(v, int(sh)) & (~0ull << (63 - me)); }

// f(first_bit, length) for every run of set bits counted from the most significant bit (the run former's walk; F1's ForRuns).
template <class F>
inline void ForRuns(uint64_t mask, F f) {
  unsigned pos = 0;
  while (mask) {
    const unsigned z = unsigned(std::countl_zero(mask));
    pos += z;
    mask <<= z;
    const unsigned len = unsigned(std::countl_one(mask));
    f(pos, len);
    pos += len;
    mask = len >= 64 ? 0 : mask << len;
  }
}

struct Plan {
  std::vector<uint32_t> items;  // F1 token items (RUN: (1 << 28) | count, first register, values)
  uint64_t main = 0, fetch = 0, misc = 0;  // the masks after the core's flush
  bool store_main = false, store_fetch = false, store_misc = false;
  bool misc_flush = false;  // 0x82374A08 runs too
  void Reset() {
    items.clear();
    main = fetch = misc = 0;
    store_main = store_fetch = store_misc = misc_flush = false;
  }
  void Run(uint32_t first, const uint32_t* v, uint32_t n) {
    items.push_back((1u << 28) | n);
    items.push_back(first);
    items.insert(items.end(), v, v + n);
  }
  void RunFromShadow(const uint8_t* base, uint32_t first, uint32_t shadow, uint32_t n) {
    items.push_back((1u << 28) | n);
    items.push_back(first);
    for (uint32_t i = 0; i < n; ++i) items.push_back(dl::Ld32(base, shadow + 4 * i));
  }
  void Block(const uint8_t* base, uint64_t mask, uint32_t first, uint32_t shadow) {
    ForRuns(mask, [&](unsigned n, unsigned len) { RunFromShadow(base, first + n, shadow + 4 * n, len); });
  }
};
inline thread_local Plan t_plan;

// Reads the device (writes nothing). misc_flush: the caller's path also runs 0x82374A08 after the core flush.
// False: the HiZ pre-pass would run (not described) - the caller must run the original.
inline bool Build(const uint8_t* base, uint32_t dev, bool misc_flush, Plan& p) {
  p.Reset();
  uint64_t main = dl::Ld64(base, dev + 16);
  if (main) {
    if (dl::Ld64(base, dev + 40) & main) return false;  // (0x8238E158-E174 / 0x8238C968-C984)
    const uint64_t in = main;
    if (main & 0xFFFull) {
      p.Block(base, Rldicr(main, 52, 11), 0x2200, dev + 10548);
      main &= ~0xFFFull;
    }
    if (main & 0x1F000ull) {
      p.Block(base, Rldicr(main, 47, 4), 0x2180, dev + 10528);
      main &= ~0x1F000ull;
    }
    if (main & (0xFFFFull << 42)) {
      p.Block(base, Rldicr(main, 6, 15), 0x2000, dev + 10368);
      main &= ~(0xFFFFull << 42);
    }
    if (main & 0x000003FFFFE00000ull) {
      p.Block(base, Rldicr(main, 22, 20), 0x2100, dev + 10444);
      main &= ~0x000003FFFFE00000ull;
    }
    p.main = main;
    p.store_main = main != in;
  }
  uint64_t fetch = dl::Ld64(base, dev + 24);
  if (fetch & (0x1FFFFFull << 34)) {
    p.Block(base, Rldicr(fetch, 9, 20), 0x2280, dev + 10596);
    p.fetch = fetch & ~(0x1FFFFFull << 34);
    p.store_fetch = true;
  }
  uint64_t misc = dl::Ld64(base, dev + 32);
  if (misc & 0x3FFFFFFFFFull) {
    p.Block(base, Rldicr(misc, 26, 37), 0x2300, dev + 10680);
    p.misc = misc & ~0x3FFFFFFFFFull;
    p.store_misc = true;
  }
  if (misc_flush) {  // 0x82374A08's registers (listing 0x82374A34-0x82374A74)
    p.misc_flush = true;
    static constexpr uint32_t k5c8 = 0x20000, k1 = 1;
    p.Run(0x5C8, &k5c8, 1);
    if (base[dev + 11072] & 0x40) {
      p.Run(0xE00, &k1, 1);
      p.Run(0xE40, &k1, 1);
    }
  }
  return true;
}

// The device side only (owner mode: no packets): the masks as the core leaves them, then 0x82374A08's stores.
inline void CommitDevice(uint8_t* base, uint32_t dev, const Plan& p) {
  if (p.store_main) dl::St64(base, dev + 16, p.main);
  if (p.store_fetch) dl::St64(base, dev + 24, p.fetch);
  if (p.store_misc) dl::St64(base, dev + 32, p.misc);
  if (p.misc_flush) {  // (0x82374A7C-0x82374AA0)
    base[dev + 11072] = uint8_t(base[dev + 11072] & 0x3F);
    base[dev + 11071] = uint8_t(base[dev + 11071] & 0xFC);
    dl::St64(base, dev + 32, dl::Ld64(base, dev + 32) & 0x3FFFFFFFFFFFFFFFull);
  }
}

// Writes the runs as one F1 token (when there are any) through the ring, then the device side. The run total is bounded (the six
// blocks are at most 12 + 5 + 16 + 21 + 21 + 38 registers, plus 3 for 0x82374A08), far below F1's 8192-dword token limit.
inline void Commit(PPCContext& ctx, uint8_t* base, uint32_t dev, const Plan& p) {
  if (!p.items.empty()) {
    static thread_local std::vector<uint32_t> tok;
    tok.clear();
    const uint32_t payload = 2 + uint32_t(p.items.size());
    tok.push_back(0xC0000000u | ((payload - 1) << 16) | (dl::kTokenOpcode << 8));
    tok.push_back(dl::kTokenMagic);
    tok.push_back(dl::g_seq.fetch_add(1, std::memory_order_relaxed) + 1);  // (F1's counter: the SDK checks it for gaps)
    tok.insert(tok.end(), p.items.begin(), p.items.end());
    dl::WriteRing(ctx, base, dev, tok.data(), uint32_t(tok.size()));
  }
  CommitDevice(base, dev, p);
}

}  // namespace wwe2k14::d3d_core_flush
