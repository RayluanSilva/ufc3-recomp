// ufc3 (2026-12-22): a native version of sub_830B8C38, the ray cast through a three-axis sweep-and-prune broad phase (Havok's
// hkp3AxisSweep::castRay by its shape; reached through a vtable), written from the UFC listing and its generated C++.
//
// r3 = the sweep T: +64 offset, +96 scale (vectors), +160 nodes (16 bytes each, +12 = the user handle), +164 node count,
//   +172 three axes {endpoints, count, -} of sorted endpoints {u16 value, u16 node}; node 0 is the end marker;
//   +220 the rounding offset.
// r4 = the input: +0 from (vector), +16 casts, +20 the targets, +24 their stride, +28 a cached set of axes or 0.
// r5 = the collectors, r6 = their stride. A collector's vtable slot 1 (collector, handle, cast) returns a fraction in f1.
// Returns nothing.
//   1. The start point is quantized (scale, clamp, a biasing add, 16 bits of the float). One byte per node is taken from the heap
//      object at K 0x8327BCC4 (slot 3; slot 4 frees it), zeroed, and each axis's endpoints are walked from the nearer end up to
//      the start point, flipping 0x11 << axis per endpoint: 0x77 = the start point is inside the node's box.
//   2. The fractions (one float per cast) come from the thread's stack allocator (inline, or sub_824BE8C8 / sub_824BEBF0).
//   3. Every node at 0x77 with an even handle is reported to every collector; each fraction keeps the minimum.
//   4. Each cast walks the three axes' endpoints in the order of their times, flipping the high nibble; a node that reaches
//      7 on it (even handle) is reported. Node 0 closes the axis (its time becomes K, 2.0). Between casts: high nibble = low.
//
// FP mode: off at exit. On over 1 and the allocator calls, as in the original; the original then writes the FPCR twice or more
//   per endpoint step (VMX on, scalar off). Here step 4 never writes it: the flushed subtraction to - from is flushed by hand,
//   and when every inverse / base is 0 or at least 2^-100, no product, difference or time can be denormal (they are multiples
//   of 2^-123), so flushing changes nothing. Other casts (denormal-range input) take the same code with a flush window
//   around each operation.
// Guest and indirect calls are all kept: same order, r1, lr, arguments (r3-r5) and FP mode. The size word is in guest memory
//   (r1+116) because the allocator writes it. Two reads of uninitialized frame words (r1+118 under a mask, r1+240 the step of
//   an axis the ray is parallel to) are done as in the original.
// Falls back to the original before any side effect when r1, T or the input is not 16-byte aligned or the axis table is
//   not made of 0..2.
// Not reproduced (lean): the dead stack and the volatile registers left.
//
// Verify in game is NOT possible: the collectors have side effects (they collect hits), so VerifyEligible is always false.
//
// Offline check (tools/equiv/equiv_sweep_cast.cpp on the phone, 2026-12-22): 2 x 60,000 cases (seeds 1, 2; every callee a
//   stand-in that logs its arguments and a hash of memory, then changes memory): 0 differing words, call logs, non-volatile
//   registers or FP modes; 135 of the original's 136 branch sides hit (not hit: a node count of exactly -16).
//   Speed (same harness, empty callees, 24..200 nodes): about 3x (e.g. 60 nodes 7.2 -> 2.2 us, 200 nodes 28 -> 8.5 us).
//
// --ufc3_nf_sweep_cast = off | lean (default lean since v0.2.4: offline check + fights played with it on).

#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc/intrinsics.h>
#include <simde/x86/sse4.1.h>

#include "ufc3_pch.h"  // REX_CALL_INDIRECT_FUNC
#include "../native_fn.h"
#include "spring_grid.h"

REXCVAR_DECLARE(std::string, ufc3_nf_sweep_cast);

REX_EXTERN(__imp__sub_830B8C38);
REX_EXTERN(sub_824BE8C8);
REX_EXTERN(sub_824BEBF0);

namespace ufc3::nf_sweep_cast {

using nf_cloth::Bits;
using nf_cloth::F;
using nf_cloth::FBits;
using nf_cloth::Ld;
using nf_cloth::LoadF;
using nf_cloth::PutU32;
using nf_cloth::U16;
using nf_cloth::U32;
using nf_cloth::V;
using nf_spring_grid::Off;

constexpr uint32_t kHeap = 0x83280000u - 17212u;     // lis -31960
constexpr uint32_t kClamp = 0x83350000u + 13696u;    // lis -31947
constexpr uint32_t kBias = 0x83350000u + 13664u;
constexpr uint32_t kOne = 0x82180000u - 21656u;      // lis -32232: the first fraction
constexpr uint32_t kDone = 0x82000000u + 4872u;      // f26
constexpr uint32_t kFar = 0x82000000u + 8928u;       // f27
constexpr uint32_t kEps = 0x82070000u - 19488u;      // f31
constexpr uint32_t kZero = 0x82140000u - 25124u;     // f30
constexpr uint32_t kFlip = 0x821A0000u + 5376u + 16u;  // the bit each axis flips
constexpr uint32_t kLane = 0x821A0000u + 5504u;      // one lane mask per axis
constexpr uint32_t kLow = 0x821A0000u + 5552u;       // 0x0000FFFF
constexpr uint32_t kAxis = 0x821A0000u + 5568u;      // 0 1 2
constexpr uint32_t kFrame = 544;

inline void Indirect(PPCContext& ctx, uint8_t* base, uint32_t fn, uint32_t lr) {
  ctx.ctr.u64 = fn;
  ctx.lr = lr;
  REX_CALL_INDIRECT_FUNC(fn);
}
// The collector's slot 1: f1.
inline double Collect(PPCContext& ctx, uint8_t* base, uint32_t col, uint32_t handle_at, uint32_t cast, uint32_t lr) {
  const uint32_t vt = U32(base, col);
  ctx.r5.u64 = cast;
  ctx.r3.u64 = col;
  ctx.r4.u64 = U32(base, handle_at);
  Indirect(ctx, base, U32(base, vt + 4), lr);
  Off(ctx);  // the callee may return with flush on
  return ctx.f1.f64;
}
inline double Least(double f, double f1) { return F(f - f1) >= 0.0 ? f1 : f; }  // fsubs, fsel

// Step 1's quantization; leaves flush on. q: guest element order.
[[gnu::noinline]] inline void Quantize(PPCContext& ctx, uint8_t* base, uint32_t t, uint32_t in, uint32_t* q) {
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushMode();
  asm volatile("" ::: "memory");
  const V a = simde_mm_mul_ps(simde_mm_add_ps(Ld(base, in), Ld(base, t + 64)), Ld(base, t + 96));
  const V b = rex::ppc::simde_mm_vmaxfp(rex::ppc::simde_mm_vminfp(a, Ld(base, kClamp)), simde_mm_setzero_ps());
  const V c = simde_mm_add_ps(b, Ld(base, kBias));
  const simde__m128i i =
      simde_mm_and_si128(simde_mm_srli_epi32(simde_mm_castps_si128(c), 7), simde_mm_set1_epi32(0xFFFF));
  simde_mm_storeu_si128(reinterpret_cast<simde__m128i*>(q), simde_mm_shuffle_epi32(i, 0x1B));
  asm volatile("" ::: "memory");
}

// One axis: flip `flip` for every endpoint between an end and q. Returns the first endpoint above q (found from below or above).
inline uint32_t Side(uint8_t* base, uint32_t axis, uint32_t q, uint8_t* bits, uint8_t flip) {
  const uint32_t n = U32(base, axis + 4), e = U32(base, axis);
  const auto toggle = [&](uint32_t a) { bits[U16(base, a)] ^= flip; };
  if (q < U16(base, uint32_t(int32_t(n) >> 1) * 4 + e)) {
    uint32_t p = e + 4;
    const uint32_t end = (n - 4) * 4 + e;
    while (p < end && U16(base, p + 12) <= q) {
      toggle(p + 2);
      toggle(p + 6);
      toggle(p + 10);
      toggle(p + 14);
      p += 16;
    }
    for (; U16(base, p) <= q; p += 4) toggle(p + 2);
    return p;
  }
  uint32_t p = (n - 2) * 4 + e;
  while (p >= e + 16 && U16(base, p - 12) > q) {
    toggle(p + 2);
    toggle(p - 2);
    toggle(p - 6);
    toggle(p - 10);
    p -= 16;
  }
  for (; U16(base, p) > q; p -= 4) toggle(p + 2);
  return p + 4;
}

// The first byte equal to 0x77 in [cur, end), or end.
inline uint32_t NextInside(uint8_t* base, uint32_t cur, uint32_t end) {
  const simde__m128i k = simde_mm_set1_epi8(0x77);
  while (cur < end && end - cur >= 16) {
    const simde__m128i v = simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(native_fn::Host(base, cur)));
    const simde__m128i m = simde_mm_cmpeq_epi8(v, k);
    if (simde_mm_extract_epi64(m, 0) | simde_mm_extract_epi64(m, 1)) break;
    cur += 16;
  }
  while (cur < end && *native_fn::Host(base, cur) != 0x77) ++cur;
  return cur < end ? cur : end;
}

// A denormal becomes a zero of its sign, as flush-to-zero takes and gives it.
inline V Flushed(V v) {
  const simde__m128i x = simde_mm_castps_si128(v);
  const simde__m128i den = simde_mm_cmpeq_epi32(simde_mm_and_si128(x, simde_mm_set1_epi32(0x7F800000)), simde_mm_setzero_si128());
  return simde_mm_castsi128_ps(simde_mm_andnot_si128(simde_mm_and_si128(den, simde_mm_set1_epi32(0x7FFFFFFF)), x));
}
inline bool Tiny(float f) {  // nonzero below 2^-100
  const uint32_t u = Bits(f) & 0x7FFFFFFFu;
  return u - 1 < (27u << 23) - 1;
}

[[gnu::noinline]] inline bool GeFlush(PPCContext& ctx, float a, float b) {
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(a), "+w"(b) : : "memory");
  bool r = a >= b;
  asm volatile("" : "+r"(r) : : "memory");
  ctx.fpscr.disableFlushModeUnconditional();
  asm volatile("" ::: "memory");
  return r;
}
[[gnu::noinline]] inline V TimeFlush(PPCContext& ctx, V v, V inv, V sub) {
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(v), "+w"(inv), "+w"(sub) : : "memory");
  V r = simde_mm_sub_ps(simde_mm_mul_ps(v, inv), sub);
  asm volatile("" : "+w"(r) : : "memory");
  ctx.fpscr.disableFlushModeUnconditional();
  asm volatile("" ::: "memory");
  return r;
}

struct Walk {  // what one cast's walk needs; arrays by axis
  uint32_t t, col, cast;
  uint8_t* bits;
  uint32_t axis[3];     // K 0..2
  uint32_t junk, low;   // element 0 of the unaligned endpoint load
  V lane[3];            // bit masks, host order = axis order
  float done;
  uint32_t pos[3], step[3];
  alignas(16) float inv[4], sub[4], time[4];
};

template <bool kFlush>
[[gnu::noinline]] inline void RunWalk(PPCContext& ctx, uint8_t* base, Walk& w, double frac) {
  const auto ge = [&](float a, float b) {
    if constexpr (kFlush) return GeFlush(ctx, a, b);
    else return a >= b;
  };
  const V inv = simde_mm_load_ps(w.inv), sub = simde_mm_load_ps(w.sub);
  V time = simde_mm_load_ps(w.time);
  for (;;) {
    alignas(16) float t[4];
    simde_mm_store_ps(t, time);
    float m = t[0];
    uint32_t e = 0;
    if (ge(m, t[1])) m = t[1], e = 1;
    if (ge(m, t[2])) m = t[2], e = 2;
    if (double(m) > frac) return;
    const uint32_t a = w.axis[e];
    const uint32_t step = w.step[a];
    const uint8_t flip = uint8_t(U32(base, kFlip + 4 * a));
    uint32_t p = w.pos[a];
    uint32_t next;
    bool closed = false;
    for (;;) {
      const uint32_t node = U16(base, p + 2);
      const uint8_t b = w.bits[node] ^ flip;
      w.bits[node] = b;
      if (b >= 112) [[unlikely]] {
        if (node == 0) {
          closed = true;
          break;
        }
        const uint32_t h = node * 16 + U32(base, w.t + 160) + 12;
        if (!(U32(base, h) & 1)) frac = Least(frac, Collect(ctx, base, w.col, h, w.cast, 0x830B9584));
      }
      const uint32_t v = U16(base, p);
      p += step;
      next = U16(base, p);
      if (v != next) break;
    }
    w.pos[a] = p;
    if (closed) {
      t[a] = w.done;
      time = simde_mm_load_ps(t);
      continue;
    }
    const V v = simde_mm_set1_ps(float(int32_t(w.junk | (next & w.low))));
    const V n = kFlush ? TimeFlush(ctx, v, inv, sub) : simde_mm_sub_ps(simde_mm_mul_ps(v, inv), sub);
    time = nf_cloth::Sel(time, n, w.lane[a]);
  }
}

// sub_830B8C38.
inline void Run(PPCContext& ctx, uint8_t* base) {
  const uint32_t t = ctx.r3.u32, in = ctx.r4.u32, cols = ctx.r5.u32, stride = ctx.r6.u32;
  Walk w;
  for (uint32_t i = 0; i < 3; ++i) w.axis[i] = U32(base, (kAxis & ~15u) + 4 * i);
  if (((ctx.r1.u32 | t | in) & 15) | (w.axis[0] > 2) | (w.axis[1] > 2) | (w.axis[2] > 2)) [[unlikely]] {
    __imp__sub_830B8C38(ctx, base);
    return;
  }
  const uint64_t r1 = ctx.r1.u64;
  const uint32_t fp = uint32_t(r1) - kFrame;
  ctx.r1.u32 = fp;
  PutU32(base, fp + 588, stride);  // the caller's parameter area, as the original
  PutU32(base, fp + 572, in);
  PutU32(base, fp + 564, t);

  // 1. The start point's cell, the node bytes.
  uint32_t q[4];
  Quantize(ctx, base, t, in, q);
  uint32_t bits = 0, size = U32(base, t + 164) + 16;
  if (size) {
    PutU32(base, fp + 116, size);
    ctx.r3.u64 = kHeap;
    ctx.r4.u64 = fp + 116;
    Indirect(ctx, base, U32(base, U32(base, kHeap) + 12), 0x830B8D2C);
    size = U32(base, fp + 116);
    bits = ctx.r3.u32;
  }
  if (!size) size = 0x80000000u;
  if (const int32_t n = int32_t(U32(base, t + 164)) >> 4; n >= 0) {
    std::memset(native_fn::Host(base, bits & ~15u), 0, (uint32_t(n) + 1) * 16);
  }
  uint8_t* const host_bits = native_fn::Host(base, bits);
  uint32_t axes = U32(base, in + 28);
  if (!axes) axes = t + 172;
  uint32_t start[3];
  for (uint32_t i = 0; i < 3; ++i) start[i] = Side(base, axes + 12 * i, q[i], host_bits, uint8_t(17u << i));

  // 2. The fractions.
  const uint32_t slot = U32(base, ctx.r13.u32) + 8;
  const uint32_t bytes = (U32(base, in + 16) * 4 + 127) & ~127u;
  uint32_t fracs;
  {
    const uint32_t a = U32(base, slot), top = U32(base, a + 12);
    if (int32_t(bytes) > int32_t(U32(base, a + 8)) || top + bytes > U32(base, a + 16)) {
      ctx.r3.u64 = a;
      ctx.r4.u64 = bytes;
      ctx.lr = 0x830B8F80;
      sub_824BE8C8(ctx, base);
      fracs = ctx.r3.u32;
    } else {
      fracs = top;
      PutU32(base, a + 12, top + bytes);
    }
  }
  Off(ctx);
  const double one = LoadF(base, kOne);
  for (int32_t j = 0; j < int32_t(U32(base, in + 16)); ++j) PutU32(base, fracs + 4 * uint32_t(j), Bits(float(one)));

  // 3. The nodes the start point is in.
  {
    const uint32_t end = ((uint32_t(int32_t(U32(base, t + 164)) >> 2) + 1) << 2) + bits;
    const uint32_t nodes = U32(base, t + 160);
    for (uint32_t cur = NextInside(base, bits, end); cur < end; cur = NextInside(base, cur + 1, end)) {
      static constexpr uint32_t kLr[4] = {0x830B90C8, 0x830B913C, 0x830B91B0, 0x830B9224};
      const uint32_t k = cur - bits, h = nodes + 16 * k + 12;
      if (U32(base, h) & 1) continue;
      uint32_t col = cols;
      for (int32_t j = 0; j < int32_t(U32(base, in + 16)); ++j, col += stride) {
        const double f1 = Collect(ctx, base, col, h, uint32_t(j), kLr[k & 3]);
        const uint32_t at = fracs + 4 * uint32_t(j);
        PutU32(base, at, Bits(float(Least(LoadF(base, at), f1))));
      }
    }
  }

  // 4. The casts.
  *host_bits = 136;
  const uint32_t count = U32(base, t + 164);
  if (int32_t(U32(base, in + 16)) > 0) {
    w.t = t;
    w.bits = host_bits;
    w.col = cols;
    w.low = U32(base, kLow & ~15u);
    w.junk = (U16(base, fp + 118) << 16) & w.low;
    for (uint32_t i = 0; i < 3; ++i) {
      w.lane[i] = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(Ld(base, kLane + 16 * i)), 0x1B));
      w.step[i] = U32(base, fp + 240 + 4 * i);
    }
    w.inv[3] = w.sub[3] = w.time[3] = 0.f;
    const double done = LoadF(base, kDone), far = LoadF(base, kFar), eps = LoadF(base, kEps), zero = LoadF(base, kZero);
    w.done = float(done);
    int32_t j = 0;
    do {
      const V from = Ld(base, in);
      const uint32_t to_at = U32(base, in + 24) * uint32_t(j) + U32(base, in + 20);
      const V to = Ld(base, to_at);
      alignas(16) float d[4], target[4];  // host order = axis order
      const auto rev = [](V v) { return simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(v), 0x1B)); };
      simde_mm_store_ps(d, rev(Flushed(simde_mm_sub_ps(Flushed(to), Flushed(from)))));
      simde_mm_store_ps(target, rev(to));
      const double frac = LoadF(base, fracs + 4 * uint32_t(j));
      bool tiny = Tiny(w.done);
      for (uint32_t i = 0; i < 3; ++i) {
        w.pos[i] = start[i];
        const double x0 = LoadF(base, in + 4 * i), off = LoadF(base, t + 64 + 4 * i), scale = LoadF(base, t + 96 + 4 * i);
        const double dq = F(double(d[i]) * scale), x = F(F(off + x0) * scale), len = std::fabs(dq);
        double inv = zero, sub = far;
        if (!(len < F(x * eps)) && !(len < F(F(F(double(target[i]) + off) * scale) * eps))) {
          inv = F(one / dq);
          w.step[i] = 4;
          if (dq < zero) {
            w.step[i] = uint32_t(-4);
            w.pos[i] -= 4;
          }
          sub = F(F(x - LoadF(base, t + 220)) * inv);
        }
        w.inv[i] = float(inv);
        w.sub[i] = float(sub);
        w.time[i] = float(std::fma(double(U16(base, w.pos[i])), inv, -sub));
        tiny = tiny || Tiny(w.inv[i]) || Tiny(w.sub[i]);
      }
      w.cast = uint32_t(j);
      if (tiny) [[unlikely]] RunWalk<true>(ctx, base, w, frac);
      else RunWalk<false>(ctx, base, w, frac);
      if (j < int32_t(U32(base, in + 16) - 1)) {  // the next cast starts again from the start point's bits
        const uint32_t end = ((uint32_t(int32_t(count) >> 2) + 1) << 2) + bits;
        if (bits < end) {
          uint8_t* p = host_bits;
          for (uint32_t n = ((end - bits - 1) >> 3) + 1; n; --n, p += 8) {
            uint64_t v;
            std::memcpy(&v, p, 8);
            v = (v & 0x0F0F0F0F0F0F0F0Full) | ((v << 4) & 0xF0F0F0F0F0F0F0F0ull);
            std::memcpy(p, &v, 8);
          }
        }
      }
      ++j;
      w.col += stride;
    } while (j < int32_t(U32(base, in + 16)));
  }

  // The memory back.
  {
    const uint32_t a = U32(base, slot), back = (bytes + 15) & ~15u;
    if (int32_t(bytes) > int32_t(U32(base, a + 8)) || back + fracs != U32(base, a + 12) || U32(base, a + 20) == fracs) {
      ctx.r3.u64 = a;
      ctx.r4.u64 = fracs;
      ctx.r5.u64 = back;
      ctx.lr = 0x830B9788;
      sub_824BEBF0(ctx, base);
    } else {
      PutU32(base, a + 12, fracs);
    }
  }
  if (!(size & 0x80000000u)) {
    ctx.r3.u64 = kHeap;
    ctx.r4.u64 = bits;
    ctx.r5.u64 = size & 0x3FFFFFFFu;
    Indirect(ctx, base, U32(base, U32(base, kHeap) + 16), 0x830B97B8);
  }
  ctx.r1.u64 = r1;
  Off(ctx);
}

struct Spec {
  static constexpr const char* kName = "sweep_cast";
  static constexpr uint32_t kGuest = 0x830B8C38;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_sweep_cast)); }
  static bool VerifyEligible(const PPCContext&, uint8_t*) { return false; }  // the collectors must not run twice
  static void Writes(const PPCContext&, uint8_t*, native_fn::Ranges&) {}
  static void Native(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
};

}  // namespace ufc3::nf_sweep_cast
