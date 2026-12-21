// ufc3 (2026-12-21): a native version of sub_82236550, the animation sampler: one keyframe of a compressed clip -> one 4x4
// matrix per bone (1.32% of the fight's samples on CInstanceThread, self time; the matrices themselves come from
// sub_82235F58, nf/euler_mat4.h). Written from the UFC listing and its generated C++ (DEFINE_REX_FUNC(sub_82236550)).
//
// Arguments: r3 = the clip (C), f1 = the time, r5 = the output matrices (64 bytes each, one per loop step), r6 = the count of the
// bone-list path, r7 = the base pose (80-byte records, translation x y z floats at +16), r8 = a bone list (int32) or 0.
//   FP mode: flush-to-zero off at entry (the prologue's FP register save), whatever path follows.
//   frames = s32 C+728; frames <= 0: return.
//   k = low word of fctiwz(float(F(C+744) * f1)) (NaN -> 0x80000000, saturating), capped to frames - 1 (signed compare);
//   sub = k & 3 (the sub-key inside a 16-byte key record), key = k >> 2 (arithmetic).
//   A key record (16 bytes): x0 at +0, x at +1+sub, y0 +5, y +6+sub, z0 +10, z +11+sub (signed bytes), scale at +15 (unsigned).
//   Rotation of a record:   s = float(scale * K27); m = float(s * K28)
//     X = float(fma(x, m, float(x0 * K28))), likewise Y, Z; each then wrapped: while (v > K30) v = float(v - K31);
//     while (v < K29) v = float(v + K31) (NaN skips both).
//   Translation of a record: s = float(float(scale * K27) * K25)
//     T = base + float(fma(t, s, float(t0 * K26))) per axis (fadds, float).
//   The rotation record: C+700 + 16 * (h (+ a byte from the key table C+716 + C+732 * bone + key, unless the bone's flag byte
//   is 1)), h a signed halfword per bone; the translation record: path A C+704 + 16 * (h2 (+ key unless flag 1));
//   path B the word at C + 8 * (bone + 13) (+ 16 * key unless flag 1). The flag bytes: C + 2 * bone (rotation), +1 (translation).
//   Path A (r8 == 0): bones i = 0 .. s32 C+736 (re-read after every bone, as the original does), base record r7 + 16 + 80 i,
//     halfwords C+500+4i / C+502+4i.
//   Path B (r8 != 0, r6 > 0): r6 steps j; bone b = s32 r8[j]; 0 < b < r6, else the step is skipped (its output slot too);
//     rotation halfword: flag 1 -> C+500+4j (the STEP's, as the original reads it), else C+500+4b; base record r7 + 16 + 80 b.
//   Each bone: the three angles at sp+80 and the translation at sp+208 of its own frame (sp = r1 - 416), then the matrix
//   (nf_euler_mat4::RunAt, the same code the hooked sub_82235F58 runs) into r5 + 64 * step.
// The constants K25..K31 (0x820012E8..0x82001300) are read from guest memory on every call, as the original does.
// Not reproduced (lean): the non-volatile registers' save / restore bytes in the dead stack, the stack copies the original
// makes of the integer conversions and of the base record, and the volatile registers it leaves.
//
// Offline check (a plain binary on the phone, the generated original side by side, 2026-12-21): 6,000 random clips (both paths,
// invalid bone indices, early returns, NaN / denormal constants and times), 0 mismatching bytes, FP mode equal.
//
// --ufc3_nf_anim_sample = off | verifylean | lean (default verifylean until a full run shows 0 mismatching calls).

#pragma once

#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <simde/x86/sse2.h>

#include "../native_fn.h"
#include "euler_mat4.h"

REXCVAR_DECLARE(std::string, ufc3_nf_anim_sample);

namespace ufc3::nf_anim_sample {

using nf_euler_mat4::LoadF;
using nf_euler_mat4::Muls;
using nf_euler_mat4::StoreF;

constexpr uint32_t kK28 = 0x82000000u + 4840u, kK30 = 0x82000000u + 4844u, kK31 = 0x82000000u + 4848u,
                   kK29 = 0x82000000u + 4852u, kK26 = 0x82000000u + 4856u, kK27 = 0x82000000u + 4860u,
                   kK25 = 0x82000000u + 4864u;
constexpr uint32_t kFrame = 416;

inline uint32_t U8(uint8_t* base, uint32_t a) { return *native_fn::Host(base, a); }
inline double S8(uint8_t* base, uint32_t a) { return double(int64_t(int8_t(*native_fn::Host(base, a)))); }  // extsb + fcfid
inline uint32_t S16(uint8_t* base, uint32_t a) {
  uint16_t v;
  std::memcpy(&v, native_fn::Host(base, a), 2);
  return uint32_t(int32_t(int16_t(__builtin_bswap16(v))));
}
inline uint32_t U32(uint8_t* base, uint32_t a) {
  uint32_t v;
  std::memcpy(&v, native_fn::Host(base, a), 4);
  return __builtin_bswap32(v);
}
inline double Frsp(double d) { return double(float(d)); }
inline double Fmas(double a, double b, double c) { return double(float(std::fma(a, b, c))); }
inline double Wrap(double v, double hi, double lo, double period) {
  while (v > hi) v = double(float(v - period));
  while (v < lo) v = double(float(v + period));
  return v;
}

struct K {
  double k25, k26, k27, k28, k29, k30, k31;
};

// The three angles of a rotation record into the frame at sp + 80.
inline void Rotation(uint8_t* base, const K& k, uint32_t rec, uint32_t sub, uint32_t sp) {
  const double x0 = Frsp(S8(base, rec)), x = Frsp(S8(base, rec + 1 + sub));
  const double y0 = Frsp(S8(base, rec + 5)), y = Frsp(S8(base, rec + 6 + sub));
  const double z0 = Frsp(S8(base, rec + 10)), z = Frsp(S8(base, rec + 11 + sub));
  const double s = Frsp(double(int64_t(U8(base, rec + 15))));
  const double m = Muls(Muls(s, k.k27), k.k28);
  const double vx = Fmas(x, m, Muls(x0, k.k28));
  const double vy = Fmas(y, m, Muls(y0, k.k28));
  const double vz = Fmas(z, m, Muls(z0, k.k28));
  StoreF(base, sp + 80, Wrap(vx, k.k30, k.k29, k.k31));
  StoreF(base, sp + 84, Wrap(vy, k.k30, k.k29, k.k31));
  StoreF(base, sp + 88, Wrap(vz, k.k30, k.k29, k.k31));
}
// The translation of a record plus the base pose's (at pose + 0 / 4 / 8) into dst (here the frame's sp + 208).
inline void Translation(uint8_t* base, const K& k, uint32_t rec, uint32_t sub, uint32_t pose, uint32_t dst) {
  const double x0 = Frsp(S8(base, rec)), x = Frsp(S8(base, rec + 1 + sub));
  const double y0 = Frsp(S8(base, rec + 5)), y = Frsp(S8(base, rec + 6 + sub));
  const double z0 = Frsp(S8(base, rec + 10)), z = Frsp(S8(base, rec + 11 + sub));
  const double s = Frsp(double(int64_t(U8(base, rec + 15))));
  const double m = Muls(Muls(s, k.k27), k.k25);
  const double px = LoadF(base, pose), py = LoadF(base, pose + 4), pz = LoadF(base, pose + 8);
  const double ty = Fmas(y, m, Muls(y0, k.k26));
  const double tx = Fmas(x, m, Muls(x0, k.k26));
  const double tz = Fmas(z, m, Muls(z0, k.k26));
  StoreF(base, dst + 4, double(float(py + ty)));
  StoreF(base, dst, double(float(px + tx)));
  StoreF(base, dst + 8, double(float(pz + tz)));
}

inline void Run(PPCContext& ctx, uint8_t* base) {
  // The prologue's __savefpr_25 (stfd) turns flush-to-zero off before anything else, early return included.
  ctx.fpscr.disableFlushMode();
  const uint32_t c = ctx.r3.u32;
  const int32_t frames = int32_t(U32(base, c + 728));
  if (frames <= 0) return;
  const double t = Muls(LoadF(base, c + 744), ctx.f1.f64);
  // fctiwz as the generated code does it, then the low word (lwz of the stored doubleword's second word).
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

  if (list == 0) {
    if (int32_t(U32(base, c + 736)) <= 0) return;
    const K k{LoadF(base, kK25), LoadF(base, kK26), LoadF(base, kK27), LoadF(base, kK28),
              LoadF(base, kK29), LoadF(base, kK30), LoadF(base, kK31)};
    for (uint32_t i = 0;; ++i) {
      const uint32_t h = S16(base, c + 500 + 4 * i);
      uint32_t idx = h;
      if (U8(base, c + 2 * i) != 1) idx = U8(base, U32(base, c + 716) + U32(base, c + 732) * i + key) + h;
      Rotation(base, k, U32(base, c + 700) + (idx << 4), sub, sp);
      const uint32_t h2 = S16(base, c + 502 + 4 * i);
      const uint32_t idx2 = U8(base, c + 2 * i + 1) == 1 ? h2 : key + h2;
      Translation(base, k, U32(base, c + 704) + (idx2 << 4), sub, pose + 16 + 80 * i, sp + 208);
      nf_euler_mat4::RunAt(base, sp + 80, sp + 208, out);
      out += 64;
      if (!(int32_t(i + 1) < int32_t(U32(base, c + 736)))) break;
    }
    return;
  }
  if (count <= 0) return;
  const K k{LoadF(base, kK25), LoadF(base, kK26), LoadF(base, kK27), LoadF(base, kK28),
            LoadF(base, kK29), LoadF(base, kK30), LoadF(base, kK31)};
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
    Rotation(base, k, U32(base, c + 700) + (idx << 4), sub, sp);
    uint32_t rec2 = U32(base, c + 8 * (ub + 13));
    if (U8(base, c + 2 * ub + 1) != 1) rec2 += key << 4;
    Translation(base, k, rec2, sub, pose + 80 * ub + 16, sp + 208);
    nf_euler_mat4::RunAt(base, sp + 80, sp + 208, out);
  }
}

struct Spec {
  static constexpr const char* kName = "anim_sample";
  static constexpr uint32_t kGuest = 0x82236550;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_anim_sample)); }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    // The output matrices: path A one per bone (the count as read before the call), path B one per step.
    const int32_t n = ctx.r8.u32 ? int32_t(ctx.r6.u32) : int32_t(U32(base, ctx.r3.u32 + 736));
    if (n > 0 && n < 4096) out.Add(ctx.r5.u32, 64u * uint32_t(n));
    else if (n >= 4096) out.overflow = true;
  }
  static void Native(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
};

}  // namespace ufc3::nf_anim_sample
