// ufc3 (2026-12-21): a native version of sub_822376C8, the blended animation sampler (2.23% of the fight's samples on
// CInstanceThread, self time): the keyframe of a compressed clip, as sub_82236550 samples it (nf/anim_sample.h), blended into the
// matrices already in the output by a weight. Written from the UFC listing and its generated C++ (DEFINE_REX_FUNC(sub_822376C8)).
//
// Arguments: r3 = the clip (C), f1 = the time, f2 = the weight w, r5 = the output matrices (64 bytes each, read and rewritten),
// r6 = the count of the bone-list path, r7 = the base pose (80-byte records), r8 = a bone list (int32) or 0.
//   FP mode: flush-to-zero off at entry (the prologue's FP register save), early return included.
//   The keyframe, the records, the three angles (sp+80) and the translation (sp+176) as in nf/anim_sample.h, sp = r1 - 992, with
//   two differences in path B: the translation record is C+704 + 16 * (the STEP's halfword C+502+4j (+ key unless flag 1)).
//   Each bone: the sampled matrix (nf_euler_mat4::RunAt) into sp+592; then
//     q0 = quaternion of the output matrix's 3x3 part, q1 = that of the sampled one (trace path or largest-diagonal path, the
//          latter's next-axis table read from guest memory: 0x8326BE7C / 0x8326BE88 in path A, 0x8326BE64 / 0x8326BE70 in B);
//     q = sub_827A4488(q0, q1, w) (the guest's own code: a vector slerp), back to a 3x3 rotation;
//     translation = old * float(1 - w) + new * float(w) as VMX vectors (flush-to-zero on, as the generated code runs vmulfp /
//          vaddfp), the fourth word 1.0; the rotation rows' fourth words 0.
//   Path A (r8 == 0): bones i = 0 .. s32 C+736 (re-read after every bone); path B (r8 != 0, r6 > 0): r6 steps, bone b = s32 r8[j],
//   0 < b < r6, else the step is skipped (its output matrix untouched).
// Falls back to the original (__imp__) when r1 is not 16-byte aligned or a next-axis table word is above 2 (neither happens in the
// game: the vector loads and the 3x3 indexing then reach outside what this version models).
// Not reproduced (lean): the non-volatile registers' save / restore bytes in the dead stack, the stack copies the original makes
// (integer conversions, the matrices, the vectors), and the volatile registers it leaves.
//
// --ufc3_nf_anim_blend = off | verifylean | lean (default verifylean until a full run shows 0 mismatching calls).

#pragma once

#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <simde/x86/sse2.h>

#include "../native_fn.h"
#include "anim_sample.h"
#include "euler_mat4.h"

REXCVAR_DECLARE(std::string, ufc3_nf_anim_blend);

REX_EXTERN(__imp__sub_822376C8);
REX_EXTERN(sub_827A4488);

namespace ufc3::nf_anim_blend {

using nf_anim_sample::K;
using nf_anim_sample::S16;
using nf_anim_sample::U32;
using nf_anim_sample::U8;
using nf_euler_mat4::LoadF;
using nf_euler_mat4::StoreF;

constexpr uint32_t kHalf = 0x82000000u + 4868u, kTwo = 0x82000000u + 4872u;
constexpr uint32_t kTables = 0x83270000u - 16796u;  // 4 x 3 words: B old, B new, A old, A new
constexpr uint32_t kFrame = 992;

inline double F(double d) { return double(float(d)); }
inline float Bits(uint32_t be) {  // a big-endian guest word as a float, bits untouched
  const uint32_t u = __builtin_bswap32(be);
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}
inline uint32_t Raw(uint8_t* base, uint32_t a) {
  uint32_t u;
  std::memcpy(&u, native_fn::Host(base, a), 4);
  return u;
}
inline void PutRaw(uint8_t* base, uint32_t a, float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  u = __builtin_bswap32(u);
  std::memcpy(native_fn::Host(base, a), &u, 4);
}

struct Kb {
  K k;
  double zero, one, half, two;
  uint32_t table[12];
};

// The 3x3 part of the 64-byte matrix at a (lfs of each word) to a quaternion (x y z w) at q, which holds (0 0 0 1) already.
// new_order: the sampled matrix's trace is summed m00 + m11 + m22, the output matrix's m22 + m11 + m00.
inline void ToQuat(uint8_t* base, const Kb& k, uint32_t a, bool new_order, const uint32_t* table, uint32_t q) {
  double m[16];
  for (int e = 0; e < 16; ++e) m[e] = double(Bits(Raw(base, a + 4 * e)));
  const double tr = new_order ? F(F(m[0] + m[5]) + m[10]) : F(F(m[10] + m[5]) + m[0]);
  if (tr > k.zero) {
    const double r = F(std::sqrt(F(tr + k.one)));
    const double inv = F(k.half / r);
    const double x = F(m[6] - m[9]), y = F(m[8] - m[2]), z = F(m[1] - m[4]);
    StoreF(base, q + 12, F(r * k.half));
    StoreF(base, q, F(x * inv));
    StoreF(base, q + 4, F(y * inv));
    StoreF(base, q + 8, F(z * inv));
    return;
  }
  uint32_t i = m[5] > m[0] ? 1 : 0;
  if (m[10] > m[5 * i]) i = 2;
  const uint32_t j = table[i], n = table[j];
  const double jn = F(m[4 * j + n] - m[4 * n + j]);
  const double d = F(m[5 * i] - F(m[5 * n] + m[5 * j]));
  const double ij = F(m[4 * j + i] + m[4 * i + j]);
  const double in = F(m[4 * n + i] + m[4 * i + n]);
  const double r = F(std::sqrt(F(d + k.one)));
  const double inv = F(k.half / r);
  StoreF(base, q + 4 * i, F(r * k.half));
  StoreF(base, q + 12, F(jn * inv));
  StoreF(base, q + 4 * j, F(ij * inv));
  StoreF(base, q + 4 * n, F(in * inv));
}

// The translation blend, as the generated code runs vmulfp128 / vaddfp128: flush-to-zero on around the vector operations only.
// Out of line so that no scalar operation of the caller can be scheduled inside the flush window.
[[gnu::noinline]] inline void Blend(PPCContext& ctx, const float* nw, const float* old, float w, float ow, float* sum) {
  simde__m128 a = simde_mm_loadu_ps(nw), b = simde_mm_set1_ps(w), c = simde_mm_loadu_ps(old), d = simde_mm_set1_ps(ow);
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(a), "+w"(b), "+w"(c), "+w"(d));
  simde__m128 pn = simde_mm_mul_ps(a, b);
  simde__m128 po = simde_mm_mul_ps(c, d);
  simde__m128 s = simde_mm_add_ps(po, pn);
  asm volatile("" : "+w"(s));
  ctx.fpscr.disableFlushModeUnconditional();
  simde_mm_storeu_ps(sum, s);
}

// One bone, once its angles (sp+80) and translation (sp+176) are in the frame: tables = the path's two next-axis tables,
// q0 / q1 / qr = the path's quaternion slots in the frame.
inline void Bone(PPCContext& ctx, uint8_t* base, const Kb& k, uint32_t out, uint32_t sp, const uint32_t* tables, uint32_t q0,
                 uint32_t q1, uint32_t qr, double w, float wf, float owf) {
  nf_euler_mat4::RunAt(base, sp + 80, sp + 176, sp + 592);
  const uint32_t o = out + 48;
  const float old[4] = {Bits(Raw(base, o)), Bits(Raw(base, o + 4)), Bits(Raw(base, o + 8)), Bits(Raw(base, o + 12))};
  for (uint32_t s : {q0, q1, qr}) {
    StoreF(base, s, k.zero);
    StoreF(base, s + 4, k.zero);
    StoreF(base, s + 8, k.zero);
    StoreF(base, s + 12, k.one);
  }
  ToQuat(base, k, out, false, tables, q0);
  ToQuat(base, k, sp + 592, true, tables + 3, q1);
  // The slerp: the guest's own function, on a frame below this one's.
  const uint32_t r1 = ctx.r1.u32;
  ctx.r1.u64 = sp;
  ctx.r3.u64 = qr;
  ctx.r4.u64 = q0;
  ctx.r5.u64 = q1;
  ctx.f1.f64 = w;
  sub_827A4488(ctx, base);
  ctx.r1.u64 = r1;
  // The slerp returns with flush-to-zero on (its vector code); the original's next lfs turns it off again before the rotation.
  ctx.fpscr.disableFlushMode();
  const double x = LoadF(base, qr), y = LoadF(base, qr + 4), z = LoadF(base, qr + 8), qw = LoadF(base, qr + 12);
  const double xx2 = F(F(x * x) * k.two), yy2 = F(F(y * y) * k.two), zx2 = F(F(z * x) * k.two), zz2 = F(F(z * z) * k.two);
  const double zy2 = F(F(z * y) * k.two), yx2 = F(F(y * x) * k.two), w2 = F(qw * k.two);
  const double w2x = F(w2 * x), w2y = F(w2 * y), w2z = F(w2 * z);
  const float nw[4] = {Bits(Raw(base, sp + 176)), Bits(Raw(base, sp + 180)), Bits(Raw(base, sp + 184)), float(k.zero)};
  float t[4];
  Blend(ctx, nw, old, wf, owf, t);
  // Row by row as the original leaves them (its store order differs; nothing reads the matrix in between).
  StoreF(base, out + 0, F(k.one - F(zz2 + yy2)));
  StoreF(base, out + 4, F(w2z + yx2));
  StoreF(base, out + 8, F(zx2 - w2y));
  StoreF(base, out + 12, k.zero);
  StoreF(base, out + 16, F(yx2 - w2z));
  StoreF(base, out + 20, F(k.one - F(zz2 + xx2)));
  StoreF(base, out + 24, F(w2x + zy2));
  StoreF(base, out + 28, k.zero);
  StoreF(base, out + 32, F(w2y + zx2));
  StoreF(base, out + 36, F(zy2 - w2x));
  StoreF(base, out + 40, F(k.one - F(yy2 + xx2)));
  StoreF(base, out + 44, k.zero);
  PutRaw(base, o, t[0]);
  PutRaw(base, o + 4, t[1]);
  PutRaw(base, o + 8, t[2]);
  StoreF(base, o + 12, k.one);
}

// false: not run (the caller runs the original instead); nothing was written.
inline bool Run(PPCContext& ctx, uint8_t* base) {
  // The prologue's __savefpr_20 (stfd) turns flush-to-zero off before anything else, early return included.
  ctx.fpscr.disableFlushMode();
  if (ctx.r1.u32 & 15) return false;
  Kb k;
  for (int e = 0; e < 12; ++e) {
    k.table[e] = U32(base, kTables + 4 * e);
    if (k.table[e] > 2) return false;
  }
  const uint32_t c = ctx.r3.u32;
  const int32_t frames = int32_t(U32(base, c + 728));
  if (frames <= 0) return true;
  const double t = nf_euler_mat4::Muls(LoadF(base, c + 744), ctx.f1.f64);
  const int64_t ti = std::isnan(t) ? int64_t(0x80000000U)
                     : (t >= double(INT_MAX)) ? INT_MAX
                                              : simde_mm_cvttsd_si32(simde_mm_load_sd(&t));
  uint32_t kf = uint32_t(uint64_t(ti));
  if (!(int32_t(kf) < frames)) kf = uint32_t(frames - 1);
  const uint32_t sub = kf & 3, key = uint32_t(int32_t(kf) >> 2);
  const uint32_t sp = ctx.r1.u32 - kFrame;
  uint32_t out = ctx.r5.u32;
  const uint32_t pose = ctx.r7.u32, list = ctx.r8.u32;
  const int32_t count = int32_t(ctx.r6.u32);
  const double w = ctx.f2.f64;
  k.zero = LoadF(base, nf_euler_mat4::kZero);
  k.one = LoadF(base, nf_euler_mat4::kOne);
  const float wf = float(w), owf = float(k.one - w);
  using namespace nf_anim_sample;

  if (list == 0) {
    if (int32_t(U32(base, c + 736)) <= 0) return true;
    k.k = K{LoadF(base, kK25), LoadF(base, kK26), LoadF(base, kK27), LoadF(base, kK28),
            LoadF(base, kK29), LoadF(base, kK30), LoadF(base, kK31)};
    k.half = LoadF(base, kHalf);
    k.two = LoadF(base, kTwo);
    for (uint32_t i = 0;; ++i) {
      const uint32_t h = S16(base, c + 500 + 4 * i);
      uint32_t idx = h;
      if (U8(base, c + 2 * i) != 1) idx = U8(base, U32(base, c + 716) + U32(base, c + 732) * i + key) + h;
      Rotation(base, k.k, U32(base, c + 700) + (idx << 4), sub, sp);
      const uint32_t h2 = S16(base, c + 502 + 4 * i);
      const uint32_t idx2 = U8(base, c + 2 * i + 1) == 1 ? h2 : key + h2;
      Translation(base, k.k, U32(base, c + 704) + (idx2 << 4), sub, pose + 16 + 80 * i, sp + 176);
      Bone(ctx, base, k, out, sp, k.table + 6, sp + 128, sp + 112, sp + 272, w, wf, owf);
      out += 64;
      if (!(int32_t(i + 1) < int32_t(U32(base, c + 736)))) break;
    }
    return true;
  }
  if (count <= 0) return true;
  k.k = K{LoadF(base, kK25), LoadF(base, kK26), LoadF(base, kK27), LoadF(base, kK28),
          LoadF(base, kK29), LoadF(base, kK30), LoadF(base, kK31)};
  k.half = LoadF(base, kHalf);
  k.two = LoadF(base, kTwo);
  for (uint32_t j = 0; j < uint32_t(count); ++j, out += 64) {
    const int32_t b = int32_t(U32(base, list + 4 * j));
    if (b <= 0 || b >= count) continue;
    const uint32_t ub = uint32_t(b);
    uint32_t idx;
    if (U8(base, c + 2 * ub) == 1) {
      idx = S16(base, c + 500 + 4 * j);
    } else {
      idx = U8(base, U32(base, c + 716) + U32(base, c + 732) * ub + key) + S16(base, c + 4 * (ub + 125));
    }
    Rotation(base, k.k, U32(base, c + 700) + (idx << 4), sub, sp);
    const uint32_t h2 = S16(base, c + 502 + 4 * j);
    const uint32_t idx2 = U8(base, c + 2 * ub + 1) == 1 ? h2 : key + h2;
    Translation(base, k.k, U32(base, c + 704) + (idx2 << 4), sub, pose + 80 * ub + 16, sp + 176);
    Bone(ctx, base, k, out, sp, k.table, sp + 144, sp + 160, sp + 288, w, wf, owf);
  }
  return true;
}

struct Spec {
  static constexpr const char* kName = "anim_blend";
  static constexpr uint32_t kGuest = 0x822376C8;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_anim_blend)); }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    // The output matrices: path A one per bone (the count as read before the call), path B one per step.
    const int32_t n = ctx.r8.u32 ? int32_t(ctx.r6.u32) : int32_t(U32(base, ctx.r3.u32 + 736));
    if (n > 0 && n < 4096) out.Add(ctx.r5.u32, 64u * uint32_t(n));
    else if (n >= 4096) out.overflow = true;
  }
  static void Native(PPCContext& ctx, uint8_t* base) {
    if (!Run(ctx, base)) __imp__sub_822376C8(ctx, base);
  }
  static void Lean(PPCContext& ctx, uint8_t* base) { Native(ctx, base); }
};

}  // namespace ufc3::nf_anim_blend
