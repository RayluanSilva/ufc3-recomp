// ufc3 (2026-12-21): native versions of two functions of a mass-spring grid on thread XThreadE6CAACC0 (0.84% + 0.58% of
// the fight's samples, self time), written from the UFC listing and their generated C++ (DEFINE_REX_FUNC(sub_82DD8228) /
// (sub_82DD72A0)). Both are leaves (no guest calls, no waits).
//
// The grid object O (r3): u32 O+16 = node count (setup pass), u32 O+20 = a kind, u32 O+24 = the nodes (256 bytes each),
//   u32 O+64 / O+68 = width / height, O+32 a vector, O+116 a float. A node: +16 / +48 position vectors, +112 a vector,
//   +128 / +132..140 / +160 floats, +144 + 4k the rest length of link k (k = 0..3).
// sub_82DD72A0 (r3 = O, r4 = out vector, r5 = node i, r6 = node j, r7 = link k, f1 = a gain), the spring force:
//   d = node i +48 (16 bytes as ld / std) - node j +48 (lvx); l2 = d.xyz . d.xyz; r = rsqrte(l2) + one Newton step (half =
//   vcsxwfp 1, 1); dir = l2 == 0 ? l2 : d * r; len = l2 == 0 ? l2 : l2 * r (VMX, flush-to-zero on);
//   s = float(float(float(rest - len) / rest) * f1), rest = node i +144 + 4k (scalar, flush off);
//   *r4 = (dir.xyz * s (VMX), w = the zero constant 0x82139DDC through lfs / stfs).
// sub_82DD8228 (r3 = O), the grid setup: for n < O+16: node n +112 = (O+32 vector * float(O+116 - K 0x8200E6B8)).xyz with
//   w = O+44 (lfs / stfs), +128 = float(float(s32 O+20) * K 0x82137370), +160 = one (0x82172B68);
//   then for every node (x, y) of the width x height grid: +132..140 = three parameters (0x8333A0B0 + 5624 / 5628 / 5648 for
//   rows 0..1, else + 5596 / 5600 and the zero constant); for the four links k (dx, dy pairs at 0x82154168) to a neighbour
//   inside the grid: rest k = |node +16 - neighbour +16| (the same rsqrte + Newton length as above) * K (+5620 on row 1, else
//   +5592); then the border stiffness (+5492 row 0, +5500 last row, +5496 first / last column or, kinds 1 and 5, column
//   width - 3): when it is below one, the +160 of the neighbours 1 and 2 steps left, up, right, down (inside the grid) becomes
//   min-like (value * float(m * K) > one ? one : value * float(m * K)), m = 1, 2, in the original's order.
//   Every field of O (the node pointer, width, height, count, kind) is read again where the original reads it.
// FP mode: scalar work with flush-to-zero off; each VMX run in a flush-on window (2 FPCR writes per link instead of the
//   original's ~6); off at exit (both originals end with flush off; 82DD8228's entry lfs uses the conditional disable).
// Constants (.rdata 0x82xxxxxx and the 0x8333A0B0 parameter block) are read from guest memory as the original reads them.
// Falls back to the original (__imp__) when r1 is not 16-byte aligned (its stack vectors would not be the words it reads).
// Not reproduced (lean): the dead stack (the -96..-65 / -288..-144 scratch) and the volatile registers left (r3 = r1 - 80 etc.).
//
// Offline check (tools/equiv/equiv_spring_grid.cpp on the phone): see the report in that file's header.
//
// --ufc3_nf_spring_link (sub_82DD72A0), --ufc3_nf_spring_setup (sub_82DD8228) = off | verifylean | lean.

#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc/intrinsics.h>
#include <simde/x86/sse4.1.h>

#include "../native_fn.h"
#include "cloth.h"
#include "spring_watch.h"

REXCVAR_DECLARE(std::string, ufc3_nf_spring_link);
REXCVAR_DECLARE(std::string, ufc3_nf_spring_setup);

REX_EXTERN(__imp__sub_82DD72A0);
REX_EXTERN(__imp__sub_82DD8228);

namespace ufc3::nf_spring_grid {

using nf_cloth::Bits;
using nf_cloth::Dp3;
using nf_cloth::Elem;
using nf_cloth::F;
using nf_cloth::FBits;
using nf_cloth::Ld;
using nf_cloth::LoadF;
using nf_cloth::Madd;
using nf_cloth::Nmsub;
using nf_cloth::PutU32;
using nf_cloth::Rsqrte;
using nf_cloth::Sel;
using nf_cloth::SplatBits;
using nf_cloth::U32;
using nf_cloth::V;

constexpr uint32_t kZero = 0x82140000u - 25124u;  // 0x82139DDC (lis -32236)
constexpr uint32_t kOne = 0x82180000u - 21656u;   // 0x82172B68 (lis -32232)
constexpr uint32_t kSub = 0x82010000u - 6472u;    // 0x8200E6B8 (lis -32255)
constexpr uint32_t kKind = 0x82130000u + 29552u;  // 0x82137370 (lis -32237)
constexpr uint32_t kTab = 0x82150000u + 16744u;   // 0x82154168: the links' (dx, dy) s32 pairs (lis -32235)
constexpr uint32_t kPar = 0x83340000u - 24400u;   // 0x8333A0B0: the parameter block (lis -31948)

// 16 bytes at an exact address as ld / std copy them (then lvx'd from an aligned stack slot): the vector of those words.
inline V LdU(uint8_t* base, uint32_t a) {
  simde__m128i x;
  std::memcpy(&x, native_fn::Host(base, a), 16);
  return simde_mm_castsi128_ps(rex::ppc::ByteReverse128(x));
}
inline void StU(uint8_t* base, uint32_t a, V v) {
  const simde__m128i x = rex::ppc::ByteReverse128(simde_mm_castps_si128(v));
  std::memcpy(native_fn::Host(base, a), &x, 16);
}
inline V WithW(V v, uint32_t w) {  // PPC element 3 (host lane 0) replaced
  return simde_mm_castsi128_ps(simde_mm_insert_epi32(simde_mm_castps_si128(v), int(w), 0));
}
inline void StoreF(uint8_t* base, uint32_t a, double d) { PutU32(base, a, Bits(float(d))); }
// The conditional disable of an lfs / stfs after code that left the mode alone; the barrier keeps every later load (and
// what is computed from it) after the FPCR write.
inline void Off(PPCContext& ctx) {
  ctx.fpscr.disableFlushMode();
  asm volatile("" ::: "memory");
}

// l2 = a - b's xyz squared; r = rsqrte(l2) with one Newton step; returns (l2 == 0 ? l2 : (a - b) * r, l2 == 0 ? l2 : l2 * r).
struct Len {
  V dir;
  uint32_t len;  // element 0 of the length (all elements equal)
};
[[gnu::noinline]] inline void LengthWindow(PPCContext& ctx, V a, V b, Len& out) {
  V half = simde_mm_set1_ps(0.5f), zero = simde_mm_setzero_ps();
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(a), "+w"(b), "+w"(half), "+w"(zero));
  const V d = simde_mm_sub_ps(a, b);
  const V l2 = Dp3(d, d);
  const V r0 = Rsqrte(l2);
  const V h = simde_mm_mul_ps(l2, half);
  const V rr = simde_mm_mul_ps(r0, r0);
  const V n = Nmsub(h, rr, half);
  const V r = Madd(r0, n, r0);
  const V eq = simde_mm_cmpeq_ps(l2, zero);
  V dir = Sel(simde_mm_mul_ps(d, r), l2, eq);
  V len = Sel(simde_mm_mul_ps(l2, r), l2, eq);
  asm volatile("" : "+w"(dir), "+w"(len));
  ctx.fpscr.disableFlushModeUnconditional();
  asm volatile("" ::: "memory");
  out.dir = dir;
  out.len = Elem(len, 0);
}
[[gnu::noinline]] inline V MulWindow(PPCContext& ctx, V a, V b) {
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(a), "+w"(b));
  V r = simde_mm_mul_ps(a, b);
  asm volatile("" : "+w"(r));
  ctx.fpscr.disableFlushModeUnconditional();
  asm volatile("" ::: "memory");
  return r;
}

// sub_82DD72A0.
inline void RunLink(PPCContext& ctx, uint8_t* base) {
  if (ctx.r1.u32 & 15) {
    __imp__sub_82DD72A0(ctx, base);
    return;
  }
  const uint32_t grid = U32(base, ctx.r3.u32 + 24);
  Len w;
  LengthWindow(ctx, LdU(base, grid + (ctx.r5.u32 << 8) + 48), Ld(base, grid + (ctx.r6.u32 << 8) + 48), w);
  const double zero = LoadF(base, kZero);
  const double rest = LoadF(base, grid + (((ctx.r5.u32 << 6) + ctx.r7.u32 + 36u) << 2));
  const double len = double(FBits(w.len));
  const double f11 = F(rest - len);
  const double f10 = F(f11 / rest);
  const double f9 = F(f10 * ctx.f1.f64);
  const uint32_t s = Bits(float(f9));
  const uint32_t zq = Bits(float(zero));
  const V out = MulWindow(ctx, w.dir, SplatBits(s));
  StU(base, ctx.r4.u32, WithW(out, zq));
}

// One +160 update of the border pass (node index idx; m1 = 1 or 2).
inline void Damp(uint8_t* base, uint32_t node, double m1, double k, double one) {
  const double f12 = LoadF(base, node + 160);
  const double f7 = F(F(m1) * k);
  const double v = F(f7 * f12);
  StoreF(base, node + 160, v > one ? one : v);
}

// sub_82DD8228.
inline void RunSetup(PPCContext& ctx, uint8_t* base) {
  if (ctx.r1.u32 & 15) {
    __imp__sub_82DD8228(ctx, base);
    return;
  }
  const uint32_t o = ctx.r3.u32;
  const int32_t count = int32_t(U32(base, o + 16));
  Off(ctx);
  const double one = LoadF(base, kOne);
  if (count > 0) {
    const double sub = LoadF(base, kSub), kind = LoadF(base, kKind);
    uint32_t off = 0;
    for (int32_t n = 0;;) {
      Off(ctx);
      const double f10 = F(LoadF(base, o + 116) - sub);
      const V v63 = Ld(base, o + 32);
      const double f9 = LoadF(base, o + 44);
      const int32_t t = int32_t(U32(base, o + 20));
      ++n;
      const V v60 = MulWindow(ctx, v63, SplatBits(Bits(float(f10))));
      uint32_t g = U32(base, o + 24);
      StU(base, g + off + 112, WithW(v60, Bits(float(f9))));
      g = U32(base, o + 24);
      StoreF(base, g + off + 128, F(F(double(int64_t(t))) * kind));
      g = U32(base, o + 24);
      StoreF(base, g + off + 160, one);
      off += 256;
      if (!(n < int32_t(U32(base, o + 16)))) break;
    }
  }
  if (int32_t(U32(base, o + 68)) <= 0) return;
  const double zero = LoadF(base, kZero);
  for (int32_t y = 0;;) {
    int32_t w = int32_t(U32(base, o + 64));
    if (w > 0) {
      for (int32_t x = 0;;) {
        const uint32_t idx = uint32_t(w) * uint32_t(y) + uint32_t(x), nb = idx << 8;
        uint32_t g = U32(base, o + 24);
        if (y <= 1) {
          StoreF(base, g + nb + 132, LoadF(base, kPar + 5624));
          g = U32(base, o + 24);
          StoreF(base, g + nb + 136, LoadF(base, kPar + 5628));
          g = U32(base, o + 24);
          StoreF(base, g + nb + 140, LoadF(base, kPar + 5648));
        } else {
          StoreF(base, g + nb + 132, LoadF(base, kPar + 5596));
          g = U32(base, o + 24);
          StoreF(base, g + nb + 136, LoadF(base, kPar + 5600));
          g = U32(base, o + 24);
          StoreF(base, g + nb + 140, zero);
        }
        for (uint32_t k = 0; k < 4; ++k) {
          const int32_t nx = int32_t(U32(base, kTab + 8 * k) + uint32_t(x));
          const int32_t ny = int32_t(U32(base, kTab + 8 * k + 4) + uint32_t(y));
          if (nx < 0) continue;
          const int32_t w2 = int32_t(U32(base, o + 64));
          if (nx >= w2 || ny < 0 || ny >= int32_t(U32(base, o + 68))) continue;
          const uint32_t gg = U32(base, o + 24);
          const uint32_t nn = (uint32_t(w2) * uint32_t(ny) + uint32_t(nx)) << 8;
          const V a = LdU(base, gg + nb + 16), b = Ld(base, gg + nn + 16);
          const double kk = LoadF(base, kPar + (y == 1 ? 5620 : 5592));
          Len l;
          LengthWindow(ctx, a, b, l);
          StoreF(base, gg + (((idx << 6) + k + 36u) << 2), F(double(FBits(l.len)) * kk));
        }
        double f13 = 0;
        bool go = true;
        if (y == 0) {
          f13 = LoadF(base, kPar + 5492);
        } else if (y == int32_t(U32(base, o + 68) - 1u)) {
          f13 = LoadF(base, kPar + 5500);
        } else {
          go = x <= 0;
          if (!go) {
            const uint32_t w3 = U32(base, o + 64);
            go = x >= int32_t(w3 - 1u);
            if (!go) {
              const int32_t t = int32_t(U32(base, o + 20));
              go = (t == 1 || t == 5) && x == int32_t(w3 - 3u);
            }
          }
          if (go) f13 = LoadF(base, kPar + 5496);
        }
        if (go && f13 < one) {
          for (int32_t m = 0; m < 2; ++m) {
            const double m1 = double(int64_t(m + 1));
            const int32_t ym = int32_t(uint32_t(y) - 1u - uint32_t(m)), yp = int32_t(uint32_t(y) + 1u + uint32_t(m));
            const int32_t xm = int32_t(uint32_t(x) - 1u - uint32_t(m)), xp = int32_t(uint32_t(x) + 1u + uint32_t(m));
            // left (xm, y), up (x, ym), right (xp, y), down (x, yp); W / H / the nodes re-read per update
            const auto at = [&](int32_t cx, int32_t cy) {
              if (cx < 0 || cy < 0) return;
              const int32_t cw = int32_t(U32(base, o + 64));
              if (cx >= cw || cy >= int32_t(U32(base, o + 68))) return;
              const uint32_t g2 = U32(base, o + 24);
              Damp(base, g2 + ((uint32_t(cw) * uint32_t(cy) + uint32_t(cx)) << 8), m1, f13, one);
            };
            at(xm, y);
            at(x, ym);
            at(xp, y);
            at(x, yp);
          }
        }
        ++x;
        w = int32_t(U32(base, o + 64));
        if (!(x < w)) break;
      }
    }
    ++y;
    if (!(y < int32_t(U32(base, o + 68)))) break;
  }
}

struct LinkSpec {
  static constexpr const char* kName = "spring_link";
  static constexpr uint32_t kGuest = 0x82DD72A0;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_spring_link)); }
  static void Writes(const PPCContext& ctx, uint8_t*, native_fn::Ranges& out) { out.Add(ctx.r4.u32, 16); }
  static void Native(PPCContext& ctx, uint8_t* base) { RunLink(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { RunLink(ctx, base); }
};

struct SetupSpec {
  static constexpr const char* kName = "spring_setup";
  static constexpr uint32_t kGuest = 0x82DD8228;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_spring_setup)); }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    const uint32_t o = ctx.r3.u32;
    const int32_t n = int32_t(U32(base, o + 16)), w = int32_t(U32(base, o + 64)), h = int32_t(U32(base, o + 68));
    uint64_t nodes = n > 0 ? uint64_t(n) : 0;
    if (w > 0 && h > 0 && uint64_t(w) * uint64_t(h) > nodes) nodes = uint64_t(w) * uint64_t(h);
    if (nodes > 65536) {
      out.overflow = true;
      return;
    }
    out.Add(U32(base, o + 24), uint32_t(nodes) * 256u);
  }
  static void Native(PPCContext& ctx, uint8_t* base) { RunSetup(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) {
    nf_spring_watch::Grid(base, ctx.r3.u32);
    RunSetup(ctx, base);
  }
};

}  // namespace ufc3::nf_spring_grid
