// ufc3 (2026-12-22): native versions of the two command list walkers of the render thread (RenderCmdManage), written from their
// generated C++ (DEFINE_REX_FUNC(sub_82767DE0) / (sub_8278B588)). Both only decode commands and call: every callee is called
// through its hooked name (the TRUE NATIVE layer hooks DrawIndexedVertices 0x82384100, Clear 0x8238E7B8, Resolve 0x8238D4F0 and
// the GPR split 0x82371D40; render_size.cpp hooks 0x82371518; nf/small_vmx.h 0x82371440), in the same order, with the original's
// r1, lr (the return address of that very call site) and argument registers (Resolve: also the stack arguments r1 + 92 / + 100
// and the colour at r1 + 144). Every callee's live-in registers were read from its generated code: only r3-r10 and f1.
//
// sub_82767DE0, the render thread's list: r3 = list (L). i = [[0x833C80B4] + 44] (which of the two buffers): commands at
//   [L + (i + 123) * 4], count at [L + (i + 125) * 4], in 16-byte units; [L+484] = position, [L+480] = end, [L+456] = D3D device.
//   Command: +0 type (2..99 but 3; anything else stops the walk), +4 render device, +8 its payload size in units (-1 = the last).
//   Returns r3 = 1 when a command of type 2 was run, else 0.
// sub_8278B588 (type 97), a recorded display list: r3 = the command: +16 -> +456 = D3D device, +20 = end, from +32 on: packets
//   (first word class << 16 | op) of shader constants, textures, samplers, render states, draws, clear / resolve, bone palettes;
//   class 9 calls a nested list (one level). 0x833CCB28 / 0x833CCB2C = the current parameter table / parameter block.
// FP mode: 82767DE0 does not touch it; 8278B588 turns flush off at entry, before the float code and at exit.
//
// Same as the original but for: the two sampler fields of one packet are merged in one read-modify-write of the fetch word
//   and of the dirty mask; the bone palette copy reads the palette object and the count once and moves 48 bytes at a time; the
//   identity palette writes the overlapping 4th row once, at the end (the device, the lists and the palettes never overlap).
// Not reproduced (lean): the volatile registers left (but r3 of 82767DE0, its result) and the dead stack below r1.
// Both have side effects in their callees (draws): VerifyEligible is false, an in-game verify is not possible.
// Offline check (tools/equiv/equiv_render_cmd.cpp on the phone, 2026-12-22): seeds 1 and 2, 50,000 lists per function in all, callees =
//   stand-ins that log their registers, lr, stack and memory and change lists, device and globals: 0 differences in the calls,
//   memory, r3, lr, the non-volatile registers and the FP mode; all 98 + 36 call sites reached. Not covered: unknown packet
//   words of a display list (the original never ends on them, nor does this) and addresses that wrap to 0.
// Speed (same harness, empty callees, approximate): command list of 128 commands 4.1 -> 1.7 us, display list of one mesh
//   0.37 -> 0.19 us, with 60 bones 1.17 -> 0.44 us. In the game the lists come from another core (cache misses): expect less.
#pragma once

#include <arm_neon.h>

#include <cstdint>
#include <cstring>

#include "../native_fn.h"
#include "ufc3_pch.h"  // REX_CALL_INDIRECT_FUNC

REXCVAR_DECLARE(std::string, ufc3_nf_cmd_list);
REXCVAR_DECLARE(std::string, ufc3_nf_display_list);
REX_EXTERN(sub_8236B478);
REX_EXTERN(sub_8236B540);
REX_EXTERN(sub_8236B550);
REX_EXTERN(sub_8236B600);
REX_EXTERN(sub_8236C538);
REX_EXTERN(sub_8236C5B8);
REX_EXTERN(sub_8236C608);
REX_EXTERN(sub_8236E9D8);
REX_EXTERN(sub_82371440);
REX_EXTERN(sub_82371518);
REX_EXTERN(sub_823715F0);
REX_EXTERN(sub_82371BB8);
REX_EXTERN(sub_82371D40);
REX_EXTERN(sub_82376BE8);
REX_EXTERN(sub_82376D90);
REX_EXTERN(sub_82377610);
REX_EXTERN(sub_82377758);
REX_EXTERN(sub_82377900);
REX_EXTERN(sub_82377F58);
REX_EXTERN(sub_823786F0);
REX_EXTERN(sub_82384100);
REX_EXTERN(sub_8238D4F0);
REX_EXTERN(sub_8238E7B8);
REX_EXTERN(sub_82747178);
REX_EXTERN(sub_82747A58);
REX_EXTERN(sub_82747AC0);
REX_EXTERN(sub_82747B68);
REX_EXTERN(sub_82747BC0);
REX_EXTERN(sub_827579B0);
REX_EXTERN(sub_82757AB0);
REX_EXTERN(sub_82757AC0);
REX_EXTERN(sub_82761338);
REX_EXTERN(sub_82761390);
REX_EXTERN(sub_827613E8);
REX_EXTERN(sub_82761438);
REX_EXTERN(sub_827615A0);
REX_EXTERN(sub_827615B0);
REX_EXTERN(sub_827615C0);
REX_EXTERN(sub_827615D0);
REX_EXTERN(sub_82761700);
REX_EXTERN(sub_82761AF8);
REX_EXTERN(sub_82761B60);
REX_EXTERN(sub_82761BD0);
REX_EXTERN(sub_82761BE0);
REX_EXTERN(sub_82765298);
REX_EXTERN(sub_82767C30);
REX_EXTERN(sub_82767C90);
REX_EXTERN(sub_82767D00);
REX_EXTERN(sub_82767D60);
REX_EXTERN(sub_82779EF8);
REX_EXTERN(sub_82779F40);
REX_EXTERN(sub_82779F88);
REX_EXTERN(sub_8277B070);
REX_EXTERN(sub_8277D948);
REX_EXTERN(sub_8277D9D8);
REX_EXTERN(sub_8277DE98);
REX_EXTERN(sub_8277E9E0);
REX_EXTERN(sub_8277F230);
REX_EXTERN(sub_8277F488);
REX_EXTERN(sub_8277F498);
REX_EXTERN(sub_8277F6C8);
REX_EXTERN(sub_8277F7E0);
REX_EXTERN(sub_8277F7F0);
REX_EXTERN(sub_8277F800);
REX_EXTERN(sub_8277F810);
REX_EXTERN(sub_82780928);
REX_EXTERN(sub_82780A58);
REX_EXTERN(sub_82780C28);
REX_EXTERN(sub_82780E00);
REX_EXTERN(sub_82780FD8);
REX_EXTERN(sub_827811B0);
REX_EXTERN(sub_827813B0);
REX_EXTERN(sub_827813F8);
REX_EXTERN(sub_82781630);
REX_EXTERN(sub_827818D8);
REX_EXTERN(sub_827819B8);
REX_EXTERN(sub_82781BE8);
REX_EXTERN(sub_82781D10);
REX_EXTERN(sub_82781EE8);
REX_EXTERN(sub_827820C0);
REX_EXTERN(sub_82782298);
REX_EXTERN(sub_82782470);
REX_EXTERN(sub_82782670);
REX_EXTERN(sub_82785B58);
REX_EXTERN(sub_8278A980);
REX_EXTERN(sub_8278B0C8);
REX_EXTERN(sub_8278B0F0);
REX_EXTERN(sub_8278B140);
REX_EXTERN(sub_8278B180);
REX_EXTERN(sub_8278B588);
REX_EXTERN(sub_8278C658);
REX_EXTERN(sub_8278C668);
REX_EXTERN(sub_8278C6F8);
REX_EXTERN(sub_8278C8B8);
REX_EXTERN(sub_8278C918);
REX_EXTERN(sub_8278CA40);
REX_EXTERN(sub_8278CB68);
REX_EXTERN(sub_8278CB78);
REX_EXTERN(sub_8278CCF8);
REX_EXTERN(sub_8278CDA8);
REX_EXTERN(sub_8278CDC0);
REX_EXTERN(sub_8278CEC0);
REX_EXTERN(sub_8278CED8);
REX_EXTERN(sub_8278CEE8);
REX_EXTERN(sub_8278CEF8);
REX_EXTERN(sub_82FF1F80);
REX_EXTERN(__imp__sub_82767DE0);
REX_EXTERN(__imp__sub_8278B588);

namespace ufc3::nf_render_cmd {

constexpr uint32_t kGame = 0x833C80B4;          // -> the renderer (+44: the buffer being drawn)
constexpr uint32_t kDepthOwner = 0x833B98B8;    // -> +196: reversed depth (clear depth = 1 - z)
constexpr uint32_t kParamTable = 0x833CCB28;    // the display list's parameter table (index -> block)
constexpr uint32_t kParamBlock = 0x833CCB2C;    // the current parameter block
constexpr uint32_t kPalette = 0x833C9890;       // the bone palette being uploaded (vec4 rows)
constexpr uint32_t kPrims = 0x82003670;         // per primitive type: {indices per primitive, extra}
constexpr uint32_t kInlineVerts = 0x820EB670;   // vertex declarations of class 10 op 0 (20 bytes each)
constexpr uint32_t kByteToUnit = 0x820012FC;    // 1 / 255
constexpr uint32_t kOne = 0x8217AB68;           // 1.0

inline uint32_t U32(uint8_t* base, uint32_t a) {
  uint32_t v;
  std::memcpy(&v, native_fn::Host(base, a), 4);
  return __builtin_bswap32(v);
}
inline uint32_t U16(uint8_t* base, uint32_t a) {
  uint16_t v;
  std::memcpy(&v, native_fn::Host(base, a), 2);
  return __builtin_bswap16(v);
}
inline void PutU32(uint8_t* base, uint32_t a, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(native_fn::Host(base, a), &v, 4);
}
inline void OrU64(uint8_t* base, uint32_t a, uint64_t bits) {
  uint64_t v;
  std::memcpy(&v, native_fn::Host(base, a), 8);
  v |= __builtin_bswap64(bits);
  std::memcpy(native_fn::Host(base, a), &v, 8);
}
inline float F32(uint8_t* base, uint32_t a) { return __builtin_bit_cast(float, U32(base, a)); }
inline void PutF32(uint8_t* base, uint32_t a, float f) { PutU32(base, a, __builtin_bit_cast(uint32_t, f)); }
// lis + addi: a sign-extended 64-bit register.
constexpr uint64_t Sx(uint32_t a) { return uint64_t(int64_t(int32_t(a))); }

// srd(1 << 63, n): the dirty bit of a D3D state.
inline uint64_t Bit(uint32_t n) { return (n & 0x40) ? 0 : (uint64_t(1) << 63) >> (n & 63); }
// The dirty bits of the constant groups (4 vectors each) of registers [first, first + count).
inline uint64_t GroupMask(uint32_t first, uint32_t count) {
  const uint32_t b = first >> 2, e = (first + count - 1u) >> 2;
  uint32_t n = (e - b) & 0x7F;
  if (n > 63) n = 63;
  return (b & 0x40) ? 0 : uint64_t(INT64_MIN >> n) >> (b & 63);
}
// The dirty bit of vertex stream n: (95 - n) / 3 as the library computes it.
inline uint64_t StreamBit(uint32_t n) { return Bit((((95u - n) * 21846u) >> 16) + 32u); }
// Index count of a draw: per-primitive count * n + extra (mullw: a 64-bit product).
inline uint64_t IndexCount(uint8_t* base, uint32_t prim, uint32_t n) {
  const uint32_t t = kPrims + (prim << 3);
  return uint64_t(int64_t(int32_t(U32(base, t))) * int32_t(n)) + U32(base, t + 4);
}

#define UFC3_CALL(fn, ret) (ctx.lr = (ret), fn(ctx, base))

inline void CallGuest(PPCContext& ctx, uint8_t* base, uint32_t target, uint32_t ret) {
  ctx.ctr.u64 = target;
  ctx.lr = ret;
  REX_CALL_INDIRECT_FUNC(target);
}

// Texture + sampler packet {slot, texture, filter (-1: keep), clamp / aniso (-1: keep)}: SetTexture, then the fetch constant's fields.
[[gnu::always_inline]] inline void BindTexture(PPCContext& ctx, uint8_t* base, uint32_t dev, uint32_t p, uint32_t tex, uint32_t lr_tex,
                                               uint32_t lr_a, uint32_t lr_b) {
  const uint32_t slot = U32(base, p);
  ctx.r3.u64 = dev;
  ctx.r4.u64 = slot;
  ctx.r5.u64 = tex;
  ctx.r6.u64 = Bit(slot + 32u);
  UFC3_CALL(sub_8236E9D8, lr_tex);
  if (const uint32_t f = U32(base, p + 8); f != 0xFFFFFFFFu) {
    const uint32_t s = U32(base, p), a = dev + (s + 48u) * 24u;
    PutU32(base, a, (U32(base, a) & ~0xFC00u) | ((f << 10) & 0x1C00u) | ((f << 13) & 0xE000u));
    OrU64(base, dev + 24, Bit(s + 32u));
  }
  if (const uint32_t v = U32(base, p + 12); v != 0xFFFFFFFFu) {
    ctx.r3.u64 = dev;
    ctx.r4.u64 = U32(base, p);
    ctx.r5.u64 = v;
    UFC3_CALL(sub_82376D90, lr_a);
    ctx.r3.u64 = dev;
    ctx.r5.u64 = U32(base, p + 12);
    ctx.r4.u64 = U32(base, p);
    UFC3_CALL(sub_82376BE8, lr_b);
    const uint32_t s = U32(base, p), w = U32(base, p + 12), a = dev + s * 24u + 1164u;
    PutU32(base, a, (U32(base, a) & ~0x01800000u) | ((w << 23) & 0x01800000u));
    OrU64(base, dev + 24, Bit(s + 32u));
  }
}

inline void SetConsts(PPCContext& ctx, uint32_t dev, uint32_t first, uint64_t src, uint32_t count) {
  ctx.r3.u64 = dev;
  ctx.r4.u64 = first;
  ctx.r5.u64 = src;
  ctx.r6.u64 = count;
  ctx.r7.u64 = GroupMask(first, count);
}

inline void CopyBones(uint8_t* base, uint32_t obj, uint32_t dst, uint32_t idx, uint32_t n) {
  const uint32_t remap = U32(base, obj), rows = U32(base, obj + 4), first = U32(base, obj + 8);
  for (; n != 0; --n, idx += 2, dst += 48) {
    const int32_t i = int16_t(U16(base, idx));
    if (i < 0) continue;
    const int32_t b = int16_t(U16(base, remap + ((uint32_t(i) - first) << 1)));
    const uint8_t* s = native_fn::Host(base, rows + uint32_t(b) * 48u);
    const uint8x16_t r0 = vld1q_u8(s), r1 = vld1q_u8(s + 16), r2 = vld1q_u8(s + 32);
    uint8_t* d = native_fn::Host(base, dst);
    vst1q_u8(d, r0);
    vst1q_u8(d + 16, r1);
    vst1q_u8(d + 32, r2);
  }
}

inline void IdentityBones(uint8_t* base, uint32_t dst, uint32_t n) {
  if (n == 0) return;
  alignas(16) static constexpr uint8_t kRow[4][16] = {
      {0x3F, 0x80}, {0, 0, 0, 0, 0x3F, 0x80}, {0, 0, 0, 0, 0, 0, 0, 0, 0x3F, 0x80}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x3F, 0x80}};
  const uint8x16_t x = vld1q_u8(kRow[0]), y = vld1q_u8(kRow[1]), z = vld1q_u8(kRow[2]);
  for (; n != 0; --n, dst += 48) {
    vst1q_u8(native_fn::Host(base, dst), x);
    vst1q_u8(native_fn::Host(base, dst + 16), y);
    vst1q_u8(native_fn::Host(base, dst + 32), z);
  }
  vst1q_u8(native_fn::Host(base, dst), vld1q_u8(kRow[3]));
}

inline void RunDisplayList(PPCContext& ctx, uint8_t* base) {
  ctx.fpscr.disableFlushMode();
  const uint64_t r1 = ctx.r1.u64, lr = ctx.lr;
  PutU32(base, ctx.r1.u32 - 8, uint32_t(ctx.lr));
  PutU32(base, ctx.r1.u32 - 336, ctx.r1.u32);
  ctx.r1.u32 -= 336;
  const uint32_t sp = ctx.r1.u32;
  const uint32_t dev = U32(base, U32(base, ctx.r3.u32 + 16) + 456);
  uint32_t end = U32(base, ctx.r3.u32 + 20);
  uint32_t block = U32(base, kParamBlock), table = U32(base, kParamTable);
  uint32_t ret = 0, ret_end = 0;  // the outer list while a nested one runs
  uint32_t p = ctx.r3.u32 + 32;

  // A packet with a body of [p+4] units: [p, e) are its entries.
  const auto body = [&] {
    const uint32_t n = U32(base, p + 4) << 4;
    p += 16;
    return p + n;
  };
  const auto inline_next = [&] { p += (U32(base, p + 4) + 1u) << 4; };
  for (;;) {
    if (p >= end) {
      if (ret == 0) break;
      p = ret;
      end = ret_end;
      ret = ret_end = 0;
      if (p >= end) break;
    }
    const uint32_t cmd = U32(base, p);
    if ((cmd & 0xFFF0FFF8u) != 0) [[unlikely]] {
      asm volatile("");  // (an unknown packet: the original spins on it too)
      continue;
    }
    switch ((cmd >> 13) | (cmd & 7)) {
#define UFC3_OP(cls, op) case (cls) * 8 + (op)
      UFC3_OP(1, 0): {  // the parameter table: index -> block
        table = p + 16;
        PutU32(base, kParamTable, table);
        uint32_t q = p + (U32(base, p + 8) << 4);
        const uint32_t e = p + ((U32(base, p + 4) + 1u) << 4);
        while (q < e) {
          PutU32(base, table + (U32(base, q + 4) << 2), q + 16);
          q += U32(base, q + 8) << 4;
        }
        p = q;
        break;
      }
      UFC3_OP(1, 1):
        for (const uint32_t e = body(); p < e; p += 16) {
          SetConsts(ctx, dev, U32(base, p), uint64_t(U32(base, p + 4) << 4) + block, U32(base, p + 8));
          UFC3_CALL(sub_82371440, 0x8278BA50);
        }
        break;
      UFC3_OP(1, 2):
        for (const uint32_t e = body(); p < e; p += 16) {
          SetConsts(ctx, dev, U32(base, p), uint64_t(U32(base, p + 4) << 4) + block, U32(base, p + 8));
          UFC3_CALL(sub_82371518, 0x8278BAB4);
        }
        break;
      UFC3_OP(1, 3):
        for (const uint32_t e = body(); p < e; p += 16) {
          SetConsts(ctx, dev, U32(base, p), uint64_t(U32(base, p + 4) << 4) + block, U32(base, p + 8));
          UFC3_CALL(sub_82371440, 0x8278BB18);
          SetConsts(ctx, dev, U32(base, p), uint64_t(U32(base, p + 4) << 4) + block, U32(base, p + 8));
          UFC3_CALL(sub_82371518, 0x8278BB54);
        }
        break;
      UFC3_OP(1, 4):
        for (const uint32_t e = body(); p < e; p += 16) {
          const uint32_t slot = U32(base, p);
          ctx.r3.u64 = dev;
          ctx.r4.u64 = uint64_t(slot) + 16;
          ctx.r5.u64 = U32(base, block + (U32(base, p + 4) << 4));
          ctx.r6.u64 = Bit(slot + 48u);
          UFC3_CALL(sub_8236E9D8, 0x8278BBA4);
        }
        break;
      UFC3_OP(1, 5):
        for (const uint32_t e = body(); p < e; p += 16)
          BindTexture(ctx, base, dev, p, U32(base, block + (U32(base, p + 4) << 4)), 0x8278BBF0, 0x8278BC88, 0x8278BC98);
        break;
      UFC3_OP(2, 0):
        for (const uint32_t e = body(); p < e; inline_next()) {
          SetConsts(ctx, dev, U32(base, p), uint64_t(p) + 16, U32(base, p + 4));
          UFC3_CALL(sub_82371440, 0x8278B6D8);
        }
        break;
      UFC3_OP(2, 1):
        for (const uint32_t e = body(); p < e; inline_next()) {
          SetConsts(ctx, dev, U32(base, p), uint64_t(p) + 16, U32(base, p + 4));
          UFC3_CALL(sub_82371518, 0x8278B744);
        }
        break;
      UFC3_OP(2, 2):
        for (const uint32_t e = body(); p < e; inline_next()) {
          SetConsts(ctx, dev, U32(base, p), uint64_t(p) + 16, U32(base, p + 4));
          UFC3_CALL(sub_82371440, 0x8278B7B4);
          SetConsts(ctx, dev, U32(base, p), uint64_t(p) + 16, U32(base, p + 4));
          UFC3_CALL(sub_82371518, 0x8278B7E8);
        }
        break;
      UFC3_OP(2, 3):
        for (const uint32_t e = body(); p < e; p += 16) {
          const uint32_t slot = U32(base, p);
          ctx.r3.u64 = dev;
          ctx.r4.u64 = uint64_t(slot) + 16;
          ctx.r5.u64 = U32(base, p + 4);
          ctx.r6.u64 = Bit(slot + 48u);
          UFC3_CALL(sub_8236E9D8, 0x8278B840);
        }
        break;
      UFC3_OP(2, 4):
        for (const uint32_t e = body(); p < e; p += 16)
          BindTexture(ctx, base, dev, p, U32(base, p + 4), 0x8278B884, 0x8278B91C, 0x8278B92C);
        break;
      UFC3_OP(3, 0):
        block = U32(base, table + (U32(base, p + 4) << 2));
        PutU32(base, kParamBlock, block);
        p += 16;
        break;
      UFC3_OP(4, 0): {  // SetRenderState_X, through the device's table
        const uint32_t f = U32(base, dev + U32(base, p + 4) + 64);
        ctx.r3.u64 = dev;
        ctx.r4.u64 = U32(base, p + 8);
        CallGuest(ctx, base, f, 0x8278BDB0);
        p += 16;
        break;
      }
      UFC3_OP(4, 1): {  // SetSamplerState_X
        const uint32_t f = U32(base, dev + U32(base, p + 8) + 468);
        ctx.r3.u64 = dev;
        ctx.r5.u64 = U32(base, p + 12);
        ctx.r4.u64 = U32(base, p + 4);
        CallGuest(ctx, base, f, 0x8278BD90);
        p += 16;
        break;
      }
      UFC3_OP(5, 0):
        ctx.r4.u64 = dev;
        ctx.r3.u64 = U32(base, U32(base, p + 4) + 16);
        UFC3_CALL(sub_82FF1F80, 0x8278BD44);
        ctx.r6.u64 = U32(base, p + 16);
        ctx.r5.u64 = U32(base, p + 12);
        ctx.r4.u64 = U32(base, p + 8);
        ctx.r3.u64 = U32(base, p + 4);
        UFC3_CALL(sub_8277D948, 0x8278BD58);
        p += 32;
        break;
      UFC3_OP(5, 1):
        ctx.r3.u64 = U32(base, p + 4);
        UFC3_CALL(sub_8277D9D8, 0x8278BD30);
        p += 16;
        break;
      UFC3_OP(6, 0):
        ctx.r3.u64 = dev;
        ctx.r4.u64 = U32(base, U32(base, p + 4));
        UFC3_CALL(sub_82371BB8, 0x8278BE24);
        p += 16;
        break;
      UFC3_OP(6, 1): {
        const uint32_t n = U32(base, p + 4);
        ctx.r3.u64 = dev;
        ctx.r4.u64 = n;
        ctx.r5.u64 = U32(base, p + 8);
        ctx.r6.u64 = U32(base, p + 12);
        ctx.r7.u64 = U32(base, p + 16);
        ctx.r8.u64 = StreamBit(n);
        UFC3_CALL(sub_82377758, 0x8278BE0C);
        p += 32;
        break;
      }
      UFC3_OP(6, 2):
        ctx.r3.u64 = dev;
        ctx.r4.u64 = U32(base, p + 4);
        UFC3_CALL(sub_82377900, 0x8278BDD8);
        p += 16;
        break;
      UFC3_OP(7, 0): {
        const uint32_t prim = U32(base, p + 4);
        ctx.r3.u64 = dev;
        ctx.r4.u64 = prim;
        ctx.r5.u64 = U32(base, p + 8);
        ctx.r6.u64 = U32(base, p + 12);
        ctx.r7.u64 = IndexCount(base, prim, U32(base, p + 16));
        UFC3_CALL(sub_82384100, 0x8278BFFC);
        p += 32;
        break;
      }
      UFC3_OP(8, 0): {
        ctx.fpscr.disableFlushMode();
        ctx.f1.f64 = double(F32(base, p + 20));
        if (U32(base, U32(base, kDepthOwner) + 196) != 0) ctx.f1.f64 = double(float(double(F32(base, kOne)) - ctx.f1.f64));
        ctx.r3.u64 = dev;
        ctx.r4.u64 = U32(base, p + 4);
        ctx.r5.u64 = U32(base, p + 8);
        ctx.r6.u64 = U32(base, p + 12);
        ctx.r7.u64 = U32(base, p + 16);
        ctx.r9.u64 = U32(base, p + 24);
        ctx.r10.u64 = 0;
        UFC3_CALL(sub_8238E7B8, 0x8278BEAC);
        p += 32;
        break;
      }
      UFC3_OP(8, 1):
        ctx.r3.u64 = U32(base, kGame);
        ctx.r4.u64 = U32(base, p + 4);
        UFC3_CALL(sub_82747A58, 0x8278BEC0);
        p += 16;
        break;
      UFC3_OP(8, 2):
        ctx.r3.u64 = U32(base, kGame);
        ctx.r4.u64 = U32(base, p + 4);
        UFC3_CALL(sub_82747AC0, 0x8278BED0);
        p += 16;
        break;
      UFC3_OP(8, 3):
        ctx.r3.u64 = U32(base, kGame);
        UFC3_CALL(sub_82747B68, 0x8278BEDC);
        p += 16;
        break;
      UFC3_OP(8, 4):
        ctx.r3.u64 = U32(base, kGame);
        UFC3_CALL(sub_82747BC0, 0x8278BEE8);
        p += 16;
        break;
      UFC3_OP(8, 5):
        ctx.r3.u64 = dev;
        ctx.r5.u64 = U32(base, p + 8);
        ctx.r4.u64 = U32(base, p + 4);
        UFC3_CALL(sub_823786F0, 0x8278BEFC);
        p += 16;
        break;
      UFC3_OP(8, 6): {
        ctx.fpscr.disableFlushMode();
        const float unit = F32(base, kByteToUnit);
        const uint32_t argb = U32(base, p + 28);
        PutF32(base, sp + 144, float((argb >> 16) & 0xFF) * unit);
        PutF32(base, sp + 148, float((argb >> 8) & 0xFF) * unit);
        PutF32(base, sp + 152, float(argb & 0xFF) * unit);
        PutF32(base, sp + 156, float(argb >> 24) * unit);
        ctx.f1.f64 = double(F32(base, p + 32));
        if (U32(base, U32(base, kDepthOwner) + 196) != 0) ctx.f1.f64 = double(float(double(F32(base, kOne)) - ctx.f1.f64));
        ctx.r3.u64 = dev;
        ctx.r4.u64 = U32(base, p + 4);
        ctx.r5.u64 = U32(base, p + 8);
        ctx.r6.u64 = U32(base, p + 12);
        ctx.r7.u64 = U32(base, p + 16);
        ctx.r8.u64 = U32(base, p + 20);
        ctx.r9.u64 = U32(base, p + 24);
        ctx.r10.u64 = ctx.r1.u64 + 144;
        PutU32(base, sp + 92, U32(base, p + 36));
        PutU32(base, sp + 100, U32(base, p + 40));
        UFC3_CALL(sub_8238D4F0, 0x8278BFBC);
        p += 48;
        break;
      }
      UFC3_OP(9, 0):  // run the list [p+4, p+8), then come back
        ret_end = end;
        ret = p + 16;
        end = U32(base, p + 8);
        p = U32(base, p + 4);
        break;
      UFC3_OP(10, 0): {
        const uint32_t n = U32(base, p + 8);
        ctx.r3.u64 = dev;
        ctx.r4.u64 = U32(base, p + 4);
        ctx.r5.u64 = Sx(kInlineVerts) + uint64_t((n * 5u) << 2);
        ctx.r6.u64 = U32(base, p + 12);
        UFC3_CALL(sub_823715F0, 0x8278C218);
        p += 16;
        break;
      }
      UFC3_OP(10, 1): {  // the bone palette of a skinned draw
        ctx.r4.u64 = 1;
        ctx.r3.u64 = U32(base, kGame);
        UFC3_CALL(sub_82747178, 0x8278C11C);
        const uint32_t first = U32(base, p + 4), n = U32(base, p + 8), row = first << 4;
        CopyBones(base, ctx.r3.u32, kPalette + row, U32(base, p + 12), n);
        SetConsts(ctx, dev, first, Sx(kPalette) + row, n * 3u);
        ctx.r6.u64 = uint64_t(n) + uint32_t(n << 1);
        UFC3_CALL(sub_82371440, 0x8278C1F0);
        p += 16;
        break;
      }
      UFC3_OP(10, 2): {
        const uint32_t first = U32(base, p + 4), n = U32(base, p + 8), row = first << 4;
        IdentityBones(base, kPalette + row, n);
        SetConsts(ctx, dev, first, Sx(kPalette) + row, n * 3u);
        ctx.r6.u64 = uint64_t(n) + uint32_t(n << 1);
        UFC3_CALL(sub_82371440, 0x8278C10C);
        p += 16;
        break;
      }
      UFC3_OP(11, 0):  // skip
        inline_next();
        break;
#undef UFC3_OP
      default:
        asm volatile("");
        break;
    }
  }
  ctx.fpscr.disableFlushMode();
  ctx.r1.u64 = r1;
  ctx.lr = lr;
}

inline void RunCmdList(PPCContext& ctx, uint8_t* base) {
  const uint64_t r1 = ctx.r1.u64, lr = ctx.lr;
  const uint32_t list = ctx.r3.u32;
  const uint64_t list64 = ctx.r3.u64;
  const uint32_t buf = U32(base, U32(base, kGame) + 44);
  const uint32_t count_at = list + ((buf + 125u) << 2);
  ctx.r3.u64 = 0;
  if (U32(base, count_at) == 0) return;
  const uint32_t first = U32(base, list + ((buf + 123u) << 2));
  if (first == 0) return;
  uint32_t at = U32(base, list + 484);
  uint32_t p = first + (at << 4);
  if (p == 0) return;
  PutU32(base, ctx.r1.u32 - 8, uint32_t(ctx.lr));
  PutU32(base, ctx.r1.u32 - 160, ctx.r1.u32);
  ctx.r1.u32 -= 160;
  uint64_t ran = 0;
  uint32_t done = 0;
  const auto device = [&] { return U32(base, U32(base, p + 4) + 456); };
  while (at < U32(base, list + 480)) {
    const uint32_t type = U32(base, p);
    if (type - 2u > 97u || type == 3 || U32(base, count_at) <= done) break;
    ++done;
    switch (type) {
#define UFC3_CMD_P(t, fn, ret) \
  case t:                      \
    ctx.r3.u64 = p;            \
    UFC3_CALL(fn, ret);        \
    break
#define UFC3_CMD_PL(t, fn, ret) \
  case t:                       \
    ctx.r4.u64 = list64;        \
    ctx.r3.u64 = p;             \
    UFC3_CALL(fn, ret);         \
    break
      case 2:
        ran = 1;
        ctx.r3.u64 = p;
        UFC3_CALL(sub_8277F6C8, 0x82768060);
        break;
      UFC3_CMD_P(4, sub_8277F7E0, 0x8276806C);
      UFC3_CMD_P(5, sub_8277F7F0, 0x82768078);
      UFC3_CMD_P(6, sub_8277F800, 0x82768084);
      UFC3_CMD_P(7, sub_8277F810, 0x82768090);
      UFC3_CMD_P(8, sub_8278CEC0, 0x8276809C);
      UFC3_CMD_P(9, sub_8278CED8, 0x827680A8);
      UFC3_CMD_P(10, sub_8278CEE8, 0x827680B4);
      UFC3_CMD_P(11, sub_8278CEF8, 0x827680C0);
      UFC3_CMD_P(12, sub_82767C30, 0x8276828C);
      UFC3_CMD_P(13, sub_82767C90, 0x82768298);
      UFC3_CMD_P(14, sub_82767D00, 0x827682A4);
      UFC3_CMD_P(27, sub_82781630, 0x827683A0);
      UFC3_CMD_P(28, sub_827818D8, 0x827683AC);
      UFC3_CMD_P(30, sub_82781BE8, 0x82768454);
      UFC3_CMD_P(32, sub_82781D10, 0x82768418);
      UFC3_CMD_P(33, sub_82781EE8, 0x82768424);
      UFC3_CMD_P(34, sub_827820C0, 0x82768430);
      UFC3_CMD_P(35, sub_82782298, 0x8276843C);
      UFC3_CMD_P(36, sub_82782470, 0x82768448);
      UFC3_CMD_P(39, sub_82765298, 0x827680CC);
      UFC3_CMD_P(41, sub_8277F488, 0x827680F0);
      UFC3_CMD_P(42, sub_8277F498, 0x827680FC);
      UFC3_CMD_P(43, sub_8278CDA8, 0x82768158);
      UFC3_CMD_P(44, sub_8278A980, 0x827680D8);
      UFC3_CMD_P(47, sub_827615A0, 0x82768498);
      UFC3_CMD_P(48, sub_827615B0, 0x827684A4);
      UFC3_CMD_P(49, sub_827615C0, 0x827684B0);
      UFC3_CMD_P(50, sub_827615D0, 0x827684BC);
      UFC3_CMD_P(51, sub_8278CB68, 0x827684C8);
      UFC3_CMD_P(52, sub_8278CB78, 0x827684D4);
      UFC3_CMD_P(53, sub_82761338, 0x827684E0);
      UFC3_CMD_P(54, sub_82761700, 0x827684EC);
      UFC3_CMD_P(55, sub_82761390, 0x827684F8);
      UFC3_CMD_P(57, sub_827613E8, 0x827685F0);
      UFC3_CMD_P(58, sub_82761438, 0x827685FC);
      UFC3_CMD_P(59, sub_82761AF8, 0x827686C0);
      UFC3_CMD_P(60, sub_82761B60, 0x827686CC);
      UFC3_CMD_P(61, sub_82761BD0, 0x827686D8);
      UFC3_CMD_P(62, sub_82761BE0, 0x827686E4);
      UFC3_CMD_P(63, sub_8278C918, 0x827685D8);
      UFC3_CMD_P(64, sub_8278CA40, 0x827685E4);
      UFC3_CMD_P(65, sub_8278CDC0, 0x8276812C);
      UFC3_CMD_P(67, sub_8278B0F0, 0x827686F0);
      UFC3_CMD_P(68, sub_8278B140, 0x827686FC);
      UFC3_CMD_P(69, sub_8278B180, 0x82768708);
      UFC3_CMD_P(82, sub_8277F230, 0x82768200);
      UFC3_CMD_P(84, sub_8277E9E0, 0x82768164);
      UFC3_CMD_P(85, sub_82785B58, 0x82768170);
      UFC3_CMD_P(86, sub_8278CCF8, 0x82768280);
      UFC3_CMD_P(87, sub_8278C8B8, 0x8276866C);
      UFC3_CMD_P(88, sub_8278C6F8, 0x82768678);
      UFC3_CMD_P(89, sub_827579B0, 0x82768608);
      UFC3_CMD_P(90, sub_82757AB0, 0x82768614);
      UFC3_CMD_P(91, sub_82757AC0, 0x82768620);
      UFC3_CMD_P(92, sub_82779EF8, 0x8276862C);
      UFC3_CMD_P(93, sub_82779F40, 0x82768638);
      UFC3_CMD_P(94, sub_82779F88, 0x82768644);
      UFC3_CMD_P(95, sub_8278C658, 0x82768684);
      UFC3_CMD_P(96, sub_8278C668, 0x82768690);
      UFC3_CMD_P(97, sub_8278B588, 0x8276869C);
      UFC3_CMD_P(99, sub_8278B0C8, 0x82768714);
      UFC3_CMD_PL(18, sub_82780928, 0x827683CC);
      UFC3_CMD_PL(20, sub_82780A58, 0x82768334);
      UFC3_CMD_PL(21, sub_82780C28, 0x82768344);
      UFC3_CMD_PL(22, sub_82780E00, 0x82768354);
      UFC3_CMD_PL(23, sub_82780FD8, 0x82768364);
      UFC3_CMD_PL(24, sub_827811B0, 0x82768374);
      UFC3_CMD_PL(25, sub_827813B0, 0x82768384);
      UFC3_CMD_PL(26, sub_827813F8, 0x82768394);
      UFC3_CMD_PL(29, sub_827819B8, 0x827683BC);
      UFC3_CMD_PL(37, sub_82782670, 0x82768464);
#undef UFC3_CMD_P
#undef UFC3_CMD_PL
      case 15:
        ctx.r3.u64 = U32(base, p + 20);
        UFC3_CALL(sub_8277D9D8, 0x827682B8);
        break;
      case 16:
        ctx.r3.u64 = U32(base, p + 20);
        UFC3_CALL(sub_8277B070, 0x827682CC);
        break;
      case 17:
        ctx.r3.u64 = U32(base, p + 20);
        ctx.r4.u64 = U32(base, p + 24);
        ctx.r5.u64 = uint64_t(p) + 32;
        UFC3_CALL(sub_8277DE98, 0x827682E8);
        break;
      case 19:
        SetConsts(ctx, U32(base, list + 456), U32(base, p + 16), uint64_t(p) + 32, U32(base, p + 20));
        UFC3_CALL(sub_82371440, 0x82768324);
        break;
      case 31:
        if (p + 32 == 0) break;
        SetConsts(ctx, U32(base, list + 456), U32(base, p + 16), uint64_t(p) + 32, U32(base, p + 20));
        UFC3_CALL(sub_82371518, 0x8276840C);
        break;
      case 38:
        ctx.r3.u64 = device();
        ctx.r4.u64 = U32(base, p + 16);
        ctx.r5.u64 = U32(base, p + 20);
        ctx.r6.u64 = U32(base, p + 24);
        UFC3_CALL(sub_82371D40, 0x82768660);
        break;
      case 40:
        ctx.r3.u64 = U32(base, p + 16);
        UFC3_CALL(sub_82767D60, 0x827680E4);
        break;
      case 45:
        ctx.r3.u64 = device();
        ctx.r4.u64 = uint64_t(p) + 16;
        UFC3_CALL(sub_82377610, 0x8276848C);
        break;
      case 46:
        ctx.r3.u64 = device();
        ctx.r4.u64 = uint64_t(p) + 16;
        UFC3_CALL(sub_82377F58, 0x82768478);
        break;
      case 56:
        if (const uint32_t o = U32(base, U32(base, p + 16)); o != 0) {
          ctx.r3.u64 = o;
          UFC3_CALL(sub_8236C538, 0x82768514);
        }
        break;
      case 66: {
        const uint32_t slot = U32(base, p + 20);
        ctx.r3.u64 = device();
        ctx.r4.u64 = slot;
        ctx.r5.u64 = U32(base, p + 16);
        ctx.r6.u64 = Bit(slot + 32u);
        UFC3_CALL(sub_8236E9D8, 0x82768120);
        break;
      }
      case 70:
        ctx.r3.u64 = device();
        ctx.r4.u64 = U32(base, U32(base, p + 20));
        UFC3_CALL(sub_82371BB8, 0x8276814C);
        break;
      case 71: {
        const uint32_t out = U32(base, p + 24);
        ctx.r5.u64 = 0;
        ctx.r4.u64 = U32(base, p + 20);
        ctx.r3.u64 = U32(base, p + 16);
        UFC3_CALL(sub_8236B478, 0x8276852C);
        PutU32(base, out, ctx.r3.u32);
        break;
      }
      case 72:
      case 76:
        if (const uint32_t o = U32(base, p + 16); o != 0) {
          ctx.r3.u64 = o;
          UFC3_CALL(sub_8236C538, 0x82768544);
        }
        break;
      case 73: {
        const uint32_t out = U32(base, p + 20);
        ctx.r3.u64 = U32(base, U32(base, p + 16));
        ctx.r4.u64 = ctx.r5.u64 = ctx.r6.u64 = 0;
        UFC3_CALL(sub_8236C5B8, 0x82768564);
        PutU32(base, out, ctx.r3.u32);
        break;
      }
      case 74:
        ctx.r3.u64 = U32(base, U32(base, p + 16));
        UFC3_CALL(sub_8236B540, 0x82768578);
        break;
      case 75: {
        const uint32_t out = U32(base, p + 28);
        ctx.r6.u64 = 0;
        ctx.r5.u64 = U32(base, p + 24);
        ctx.r4.u64 = U32(base, p + 20);
        ctx.r3.u64 = U32(base, p + 16);
        UFC3_CALL(sub_8236B550, 0x82768594);
        PutU32(base, out, ctx.r3.u32);
        break;
      }
      case 77: {
        const uint32_t out = U32(base, p + 20);
        ctx.r6.u64 = ctx.r4.u64 = 0;
        ctx.r5.u64 = U32(base, p + 24);
        ctx.r3.u64 = U32(base, U32(base, p + 16));
        UFC3_CALL(sub_8236C608, 0x827685B8);
        PutU32(base, out, ctx.r3.u32);
        break;
      }
      case 78:
        ctx.r3.u64 = U32(base, U32(base, p + 16));
        UFC3_CALL(sub_8236B600, 0x827685CC);
        break;
      case 79:
        ctx.r3.u64 = device();
        ctx.r4.u64 = U32(base, p + 16);
        UFC3_CALL(sub_82377900, 0x82768184);
        break;
      case 80: {
        const uint32_t n = U32(base, p + 16);
        ctx.r3.u64 = device();
        ctx.r4.u64 = n;
        ctx.r5.u64 = U32(base, p + 20);
        ctx.r6.u64 = U32(base, p + 24);
        ctx.r7.u64 = U32(base, p + 28);
        ctx.r8.u64 = StreamBit(n);
        UFC3_CALL(sub_82377758, 0x827681BC);
        break;
      }
      case 81: {
        const uint32_t prim = U32(base, p + 16);
        ctx.r3.u64 = device();
        ctx.r4.u64 = prim;
        ctx.r5.u64 = U32(base, p + 20);
        ctx.r6.u64 = U32(base, p + 24);
        ctx.r7.u64 = IndexCount(base, prim, U32(base, p + 28));
        UFC3_CALL(sub_82384100, 0x827681F4);
        break;
      }
      case 83: {  // stream + index buffer + draw
        const uint32_t dev = U32(base, list + 456), n = U32(base, p + 16);
        ctx.r3.u64 = dev;
        ctx.r4.u64 = n;
        ctx.r5.u64 = U32(base, p + 20);
        ctx.r6.u64 = U32(base, p + 24);
        ctx.r7.u64 = U16(base, p + 28);
        ctx.r8.u64 = StreamBit(n);
        UFC3_CALL(sub_82377758, 0x82768238);
        ctx.r3.u64 = dev;
        ctx.r4.u64 = U32(base, p + 44);
        UFC3_CALL(sub_82377900, 0x82768244);
        const uint32_t prim = U16(base, p + 30);
        ctx.r3.u64 = dev;
        ctx.r4.u64 = prim;
        ctx.r5.u64 = U32(base, p + 32);
        ctx.r6.u64 = U32(base, p + 36);
        ctx.r7.u64 = IndexCount(base, prim, U32(base, p + 40));
        UFC3_CALL(sub_82384100, 0x82768274);
        break;
      }
      case 98: {
        const uint32_t f = U32(base, p + 16);
        ctx.r3.u64 = uint64_t(p) + 32;
        CallGuest(ctx, base, f, 0x827686B4);
        break;
      }
      default:
        __builtin_unreachable();
    }
    const uint32_t step = U32(base, p + 8) + 1u;
    if (step == 0) break;
    at = step + U32(base, list + 484);
    PutU32(base, list + 484, at);
    p += step << 4;
    if (p == 0) break;
  }
  ctx.r3.u64 = ran;
  ctx.r1.u64 = r1;
  ctx.lr = lr;
}
#undef UFC3_CALL

struct CmdListSpec {
  static constexpr const char* kName = "cmd_list";
  static constexpr uint32_t kGuest = 0x82767DE0;
  static constexpr uint32_t kRegs = native_fn::kR3;
  static constexpr bool kStrictVerify = false;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_cmd_list)); }
  static bool VerifyEligible(const PPCContext&, uint8_t*) { return false; }  // the callees draw: never run twice
  static void Writes(const PPCContext&, uint8_t*, native_fn::Ranges&) {}
  static void Native(PPCContext& ctx, uint8_t* base) { RunCmdList(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { RunCmdList(ctx, base); }
};

struct DisplayListSpec {
  static constexpr const char* kName = "display_list";
  static constexpr uint32_t kGuest = 0x8278B588;
  static constexpr uint32_t kRegs = 0;
  static constexpr bool kStrictVerify = false;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_display_list)); }
  static bool VerifyEligible(const PPCContext&, uint8_t*) { return false; }
  static void Writes(const PPCContext&, uint8_t*, native_fn::Ranges&) {}
  static void Native(PPCContext& ctx, uint8_t* base) { RunDisplayList(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { RunDisplayList(ctx, base); }
};

}  // namespace ufc3::nf_render_cmd
