// ufc3 (2026-12-22): native version of the physics engine's batch update of the entities' quantized bounding boxes, written
// from the UFC listing and its generated C++ (DEFINE_REX_FUNC(sub_825C5C70)). Thread CCharaPhysicThr. By its shape it is Havok's
// "recalculate the AABBs of these entities" (the names below are Havok's, by resemblance).
//
// sub_825C5C70 (r3 = I: float +12 the tolerance, vectors +32 / +48 the offsets of the low / high corner, +64 the scale;
//   r4 = u32 entities[], r5 = s32 count). No result (none of the six callers reads r3 / f1 / v2 after the call).
//   tol = I+12 * K 0x82001304. For each entity E (its collidable C = E+16, motion state M = E+240, shape = u32 E+16):
//   quant(v, off) = trunc(max(min((v + off) * scale, K 0x83352800), K 0x82068250)), four words.
//   simple (shape type u32 +12 == 17, or u16 C+66 == 0): box = shape->vt[28](M, tol, out);
//     rad = M+160 + tol; len = M+156 * M+160; d = M+64 - M+80 (the sweep);
//     lo = min(max(box.lo - len, M+80 - rad), box.lo) + min(0, d); hi = max(min(box.hi + len, M+80 + rad), box.hi) + max(0, d);
//     C+32 = quant(box.lo), C+48 = quant(box.hi), then the differences to quant(lo) / quant(hi) as bytes at C+44..46 and
//     C+60..62, all shifted right by the byte C+47 (the smallest shift that makes them fit 8 bits; C+63 keeps the high word's byte).
//   container: L = shape->vt[16](); n = L->vt[4](); three scratch blocks from the thread's stack allocator (inline when they fit,
//     else sub_824BE8C8): 32 n (records), 4 n (keys), 8 n (sort pairs); sub_8305A640(M, frame + 512) (the sweep's transforms);
//     per key (vt[8] first, vt[12] next, -1 ends): child = vt[20](key, buffer); box = child->vt[28](M, tol, out); the centre at
//     the start of the step (and at up to four times in between), the box grown along it plus a rotation margin; a record like
//     C+32..63 with the key's low byte last; the union of all boxes goes to C+32..63, the number of keys to u16 C+64;
//     the records sorted by their first word (sub_825C6AA8, kept) are copied to u32 C+68, their keys to u32 C+72; blocks freed.
//   A profiler marker (0x820D3BDC / 0x820C948C + the time base) at the entry and the exit when the thread's buffer has room.
// Guest calls: all kept, same order, arguments, frame address and return address.
// FP mode: off at the exit. Here one flush-on window per entity (simple), per child, and per union (the original: 7, 9 and 6);
//   the callees run with it off, as before. The two scalar sums are done before the window.
// Kept as in the original: I's vectors and the constants re-read for every window. Assumed: the collidable's own fields do
//   not overlap I, the constants or the box in the frame. The scratch blocks' contents are reproduced (the callees can see them).
// Not reproduced (lean): the frame's other words (dead stack) and the volatile registers left.
// Falls back to the original when r1 is not 16-byte aligned.
// verify: calls with a live profiler marker (the time base differs), more ranges than the factory holds (about 15 simple or 5
//   container entities), or a container the stack allocator may not serve inline run the original alone (VerifyEligible).
//
// Offline check (tools/equiv/equiv_aabb_batch.cpp on the phone): 2026-12-22, seeds 1 and 2, 50,000 cases each (2.27 million callee
//   calls, every callee but the pair sort a stand-in): 0 differences in memory, call traces, FP mode or kept registers; every path
//   covered. Approximate speed per entity with empty callees: simple 456 -> 103 ns, container of 4 2.8 -> 0.84 us, of 12
//   7.5 -> 2.3 us (the containers' figures include the pair sort).
//
// --ufc3_nf_aabb_batch = off | verifylean | lean.

#pragma once

#include <arm_neon.h>

#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc/intrinsics.h>
#include <simde/x86/sse4.1.h>

#include "ufc3_pch.h"  // REX_CALL_INDIRECT_FUNC, REX_QUERY_TIMEBASE
#include "../native_fn.h"
#include "cloth.h"

REXCVAR_DECLARE(std::string, ufc3_nf_aabb_batch);

REX_EXTERN(__imp__sub_825C5C70);
REX_EXTERN(sub_824BE8C8);
REX_EXTERN(sub_824BEBF0);
REX_EXTERN(sub_825C6AA8);
REX_EXTERN(sub_8305A640);

#ifndef UFC3_NF_COV
#define UFC3_NF_COV(i) ((void)0)  // the offline checker counts the paths here
#endif

namespace ufc3::nf_aabb_batch {

using nf_cloth::Dp3;
using nf_cloth::F;
using nf_cloth::Ld;
using nf_cloth::LoadF;
using nf_cloth::Madd;
using nf_cloth::Nmsub;
using nf_cloth::PutU32;
using nf_cloth::Rsqrte;
using nf_cloth::Sel;
using nf_cloth::St;
using nf_cloth::U16;
using nf_cloth::U32;
using nf_cloth::V;

constexpr uint32_t kFrame = 1728;
constexpr uint32_t kHalf = 0x82000000u + 4868u;        // 0x82001304
constexpr uint32_t kSpin = 0x820D0000u - 15280u;       // 0x820CC450
constexpr uint32_t kOneV = 0x82070000u - 32384u;       // 0x82067E80, the 1.0 vector
constexpr uint32_t kRsq = 0x82070000u - 32272u;        // rsqrt Newton's half
constexpr uint32_t kLow = 0x82070000u - 32192u + 16u;  // the quantized minimum
constexpr uint32_t kHigh = 0x83350000u + 10240u;       // the quantized maximum
constexpr uint32_t kMarkIn = 0x820D0000u + 15324u;
constexpr uint32_t kMarkOut = 0x820D0000u - 27508u;
constexpr uint32_t kSlot = 8;  // the stack allocator's slot in the thread block: +8 largest block, +12 top, +16 end, +20 not last-in

// vminfp / vmaxfp inside a flush window. The original also flushes tiny results: here every result goes into flushed arithmetic,
// a compare or a conversion, which read a tiny value as zero anyway.
[[gnu::always_inline]] inline V Min(V a, V b) { return vbslq_f32(vcltq_f32(a, b), a, b); }
[[gnu::always_inline]] inline V Max(V a, V b) { return vbslq_f32(vcgtq_f32(a, b), a, b); }

struct Box {
  V lo, hi;
};

struct Quant {
  V lo_off, hi_off, scale, high, low;
  [[gnu::always_inline]] Quant(uint8_t* base, uint32_t info)
      : lo_off(Ld(base, info + 32)), hi_off(Ld(base, info + 48)), scale(Ld(base, info + 64)), high(Ld(base, kHigh)),
        low(Ld(base, kLow)) {}
  // fctiwz of each element: NaN -> 0x80000000, saturating.
  [[gnu::always_inline]] int32x4_t operator()(V v, V off) const {
    const V q = Max(Min(vmulq_f32(vaddq_f32(v, off), scale), high), low);
    return vbslq_s32(vceqq_f32(q, q), vcvtq_s32_f32(q), vdupq_n_s32(INT32_MIN));
  }
};

inline void StI(uint8_t* base, uint32_t a, int32x4_t v) {  // any alignment
  simde_mm_storeu_si128(reinterpret_cast<simde__m128i*>(native_fn::Host(base, a)),
                        rex::ppc::ByteReverse128(simde__m128i_from_neon_i32(v)));
}

// The 32-byte record: the box, the grown box as shifted differences. Lane 0 is the fourth word, its bytes the packed values.
[[gnu::always_inline]] inline void Pack(uint8_t* base, uint32_t rec, const Quant& q, const Box& box, const Box& grown, bool keyed,
                                        uint32_t key) {
  const int32x4_t lo = q(box.lo, q.lo_off), hi = q(box.hi, q.hi_off);
  const int32x4_t dlo = vsubq_s32(lo, q(grown.lo, q.lo_off)), dhi = vsubq_s32(q(grown.hi, q.hi_off), hi);
  const uint32x4_t all = vreinterpretq_u32_s32(vorrq_s32(dlo, dhi));
  const uint32_t o = vgetq_lane_u32(all, 1) | vgetq_lane_u32(all, 2) | vgetq_lane_u32(all, 3);
  // (shifts by 4 while >= 2048, then by 1 while >= 256, nothing when negative: always the bit length - 8)
  const uint32_t shift = int32_t(o) >= 256 ? 24 - uint32_t(__builtin_clz(o)) : 0;
  UFC3_NF_COV(int32_t(o) < 0 ? 0 : o >= 2048 ? 1 : o >= 256 ? 2 : 3);
  const int32x4_t by = vdupq_n_s32(-int32_t(shift));
  const auto bytes = [](int32x4_t v) {
    const uint16x4_t h = vmovn_u32(vreinterpretq_u32_s32(v));
    return vget_lane_u32(vreinterpret_u32_u8(vmovn_u16(vcombine_u16(h, h))), 0) & 0xFFFFFF00u;
  };
  const uint32_t last = keyed ? key & 0xFF : uint32_t(vgetq_lane_s32(hi, 0)) & 0xFF;
  StI(base, rec, vsetq_lane_s32(int32_t(bytes(vshlq_s32(dlo, by)) | shift), lo, 0));
  StI(base, rec + 16, vsetq_lane_s32(int32_t(bytes(vshlq_s32(dhi, by)) | last), hi, 0));
}

[[gnu::noinline]] inline void Simple(PPCContext& ctx, uint8_t* base, uint32_t info, uint32_t e, uint32_t aabb, double tol) {
  const uint32_t m = e + 240;
  ctx.fpscr.disableFlushMode();  // (a callee may return with it on)
  const double r = LoadF(base, m + 160), f = LoadF(base, m + 156);
  float rad = float(r + tol), len = float(f * r);
  asm volatile("" : "+w"(rad), "+w"(len) : : "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(rad), "+w"(len) : : "memory");
  {
    const Quant q(base, info);
    const Box box{Ld(base, aabb), Ld(base, aabb + 16)};
    const V pos = Ld(base, m + 80), zero = vdupq_n_f32(0);
    const V d = vsubq_f32(Ld(base, m + 64), pos), rv = vdupq_n_f32(rad), lv = vdupq_n_f32(len);
    Box g;
    g.lo = Max(vsubq_f32(box.lo, lv), vsubq_f32(pos, rv));
    g.hi = Min(vaddq_f32(box.hi, lv), vaddq_f32(pos, rv));
    g.lo = vaddq_f32(Min(g.lo, box.lo), Min(zero, d));
    g.hi = vaddq_f32(Max(g.hi, box.hi), Max(zero, d));
    Pack(base, e + 48, q, box, g, false, 0);
  }
  asm volatile("" : : : "memory");
  ctx.fpscr.disableFlushModeUnconditional();
}

struct Union {
  Box box, grown;
};

// (row0, row1, row2, row3) * p: r0 * x + r3, + r1 * y, + r2 * z.
[[gnu::always_inline]] inline V Transform(uint8_t* base, uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3, V p) {
  V v = Madd(Ld(base, r0), UFC3_NF_SPL(p, 0xFF), Ld(base, r3));
  v = Madd(Ld(base, r1), UFC3_NF_SPL(p, 0xAA), v);
  return Madd(Ld(base, r2), UFC3_NF_SPL(p, 0x55), v);
}

[[gnu::noinline]] inline void Child(PPCContext& ctx, uint8_t* base, uint32_t info, uint32_t fr, uint32_t rec, uint32_t key, V half,
                                    V spin, Union& u) {
  asm volatile("" : "+w"(half), "+w"(spin) : : "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : "+w"(half), "+w"(spin) : : "memory");
  {
    const uint32_t s = fr + 512, m = U32(base, s);
    const int32_t steps = int32_t(U32(base, s + 272));
    const Box box{Ld(base, fr + 448), Ld(base, fr + 464)};
    const V ext = vmulq_f32(vsubq_f32(box.hi, box.lo), half);
    const V c = Madd(half, box.lo, vmulq_f32(vsubq_f32(Ld(base, kOneV), half), box.hi));
    const V local = Transform(base, s + 352, s + 368, s + 384, s + 400, c);
    const V p = Transform(base, s + 288, s + 304, s + 320, s + 336, local);
    V lo = Min(c, p), hi = Max(c, p);
    if (steps > 0) {
      const V org = Ld(base, m + 128), arm = vsubq_f32(local, org);
      uint32_t t = s + 16;
      for (int32_t i = steps; i; --i, t += 64) {  // rows at +0, +16, +32, the translation (w: a factor) at +48
        const V tr = Ld(base, t + 48), x = Madd(arm, UFC3_NF_SPL(tr, 0x00), org);
        V y = Madd(Ld(base, t), UFC3_NF_SPL(x, 0xFF), tr);
        y = Madd(Ld(base, t + 16), UFC3_NF_SPL(x, 0xAA), y);
        y = Madd(Ld(base, t + 32), UFC3_NF_SPL(x, 0x55), y);
        lo = Min(lo, y);
        hi = Max(hi, y);
      }
    }
    const V zero = vdupq_n_f32(0), l2 = Dp3(ext, ext), k = Ld(base, kRsq), h = vmulq_f32(l2, k);
    V r = Rsqrte(l2);
    r = Madd(r, Nmsub(h, vmulq_f32(r, r), k), r);
    r = Madd(r, Nmsub(h, vmulq_f32(r, r), k), r);
    const V len = vmulq_f32(l2, Sel(r, zero, simde_mm_cmpeq_ps(zero, l2)));
    const V turn = Min(UFC3_NF_SPL(Ld(base, m + 144), 0x00), vmulq_f32(spin, len));
    const V grow = Min(len, Madd(len, turn, ext));
    const Box g{Min(box.lo, vsubq_f32(lo, grow)), Max(box.hi, vaddq_f32(hi, grow))};
    u.box.lo = Min(u.box.lo, box.lo);
    u.box.hi = Max(u.box.hi, box.hi);
    u.grown.lo = Min(u.grown.lo, g.lo);
    u.grown.hi = Max(u.grown.hi, g.hi);
    Pack(base, rec, Quant(base, info), box, g, true, key);
  }
  asm volatile("" : : : "memory");
  ctx.fpscr.disableFlushModeUnconditional();
}

[[gnu::noinline]] inline void Total(PPCContext& ctx, uint8_t* base, uint32_t info, uint32_t rec, const Union& u) {
  asm volatile("" : : : "memory");
  ctx.fpscr.enableFlushModeUnconditional();
  asm volatile("" : : : "memory");
  Pack(base, rec, Quant(base, info), u.box, u.grown, false, 0);
  asm volatile("" : : : "memory");
  ctx.fpscr.disableFlushModeUnconditional();
}

[[gnu::always_inline]] inline uint32_t Virtual(PPCContext& ctx, uint8_t* base, uint32_t obj, uint32_t slot, uint32_t lr) {
  const uint32_t fn = U32(base, U32(base, obj) + slot);
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = fn;
  ctx.lr = lr;
  REX_CALL_INDIRECT_FUNC(fn);
  return ctx.r3.u32;
}

inline uint32_t Alloc(PPCContext& ctx, uint8_t* base, uint32_t tls, uint32_t size, uint32_t lr) {
  const uint32_t a = U32(base, tls + kSlot), top = U32(base, a + 12), next = top + size;
  if (int32_t(size) <= int32_t(U32(base, a + 8)) && next <= U32(base, a + 16)) {
    UFC3_NF_COV(4);
    PutU32(base, a + 12, next);
    return top;
  }
  UFC3_NF_COV(int32_t(size) > int32_t(U32(base, a + 8)) ? 5 : 6);
  ctx.r3.u64 = a;
  ctx.r4.u64 = size;
  ctx.lr = lr;
  sub_824BE8C8(ctx, base);
  return ctx.r3.u32;
}

inline void Free(PPCContext& ctx, uint8_t* base, uint32_t tls, uint32_t p, uint32_t size, uint32_t lr) {
  const uint32_t a = U32(base, tls + kSlot), len = (size + 15) & ~15u;
  if (int32_t(size) <= int32_t(U32(base, a + 8)) && len + p == U32(base, a + 12) && U32(base, a + 20) != p) {
    UFC3_NF_COV(7);
    PutU32(base, a + 12, p);
    return;
  }
  UFC3_NF_COV(int32_t(size) > int32_t(U32(base, a + 8)) ? 8 : len + p != U32(base, a + 12) ? 9 : 10);
  ctx.r3.u64 = a;
  ctx.r4.u64 = p;
  ctx.r5.u64 = len;
  ctx.lr = lr;
  sub_824BEBF0(ctx, base);
}

inline void Container(PPCContext& ctx, uint8_t* base, uint32_t info, uint32_t e, uint32_t fr, uint32_t tls, uint32_t shape,
                      double tol) {
  const uint32_t c = e + 16, m = e + 240;
  const uint32_t list = Virtual(ctx, base, shape, 16, 0x825C5D68);
  const uint32_t n = Virtual(ctx, base, list, 4, 0x825C5D7C);
  const uint32_t rec_size = ((n << 5) + 127) & ~127u, key_size = ((n << 2) + 127) & ~127u;
  const uint32_t recs = Alloc(ctx, base, tls, rec_size, 0x825C5DCC);
  const uint32_t keys = Alloc(ctx, base, tls, key_size, 0x825C5E14);
  ctx.r3.u64 = m;
  ctx.r4.u64 = fr + 512;
  ctx.lr = 0x825C5E28;
  sub_8305A640(ctx, base);
  Union u;
  u.box.lo = u.box.hi = u.grown.lo = u.grown.hi = Ld(base, e + 320);
  uint32_t end = keys;
  uint32_t key = Virtual(ctx, base, list, 8, 0x825C5E88);
  if (key != 0xFFFFFFFFu) {
    const V half = vdupq_n_f32(nf_cloth::FBits(U32(base, kHalf))), spin = vdupq_n_f32(nf_cloth::FBits(U32(base, kSpin)));
    uint32_t rec = recs;
    do {
      ctx.r4.u64 = key;
      ctx.r5.u64 = fr + 928;
      const uint32_t child = Virtual(ctx, base, list, 20, 0x825C5EE4);
      ctx.fpscr.disableFlushMode();
      ctx.r4.u64 = m;
      ctx.r6.u64 = fr + 448;
      ctx.f1.f64 = tol;
      Virtual(ctx, base, child, 28, 0x825C5F00);
      Child(ctx, base, info, fr, rec, key, half, spin, u);
      rec += 32;
      PutU32(base, end, key);
      end += 4;
      ctx.r4.u64 = key;
      key = Virtual(ctx, base, list, 12, 0x825C6314);
    } while (key != 0xFFFFFFFFu);
  } else {
    UFC3_NF_COV(11);
  }
  const uint16_t count = __builtin_bswap16(uint16_t(int32_t(end - keys) >> 2));
  std::memcpy(native_fn::Host(base, c + 64), &count, 2);
  Total(ctx, base, info, c + 32, u);
  if (n != 0) {
    const uint32_t pair_size = ((n << 3) + 127) & ~127u;
    const uint32_t pairs = Alloc(ctx, base, tls, pair_size, 0x825C65D0);
    if (int32_t(n) > 1) {
      UFC3_NF_COV(12);
      for (uint32_t i = 0; i < n; ++i) {
        PutU32(base, pairs + 8 * i + 4, i);
        PutU32(base, pairs + 8 * i, U32(base, recs + 32 * i));
      }
      ctx.r3.u64 = pairs;
      ctx.r4.u64 = 0;
      ctx.r5.u64 = n - 1;
      ctx.r6.u64 = 0;
      ctx.lr = 0x825C6624;
      sub_825C6AA8(ctx, base);
    } else if (n == 1) {
      UFC3_NF_COV(13);
      PutU32(base, pairs + 4, 0);
    } else {
      UFC3_NF_COV(14);
    }
    const uint32_t out = U32(base, c + 68), out_keys = U32(base, c + 72);
    for (int32_t i = 0; i < int32_t(n); ++i) {
      const uint32_t j = U32(base, pairs + 8 * uint32_t(i) + 4), from = recs + (j << 5), to = out + 32 * uint32_t(i);
      uint8_t half0[16], half1[16];
      std::memcpy(half0, native_fn::Host(base, from & ~15u), 16);
      std::memcpy(half1, native_fn::Host(base, (from + 16) & ~15u), 16);
      std::memcpy(native_fn::Host(base, to & ~15u), half0, 16);
      std::memcpy(native_fn::Host(base, (to + 16) & ~15u), half1, 16);
      PutU32(base, out_keys + 4 * uint32_t(i), U32(base, keys + (j << 2)));
    }
    Free(ctx, base, tls, pairs, pair_size, 0x825C66CC);
  } else {
    UFC3_NF_COV(15);
  }
  Free(ctx, base, tls, keys, key_size, 0x825C6710);
  Free(ctx, base, tls, recs, rec_size, 0x825C6758);
}

inline void Mark(uint8_t* base, uint32_t tls, uint32_t id) {
  const uint32_t h = U32(base, tls + 12), cur = U32(base, h + 4);
  if (!(cur < U32(base, h + 12))) return;
  UFC3_NF_COV(id == kMarkIn ? 16 : 17);
  PutU32(base, cur, id);
  PutU32(base, cur + 4, uint32_t(REX_QUERY_TIMEBASE()));
  PutU32(base, h + 4, cur + 12);
}

inline void Run(PPCContext& ctx, uint8_t* base) {
  if (ctx.r1.u32 & 15) {
    UFC3_NF_COV(18);
    __imp__sub_825C5C70(ctx, base);
    return;
  }
  const uint64_t sp = ctx.r1.u64;
  const uint32_t info = ctx.r3.u32, fr = ctx.r1.u32 - kFrame, tls = U32(base, ctx.r13.u32);
  uint32_t list = ctx.r4.u32;
  const int32_t count = ctx.r5.s32;
  ctx.fpscr.disableFlushMode();
  Mark(base, tls, kMarkIn);
  if (count > 0) {
    const double tol = F(LoadF(base, info + 12) * LoadF(base, kHalf));
    PutU32(base, fr, ctx.r1.u32);  // the back chain
    ctx.r1.u64 = (sp & 0xFFFFFFFF00000000ull) | fr;
    for (int32_t i = count; i; --i, list += 4) {
      const uint32_t e = U32(base, list), shape = U32(base, e + 16);
      const bool leaf = U32(base, shape + 12) == 17;
      // The Reborn mod's fix: a shape without the box method (incomplete collision record) is skipped.
      if ((leaf || U16(base, e + 82) == 0) && !U32(base, U32(base, shape) + 28)) continue;
      if (!leaf && U16(base, e + 82) != 0) {
        Container(ctx, base, info, e, fr, tls, shape, tol);
        continue;
      }
      UFC3_NF_COV(leaf ? 19 : 20);
      ctx.fpscr.disableFlushMode();
      ctx.r4.u64 = e + 240;
      ctx.r6.u64 = fr + 416;
      ctx.f1.f64 = tol;
      Virtual(ctx, base, shape, 28, 0x825C6780);
      Simple(ctx, base, info, e, fr + 416, tol);
    }
    ctx.r1.u64 = sp;
  } else {
    UFC3_NF_COV(21);
  }
  Mark(base, tls, kMarkOut);
  ctx.fpscr.disableFlushMode();
}

struct Spec {
  static constexpr const char* kName = "aabb_batch";
  static constexpr uint32_t kGuest = 0x825C5C70;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_aabb_batch)); }
  static bool VerifyEligible(PPCContext& ctx, uint8_t* base) {
    const int32_t count = ctx.r5.s32;
    if (count < 0 || count > 16) return false;
    const uint32_t tls = U32(base, ctx.r13.u32), h = U32(base, tls + 12), a = U32(base, tls + kSlot);
    if (U32(base, h + 4) < U32(base, h + 12)) return false;  // a live marker
    int ranges = 0;
    for (int32_t i = 0; i < count; ++i) {
      const uint32_t e = U32(base, ctx.r4.u32 + 4 * uint32_t(i)), cap = U16(base, e + 82);
      if (U32(base, U32(base, e + 16) + 12) == 17 || cap == 0) {
        ranges += 1;
        continue;
      }
      ranges += 3;
      // Assumes no more children than C+66 has room for. Then all three blocks must come from the allocator's fast path.
      const uint32_t top = U32(base, a + 12), need = 44 * cap + 3 * 127;
      if (int32_t((32 * cap + 127) & ~127u) > int32_t(U32(base, a + 8)) || top + need > U32(base, a + 16) || U32(base, a + 20) >= top)
        return false;
    }
    return ranges <= 16;
  }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    for (int32_t i = 0; i < ctx.r5.s32; ++i) {
      const uint32_t e = U32(base, ctx.r4.u32 + 4 * uint32_t(i)), cap = U16(base, e + 82);
      const bool simple = U32(base, U32(base, e + 16) + 12) == 17 || cap == 0;
      out.Add(e + 48, simple ? 32 : 34);
      if (simple) continue;
      out.Add(U32(base, e + 84), 32 * cap);
      out.Add(U32(base, e + 88), 4 * cap);
    }
  }
  static void Native(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
};

}  // namespace ufc3::nf_aabb_batch
