// ufc3 (2026-12-22): native versions of two small VMX functions, written from their generated C++
// (DEFINE_REX_FUNC(sub_8273FC90) / (sub_82371440)). Both are leaves (8273FC90 calls only the gpr save helper).
//
// sub_8273FC90, point transform (game work thread): r3 = 4x4 matrix (rows at r3+0/16/32/48, each lvx aligned), r4 = out
//   vectors (stvx aligned), r5 = source vectors (16-byte stride, any alignment: two ld), r6 = count (signed; <= 0 does nothing).
//   out[i] = (row3 * K + row2 * z) + (row1 * y + row0 * x), x/y/z = src[i].xyz (src.w is replaced by K = the float at
//   0x8217AB68, read once at entry), with flush-to-zero on; the order is that of simde's dp_ps (vaddvq: pairwise).
//   The matrix is re-read for every vector and the source is read right before its output is stored (the original unrolls by
//   four but keeps that order), so overlaps behave the same. FP mode at exit: flush on when count > 0, else off.
// sub_82371440, SetVertexShaderConstantF: r3 = D3D device, r4 = first register, r5 = source (any alignment), r6 = vec4 count
//   (unsigned), r7 = dirty bits. Copies count * 16 bytes to (r3 + (r4 + 120) * 16) & ~15, four vectors loaded then stored
//   (the rest one at a time), then ORs r7 into the u64 at r3. lvlx | lvrx of an unaligned address = the 16 bytes there, read
//   only in the lines they touch; stvx of it = those bytes unchanged. No float operation, FP mode untouched.
// Not reproduced (both): volatile registers (GPR, VMX, CR, CTR, XER) and the dead stack below r1. No register is returned.
// Offline (tools/equiv/equiv_small_vmx.cpp, 2026-12-22): 2 seeds x 40000 cases per function, 0 non-NaN word differences, 0 FP
// mode differences (NaN/NaN payload differences in xform_points only).
#pragma once

#include <arm_neon.h>

#include <cstdint>
#include <cstring>

#include "../native_fn.h"

REXCVAR_DECLARE(std::string, ufc3_nf_xform_points);
REXCVAR_DECLARE(std::string, ufc3_nf_shader_consts);
REX_EXTERN(__imp__sub_8273FC90);
REX_EXTERN(__imp__sub_82371440);

namespace ufc3::nf_small_vmx {

constexpr uint32_t kXformW = 0x8217AB68;  // lis -32232; lfs -21656

inline uint32_t LoadU32(uint8_t* base, uint32_t ea) {
  uint32_t v;
  std::memcpy(&v, native_fn::Host(base, ea), 4);
  return __builtin_bswap32(v);
}

inline uint32x4_t LoadW(uint8_t* base, uint32_t ea) {
  return vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(native_fn::Host(base, ea))));
}

// noinline: called after the flush mode is set, so no float operation moves out of it.
[[gnu::noinline]] inline void XformLoop(uint8_t* base, uint32_t mtx, uint32_t dst, uint32_t src, int32_t n, uint32_t w) {
#pragma clang fp contract(off)
  const float k = vgetq_lane_f32(vreinterpretq_f32_u32(vdupq_n_u32(w)), 0);
  for (; n > 0; --n, src += 16, dst += 16) {
    const float32x4_t r0 = vreinterpretq_f32_u32(LoadW(base, mtx & ~15u));
    const float32x4_t r1 = vreinterpretq_f32_u32(LoadW(base, (mtx + 16) & ~15u));
    const float32x4_t r2 = vreinterpretq_f32_u32(LoadW(base, (mtx + 32) & ~15u));
    const float32x4_t r3 = vreinterpretq_f32_u32(LoadW(base, (mtx + 48) & ~15u));
    const float32x4_t v = vreinterpretq_f32_u32(LoadW(base, src));
    const float32x4_t a = vaddq_f32(vmulq_n_f32(r3, k), vmulq_laneq_f32(r2, v, 2));
    const float32x4_t b = vaddq_f32(vmulq_laneq_f32(r1, v, 1), vmulq_laneq_f32(r0, v, 0));
    vst1q_u8(native_fn::Host(base, dst & ~15u), vrev32q_u8(vreinterpretq_u8_f32(vaddq_f32(a, b))));
  }
}

inline void RunXform(PPCContext& ctx, uint8_t* base) {
  ctx.fpscr.disableFlushMode();
  const uint32_t w = LoadU32(base, kXformW);
  const int32_t n = ctx.r6.s32;
  if (n <= 0) return;
  ctx.fpscr.enableFlushModeUnconditional();
  XformLoop(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, n, w);
}

inline uint32_t ConstsDst(const PPCContext& ctx) { return (ctx.r3.u32 + ((ctx.r4.u32 + 120u) << 4)) & ~15u; }

inline void RunConsts(PPCContext& ctx, uint8_t* base) {
  uint32_t dst = ConstsDst(ctx), src = ctx.r5.u32, n = ctx.r6.u32;
  for (; n > 3; n -= 4, src += 64, dst += 64) {
    const uint8x16_t a = vld1q_u8(native_fn::Host(base, src)), b = vld1q_u8(native_fn::Host(base, src + 16));
    const uint8x16_t c = vld1q_u8(native_fn::Host(base, src + 32)), d = vld1q_u8(native_fn::Host(base, src + 48));
    vst1q_u8(native_fn::Host(base, dst), a);
    vst1q_u8(native_fn::Host(base, dst + 16), b);
    vst1q_u8(native_fn::Host(base, dst + 32), c);
    vst1q_u8(native_fn::Host(base, dst + 48), d);
  }
  for (; n != 0; --n, src += 16, dst += 16) vst1q_u8(native_fn::Host(base, dst), vld1q_u8(native_fn::Host(base, src)));
  uint8_t* mask = native_fn::Host(base, ctx.r3.u32);
  uint64_t m;
  std::memcpy(&m, mask, 8);
  m |= __builtin_bswap64(ctx.r7.u64);
  std::memcpy(mask, &m, 8);
}

struct XformSpec {
  static constexpr const char* kName = "xform_points";
  static constexpr uint32_t kGuest = 0x8273FC90;
  static constexpr uint32_t kRegs = 0;
  static constexpr bool kStrictVerify = false;  // volatile leftovers are not reproduced
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_xform_points)); }
  static void Writes(const PPCContext& ctx, uint8_t*, native_fn::Ranges& out) {
    if (ctx.r6.s32 > 0) out.Add(ctx.r4.u32 & ~15u, uint32_t(ctx.r6.s32) * 16u);
  }
  static void Native(PPCContext& ctx, uint8_t* base) { RunXform(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { RunXform(ctx, base); }
};

struct ConstsSpec {
  static constexpr const char* kName = "shader_consts";
  static constexpr uint32_t kGuest = 0x82371440;
  static constexpr uint32_t kRegs = 0;
  static constexpr bool kStrictVerify = false;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_shader_consts)); }
  static void Writes(const PPCContext& ctx, uint8_t*, native_fn::Ranges& out) {
    out.Add(ConstsDst(ctx), ctx.r6.u32 * 16u);
    out.Add(ctx.r3.u32, 8);
  }
  static void Native(PPCContext& ctx, uint8_t* base) { RunConsts(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { RunConsts(ctx, base); }
};

}  // namespace ufc3::nf_small_vmx
