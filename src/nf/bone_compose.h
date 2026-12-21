// ufc3 (2026-12-21): a native version of sub_82D592C8, the skeleton's bone composition (1.33% of the fight's samples, self
// time): every bone's local matrix times its parent's global one (or the root transform), then the skinning matrix (global
// times the bind matrix, 3x4, plus an optional offset). Written from the UFC listing and its generated C++.
//
// A virtual method: r3 = the skeleton (S), r4 = the instance index, r5 = an offset (3 floats) or 0, r7 = a listener or 0.
//   FP mode: flush-to-zero off at entry (the prologue's FP register save) and at the exit (the epilogue's restore).
//   r4 < 0 or r4 >= s32 S+848: return. Listener: its vtable slot 1 (listener, S) first, slot 2 (listener, S) last.
//   The root transform at S+96: if S+16 (a provider) is 0, the 64 bytes at S+32 copied (16-byte aligned, as lvx / stvx);
//   else sub_8228DCF8(provider, frame + 80, S+164) (a virtual getter of a matrix), then sub_82221EA8 (mat4_mul) into S+96.
//   Byte 1 at u32 S+1320 + r4. Bones i = 0 .. s32 S+188 (re-read after every bone) when S+184 (the records) is not 0:
//     record = S+184 + 48 + 80 i: parent = s32 at +0, flags at +8;
//     L = S+176 + 64 i (local), G = S+180 + 64 i (global): parent -1: G = L x (S+96); else, unless flags & 1: G = L x G[parent];
//     the 4th column 0 0 0 1 (the zero / one constants as the euler matrix uses them);
//     then K (S+308 + 64 i) and G give a 3x4 at u32 [S + 4 * (s32 S+860 + 213)] + 48 * (S+188 * r4 + i), + the offset if any.
//   Every operand is read again where the original reads it (its compiler could not prove the buffers apart), each sum in
//   the original's order (fmuls, then fmadds, fmadds).
// The guest calls (listener, getter, mat4_mul) are the game's own code, on a frame 352 bytes below r1 as the original's.
// verify: calls with a listener run the original alone (VerifyEligible), so that its callbacks never run twice.
//
// --ufc3_nf_bone_compose = off | verifylean | lean (default verifylean until a full run shows 0 mismatching calls).

#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>

#include "ufc3_pch.h"  // REX_CALL_INDIRECT_FUNC
#include "../native_fn.h"
#include "anim_sample.h"
#include "euler_mat4.h"

REXCVAR_DECLARE(std::string, ufc3_nf_bone_compose);

REX_EXTERN(sub_8228DCF8);
REX_EXTERN(sub_82221EA8);

namespace ufc3::nf_bone_compose {

using nf_anim_sample::Fmas;
using nf_anim_sample::U32;
using nf_euler_mat4::LoadF;
using nf_euler_mat4::Muls;
using nf_euler_mat4::StoreF;

constexpr uint32_t kFrame = 352;

inline double F(double d) { return double(float(d)); }
// fmuls a0 b0, fmadds a1 b1, fmadds a2 b2.
inline double E(double a0, double b0, double a1, double b1, double a2, double b2) {
  return Fmas(a2, b2, Fmas(a1, b1, Muls(a0, b0)));
}

inline void CallListener(PPCContext& ctx, uint8_t* base, uint32_t listener, uint32_t s, uint32_t slot, uint32_t ret,
                         uint32_t sp) {
  const uint32_t vt = U32(base, listener);
  const uint32_t fn = U32(base, vt + 4 * slot);
  const uint32_t r1 = ctx.r1.u32;
  ctx.r1.u64 = sp;
  ctx.r3.u64 = listener;
  ctx.r4.u64 = s;
  ctx.r11.u64 = vt;
  ctx.r10.u64 = fn;
  ctx.ctr.u64 = fn;
  ctx.lr = ret;
  REX_CALL_INDIRECT_FUNC(fn);
  ctx.r1.u64 = r1;
}

// G (at S+180 + 64 i) = L x the root transform at S+96.
inline void Root(uint8_t* base, uint32_t s, uint32_t off, double zero, double one) {
  const uint32_t m = s + 96;
  auto L = [&](uint32_t k) { return LoadF(base, U32(base, s + 176) + off + 4 * k); };
  auto M = [&](uint32_t k) { return LoadF(base, m + 4 * k); };
  auto G = [&](uint32_t k, double v) { StoreF(base, U32(base, s + 180) + off + 4 * k, v); };
  G(0, E(L(2), M(8), L(1), M(4), L(0), M(0)));
  G(1, E(L(1), M(5), L(2), M(9), L(0), M(1)));
  G(2, E(L(1), M(6), L(2), M(10), L(0), M(2)));
  G(3, zero);
  G(4, E(L(4), M(0), L(5), M(4), L(6), M(8)));
  G(5, E(L(5), M(5), L(6), M(9), L(4), M(1)));
  G(6, E(L(5), M(6), L(6), M(10), L(4), M(2)));
  G(7, zero);
  G(8, E(L(8), M(0), L(9), M(4), L(10), M(8)));
  G(9, E(L(9), M(5), L(10), M(9), L(8), M(1)));
  G(10, E(L(9), M(6), L(10), M(10), L(8), M(2)));
  G(11, zero);
  G(12, F(E(L(12), M(0), L(13), M(4), L(14), M(8)) + M(12)));
  G(13, F(E(L(13), M(5), L(14), M(9), L(12), M(1)) + M(13)));
  G(14, F(E(L(14), M(10), L(12), M(2), L(13), M(6)) + M(14)));
  G(15, one);
}

// G (at S+180 + 64 i) = L x G[parent].
inline void Child(uint8_t* base, uint32_t s, uint32_t off, uint32_t poff, double zero, double one) {
  auto L = [&](uint32_t k) { return LoadF(base, U32(base, s + 176) + off + 4 * k); };
  auto P = [&](uint32_t k) { return LoadF(base, U32(base, s + 180) + poff + 4 * k); };
  auto G = [&](uint32_t k, double v) { StoreF(base, U32(base, s + 180) + off + 4 * k, v); };
  G(0, E(P(4), L(1), P(8), L(2), P(0), L(0)));
  G(1, E(P(5), L(1), P(9), L(2), P(1), L(0)));
  G(2, E(P(6), L(1), P(10), L(2), P(2), L(0)));
  G(3, zero);
  G(4, E(P(4), L(5), P(8), L(6), L(4), P(0)));
  G(5, E(P(5), L(5), P(9), L(6), P(1), L(4)));
  G(6, E(P(6), L(5), P(10), L(6), P(2), L(4)));
  G(7, zero);
  G(8, E(P(4), L(9), P(8), L(10), L(8), P(0)));
  G(9, E(P(5), L(9), P(9), L(10), P(1), L(8)));
  G(10, E(P(6), L(9), P(10), L(10), P(2), L(8)));
  G(11, zero);
  G(12, F(E(P(4), L(13), P(8), L(14), L(12), P(0)) + P(12)));
  G(13, F(E(P(5), L(13), P(9), L(14), P(1), L(12)) + P(13)));
  G(14, F(E(P(6), L(13), P(10), L(14), P(2), L(12)) + P(14)));
  G(15, one);
}

// The 3x4 skinning matrix of bone i: K (S+308 + off) and G (S+180 + off), all read before the first store.
inline void Skin(uint8_t* base, uint32_t s, uint32_t off, uint32_t slot, uint32_t out_off, uint32_t offset) {
  const uint32_t ka = U32(base, s + 308) + off, ga = U32(base, s + 180) + off;
  double R[16], G[16];
  for (uint32_t k : {0u, 1u, 2u, 4u, 5u, 6u, 8u, 9u, 10u, 12u, 13u, 14u}) {
    R[k] = LoadF(base, ka + 4 * k);
    G[k] = LoadF(base, ga + 4 * k);
  }
  const double o0 = E(R[1], G[4], R[0], G[0], R[2], G[8]);
  const double o1 = E(R[5], G[4], R[4], G[0], R[6], G[8]);
  const double o2 = E(R[9], G[4], R[8], G[0], R[10], G[8]);
  const double o4 = E(R[1], G[5], R[0], G[1], R[2], G[9]);
  const double o5 = E(R[5], G[5], R[4], G[1], R[6], G[9]);
  const double o6 = E(R[9], G[5], R[8], G[1], R[10], G[9]);
  const double o8 = E(R[1], G[6], R[0], G[2], R[2], G[10]);
  const double o9 = E(R[5], G[6], R[4], G[2], R[6], G[10]);
  const double o10 = E(R[9], G[6], R[8], G[2], R[10], G[10]);
  const double x0 = F(E(R[13], G[4], R[12], G[0], R[14], G[8]) + G[12]);
  const double x1 = F(E(R[13], G[5], R[12], G[1], R[14], G[9]) + G[13]);
  const double x2 = F(E(R[13], G[6], R[12], G[2], R[14], G[10]) + G[14]);
  auto O = [&](uint32_t at, double v) { StoreF(base, U32(base, slot) + out_off + at, v); };
  O(0, o0);
  O(16, o4);
  O(32, o8);
  O(4, o1);
  O(20, o5);
  O(36, o9);
  O(8, o2);
  O(24, o6);
  O(40, o10);
  if (offset) {
    O(12, F(LoadF(base, offset) + x0));
    O(28, F(LoadF(base, offset + 4) + x1));
    O(44, F(LoadF(base, offset + 8) + x2));
  } else {
    O(12, x0);
    O(28, x1);
    O(44, x2);
  }
}

inline void Run(PPCContext& ctx, uint8_t* base) {
  // The prologue's __savefpr_14 (stfd) turns flush-to-zero off.
  ctx.fpscr.disableFlushMode();
  const uint32_t s = ctx.r3.u32, inst = ctx.r4.u32, offset = ctx.r5.u32, listener = ctx.r7.u32;
  const uint32_t slot = s + 4 * (U32(base, s + 860) + 213);
  const uint32_t sp = ctx.r1.u32 - kFrame;
  if (int32_t(inst) < 0 || int32_t(inst) >= int32_t(U32(base, s + 848))) return;
  if (listener) CallListener(ctx, base, listener, s, 1, 0x82D59324, sp);
  if (const uint32_t provider = U32(base, s + 16)) {
    const uint32_t r1 = ctx.r1.u32;
    ctx.r1.u64 = sp;
    ctx.r3.u64 = provider;
    ctx.r4.u64 = sp + 80;
    ctx.r5.u64 = U32(base, s + 164);
    ctx.lr = 0x82D59340;
    sub_8228DCF8(ctx, base);
    ctx.r3.u64 = s + 96;
    ctx.r4.u64 = sp + 80;
    ctx.r5.u64 = s + 32;
    ctx.lr = 0x82D59350;
    sub_82221EA8(ctx, base);
    ctx.r1.u64 = r1;
  } else {
    const uint32_t src = (s + 32) & ~15u, dst = (s + 96) & ~15u;
    uint8_t tmp[64];
    std::memcpy(tmp, native_fn::Host(base, src), 64);
    std::memcpy(native_fn::Host(base, dst), tmp, 64);
  }
  *native_fn::Host(base, U32(base, s + 1320) + inst) = 1;
  const uint32_t records = U32(base, s + 184), count = U32(base, s + 188);
  if (records != 0 && int32_t(count) > 0) {
    ctx.fpscr.disableFlushMode();
    const double one = LoadF(base, nf_euler_mat4::kOne), zero = LoadF(base, nf_euler_mat4::kZero);
    uint32_t out_off = 48u * (count * inst), rec = records + 48, off = 0;
    for (int32_t i = 0;; ++i, out_off += 48, rec += 80, off += 64) {
      const int32_t parent = int32_t(U32(base, rec));
      if (parent == -1) Root(base, s, off, zero, one);
      else if (!(U32(base, rec + 8) & 1)) Child(base, s, off, uint32_t(parent) << 6, zero, one);
      Skin(base, s, off, slot, out_off, offset);
      if (!(i + 1 < int32_t(U32(base, s + 188)))) break;
    }
  }
  if (listener) CallListener(ctx, base, listener, s, 2, 0x82D59C14, sp);
  // The epilogue's __restfpr_14.
  ctx.fpscr.disableFlushMode();
}

struct Spec {
  static constexpr const char* kName = "bone_compose";
  static constexpr uint32_t kGuest = 0x82D592C8;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_bone_compose)); }
  static bool VerifyEligible(PPCContext& ctx, uint8_t*) { return ctx.r7.u32 == 0; }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    const uint32_t s = ctx.r3.u32, inst = ctx.r4.u32;
    if (int32_t(inst) < 0 || int32_t(inst) >= int32_t(U32(base, s + 848))) return;
    out.Add((s + 96) & ~15u, 64);
    out.Add(U32(base, s + 1320) + inst, 1);
    const int32_t n = int32_t(U32(base, s + 188));
    if (U32(base, s + 184) == 0 || n <= 0) return;
    if (n >= 4096) {
      out.overflow = true;
      return;
    }
    out.Add(U32(base, s + 180), 64u * uint32_t(n));
    out.Add(U32(base, s + 4 * (U32(base, s + 860) + 213)) + 48u * (uint32_t(n) * inst), 48u * uint32_t(n));
  }
  static void Native(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
};

}  // namespace ufc3::nf_bone_compose
