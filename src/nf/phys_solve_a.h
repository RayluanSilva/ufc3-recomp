// ufc3 (2026-12-22): native version of the constraint solver of the fighters' physics (sub_830C33D0, thread CCharaPhysicThr, about
// 0.84% of the fight's CPU samples), written from the UFC listing and its generated C++ (DEFINE_REX_FUNC(sub_830C33D0)). It has the
// shape of Havok's hkSolveConstraints: an interpreter of a "jacobian" command stream over an array of velocity accumulators.
//
// r3 = I the solver info, r4 = S the command stream, r5 = the accumulators (128 bytes each), r6 = E the solver results (floats).
//   Returns r3 = 1 (0 only when the library's keycode check sub_830D61C0 fails; its flag is u8 0x8358BC7A, normally already 1).
// I: vectors +16 gravity * dt, +48 (x: the sub step), +64 (x: 1 / tau-like factor); floats +0 / +8 / +64 / +268 / +288; per
//   deactivation class c (28 bytes each, from +100): the two weights, the damping factor, the stop speed; +276 the steps, +280 the
//   micro steps (at least one is run).
// An accumulator: u8 +0 its type (0 = body with gravity, 1 / 2 = body, 3 = end), u8 +1 := 1, u32 +4 the class, +8 the gravity factor,
//   vectors +16 / +32 linear / angular velocity, +48 the inverse inertia (w = the inverse mass), +64 / +80 the summed velocities,
//   +96 / +112 rotation and centre (used by the 3D angular friction-like command 16).
// 1. Setup: for each accumulator the 3x3 matrix at +64..+96 becomes a quaternion at +96 (largest diagonal / trace choice), +64 and +80
//    become 0, and type 0 gets gravity * factor.
// 2. For each step, for each micro step: the stream is run from S / E. A command is 16-byte aligned with its type in the byte +3:
//      0 end; 1 the two bodies (u16 +4, u16 +6: accumulator indexes), 2 a jump, 3 a nop, 5 / 6 bilateral (6 with a force limit),
//      7 bilateral with own tau / damping, 8 linear limits, 9 / 14 linear / angular friction, 10 / 15 linear / angular motor,
//      11 pulley, 12 angular, 13 angular limits, 16 a ball socket solved as a 3x3 block, 17 / 18 one contact, 19 / 20 one contact with a limit,
//      21 / 22 a contact pair, 23 / 24 / 25 the frictions of a contact patch (2D, 3D with rolling, the 2D rolling), 26 new inverse
//      masses, 27 a surface velocity, 28 a centre of mass change, 30 / 31 / 32 guest calls (sub_830BF760, sub_830BFA20, sub_830C0408).
//    Each computes the relative velocity along a jacobian, an impulse from it, and applies it to both bodies and to the results.
//    (The names of the commands are a reading of what they compute, not known facts.)
// 3. After each step: type 0 / 2 accumulators are checked (NaN or too fast: reset; below the class's speed: damped or stopped), then
//    every one is integrated into its sums (+64 / +80); in the last step the sums are scaled by I+288 * I+64 instead.
//
// FP mode: the original writes the FPCR around every scalar / vector change (thousands of times per call). Here flush-to-zero stays on
//   for the whole solve. The scalar parts (which the original runs with flush off) check their inputs and every unrounded result for
//   a denormal (Watch); only then they are run again with flush off (Slow). Off at exit, like the original.
// Vectors are kept in memory order (element 0 = lane 0); the sums of the dot products pair the elements as the generated code does.
// Guest calls: the three above are kept, with r1, lr, r3..r7 as in the original and the bodies stored before / reloaded after;
//   r4 = frame + 104 (u32 step, float 1 in the first micro step else 0). sub_824B4398 (normalize) and sub_824BCDA0 (rotate) are pure leaves
//   and are inlined.
// Falls back to the original, before any side effect, when r1 / r3 / r4 / r5 / r6 are not aligned or the vector 0x82068170 (zero)
//   does not hold four equal words.
// Assumed: the solver info, stream, accumulators, results and constants do not overlap; jumps keep the stream 16-byte aligned.
// Not reproduced: the dead stack, the volatile registers, the trap report on the unused types (4, 29, > 32: the original logs and
//   ends the stream, this one only ends it; an accumulator type > 3 hangs the original, here it ends the list).
//
// Offline check (tools/equiv/equiv_phys_solve_a.cpp on the phone, 2026-12-22): 2 x 60,000 cases (seeds 11, 12; random streams of every
//   command type, specials, denormals, stand-ins for the guest calls): 0 words differing other than NaN vs NaN, guest call logs, r3,
//   kept registers and FP mode equal, no write outside Writes(). Branch coverage of the generated code: everything but the wraps
//   of the address space and an accumulator type > 3. Speed (same harness, 24 commands, 4 micro steps, approximate): a mix
//   14.3 -> 4.6 us; contacts 2.1x to 3x, frictions 2.0x to 3.3x, motors 8x, the ball socket (16) only 1.4x (one dependency chain).
//
// --ufc3_nf_phys_solve_a = off | verifylean | lean (default verifylean).

#pragma once

#include <arm_neon.h>

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>

#include "../native_fn.h"

REXCVAR_DECLARE(std::string, ufc3_nf_phys_solve_a);

REX_EXTERN(__imp__sub_830C33D0);
REX_EXTERN(sub_830D61C0);
REX_EXTERN(sub_830BF760);
REX_EXTERN(sub_830BFA20);
REX_EXTERN(sub_830C0408);

namespace ufc3::nf_phys_solve_a {

constexpr uint32_t kTable = 0x82068240u;      // vectors at +16, +32, +256, +384, +400, +416, +464, +496
constexpr uint32_t kZeros = 0x82068170u;      // (0, 0, 0, 0)
constexpr uint32_t kOnes = 0x82068180u;       // Newton 1, dot3 weights
constexpr uint32_t kHalf = 0x820681F0u;       // Newton half
constexpr uint32_t kRotW = 0x82068200u;       // added to w * w in a rotation
constexpr uint32_t kAbs = 0x82068580u;        // abs mask
constexpr uint32_t kConj = 0x8206B3F0u;       // sign mask of a conjugate
constexpr uint32_t kMaxSpeed = 0x821A1770u;
constexpr uint32_t kOneF = 0x8217AB68u;       // f31
constexpr uint32_t kZeroF = 0x82139DDCu;      // f29
constexpr uint32_t kReset = 0x8336BDE0u;      // the reset velocity
constexpr uint32_t kSelMask = 0x8336BE50u + 128u;
constexpr uint32_t kWMask = 0x8336BF50u + 224u;
constexpr uint32_t kSizes = 0x833537B4u;      // u8 per command type: its results
constexpr uint32_t kKeyFlag = 0x8358BC7Au;
constexpr uint32_t kFrame = 1120;

using V = float32x4_t;
using P = uint8_t*;  // host address of guest data

inline uint32_t LdW(const uint8_t* p) {
  uint32_t u;
  std::memcpy(&u, p, 4);
  return __builtin_bswap32(u);
}
inline uint32_t LdH(const uint8_t* p) {
  uint16_t u;
  std::memcpy(&u, p, 2);
  return __builtin_bswap16(u);
}
inline void StW(P p, uint32_t u) {
  u = __builtin_bswap32(u);
  std::memcpy(p, &u, 4);
}
inline float LdF(const uint8_t* p) { return __builtin_bit_cast(float, LdW(p)); }
inline void StF(P p, float f) { StW(p, __builtin_bit_cast(uint32_t, f)); }
inline V Ld(const uint8_t* p) { return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(p))); }
inline void St(P p, V v) { vst1q_u8(p, vrev32q_u8(vreinterpretq_u8_f32(v))); }

inline V Neg(V a) { return vnegq_f32(a); }
inline V Madd(V a, V b, V c) { return vaddq_f32(vmulq_f32(a, b), c); }
inline V Nmsub(V a, V b, V c) { return Neg(vsubq_f32(vmulq_f32(a, b), c)); }  // -(a*b - c)
inline V Madd(V a, float s, V c) { return vaddq_f32(vmulq_n_f32(a, s), c); }
inline V Nmsub(V a, float s, V c) { return Neg(vsubq_f32(vmulq_n_f32(a, s), c)); }
inline V Mul(V a, V b) { return vmulq_f32(a, b); }
inline V Mul(V a, float s) { return vmulq_n_f32(a, s); }
inline V Add(V a, V b) { return vaddq_f32(a, b); }
inline V Sub(V a, V b) { return vsubq_f32(a, b); }
template <int E>
inline float El(V v) { return vgetq_lane_f32(v, E); }
template <int E>
inline V Spl(V v) { return vdupq_laneq_f32(v, E); }
template <int E, int From = E>
inline V With(V v, V from) { return vcopyq_laneq_f32(v, E, from, From); }
template <int A, int B, int C, int D>
inline V Perm(V v) { return __builtin_shufflevector(v, v, A, B, C, D); }
inline V Sel(V a, V b, uint32x4_t m) { return vbslq_f32(m, b, a); }  // m ? b : a
inline uint32x4_t Andc(uint32x4_t a, uint32x4_t b) { return vbicq_u32(a, b); }
inline V Bits(V v, uint32x4_t m) { return vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(v), m)); }
inline bool All(uint32x4_t m) { return vminvq_u32(m) == 0xFFFFFFFFu; }
inline float MaxVmx(float a, float b) { return a > b ? a : b; }  // of values without denormals
inline float MinVmx(float a, float b) { return a < b ? a : b; }
inline V Rsqrt(V a) { return vdivq_f32(vdupq_n_f32(1.f), vsqrtq_f32(a)); }
inline V Rcp1(V a) { return vdupq_n_f32(1.f / El<0>(a)); }  // of four equal elements
inline V Rsqrt1(V a) { return vdupq_n_f32(1.f / __builtin_sqrtf(El<0>(a))); }
inline V RsqrtStep(V r, V half_x, V half) { return Madd(r, Nmsub(half_x, Mul(r, r), half), r); }

inline float Sum4(V v) { return vaddvq_f32(v); }  // (0 + 1) + (2 + 3)
inline float Dot4(V a, V b) { return Sum4(Mul(a, b)); }
inline float Dot3(V a, V b) { return Sum4(vsetq_lane_f32(0.f, Mul(a, b), 3)); }
// w - (x + y + z), in the order of the original's dot product with (-1, -1, -1, 1).
inline float Residual(V v) {
  constexpr uint32x4_t kSigns = {0x80000000u, 0x80000000u, 0x80000000u, 0};
  return Sum4(vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(v), kSigns)));
}

// Cross products with the original's products and subtractions (yzx(a) * zxy(b) - zxy(a) * yzx(b)) but three shuffles, each one
// table lookup: the index is opaque to the compiler, which would otherwise build the shuffle from two or three others.
struct Shuffle {
  uint8x16_t yzx = {4, 5, 6, 7, 8, 9, 10, 11, 0, 1, 2, 3, 12, 13, 14, 15};
  Shuffle() { asm("" : "+w"(yzx)); }
  [[gnu::always_inline]] V Yzx(V v) const { return vreinterpretq_f32_u8(vqtbl1q_u8(vreinterpretq_u8_f32(v), yzx)); }
  [[gnu::always_inline]] V Cross(V a, V b) const { return Yzx(Sub(Mul(a, Yzx(b)), Mul(Yzx(a), b))); }
  // The same with the zeros' signs of a vnmsubfp: -(zxy(a) * yzx(b) - yzx(a) * zxy(b)).
  [[gnu::always_inline]] V CrossN(V a, V a_yzx, V b, V b_yzx) const { return Neg(Yzx(Sub(Mul(a_yzx, b), Mul(a, b_yzx)))); }
};

// Scalar work under flush-to-zero: In marks a denormal input, R a result that rounding under flush would lose.
struct Watch {
  bool hit = false;
  double In(float f) {
    hit |= uint32_t((__builtin_bit_cast(uint32_t, f) << 1) - 1) < 0x00FFFFFFu;
    return double(f);
  }
  double R(double d) {
    hit |= (std::fabs(d) < double(FLT_MIN)) & (d != 0.0);
    return double(float(d));
  }
};
struct Exact {
  double In(float f) { return double(f); }
  double R(double d) { return double(float(d)); }
};
template <class Out, class Fn>
[[gnu::noinline, gnu::cold]] void Slow(PPCContext& ctx, const Fn& fn, Out* out) {
  ctx.fpscr.disableFlushModeUnconditional();
  asm volatile("" ::: "memory");
  Exact x;
  *out = fn(x);
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushModeUnconditional();
}
// fn(w): floats in through w.In (values out of vector work cannot be denormal: a plain double), each rounded step in w.R; returns floats.
template <class Fn>
[[gnu::always_inline]] inline auto Scalar(PPCContext& ctx, const Fn& fn) {
  Watch w;
  decltype(fn(w)) r;
  [[clang::always_inline]] r = fn(w);
  if (w.hit) [[unlikely]] {
    const Fn copy = fn;
    decltype(r) slow;
    Slow(ctx, copy, &slow);
    return slow;
  }
  return r;
}

struct Solver {
  PPCContext& ctx;
  uint8_t* base;
  P info, bodies;
  P j, e;  // the command, its results
  P a, b;  // the two accumulators
  uint32_t frame;
  float zeros;             // kZeros[0]
  float one_f, micro;      // 1.0; 1.0 in the first micro step, then 0.0
  V lin_a, ang_a, inv_a, lin_b, ang_b, inv_b;

  [[gnu::always_inline]] P H(uint32_t addr) const { return native_fn::Host(base, addr); }
  [[gnu::always_inline]] uint32_t G(P p) const { return uint32_t(p - base); }
  [[gnu::always_inline]] uint32_t Type(uint32_t off = 0) const { return j[off + 3]; }
  [[gnu::always_inline]] void Next(uint32_t size) {  // the results advance by the command type's count
    e += 4u * *H(kSizes + uint32_t(int32_t(int8_t(j[3]))));
    j += size;
  }
  [[gnu::always_inline]] void Store() {
    St(a + 16, lin_a);
    St(a + 32, ang_a);
    St(b + 16, lin_b);
    St(b + 32, ang_b);
  }
  [[gnu::always_inline]] void Load() {
    lin_a = Ld(a + 16), ang_a = Ld(a + 32), inv_a = Ld(a + 48);
    lin_b = Ld(b + 16), ang_b = Ld(b + 32), inv_b = Ld(b + 48);
  }

  // Relative velocity along a jacobian (w: the right side).
  [[gnu::always_inline]] float Rel(V lin, V ja, V jb) const {
    return Residual(With<3>(Madd(Sub(lin_a, lin_b), lin, Madd(ang_b, jb, Mul(ang_a, ja))), lin));
  }
  [[gnu::always_inline]] float RelAng(V ja, V jb) const { return Residual(With<3>(Madd(ang_b, jb, Mul(ang_a, ja)), jb)); }
  [[gnu::always_inline]] void PushAng(float s, V ja, V jb) {
    ang_a = Madd(Mul(ja, inv_a), s, ang_a);
    ang_b = Madd(Mul(jb, inv_b), s, ang_b);
  }
  [[gnu::always_inline]] void Push(float s, V lin, V ja, V jb) {
    PushAng(s, ja, jb);
    lin_a = Madd(vmulq_laneq_f32(lin, inv_a, 3), s, lin_a);
    lin_b = Nmsub(vmulq_laneq_f32(lin, inv_b, 3), s, lin_b);
  }
  [[gnu::always_inline]] void Result(int i, float s) { StF(e + 4 * i, LdF(e + 4 * i) + s); }  // a vector add: flushed

  // 5, 6, 17, 18, 19, 20.
  enum Limit { kFree, kBoth, kPull, kPullMax };
  template <Limit L, uint32_t T>
  [[gnu::always_inline]] void Linear() {
    do {
      const V lin = Ld(j), ja = Ld(j + 16), jb = Ld(j + 32);
      float s = Rel(lin, ja, jb) * El<3>(ja);
      if constexpr (L != kFree) {
        const float r = LdF(e), m = El<3>(jb);
        s = MaxVmx((L == kBoth ? zeros - m : zeros) - r, s);
        if constexpr (L != kPull) s = MinVmx(m - r, s);
      }
      Result(0, s);
      Push(s, lin, ja, jb);
      Next(48);
    } while (Type() == T);
  }
  // 12.
  [[gnu::always_inline]] void Angular() {
    do {
      const V ja = Ld(j), jb = Ld(j + 16);
      const float s = RelAng(ja, jb) * El<3>(ja);
      Result(0, s);
      PushAng(s, ja, jb);
      Next(32);
    } while (Type() == 12);
  }

  struct Pair {
    float s, t;
    int which;
  };
  // 21, 22.
  [[gnu::always_inline]] void ContactPair() {
    const V l0 = Ld(j), a0 = Ld(j + 16), b0 = Ld(j + 32), l1 = Ld(j + 48), a1 = Ld(j + 64), b1 = Ld(j + 80);
    const float r0 = Rel(l0, a0, b0), r1 = Rel(l1, a1, b1);
    const float k0 = El<3>(b0), k1 = El<3>(b1), m1 = El<3>(a1), k01 = LdF(j + 96), e0 = LdF(e), e1 = LdF(e + 4);
    const Pair p = Scalar(ctx, [=](auto& w) -> Pair {
      const double v0 = r0, v1 = r1, c = w.In(k01);
      const double s0 = w.R(std::fma(w.In(k0), v0, w.R(v1 * c)));
      const double s1 = w.R(std::fma(w.In(k1), v1, w.R(v0 * c)));
      if (s0 > -w.In(e0)) {
        if (s1 > -w.In(e1)) return {float(s0), float(s1), 3};
      } else {
        const double s = w.R(w.In(m1) * v1);
        if (s > -w.In(e1)) return {0.f, float(s), 2};
      }
      return {0.f, 0.f, 1};
    });
    if (p.which == 3) [[likely]] {
      Result(0, p.s);
      Result(1, p.t);
      Push(p.s, l0, a0, b0);
      Push(p.t, l1, a1, b1);
    } else if (p.which == 2) {
      Result(1, p.t);
      Push(p.t, l1, a1, b1);
    } else {
      const float s = MaxVmx(zeros - e0, r0 * El<3>(a0));
      Result(0, s);
      Push(s, l0, a0, b0);
    }
    j += 112;
    e += 8;
  }

  struct Three {
    float s, t, u, k;
  };
  // 23.
  [[gnu::always_inline]] void Friction2() {
    const V l0 = Ld(j), a0 = Ld(j + 16), b0 = Ld(j + 32), l1 = Ld(j + 48), a1 = Ld(j + 64), b1 = Ld(j + 80);
    const float r0 = Rel(l0, a0, b0), r1 = Rel(l1, a1, b1);
    const float k0 = El<3>(b0), k1 = El<3>(b1), k01 = LdF(j + 96), lim = LdF(j + 100), one = one_f;
    const Three p = Scalar(ctx, [=](auto& w) -> Three {
      const double v0 = r0, v1 = r1, c = w.In(k01), m = w.In(lim);
      double s0 = w.R(std::fma(w.In(k0), v0, w.R(v1 * c)));
      double s1 = w.R(std::fma(w.In(k1), v1, w.R(v0 * c)));
      const double len2 = w.R(std::fma(s1, s1, w.R(s0 * s0))), max2 = w.R(m * m);
      if (!(len2 > max2)) return {float(s0), float(s1), 0.f, one};
      const double k = w.R(std::sqrt(w.R(max2 / len2)));
      return {float(w.R(k * s0)), float(w.R(k * s1)), 0.f, float(k)};
    });
    StF(e + 8, p.k);
    Result(0, p.s);
    Result(1, p.t);
    Push(p.s, l0, a0, b0);
    Push(p.t, l1, a1, b1);
    j += 112;
    e += 12;
  }
  // 24.
  [[gnu::always_inline]] void Friction3() {
    const V l0 = Ld(j), a0 = Ld(j + 16), b0 = Ld(j + 32), l1 = Ld(j + 48), a1 = Ld(j + 64), b1 = Ld(j + 80);
    const V a2 = Ld(j + 96), b2 = Ld(j + 112);
    const float r0 = Rel(l0, a0, b0), r1 = Rel(l1, a1, b1), r2 = RelAng(a2, b2);
    const float k0 = El<3>(b0), k1 = El<3>(b1), k2 = El<3>(a2), k01 = LdF(j + 128), lim = LdF(j + 132), arm = LdF(j + 136), one = one_f;
    const Three p = Scalar(ctx, [=](auto& w) -> Three {
      const double v0 = r0, v1 = r1, c = w.In(k01), m = w.In(lim), f = w.In(arm), n = one;
      double s0 = w.R(std::fma(w.In(k0), v0, w.R(v1 * c)));
      double s1 = w.R(std::fma(w.In(k1), v1, w.R(v0 * c)));
      double s2 = w.R(w.In(k2) * double(r2));
      const double len2 = w.R(std::fma(s2, s2, w.R(std::fma(s1, s1, w.R(s0 * s0)))));
      if (!(len2 > w.R(m * m))) return {float(s0), float(s1), float(w.R(f * s2)), one};
      const double k = w.R(w.R(n / w.R(std::sqrt(len2))) * m);
      return {float(w.R(k * s0)), float(w.R(k * s1)), float(w.R(f * w.R(k * s2))), float(k)};
    });
    StF(e + 12, p.k);
    Result(0, p.s);
    Result(1, p.t);
    Result(2, p.u);
    Push(p.s, l0, a0, b0);
    Push(p.t, l1, a1, b1);
    PushAng(p.u, a2, b2);
    j += 144;
    e += 16;
  }
  // 25: both impulses go along the second jacobian, as in the original.
  [[gnu::always_inline]] void Rolling2() {
    const V a0 = Ld(j), b0 = Ld(j + 16), a1 = Ld(j + 32), b1 = Ld(j + 48);
    const float r0 = RelAng(a0, b0), r1 = RelAng(a1, b1), k0 = El<3>(a0), k1 = El<3>(a1), lim = LdF(j + 64), one = one_f;
    const Three p = Scalar(ctx, [=](auto& w) -> Three {
      const double m = w.In(lim);
      const double s0 = w.R(w.In(k0) * double(r0)), s1 = w.R(w.In(k1) * double(r1));
      const double len2 = w.R(std::fma(s1, s1, w.R(s0 * s0))), max2 = w.R(m * m);
      if (!(len2 > max2)) return {float(s0), float(s1), 0.f, one};
      const double k = w.R(std::sqrt(w.R(max2 / len2)));
      return {float(w.R(k * s0)), float(w.R(k * s1)), 0.f, float(k)};
    });
    StF(e + 8, p.k);
    Result(0, p.s);
    Result(1, p.t);
    PushAng(p.s, a1, b1);
    PushAng(p.t, a1, b1);
    Next(80);
  }

  struct Clamped {
    float s, k;
  };
  // An impulse k * v held within +-m, and its scale.
  [[gnu::always_inline]] Clamped Friction(float k, float v, float m) {
    const float one = one_f;
    return Scalar(ctx, [=](auto& w) -> Clamped {
      const double s = w.R(double(v) * w.In(k)), lim = w.In(m), mag = std::fabs(s);
      if (!(mag > lim)) return {float(s), one};
      const double f = w.R(lim / mag);
      return {float(w.R(f * s)), float(f)};
    });
  }
  // 9 (linear), 14 (angular).
  [[gnu::always_inline]] void LinearFriction() {
    do {
      const V lin = Ld(j), ja = Ld(j + 16), jb = Ld(j + 32);
      const Clamped c = Friction(El<3>(ja), Rel(lin, ja, jb), LdF(j + 48));
      StF(e + 4, c.k);
      Result(0, c.s);
      Push(c.s, lin, ja, jb);
      Next(64);
    } while (Type() == 9);
  }
  [[gnu::always_inline]] void AngularFriction() {
    do {
      const V ja = Ld(j), jb = Ld(j + 16);
      const Clamped c = Friction(El<3>(ja), RelAng(ja, jb), LdF(j + 32));
      StF(e + 4, c.k);
      Result(0, c.s);
      PushAng(c.s, ja, jb);
      Next(48);
    } while (Type() == 14);
  }

  // The part of 13 / 15: summed velocities * tau, the rest of the velocities * damping.
  [[gnu::always_inline]] V TauAng(V ja, V jb, float tau, float damp) const {
    const V sa = Ld(a + 80), sb = Ld(b + 80);
    const V rest = Mul(Madd(Sub(ang_a, sa), ja, Mul(Sub(ang_b, sb), jb)), damp);
    return Madd(Madd(sa, ja, Mul(sb, jb)), tau, rest);
  }
  // The part of 7 / 10, with the linear velocities too.
  [[gnu::always_inline]] float TauLin(V lin, V ja, V jb, float tau, float damp) const {
    const V la = Ld(a + 64), lb = Ld(b + 64), sa = Ld(a + 80), sb = Ld(b + 80);
    const V rest = Mul(Madd(Sub(Sub(lin_a, la), Sub(lin_b, lb)), lin, Madd(Sub(ang_a, sa), ja, Mul(Sub(ang_b, sb), jb))), damp);
    return Dot3(Madd(Madd(Sub(la, lb), lin, Madd(sa, ja, Mul(sb, jb))), tau, rest), Ld(H(kOnes)));
  }
  struct Hit {
    float s;
    bool on;
  };
  // 13.
  [[gnu::always_inline]] void AngularLimits() {
    do {
      const V ja = Ld(j), jb = Ld(j + 16);
      const float tau = LdF(j + 40);
      const V v = TauAng(ja, jb, tau * LdF(info + 64), LdF(info + 8));
      const float r = Residual(vsetq_lane_f32(El<3>(jb) * tau, v, 3));
      const float lo = LdF(j + 32), hi = LdF(j + 36), k = El<3>(ja), e0 = LdF(e);
      const Hit h = Scalar(ctx, [=](auto& w) -> Hit {
        const double n = -w.In(e0), f = w.In(k);
        const double s = w.R(w.R(double(r) - w.In(lo)) * f);
        if (s > n) return {float(s), true};
        const double t = w.R(w.R(double(r) - w.In(hi)) * f);
        return {float(t), t < n};
      });
      if (h.on) {
        Result(0, h.s);
        PushAng(h.s, ja, jb);
      }
      Next(48);
    } while (Type() == 13);
  }
  // 8.
  [[gnu::always_inline]] void LinearLimits() {
    do {
      const V lin = Ld(j), ja = Ld(j + 16), jb = Ld(j + 32);
      const float r = Rel(lin, ja, jb), k = El<3>(ja), lo = LdF(j + 48), hi = LdF(j + 52), e0 = LdF(e);
      struct Two {
        float s, t;
        bool on_s, on_t;
      };
      const Two h = Scalar(ctx, [=](auto& w) -> Two {
        const double n = -w.In(e0), f = w.In(k);
        const double s = w.R(w.R(double(r) - w.In(lo)) * f), t = w.R(w.R(double(r) - w.In(hi)) * f);
        return {float(s), float(t), s > n, t < n};
      });
      if (h.on_s) {
        Result(0, h.s);
        Push(h.s, lin, ja, jb);
      }
      if (h.on_t) {
        Result(0, h.t);
        Push(h.t, lin, ja, jb);
      }
      Next(64);
    } while (Type() == 8);
  }
  // A motor's impulse held within [lo, hi] (tested as the original does), and its scale.
  template <class W>
  [[gnu::always_inline]] static Clamped Motor(W& w, double s, float hi_in, float lo_in, float one) {
    const double hi = w.In(hi_in);
    if (s > hi) return {float(hi), float(w.R(hi / s))};
    const double lo = w.In(lo_in);
    if (s < lo) return {float(lo), float(w.R(lo / s))};
    return {float(s), one};
  }
  // The motor's target moves by the step at the first micro step: results[2] = rate * micro + results[2]; returns it (+ off).
  struct Target {
    float t, sum;
  };
  [[gnu::always_inline]] Target MoveTarget(float rate, float off) {
    const float m = micro, e2 = LdF(e + 8);
    const Target t = Scalar(ctx, [=](auto& w) -> Target {
      const double x = w.R(std::fma(w.In(rate), double(m), w.In(e2)));
      return {float(x), float(w.R(w.In(off) + x))};
    });
    StF(e + 8, t.t);
    return t;
  }
  // 15.
  [[gnu::always_inline]] void AngularMotor() {
    do {
      const Target t = MoveTarget(LdF(j + 40), LdF(j + 28));
      const V ja = Ld(j), jb = Ld(j + 16);
      const float tau = LdF(j + 44), one = one_f;
      const V v = TauAng(ja, jb, tau * LdF(info + 64), LdF(j + 48));
      const float r = Residual(vsetq_lane_f32(t.sum * tau, v, 3)), k = El<3>(ja), hi = LdF(j + 32), lo = LdF(j + 36);
      const Clamped c = Scalar(ctx, [=](auto& w) -> Clamped { return Motor(w, w.R(w.In(k) * double(r)), hi, lo, one); });
      StF(e + 4, c.k);
      Result(0, c.s);
      PushAng(c.s, ja, jb);
      Next(64);
    } while (Type() == 15);
  }
  // 10.
  [[gnu::always_inline]] void LinearMotor() {
    do {
      const Target t = MoveTarget(LdF(j + 56), LdF(j + 12));
      const V lin = Ld(j), ja = Ld(j + 16), jb = Ld(j + 32);
      const float tau = LdF(j + 60), i64 = LdF(info + 64), one = one_f, sum = t.sum;
      const float f = Scalar(ctx, [=](auto& w) { return float(w.R(w.In(tau) * w.In(i64))); });
      const float r = TauLin(lin, ja, jb, f, LdF(j + 64)), k = El<3>(ja), hi = LdF(j + 48), lo = LdF(j + 52);
      const Clamped c = Scalar(ctx, [=](auto& w) -> Clamped {
        const double d = w.R(std::fma(w.In(sum), w.In(tau), -double(r)));
        return Motor(w, w.R(w.In(k) * d), hi, lo, one);
      });
      StF(e + 4, c.k);
      Result(0, c.s);
      Push(c.s, lin, ja, jb);
      Next(80);
    } while (Type() == 10);
  }
  // 7.
  [[gnu::always_inline]] void LinearSoft() {
    do {
      const V lin = Ld(j), ja = Ld(j + 16), jb = Ld(j + 32);
      const float tau = LdF(j + 48), i64 = LdF(info + 64), rhs = El<3>(lin);
      const float f = Scalar(ctx, [=](auto& w) { return float(w.R(w.In(tau) * w.In(i64))); });
      const float r = TauLin(lin, ja, jb, f, LdF(j + 52));
      const float d = Scalar(ctx, [=](auto& w) { return float(w.R(std::fma(w.In(rhs), w.In(tau), -double(r)))); });
      const float s = d * El<3>(ja);
      Result(0, s);
      Push(s, lin, ja, jb);
      Next(64);
    } while (Type() == 7);
  }
  // 11.
  [[gnu::always_inline]] void Pulley() {
    const V l0 = Ld(j), l1 = Ld(j + 16), ja = Ld(j + 32), jb = Ld(j + 48);
    const V v = Add(Madd(ang_a, ja, Mul(ang_b, jb)), Sub(Mul(lin_a, l0), Mul(lin_b, l1)));
    const float s = (El<3>(l0) - Dot3(v, Ld(H(kOnes)))) * El<3>(ja);
    Result(0, s);
    PushAng(s, ja, jb);
    lin_a = Madd(vmulq_laneq_f32(l0, inv_a, 3), s, lin_a);
    lin_b = Nmsub(vmulq_laneq_f32(l1, inv_b, 3), s, lin_b);
    j += 64;
    e += 4;
  }

  // v rotated by the unit quaternion q, halved (kRotW = -1/2).
  [[gnu::always_inline]] static V HalfRotate(const Shuffle& sh, V q, V v, V rot_w) {
    const V w = Spl<3>(q);
    return Madd(w, sh.Cross(q, v), Madd(q, Dot3(q, v), Mul(v, Madd(w, w, rot_w))));
  }
  [[gnu::always_inline]] static V Normalize(V q, V half) {  // sub_824B4398
    const V l2 = vdupq_n_f32(Dot4(q, q)), hx = Mul(l2, half);
    const V r = RsqrtStep(RsqrtStep(Rsqrt1(l2), hx, half), hx, half);
    return Mul(q, El<0>(Sel(r, vdupq_n_f32(0.f), vceqq_f32(vdupq_n_f32(0.f), l2))));
  }
  // The rotation of an accumulator advanced to now.
  [[gnu::always_inline]] static V Turn(const Shuffle& sh, P body, V ang, V back, V angle, V half) {
    const V d = vsetq_lane_f32(1.f, Mul(angle, Madd(Ld(body + 80), back, ang)), 3);
    const V q = Ld(body + 96);
    const V xyz = Nmsub(q, El<3>(d), Madd(d, El<3>(q), sh.Cross(d, q)));
    return Normalize(vsetq_lane_f32(Dot4(q, d), xyz, 3), half);
  }
  // 16.
  [[gnu::always_inline]] void BallSocket() {
    const Shuffle sh;
    const P t = H(kTable);
    const V half = Ld(H(kHalf)), ones = Ld(H(kOnes)), rot_w = Ld(H(kRotW)), conj = Ld(H(kConj));
    const V back = Sub(Ld(info + 64), vdupq_n_f32(1.f));
    const float dt = LdF(info + 268);
    const V angle = Mul(Ld(t + 256), dt);
    const V pos_a = Madd(Madd(Ld(a + 64), back, lin_a), dt, Ld(a + 112));
    const V pos_b = Madd(Madd(Ld(b + 64), back, lin_b), dt, Ld(b + 112));
    const V qa = Turn(sh, a, ang_a, back, angle, half), qb = Turn(sh, b, ang_b, back, angle, half);

    const V pa = Ld(j + 16), pb = Ld(j + 32), k = Ld(j + 48);
    const V ra = HalfRotate(sh, qa, pa, rot_w), rb = HalfRotate(sh, qb, pb, rot_w);
    const V arm_a0 = Add(ra, ra), arm_b0 = Add(rb, rb);
    const V arm_a = With<3>(arm_a0, pa), arm_b = With<3>(arm_b0, pb);
    const V err = Mul(Add(Sub(Mul(arm_b0, El<3>(pb)), Mul(arm_a0, El<3>(pa))), Sub(pos_b, pos_a)), El<0>(k));
    const V ia = Mul(inv_a, El<2>(k) * El<3>(arm_a)), ib = Mul(inv_b, El<3>(k) * El<3>(arm_b));

    // The arms crossed with the three axes, in each body's space.
    const V axis[3] = {Ld(t + 384), Ld(t + 400), Ld(t + 416)};
    const auto flip = [&](V q) { return vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(q), vreinterpretq_u32_f32(conj))); };
    const V ca = flip(qa), cb = flip(qb);
    const V yzx_a = sh.Yzx(arm_a), yzx_b = sh.Yzx(arm_b);
    V ja[3], jb[3];
#pragma clang loop unroll(full)
    for (int i = 0; i < 3; ++i) {
      const V yzx = sh.Yzx(axis[i]);
      ja[i] = HalfRotate(sh, ca, sh.CrossN(arm_a, yzx_a, axis[i], yzx), rot_w);
      jb[i] = HalfRotate(sh, cb, sh.CrossN(arm_b, yzx_b, axis[i], yzx), rot_w);
      ja[i] = Add(ja[i], ja[i]);
      jb[i] = Add(jb[i], jb[i]);
    }
    // The symmetric 3x3 mass matrix and its inverse.
    const auto entry = [&](int r, int c) { return Madd(Mul(jb[r], jb[c]), ib, Mul(Mul(ja[r], ja[c]), ia)); };
    const auto zip1 = [](V x, V y) { return vzip1q_f32(x, y); };
    const auto zip2 = [](V x, V y) { return vzip2q_f32(x, y); };
    const V m00 = entry(0, 0), m01 = entry(0, 1), m02 = entry(0, 2), m11 = entry(1, 1), m12 = entry(1, 2), m22 = entry(2, 2);
    const V top0 = zip1(m00, m02), top1 = zip1(m01, m02), low0 = zip1(m11, m22), low1 = zip1(m12, m22);
    const V row0 = Add(Add(zip1(top0, top1), zip2(top0, top1)), zip1(zip2(m00, m02), zip2(m01, m02)));
    const V low = Add(Add(zip1(low0, low1), zip2(low0, low1)), zip1(zip2(m11, m22), zip2(m12, m22)));
    const V fallback = Ld(t + 16), tiny = Ld(t + 464);
    const V mass = With<3>(vdupq_n_f32(El<3>(inv_a) + El<3>(inv_b)), fallback);
    const uint32x4_t mask = vreinterpretq_u32_f32(Ld(H(kSelMask)));
    const V c0 = Add(row0, Perm<0, 3, 3, 3>(mass));
    const V c1 = Add(Sel(Perm<0, 0, 1, 1>(low), Spl<1>(row0), mask), Perm<3, 0, 3, 3>(mass));
    const V c2 = Add(Sel(low, Spl<2>(row0), mask), Perm<3, 3, 0, 3>(mass));
    const V x12 = sh.Cross(c1, c2);
    const V det = vdupq_n_f32(Dot3(c0, x12)), rcp = Rcp1(det);
    const V inv = Sel(fallback, Madd(Nmsub(rcp, det, ones), rcp, rcp), vcgtq_f32(det, tiny));
    const V imp = Madd(Mul(sh.Cross(c0, c1), inv), El<2>(err), Madd(Mul(sh.Cross(c2, c0), inv), El<1>(err), Mul(Mul(x12, inv), El<0>(err))));
    const V l2 = vdupq_n_f32(Dot3(imp, imp)), hx = Mul(l2, half);
    const V r = RsqrtStep(RsqrtStep(Rsqrt1(l2), hx, half), hx, half);
    const V len = Mul(l2, Sel(r, vdupq_n_f32(0.f), vceqq_f32(vdupq_n_f32(0.f), l2)));

    StF(e, LdF(e) + El<0>(imp));
    const float e1 = LdF(e + 4) + El<1>(imp);
    StF(e + 4, e1);
    StF(e + 8, e1);

    // The angular part is held below a length.
    const V lim = [&] {
      const V x = Flush(Spl<1>(k)), y = Flush(tiny);
      return Sel(y, x, vcgtq_f32(x, y));
    }();
    const V over = Sel(lim, len, vcgtq_f32(len, lim)), ro = vdivq_f32(vdupq_n_f32(1.f), over);
    const V scale = Mul(lim, Madd(Nmsub(ro, over, ones), ro, ro)), cap = Flush(Ld(t + 32));
    const V held = Mul(imp, Sel(cap, scale, vcltq_f32(scale, cap)));

    const V push = Madd(axis[2], El<2>(imp), Madd(axis[1], El<1>(imp), Mul(axis[0], El<0>(imp))));
    const auto turn = [&](const V* m, float s) {
      return Mul(Madd(m[2], El<2>(held), Madd(m[1], El<1>(held), Mul(m[0], El<0>(held)))), s);
    };
    lin_a = Madd(push, El<3>(inv_a), lin_a);
    lin_b = Nmsub(push, El<3>(inv_b), lin_b);
    ang_a = Madd(inv_a, turn(ja, El<2>(k)), ang_a);
    ang_b = Nmsub(inv_b, turn(jb, El<3>(k)), ang_b);
    j += 64;
    e += 12;
  }
  // rex::ppc::FlushDenormalsPs: a vector max / min returns a flushed operand.
  [[gnu::always_inline]] static V Flush(V v) {
    const uint32x4_t u = vreinterpretq_u32_f32(v), sign = vandq_u32(u, vdupq_n_u32(0x80000000u));
    const uint32x4_t tiny = vcltq_u32(vandq_u32(u, vdupq_n_u32(0x7FFFFFFFu)), vdupq_n_u32(0x00800000u));
    return vreinterpretq_f32_u32(vbslq_u32(tiny, sign, u));
  }

  // 27: one of the bodies (u32 +16 = 0: A, 1: B) is moved by a surface velocity.
  [[gnu::always_inline]] void SurfaceVelocity() {
    const uint32_t step = LdW(H(frame + 104));
    const float i48 = LdF(info + 48);
    Store();
    const V v = Ld(j);
    const uint32_t ga = G(a), gb = G(b);
    const P p = H(((0u - LdW(j + 16)) & (gb ^ ga)) ^ ga);
    const float f = Scalar(ctx, [=](auto& w) { return float(w.R(w.In(i48) * w.R(double(int32_t(step))))); });
    const V d = Mul(v, f);
    St(p + 16, Add(Add(Ld(p + 16), v), d));
    St(p + 64, Add(Ld(p + 64), d));
    Load();
    j += 32;
  }
  [[gnu::always_inline]] static V Rotate(const uint8_t* m, V v) {  // sub_824BCDA0
    return Madd(Ld(m + 32), El<2>(v), Madd(Ld(m + 16), El<1>(v), Mul(Ld(m), El<0>(v))));
  }
  // 28.
  [[gnu::always_inline]] void MoveCentres() {
    Store();
    const V va = Rotate(j, Ld(a + 32)), vb = Rotate(j + 48, Ld(b + 32)), sa = Rotate(j, Ld(a + 80)), sb = Rotate(j + 48, Ld(b + 80));
    St(a + 16, Add(Ld(a + 16), va));
    St(a + 64, Add(Ld(a + 64), sa));
    St(b + 16, Add(Ld(b + 16), vb));
    St(b + 64, Add(Ld(b + 64), sb));
    Load();
    j += 96;
  }

  [[gnu::noinline]] static void Call(PPCContext& ctx, uint8_t* base, PPCFunc* fn, uint32_t lr, const uint32_t (&arg)[5], uint32_t frame) {
    const uint64_t r1 = ctx.r1.u64;
    ctx.r1.u64 = frame;
    ctx.lr = lr;
    ctx.r3.u64 = arg[0], ctx.r4.u64 = arg[1], ctx.r5.u64 = arg[2], ctx.r6.u64 = arg[3], ctx.r7.u64 = arg[4];
    fn(ctx, base);
    ctx.r1.u64 = r1;
    ctx.fpscr.enableFlushModeUnconditional();
  }
  // 30, 31, 32.
  [[gnu::always_inline]] void Guest(PPCFunc* fn, uint32_t lr) {
    Store();
    const uint32_t arg[5] = {G(info), frame + 104, G(bodies), G(j), G(e)};
    Call(ctx, base, fn, lr, arg, frame);
    Load();
  }

  // One pass over the stream.
  [[gnu::always_inline]] void Run(P stream, P results) {
    j = stream;
    e = results;
    const uint32_t first = Type();
    if (first == 0) return;
    if (first == 2) {  // no bodies yet: two dummies in the frame
      a = H(frame + 688);
      b = H(frame + 560);
      const V z = Ld(H(kZeros));
      for (int i = 0; i < 128; i += 16) St(a + i, z), St(b + i, z);
      Load();
    } else {
      Bodies();
    }
    for (;;) {
      switch (Type()) {
        case 0: Store(); return;
        case 1:
          Store();
          Bodies();
          break;
        case 2: j += int32_t(LdW(j + 4)); break;
        case 3: j += 16; break;
        case 5: Linear<kFree, 5>(); break;
        case 6: Linear<kBoth, 6>(); break;
        case 7: LinearSoft(); break;
        case 8: LinearLimits(); break;
        case 9: LinearFriction(); break;
        case 10: LinearMotor(); break;
        case 11: Pulley(); break;
        case 12: Angular(); break;
        case 13: AngularLimits(); break;
        case 14: AngularFriction(); break;
        case 15: AngularMotor(); break;
        case 16: BallSocket(); break;
        case 17:
        case 18: Linear<kPull, 17>(); break;
        case 19:
        case 20: Linear<kPullMax, 19>(); break;
        case 21:
        case 22: ContactPair(); break;
        case 23: Friction2(); break;
        case 24: Friction3(); break;
        case 25: Rolling2(); break;
        case 26:
          Store();
          St(a + 48, Ld(j));
          St(b + 48, Ld(j + 16));
          Load();
          j += 32;
          break;
        case 27: SurfaceVelocity(); break;
        case 28: MoveCentres(); break;
        case 30: {
          Guest(sub_830BF760, 0x830C5B00);
          e += 4u * LdH(j);
          j += int32_t(LdW(j + 4));
          break;
        }
        case 31: {
          Guest(sub_830BFA20, 0x830C5B90);
          e += 12u * LdH(j);
          j += int32_t(LdW(j + 4));
          break;
        }
        case 32: {
          Guest(sub_830C0408, 0x830C5C28);
          e += 24u * LdH(j + 4);
          j += int32_t(LdW(j + 16));
          break;
        }
        default: return;
      }
    }
  }
  [[gnu::always_inline]] void Bodies() {
    a = bodies + 128u * LdH(j + 4);
    b = bodies + 128u * LdH(j + 6);
    j += 16;
    Load();
  }

  // The start velocities, rotation quaternions and sums.
  [[gnu::always_inline]] void Setup() {
    const V gravity = Ld(info + 16), half = Ld(H(kHalf));
    const P t = H(kTable);
    const V k16 = Ld(t + 16), k32 = Ld(t + 32), k256 = Ld(t + 256), k496 = Ld(t + 496);
    for (P p = bodies;; p += 128) {
      const uint32_t type = *p;
      if (type > 2) return;
      p[1] = 1;
      const V r0 = Ld(p + 64), r1 = Ld(p + 80), r2 = Ld(p + 96);
      const V x = Spl<0>(r0), y = Spl<1>(r1), z = Spl<2>(r2);
      const V tr = Madd(Perm<0, 2, 1, 3>(k496), z, Madd(k496, y, Madd(Perm<1, 0, 2, 3>(k496), x, k32)));
      const uint32x4_t xy = vcgtq_f32(x, y), zx = vcgtq_f32(z, x), yz = vcgtq_f32(y, z), neg = vcgeq_f32(k32, Spl<3>(tr));
      const V p1 = vzip1q_f32(vzip1q_f32(Spl<2>(r1), Spl<1>(r0)), vzip1q_f32(Spl<0>(r2), k16));  // (12, 20, 01, 0)
      const V p2 = vzip1q_f32(vzip1q_f32(Spl<1>(r2), Spl<0>(r1)), vzip1q_f32(Spl<2>(r0), k16));  // (21, 02, 10, 0)
      const V d = Sub(p1, p2), s = Add(p1, p2);
      const V f = Mul(RsqrtStep(Rsqrt(tr), Mul(tr, half), half), k256);
      const V qw = Mul(With<3>(d, tr), El<3>(f));
      const V qx = Mul(With<0>(With<3, 0>(Perm<3, 2, 1, 0>(s), d), tr), El<0>(f));
      const V qy = Mul(With<1>(With<3, 1>(Perm<2, 3, 0, 1>(s), d), tr), El<1>(f));
      const V qz = Mul(With<2>(With<3, 2>(Perm<1, 0, 3, 2>(s), d), tr), El<2>(f));
      V q = Sel(qw, qx, Andc(vandq_u32(xy, neg), zx));
      q = Sel(q, qy, Andc(vandq_u32(yz, neg), xy));
      q = Sel(q, qz, Andc(vandq_u32(zx, neg), yz));
      St(p + 96, q);
      St(p + 64, vdupq_n_f32(0.f));
      St(p + 80, vdupq_n_f32(0.f));
      if (type == 0) St(p + 16, Madd(gravity, LdF(p + 8), Ld(p + 16)));
    }
  }

  // The end of a step.
  [[gnu::always_inline]] void Integrate(bool last, float final_scale) {
    const V gravity = Ld(info + 16), k16 = Ld(H(kTable + 16)), reset = Ld(H(kReset)), max_speed = Ld(H(kMaxSpeed));
    const uint32x4_t abs = vreinterpretq_u32_f32(Ld(H(kAbs))), w = vreinterpretq_u32_f32(Ld(H(kWMask)));
    const float dt = LdF(info + 48);
    const V high = vdupq_n_f32(LdF(info));
    for (P p = bodies;; p += 128) {
      const uint32_t type = *p;
      if (type > 2) return;
      V lin = Ld(p + 16), ang = Ld(p + 32);
      if (type != 1) {
        const P c = info + uint32_t(LdW(p + 4) * 28u) + 100;
        const V al = Bits(lin, abs), aa = Bits(ang, abs);
        const V speed = Madd(aa, LdF(c + 4), Mul(al, LdF(c)));
        const uint32x4_t ok = vandq_u32(vandq_u32(vcgtq_f32(max_speed, al), vcgtq_f32(max_speed, aa)),
                                        vandq_u32(vceqq_f32(lin, lin), vceqq_f32(ang, ang)));
        if (!All(vorrq_u32(ok, w))) [[unlikely]] lin = ang = reset;
        if (All(vorrq_u32(vcgeq_f32(high, speed), w))) {
          if (All(vorrq_u32(vcgeq_f32(vdupq_n_f32(LdF(c + 12)), speed), w))) {
            lin = ang = vdupq_n_f32(0.f);
          } else {
            const float damp = LdF(c + 8);
            lin = Mul(lin, damp);
            ang = Mul(ang, damp);
          }
        }
      }
      V sum_l = Ld(p + 64), sum_a = Ld(p + 80);
      lin = Sub(lin, sum_l);
      ang = Sub(ang, sum_a);
      sum_l = Madd(lin, dt, sum_l);
      sum_a = Madd(ang, dt, sum_a);
      if (!last) {
        lin = Madd(type == 0 ? gravity : k16, LdF(p + 8), Add(lin, sum_l));
        ang = Add(ang, sum_a);
      } else {
        sum_l = Mul(sum_l, final_scale);
        sum_a = Mul(sum_a, final_scale);
      }
      St(p + 64, sum_l);
      St(p + 80, sum_a);
      St(p + 16, lin);
      St(p + 32, ang);
    }
  }
};

// Flush-to-zero is on in here (but for Slow and the guest calls).
[[gnu::noinline]] inline void Solve(PPCContext& ctx, uint8_t* base) {
  Solver s{ctx, base};
  s.frame = ctx.r1.u32 - kFrame;
  s.info = s.H(ctx.r3.u32);
  s.bodies = s.H(ctx.r5.u32);
  const P stream = s.H(ctx.r4.u32), results = s.H(ctx.r6.u32);
  s.zeros = LdF(s.H(kZeros));
  const float one = LdF(s.H(kOneF)), zero = LdF(s.H(kZeroF));
  s.one_f = one;
  s.Setup();
  const float i288 = LdF(s.info + 288), i64 = LdF(s.info + 64);
  const float final_scale = Scalar(ctx, [=](auto& w) { return float(w.R(w.In(i288) * w.In(i64))); });
  for (int32_t step = 0; step < int32_t(LdW(s.info + 276)); ++step) {
    int32_t micro = int32_t(LdW(s.info + 280));
    StW(s.H(s.frame + 104), uint32_t(step));
    s.micro = one;
    do {
      StF(s.H(s.frame + 108), s.micro);
      s.Run(stream, results);
      s.micro = zero;
      micro = int32_t(uint32_t(micro) - 1u);
    } while (micro > 0);
    s.Integrate(step == int32_t(LdW(s.info + 276) - 1u), final_scale);
  }
}

inline void RunSolve(PPCContext& ctx, uint8_t* base) {
  const auto w = [&](uint32_t a) { return LdW(native_fn::Host(base, a)); };
  const uint32_t z = w(kZeros);
  if (((ctx.r1.u32 | ctx.r3.u32 | ctx.r4.u32 | ctx.r5.u32) & 15) | (ctx.r6.u32 & 3) | (z ^ w(kZeros + 4)) | (z ^ w(kZeros + 8)) |
      (z ^ w(kZeros + 12))) [[unlikely]] {
    __imp__sub_830C33D0(ctx, base);
    return;
  }
  const uint32_t sp = ctx.r1.u32;
  StW(native_fn::Host(base, sp + 28), ctx.r4.u32);
  StW(native_fn::Host(base, sp + 44), ctx.r6.u32);
  if (*native_fn::Host(base, kKeyFlag) == 0) [[unlikely]] {
    const uint64_t r1 = ctx.r1.u64, r3 = ctx.r3.u64, r4 = ctx.r4.u64, r5 = ctx.r5.u64, r6 = ctx.r6.u64;
    ctx.fpscr.disableFlushMode();
    ctx.r1.u64 = sp - kFrame;
    ctx.r3.u64 = kKeyFlag;
    ctx.lr = 0x830C3424;
    sub_830D61C0(ctx, base);
    ctx.r1.u64 = r1, ctx.r3.u64 = r3, ctx.r4.u64 = r4, ctx.r5.u64 = r5, ctx.r6.u64 = r6;
    if (*native_fn::Host(base, kKeyFlag) == 0) {
      ctx.fpscr.disableFlushMode();
      ctx.r3.u64 = 0;
      return;
    }
  }
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  Solve(ctx, base);
  ctx.fpscr.disableFlushModeUnconditional();
  asm volatile("" ::: "memory");
  ctx.r3.u64 = 1;
}

// What one pass uses: the bytes of the stream and of the results, and the accumulators named by its headers.
struct Extent {
  uint32_t stream = 0, results = 0, bodies = 0;
};
// false when it is not a plain stream.
inline bool Extents(uint8_t* base, uint32_t s, Extent* x) {
  static constexpr uint8_t kSize[33] = {0,  16, 0,  16, 0,  48, 48, 64, 64, 64, 80, 64, 32, 48, 48, 64, 64,
                                        48, 48, 48, 48, 112, 112, 112, 144, 80, 32, 32, 96, 0,  0,  0,  0};
  const auto at = [&](uint32_t a) { return native_fn::Host(base, a); };
  const uint8_t* sizes = at(kSizes);
  uint32_t j = s, e = 0, far = 0;
  *x = {};
  if (at(s)[3] == 0) return true;
  for (int n = 0; n < 100000; ++n) {
    const uint8_t* p = at(j);
    const uint32_t t = n == 0 && p[3] != 2 ? 1 : p[3];
    if (t == 0) {
      x->stream = j + 4 - s;
      x->results = far;
      return true;
    }
    if (t == 4 || t == 29 || t > 32) return false;
    uint32_t size = kSize[t], results = 0, used = 0;
    switch (t) {
      case 2: size = LdW(p + 4); break;
      case 11: results = used = 4; break;
      case 16: results = used = 12; break;
      case 21: case 22: results = used = 8; break;
      case 23: results = used = 12; break;
      case 24: results = used = 16; break;
      case 30: size = LdW(p + 4), results = used = 4 * LdH(p); break;
      case 31: size = LdW(p + 4), results = used = 12 * LdH(p); break;
      case 32: size = LdW(p + 16), results = used = 24 * LdH(p + 4); break;
      case 1:
        for (uint32_t i : {LdH(p + 4), LdH(p + 6)}) if (i >= x->bodies) x->bodies = i + 1;
        break;
      case 3: case 26: case 27: case 28: break;
      default: results = 4u * sizes[t], used = 12; break;
    }
    if (int32_t(size) <= 0) return false;
    if (e + used > far) far = e + used;
    j += size;
    e += results;
    if (j - s > (4u << 20)) return false;
  }
  return false;
}

struct Spec {
  static constexpr const char* kName = "phys_solve_a";
  static constexpr uint32_t kGuest = 0x830C33D0;
  static constexpr uint32_t kRegs = native_fn::kR3;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_phys_solve_a)); }
  // Not the first call (the keycode check prints and sets a flag), nor a stream whose writes cannot be listed.
  static bool VerifyEligible(const PPCContext& ctx, uint8_t* base) {
    Extent x;
    return *native_fn::Host(base, kKeyFlag) != 0 && Extents(base, ctx.r4.u32, &x);
  }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    out.Add(ctx.r1.u32 + 28, 4);
    out.Add(ctx.r1.u32 + 44, 4);
    uint32_t n = 0;
    Extent x;
    while (n < 4096 && *native_fn::Host(base, ctx.r5.u32 + 128 * n) < 3) ++n;
    if (n == 4096 || !Extents(base, ctx.r4.u32, &x)) {
      out.overflow = true;
      return;
    }
    out.Add(ctx.r5.u32, 128 * (n > x.bodies ? n : x.bodies));
    out.Add(ctx.r4.u32, x.stream);  // the guest calls keep scratch in their commands
    out.Add(ctx.r6.u32, x.results);
  }
  static void Native(PPCContext& ctx, uint8_t* base) { RunSolve(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { RunSolve(ctx, base); }
};

}  // namespace ufc3::nf_phys_solve_a
