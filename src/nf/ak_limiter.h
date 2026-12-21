// ufc3 (2026-12-21): a native version of sub_82FA6AE0, a Wwise 5.1 look-ahead peak limiter (1.09% of the fight's samples, thread
// AK::EventManager; a leaf, scalar FP only). Written from the UFC listing and its generated C++ (DEFINE_REX_FUNC(sub_82FA6AE0)).
//
// Arguments: r3 = the limiter's state (S), r4..r9 = the six input channels (floats), r10 and the caller's stack words at
// r1+84 / 92 / 100 / 108 / 116 = the six output channels, r1+124 = the sample count n.
//   FP mode: flush-to-zero off at entry (the prologue's __savefpr_27), nothing turns it back on.
//   Entry: the integer parts (fctiwz) of S+5144 (hold counter), S+5112 (delay position p), S+64 (window start w), S+68 (window
//   length M), S+24 (delay length L), S+72 (window position q), S+28 (delay base), S+32 (peak buffer base), S+44 (hold reload);
//   the 13 meters S+76, 80, 92, 96, ... 172 are reset to the constant K6 (0x82139DDC).
//   Per sample: each input * K7 (0x8334C79C), clamped to [K13, K0] (fsel), into S+5088..5108; three delay rows of stride L+1
//   in two banks (S and S+5088) swap the new sample for the delayed one (S+5116..5136); the largest |x| of the new samples goes
//   to the peak buffer, a largest-|x| scan over the L-entry peak buffer (here on the float bits, vectorized, see WindowAbsMax;
//   the original's step-by-step chain when a NaN is involved), a hold counter (reloaded from
//   S+44's integer when the peak rises over the held one) and attack / release one-pole smoothing (S+36..60, S+5148..5156),
//   an M-entry moving average (two accumulators, fmadds), a cubic (fmsubs) mapped through a gain table at S+5164 (lerp), and
//   each delayed sample * gain * the channel gain (S+84 + 16 ch) to the outputs, with input / output peak meters.
//   p and q advance and wrap (the original's subfc / subfe mask), written back as floats (S+5112, S+72) with the hold counter
//   (S+5144).
// The constants (K0 0x8217AB68, K4 0x8217A29C, K5 0x82001308, K6, K7, K13 0x82000E6C) are read from guest memory on each call.
// Every guest load and store is done in the original's order (in-place buffers and odd delay indices behave the same); the
// arithmetic keeps its operand order; fsel on an fsubs of two floats tests the double difference (same sign, see SelSub).
// Not reproduced (lean): the frame's spill and register-save bytes (dead stack) and the
// volatile registers it leaves (the caller returns right after the call; r3 is unchanged by both).
//
// Offline check (tools/equiv/equiv_ak_limiter.cpp, a plain binary on the phone, the generated original side by side, 2026-12-21):
// 2 x 25,000 random states and buffers (specials, in-place and crossed outputs, wrapping and out-of-range positions) + 25,000
// without specials: 0 mismatching non-NaN words, FP mode equal, every changed byte inside Writes(); NaN-vs-NaN payload
// differences remain (accepted). Time on the phone: x1.5 with specials, x1.8 without (the peak-buffer scan; L up to 600).
//
// --ufc3_nf_ak_limiter = off | verifylean | lean (default verifylean until a full run shows 0 mismatching calls).

#pragma once

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <simde/x86/sse2.h>

#include "../native_fn.h"

REXCVAR_DECLARE(std::string, ufc3_nf_ak_limiter);

namespace ufc3::nf_ak_limiter {

constexpr uint32_t kK0 = 0x8217AB68u, kK4 = 0x8217A29Cu, kK5 = 0x82001308u, kK6 = 0x82139DDCu, kK7 = 0x8334C79Cu,
                   kK13 = 0x82000E6Cu;

inline double L(uint8_t* base, uint32_t a) {  // lfs
  uint32_t u;
  std::memcpy(&u, native_fn::Host(base, a), 4);
  u = __builtin_bswap32(u);
  float f;
  std::memcpy(&f, &u, 4);
  double d = double(f);
  asm volatile("" : "+w"(d));  // keep the widening (an lfs / stfs round trip quiets a signaling NaN in the original)
  return d;
}
inline void S(uint8_t* base, uint32_t a, double d) {  // stfs
  const float f = float(d);
  uint32_t u;
  std::memcpy(&u, &f, 4);
  u = __builtin_bswap32(u);
  std::memcpy(native_fn::Host(base, a), &u, 4);
}
inline uint32_t U32(uint8_t* base, uint32_t a) {
  uint32_t v;
  std::memcpy(&v, native_fn::Host(base, a), 4);
  return __builtin_bswap32(v);
}
inline double Ms(double a, double b) { return double(float(a * b)); }
inline double Ss(double a, double b) { return double(float(a - b)); }
inline double As(double a, double b) { return double(float(a + b)); }
inline double Fma(double a, double b, double c) { return double(float(std::fma(a, b, c))); }
inline double Fms(double a, double b, double c) { return double(float(std::fma(a, b, -c))); }
inline double Sel(double c, double a, double b) { return c >= 0.0 ? a : b; }
// fsel on an fsubs of two float values: the double difference has the same sign, zero and NaN cases as its float rounding
// (two floats differ by a multiple of 2^-149, so a nonzero difference never rounds to 0; overflow keeps the sign).
inline double SelSub(double a, double b, double x, double y) { return (a - b) >= 0.0 ? x : y; }
inline double Abs(double d) {
  uint64_t u;
  std::memcpy(&u, &d, 8);
  u &= ~0x8000000000000000ull;
  std::memcpy(&d, &u, 8);
  return d;
}
// fctiwz as the generated code does it; the low word (what the original reloads with lwz).
inline uint32_t Ctiwz(double d) {
  const int64_t v = std::isnan(d) ? int64_t(0x80000000U)
                    : (d >= double(INT_MAX)) ? INT_MAX
                                             : simde_mm_cvttsd_si32(simde_mm_load_sd(&d));
  return uint32_t(uint64_t(v));
}
// The original's wrap of a circular position: x + 1 if (x + 1) < len (the subfc / subfe mask), else 0.
inline uint32_t Wrap(uint32_t x, uint32_t len) {
  const uint32_t n = x + 1;
  const uint32_t ca = n >= len ? 1u : 0u;
  const uint32_t m = ~(n >> 31) + (len >> 31) + ca;
  return m & n;
}
// x clamped to [k13, k0] the original's way (fsubs / fsel).
inline double Clamp(double m, double k0, double k13) {
  const double t = SelSub(m, k0, k0, m);
  return SelSub(t, k13, t, k13);
}

// What the original's largest-|x| scan over the peak buffer leaves for the rest to use: |m| (only the absolute value is read
// afterwards). m starts at k; each step keeps m unless float(|m| - |e|) < 0 (or NaN), then takes e. Without a NaN that is the
// largest |x| of k and the n words (ties and infinities give the same |m|), found here on the float bits (for non-NaN floats
// the order of the 31 low bits is the order of the magnitudes), which the compiler vectorizes. With a NaN anywhere (k or a
// word): the original's chain, step by step.
inline double WindowAbsMax(uint8_t* base, uint32_t a, int32_t n, double k) {
  if (n <= 0) return Abs(k);
  const float kf = float(k);
  uint32_t kb;
  std::memcpy(&kb, &kf, 4);
  kb &= 0x7FFFFFFFu;
  if (kb <= 0x7F800000u) {
    const uint8_t* src = native_fn::Host(base, a);
    uint32_t mx = 0;
    for (int32_t i = 0; i < n; ++i) {
      uint32_t w;
      std::memcpy(&w, src + 4 * size_t(i), 4);
      mx = std::max(mx, __builtin_bswap32(w) & 0x7FFFFFFFu);
    }
    if (mx <= 0x7F800000u) {
      const uint32_t r = std::max(kb, mx);
      float f;
      std::memcpy(&f, &r, 4);
      return double(f);
    }
  }
  double m = k;
  uint32_t r6 = a;
  int32_t i = 0;
  if (n >= 4) {
    do {
      const double e0 = L(base, r6), e1 = L(base, r6 + 4), e2 = L(base, r6 + 8), e3 = L(base, r6 + 12);
      i += 4;
      r6 += 16;
      const double t0 = SelSub(Abs(m), Abs(e0), m, e0);
      const double t1 = SelSub(Abs(t0), Abs(e1), t0, e1);
      const double t2 = SelSub(Abs(t1), Abs(e2), t1, e2);
      m = SelSub(Abs(t2), Abs(e3), t2, e3);
    } while (i < n - 3);
  }
  if (i < n) {
    uint32_t ctr = uint32_t(n - i);
    do {
      const double e = L(base, r6);
      r6 += 4;
      m = SelSub(Abs(m), Abs(e), m, e);
    } while (--ctr != 0);
  }
  return Abs(m);
}

inline void Run(PPCContext& ctx, uint8_t* base) {
  ctx.fpscr.disableFlushMode();  // __savefpr_27
  const uint32_t s = ctx.r3.u32, sp = ctx.r1.u32;
  const uint32_t b = s + 5088;  // r31
  uint32_t hold = Ctiwz(L(base, s + 5144));
  uint32_t p = Ctiwz(L(base, s + 5112));
  const uint32_t n0 = U32(base, sp + 124);
  const uint32_t w = Ctiwz(L(base, s + 64));
  const uint32_t len_m = Ctiwz(L(base, s + 68));
  const uint32_t len_l = Ctiwz(L(base, s + 24));
  uint32_t q = Ctiwz(L(base, s + 72));
  const uint32_t dbase = Ctiwz(L(base, s + 28));
  const uint32_t pbase = Ctiwz(L(base, s + 32));
  const uint32_t reload = Ctiwz(L(base, s + 44));
  const double k6 = L(base, kK6);
  for (uint32_t o : {76u, 80u, 112u, 96u, 128u, 144u, 160u, 92u, 124u, 108u, 140u, 156u, 172u}) S(base, s + o, k6);
  if (n0 != 0) {
    uint32_t n = n0;
    uint32_t out0 = ctx.r10.u32 - 4;
    uint32_t o100 = U32(base, sp + 100);
    const uint32_t d84 = U32(base, sp + 84) - o100, d92 = U32(base, sp + 92) - o100;
    uint32_t o116 = U32(base, sp + 116);
    const uint32_t d108 = U32(base, sp + 108) - o116;
    uint32_t in0 = ctx.r4.u32, in3 = ctx.r7.u32, in5 = ctx.r9.u32;
    const uint32_t d1 = ctx.r5.u32 - in3, d2 = ctx.r6.u32 - in3, d4 = ctx.r8.u32 - in5;
    const double k4 = L(base, kK4), k5 = L(base, kK5), k13 = L(base, kK13), k0 = L(base, kK0), k7 = L(base, kK7);
    do {
      // The six inputs, scaled and clamped, into S+5088..5108.
      const double a0 = L(base, in0), a1 = L(base, d1 + in3);
      in0 += 4;
      S(base, b, Clamp(Ms(a0, k7), k0, k13));
      S(base, b + 4, Clamp(Ms(a1, k7), k0, k13));
      const double a3 = L(base, in3), a2 = L(base, d2 + in3);
      in3 += 4;
      S(base, b + 8, Clamp(Ms(a2, k7), k0, k13));
      S(base, b + 12, Clamp(Ms(a3, k7), k0, k13));
      const double a5 = L(base, in5), a4 = L(base, d4 + in5);
      in5 += 4;
      S(base, b + 16, Clamp(Ms(a4, k7), k0, k13));
      S(base, b + 20, Clamp(Ms(k7, a5), k0, k13));
      // The delay rows: swap the new samples for the delayed ones (into S+5116..5136).
      const uint32_t p0 = p;
      p = Wrap(p0, len_l);
      const uint32_t l = Ctiwz(L(base, s + 24));
      const uint32_t r0 = (dbase + p0) << 2;
      double x = L(base, s + r0);
      S(base, s + r0, L(base, b));
      double y = L(base, b + r0);
      S(base, b + r0, L(base, b + 4));
      S(base, b + 28, x);
      S(base, b + 32, y);
      const uint32_t i1 = l + dbase + p0 + 1;
      const uint32_t r1 = i1 << 2, r2 = (l + i1 + 1) << 2;
      x = L(base, s + r1);
      S(base, s + r1, L(base, b + 8));
      y = L(base, b + r1);
      S(base, b + r1, L(base, b + 12));
      S(base, b + 36, x);
      S(base, b + 40, y);
      x = L(base, s + r2);
      S(base, s + r2, L(base, b + 16));
      y = L(base, b + r2);
      S(base, b + r2, L(base, b + 20));
      S(base, b + 44, x);
      S(base, b + 48, y);
      // The largest |x| of the new (into the peak buffer) and of the delayed samples (into S+5140).
      {
        double f12 = L(base, b);
        double f11 = L(base, b + 4);
        const double f3 = L(base, b + 28), f2 = L(base, b + 32), f1 = L(base, b + 36);
        f11 = SelSub(Abs(f11), Abs(f12), f11, f12);
        f12 = L(base, b + 8);
        const double f8 = SelSub(Abs(f11), Abs(f12), f11, f12);
        f12 = L(base, b + 12);
        const double f9 = SelSub(Abs(f2), Abs(f3), f2, f3);
        f11 = SelSub(Abs(f8), Abs(f12), f8, f12);
        f12 = L(base, b + 16);
        const double g1 = SelSub(Abs(f9), Abs(f1), f9, f1);
        f11 = SelSub(Abs(f11), Abs(f12), f11, f12);
        f12 = L(base, b + 20);
        const double peak_new = SelSub(Abs(f11), Abs(f12), f11, f12);
        f12 = L(base, b + 40);
        const double g2 = SelSub(Abs(g1), Abs(f12), g1, f12);
        f12 = L(base, b + 44);
        const double g3 = SelSub(Abs(g2), Abs(f12), g2, f12);
        f12 = L(base, b + 48);
        S(base, b + 52, SelSub(Abs(g3), Abs(f12), g3, f12));
        S(base, b + ((pbase + p0) << 2), peak_new);
      }
      // The largest |x| over the peak buffer (L entries).
      const double am = WindowAbsMax(base, b + (pbase << 2), int32_t(len_l), k6);
      // The hold counter and the envelope.
      double env;
      {
        const double c0 = L(base, b), c1 = L(base, b + 4), c2 = L(base, b + 8), c3 = L(base, b + 12), c4 = L(base, b + 16),
                     c5 = L(base, b + 20);
        const double f30 = L(base, s + 36);
        double f11 = L(base, b + 60);
        const double f28 = Abs(f11);
        const double f8 = L(base, s + 40);
        uint32_t h = hold;
        const double a0 = Abs(c0), a1 = Abs(c1), a2 = Abs(c2), a3 = Abs(c3), a4 = Abs(c4), a5 = Abs(c5);
        double t = SelSub(a1, a0, a1, a0);
        t = SelSub(a2, t, a2, t);
        t = SelSub(a3, t, a3, t);
        t = SelSub(a4, t, a4, t);
        t = SelSub(a5, t, a5, t);
        const double f1 = SelSub(t, k0, k0, t);
        const double f10 = SelSub(Abs(f1), Abs(f30), f30, f1);
        if (Abs(f10) > f28) {
          h = reload;
          f11 = f10;
        }
        const double held = Abs(f11);
        S(base, b + 60, held);
        double g = L(base, b + 64);
        const double f2 = Ss(held, f8);
        const uint32_t h1 = h - 1;
        hold = (((h1 >> 31) & 1u) - 1u) & h1;
        const bool on = int32_t(hold) > 0;
        S(base, b + 64, SelSub(Abs(f2), Abs(g), f2, g));
        const double c48 = L(base, s + 48), c52 = L(base, s + 52);
        double f9 = k6, f11b = c52;
        if (!on) {
          f9 = c48;
          f11b = k6;
        }
        double f10b = L(base, b + 64);
        const double f3 = L(base, s + 40);
        const double e2 = Fma(f10b, f11b, f3);
        f11 = L(base, b + 60);
        f10b = L(base, b + 64);
        const double e3 = Fma(Ss(am, f3), f9, e2);
        f11 = SelSub(Abs(e3), Abs(f11), f11, e3);
        if (!on) f10b = k6;
        S(base, b + 64, f10b);
        const double d9 = L(base, b + 52);
        double f12 = SelSub(Abs(f11), Abs(d9), f11, d9);
        const double f8b = Abs(f12);
        S(base, s + 40, f8b);
        f12 = L(base, b + 60);
        f12 = SelSub(Abs(f8b), Abs(d9), f12, d9);
        S(base, b + 60, Abs(f12));
        const double c56 = L(base, s + 56);
        const double f8c = L(base, s + 40);
        f12 = L(base, b + 68);
        const double c60 = L(base, s + 60);
        const double f2b = Ss(am, f12);
        const double f1b = SelSub(Abs(f12), Abs(am), c56, c60);
        f12 = Fma(f1b, f2b, f12);
        S(base, b + 68, f12);
        env = SelSub(f8c, f12, f8c, f12);
        S(base, s + 40, env);
        f12 = L(base, b + 60);
        if (!on) f12 = env;
        S(base, b + 60, f12);
      }
      // The moving average over the window (M entries from w at q).
      const uint32_t q0 = q;
      S(base, b + ((w + q0) << 2), env);
      q = Wrap(q0, len_m);
      double gain;
      {
        double acc0 = k6, acc1 = k6, last = k6;
        double e = L(base, b + (w << 2));
        const double coef = L(base, s + (w << 2));
        const int32_t mm = int32_t(len_m);
        int32_t j = 0;
        if (mm >= 2) {
          uint32_t r = b + (w << 2);
          do {
            j += 2;
            const double odd = L(base, r + 4);
            acc0 = Fma(e, coef, acc0);
            r += 8;
            e = L(base, r);
            acc1 = Fma(odd, coef, acc1);
          } while (j < mm - 1);
        }
        if (j < mm) last = Ms(e, coef);
        const double avg = As(As(acc0, acc1), last);
        const double c3 = Fms(avg, k5, Ms(avg, avg));
        const double c1 = Fms(c3, k5, Ms(c3, c3));
        const double xi = Ms(c1, k4);
        const uint32_t idx = Ctiwz(xi);
        const double fi = double(float(double(int64_t(int32_t(idx)))));
        const uint32_t t = b + 76 + (idx << 2);
        const double t0 = L(base, t), t1 = L(base, t + 4);
        gain = Fma(Ss(t1, t0), Ss(xi, fi), t0);
      }
      // The overall meter, then each delayed sample * gain * the channel's gain, with the channel's meters.
      {
        double mt = L(base, s + 76);
        S(base, s + 76, SelSub(Abs(gain), Abs(mt), gain, mt));
        auto channel = [&](double d, uint32_t c) -> double {
          const double mi = L(base, c);
          S(base, c, SelSub(Abs(mi), Abs(d), mi, d));
          const double v = Ms(Ms(d, gain), L(base, c + 4));
          const double mo = L(base, c + 12);
          S(base, c + 12, SelSub(Abs(mo), Abs(v), mo, v));
          return v;
        };
        double d = L(base, b + 28);
        double v = channel(d, s + 80);
        out0 += 4;
        S(base, out0, v);
        d = L(base, b + 32);
        v = channel(d, s + 96);
        S(base, d84 + o100, v);
        d = L(base, b + 36);
        v = channel(d, s + 112);
        S(base, d92 + o100, v);
        d = L(base, b + 40);
        v = channel(d, s + 128);
        S(base, o100, v);
        o100 += 4;
        d = L(base, b + 44);
        v = channel(d, s + 144);
        S(base, d108 + o116, v);
        d = L(base, b + 48);
        v = channel(d, s + 160);
        S(base, o116, v);
        o116 += 4;
      }
    } while (--n != 0);
  }
  S(base, b + 24, double(float(double(int64_t(int32_t(p))))));
  S(base, b + 56, double(float(double(int64_t(int32_t(hold))))));
  S(base, s + 72, double(float(double(int64_t(int32_t(q))))));
}

// The write ranges: the state (fixed fields, both delay banks, the peak and window buffers) as one span, and the six outputs.
inline void WriteRanges(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
  const uint32_t s = ctx.r3.u32, sp = ctx.r1.u32;
  const uint32_t n = U32(base, sp + 124);
  if (n > 0x10000) {
    out.overflow = true;
    return;
  }
  const int64_t p = int32_t(Ctiwz(L(base, s + 5112))), q = int32_t(Ctiwz(L(base, s + 72)));
  const int64_t ll = int32_t(Ctiwz(L(base, s + 24))), mm = int32_t(Ctiwz(L(base, s + 68)));
  const int64_t w = int32_t(Ctiwz(L(base, s + 64))), db = int32_t(Ctiwz(L(base, s + 28))),
                pb = int32_t(Ctiwz(L(base, s + 32)));
  int64_t pmin = p, pmax = p, qmin = q, qmax = q;
  uint32_t pp = uint32_t(p), qq = uint32_t(q);
  for (uint32_t i = 0; i + 1 < n; ++i) {
    pp = Wrap(pp, uint32_t(ll));
    qq = Wrap(qq, uint32_t(mm));
    pmin = std::min<int64_t>(pmin, int32_t(pp)), pmax = std::max<int64_t>(pmax, int32_t(pp));
    qmin = std::min<int64_t>(qmin, int32_t(qq)), qmax = std::max<int64_t>(qmax, int32_t(qq));
  }
  int64_t lo = 40, hi = 5088 + 72;  // the fixed fields S+40 .. S+5156
  if (n) {
    const int64_t row = 2 * std::min<int64_t>(0, ll + 1);
    lo = std::min({lo, 4 * (db + pmin + row), 5088 + 4 * (db + pmin + row), 5088 + 4 * (pb + pmin), 5088 + 4 * (w + qmin)});
    hi = std::max({hi, 4 * (db + pmax + 2 * (ll + 1)) + 4, 5088 + 4 * (db + pmax + 2 * (ll + 1)) + 4,
                   5088 + 4 * (pb + pmax) + 4, 5088 + 4 * (w + qmax) + 4});
  }
  if (lo < -(1 << 20) || hi > (1 << 20)) {
    out.overflow = true;
    return;
  }
  out.Add(uint32_t(s + int32_t(lo)), uint32_t(hi - lo));
  if (!n) return;
  out.Add(ctx.r10.u32, 4 * n);
  for (uint32_t a : {84u, 92u, 100u, 108u, 116u}) out.Add(U32(base, sp + a), 4 * n);
}

struct Spec {
  static constexpr const char* kName = "ak_limiter";
  static constexpr uint32_t kGuest = 0x82FA6AE0;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_ak_limiter)); }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) { WriteRanges(ctx, base, out); }
  static void Native(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
};

}  // namespace ufc3::nf_ak_limiter
