// ufc3 (2026-12-22): native version of the constraint builder of the fighters' physics (sub_830CD1A8), written from the UFC
// listing and its generated C++ (DEFINE_REX_FUNC(sub_830CD1A8)). It walks a constraint's list of "atoms" (u16 type at +0, 32
// types: the layout of Havok's constraint atoms) and turns each one into solver rows. The guest function has 3033 instructions;
// the fight profile (profiles/ufc3.afdo, by line) puts all but 4 of its 804 samples in the set-up and in the atoms below, so
// only those are native and every other list goes to the original.
//
// r3 = atoms, r4 = their size in bytes, r5 = Q (the query), r6 = pointer to the output pointer (advanced). No result register.
//   Q: +4 / +8 / +32 / +36 / +64 factors, +12 (float), +48 / +52 bodies A / B (+48 inverse masses, +64 / +80 / +96 axes),
//   +56 / +60 the bodies' transforms (4 vectors), +96 / +108 / +112 copied to the header, +100 the solver results (8 bytes a row).
//   Header (16 bytes): u8 +1 = 8, +3 = 1, u16 +4 / +6 = Q+108 / Q+112, u32 +8 / +12 = Q+100 / Q+96.
//   Atoms (basis A[4], B[4]: the transforms at the start):
//      0  go on at the next 16-byte boundary
//      2  A[i] = TA * local A[i], B[i] = TB * local B[i] (A[3], B[3] are points: + the translation)
//      3  the points alone
//      5  ball and socket: sub_830CA388 (kept as a guest call)
//     12  two angular rows of 32 bytes
//     14 / 15 / 16  one limited angular row of 48 bytes: hinge angle, cone / plane angle, twist angle (16 also updates a
//         float in the results); 16 bytes when it is off
//     17  friction rows (48 bytes each), 16 bytes when it is off
//     18, 19, 23  only when off (the motors and the stabilisation: never on in the profile)
//   A row: +0 = A's axes * n, +16 = B's axes * -n, +12 = factor / (dot3(row0^2 * mA + row1^2 * mB, weights) + eps), ...
//
// FP mode: scalar work with flush-to-zero off, VMX with it on, off at exit. Here there is one flush window for the whole list:
//   no VMX result depends on a scalar one but the scales of 15 / 16 (1 / length), which are the same in both modes where they
//   are used (sqrt and the reciprocal of a normal number; a denormal reciprocal is flushed by the multiply after it anyway).
//   So BuildRows does all the VMX work and keeps what the scalar part needs in Rec, then Finish does the scalar part in order.
//   Assumes the output, the results, the query, the bodies and the atoms do not overlap.
// Falls back to the original, before any store, for: another atom type (1 = the bridge's indirect call among them), an atom
//   above that is on, axis indices out of range, a second ball-and-socket atom, more than 32 atoms, r1 or Q not 16-byte aligned.
// Guest calls: sub_830CA388 with the original's r1, lr and r3, r10; r4 / r7 / r8 / r9 point to the originals of the stack copies
//   it would get (the same values); of the bases at r5 / r6 only +48, all it reads, is written. sub_824BF028 (atan2),
//   sub_830D1BE0 and sub_830D1D10 (rows) are inlined.
// Not reproduced (lean): the dead stack and the volatile registers left.
//
// Offline check (tools/equiv/equiv_phys_solve_b.cpp on the phone, 2026-12-22): 2 x 150,000 random lists (seeds 1, 2) of every
//   native atom, on and off, with specials and denormals: 0 words differing other than NaN vs NaN, non-volatile registers and FP
//   mode equal; 2 x 18,750 lists with one other atom: all to the original, nothing stored before. Speed (same harness, the lists
//   are a guess at the game's): ragdoll-like 1.7 -> 0.3 us without the ball and socket, about 2.0 -> 0.6 with it; hinge-like
//   1.24 -> 0.55 us; points + ball and socket 0.41 -> 0.41 us (all of it sub_830CA388).
//
// --ufc3_nf_phys_solve_b = off | verifylean | lean.

#pragma once

#include <arm_neon.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

#include "../native_fn.h"

REXCVAR_DECLARE(std::string, ufc3_nf_phys_solve_b);

REX_EXTERN(__imp__sub_830CD1A8);
REX_EXTERN(sub_830CA388);

namespace ufc3::nf_phys_solve_b {

using V = float32x4_t;  // PPC element e = lane e

constexpr uint32_t kFrame = 3536;
constexpr uint32_t kWeights = 0x82068180, kHalf = 0x820681F0, kSign = 0x820C94A0;  // vectors
constexpr uint32_t kBall9 = 0x82068400, kBall78 = 0x82068250;                      // vectors sub_830CA388 reads
constexpr uint32_t kNext = 0x821A17C0;                                             // bytes: +i+1, +i+2 = the next axes, times 16
constexpr uint32_t kTwistAdd = 0x821A17D0, kTwistMul = 0x821A17D8;                 // floats, by the atom's +5
constexpr uint32_t kEps = 0x8206B3E0, kAtanA = 0x8206B3DC, kAtanB = 0x8206B3D8, kAtanTop = 0x82000C00;
constexpr uint32_t kZero = 0x82139DDC, kOne = 0x8217AB68, kPi = 0x820012EC, kTwoPi = 0x820012F0, kMinCone = 0x821A17CC;
constexpr uint32_t kAngle = 0x82000E6C, kHalfF = 0x82001304, kTwistA = 0x82001308, kTwistB = 0x82002170;

inline uint8_t U8(uint8_t* base, uint32_t a) { return *native_fn::Host(base, a); }
inline uint16_t U16(uint8_t* base, uint32_t a) {
  uint16_t u;
  std::memcpy(&u, native_fn::Host(base, a), 2);
  return __builtin_bswap16(u);
}
inline uint32_t U32(uint8_t* base, uint32_t a) {
  uint32_t u;
  std::memcpy(&u, native_fn::Host(base, a), 4);
  return __builtin_bswap32(u);
}
inline float Fl(uint8_t* base, uint32_t a) { return __builtin_bit_cast(float, U32(base, a)); }
inline void Put8(uint8_t* base, uint32_t a, uint8_t v) { *native_fn::Host(base, a) = v; }
inline void Put16(uint8_t* base, uint32_t a, uint16_t v) {
  v = __builtin_bswap16(v);
  std::memcpy(native_fn::Host(base, a), &v, 2);
}
inline void Put32(uint8_t* base, uint32_t a, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(native_fn::Host(base, a), &v, 4);
}
inline void PutF(uint8_t* base, uint32_t a, float v) { Put32(base, a, __builtin_bit_cast(uint32_t, v)); }
inline V Ld(uint8_t* base, uint32_t a) {
  return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(native_fn::Host(base, a & ~15u))));
}
inline void St(uint8_t* base, uint32_t a, V v) {
  vst1q_u8(native_fn::Host(base, a & ~15u), vrev32q_u8(vreinterpretq_u8_f32(v)));
}
// fmadds / fnmsubs: the product of two floats is exact in a double, one rounding there and one to float.
inline float Fma(float a, float b, float c) { return float(std::fma(double(a), double(b), double(c))); }
inline float Nms(float a, float b, float c) { return float(-std::fma(double(a), double(b), -double(c))); }

inline V Yzx(V v) { return __builtin_shufflevector(v, v, 1, 2, 0, 3); }
inline V Zxy(V v) { return __builtin_shufflevector(v, v, 2, 0, 1, 3); }
inline float Dot3(V a, V b) { return vaddvq_f32(vsetq_lane_f32(0.f, vmulq_f32(a, b), 3)); }  // (x + y) + (z + 0)
// c0 * v.x + c1 * v.y + c2 * v.z, rounded after each step.
inline V Rot(const V* m, V v) {
  return vaddq_f32(vmulq_laneq_f32(m[2], v, 2), vaddq_f32(vmulq_laneq_f32(m[1], v, 1), vmulq_laneq_f32(m[0], v, 0)));
}
// a x b.
inline V Cross(V a, V b) { return vsubq_f32(vmulq_f32(Yzx(a), Zxy(b)), vmulq_f32(Zxy(a), Yzx(b))); }

struct Plan {
  int atoms = 0;
  bool ball = false;  // a ball-and-socket atom: sub_830CA388
  uint32_t out_size = 16;
};
constexpr int kMaxAtoms = 32;

// The atoms' sizes by type; 0: not native.
inline constexpr uint8_t kSize[32] = {0, 0, 144, 48, 0, 16, 0, 0, 0, 0, 0, 0, 4, 0, 16, 20, 20, 12, 20, 80, 0, 0, 0, 16};

// Reads the list without storing anything: false when any of it is for the original.
inline bool Scan(uint8_t* base, uint32_t p, uint32_t size, Plan& plan) {
  const uint32_t end = p + size;
  if (U32(base, kNext + 1) & 0xCFCFCFCF) return false;  // +1..+4, for axes 0..2
  int balls = 0;
  while (p < end) {
    uint32_t type = U16(base, p);
    if (type == 0) {
      const uint32_t q = (p + 15) & ~15u;
      if (q == p) return false;
      p = q;
      type = U16(base, p);  // (no end check here, as the original)
    }
    if (type > 31 || !kSize[type] || plan.atoms == kMaxAtoms) return false;
    switch (type) {
      case 5:
        if (balls++) return false;
        plan.ball = true;
        plan.out_size += U8(base, p + 2) == 1 ? 144 : 64;
        break;
      case 12:
        if (U8(base, p + 2) > 2) return false;
        plan.out_size += 64;
        break;
      case 14:
        if (U8(base, p + 3) > 2) return false;
        plan.out_size += 48;
        break;
      case 15:
      case 16:
        if ((U8(base, p + 3) | U8(base, p + 4)) > 3) return false;
        plan.out_size += 48;
        break;
      case 17:
        if (uint32_t(U8(base, p + 3)) + U8(base, p + 4) > 4) return false;
        plan.out_size += U8(base, p + 4) ? 48 * U8(base, p + 4) : 16;
        break;
      case 18:
        if (U8(base, p + 2) && U32(base, p + 16)) return false;
        plan.out_size += 16;
        break;
      case 19:
      case 23:
        if (U8(base, p + 2)) return false;
        plan.out_size += 16;
        break;
    }
    ++plan.atoms;
    p += kSize[type];
  }
  return true;
}

// What an atom leaves for the scalar part.
struct Rec {
  uint32_t type, atom, out, results;
  float dot[4];     // of each row: dot3(row0^2 * mA + row1^2 * mB, weights)
  float x, y, len;  // the angle's two sides (atan2 arguments), the length
  V a, b1, b2;      // type 12
};

// a == b as with flush-to-zero off.
inline bool SameFloat(uint32_t a, uint32_t b) {
  return a == b ? (a & 0x7FFFFFFFu) <= 0x7F800000u : ((a | b) & 0x7FFFFFFFu) == 0;
}

struct Rows {
  V axes_a[3], axes_b[3], mass_a, mass_b, weights, sign;
};
// The two vectors of an angular row about n; the row's dot.
inline float Row(uint8_t* base, uint32_t out, V n, const Rows& r) {
  const V neg = vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(n), vreinterpretq_u32_f32(r.sign)));
  const V a = Rot(r.axes_a, n), b = Rot(r.axes_b, neg);
  St(base, out, a);
  St(base, out + 16, b);
  return Dot3(vaddq_f32(vmulq_f32(vmulq_f32(a, a), r.mass_a), vmulq_f32(vmulq_f32(b, b), r.mass_b)), r.weights);
}
inline void OffRow(uint8_t* base, uint32_t& out, uint8_t count) {
  Put8(base, out + 3, 3);
  Put8(base, out + 4, count);
  out += 16;
}

// All the VMX work of the list, in one flush window. Returns the end of the output.
[[gnu::noinline]] inline uint32_t BuildRows(PPCContext& ctx, uint8_t* base, Rec* rec, int& count) {
  const uint32_t q = ctx.r5.u32;
  double eps = Fl(base, kEps), min_cone = Fl(base, kMinCone);
  float one = Fl(base, kOne);
  asm volatile("" : "+w"(eps), "+w"(min_cone), "+w"(one) : : "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(eps), "+w"(min_cone), "+w"(one) : : "memory");  // every load below stays below

  uint32_t p = ctx.r3.u32, results = U32(base, q + 100), out = U32(base, ctx.r6.u32) + 16;
  const uint32_t end = p + ctx.r4.u32, ta = U32(base, q + 56), tb = U32(base, q + 60);
  const uint32_t body_a = U32(base, q + 48), body_b = U32(base, q + 52);
  const V ma[4] = {Ld(base, ta), Ld(base, ta + 16), Ld(base, ta + 32), Ld(base, ta + 48)};
  const V mb[4] = {Ld(base, tb), Ld(base, tb + 16), Ld(base, tb + 32), Ld(base, tb + 48)};
  V a[4] = {ma[0], ma[1], ma[2], ma[3]}, b[4] = {mb[0], mb[1], mb[2], mb[3]};
  const Rows rows = {{Ld(base, body_a + 64), Ld(base, body_a + 80), Ld(base, body_a + 96)},
                     {Ld(base, body_b + 64), Ld(base, body_b + 80), Ld(base, body_b + 96)},
                     Ld(base, body_a + 48), Ld(base, body_b + 48), Ld(base, kWeights), Ld(base, kSign)};
  Rec* r = rec;
  while (p < end) {
    uint32_t type = U16(base, p);
    if (type == 0) {
      p = (p + 15) & ~15u;
      type = U16(base, p);
    }
    r->type = type;
    r->atom = p;
    r->out = out;
    r->results = results;
    switch (type) {
      case 2:
        for (int i = 0; i < 4; ++i) a[i] = Rot(ma, Ld(base, p + 16 + 16 * i));
        a[3] = vaddq_f32(a[3], ma[3]);
        for (int i = 0; i < 4; ++i) b[i] = Rot(mb, Ld(base, p + 80 + 16 * i));
        b[3] = vaddq_f32(b[3], mb[3]);
        break;
      case 3: {
        const auto point = [&](const V* m, V v) {
          const V t = vaddq_f32(vmulq_laneq_f32(m[1], v, 1), vaddq_f32(vmulq_laneq_f32(m[0], v, 0), m[3]));
          return vaddq_f32(vmulq_laneq_f32(m[2], v, 2), t);
        };
        a[3] = point(ma, Ld(base, p + 16));
        b[3] = point(mb, Ld(base, p + 32));
        break;
      }
      case 5:
        St(base, ctx.r1.u32 - kFrame + 528, a[3]);
        St(base, ctx.r1.u32 - kFrame + 464, b[3]);
        results += 24;
        out += U8(base, p + 2) == 1 ? 144 : 64;
        ++r;
        break;
      case 12: {
        const uint32_t i = U8(base, p + 2);
        r->a = a[i];
        r->b1 = b[U8(base, kNext + i + 1) >> 4];
        r->b2 = b[U8(base, kNext + i + 2) >> 4];
        const V neg = vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(r->b1), vreinterpretq_u32_f32(rows.sign)));
        r->dot[0] = Row(base, out, r->b2, rows);
        r->dot[1] = Row(base, out + 32, neg, rows);
        results += 16;
        out += 64;
        ++r;
        break;
      }
      case 14: {
        results += 8;
        if (!U8(base, p + 2)) {
          OffRow(base, out, 1);
          break;
        }
        const uint32_t i = U8(base, p + 3);
        const V v0 = b[i], v13 = b[U8(base, kNext + i + 2) >> 4], v8 = a[U8(base, kNext + i + 1) >> 4];
        r->y = Dot3(v13, v8);
        r->x = Dot3(Cross(v13, v0), v8);
        r->dot[0] = Row(base, out, a[i], rows);
        out += 48;
        ++r;
        break;
      }
      case 15: {
        const uint32_t i = U8(base, p + 3), j = U8(base, p + 4);
        const V sum = vaddq_f32(b[i], a[i]);
        const float l2 = Dot3(sum, sum), half = Fl(base, kHalf + 8);
        float s = 1.f / __builtin_sqrtf(l2);
        const float h = l2 * half;
        s = s * -(h * (s * s) - half) + s;
        s = s * -(h * (s * s) - half) + s;
        if (l2 == 0.f) s = 0.f;
        const float len = l2 * s;
        r->len = len;
        const V n = double(len) > min_cone ? vmulq_n_f32(sum, one / len) : b[i];
        const V c = Cross(n, b[j]);
        r->y = Dot3(c, a[j]);
        r->x = Dot3(Cross(c, n), a[j]);
        r->dot[0] = Row(base, out, n, rows);
        results += 8;
        out += 48;
        ++r;
        break;
      }
      case 16: {
        const V v0 = a[U8(base, p + 3)], v13 = b[U8(base, p + 4)];
        const V c = Cross(v0, v13);
        const float l2 = Dot3(c, c);
        results += 8;
        if (double(l2) < eps) {
          OffRow(base, out, 1);
          break;
        }
        r->len = __builtin_sqrtf(l2);
        r->x = Dot3(v0, v13);
        const float turn = Fl(base, kTwistMul + 4 - 4 * U8(base, p + 5));
        r->dot[0] = Row(base, out, vmulq_n_f32(vmulq_n_f32(c, one / r->len), turn), rows);
        out += 48;
        ++r;
        break;
      }
      case 17: {
        const uint32_t n = U8(base, p + 4);
        if (!U8(base, p + 2) || SameFloat(U32(base, p + 8), U32(base, kZero))) {
          OffRow(base, out, uint8_t(n));
        } else {
          for (uint32_t i = 0; i < n; ++i) r->dot[i] = Row(base, out + 48 * i, a[U8(base, p + 3) + i], rows);
          out += 48 * n;
          ++r;
        }
        results += 8 * n;
        break;
      }
      case 18:
        OffRow(base, out, 1);
        results += 8;
        break;
      case 19:
        OffRow(base, out, 3);
        results += 24;
        break;
      case 23: break;
    }
    p += kSize[type];
  }
  asm volatile("" ::: "memory");
  ctx.fpscr.disableFlushModeUnconditional();
  asm volatile("" ::: "memory");
  count = int(r - rec);
  return out;
}

struct Consts {
  float eps, zero, one, pi, two_pi, half, atan_a, atan_b;
};
// sub_824BF028: a polynomial atan2(y, x).
inline float Atan2(uint8_t* base, float y, float x, const Consts& k) {
  const float ay = std::fabs(y), ax = std::fabs(x);
  float r;
  if (!(ay > ax)) {
    const float t = ay / (ax + k.eps), t2 = t * t;
    r = Nms(t2 * t, k.atan_b, Nms(t2, k.atan_a, t));
  } else {
    const float t = ax / (ay + k.eps), t2 = t * t;
    r = Fl(base, kAtanTop) - Nms(t2 * t, k.atan_b, Nms(t2, k.atan_a, t));
  }
  if (x < k.zero) r = k.pi - r;
  return y < k.zero ? -r : r;
}
// The floats of a limited angular row.
inline void LimitRow(uint8_t* base, uint32_t out, uint32_t q, float dot, float lo, float hi, float mass, float angle, const Consts& k) {
  const float f = -Fl(base, q + 8);
  PutF(base, out + 12, mass / (dot + k.eps));
  PutF(base, out + 28, angle * f);
  PutF(base, out + 32, (lo * mass) * f);
  PutF(base, out + 36, (hi * mass) * f);
  PutF(base, out + 40, mass);
  Put8(base, out + 3, 13);
}

// The scalar work (flush off), and the ball-and-socket call at its place in the order.
inline void Finish(PPCContext& ctx, uint8_t* base, const Rec* rec, int count) {
  const uint32_t q = ctx.r5.u32, out_ptr = ctx.r6.u32;
  const Consts k = {Fl(base, kEps), Fl(base, kZero), Fl(base, kOne), Fl(base, kPi), Fl(base, kTwoPi), Fl(base, kHalfF), Fl(base, kAtanA), Fl(base, kAtanB)};
  for (const Rec* r = rec; r != rec + count; ++r) {
    const uint32_t p = r->atom, out = r->out, results = r->results;
    switch (r->type) {
      case 5: {
        const uint64_t r1 = ctx.r1.u64;
        const uint32_t frame = uint32_t(r1) - kFrame;
        Put32(base, out_ptr, out);
        ctx.r1.u64 = frame;
        ctx.r3.u64 = p;
        ctx.r4.u64 = q;
        ctx.r5.u64 = frame + 480;
        ctx.r6.u64 = frame + 416;
        ctx.r7.u64 = ctx.r8.u64 = kBall78;
        ctx.r9.u64 = kBall9;
        ctx.r10.u64 = out_ptr;
        ctx.lr = 0x830CD718;
        sub_830CA388(ctx, base);
        ctx.r1.u64 = r1;
        ctx.fpscr.disableFlushMode();
        asm volatile("" ::: "memory");
        break;
      }
      case 12: {
        const float factor = Fl(base, q + 36), scale = Fl(base, q + 32);
        const auto row = [&](uint32_t o, float dot, V perp) {
          PutF(base, o + 12, factor / (dot + k.eps));
          const float s = Fma(perp[2], r->a[2], perp[1] * r->a[1]);
          PutF(base, o + 28, float(-std::fma(double(r->a[0]), double(perp[0]), double(s))) * scale);
          Put8(base, o + 3, 12);
        };
        row(out, r->dot[0], r->b1);
        row(out + 32, r->dot[1], r->b2);
        break;
      }
      case 14: {
        const float mass = Fl(base, p + 12) * Fl(base, q + 64);
        float angle = Atan2(base, r->y, r->x, k);
        const float last = Fl(base, results + 4) * Fl(base, kAngle);
        while (last - angle > k.pi) angle = angle + k.two_pi;
        while (angle - last > k.pi) angle = angle - k.two_pi;
        LimitRow(base, out, q, r->dot[0], Fl(base, p + 4), Fl(base, p + 8), mass, angle, k);
        break;
      }
      case 15: {
        const float len = double(r->len) > double(Fl(base, kMinCone)) ? r->len * k.half : k.zero;
        const float mass = ((Fl(base, p + 16) * len) * len) * Fl(base, q + 64);
        LimitRow(base, out, q, r->dot[0], Fl(base, p + 8), Fl(base, p + 12), mass, Atan2(base, r->y, r->x, k), k);
        break;
      }
      case 16: {
        const uint32_t i = 4 * U8(base, p + 5), at = U8(base, p + 6);
        float angle = Fma(Atan2(base, r->len, r->x, k), Fl(base, kTwistMul + i), Fl(base, kTwistAdd + i));
        const float mass = Fl(base, p + 16) * Fl(base, q + 64);
        const float lo = Fl(base, p + 8), hi = Fl(base, p + 12);
        if (at > 1) {
          const float f11 = Fl(base, q + 12) * k.half;
          const float f10 = Fl(base, results + at);
          const float f9 = f10 * Fl(base, kTwistB);
          const float f12 = -Fl(base, results + 4);
          const float f7 = angle - f10;
          const float f13 = f12 - f7;
          const float f5 = f9 - f11 >= 0.f ? f9 : f11;
          const float f2 = Fma(f5, Fl(base, kTwistA), f11) * k.half;
          float left = f10 - f5;
          angle = f5 + f7;
          if (-f13 > f2 && !(f12 == k.zero)) {
            left = left - f13;
            angle = f13 + angle;
          }
          PutF(base, results + at, left - k.eps >= 0.f ? left : k.eps);
        }
        LimitRow(base, out, q, r->dot[0], lo, hi, mass, angle, k);
        break;
      }
      case 17: {
        const float bound = Fl(base, p + 8) * Fl(base, q + 4), scale = Fl(base, q + 8);
        const uint32_t n = U8(base, p + 4);
        for (uint32_t i = 0; i < n; ++i) {
          const uint32_t o = out + 48 * i;
          PutF(base, o + 12, k.one / (r->dot[i] + k.eps));
          PutF(base, o + 28, Fl(base, results + 4 + 8 * i) * scale);
          PutF(base, o + 32, bound);
          Put8(base, o + 3, 14);
        }
        break;
      }
    }
  }
}

inline bool Takes(const PPCContext& ctx, uint8_t* base, Plan& plan) {
  return !((ctx.r1.u32 | ctx.r5.u32) & 15) && Scan(base, ctx.r3.u32, ctx.r4.u32, plan);
}

inline void Run(PPCContext& ctx, uint8_t* base) {
  Plan plan;
  if (!Takes(ctx, base, plan)) {
    __imp__sub_830CD1A8(ctx, base);
    return;
  }
  ctx.fpscr.disableFlushMode();
  const uint32_t q = ctx.r5.u32, out_ptr = ctx.r6.u32, head = U32(base, out_ptr);
  const uint32_t w108 = U32(base, q + 108), w112 = U32(base, q + 112), results = U32(base, q + 100), w96 = U32(base, q + 96);
  Put8(base, head + 3, 1);
  Put16(base, head + 4, uint16_t(w108));
  Put16(base, head + 6, uint16_t(w112));
  Put32(base, head + 8, results);
  Put32(base, head + 12, w96);
  Put8(base, head + 1, 8);
  uint32_t out = head + 16;
  if (ctx.r3.u32 < ctx.r3.u32 + ctx.r4.u32) {
    Rec rec[kMaxAtoms];
    int count;
    out = BuildRows(ctx, base, rec, count);
    Finish(ctx, base, rec, count);
  }
  Put32(base, out_ptr, out);
}

struct Spec {
  static constexpr const char* kName = "phys_solve_b";
  static constexpr uint32_t kGuest = 0x830CD1A8;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_phys_solve_b)); }
  // The original's other atoms call back into the game; Q+104 points to a counter shared between threads that only
  // sub_830CA388 (the ball-and-socket atom) adds to: those lists are not verified (2026-12-22:
  // with every list that has the counter left out, run ufc3_021 verified none).
  static bool VerifyEligible(const PPCContext& ctx, uint8_t* base) {
    Plan plan;
    const bool takes = Takes(ctx, base, plan), counted = takes && plan.ball && U32(base, ctx.r5.u32 + 104) != 0;
    static std::atomic<uint32_t> lists{0}, original{0}, skipped{0};  // (verify mode only)
    original.fetch_add(!takes, std::memory_order_relaxed), skipped.fetch_add(counted, std::memory_order_relaxed);
    if ((lists.fetch_add(1, std::memory_order_relaxed) + 1) % 4096 == 0) {
      REXLOG_INFO("[ufc3][nf] phys_solve_b lists {}: {} to the original, {} native but not verified (shared counter)", lists.load(), original.load(), skipped.load());
    }
    return takes && !counted;
  }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    Plan plan;
    if (!Takes(ctx, base, plan)) return;
    out.Add(ctx.r6.u32, 4);
    out.Add(U32(base, ctx.r6.u32), plan.out_size);
    out.Add(U32(base, ctx.r5.u32 + 100), 24 * uint32_t(plan.atoms) + 256);  // type 16: one float at results + 2..255
  }
  static void Native(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
};

}  // namespace ufc3::nf_phys_solve_b
