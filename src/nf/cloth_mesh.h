// ufc3 (2026-12-22): native versions of two ClothThread functions, written from the UFC listing and their generated C++
// (DEFINE_REX_FUNC(sub_82663618) / (sub_8265D388)).
//
// sub_82663618, the two-bone blended vertex transform (a leaf; tail-called by sub_82663AE0):
//   r3 = the weight list L (entries u32 L+16, 8 bytes each: u16 vertex index, float weight at +4; s32 count L+20),
//   r4 / r5 = the sources A / B (vertices u32 +8, stride u8 +16, 4x4 matrix +96), r6 = the target T (vertices u32 +8, stride
//   u8 +16, 4x4 matrix +160).
//   A profiler marker at the entry (0x820E0CF4) and at the exit (0x820C948C), as in cloth_solve.h; the products
//   MA = A.m * T.m and MB = B.m * T.m (row vectors; row 3 is a point: x * T0 + T3 first); then per entry, in order:
//   T.v[i] = (A.v[i] * MA) * w + (B.v[i] * MB) * (K - w), K = the float at 0x8217AB68; every vmaddfp is a mul + an add.
//   The entry list pointer is read again after every store, as the original does (count, bases and strides are read once).
//   FP mode: on at exit always (the original's last VMX op). The original turns flush off around the scalar K - w; here all
//   of it runs in one flush-on window as vectors: K - w (double subtraction, rounded once more to float = the float
//   subtraction) is never denormal, and a denormal w never changes it, when 2^-64 <= |K| < inf. Any other K: the original.
//   Count: signed only in the choice of the unrolled loop; as a loop bound it is unsigned, as here.
// verify: calls with the profiler marker live run the original alone (the time base would differ), also counts over 65536.
//
// sub_8265D388, four body-surface probes (sub_8265CC30, nf/cloth.h) and their signed distances:
//   r3 = the body shape, r4 = four points, r6 = out four surface points, r7 = out four normals (16 bytes each),
//   r8 = out float[4]: dist[i] = (point[i] - out_point[i]) . normal[i], read back after probe i; all four stored at the end.
//   r5 = float[4] goes to the probes in f1, which the probe overwrites before reading: not read here.
//   The probe has its own hook and cvar, which stay in charge: with --ufc3_nf_cloth_surface = lean / on its native code is
//   run here directly, all four probes and the distances in one flush window with the constants read once (a probe that the
//   fast path cannot do leaves the window for cloth.h's slow path); in any other mode (off, verify*, lean + poison) the
//   hooked guest function is called four times, so off runs the original probe and verify still verifies each one.
//   verify: safe to run twice (no side effects but the outputs). The recompiled side calls the hooked probe too: with the
//   probe on lean, verify checks the shared window against RunSurface; the offline check is against the original probe.
//   FP mode: off at exit. r1 not 16-byte aligned: the original (the probe then reads stale stack words).
// Not reproduced (lean): the dead stack and the volatile registers left; the generated callers read none (r3 / f1 / v2 / cr6).
// Assumed, as in cloth.h: the outputs never point into the .rdata constants.
//
// Offline check (tools/equiv/equiv_cloth_mesh.cpp on the phone, 2026-12-22): 2 x 60,000 cases each (seeds 1, 2; random and
//   special values, outputs over the inputs, markers live or not, every face, all probe paths, probes direct and hooked):
//   0 words differing other than NaN vs NaN (operand order), FP mode equal. Speed there (one input, approximate): 100
//   entries 12.0 us -> 0.31 us, 20 entries 2.5 us -> 0.08 us; four probes 2.9 us with the original probe, 1.68 us with the
//   native probe under the original sub_8265D388, 0.82 us here.
//
// --ufc3_nf_cloth_mesh (sub_82663618), --ufc3_nf_cloth_surface4 (sub_8265D388) = off | verifylean | lean.

#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>

#include "../native_fn.h"
#include "cloth.h"
#include "cloth_solve.h"  // Marker

REXCVAR_DECLARE(std::string, ufc3_nf_cloth_mesh);
REXCVAR_DECLARE(std::string, ufc3_nf_cloth_surface4);

REX_EXTERN(__imp__sub_82663618);
REX_EXTERN(__imp__sub_8265D388);
REX_EXTERN(sub_8265CC30);  // the hooked probe

namespace ufc3::nf_cloth_mesh {

using nf_cloth::U16;
using nf_cloth::U32;
using nf_cloth::U8;

constexpr uint32_t kMarkIn = 0x820E0000u + 3316u;
constexpr uint32_t kMarkOut = 0x820D0000u - 27508u;
constexpr uint32_t kOne = 0x82180000u - 21656u;

// ---- sub_82663618 ----

// Guest element order (lane e = PPC element e): only elementwise ops and splats here.
typedef float F4 __attribute__((vector_size(16)));
typedef uint8_t B16 __attribute__((vector_size(16)));
typedef uint32_t W4 __attribute__((vector_size(16)));

inline B16 Swap32(B16 b) { return __builtin_shufflevector(b, b, 3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12); }
inline F4 Load(uint8_t* base, uint32_t a) {  // lvx
  B16 b;
  std::memcpy(&b, native_fn::Host(base, a & ~15u), 16);
  return F4(Swap32(b));
}
inline void Store(uint8_t* base, uint32_t a, F4 v) {  // stvx
  const B16 b = Swap32(B16(v));
  std::memcpy(native_fn::Host(base, a & ~15u), &b, 16);
}
inline F4 LoadSplat(uint8_t* base, uint32_t a) {
  uint32_t u;
  std::memcpy(&u, native_fn::Host(base, a), 4);
  return F4(Swap32(B16(W4{u, u, u, u})));
}
inline F4 X(F4 v) { return __builtin_shufflevector(v, v, 0, 0, 0, 0); }
inline F4 Y(F4 v) { return __builtin_shufflevector(v, v, 1, 1, 1, 1); }
inline F4 Z(F4 v) { return __builtin_shufflevector(v, v, 2, 2, 2, 2); }

struct Mat {
  F4 r0, r1, r2, r3;
};
inline Mat LoadMat(uint8_t* base, uint32_t a) {
  return {Load(base, a), Load(base, a + 16), Load(base, a + 32), Load(base, a + 48)};
}
inline F4 Dir(F4 v, const Mat& m) { return Z(v) * m.r2 + (Y(v) * m.r1 + X(v) * m.r0); }
inline F4 Point(F4 v, const Mat& m) { return Z(v) * m.r2 + (Y(v) * m.r1 + (X(v) * m.r0 + m.r3)); }
inline Mat Mul(const Mat& a, const Mat& m) { return {Dir(a.r0, m), Dir(a.r1, m), Dir(a.r2, m), Point(a.r3, m)}; }

inline bool KOk(uint32_t bits) {  // 2^-64 <= |K| < inf
  const uint32_t e = (bits >> 23) & 0xFF;
  return e >= 127 - 64 && e != 0xFF;
}

[[gnu::noinline]] inline void MeshLoop(PPCContext& ctx, uint8_t* base, uint32_t l, uint32_t a, uint32_t b, uint32_t t) {
  const uint32_t va = U32(base, a + 8), vb = U32(base, b + 8), vt = U32(base, t + 8);
  const uint32_t sa = U8(base, a + 16), sb = U8(base, b + 16), st = U8(base, t + 16);
  const uint32_t n = U32(base, l + 20);
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushMode();  // stays on, as the original leaves it
  asm volatile("" ::: "memory");
  const Mat mt = LoadMat(base, t + 160);
  const Mat ma = Mul(LoadMat(base, a + 96), mt), mb = Mul(LoadMat(base, b + 96), mt);
  const F4 k = LoadSplat(base, kOne);
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t e = U32(base, l + 16) + 8 * i;
    const uint32_t idx = U16(base, e);
    const F4 w = LoadSplat(base, e + 4);
    const F4 pa = Point(Load(base, va + sa * idx), ma);
    const F4 pb = Point(Load(base, vb + sb * idx), mb);
    Store(base, vt + st * idx, pb * (k - w) + pa * w);
  }
  asm volatile("" ::: "memory");
}

inline void RunMesh(PPCContext& ctx, uint8_t* base) {
  if (!KOk(U32(base, kOne))) {
    __imp__sub_82663618(ctx, base);
    return;
  }
  const uint32_t hdrp = U32(base, ctx.r13.u32) + 12;
  nf_cloth_solve::Marker(base, hdrp, kMarkIn);
  MeshLoop(ctx, base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32);
  nf_cloth_solve::Marker(base, hdrp, kMarkOut);
}

struct MeshSpec {
  static constexpr const char* kName = "cloth_mesh";
  static constexpr uint32_t kGuest = 0x82663618;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_cloth_mesh)); }
  static bool VerifyEligible(PPCContext& ctx, uint8_t* base) {
    const uint32_t h = U32(base, U32(base, ctx.r13.u32) + 12);
    return !(U32(base, h + 4) < U32(base, h + 12)) && U32(base, ctx.r3.u32 + 20) <= 65536;
  }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    const uint32_t n = U32(base, ctx.r3.u32 + 20), list = U32(base, ctx.r3.u32 + 16);
    if (!n) return;
    uint32_t lo = 0xFFFF, hi = 0;
    for (uint32_t i = 0; i < n; ++i) {
      const uint32_t idx = U16(base, list + 8 * i);
      lo = std::min(lo, idx);
      hi = std::max(hi, idx);
    }
    const uint32_t v = U32(base, ctx.r6.u32 + 8), s = U8(base, ctx.r6.u32 + 16);
    const uint32_t first = (v + s * lo) & ~15u, last = (v + s * hi) & ~15u;
    out.Add(first, last - first + 16);
  }
  static void Native(PPCContext& ctx, uint8_t* base) { RunMesh(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { RunMesh(ctx, base); }
};

// ---- sub_8265D388 ----

struct Args4 {
  uint32_t s, p, o, n;  // shape, points, out points, out normals
};
inline nf_cloth::V Dist(uint8_t* base, const Args4& a, uint32_t i) {
  using namespace nf_cloth;
  return Dp3(simde_mm_sub_ps(Ld(base, a.p + 16 * i), Ld(base, a.o + 16 * i)), Ld(base, a.n + 16 * i));
}

// Probes i.. in one flush window (cloth.h's FastAll per probe). Returns the first probe not finished (4: all done), with
// status as FastAll's: 1 = nothing written for it, 2 = its point written (md), 3 = the original must run it.
// redo: the distance of probe i - 1 (finished outside the window) first.
[[gnu::noinline]] inline uint32_t Probes(PPCContext& ctx, uint8_t* base, const Args4& a, nf_cloth::Consts K, uint32_t i,
                                         bool redo, nf_cloth::V* dist, nf_cloth::Mid& md, int& status) {
  using namespace nf_cloth;
  const uint32_t m = a.s + 80;
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" ::: "memory");
  BarrierK(K);
  if (redo) dist[i - 1] = Dist(base, a, i - 1);
  status = 0;
  for (; i < 4; ++i) {
    const V scale = Ld(base, a.s + 144);
    W1Out w1;
    Vmx1(Ld(base, a.p + 16 * i), Ld(base, m), Ld(base, m + 16), Ld(base, m + 32), Ld(base, m + 48), scale, K, w1);
    if (w1.axis == 3) {
      status = 3;
      break;
    }
    FlagR f;
    uint32_t rcp;
    const bool mul = LeafScalar(f, K, w1, rcp);
    Frac fr;
    Vmx2(w1.dir, mul, rcp, scale, K, fr);
    ScalarA(f, base, a.s, K, w1, fr, md);
    if (f.bad) {
      status = 1;
      break;
    }
    Vmx3(base, md.dir, Bits(md.rad), a.o + 16 * i, m, K);
    Tail t;
    ScalarB(f, base, a.s, K, md, t);
    if (f.bad) {
      status = 2;
      break;
    }
    Vmx4(base, t, md, m, a.n + 16 * i, K);
    dist[i] = Dist(base, a, i);
  }
  asm volatile("" ::: "memory");
  ctx.fpscr.disableFlushModeUnconditional();
  return i;
}
[[gnu::noinline]] inline void DistWindow(PPCContext& ctx, uint8_t* base, const Args4& a, uint32_t i, nf_cloth::V* dist) {
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" ::: "memory");
  dist[i] = Dist(base, a, i);
  asm volatile("" ::: "memory");
  ctx.fpscr.disableFlushModeUnconditional();
}

inline void SetProbeArgs(PPCContext& ctx, const Args4& a, uint32_t i) {
  ctx.r3.u64 = a.s;
  ctx.r4.u64 = a.p + 16 * i;
  ctx.r6.u64 = a.o + 16 * i;
  ctx.r7.u64 = a.n + 16 * i;
}

// direct: the probe's native code here; else the hooked guest probe.
inline void RunSurface4(PPCContext& ctx, uint8_t* base, bool direct) {
  using namespace nf_cloth;
  const uint64_t r1 = ctx.r1.u64;
  if (uint32_t(r1) & 15) {
    __imp__sub_8265D388(ctx, base);
    return;
  }
  const Args4 a{ctx.r3.u32, ctx.r4.u32, ctx.r6.u32, ctx.r7.u32};
  const uint32_t out = ctx.r8.u32;
  V dist[4];
  ctx.fpscr.disableFlushMode();
  ctx.r1.u32 = uint32_t(r1) - 224;  // the original's frame, for the guest calls
  if (!direct) {
    for (uint32_t i = 0; i < 4; ++i) {
      SetProbeArgs(ctx, a, i);
      sub_8265CC30(ctx, base);
      DistWindow(ctx, base, a, i, dist);
    }
  } else {
    Consts K;
    LoadConsts(base, K);
    Mid md;
    int status;
    bool redo = false;
    for (uint32_t i = 0; (i = Probes(ctx, base, a, K, i, redo, dist, md, status)) < 4;) {
      SetProbeArgs(ctx, a, i);
      if (status == 2) SlowTail(ctx, base, a.s, K, md, a.n + 16 * i);
      else if (status == 3 || !SlowAll(ctx, base, K)) sub_8265CC30(ctx, base);
      redo = true;
      if (++i == 4) {
        DistWindow(ctx, base, a, 3, dist);
        break;
      }
    }
  }
  ctx.r1.u64 = r1;
  for (uint32_t i = 0; i < 4; ++i) PutU32(base, out + 4 * i, Elem(dist[i], 0));
}

struct Surface4Spec {
  static constexpr const char* kName = "cloth_surface4";
  static constexpr uint32_t kGuest = 0x8265D388;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_cloth_surface4)); }
  static void Writes(const PPCContext& ctx, uint8_t*, native_fn::Ranges& out) {
    out.Add(ctx.r6.u32 & ~15u, 64);
    out.Add(ctx.r7.u32 & ~15u, 64);
    out.Add(ctx.r8.u32, 16);
  }
  static void Native(PPCContext& ctx, uint8_t* base) {
    const native_fn::Mode m = native_fn::CachedMode<nf_cloth::SurfaceSpec>();
    RunSurface4(ctx, base, m == native_fn::Mode::kLean || m == native_fn::Mode::kOn);
  }
  static void Lean(PPCContext& ctx, uint8_t* base) { Native(ctx, base); }
};

}  // namespace ufc3::nf_cloth_mesh
