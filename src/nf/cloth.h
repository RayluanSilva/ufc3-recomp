// ufc3 (2026-12-21): native versions of two ClothThread functions (1.15% + 0.68% of the fight's CPU), written from the UFC
// listing and their generated C++ (DEFINE_REX_FUNC(sub_8265CC30) / (sub_8265C980)).
//
// sub_8265C980, the cube-map texel lookup (a leaf): r3 = the body shape S, r4 = a direction d (vector), r5 = out face (u32),
//   r6 / r7 = out texel column / row (u32), r8 / r9 = out fractions (float).
//   axis = the largest |d.xyz| (vmaxfp tree, vcmpgefp, a dot product with the weights at 0x82068440 masked by 0x82068260,
//          vctsxs, then (21920 >> 2*i) & 3: always 0..2); face = 2*axis + (every lane of K(0x82067E70) > d[axis] ? 1 : 0);
//   *r5 = face (stored first; d is re-read after it, as the original does); d *= float(1 / |d[axis]|) unless |d[axis]| == Z;
//   p = (d + K(0x82002280)) * half * S+144 (VMX, flush-to-zero on); i = trunc(p), q = i + K(0x820E0B20) (the float-bits trick:
//   (q >> 6) & 0xFFFF is the integer), f = p - i; the two coordinates other than axis go to r6 / r7 (integers) and r8 / r9
//   (fractions): axis 0 -> z, y; 1 -> x, z; 2 -> x, y.
// sub_8265CC30, the body-surface probe (calls the two vector helpers below and the leaf): r3 = S, r4 = a world point (vector),
//   r6 = out surface point (vector), r7 = out surface normal (vector) (f1 from the callers is not read).
//   local = S+80 matrix (rows 0..3) * point (sub_824BCC10: row0*x + row3, + row1*y, + row2*z, vmaddfp as mul + add);
//   inv = 1 / S+144 with one Newton step (K 0x82067E80); dir = local * rsqrt(|local|^2) (two Newton steps with K 0x82067EF0,
//   0 when the length is 0); the leaf on dir (inlined here, the same code as the leaf's native version); then the radius:
//   three bytes of the face's 2-byte texels (S+32 data, S+14 stride, S+44+4*face face offsets) bilinearly mixed with the
//   fractions (flipped with a -1 step when below half) and scaled by inv.w and half; out point = inverse transform (sub_824BCC50:
//   (p - row3) . rows 0..2, w from K 0x82067E70) of dir * radius (stored, re-read, rewritten at r6 as the original does);
//   normal: the three neighbouring texel directions (per face, from the texel centres s, t and the step 2 / S+12), normalized,
//   scaled by their texel values, cross product of the differences, times the sign (+-1 and K 0x82000E6C products), normalized,
//   rotated back by rows 0..2 of S+80 (re-read after the stores), w from K 0x82067E70; stored at r7.
//   The guest helpers sub_824BCC10 / sub_824BCC50 are pure (vector in / vector out, no globals or locks): inlined here.
// FP mode: the generated code runs the scalar work with flush-to-zero off and each VMX run with it on. Here (sub_8265CC30) one
//   flush window does it all when no float rounding lands below FLT_MIN (then flush changes nothing; see FastAll), else the
//   slow path does the rest a window per VMX run as the original; off at exit (the epilogue's __restfpr_28; the leaf's exit too).
// Constants (0x8200xxxx..0x8217xxxx .rdata) are read from guest memory on every call, as the original does. Guest memory is
// read in the original's order relative to its stores (the matrix again after each store to r6).
// Falls back to the original (__imp__) when r1 is not 16-byte aligned (the stack vectors would then not be the words the
// original reads) or when the axis computes to 3 (impossible: 21920 is an immediate; the original then reads an unwritten stack word).
// Not reproduced (lean): the dead stack (frames, the leaf's scratch, the saved registers) and the volatile registers left; no
// caller reads r3 / f1 / v2 after either call (generated callers checked: sub_8265D338, sub_8265D388 x4; the leaf: sub_8265CC30 only).
// Assumed: r6 / r7 never point into the .rdata constants (read once per call here; the original re-reads some after its stores).
//
// Offline check (tools/equiv/equiv_cloth.cpp on the phone, 2026-12-21): 2 x 25,000 cases each (seeds 1, 2; random shapes,
//   points, directions, constants incl. NaN / inf / denormals / tiny values, outputs over the matrix / scale / point, every face,
//   all three paths: fast, slow, fast + slow tail; and 25,000 forced slow): 0 words differing other than NaN vs NaN (operand
//   order), FP mode equal. Speed (same harness, one input): original 653 ns per call, native 354 ns (slow path 546 ns).
//
// --ufc3_nf_cloth_surface (sub_8265CC30), --ufc3_nf_cloth_texel (sub_8265C980) = off | verifylean | lean (default verifylean).

#pragma once

#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc/intrinsics.h>
#include <simde/x86/sse4.1.h>

#include "../native_fn.h"

REXCVAR_DECLARE(std::string, ufc3_nf_cloth_surface);
REXCVAR_DECLARE(std::string, ufc3_nf_cloth_texel);

REX_EXTERN(__imp__sub_8265CC30);
REX_EXTERN(__imp__sub_8265C980);

namespace ufc3::nf_cloth {

constexpr uint32_t kZero = 0x82140000u - 25124u;   // Z (lis -32236)
constexpr uint32_t kOne = 0x82180000u - 21656u;    // 1.0 (lis -32232)
constexpr uint32_t kHalf = 0x82000000u + 4868u;    // f11 / the leaf's lvlx
constexpr uint32_t kTwo = 0x82000000u + 4872u;     // f29
constexpr uint32_t kC0 = 0x82000000u + 3692u;      // f30
constexpr uint32_t kOff = 0x82000000u + 8832u;     // the leaf's added vector
constexpr uint32_t kMagic = 0x820E0000u + 2848u;   // the leaf's float-to-int vector
constexpr uint32_t kW = 0x82070000u - 32400u;      // 0x82067E70: w lanes / the leaf's sign compare
constexpr uint32_t kRcp = 0x82070000u - 32384u;    // 0x82067E80: Newton 1 for the reciprocal
constexpr uint32_t kRsq = 0x82070000u - 32272u;    // 0x82067EF0: Newton half for rsqrt
constexpr uint32_t kAbs = 0x82070000u - 31360u;    // 0x82068580: abs mask
constexpr uint32_t kMask = 0x82070000u - 32192u + 32u;   // 0x82068260
constexpr uint32_t kWeights = 0x82070000u - 32192u + 512u;  // 0x82068440

using V = simde__m128;

inline uint32_t U32(uint8_t* base, uint32_t a) {
  uint32_t u;
  std::memcpy(&u, native_fn::Host(base, a), 4);
  return __builtin_bswap32(u);
}
inline uint32_t U16(uint8_t* base, uint32_t a) {
  uint16_t u;
  std::memcpy(&u, native_fn::Host(base, a), 2);
  return __builtin_bswap16(u);
}
inline uint32_t U8(uint8_t* base, uint32_t a) { return *native_fn::Host(base, a); }
inline void PutU32(uint8_t* base, uint32_t a, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(native_fn::Host(base, a), &v, 4);
}
inline float FBits(uint32_t u) {
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}
inline uint32_t Bits(float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  return u;
}
inline double F(double d) { return double(float(d)); }
inline double LoadF(uint8_t* base, uint32_t a) {  // lfs
  double d = double(FBits(U32(base, a)));
  asm volatile("" : "+w"(d));  // keep the widening (a signaling NaN is quieted by it, as in the original)
  return d;
}
// lvx / stvx: 16-byte aligned, the register layout of the generated code (PPC element e = lane 3 - e).
inline V Ld(uint8_t* base, uint32_t a) {
  return simde_mm_castsi128_ps(
      rex::ppc::ByteReverse128(simde_mm_load_si128(reinterpret_cast<simde__m128i*>(native_fn::Host(base, a & ~15u)))));
}
inline void St(uint8_t* base, uint32_t a, V v) {
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(native_fn::Host(base, a & ~15u)),
                       rex::ppc::ByteReverse128(simde_mm_castps_si128(v)));
}
// lvlx's element 0: the bytes from a to the end of its 16-byte block, zeros past it.
inline uint32_t LvlxWord(uint8_t* base, uint32_t a) {
  if ((a & 15) <= 12) return U32(base, a);
  uint32_t w = 0;
  for (uint32_t i = 0; i < 16 - (a & 15); ++i) w |= U8(base, a + i) << (24 - 8 * i);
  return w;
}
inline V SplatBits(uint32_t u) { return simde_mm_castsi128_ps(simde_mm_set1_epi32(int(u))); }
inline uint32_t Elem(V v, int e) {  // PPC element e
  uint32_t a[4];
  simde_mm_storeu_ps(reinterpret_cast<float*>(a), v);
  return a[3 - e];
}
// Elements 0..3 as stfs'd floats into a vector.
inline V Vec(double e0, double e1, double e2, double e3) {
  return simde_mm_set_ps(float(e0), float(e1), float(e2), float(e3));
}
inline V Nmsub(V a, V b, V c) {  // vnmsubfp as the generated code: -(a*b - c)
  return simde_mm_xor_ps(simde_mm_sub_ps(simde_mm_mul_ps(a, b), c), simde_mm_castsi128_ps(simde_mm_set1_epi32(int(0x80000000))));
}
inline V Madd(V a, V b, V c) { return simde_mm_add_ps(simde_mm_mul_ps(a, b), c); }
inline V Rsqrte(V a) { return simde_mm_div_ps(simde_mm_set1_ps(1), simde_mm_sqrt_ps(a)); }
inline V Sel(V a, V b, V m) {  // vsel: m ? b : a
  return simde_mm_castsi128_ps(simde_mm_or_si128(simde_mm_andnot_si128(simde_mm_castps_si128(m), simde_mm_castps_si128(a)),
                                                 simde_mm_and_si128(simde_mm_castps_si128(m), simde_mm_castps_si128(b))));
}
inline V Dp3(V a, V b) { return simde_mm_dp_ps(a, b, 0xEF); }
#define UFC3_NF_SPL(v, imm) simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(v), imm))
inline V MrgH(V a, V b) {  // vmrghw d,a,b as the generated code: unpackhi(b, a)
  return simde_mm_castsi128_ps(simde_mm_unpackhi_epi32(simde_mm_castps_si128(b), simde_mm_castps_si128(a)));
}

struct LeafK {
  V abs, mask, weights, w;
};
inline LeafK LoadLeafK(uint8_t* base) { return {Ld(base, kAbs), Ld(base, kMask), Ld(base, kWeights), Ld(base, kW)}; }

// The leaf's axis (r10) from the direction (VMX part; flush-to-zero must be on).
inline uint32_t AxisOf(V d, const LeafK& k) {
  const V zero = simde_mm_setzero_ps();
  V v11 = simde_mm_castsi128_ps(simde_mm_and_si128(simde_mm_castps_si128(d), simde_mm_castps_si128(k.abs)));
  v11 = simde_mm_blend_ps(v11, zero, 1);
  const V v10 = UFC3_NF_SPL(v11, 0x4E);
  const V v9 = rex::ppc::simde_mm_vmaxfp(v11, v10);
  const V v8 = UFC3_NF_SPL(v9, 0x93);
  const V v7 = rex::ppc::simde_mm_vmaxfp(v9, v8);
  const V v6 = simde_mm_cmpge_ps(v11, v7);
  const V v5 = simde_mm_castsi128_ps(simde_mm_and_si128(simde_mm_castps_si128(v6), simde_mm_castps_si128(k.mask)));
  const V v4 = simde_mm_dp_ps(v5, k.weights, 0xFF);
  const simde__m128i v3 = rex::ppc::simde_mm_vctsxs(v4);
  uint32_t a[4];
  simde_mm_storeu_si128(reinterpret_cast<simde__m128i*>(a), v3);
  uint32_t sh = (a[3] << 1) & 0x3F;
  if (sh > 31) sh = 31;
  return uint32_t(int32_t(21920) >> sh) & 3;
}
inline bool AllBelow(V kw, uint32_t c) {  // vcmpgtfp. K, splat(c): every lane true
  return simde_mm_movemask_ps(simde_mm_cmpgt_ps(kw, SplatBits(c))) == 0xF;
}

struct Frac {
  uint32_t ints[3];   // elements 0..2 of (q >> 6) & 0xFFFF
  uint32_t fracs[3];  // elements 0..2 of p - trunc(p), bits
};
// The leaf's second VMX run (flush-to-zero on inside): v = d, times splat(rcp) when mul.
[[gnu::noinline]] inline void LeafFrac(PPCContext& ctx, V v, bool mul, uint32_t rcp, V off, uint32_t half, V scale, V magic,
                                       Frac& out) {
  V r = SplatBits(rcp), h = SplatBits(half);
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(v), "+w"(r), "+w"(h), "+w"(off), "+w"(scale), "+w"(magic));
  if (mul) v = simde_mm_mul_ps(v, r);
  const V v12 = simde_mm_add_ps(v, off);
  const V v8 = simde_mm_mul_ps(v12, h);
  const V v7 = simde_mm_mul_ps(v8, scale);
  const V v6 = simde_mm_round_ps(v7, SIMDE_MM_FROUND_TO_ZERO | SIMDE_MM_FROUND_NO_EXC);
  V v5 = simde_mm_add_ps(v6, magic);
  V v4 = simde_mm_sub_ps(v7, v6);
  asm volatile("" : "+w"(v5), "+w"(v4));
  ctx.fpscr.disableFlushModeUnconditional();
  for (int e = 0; e < 3; ++e) {
    out.ints[e] = (Elem(v5, e) >> 6) & 0xFFFF;
    out.fracs[e] = Elem(v4, e);
  }
}
// Which coordinates go to r6 / r7 (and r8 / r9) for each axis.
constexpr int kFirst[3] = {2, 0, 0}, kSecond[3] = {1, 2, 1};

// The leaf's VMX axis run on its own (flush-to-zero on inside).
[[gnu::noinline]] inline uint32_t LeafAxis(PPCContext& ctx, V d, const LeafK& k) {
  LeafK kk = k;
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(d), "+w"(kk.abs), "+w"(kk.mask), "+w"(kk.weights));
  return AxisOf(d, kk);
}
[[gnu::noinline]] inline bool LeafBelow(PPCContext& ctx, V kw, uint32_t c) {
  ctx.fpscr.enableFlushMode();  // still on from LeafAxis
  asm volatile("" : "+w"(kw));
  return AllBelow(kw, c);
}

// sub_8265C980 on its own. false: not run (nothing written; the caller runs the original).
inline bool RunLeaf(PPCContext& ctx, uint8_t* base) {
  if (ctx.r1.u32 & 15) return false;
  const uint32_t s = ctx.r3.u32, d = ctx.r4.u32;
  const LeafK k = LoadLeafK(base);
  const uint32_t axis = LeafAxis(ctx, Ld(base, d), k);
  if (axis == 3) return false;  // not reached (see the header)
  const bool below = LeafBelow(ctx, k.w, LvlxWord(base, d + 4 * axis));
  PutU32(base, ctx.r5.u32, 2 * axis + (below ? 1 : 0));
  ctx.fpscr.disableFlushMode();
  const double c = std::fabs(LoadF(base, d + 4 * axis));
  const double z = LoadF(base, kZero);
  const V v0 = Ld(base, d);
  const bool mul = !(c == z);
  uint32_t rcp = 0;
  if (mul) rcp = Bits(float(F(LoadF(base, kOne) / c)));
  const uint32_t half = LvlxWord(base, kHalf);
  Frac fr;
  LeafFrac(ctx, v0, mul, rcp, Ld(base, kOff), half, Ld(base, s + 144), Ld(base, kMagic), fr);
  PutU32(base, ctx.r6.u32, fr.ints[kFirst[axis]]);
  PutU32(base, ctx.r7.u32, fr.ints[kSecond[axis]]);
  PutU32(base, ctx.r8.u32, fr.fracs[kFirst[axis]]);
  PutU32(base, ctx.r9.u32, fr.fracs[kSecond[axis]]);
  return true;
}

// ---- sub_8265CC30 ----
//
// The VMX parts (Vmx1..Vmx4) want flush-to-zero on, the scalar parts (ScalarA / ScalarB) off. Fast path: everything in ONE
// flush window (each on/off pair of FPCR writes costs ~30 ns on the phone): the scalar parts then run with flush on too, which
// changes nothing unless a float rounding lands below FLT_MIN (the only flush-sensitive step there: every double operand is a
// float or an integer, so no double result is ever denormal, and the constants are widened outside the window). FlagR flags
// that; the fast path then stops before its first store (ScalarA) or before the normal (ScalarB) and the slow path (a window
// per VMX part, as the generated code runs them) does that part again.

struct PlainR {
  double operator()(double d) const { return F(d); }
};
struct FlagR {
  bool bad = false;
  double operator()(double d) {
    const double a = std::fabs(d);
    bad |= a != 0 && a < 0x1p-126;  // NaN: false
    return F(d);
  }
};

struct Consts {  // lfs / lvx of the .rdata constants, outside any flush window
  double one, half, two, c0, z;
  float one_f, c0_f, z_f;
  uint32_t half_bits;
  V off, magic, rcp, rsq, w;
  LeafK k;
};
inline void LoadConsts(uint8_t* base, Consts& K) {
  K.one = LoadF(base, kOne);
  K.half = LoadF(base, kHalf);
  K.two = LoadF(base, kTwo);
  K.c0 = LoadF(base, kC0);
  K.z = LoadF(base, kZero);
  K.one_f = float(K.one);
  K.c0_f = float(K.c0);
  K.z_f = float(K.z);
  K.half_bits = LvlxWord(base, kHalf);
  K.off = Ld(base, kOff);
  K.magic = Ld(base, kMagic);
  K.rcp = Ld(base, kRcp);
  K.rsq = Ld(base, kRsq);
  K.w = Ld(base, kW);
  K.k = LoadLeafK(base);
}

struct W1Out {
  V inv, dir;
  uint32_t axis;
  bool below;
};
// sub_824BCC10, the inverse scale, the normalized direction, the leaf's axis and sign.
inline void Vmx1(V pt, V r0, V r1, V r2, V r3, V scale, const Consts& K, W1Out& o) {
  const V zero = simde_mm_setzero_ps();
  const V x = UFC3_NF_SPL(pt, 0xFF), y = UFC3_NF_SPL(pt, 0xAA), z = UFC3_NF_SPL(pt, 0x55);
  const V v8 = Madd(r0, x, r3);
  const V v5 = Madd(r1, y, v8);
  const V local = Madd(r2, z, v5);
  const V v11 = Dp3(local, local);
  V v13 = simde_mm_div_ps(simde_mm_set1_ps(1), scale);
  const V v6 = Nmsub(v13, scale, K.rcp);
  V v0 = Rsqrte(v11);
  const V v4 = simde_mm_mul_ps(v11, K.rsq);
  const V eq0 = simde_mm_cmpeq_ps(zero, v11);
  v13 = Madd(v6, v13, v13);
  const V v10 = simde_mm_mul_ps(v0, v0);
  const V n1 = Nmsub(v4, v10, K.rsq);
  v0 = Madd(v0, n1, v0);
  const V sq = simde_mm_mul_ps(v0, v0);
  const V n2 = Nmsub(v4, sq, K.rsq);
  v0 = Madd(v0, n2, v0);
  const V len = Sel(v0, zero, eq0);
  const V v3 = UFC3_NF_SPL(len, 0xFF);
  const V dir = simde_mm_mul_ps(local, v3);
  o.inv = v13;
  o.dir = dir;
  o.axis = AxisOf(dir, K.k);
  o.below = o.axis < 3 && AllBelow(K.k.w, Elem(dir, int(o.axis)));
}
// The leaf's fractions (as LeafFrac, without the window).
inline void Vmx2(V v, bool mul, uint32_t rcp, V scale, const Consts& K, Frac& out) {
  if (mul) v = simde_mm_mul_ps(v, SplatBits(rcp));
  const V v12 = simde_mm_add_ps(v, K.off);
  const V v8 = simde_mm_mul_ps(v12, SplatBits(K.half_bits));
  const V v7 = simde_mm_mul_ps(v8, scale);
  const V v6 = simde_mm_round_ps(v7, SIMDE_MM_FROUND_TO_ZERO | SIMDE_MM_FROUND_NO_EXC);
  const V v5 = simde_mm_add_ps(v6, K.magic);
  const V v4 = simde_mm_sub_ps(v7, v6);
  for (int e = 0; e < 3; ++e) {
    out.ints[e] = (Elem(v5, e) >> 6) & 0xFFFF;
    out.fracs[e] = Elem(v4, e);
  }
}
// dir * radius stored at r6, then sub_824BCC50 on it (re-read, with the matrix re-read) back into r6.
inline void Vmx3(uint8_t* base, V dir, uint32_t rad, uint32_t out, uint32_t m, const Consts& K) {
  V p = simde_mm_mul_ps(dir, SplatBits(rad));
  asm volatile("" : "+w"(p));
  St(base, out, p);
  const V v0 = Ld(base, out);
  const V row0 = Ld(base, m), row3 = Ld(base, m + 48), row1 = Ld(base, m + 16), row2 = Ld(base, m + 32);
  const V v11 = simde_mm_sub_ps(v0, row3);
  const V v8 = Dp3(row1, v11);
  const V v7 = Dp3(row2, v11);
  const V v6 = Dp3(row0, v11);
  const V v5 = MrgH(v8, K.w);
  const V v4 = MrgH(v6, v7);
  V v3 = MrgH(v4, v5);
  asm volatile("" : "+w"(v3));
  St(base, out, v3);
}

struct Mid {  // sub_8265CC30's state after the radius
  V dir;
  uint32_t face, r26, r27, r28, r30;
  double f28;
  float s80, c120, b116, a112, rad;
};
// After the leaf: the sign flips, the three texel values, the radius.
template <class R>
inline void ScalarA(R& f, uint8_t* base, uint32_t s, const Consts& K, const W1Out& w1, const Frac& fr, Mid& o) {
  const uint32_t axis = w1.axis;
  o.dir = w1.dir;
  o.face = 2 * axis + (w1.below ? 1 : 0);
  o.r28 = fr.ints[kFirst[axis]];  // the leaf's r6 / r7 / r8 / r9: sp+116, sp+120, sp+96, sp+112
  o.r30 = fr.ints[kSecond[axis]];
  double u = double(FBits(fr.fracs[kFirst[axis]])), v = double(FBits(fr.fracs[kSecond[axis]]));
  const double one = K.one, c0 = K.c0, two = K.two, half = K.half;
  double f28 = one;
  o.s80 = K.one_f;
  o.r26 = 1;
  o.r27 = 1;
  if (u < half) {
    o.s80 = K.c0_f;
    f28 = c0;
    o.r26 = uint32_t(-1);
  } else {
    u = f(one - u);
  }
  if (v < half) {
    f28 = f(f28 * c0);
    o.s80 = float(f28);
    o.r27 = uint32_t(-1);
  } else {
    v = f(one - v);
  }
  o.f28 = f28;
  const double invw = double(FBits(Elem(w1.inv, 3)));
  const uint32_t stride = U16(base, s + 14), data = U32(base, s + 32);
  const uint32_t faceoff = U32(base, s + 4 * (o.face + 11));
  const double f9 = f(u * two), f10 = f(v * two);
  const double f7 = f(one - f9), f8 = f(one - f10);
  const uint32_t A = (o.r28 + 1) * stride + data + faceoff;
  const uint32_t byteA = U8(base, A + o.r27 + o.r30 + 1);
  const uint32_t byteB = U8(base, (o.r26 + o.r28 + 1) * stride + data + o.r30 + faceoff + 1);
  const uint32_t byteC = U8(base, A + o.r30 + 1);
  const double fc = F(double(int64_t(byteC))), fa = F(double(int64_t(byteA))), fb = F(double(int64_t(byteB)));
  const double c120 = f(fc * invw);
  const double a112 = f(fa * invw);
  const double f4 = f(f10 * c120);
  const double b116 = f(fb * invw);
  const double f3 = f(f9 * c120);
  const double f2 = f(std::fma(f8, a112, f4));
  const double f1 = f(std::fma(f7, b116, f3));
  const double sum = f(f2 + f1);
  o.rad = float(f(sum * half));
  o.c120 = float(c120);
  o.b116 = float(b116);
  o.a112 = float(a112);
}
// The leaf inside sub_8265CC30, from its first VMX part's results to the fractions.
template <class R>
inline bool LeafScalar(R& f, const Consts& K, const W1Out& w1, uint32_t& rcp) {
  const double c = std::fabs(double(FBits(Elem(w1.dir, int(w1.axis)))));
  const bool mul = !(c == K.z);
  rcp = mul ? Bits(float(f(K.one / c))) : 0;
  return mul;
}

struct Tail {
  V v31, v29, v30;
  float s80;
};
// The texel centres, the step and the three directions of the normal (reads S+12 after the stores to r6).
template <class R>
inline void ScalarB(R& f, uint8_t* base, uint32_t s, const Consts& K, const Mid& md, Tail& t) {
  const double one = K.one, two = K.two;
  const double dim = F(double(int64_t(U16(base, s + 12))));
  const double fr28 = F(double(int64_t(md.r28))), fr30 = F(double(int64_t(md.r30)));
  const double inv_dim = f(one / dim);
  const double step = f(inv_dim * two);
  const double tt = f(f(std::fma(fr28, step, -one)) + inv_dim);
  const double sx = f(f(std::fma(fr30, step, -one)) + inv_dim);
  const double a26 = F(double(int32_t(md.r26))), a27 = F(double(int32_t(md.r27)));
  const float s2 = float(f(std::fma(a27, step, sx)));  // the column neighbour
  const float t2 = float(f(std::fma(a26, step, tt)));  // the row neighbour
  const float ts = float(tt), ss = float(sx), kz = K.z_f;
  const float p = (md.face & 1) ? K.c0_f : K.one_f;
  t.s80 = md.s80;
  if (md.face == 0 || md.face == 2 || md.face == 5) t.s80 = float(f(md.f28 * K.c0));
  if (md.face < 2) {
    t.v31 = simde_mm_set_ps(p, ss, ts, kz);
    t.v29 = simde_mm_set_ps(p, s2, ts, kz);
    t.v30 = simde_mm_set_ps(p, ss, t2, kz);
  } else if (md.face < 4) {
    t.v31 = simde_mm_set_ps(ts, p, ss, kz);
    t.v29 = simde_mm_set_ps(ts, p, s2, kz);
    t.v30 = simde_mm_set_ps(t2, p, ss, kz);
  } else {
    t.v31 = simde_mm_set_ps(ts, ss, p, kz);
    t.v29 = simde_mm_set_ps(ts, s2, p, kz);
    t.v30 = simde_mm_set_ps(t2, ss, p, kz);
  }
}
// The normal: the three texel directions normalized, scaled by their texel values, the cross product of the differences,
// times the sign, normalized, rotated back by rows 0..2 (re-read); stored at r7.
inline void Vmx4(uint8_t* base, const Tail& t, const Mid& md, uint32_t m, uint32_t out, const Consts& K) {
  const V zero = simde_mm_setzero_ps();
  const V v31 = t.v31, v29 = t.v29, v30 = t.v30;
  const V v19 = simde_mm_set1_ps(md.c120), v18 = simde_mm_set1_ps(md.b116), v16 = simde_mm_set1_ps(md.a112),
          v14 = simde_mm_set1_ps(t.s80);
  const V v0 = K.rsq;
  const V v23 = Ld(base, m), v15 = Ld(base, m + 16), v63 = Ld(base, m + 32);
  const V v28 = K.w;
  V v6 = Dp3(v31, v31);
  V v3 = Dp3(v29, v29);
  V v1 = Dp3(v30, v30);
  V v13 = Rsqrte(v6), v12 = Rsqrte(v3), v11 = Rsqrte(v1);
  const V v2 = simde_mm_mul_ps(v3, v0);
  const V v26 = simde_mm_cmpeq_ps(zero, v3);
  V v4 = simde_mm_mul_ps(v6, v0);
  V v5 = simde_mm_mul_ps(v1, v0);
  const V v27 = simde_mm_cmpeq_ps(zero, v1);
  const V v25 = simde_mm_cmpeq_ps(zero, v6);
  v3 = simde_mm_mul_ps(v13, v13);
  v1 = simde_mm_mul_ps(v12, v12);
  v6 = simde_mm_mul_ps(v11, v11);
  const V v24 = Nmsub(v4, v3, v0);
  v3 = Nmsub(v2, v1, v0);
  v4 = Nmsub(v5, v6, v0);
  v6 = Madd(v13, v24, v13);
  v12 = Madd(v12, v3, v12);
  v13 = Madd(v11, v4, v11);
  v5 = Sel(v6, zero, v25);
  v11 = Sel(v12, zero, v26);
  v12 = Sel(v13, zero, v27);
  const V v62 = simde_mm_mul_ps(v31, v5);
  const V v61 = simde_mm_mul_ps(v29, v11);
  const V v60 = simde_mm_mul_ps(v30, v12);
  const V v59 = simde_mm_mul_ps(v62, v19);
  const V v58 = simde_mm_mul_ps(v61, v16);
  const V v57 = simde_mm_mul_ps(v60, v18);
  const V v56 = simde_mm_sub_ps(v58, v59);
  const V v55 = simde_mm_sub_ps(v57, v59);
  const V v54 = UFC3_NF_SPL(v56, 0x9C), v53 = UFC3_NF_SPL(v55, 0x78), v52 = UFC3_NF_SPL(v56, 0x78),
          v51 = UFC3_NF_SPL(v55, 0x9C);
  const V v50 = simde_mm_mul_ps(v53, v54);
  const V v49 = simde_mm_mul_ps(v51, v52);
  const V v48 = simde_mm_sub_ps(v49, v50);
  const V v47 = simde_mm_mul_ps(v48, v14);
  const V v46 = Dp3(v47, v47);
  v13 = Rsqrte(v46);
  v11 = simde_mm_mul_ps(v46, v0);
  const V v9 = simde_mm_cmpeq_ps(zero, v46);
  v12 = simde_mm_mul_ps(v13, v13);
  V n = Nmsub(v11, v12, v0);
  n = Madd(v13, n, v13);
  v13 = Sel(n, zero, v9);
  const V v45 = simde_mm_mul_ps(v47, v13);
  const V v44 = Dp3(v15, v45);
  const V v43 = Dp3(v23, v45);
  const V v42 = Dp3(v63, v45);
  const V v41 = MrgH(v44, v28);
  const V v40 = MrgH(v43, v42);
  V v39 = MrgH(v40, v41);
  asm volatile("" : "+w"(v39));
  St(base, out, v39);
}

// The flush windows of the slow path, one per VMX part as the generated code runs them.
inline void BarrierK(Consts& K) {
  asm volatile("" : "+w"(K.off), "+w"(K.magic), "+w"(K.rcp), "+w"(K.rsq), "+w"(K.w));
  asm volatile("" : "+w"(K.k.abs), "+w"(K.k.mask), "+w"(K.k.weights), "+w"(K.k.w));
  asm volatile("" : "+w"(K.one), "+w"(K.half), "+w"(K.two), "+w"(K.c0), "+w"(K.z));
  asm volatile("" : "+w"(K.one_f), "+w"(K.c0_f), "+w"(K.z_f));
}
[[gnu::noinline]] inline void Window1(PPCContext& ctx, V pt, V r0, V r1, V r2, V r3, V scale, Consts K, W1Out& o) {
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(pt), "+w"(r0), "+w"(r1), "+w"(r2), "+w"(r3), "+w"(scale));
  BarrierK(K);
  Vmx1(pt, r0, r1, r2, r3, scale, K, o);
  asm volatile("" : "+w"(o.inv), "+w"(o.dir));
  ctx.fpscr.disableFlushModeUnconditional();
}
[[gnu::noinline]] inline void Window2(PPCContext& ctx, V v, bool mul, uint32_t rcp, V scale, Consts K, Frac& out) {
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(v), "+w"(scale));
  BarrierK(K);
  Vmx2(v, mul, rcp, scale, K, out);
  asm volatile("" ::: "memory");
  ctx.fpscr.disableFlushModeUnconditional();
}
[[gnu::noinline]] inline void Window3(PPCContext& ctx, uint8_t* base, V dir, uint32_t rad, uint32_t out, uint32_t m, Consts K) {
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(dir));
  BarrierK(K);
  Vmx3(base, dir, rad, out, m, K);
  ctx.fpscr.disableFlushModeUnconditional();
}
[[gnu::noinline]] inline void Window4(PPCContext& ctx, uint8_t* base, Tail t, const Mid& md, uint32_t m, uint32_t out, Consts K) {
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(t.v31), "+w"(t.v29), "+w"(t.v30), "+w"(t.s80));
  BarrierK(K);
  Vmx4(base, t, md, m, out, K);
  ctx.fpscr.disableFlushModeUnconditional();
}

// The slow path's last part: the normal (flush off for the scalars, a window for the VMX part).
inline void SlowTail(PPCContext& ctx, uint8_t* base, uint32_t s, const Consts& K, const Mid& md, uint32_t out_n) {
  PlainR f;
  Tail t;
  ScalarB(f, base, s, K, md, t);
  Window4(ctx, base, t, md, s + 80, out_n, K);
}
// The slow path from the start. false: not run (nothing written).
inline bool SlowAll(PPCContext& ctx, uint8_t* base, const Consts& K) {
  const uint32_t s = ctx.r3.u32, m = s + 80;
  const V scale = Ld(base, s + 144);
  W1Out w1;
  Window1(ctx, Ld(base, ctx.r4.u32), Ld(base, m), Ld(base, m + 16), Ld(base, m + 32), Ld(base, m + 48), scale, K, w1);
  if (w1.axis == 3) return false;  // not reached (see the header)
  PlainR f;
  uint32_t rcp;
  const bool mul = LeafScalar(f, K, w1, rcp);
  Frac fr;
  Window2(ctx, w1.dir, mul, rcp, scale, K, fr);
  Mid md;
  ScalarA(f, base, s, K, w1, fr, md);
  Window3(ctx, base, md.dir, Bits(md.rad), ctx.r6.u32, m, K);
  SlowTail(ctx, base, s, K, md, ctx.r7.u32);
  return true;
}

// The fast path: one flush window. 0 = done; 1 = nothing written, run the slow path; 2 = r6 written, run the slow tail (md);
// 3 = nothing written, run the original.
[[gnu::noinline]] inline int FastAll(PPCContext& ctx, uint8_t* base, Consts K, Mid& md) {
  const uint32_t s = ctx.r3.u32, m = s + 80;
  V pt = Ld(base, ctx.r4.u32), r0 = Ld(base, m), r1 = Ld(base, m + 16), r2 = Ld(base, m + 32), r3 = Ld(base, m + 48);
  V scale = Ld(base, s + 144);
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(pt), "+w"(r0), "+w"(r1), "+w"(r2), "+w"(r3), "+w"(scale));
  BarrierK(K);
  W1Out w1;
  Vmx1(pt, r0, r1, r2, r3, scale, K, w1);
  int status = 0;
  if (w1.axis == 3) {
    status = 3;
  } else {
    FlagR f;
    uint32_t rcp;
    const bool mul = LeafScalar(f, K, w1, rcp);
    Frac fr;
    Vmx2(w1.dir, mul, rcp, scale, K, fr);
    ScalarA(f, base, s, K, w1, fr, md);
    if (f.bad) {
      status = 1;
    } else {
      Vmx3(base, md.dir, Bits(md.rad), ctx.r6.u32, m, K);
      Tail t;
      ScalarB(f, base, s, K, md, t);
      if (f.bad) status = 2;
      else Vmx4(base, t, md, m, ctx.r7.u32, K);
    }
  }
  asm volatile("" ::: "memory");
  ctx.fpscr.disableFlushModeUnconditional();
  return status;
}

// false: not run (nothing written; the caller runs the original).
inline bool RunSurface(PPCContext& ctx, uint8_t* base) {
  ctx.fpscr.disableFlushMode();  // the prologue's __savefpr_28
  if (ctx.r1.u32 & 15) return false;
  Consts K;
  LoadConsts(base, K);
  Mid md;
  switch (FastAll(ctx, base, K, md)) {
    case 0: return true;
    case 1: return SlowAll(ctx, base, K);
    case 2: SlowTail(ctx, base, ctx.r3.u32, K, md, ctx.r7.u32); return true;
    default: return false;
  }
}

struct SurfaceSpec {
  static constexpr const char* kName = "cloth_surface";
  static constexpr uint32_t kGuest = 0x8265CC30;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_cloth_surface)); }
  static void Writes(const PPCContext& ctx, uint8_t*, native_fn::Ranges& out) {
    out.Add(ctx.r6.u32 & ~15u, 16);
    out.Add(ctx.r7.u32 & ~15u, 16);
  }
  static void Native(PPCContext& ctx, uint8_t* base) {
    if (!RunSurface(ctx, base)) __imp__sub_8265CC30(ctx, base);
  }
  static void Lean(PPCContext& ctx, uint8_t* base) { Native(ctx, base); }
};

struct TexelSpec {
  static constexpr const char* kName = "cloth_texel";
  static constexpr uint32_t kGuest = 0x8265C980;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_cloth_texel)); }
  static void Writes(const PPCContext& ctx, uint8_t*, native_fn::Ranges& out) {
    for (uint32_t a : {ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32, ctx.r9.u32}) out.Add(a, 4);
  }
  static void Native(PPCContext& ctx, uint8_t* base) {
    if (!RunLeaf(ctx, base)) __imp__sub_8265C980(ctx, base);
  }
  static void Lean(PPCContext& ctx, uint8_t* base) { Native(ctx, base); }
};

}  // namespace ufc3::nf_cloth
