// ufc3 (2026-12-21): a native version of sub_8312E900, the 6x6 (spatial) matrix inverse of the character physics thread
// (CCharaPhysicThread, 0.50% of the fight's samples, self time): Gauss-Jordan elimination without pivoting, on 4 vectors x 3
// rows of 3x3 blocks. Written from the UFC listing and its generated C++. Reached only through the tail-call thunk sub_8312EC60.
//
// r3 = out O (192 bytes), r4 = the input A (192 bytes). Both are 12 vectors: vector 6h + 3b + q is half h (columns 3h..3h+2,
// lanes 0-2; lane 3 is carried along) of row 3b + q.
//   A is first copied to the frame (sub_830D47F8, lvx / stvx: addresses & ~15) as T; O = 0 with diagonal c (rdata 0x8217AB68, 1.0).
//   For each pivot row p = 3P + j (P = 0, 1; j = 0, 1, 2): s = fdivs(c, T[p][column p]); the pivot rows of T and O (both halves)
//   times splat(s) (vmulfp); then every other row r: f = fneg(T[r][column p]) and T[r] = T[p] * f + T[r], the same for O
//   (vmaddfp: a multiply then an add, two roundings, as the generated code does).
//   FP mode: the original turns flush-to-zero off for each scalar load / divide and on for each vector op; it returns with it ON.
//   Here it stays on all along: the scalar steps give the flush-off result whenever their inputs and result are not denormal
//   (checked by bits: a denormal factor is just its sign flipped; a divide with a denormal input or a zero / denormal quotient
//   is redone with flush-to-zero off).
//   r3 and the volatile vector registers are not reproduced (the thunk's caller, sub_83131xxx in ufc3_recomp.257, sets them
//   again after the call). Nothing is written to the frame (dead stack). r1 or r3 not 16-byte aligned: the original runs.
// Offline (tools/equiv/equiv_mat6_inv.cpp): bit-identical to the generated original, see the header of that file.
//
// --ufc3_nf_mat6_inv = off | verifylean | lean (default verifylean until a full run shows 0 mismatching calls).

#pragma once

#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <simde/x86/ssse3.h>

#include "../native_fn.h"

REXCVAR_DECLARE(std::string, ufc3_nf_mat6_inv);

REX_EXTERN(__imp__sub_8312E900);

namespace ufc3::nf_mat6_inv {

constexpr uint32_t kOne = 0x8217AB68u;  // lis -32232, lfs -21656

inline simde__m128i SwapMask() { return simde_mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12); }
inline uint32_t AsU(float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  return u;
}
inline float AsF(uint32_t u) {
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}
inline bool Denormal(uint32_t u) { return (u & 0x7F800000u) == 0 && (u & 0x007FFFFFu) != 0; }

// fneg of an lfs, rounded back by stfs (flush-to-zero off): the sign flipped (a NaN goes through the conversions).
inline float Factor(float t) {
  const uint32_t u = AsU(t);
  if (Denormal(u)) return AsF(u ^ 0x80000000u);
  double d = double(t);
  asm volatile("" : "+w"(d));
  return float(-d);
}

// fdivs c / p (flush-to-zero off).
[[gnu::noinline]] inline float Divide(PPCContext& ctx, float c, float p) {
  double a = double(c), b = double(p);
  asm volatile("" : "+w"(a), "+w"(b));
  float q = float(a / b);
  asm volatile("" : "+w"(q));
  if ((AsU(q) & 0x7FFFFFFFu) != 0 && !Denormal(AsU(c)) && !Denormal(AsU(p))) return q;
  ctx.fpscr.disableFlushModeUnconditional();
  asm volatile("" : "+w"(c), "+w"(p));  // converted again after the mode change, not reused
  a = double(c);
  b = double(p);
  asm volatile("" : "+w"(a), "+w"(b));
  q = float(a / b);
  asm volatile("" : "+w"(q));
  ctx.fpscr.enableFlushModeUnconditional();
  return q;
}

// Runs with flush-to-zero on (the caller sets it).
[[gnu::noinline]] inline void Eliminate(PPCContext& ctx, uint8_t* base, uint32_t out, uint32_t in) {
  const simde__m128i sw = SwapMask();
  const uint8_t* src = native_fn::Host(base, in & ~15u);
  simde__m128 T[12], O[12];
  for (int k = 0; k < 12; ++k) {
    T[k] = simde_mm_castsi128_ps(simde_mm_shuffle_epi8(simde_mm_loadu_si128((const simde__m128i*)(src + 16 * k)), sw));
    O[k] = simde_mm_setzero_ps();
  }
  uint32_t cb;
  std::memcpy(&cb, native_fn::Host(base, kOne), 4);
  cb = __builtin_bswap32(cb);
  const float c = AsF(cb);
  {
    alignas(16) float l[4];
    for (int k : {0, 1, 2, 9, 10, 11}) {
      simde_mm_store_ps(l, O[k]);
      l[k % 3] = c;
      O[k] = simde_mm_load_ps(l);
    }
  }
  alignas(16) float lanes[4];
  for (int P = 0; P < 2; ++P) {
    for (int j = 0; j < 3; ++j) {
      const int p = 3 * P + j;
      simde_mm_store_ps(lanes, T[6 * P + p]);
      const simde__m128 s = simde_mm_set1_ps(Divide(ctx, c, lanes[j]));
      O[p] = simde_mm_mul_ps(O[p], s);
      T[p] = simde_mm_mul_ps(T[p], s);
      O[6 + p] = simde_mm_mul_ps(O[6 + p], s);
      T[6 + p] = simde_mm_mul_ps(T[6 + p], s);
      for (int r = 0; r < 6; ++r) {
        if (r == p) continue;
        simde_mm_store_ps(lanes, T[6 * P + r]);
        const simde__m128 f = simde_mm_set1_ps(Factor(lanes[j]));
        T[r] = simde_mm_add_ps(simde_mm_mul_ps(T[p], f), T[r]);
        O[r] = simde_mm_add_ps(simde_mm_mul_ps(O[p], f), O[r]);
        O[6 + r] = simde_mm_add_ps(simde_mm_mul_ps(O[6 + p], f), O[6 + r]);
        T[6 + r] = simde_mm_add_ps(simde_mm_mul_ps(T[6 + p], f), T[6 + r]);
      }
    }
  }
  uint8_t* dst = native_fn::Host(base, out);
  for (int k = 0; k < 12; ++k)
    simde_mm_storeu_si128((simde__m128i*)(dst + 16 * k), simde_mm_shuffle_epi8(simde_mm_castps_si128(O[k]), sw));
}

// false: not run (the caller runs the original instead); nothing was written.
inline bool Run(PPCContext& ctx, uint8_t* base) {
  if ((ctx.r1.u32 | ctx.r3.u32) & 15) return false;
  ctx.fpscr.enableFlushModeUnconditional();
  Eliminate(ctx, base, ctx.r3.u32, ctx.r4.u32);
  return true;
}

struct Spec {
  static constexpr const char* kName = "mat6_inv";
  static constexpr uint32_t kGuest = 0x8312E900;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_mat6_inv)); }
  static void Writes(const PPCContext& ctx, uint8_t*, native_fn::Ranges& out) { out.Add(ctx.r3.u32 & ~15u, 192); }
  static void Native(PPCContext& ctx, uint8_t* base) {
    if (!Run(ctx, base)) __imp__sub_8312E900(ctx, base);
  }
  static void Lean(PPCContext& ctx, uint8_t* base) { Native(ctx, base); }
};

}  // namespace ufc3::nf_mat6_inv
