// ufc3 (2026-12-22): native versions of two Wwise DSP kernels (thread AK::EventManager), written from the UFC listing and their
// generated C++ (DEFINE_REX_FUNC(sub_82F9EFB8) / (sub_82F73420)). Both are leaves.
//
// sub_82F9EFB8 (r3 = the block size n, r4 = data, 16-byte aligned), the Vorbis inverse MDCT, in place: n/2 coefficients in, n/2
//   floats out (what the windowing wants). Steps, as in the original:
//   1. the pre-twiddle, three scalar loops over the trigonometry table T (0x83349940, stride 16384/n floats);
//   2. log2(n) - 6 radix-2 stages (VMX), each over 1 << k sub-blocks, the table walked up to T+4096 and back to T;
//   3. the last three stages on 32-float groups (twiddles T+8208 / 8224 / 8240);
//   4. a bit-reversal swap of float pairs (nibble table T+8256);
//   5. the split / merge from both ends toward the middle (VMX, unaligned table reads up to T+4096 and back);
//   6. the post-twiddle: n <= 2048 (one vector a step), n = 4096 (table entries halved in between), n = 8192 (scalar, lerped).
//   The permute controls and float constants come from the .rdata block C (0x82168550 + 0..816), read once per call.
//   FP mode: flush-to-zero off for the scalar parts, on for the vector ones, off at exit.
//   Here the vectors are kept in guest element order (a rev32 on load / store; the generated code reverses all 16 bytes), so the
//   controls are converted once (Ctrl) and every vperm is one table lookup; the group's two in-between store / reload rounds
//   stay in registers (the eight vectors never overlap: data is aligned, else the original runs).
//   Falls back to the original unless n is a power of two in 64..8192 and data is 16-byte aligned.
//
// sub_82F73420 (r3 = input buffer, r4 = output buffer, r5 = output frames wanted, r6 = state), the mono int16 -> float linear
//   resampler (the pitch node, fixed rate):
//   input: +0 s16 samples, +14 u16 frames left; output: +0 floats, +14 u16 frames ready;
//   state: +0 s16 the last sample, +24 input offset, +28 output offset, +32 position (16.16, 0 = the last sample), +36 step.
//   Frames with position < 1.0 lerp from the last sample to the first (scalar, K 0x820D4474); then groups of four (VMX), then the
//   rest (scalar): float(s32((s1 - s0) * frac + (s0 << 16))) * K, or (b - a) * frac + a with a, b = s / 32768.
//   Returns r3 = 45 when the output is full, else 43 (and moves the output offset on).
//   FP mode: off, but on at exit when the last frame came from a group of four (the original's conditional forms); the group's
//   math has no denormal (multiples of 2^-31), so it needs no mode change here.
//   Falls back to the original when the step is 0 (it traps), the samples are at an odd address, or a position could pass 2^32
//   (the original's saturating vector add).
//
// Not reproduced (lean): the dead stack and the volatile registers.
//
// Offline check: tools/equiv/equiv_ak_dsp.cpp (its header has the result).
//
// --ufc3_nf_ak_imdct (sub_82F9EFB8), --ufc3_nf_ak_resample (sub_82F73420) = off | verifylean | lean.

#pragma once

#include <arm_neon.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>

#include "../native_fn.h"

REXCVAR_DECLARE(std::string, ufc3_nf_ak_imdct);
REXCVAR_DECLARE(std::string, ufc3_nf_ak_resample);

REX_EXTERN(__imp__sub_82F9EFB8);
REX_EXTERN(__imp__sub_82F73420);

namespace ufc3::nf_ak_dsp {

using V = float32x4_t;
using B = uint8x16_t;

constexpr uint32_t kT = 0x83349940u;      // the inverse MDCT's tables
constexpr uint32_t kC = 0x82168550u;      // its permute controls and constants
constexpr uint32_t kScale = 0x820D4474u;  // the resampler's K

inline uint16_t U16(const uint8_t* p) { uint16_t v; std::memcpy(&v, p, 2); return __builtin_bswap16(v); }
inline uint32_t U32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return __builtin_bswap32(v); }
inline void PutU16(uint8_t* p, uint16_t v) { v = __builtin_bswap16(v); std::memcpy(p, &v, 2); }
inline void PutU32(uint8_t* p, uint32_t v) { v = __builtin_bswap32(v); std::memcpy(p, &v, 4); }
inline double Lf(const uint8_t* p) { return double(__builtin_bit_cast(float, U32(p))); }                 // lfs
inline void Sf(uint8_t* p, double d) { PutU32(p, __builtin_bit_cast(uint32_t, float(d))); }              // stfs
inline double Ms(double a, double b) { return double(float(a * b)); }
inline double As(double a, double b) { return double(float(a + b)); }
inline double Ss(double a, double b) { return double(float(a - b)); }
inline double Fma(double a, double b, double c) { return double(float(std::fma(a, b, c))); }
inline double Fms(double a, double b, double c) { return double(float(std::fma(a, b, -c))); }

// A guest vector in guest element order (lane 0 = the word at the lowest address). Unaligned loads = the original's lvlx | lvrx.
inline V Ld(const uint8_t* p) { return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(p))); }
inline void St(uint8_t* p, V v) { vst1q_u8(p, vrev32q_u8(vreinterpretq_u8_f32(v))); }
inline V Madd(V a, V b, V c) { return vaddq_f32(vmulq_f32(a, b), c); }  // vmaddfp, not fused (as the generated code)
// A vperm control for that layout: guest byte k is host byte k ^ 3, both in the result and in the sources.
inline B Ctrl(const uint8_t* p, uint8_t mask) {
  return veorq_u8(vandq_u8(vrev32q_u8(vld1q_u8(p)), vdupq_n_u8(mask)), vdupq_n_u8(3));
}
inline V P1(V a, B c) { return vreinterpretq_f32_u8(vqtbl1q_u8(vreinterpretq_u8_f32(a), c)); }  // vperm a, a
inline V P2(V a, V b, B c) {                                                                    // vperm a, b
  return vreinterpretq_f32_u8(vqtbl2q_u8(uint8x16x2_t{{vreinterpretq_u8_f32(a), vreinterpretq_u8_f32(b)}}, c));
}

// Step 1 (scalar, flush off).
[[gnu::noinline]] inline void ImdctPre(uint8_t* d, const uint8_t* t, int32_t n) {
  const int32_t half = n >> 1, quarter = n >> 2;
  const ptrdiff_t step = 4 * (16384 / n);
  uint8_t* const mid = d + 4 * quarter;
  const uint8_t* a = t;
  uint8_t* p = d + 4 * (half - 3);
  const auto rotate = [&](double c, double s) {
    const double x = Lf(p), y = Lf(p + 8);
    Sf(p, Fma(s, y, Ms(c, x)));
    Sf(p + 8, Fms(c, y, Ms(s, x)));
    p -= 16;
  };
  do { rotate(Lf(a), Lf(a + 4)); a += step; } while (p >= mid);
  do { rotate(Lf(a + 4), Lf(a)); a -= step; } while (p >= d);
  a = t;
  p = d + 4 * (half - 4);
  uint8_t* q = d;  // the original's r9 + 8
  double c = Lf(a), s = Lf(a + 4);
  do {
    a += step;
    const double x0 = Lf(q), x1 = Lf(q + 8), y0 = Lf(p), y1 = Lf(p + 8);
    Sf(p, Fms(s, x1, Ms(c, x0)));
    Sf(p + 8, Fma(c, x1, Ms(s, x0)));
    c = Lf(a), s = Lf(a + 4);
    Sf(q, Fms(c, y1, Ms(s, y0)));
    Sf(q + 8, Fma(s, y1, Ms(c, y0)));
    p -= 16;
    q += 16;
  } while (p >= mid);
}

// Step 2 (vector, flush on): one stage, blocks sub-blocks of len floats, the table step in bytes.
[[gnu::noinline]] inline void ImdctStage(uint8_t* d, const uint8_t* t, const uint8_t* k, int32_t blocks, int32_t len, ptrdiff_t step) {
  const V c0 = Ld(k), c16 = Ld(k + 16);
  const B a336 = Ctrl(k + 336, 31), a352 = Ctrl(k + 352, 31), a368 = Ctrl(k + 368, 31), a384 = Ctrl(k + 384, 31),
          b448 = Ctrl(k + 448, 31), b464 = Ctrl(k + 464, 31);
  const B s320 = Ctrl(k + 320, 15), s400 = Ctrl(k + 400, 15), s416 = Ctrl(k + 416, 15), s432 = Ctrl(k + 432, 15);
  for (; blocks > 0; --blocks, d += 4 * ptrdiff_t(len)) {
    uint8_t* hi = d + 4 * (len - 4);
    uint8_t* lo = d + 4 * ((len >> 1) - 4);
    const uint8_t* a = t;
    do {
      const V x = Ld(hi), y = Ld(lo), w = Ld(a);
      const V df = vsubq_f32(P2(x, y, a336), P2(x, y, a352));
      St(hi, vaddq_f32(P2(x, y, a368), P2(x, y, a384)));
      St(lo, Madd(vmulq_f32(P1(df, s320), P1(w, s416)), c0, vmulq_f32(P1(df, s432), P1(w, s400))));
      hi -= 16, lo -= 16;
      a += step;
    } while (a < t + 4096);
    do {
      const V x = Ld(hi), y = Ld(lo), w = Ld(a);
      const V df = vsubq_f32(P2(x, y, b448), P2(x, y, b464));
      St(hi, vaddq_f32(P2(x, y, a368), P2(x, y, a384)));
      St(lo, Madd(vmulq_f32(P1(df, s432), P1(w, s416)), c16, vmulq_f32(P1(df, s320), P1(w, s400))));
      hi -= 16, lo -= 16;
      a -= step;
    } while (a > t);
  }
}

// Step 3 (vector, flush on): the last three stages on groups of eight vectors.
[[gnu::noinline]] inline void ImdctLast3(uint8_t* p, const uint8_t* t, const uint8_t* k, uint32_t groups) {
  const V c16 = Ld(k + 16), c32 = Ld(k + 32), c48 = Ld(k + 48);
  const V t16 = Ld(t + 8208), t32 = Ld(t + 8224), t48 = Ld(t + 8240);
  const B d112 = Ctrl(k + 112, 31), d128 = Ctrl(k + 128, 31), d144 = Ctrl(k + 144, 31), d176 = Ctrl(k + 176, 31),
          d192 = Ctrl(k + 192, 31), d208 = Ctrl(k + 208, 31), d240 = Ctrl(k + 240, 31), d256 = Ctrl(k + 256, 31),
          d272 = Ctrl(k + 272, 31), d288 = Ctrl(k + 288, 31), d304 = Ctrl(k + 304, 31);
  const B s144 = Ctrl(k + 144, 15), s160 = Ctrl(k + 160, 15), s224 = Ctrl(k + 224, 15), s320 = Ctrl(k + 320, 15),
          s480 = Ctrl(k + 480, 15), s496 = Ctrl(k + 496, 15), s512 = Ctrl(k + 512, 15), s528 = Ctrl(k + 528, 15),
          s544 = Ctrl(k + 544, 15), s560 = Ctrl(k + 560, 15), s816 = Ctrl(k + 816, 15);
  const auto diff = [](V a, V b, B x, B y) { return vsubq_f32(P2(a, b, x), P2(a, b, y)); };
  const auto sum = [&](V a, V b) { return vaddq_f32(P2(a, b, d256), P2(a, b, d272)); };
  // Stage 2 on a pair of an even and an odd vector, stage 3 on the pair it leaves.
  const auto even = [&](V a, V b) {
    const V d = diff(a, b, d176, d240);
    return vmulq_f32(Madd(P1(d, s528), c32, P1(d, s512)), t16);
  };
  const auto odd = [&](V a, V b) { return P1(diff(a, b, d192, d208), s224); };
  const auto finish = [&](uint8_t* o, V x, V y) {
    const V a = P2(x, y, d128), b = P2(x, y, d112);
    const V d = vsubq_f32(a, b), s = vaddq_f32(a, b);
    St(o, Madd(P1(d, s816), c48, P1(d, s144)));
    St(o + 16, Madd(P1(s, s160), c16, P2(s, d, d144)));
  };
  do {
    const V x0 = Ld(p), x1 = Ld(p + 16), x2 = Ld(p + 32), x3 = Ld(p + 48), x4 = Ld(p + 64), x5 = Ld(p + 80), x6 = Ld(p + 96),
            x7 = Ld(p + 112);
    const V e0 = diff(x0, x4, d176, d240), e1 = diff(x1, x5, d176, d240), e2 = diff(x2, x6, d176, d240),
            e3 = diff(x3, x7, d288, d304);
    const V y4 = sum(x0, x4), y5 = sum(x1, x5), y6 = sum(x2, x6), y7 = sum(x3, x7);
    const V y0 = Madd(vmulq_f32(P1(e0, s560), t48), c32, vmulq_f32(P1(e0, s544), t32));
    const V y1 = vmulq_f32(Madd(P1(e1, s496), c32, P1(e1, s480)), t16);
    const V y2 = Madd(vmulq_f32(P1(e2, s560), t32), c32, vmulq_f32(P1(e2, s544), t48));
    const V y3 = P1(e3, s320);
    finish(p, even(y0, y2), odd(y1, y3));
    finish(p + 32, sum(y0, y2), sum(y1, y3));
    finish(p + 64, even(y4, y6), odd(y5, y7));
    finish(p + 96, sum(y4, y6), sum(y5, y7));
    p += 128;
  } while (--groups != 0);
}

// Step 4: the bit-reversal swap (moves only).
inline void ImdctSwap(uint8_t* d, const uint8_t* t, int32_t n, int32_t shift) {
  const uint8_t* const rev = t + 8256;
  uint8_t* p = d + 4 * (n >> 1);
  uint32_t i = 0;
  do {
    p -= 8;
    const uint32_t r = (uint32_t(rev[i & 15]) << 8) | (uint32_t(rev[(i >> 4) & 15]) << 4) | rev[i >> 8];
    ++i;
    uint8_t* const q = d + 4 * ptrdiff_t(r >> shift);
    if (p > q) {
      uint32_t a, b;
      std::memcpy(&a, q, 4), std::memcpy(&b, p, 4);
      std::memcpy(q, &b, 4), std::memcpy(p, &a, 4);
      std::memcpy(&a, q + 4, 4), std::memcpy(&b, p + 4, 4);
      std::memcpy(q + 4, &b, 4), std::memcpy(p + 4, &a, 4);
    }
  } while (p > d);
}

// Step 5 (vector, flush on).
[[gnu::noinline]] inline void ImdctSplit(uint8_t* d, const uint8_t* t, const uint8_t* k, int32_t n) {
  const V c64 = Ld(k + 64), c80 = Ld(k + 80), c96 = Ld(k + 96);
  const B d576 = Ctrl(k + 576, 31), d592 = Ctrl(k + 592, 31), d688 = Ctrl(k + 688, 31), d704 = Ctrl(k + 704, 31),
          d720 = Ctrl(k + 720, 31), d736 = Ctrl(k + 736, 31), d752 = Ctrl(k + 752, 31), d768 = Ctrl(k + 768, 31),
          d784 = Ctrl(k + 784, 31), d800 = Ctrl(k + 800, 31);
  const B s640 = Ctrl(k + 640, 15), s672 = Ctrl(k + 672, 15);
  const ptrdiff_t step = 4 * (16384 / n);
  uint8_t* lo = d;
  uint8_t* hi = d + 4 * (n >> 1);
  // f / g: which control picks the first / second factor (they trade places on the way back).
  const auto pass = [&](V w0, V w1, B f, B g) {
    hi -= 16;
    const V x = Ld(lo), y = Ld(hi);
    const V a = Madd(P2(x, y, d704), c64, P2(x, y, d688)), b = Madd(P2(x, y, d736), c80, P2(x, y, d720));
    const V c = Madd(P2(x, y, d768), c64, P2(x, y, d752)), e = Madd(P2(x, y, d800), c80, P2(x, y, d784));
    const V u = Madd(P1(y, s640), c64, P1(x, s672)), v = Madd(P1(y, s672), c64, P1(x, s640));
    const V r = Madd(vmulq_f32(b, P2(w0, w1, g)), c64, vmulq_f32(a, P2(w0, w1, f)));
    const V s = Madd(vmulq_f32(e, P2(w1, w0, g)), c64, vmulq_f32(c, P2(w1, w0, f)));
    St(lo, vmulq_f32(vaddq_f32(v, r), c96));
    St(hi, vmulq_f32(Madd(s, c80, vmulq_f32(u, c64)), c96));
    lo += 16;
  };
  const uint8_t* a = n == 8192 ? t + 4104 : t + 4 * (8192 / n);
  const uint8_t* const end = a + 4096;
  do {
    const V w0 = Ld(a), w1 = Ld(a + step);
    a += 2 * step;
    pass(w0, w1, d592, d576);
  } while (a < end);
  do {
    const V w0 = Ld(a - step);
    a -= 2 * step;
    pass(w0, Ld(a), d576, d592);
  } while (lo < hi);
}

// Step 6 for n <= 2048 and n = 4096 (vector, flush on).
[[gnu::noinline]] inline void ImdctPost(uint8_t* d, const uint8_t* t, const uint8_t* k, int32_t n) {
  const V c64 = Ld(k + 64);
  const B d576 = Ctrl(k + 576, 31), d592 = Ctrl(k + 592, 31), s640 = Ctrl(k + 640, 15);
  uint8_t* const end = d + 4 * (n >> 1);
  if (n <= 2048) {
    const int32_t m = 4096 / n;
    const ptrdiff_t step = 4 * m;
    const uint8_t* a = m < 4 ? t + 4104 : t + 4 * (m >> 1);
    do {
      const V w0 = Ld(a), w1 = Ld(a + step), x = Ld(d);
      a += 2 * step;
      St(d, vsubq_f32(vmulq_f32(vmulq_f32(x, c64), P2(w0, w1, d576)), vmulq_f32(P1(x, s640), P2(w0, w1, d592))));
      d += 16;
    } while (d < end);
    return;
  }
  const V c96 = Ld(k + 96);
  const B d608 = Ctrl(k + 608, 31), d624 = Ctrl(k + 624, 31), d656 = Ctrl(k + 656, 31);
  const uint8_t *a = t, *b = t + 4104;
  do {
    const V w0 = Ld(a), h = Ld(b), w1 = Ld(a + 16);
    a += 16, b += 16;
    const V m = vmulq_f32(vaddq_f32(w0, h), c96), o = vmulq_f32(vaddq_f32(h, P2(w0, w1, d656)), c96);
    const V x = vmulq_f32(Ld(d), c64);
    St(d, Madd(x, P2(m, o, d576), vmulq_f32(vmulq_f32(P1(x, s640), P2(m, o, d592)), c64)));
    const V y = vmulq_f32(Ld(d + 16), c64);
    St(d + 16, Madd(y, P2(m, o, d608), vmulq_f32(vmulq_f32(P1(y, s640), P2(m, o, d624)), c64)));
    d += 32;
  } while (d < end);
}

// Step 6 for n = 8192 (scalar, flush off): the table lerped between its two halves. The original has a bug here, kept: of each
// eight floats the last is not written, the seventh and sixth get the values meant for the eighth and seventh, and the one meant
// for the sixth is not computed.
[[gnu::noinline]] inline void ImdctPost8192(uint8_t* d, const uint8_t* t, double q) {
  uint8_t* const end = d + 4 * 4096;
  const uint8_t *a = t + 4104, *b = t + 8;
  double c0 = Lf(t), s0 = Lf(t + 4);
  do {
    const double c1 = Lf(a), s1 = Lf(a + 4);
    a += 8;
    const double dc = Ms(Ss(c1, c0), q), ds = Ms(Ss(s1, s0), q);
    const double ca = As(dc, c0), sa = As(ds, s0), cb = Ss(c1, dc), sb = Ss(s1, ds);
    const double x0 = Lf(d), x1 = -Lf(d + 4), x2 = Lf(d + 8), x3 = -Lf(d + 12), x4 = Lf(d + 16), x5 = -Lf(d + 20),
                 x6 = Lf(d + 24), x7 = -Lf(d + 28);
    Sf(d, Fma(x1, sa, Ms(x0, ca)));
    Sf(d + 4, Fms(x1, ca, Ms(x0, sa)));
    Sf(d + 8, Fma(x3, sb, Ms(x2, cb)));
    Sf(d + 12, Fms(x3, cb, Ms(x2, sb)));
    c0 = Lf(b), s0 = Lf(b + 4);
    b += 8;
    const double ec = Ms(Ss(c0, c1), q), es = Ms(Ss(s0, s1), q);
    const double cc = Ss(c0, ec), sc = Ss(s0, es), cd = As(ec, c1), sd = As(es, s1);
    Sf(d + 20, Fma(x7, sc, Ms(x6, cc)));
    Sf(d + 24, Fms(x7, cc, Ms(x6, sc)));
    Sf(d + 16, Fma(x5, sd, Ms(x4, cd)));
    d += 32;
  } while (d < end);
}

inline bool ImdctOk(const PPCContext& ctx) {
  const uint32_t n = ctx.r3.u32;
  return n >= 64 && n <= 8192 && (n & (n - 1)) == 0 && (ctx.r4.u32 & 15) == 0;
}

inline void Imdct(PPCContext& ctx, uint8_t* base) {
  if (!ImdctOk(ctx)) [[unlikely]] {
    __imp__sub_82F9EFB8(ctx, base);
    return;
  }
  const int32_t n = ctx.r3.s32, shift = __builtin_clz(uint32_t(n)) - 18;  // 13 - log2(n)
  uint8_t* const d = native_fn::Host(base, ctx.r4.u32);
  const uint8_t* const t = native_fn::Host(base, kT);
  const uint8_t* const k = native_fn::Host(base, kC);
  ctx.fpscr.disableFlushMode();
  ImdctPre(d, t, n);
  ctx.fpscr.enableFlushMode();
  for (int32_t i = 0; i < 7 - shift; ++i) ImdctStage(d, t, k, 1 << i, (n >> 1) >> i, ptrdiff_t(16) << (i + shift));
  ImdctLast3(d, t, k, uint32_t(n) >> 6);
  ImdctSwap(d, t, n, shift);
  ImdctSplit(d, t, k, n);
  if (n <= 4096) ImdctPost(d, t, k, n);
  ctx.fpscr.disableFlushModeUnconditional();
  if (n > 4096) ImdctPost8192(d, t, Lf(native_fn::Host(base, 0x82001840u)));
}

// The resampler's frame counts, worked out before anything is written.
struct Plan {
  uint32_t pos, step, want, first, rest, frames;
  bool ok;
};
inline Plan MakePlan(const PPCContext& ctx, uint8_t* base) {
  Plan p{};
  const uint8_t* const st = native_fn::Host(base, ctx.r6.u32);
  const uint8_t* const in = native_fn::Host(base, ctx.r3.u32);
  p.pos = U32(st + 32), p.step = U32(st + 36);
  if (p.step == 0 || (U32(in) & 1)) return p;
  p.want = ctx.r5.u32 - U32(st + 28);
  p.frames = U16(in + 14);
  p.first = std::min(p.want, (p.step - p.pos + 65535u) / p.step);
  const uint64_t pos1 = p.pos + uint64_t(p.first) * p.step;
  if (pos1 >> 32) return p;
  p.rest = std::min(p.want - p.first, ((p.frames << 16) - uint32_t(pos1) + p.step - 1) / p.step);
  p.ok = ((pos1 + (uint64_t(p.rest) + 4) * p.step) >> 32) == 0;
  return p;
}

// Everything but the FP mode (flush off here; not inlined, so no float op leaves the mode's window).
[[gnu::noinline]] inline void ResampleRun(PPCContext& ctx, uint8_t* base, const Plan& pl) {
  uint8_t* const st = native_fn::Host(base, ctx.r6.u32);
  uint8_t* const in = native_fn::Host(base, ctx.r3.u32);
  uint8_t* const ob = native_fn::Host(base, ctx.r4.u32);
  // src[2 i] = sample i - 1 (position 0 is the last sample of the previous buffer).
  const uint8_t* const src = native_fn::Host(base, U32(in) + 2 * U32(st + 24) - 2);
  uint8_t* out = native_fn::Host(base, U32(ob) + 4 * U32(st + 28));
  const float k = __builtin_bit_cast(float, U32(native_fn::Host(base, kScale)));
  const uint32_t step = pl.step;
  uint32_t pos = pl.pos;
  const auto put = [&](uint32_t s0, uint32_t s1) {  // both sign-extended
    const int32_t v = int32_t((s1 - s0) * (pos & 0xFFFF) + (s0 << 16));
    PutU32(out, __builtin_bit_cast(uint32_t, float(v) * k));
    out += 4;
    pos += step;
  };
  const auto s16 = [](const uint8_t* p) { return uint32_t(int32_t(int16_t(U16(p)))); };
  if (pl.first) {
    const uint32_t s0 = s16(st), s1 = s16(src + 2);
    for (uint32_t i = pl.first; i; --i) put(s0, s1);
  }
  const uint32_t groups = pl.rest >> 2, tail = pl.rest & 3;
  if (groups) {
    const uint32x4_t lanes = {0, 1, 2, 3};
    uint32x4_t vp = vmlaq_n_u32(vdupq_n_u32(pos), lanes, step);
    const uint32x4_t vs = vdupq_n_u32(4 * step), low = vdupq_n_u32(0xFFFF);
    const auto pair = [&](uint32_t p) {
      uint32_t v;
      std::memcpy(&v, src + 2 * size_t(p >> 16), 4);
      return v;
    };
    for (uint32_t i = groups; i; --i) {
      const uint32_t p1 = pos + step, p2 = p1 + step, p3 = p2 + step;
      const uint64_t a = pair(pos) | uint64_t(pair(p1)) << 32, b = pair(p2) | uint64_t(pair(p3)) << 32;
      const int32x4_t s = vreinterpretq_s32_u8(vrev16q_u8(vreinterpretq_u8_u64(vcombine_u64(vcreate_u64(a), vcreate_u64(b)))));
      const V x = vcvtq_n_f32_s32(vshrq_n_s32(vshlq_n_s32(s, 16), 16), 15), y = vcvtq_n_f32_s32(vshrq_n_s32(s, 16), 15);
      St(out, Madd(vsubq_f32(y, x), vcvtq_n_f32_u32(vandq_u32(vp, low), 16), x));
      out += 16;
      vp = vaddq_u32(vp, vs);
      pos = p3 + step;
    }
  }
  for (uint32_t i = tail; i; --i) {
    const uint8_t* const p = src + 2 * size_t(pos >> 16);
    put(s16(p), s16(p + 2));
  }
  // The state and the buffers' counts (fields re-read where the original does).
  const uint32_t used = std::min(pos >> 16, pl.frames);
  if (used) PutU16(st, U16(src + 2 * size_t(used)));
  PutU32(st + 32, pos - (used << 16));
  PutU16(in + 14, uint16_t(U16(in + 14) - used));
  const uint32_t made = pl.first + pl.rest;
  PutU16(ob + 14, uint16_t(U32(st + 28) + made));
  PutU32(st + 24, used == pl.frames ? 0 : U32(st + 24) + used);
  if (made == pl.want) {
    ctx.r3.s64 = 45;
  } else {
    PutU32(st + 28, U32(st + 28) + made);
    ctx.r3.s64 = 43;
  }
}

inline void Resample(PPCContext& ctx, uint8_t* base) {
  const Plan pl = MakePlan(ctx, base);
  if (!pl.ok) [[unlikely]] {
    __imp__sub_82F73420(ctx, base);
    return;
  }
  ctx.fpscr.disableFlushMode();
  ResampleRun(ctx, base, pl);
  if (pl.rest >= 4 && (pl.rest & 3) == 0) ctx.fpscr.enableFlushMode();
}

struct ImdctSpec {
  static constexpr const char* kName = "ak_imdct";
  static constexpr uint32_t kGuest = 0x82F9EFB8;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_ak_imdct)); }
  static bool VerifyEligible(const PPCContext& ctx, uint8_t*) { return ImdctOk(ctx); }
  static void Writes(const PPCContext& ctx, uint8_t*, native_fn::Ranges& out) {
    if (ImdctOk(ctx)) out.Add(ctx.r4.u32, 2 * ctx.r3.u32);
  }
  static void Native(PPCContext& ctx, uint8_t* base) { Imdct(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { Imdct(ctx, base); }
};

struct ResampleSpec {
  static constexpr const char* kName = "ak_resample";
  static constexpr uint32_t kGuest = 0x82F73420;
  static constexpr uint32_t kRegs = native_fn::kR3;
  static constexpr uint32_t kLeanRegs = native_fn::kR3;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_ak_resample)); }
  static bool VerifyEligible(const PPCContext& ctx, uint8_t* base) { return MakePlan(ctx, base).ok; }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    const Plan p = MakePlan(ctx, base);
    if (!p.ok) return;
    const uint8_t* const st = native_fn::Host(base, ctx.r6.u32);
    out.Add(U32(native_fn::Host(base, ctx.r4.u32)) + 4 * U32(st + 28), 4 * (p.first + p.rest));
    out.Add(ctx.r4.u32 + 14, 2);
    out.Add(ctx.r3.u32 + 14, 2);
    out.Add(ctx.r6.u32, 2);
    out.Add(ctx.r6.u32 + 24, 12);
  }
  static void Native(PPCContext& ctx, uint8_t* base) { Resample(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { Resample(ctx, base); }
};

}  // namespace ufc3::nf_ak_dsp
