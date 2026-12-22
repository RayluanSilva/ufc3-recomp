// ufc3 (2026-12-22): native versions of two ClothThread functions, written from the UFC listing and their generated C++
// (DEFINE_REX_FUNC(sub_826595F8) / (sub_826600B8)).
//
// sub_826595F8 (r3 = S, r4 = the source buffer A, r5 = the bones, r6 = the destination buffer B), a skinning step that copies
//   the particles and pushes the listed ones out of two spheres (A / B: u32 +8 data, u8 +16 stride, u32 +36 second stream,
//   u8 +44 its stride; the first particle S+48 in A, S+52 in B):
//   a profiler marker (0x820E0A04 + the time base) at the thread's buffer when its cursor is below the end;
//   the second streams, when both are there: 3 floats per particle copied, S+28 particles (re-read each pass);
//   per sphere (its fields at S+72, S+136), M = bones[u32 +0], N = bones[u32 +4] (64-byte matrices at u32 r5+8):
//     center = M (floats +24..32 * scale, 1), push = M (floats +40..48 * scale, 0), scale = the float at S+44;
//     x = element 0 of row 0 of N * inverse(M) (sub_824D8320, inlined); angle = degrees(acos x) (sub_82EFD428, inlined), 0 / pi
//     past +-1, brought into 0..360; t = clamp((angle - f(+12)) / (f(+16) - f(+12))); R = f(+8) * scale;
//   per particle i < S+28 (re-read): its 3 floats copied; when i is the index (u16 +2) of the current entry of the list at
//     u32 S+32 (4 bytes each, S+36 of them, ascending): the first sphere when the entry's top bit is set and it is not the
//     last one, else the second; the next entry; l2 = |p - center|^2, and when l2 < R*R: p += push * ((R - sqrt l2) * t * (1/R)).
//   Returns r3 = 0. FP mode: flush off at the exit (the epilogue's restore).
//   Here: one flush-on window for both matrices, one for the particle loop. The loop's scalar part runs inside that window,
//   which is exact while no single-precision intermediate is denormal: Sane() proves it from R, 1/R and t (else the loop with
//   the original's mode switches runs). The copies are bit moves (the original's compiler folded
//   each lfs + stfs pair into one: a signaling NaN stays one).
//   A singular M leaves the inverse unwritten: the original then reads what its frame held (its own product of an earlier
//   call, usually). The two products are stored at the same frame addresses here, and read back in that case.
//   Falls back to the original when r1 is not 16-byte aligned. verify: calls with the profiler marker live run the original
//   alone (VerifyEligible): the time base would differ.
// sub_826600B8 (r3 = positions, r4 = a constraint (u16 particle, u16 point, float length), r5 = a bone object (u32 +8 points,
//   u8 +16 their stride, matrix at +96), r6 = the stiffness (4 floats)), one particle kept within a length of a point:
//   P = matrix * point; d = p - P + eps (0x82068220); r = 1/|d| (rsqrte + two Newton steps, 0 for 0);
//   p += d * r * min((length - |d|) * stiffness, 0x82068250). A leaf, all VMX. FP mode: flush on at the exit (the original's
//   conditional enable, never disabled). Its r3 = 4 is a leftover (the only caller, sub_826609A8's loop, does not read it).
// Not reproduced (lean): the rest of the dead stack and the volatile registers.
//
// Offline check (tools/equiv/equiv_cloth_step.cpp on the phone, 2026-12-22, two seeds): 50,000 / 200,000 cases, 0 non-NaN, FP-mode
//   or register differences. Approximate speed: step, 20 particles 2.5 us -> 0.35 us, 200 particles 15.5 us -> 0.84 us; point
//   40 ns -> 18 ns.
//
// --ufc3_nf_cloth_step_a (sub_826595F8), --ufc3_nf_cloth_point (sub_826600B8) = off | verifylean | lean.

#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc/intrinsics.h>
#include <simde/x86/sse4.1.h>

#include "ufc3_pch.h"  // REX_QUERY_TIMEBASE
#include "../native_fn.h"
#include "cloth.h"

REXCVAR_DECLARE(std::string, ufc3_nf_cloth_step_a);
REXCVAR_DECLARE(std::string, ufc3_nf_cloth_point);

REX_EXTERN(__imp__sub_826595F8);

namespace ufc3::nf_cloth_step {

using nf_cloth::Bits;
using nf_cloth::Dp3;
using nf_cloth::Elem;
using nf_cloth::F;
using nf_cloth::FBits;
using nf_cloth::Ld;
using nf_cloth::LoadF;
using nf_cloth::LvlxWord;
using nf_cloth::Madd;
using nf_cloth::Nmsub;
using nf_cloth::PutU32;
using nf_cloth::Rsqrte;
using nf_cloth::Sel;
using nf_cloth::SplatBits;
using nf_cloth::St;
using nf_cloth::U16;
using nf_cloth::U32;
using nf_cloth::U8;
using nf_cloth::V;

constexpr uint32_t kZero = 0x82140000u - 25124u;     // f30, 0.0
constexpr uint32_t kOne = 0x82180000u - 21656u;      // f29, 1.0
constexpr uint32_t kDetEps = 0x82020000u - 24924u;   // f27, the singular test
constexpr uint32_t kPi = 0x82000000u + 4844u;        // f25
constexpr uint32_t kDeg = 0x820E0000u + 2560u;       // f26, 180 / pi
constexpr uint32_t kTurn = 0x82000000u + 3192u;      // f28, 360
constexpr uint32_t kMark = 0x820E0000u + 2564u;      // the profiler marker's id
constexpr uint32_t kSigns = 0x82070000u - 31616u;    // sub_824D8320: sign masks at +80, +160
constexpr uint32_t kRcp = 0x82070000u - 32384u;      // its 1.0 vector
constexpr uint32_t kAcos = 0x83340000u + 17712u;     // sub_82EFD268's constants
constexpr uint32_t kHalf = 0x82070000u - 32272u;     // rsqrt Newton
constexpr uint32_t kPointEps = 0x82070000u - 32224u;
constexpr uint32_t kPointMax = 0x82070000u - 32176u;
constexpr uint32_t kFrame = 672;
constexpr uint32_t kProd[2] = {224, 160};  // the products' frame offsets

inline double LoadD(uint8_t* base, uint32_t a) {
  uint64_t u;
  std::memcpy(&u, native_fn::Host(base, a), 8);
  u = __builtin_bswap64(u);
  double d;
  std::memcpy(&d, &u, 8);
  return d;
}

// --- sub_826600B8
[[gnu::always_inline]] inline void RunPoint(PPCContext& ctx, uint8_t* base) {
  const uint32_t c = ctx.r4.u32, o = ctx.r5.u32, m = o + 96;
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushMode();
  asm volatile("" ::: "memory");
  const V pt = Ld(base, U32(base, o + 8) + U8(base, o + 16) * U16(base, c + 2));
  const uint32_t pa = ctx.r3.u32 + (U16(base, c) << 4);
  V w = Madd(UFC3_NF_SPL(pt, 0xFF), Ld(base, m), Ld(base, m + 48));
  w = Madd(UFC3_NF_SPL(pt, 0xAA), Ld(base, m + 16), w);
  w = Madd(UFC3_NF_SPL(pt, 0x55), Ld(base, m + 32), w);
  const V p = Ld(base, pa), half = Ld(base, kHalf), zero = simde_mm_setzero_ps();
  const V d = simde_mm_add_ps(simde_mm_sub_ps(p, w), Ld(base, kPointEps));
  const V l2 = Dp3(d, d);
  V r = Rsqrte(l2);
  const V h = simde_mm_mul_ps(l2, half);
  const V eq = simde_mm_cmpeq_ps(zero, l2);
  r = Madd(r, Nmsub(h, simde_mm_mul_ps(r, r), half), r);
  r = Madd(r, Nmsub(h, simde_mm_mul_ps(r, r), half), r);
  const V s = UFC3_NF_SPL(Sel(r, zero, eq), 0xFF);
  const V k = simde_mm_mul_ps(simde_mm_sub_ps(SplatBits(LvlxWord(base, c + 4)), simde_mm_mul_ps(s, l2)), Ld(base, ctx.r6.u32));
  St(base, pa, Madd(simde_mm_mul_ps(d, s), rex::ppc::simde_mm_vminfp(k, Ld(base, kPointMax)), p));
  asm volatile("" ::: "memory");
}

// --- sub_826595F8
struct Sphere {
  uint32_t m, n;       // the two matrices' addresses
  alignas(16) float in[2][4];  // the center and the push direction (element 0 in lane 3, the register layout)
  V center, push;      // out
  float cosine;        // out
  double r, rr, inv, t;
};

// sub_824D8320's body: the inverse of the rows m[0..3] into out; false (out untouched) when |det| < eps.
[[gnu::always_inline]] inline bool Inverse(uint8_t* base, const V* m, double eps, V* out) {
  const V v10 = m[0], v13 = m[1], v12 = m[2], v0 = m[3];
  const V v7 = UFC3_NF_SPL(v0, 0x4E), v11 = UFC3_NF_SPL(v12, 0x93), v5 = UFC3_NF_SPL(v0, 0x39);
  const V v1 = UFC3_NF_SPL(v13, 0x93), v6 = UFC3_NF_SPL(v13, 0x4E), v9 = UFC3_NF_SPL(v13, 0x39);
  const V s8 = Ld(base, kSigns + 160), one = Ld(base, kRcp);
  const V v30 = simde_mm_mul_ps(v11, v7), v31 = simde_mm_mul_ps(v11, v0), v29 = simde_mm_mul_ps(v11, v5);
  const V c7 = simde_mm_sub_ps(UFC3_NF_SPL(v30, 0x93), UFC3_NF_SPL(v31, 0x4E));
  const V c4 = simde_mm_sub_ps(UFC3_NF_SPL(v29, 0x4E), v29);
  const V c3 = simde_mm_sub_ps(v30, UFC3_NF_SPL(v31, 0x93));
  const V a5 = Madd(v9, c3, Madd(v6, c4, simde_mm_mul_ps(v1, c7)));
  const V det = simde_mm_dp_ps(simde_mm_xor_ps(simde_mm_mul_ps(a5, v10), s8), one, 0xFF);
  if (std::fabs(double(FBits(Elem(det, 0)))) < eps) return false;
  const V b1 = UFC3_NF_SPL(v10, 0x93), b30 = UFC3_NF_SPL(v0, 0x93);
  const V rc = simde_mm_div_ps(simde_mm_set1_ps(1), det);
  const V s9 = Ld(base, kSigns + 80);
  const V b29 = simde_mm_mul_ps(b1, v13), b28 = simde_mm_mul_ps(b1, v6), b27 = simde_mm_mul_ps(b1, v9);
  const V b10 = UFC3_NF_SPL(b1, 0x93), b5 = UFC3_NF_SPL(b10, 0x93);
  const V b12 = UFC3_NF_SPL(b30, 0x93), b4 = UFC3_NF_SPL(b12, 0x93);
  const V rn = Madd(Nmsub(rc, det, one), rc, rc);
  const V a6 = Madd(b5, c3, Madd(b10, c4, simde_mm_mul_ps(b1, c7)));
  const V d22 = simde_mm_sub_ps(UFC3_NF_SPL(b28, 0x93), UFC3_NF_SPL(b29, 0x4E));
  const V d13 = simde_mm_sub_ps(UFC3_NF_SPL(b27, 0x4E), b27);
  const V d0 = simde_mm_sub_ps(b28, UFC3_NF_SPL(b29, 0x93));
  const V a10 = Madd(b4, d0, Madd(b12, d13, simde_mm_mul_ps(b30, d22)));
  const V e12 = UFC3_NF_SPL(v11, 0x93), e7 = UFC3_NF_SPL(e12, 0x93);
  const V a0 = Madd(e7, d0, Madd(e12, d13, simde_mm_mul_ps(v11, d22)));
  const V r19 = simde_mm_mul_ps(simde_mm_xor_ps(a5, s8), rn), r18 = simde_mm_mul_ps(simde_mm_xor_ps(a6, s9), rn);
  const V r16 = simde_mm_mul_ps(simde_mm_xor_ps(a10, s8), rn), r63 = simde_mm_mul_ps(simde_mm_xor_ps(a0, s9), rn);
  const auto lo = [](V a, V b) {  // vmrglw a,b
    return simde_mm_castsi128_ps(simde_mm_unpacklo_epi32(simde_mm_castps_si128(b), simde_mm_castps_si128(a)));
  };
  const V h1 = nf_cloth::MrgH(r19, r16), l1 = lo(r19, r16), h2 = nf_cloth::MrgH(r18, r63), l2 = lo(r18, r63);
  out[0] = nf_cloth::MrgH(h1, h2);
  out[1] = lo(h1, h2);
  out[2] = nf_cloth::MrgH(l1, l2);
  out[3] = lo(l1, l2);
  return true;
}

[[gnu::always_inline]] inline V Mul4(V v, const V* m) {  // x m0, + y m1, + z m2, + w m3
  V r = simde_mm_mul_ps(UFC3_NF_SPL(v, 0xFF), m[0]);
  r = Madd(UFC3_NF_SPL(v, 0xAA), m[1], r);
  r = Madd(UFC3_NF_SPL(v, 0x55), m[2], r);
  return Madd(UFC3_NF_SPL(v, 0x00), m[3], r);
}

// Both spheres' vector part, in one flush-on window.
[[gnu::noinline]] inline void Transforms(PPCContext& ctx, uint8_t* base, Sphere* sp, uint32_t frame, double eps) {
  asm volatile("" : : "r"(sp) : "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(eps) : "r"(sp) : "memory");
  for (int k = 0; k < 2; ++k) {
    Sphere& s = sp[k];
    const V m[4] = {Ld(base, s.m), Ld(base, s.m + 16), Ld(base, s.m + 32), Ld(base, s.m + 48)};
    s.center = Mul4(simde_mm_load_ps(s.in[0]), m);
    s.push = Mul4(simde_mm_load_ps(s.in[1]), m);
    const uint32_t f = frame + kProd[k];
    V inv[4];
    if (!Inverse(base, m, eps, inv)) [[unlikely]]
      for (int i = 0; i < 4; ++i) inv[i] = Ld(base, f + 16 * i);
    for (int i = 0; i < 4; ++i) {
      const V p = Mul4(Ld(base, s.n + 16 * i), inv);
      if (i == 0) s.cosine = FBits(Elem(p, 0));
      St(base, f + 16 * i, p);
    }
  }
  asm volatile("" : : "r"(sp) : "memory");
  ctx.fpscr.disableFlushModeUnconditional();
}

inline double Acos(uint8_t* base, double x) {  // sub_82EFD428
  const uint32_t k = kAcos;
  const double ax = std::fabs(x), half = LoadF(base, k + 12);
  double z, y;
  uint32_t r10;
  if (ax > half) {
    z = (LoadF(base, k + 4) - ax) * half;
    y = -(std::sqrt(z) * LoadF(base, k + 8));
    r10 = 0;
  } else {
    z = ax * ax;
    y = ax;
    r10 = 8;
  }
  double p = std::fma(LoadD(base, k + 80), z, LoadD(base, k + 72));
  double q = LoadD(base, k + 120) + z;
  p = std::fma(p, z, LoadD(base, k + 64));
  q = std::fma(q, z, LoadD(base, k + 112));
  p = std::fma(p, z, LoadD(base, k + 56));
  q = std::fma(q, z, LoadD(base, k + 104));
  p = std::fma(p, z, LoadD(base, k + 48));
  q = std::fma(q, z, LoadD(base, k + 96));
  q = std::fma(q, z, LoadD(base, k + 88));
  const double r = p * z * y / q + y;
  return x >= 0.0 ? LoadD(base, k + r10 + 16) - r : LoadD(base, k + r10 + 32) + r;
}

// The particle loop's scalar chain R - sqrt(l2), * t, * 1/R has no denormal single in it (l2 < R*R, l2 zero or normal):
// R - sqrt(l2) is 0 or at least 2^-45, the products at least 2^-85 and 2^-105.
inline bool Sane(const Sphere& s) {
  return s.r >= 0x1p-20 && s.r <= 0x1p20 && s.inv >= 0x1p-20 && s.inv <= 0x1p20 && (s.t == 0.0 || (s.t >= 0x1p-40 && s.t <= 0x1p20));
}

// The original's own mode switches, for the inputs Sane() refuses: p pushed out of s (in the register layout).
[[gnu::noinline]] inline float SlowDist2(PPCContext& ctx, const V* p, const V* c) {
  asm volatile("" : : "r"(p), "r"(c) : "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : : "r"(p), "r"(c) : "memory");
  const V d = simde_mm_sub_ps(*p, *c);
  float r = FBits(Elem(Dp3(d, d), 0));
  asm volatile("" : "+w"(r) : : "memory");
  ctx.fpscr.disableFlushModeUnconditional();
  return r;
}
[[gnu::noinline]] inline void SlowPush(PPCContext& ctx, V* p, const V* push, const float* f) {
  asm volatile("" : : "r"(p), "r"(push), "r"(f) : "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : : "r"(p), "r"(push), "r"(f) : "memory");
  *p = Madd(*push, simde_mm_set1_ps(*f), *p);
  asm volatile("" : : "r"(p) : "memory");
  ctx.fpscr.disableFlushModeUnconditional();
}

inline simde__m128i LdU(uint8_t* base, uint32_t a) {  // 4 words at any alignment, the register layout
  return rex::ppc::ByteReverse128(simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(native_fn::Host(base, a))));
}
inline simde__m128i LdU3(uint8_t* base, uint32_t a) {  // the same, element 3 = 0 (12 bytes read)
  const uint8_t* h = native_fn::Host(base, a);
  int64_t xy;
  int32_t z;
  std::memcpy(&xy, h, 8);
  std::memcpy(&z, h + 8, 4);
  return rex::ppc::ByteReverse128(simde_mm_insert_epi32(simde_mm_cvtsi64_si128(xy), z, 2));
}
inline void St3(uint8_t* base, uint32_t a, simde__m128i v) {  // elements 0..2 only
  v = rex::ppc::ByteReverse128(v);
  uint8_t* h = native_fn::Host(base, a);
  const int64_t xy = simde_mm_cvtsi128_si64(v);
  const int32_t z = simde_mm_extract_epi32(v, 2);
  std::memcpy(h, &xy, 8);
  std::memcpy(h + 8, &z, 4);
}

template <bool kFast>
[[gnu::noinline]] inline void Particles(PPCContext& ctx, uint8_t* base, const Sphere* sp, uint32_t s, uint32_t entries, uint32_t src,
                                        uint32_t src_stride, uint32_t dst, uint32_t dst_stride) {
  struct Fast {
    V center, push;
    float r, rr, inv, t;
  } f[2];
  for (int k = 0; k < 2; ++k) f[k] = {sp[k].center, sp[k].push, float(sp[k].r), float(sp[k].rr), float(sp[k].inv), float(sp[k].t)};
  asm volatile("" : : "r"(f) : "memory");
  if constexpr (kFast) ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : : "r"(f) : "memory");
  uint32_t next = U16(base, U32(base, s + 32) + 2), e = 0;
  for (uint32_t i = 0; i < U32(base, s + 28); ++i, src += src_stride, dst += dst_stride) {
    const simde__m128i raw = LdU(base, src);
    St3(base, dst, raw);
    if (i != next) continue;
    int k = 1;
    if (e < entries - 1) {
      const uint32_t list = U32(base, s + 32);
      if (U32(base, list + 4 * e) & 0x80000000u) k = 0;
      ++e;
      next = U16(base, list + 4 * e + 2);
    }
    const V p = simde_mm_castsi128_ps(raw);
    if constexpr (kFast) {
      const Fast& q = f[k];
      const V d = simde_mm_sub_ps(p, q.center);
      const float l2 = FBits(Elem(Dp3(d, d), 0));
      if (!(l2 < q.rr)) continue;
      const float push = (q.r - std::sqrt(l2)) * q.t * q.inv;
      St3(base, dst, simde_mm_castps_si128(Madd(q.push, simde_mm_set1_ps(push), p)));
    } else {
      const Sphere& q = sp[k];
      const double l2 = double(SlowDist2(ctx, &p, &q.center));
      if (!(l2 < q.rr)) continue;
      const float push = float(F(F(q.r - F(std::sqrt(l2))) * q.t) * q.inv);
      V out = p;
      SlowPush(ctx, &out, &q.push, &push);
      St3(base, dst, simde_mm_castps_si128(out));
    }
  }
  asm volatile("" ::: "memory");
  if constexpr (kFast) ctx.fpscr.disableFlushModeUnconditional();
}

inline void RunStep(PPCContext& ctx, uint8_t* base) {
  const uint32_t r1 = ctx.r1.u32;
  if (r1 & 15) {
    __imp__sub_826595F8(ctx, base);
    return;
  }
  ctx.fpscr.disableFlushMode();
  asm volatile("" ::: "memory");
  const uint32_t s = ctx.r3.u32, a = ctx.r4.u32, b = ctx.r6.u32, bones = ctx.r5.u32;
  const uint32_t sa = U8(base, a + 16), sb = U8(base, b + 16), na = U8(base, a + 44), nb = U8(base, b + 44);
  const uint32_t first_a = U32(base, s + 48) * sa, first_b = U32(base, s + 52) * sb;
  const uint32_t src = U32(base, a + 8) + first_a, dst = U32(base, b + 8) + first_b;
  uint32_t src2 = U32(base, a + 36) + first_a, dst2 = U32(base, b + 36) + first_b;
  {
    const uint32_t h = U32(base, U32(base, ctx.r13.u32) + 12);
    const uint32_t end = U32(base, h + 12), cur = U32(base, h + 4);
    if (cur < end) {
      PutU32(base, cur, kMark);
      PutU32(base, cur + 4, uint32_t(REX_QUERY_TIMEBASE()));
      PutU32(base, h + 4, cur + 12);
    }
  }
  const uint32_t entries = U32(base, s + 36);
  const double scale = LoadF(base, s + 44);
  if (src2 && dst2)
    for (uint32_t i = 0; i < U32(base, s + 28); ++i, src2 += na, dst2 += nb) St3(base, dst2, LdU3(base, src2));

  const double zero = LoadF(base, kZero), one = LoadF(base, kOne);
  Sphere sp[2];
  for (int k = 0; k < 2; ++k) {
    const uint32_t o = s + 72 + 64 * k, tab = U32(base, bones + 8);
    sp[k].m = tab + (U32(base, o) << 6);
    sp[k].n = tab + (U32(base, o + 4) << 6);
    for (int e = 0; e < 3; ++e) {
      sp[k].in[0][3 - e] = float(LoadF(base, o + 24 + 4 * e) * scale);
      sp[k].in[1][3 - e] = float(LoadF(base, o + 40 + 4 * e) * scale);
    }
    sp[k].in[0][0] = float(one);
    sp[k].in[1][0] = float(zero);
    sp[k].r = F(LoadF(base, o + 8) * scale);
    sp[k].rr = F(sp[k].r * sp[k].r);
    sp[k].inv = F(one / sp[k].r);
  }
  Transforms(ctx, base, sp, r1 - kFrame, LoadF(base, kDetEps));
  const double turn = LoadF(base, kTurn), deg = LoadF(base, kDeg);
  for (int k = 0; k < 2; ++k) {
    const uint32_t o = s + 72 + 64 * k;
    const double x = double(sp[k].cosine);
    double g = std::fabs(x) < one ? F(Acos(base, x)) : x > zero ? zero : LoadF(base, kPi);
    g = F(g * deg);
    while (g < zero) g = F(g + turn);
    while (!(g < turn)) g = F(g - turn);
    const double lo = LoadF(base, o + 12), hi = LoadF(base, o + 16);
    const double t = F(F(g - lo) / F(hi - lo));
    sp[k].t = t < zero ? zero : t > one ? one : t;
  }
  if (Sane(sp[0]) && Sane(sp[1])) [[likely]]
    Particles<true>(ctx, base, sp, s, entries, src, sa, dst, sb);
  else
    Particles<false>(ctx, base, sp, s, entries, src, sa, dst, sb);
  ctx.r3.u64 = 0;
}

struct StepSpec {
  static constexpr const char* kName = "cloth_step_a";
  static constexpr uint32_t kGuest = 0x826595F8;
  static constexpr uint32_t kRegs = native_fn::kR3;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_cloth_step_a)); }
  // The profiler marker carries the time base: the two runs would differ there.
  static bool VerifyEligible(PPCContext& ctx, uint8_t* base) {
    const uint32_t h = U32(base, U32(base, ctx.r13.u32) + 12);
    return !(U32(base, h + 4) < U32(base, h + 12));
  }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    out.Add(ctx.r1.u32 - kFrame + 160, 128);  // the products (put back for the original: a singular matrix reads them)
    const uint32_t s = ctx.r3.u32, a = ctx.r4.u32, b = ctx.r6.u32, n = U32(base, s + 28);
    if (!n) return;
    if (n > 65536) {
      out.overflow = true;
      return;
    }
    const uint32_t sa = U8(base, a + 16), sb = U8(base, b + 16), nb = U8(base, b + 44);
    const uint32_t first_b = U32(base, s + 52) * sb;
    out.Add(U32(base, b + 8) + first_b, (n - 1) * sb + 12);
    const uint32_t dst2 = U32(base, b + 36) + first_b;
    if (dst2 && U32(base, a + 36) + U32(base, s + 48) * sa) out.Add(dst2, (n - 1) * nb + 12);
  }
  static void Native(PPCContext& ctx, uint8_t* base) { RunStep(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { RunStep(ctx, base); }
};

struct PointSpec {
  static constexpr const char* kName = "cloth_point";
  static constexpr uint32_t kGuest = 0x826600B8;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_cloth_point)); }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    out.Add((ctx.r3.u32 + (U16(base, ctx.r4.u32) << 4)) & ~15u, 16);
  }
  static void Native(PPCContext& ctx, uint8_t* base) { RunPoint(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { RunPoint(ctx, base); }
};

}  // namespace ufc3::nf_cloth_step
