// ufc3 (2026-12-22): native versions of the per-step update of one spring-grid object (sub_82DD6BA0, the family of
// nf/spring_grid.h) and of a box overlap test (sub_82CFCE78), written from the UFC listing and their generated C++
// (DEFINE_REX_FUNC(sub_82DD6BA0) / (sub_82CFCE78)).
//
// sub_82DD6BA0 (r3 = O, r4 = 1: ask the collision probe), only caller sub_82DD4B98 (a tail call). O: +16 anchor, +32 the last
//   reported position, +48 position, +64 velocity, +80 acceleration, +112 an offset (vectors); +132 damping, +136 the speed
//   limit, +140 the distance limit (floats); +164 = "moved" (u32), +240 = the probe object P (P+48 its position, P+80 its hit
//   flag). dt = float(K 0x833C80F0 * K 0x8333A044). w lanes are kept (through lfs / stfs: a signaling NaN is quieted).
//   mode (u32 0x8333B610) == 1:
//     acc = acc - vel * damping (stored); vel = vel + acc * dt; when |vel| > limit: vel = vel / |vel| * limit (stored);
//     r4 != 1: pos += vel * dt;
//     r4 == 1: sub_82EA6E30(P, f1 = float(K 0x833C80D4 / dt)), then (everything read again) p = pos + vel * dt,
//       q = P+48 - offset; pos = P+80 == 1 and |p.xz| < |q.xz| ? q : p;
//     when O+140 > 0 and |pos - anchor| > O+140: pos = anchor + dir * O+140;
//   other modes: r4 == 1: the same probe call, then pos = P+48 - offset (w copied raw);
//   always: |pos - last| > K 0x8217AC7C ? (last = pos, O+164 = 1) : (O+164 = 0).
//   Lengths: rsqrte (1 / sqrt) + one Newton step, the squared length itself when it is 0.
// sub_82CFCE78 (r3 = box A: centre, half extents, read as doublewords; r4 = box B, lvx): r3 = |A.c - B.c| < A.h + B.h in x, y, z
//   (0 on NaN). Both callers use the low byte of r3. A pure leaf: its only stores are its red zone (r1-64..r1-1), and nothing
//   passes an address there, so that scratch is dead after the return and is not reproduced. Verify has no memory to compare
//   (no declared ranges; the red zone is inside kDeadStack anyway): it checks r3 (kRegs = kR3) and the FP mode.
//
// FP mode: scalar work with flush-to-zero off, VMX with it on, off at exit. Here one flush window per straight run (the
//   original writes the FPCR about 25 times on the mode 1 path): inside it only VMX work and compares of a flushed length with
//   a double loaded before; the w lanes move as integers (Quiet). The box test writes the FPCR only when a denormal shows up
//   in an input or a result (otherwise flush changes nothing) or when flush was on at entry.
// Guest calls: sub_82EA6E30 is kept (a virtual ray cast + a vector helper), with the original's r1, r3, f1 and lr; sub_82EA6B30
//   (r3 + 48) is inlined. The probe has side effects: VerifyEligible is false for r4 == 1 unless P has no world (P+16 == 0, the
//   callee then only clears P+80), so verify does not cover the r4 == 1 path in game.
// Falls back to the original when r1 or O is not 16-byte aligned.
// Not reproduced (lean): the dead stack and the volatile registers left.
//
// Offline check (tools/equiv/equiv_spring_step.cpp on the phone, 2026-12-22): 2 x 150,000 cases each (seeds 1, 2; every path,
//   specials, denormals, a probe stand-in that changes the object): 0 words differing other than NaN vs NaN (operand order),
//   r3, non-volatile registers and FP mode equal. Speed (same harness, empty probe): mode 1 about 827 -> 115 ns, with the probe
//   1313 -> 270 ns; other modes 198 -> 86 ns, 267 -> 107 ns; box test 130 -> 5..10 ns.
//
// --ufc3_nf_spring_step (sub_82DD6BA0), --ufc3_nf_box_test (sub_82CFCE78) = off | verifylean | lean.

#pragma once

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc/intrinsics.h>
#include <simde/x86/sse4.1.h>

#include "../native_fn.h"
#include "spring_grid.h"
#include "spring_watch.h"

REXCVAR_DECLARE(std::string, ufc3_nf_spring_step);
REXCVAR_DECLARE(std::string, ufc3_nf_box_test);

REX_EXTERN(__imp__sub_82DD6BA0);
REX_EXTERN(__imp__sub_82CFCE78);
REX_EXTERN(sub_82EA6E30);

namespace ufc3::nf_spring_step {

using nf_cloth::Bits;
using nf_cloth::Dp3;
using nf_cloth::F;
using nf_cloth::Ld;
using nf_cloth::LoadF;
using nf_cloth::Madd;
using nf_cloth::Nmsub;
using nf_cloth::PutU32;
using nf_cloth::Rsqrte;
using nf_cloth::Sel;
using nf_cloth::SplatBits;
using nf_cloth::St;
using nf_cloth::U32;
using nf_cloth::V;
using nf_spring_grid::kOne;
using nf_spring_grid::kZero;
using nf_spring_grid::LdU;
using nf_spring_grid::Off;
using nf_spring_grid::WithW;

constexpr uint32_t kMode = 0x83340000u - 24400u + 5472u;  // lis -31948
constexpr uint32_t kRate = 0x83340000u - 24508u;          // lis -31948
constexpr uint32_t kTime = 0x833D0000u - 32584u;          // lis -31939: +28 / +56
constexpr uint32_t kEps = 0x82180000u - 21380u;           // lis -32232
constexpr uint32_t kFrame = 288;

// The bits an lfs + stfs pair stores: a signaling NaN is quieted, everything else is unchanged.
inline uint32_t Quiet(uint32_t u) { return (u & 0x7FFFFFFFu) > 0x7F800000u ? u | 0x00400000u : u; }
inline V WithY(V v, uint32_t y) {  // PPC element 1 (host lane 2) replaced
  return simde_mm_castsi128_ps(simde_mm_insert_epi32(simde_mm_castps_si128(v), int(y), 2));
}

// The flush window: the barriers keep every guest load and store of the window (and so the VMX work between them) inside it.
struct Window {
  PPCContext& ctx;
  V half;
  explicit Window(PPCContext& c) : ctx(c), half(simde_mm_set1_ps(0.5f)) {
    asm volatile("" ::: "memory");
    ctx.fpscr.enableFlushModeUnconditional();
    asm volatile("" : "+w"(half) : : "memory");
  }
  ~Window() {
    asm volatile("" ::: "memory");
    ctx.fpscr.disableFlushModeUnconditional();
    asm volatile("" ::: "memory");
  }
};

// l2 -> 1 / sqrt(l2) with one Newton step; the length; the unit vector (all inside a window).
inline V InvLen(V l2, V half) {
  const V r = Rsqrte(l2);
  const V n = Nmsub(simde_mm_mul_ps(l2, half), simde_mm_mul_ps(r, r), half);
  return Madd(r, n, r);
}
inline V ZeroMask(V l2) { return simde_mm_cmpeq_ps(l2, simde_mm_setzero_ps()); }
inline V LenOf(V l2, V r) { return Sel(simde_mm_mul_ps(l2, r), l2, ZeroMask(l2)); }
inline V DirOf(V d, V l2, V r) { return Sel(simde_mm_mul_ps(d, r), l2, ZeroMask(l2)); }
inline bool Longer(V len, double limit) { return double(simde_mm_cvtss_f32(len)) > limit; }

struct Consts {
  uint32_t zero, one, dt;  // bits
  double eps;
  double speed;      // O+136
  double reach;      // O+140
  bool has_reach;    // O+140 > zero
};

inline V Limits(uint32_t limit, uint32_t one) { return WithW(SplatBits(Quiet(limit)), one); }

// acc, vel (mode 1). Returns the new velocity.
inline V Integrate(uint8_t* base, uint32_t o, const Consts& k, V half) {
  const V vel0 = Ld(base, o + 64);
  const uint32_t w76 = Quiet(U32(base, o + 76)), w92 = Quiet(U32(base, o + 92));
  const V acc = WithW(simde_mm_sub_ps(Ld(base, o + 80), simde_mm_mul_ps(vel0, SplatBits(U32(base, o + 132)))), w92);
  V vel = WithW(simde_mm_add_ps(vel0, simde_mm_mul_ps(acc, SplatBits(k.dt))), w76);
  St(base, o + 80, acc);
  const V l2 = Dp3(vel, vel);
  const V r = InvLen(l2, half);
  if (Longer(LenOf(l2, r), k.speed)) {
    vel = simde_mm_mul_ps(WithW(DirOf(vel, l2, r), k.zero), Limits(U32(base, o + 136), k.one));
  }
  St(base, o + 64, vel);
  return vel;
}
inline V Advance(uint8_t* base, uint32_t o, V vel, uint32_t dt) {
  return WithW(simde_mm_add_ps(Ld(base, o + 48), simde_mm_mul_ps(vel, SplatBits(dt))), Quiet(U32(base, o + 60)));
}
inline V Reach(uint8_t* base, uint32_t o, V pos, const Consts& k, V half) {
  if (!k.has_reach) return pos;
  const V anchor = Ld(base, o + 16);
  const V d = simde_mm_sub_ps(pos, anchor);
  const V l2 = Dp3(d, d);
  const V r = InvLen(l2, half);
  if (!Longer(LenOf(l2, r), k.reach)) return pos;
  return WithW(Madd(DirOf(d, l2, r), SplatBits(Quiet(U32(base, o + 140))), anchor), Quiet(U32(base, o + 28)));
}
inline void Report(uint8_t* base, uint32_t o, V pos, double eps, V half) {
  const V d = simde_mm_sub_ps(pos, Ld(base, o + 32));
  const V l2 = Dp3(d, d);
  const bool moved = Longer(LenOf(l2, InvLen(l2, half)), eps);
  PutU32(base, o + 164, moved ? 1 : 0);
  if (moved) St(base, o + 32, pos);
}
// The probe's position minus the offset, w given.
inline V ProbePos(uint8_t* base, uint32_t o, uint32_t p, uint32_t w) {
  return WithW(simde_mm_sub_ps(LdU(base, p + 48), Ld(base, o + 112)), w);
}

// mode 1, r4 != 1: everything.
[[gnu::noinline]] inline void WindowFree(PPCContext& ctx, uint8_t* base, uint32_t o, const Consts& k) {
  const Window w(ctx);
  const V vel = Integrate(base, o, k, w.half);
  const V pos = Reach(base, o, Advance(base, o, vel, k.dt), k, w.half);
  St(base, o + 48, pos);
  Report(base, o, pos, k.eps, w.half);
}
// mode 1, r4 == 1: before and after the probe.
[[gnu::noinline]] inline void WindowBefore(PPCContext& ctx, uint8_t* base, uint32_t o, const Consts& k) {
  const Window w(ctx);
  Integrate(base, o, k, w.half);
}
[[gnu::noinline]] inline void WindowAfter(PPCContext& ctx, uint8_t* base, uint32_t o, const Consts& k) {
  const Window w(ctx);
  const uint32_t p = U32(base, o + 240);
  V pos = Advance(base, o, Ld(base, o + 64), k.dt);
  if (U32(base, p + 80) == 1) {
    const V q = ProbePos(base, o, p, Quiet(U32(base, p + 60)));
    const V a = WithY(pos, k.zero), b = WithY(q, k.zero);
    const V l2 = simde_mm_unpacklo_ps(Dp3(a, a), Dp3(b, b));  // both lengths in one go
    const V len = LenOf(l2, InvLen(l2, w.half));
    if (simde_mm_cvtss_f32(len) < simde_mm_cvtss_f32(simde_mm_shuffle_ps(len, len, 0x55))) pos = q;
  }
  pos = Reach(base, o, pos, k, w.half);
  St(base, o + 48, pos);
  Report(base, o, pos, k.eps, w.half);
}
// Other modes.
[[gnu::noinline]] inline void WindowStill(PPCContext& ctx, uint8_t* base, uint32_t o, bool probe, double eps) {
  const Window w(ctx);
  V pos;
  if (probe) {
    const uint32_t p = U32(base, o + 240);
    pos = ProbePos(base, o, p, U32(base, p + 60));  // this lfs / stfs pair is a raw copy in the compiled original
    St(base, o + 48, pos);
  } else {
    pos = Ld(base, o + 48);
  }
  Report(base, o, pos, eps, w.half);
}

inline double Dt(uint8_t* base) { return F(LoadF(base, kTime + 56) * LoadF(base, kRate)); }

inline void CallProbe(PPCContext& ctx, uint8_t* base, uint32_t o, double dt, uint32_t lr) {
  const uint64_t r1 = ctx.r1.u64;
  ctx.f1.f64 = F(LoadF(base, kTime + 28) / dt);
  ctx.r3.u64 = U32(base, o + 240);
  ctx.r1.u64 = uint32_t(r1) - kFrame;
  ctx.lr = lr;
  sub_82EA6E30(ctx, base);
  ctx.r1.u64 = r1;
  Off(ctx);  // the callee may return with flush on
}

// sub_82DD6BA0.
inline void RunStep(PPCContext& ctx, uint8_t* base) {
  const uint32_t o = ctx.r3.u32;
  if ((ctx.r1.u32 | o) & 15) {
    __imp__sub_82DD6BA0(ctx, base);
    return;
  }
  Off(ctx);
  const bool probe = ctx.r4.u32 == 1;
  if (U32(base, kMode) != 1) {
    if (probe) CallProbe(ctx, base, o, Dt(base), 0x82DD7160);
    WindowStill(ctx, base, o, probe, LoadF(base, kEps));
    return;
  }
  Consts k;
  const double zero = LoadF(base, kZero);
  k.zero = Bits(float(zero));
  k.one = Bits(float(LoadF(base, kOne)));
  double dt = Dt(base);
  k.dt = Bits(float(dt));
  k.speed = LoadF(base, o + 136);
  if (probe) {
    WindowBefore(ctx, base, o, k);
    CallProbe(ctx, base, o, dt, 0x82DD6D98);
    k.dt = Bits(float(Dt(base)));
  }
  k.eps = LoadF(base, kEps);
  k.reach = LoadF(base, o + 140);
  k.has_reach = k.reach > zero;
  if (probe) WindowAfter(ctx, base, o, k);
  else WindowFree(ctx, base, o, k);
}

// The box test's comparison: x, y, z all below. d, s: the distance and the summed half extents.
struct BoxIn {
  V ca, ha, cb, hb;
};
inline bool AllLess(V d, V s) {
  const V abs = simde_mm_castsi128_ps(simde_mm_set1_epi32(0x7FFFFFFF));
  return (simde_mm_movemask_ps(simde_mm_cmplt_ps(simde_mm_and_ps(d, abs), s)) & 0xE) == 0xE;
}
[[gnu::noinline]] inline bool BoxWindow(PPCContext& ctx, const BoxIn& in) {
  const Window w(ctx);
  return [&] {
    V d = simde_mm_sub_ps(in.ca, in.cb), s = simde_mm_add_ps(in.ha, in.hb);
    asm volatile("" : "+w"(d), "+w"(s));
    return AllLess(d, s);
  }();
}
// x << 1, less one: below 0xFFFFFF for denormals only (zeros wrap to the top).
inline simde__m128i Den(V v) {
  const simde__m128i x = simde_mm_castps_si128(v);
  return simde_mm_add_epi32(simde_mm_add_epi32(x, x), simde_mm_set1_epi32(-1));
}

// sub_82CFCE78.
inline void RunBox(PPCContext& ctx, uint8_t* base) {
  if (ctx.r1.u32 & 15) {
    __imp__sub_82CFCE78(ctx, base);
    return;
  }
  const uint32_t a = ctx.r3.u32, b = ctx.r4.u32;
  Off(ctx);
  const BoxIn in{LdU(base, a), LdU(base, a + 16), Ld(base, b), Ld(base, b + 16)};
  const V d = simde_mm_sub_ps(in.ca, in.cb), s = simde_mm_add_ps(in.ha, in.hb);
  const auto min = [](simde__m128i x, simde__m128i y) { return simde_mm_min_epu32(x, y); };
  const simde__m128i m = min(min(min(Den(in.ca), Den(in.ha)), min(Den(in.cb), Den(in.hb))), min(Den(d), Den(s)));
  const simde__m128i den = simde_mm_cmpeq_epi32(min(m, simde_mm_set1_epi32(0xFFFFFE)), m);  // m <= 0xFFFFFE
  if (simde_mm_movemask_ps(simde_mm_castsi128_ps(den)) & 0xE) [[unlikely]] {
    ctx.r3.u64 = BoxWindow(ctx, in);
    return;
  }
  ctx.r3.u64 = AllLess(d, s);
}

struct StepSpec {
  static constexpr const char* kName = "spring_step";
  static constexpr uint32_t kGuest = 0x82DD6BA0;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_spring_step)); }
  // The probe's ray cast must not run twice.
  static bool VerifyEligible(const PPCContext& ctx, uint8_t* base) {
    return ctx.r4.u32 != 1 || U32(base, U32(base, ctx.r3.u32 + 240) + 16) == 0;
  }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    const uint32_t o = ctx.r3.u32;
    out.Add(o + 32, 64);
    out.Add(o + 164, 4);
    if (ctx.r4.u32 == 1) out.Add(U32(base, o + 240) + 80, 4);
  }
  static void Native(PPCContext& ctx, uint8_t* base) { RunStep(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) {
    const nf_spring_watch::Step watch(base, ctx.r3.u32, ctx.r4.u32 == 1);
    RunStep(ctx, base);
    watch.Check(Dt(base));
  }
};

struct BoxSpec {
  static constexpr const char* kName = "box_test";
  static constexpr uint32_t kGuest = 0x82CFCE78;
  static constexpr uint32_t kRegs = native_fn::kR3;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_box_test)); }
  static void Writes(const PPCContext&, uint8_t*, native_fn::Ranges&) {}
  static void Native(PPCContext& ctx, uint8_t* base) { RunBox(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { RunBox(ctx, base); }
};

}  // namespace ufc3::nf_spring_step
