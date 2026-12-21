// ufc3 (2026-12-21): native versions of two ClothThread solver loops (0.68% + 0.50% of the fight's samples, self time),
// written from the UFC listing and their generated C++ (DEFINE_REX_FUNC(sub_826934C0) / (sub_82660C18)). Both are leaves.
//
// sub_82660C18 (r3 = count, r4 = positions (16 bytes each), r5 = per-particle records (16 bytes, the inverse mass at +4),
//   r6 = links (12 bytes: u16 a, u16 b, float rest, float stiffness)), the distance constraints, in order:
//   d = p[b] - p[a]; l2 = d.xyz . d.xyz; r = rsqrte(l2) with two Newton steps (K 0x82067EF0, the 0.5 vector);
//   r = l2 == 0 ? 0 : r (element 0 splatted); c = d * r * ((r * l2 - rest) * stiffness);
//   p[a] = c * w[a] + p[a] (stored), then p[b] = p[b] (re-read after that store) - c * w[b].
//   All VMX: one flush-to-zero window for the whole loop. FP mode: on at exit when count > 0 (the original's conditional
//   enable, never disabled), as here.
// sub_826934C0 (r3 = a contact set C, r4 = the cloth, f1 = a factor), the particle-vs-plane contacts:
//   f1 stored as float at r1+36 (in the caller's frame, as the original); a profiler marker (0x820E14D0 + the time base,
//   12-byte slot) at the thread's buffer (u32 [u32 r13] + 12: cursor +4, end +12) when the cursor is below the end, and
//   0x820C948C at the exit the same way (REX_QUERY_TIMEBASE, as the generated code);
//   for i < s32 C+20 (re-read each pass): contact P = u32 C+0 + 48 i (point +0, normal n +16, motion +32), particle index
//   u16 at u32 C+4 + 2 i; q = [u32 cloth+12] + 16 idx, r = [[u32 cloth+8] + 52] + 16 idx (radius at +8, friction at +12);
//   dist = (q - (P.motion * zero + P.point)) . n - r.radius; when dist < zero (the 0x82139DDC constant):
//     q = n * (K - dist) + q (K = 0x82067E70); prev = [u32 cloth+24] + 16 idx;
//     v = (q - prev) - P.motion * f1; prev = (n * (K - v . n) + v) * r.friction + prev (fields re-read after the store).
//   FP mode: the loop in one flush-on window; the compare done there on doubles (exact: dist is a flushed VMX result and the
//   zero constant is widened before the window, so no denormal reaches it). Exit: on when the last pass took the contact
//   (the original's last VMX op), else off (its lfs); off when count <= 0 (the entry stfs).
// Constants (.rdata) read once per call (the original re-reads them; nothing here writes .rdata).
// Falls back to the original when r1 is not 16-byte aligned (sub_826934C0's stack words; sub_82660C18 has none).
// verify: sub_826934C0 calls with the profiler marker live run the original alone (VerifyEligible): the time base would differ.
// Not reproduced (lean): the dead stack (r1-96) and the volatile registers left.
//
// Offline check (tools/equiv/equiv_cloth_solve.cpp on the phone): see the report in that file's header.
//
// --ufc3_nf_cloth_links (sub_82660C18), --ufc3_nf_cloth_contacts (sub_826934C0) = off | verifylean | lean.

#pragma once

#include <algorithm>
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

REXCVAR_DECLARE(std::string, ufc3_nf_cloth_links);
REXCVAR_DECLARE(std::string, ufc3_nf_cloth_contacts);

REX_EXTERN(__imp__sub_82660C18);
REX_EXTERN(__imp__sub_826934C0);

namespace ufc3::nf_cloth_solve {

using nf_cloth::Bits;
using nf_cloth::Dp3;
using nf_cloth::Elem;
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
using nf_cloth::V;

constexpr uint32_t kZero = 0x82140000u - 25124u;  // 0x82139DDC
constexpr uint32_t kK = 0x82070000u - 32400u;     // 0x82067E70
constexpr uint32_t kHalf = 0x82070000u - 32272u;  // 0x82067EF0
constexpr uint32_t kMarkIn = 0x820E0000u + 5328u;    // 0x820E14D0
constexpr uint32_t kMarkOut = 0x820D0000u - 27508u;  // 0x820C948C

inline V Splat(uint8_t* base, uint32_t a) { return SplatBits(LvlxWord(base, a)); }

// sub_82660C18's loop (n > 0).
[[gnu::noinline]] inline void LinksLoop(PPCContext& ctx, uint8_t* base, uint32_t n, uint32_t pos, uint32_t rec, uint32_t c) {
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushMode();
  asm volatile("" ::: "memory");
  const V k = Ld(base, kHalf), zero = simde_mm_setzero_ps();
  for (uint32_t i = 0; i < n; ++i, c += 12) {
    const uint32_t ia = U16(base, c) << 4, ib = U16(base, c + 2) << 4;
    const V rest = Splat(base, c + 4), stiff = Splat(base, c + 8);
    const V pa = Ld(base, pos + ia), pb = Ld(base, pos + ib);
    const V wa = Splat(base, rec + ia + 4), wb = Splat(base, rec + ib + 4);
    const V d = simde_mm_sub_ps(pb, pa);
    const V l2 = Dp3(d, d);
    V r = Rsqrte(l2);
    const V h = simde_mm_mul_ps(l2, k);
    const V eq = simde_mm_cmpeq_ps(zero, l2);
    r = Madd(r, Nmsub(h, simde_mm_mul_ps(r, r), k), r);
    r = Madd(r, Nmsub(h, simde_mm_mul_ps(r, r), k), r);
    const V s = UFC3_NF_SPL(Sel(r, zero, eq), 0xFF);
    const V len = simde_mm_mul_ps(s, l2);
    const V dir = simde_mm_mul_ps(d, s);
    const V corr = simde_mm_mul_ps(dir, simde_mm_mul_ps(simde_mm_sub_ps(len, rest), stiff));
    St(base, pos + ia, Madd(corr, wa, pa));
    const V mb = simde_mm_mul_ps(corr, wb);
    St(base, pos + ib, simde_mm_sub_ps(Ld(base, pos + ib), mb));
  }
  asm volatile("" ::: "memory");
}

inline void RunLinks(PPCContext& ctx, uint8_t* base) {
  if (int32_t(ctx.r3.u32) <= 0) return;
  LinksLoop(ctx, base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32);
}

inline void Marker(uint8_t* base, uint32_t hdrp, uint32_t id) {
  const uint32_t h = U32(base, hdrp);
  const uint32_t end = U32(base, h + 12), cur = U32(base, h + 4);
  if (!(cur < end)) return;
  PutU32(base, cur, id);
  PutU32(base, cur + 4, uint32_t(REX_QUERY_TIMEBASE()));
  PutU32(base, h + 4, cur + 12);
}

// sub_826934C0's loop (count > 0). Returns whether the last pass took the contact.
[[gnu::noinline]] inline bool ContactsLoop(PPCContext& ctx, uint8_t* base, uint32_t c, uint32_t cloth, uint32_t fs_addr,
                                           double zero, uint32_t zero_bits) {
  const uint32_t r26 = U32(base, cloth + 8) + 52;
  uint32_t p = U32(base, c + 0), ix = U32(base, c + 4);
  asm volatile("" ::: "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(zero) : : "memory");
  const V zs = SplatBits(zero_bits), k = Ld(base, kK);
  bool took = false;
  for (int32_t i = 0;;) {
    const V mo = Ld(base, p + 32);
    const uint32_t idx = U16(base, ix) << 4;
    const V pt = Madd(mo, zs, Ld(base, p));
    const V n = Ld(base, p + 16);
    const uint32_t q = idx + U32(base, cloth + 12);
    const uint32_t r7 = U32(base, r26) + idx;
    const V vq = Ld(base, q);
    const V rad = Splat(base, r7 + 8);
    const V dist = simde_mm_sub_ps(Dp3(simde_mm_sub_ps(vq, pt), n), rad);
    const double dd = double(FBits(Elem(dist, 0)));
    took = dd < zero;
    if (took) {
      const V q2 = Madd(n, simde_mm_sub_ps(k, dist), Ld(base, q));
      St(base, q, q2);
      const uint32_t prev = U32(base, cloth + 24) + idx;
      const uint32_t qb = U32(base, cloth + 12);
      const V v5 = Ld(base, prev);
      const V n2 = Ld(base, p + 16);
      const V mo2 = Ld(base, p + 32);
      const V v6 = simde_mm_mul_ps(mo2, Splat(base, fs_addr));
      const V v13 = simde_mm_sub_ps(simde_mm_sub_ps(Ld(base, idx + qb), v5), v6);
      const uint32_t r8 = U32(base, cloth + 8);
      const V v12 = simde_mm_sub_ps(k, Dp3(v13, n2));
      const uint32_t fr = U32(base, r8 + 52) + idx + 12;
      St(base, prev, Madd(Madd(n2, v12, v13), Splat(base, fr), v5));
    }
    ++i;
    p += 48;
    ix += 2;
    if (!(i < int32_t(U32(base, c + 20)))) break;
  }
  asm volatile("" ::: "memory");
  if (!took) ctx.fpscr.disableFlushModeUnconditional();
  return took;
}

inline void RunContacts(PPCContext& ctx, uint8_t* base) {
  const uint32_t r1 = ctx.r1.u32;
  if (r1 & 15) {
    __imp__sub_826934C0(ctx, base);
    return;
  }
  const uint32_t hdrp = U32(base, ctx.r13.u32) + 12;
  ctx.fpscr.disableFlushMode();
  asm volatile("" ::: "memory");
  double f1 = ctx.f1.f64;
  asm volatile("" : "+w"(f1));
  PutU32(base, r1 + 36, Bits(float(f1)));
  Marker(base, hdrp, kMarkIn);
  const uint32_t c = ctx.r3.u32;
  if (int32_t(U32(base, c + 20)) > 0) {
    ctx.fpscr.disableFlushMode();
    asm volatile("" ::: "memory");
    const double zero = LoadF(base, kZero);
    ContactsLoop(ctx, base, c, ctx.r4.u32, r1 + 36, zero, LvlxWord(base, kZero));
  }
  Marker(base, hdrp, kMarkOut);
}

struct LinksSpec {
  static constexpr const char* kName = "cloth_links";
  static constexpr uint32_t kGuest = 0x82660C18;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_cloth_links)); }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    const int32_t n = int32_t(ctx.r3.u32);
    if (n <= 0) return;
    if (n > 65536) {
      out.overflow = true;
      return;
    }
    uint32_t lo = 0xFFFF, hi = 0;
    for (int32_t i = 0; i < n; ++i) {
      const uint32_t a = U16(base, ctx.r6.u32 + 12 * i), b = U16(base, ctx.r6.u32 + 12 * i + 2);
      lo = std::min(lo, std::min(a, b));
      hi = std::max(hi, std::max(a, b));
    }
    const uint32_t first = (ctx.r4.u32 + (lo << 4)) & ~15u, last = (ctx.r4.u32 + (hi << 4)) & ~15u;
    out.Add(first, last - first + 16);
  }
  static void Native(PPCContext& ctx, uint8_t* base) { RunLinks(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { RunLinks(ctx, base); }
};

struct ContactsSpec {
  static constexpr const char* kName = "cloth_contacts";
  static constexpr uint32_t kGuest = 0x826934C0;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_cloth_contacts)); }
  // The profiler marker carries the time base: the two runs would differ there.
  static bool VerifyEligible(PPCContext& ctx, uint8_t* base) {
    const uint32_t h = U32(base, U32(base, ctx.r13.u32) + 12);
    return !(U32(base, h + 4) < U32(base, h + 12));
  }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    out.Add(ctx.r1.u32 + 36, 4);
    const uint32_t c = ctx.r3.u32, cloth = ctx.r4.u32;
    const int32_t n = int32_t(U32(base, c + 20));
    if (n <= 0) return;
    if (n > 65536) {
      out.overflow = true;
      return;
    }
    uint32_t lo = 0xFFFF, hi = 0;
    const uint32_t ix = U32(base, c + 4);
    for (int32_t i = 0; i < n; ++i) {
      const uint32_t a = U16(base, ix + 2 * i);
      lo = std::min(lo, a);
      hi = std::max(hi, a);
    }
    for (const uint32_t b : {U32(base, cloth + 12), U32(base, cloth + 24)}) {
      const uint32_t first = (b + (lo << 4)) & ~15u, last = (b + (hi << 4)) & ~15u;
      out.Add(first, last - first + 16);
    }
  }
  static void Native(PPCContext& ctx, uint8_t* base) { RunContacts(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { RunContacts(ctx, base); }
};

}  // namespace ufc3::nf_cloth_solve
