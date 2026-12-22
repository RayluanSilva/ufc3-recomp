// ufc3 (2026-12-22): native version of the draw packet builder of the deferred command lists (sub_8276E778), written from the
// UFC listing and its generated C++ (DEFINE_REX_FUNC(sub_8276E778)). The game built it without optimization: every local is a
// load / store of a big-endian word on the guest stack (about 1,000 of its 1,731 instructions); here they are host registers.
//
// r3 = O, the draw item; r4 = C, the recording context (one per thread: C+492 + 4 f = its buffer of frame f, C+488 = the write
//   position in 16-byte units, C+500 + 4 f = its packet count; f = [0x833C80B4] + 40). Returns r3 = 1. Caller: sub_82775C48.
//   1. sub_8273E658 (a shader constant, O+364); C's virtual +104 when O+1144; the bone matrices (sub_82768DE0, with the used-bone
//      bytes of sub_82768B20 on the stack when O has none of its own).
//   2. One packet at the write position: a 32-byte header (type 97, +8 = its size, +16 = C, +20 = its end, +24 = the last block
//      with a count, +28 = the first command) and the commands (16 or 32 bytes each, "type, arguments"; the words a command does
//      not use are left as they are in the buffer):
//        the parameter blocks (A = O+800: A+4 blocks of 104 bytes at A+12): per block, for the vertex and the pixel shader, the
//        float parameters (rows of 1..4 words, laid out with a stride of 4 words) and the textures (virtual +20 of the object);
//        per pass (2 when O+368 == 2, with their render state commands) and visible submesh (O+696 of 184 bytes): shaders, cull
//        mode, the surface / vector commands after a shader change, fill mode, declaration, parameter block, constants, vertex
//        streams, indices, draw.
//   3. The packet is counted (C+500, C+488), then, for two passes, six states are put back through C's virtuals.
//
// Threads: it runs on CGameWorkThread and CCharaDrawThread, each with its own C; no lock, no barrier, no atomic in the original,
//   and none here. The packet becomes visible by C+500 / C+488, still written after all of it (as plain stores, like the original).
// Assumed: the command buffer does not overlap O, its tables or the parameter values (fields read in a loop are read once here,
//   but again after every call that could change them).
// Guest calls kept, with the original's r1, lr and arguments: sub_8273E658, sub_82768B20, sub_82768DE0, sub_8275D860 and all the
//   indirect ones. One-load getters (none hooked) are inlined: 82A785B8, 82D403C8, 829F93F0, 82CABF20, 823D6B20, 82961F88,
//   82A78590, 8294BFD0, 823D43D8, 82768A08, 82768CE0, 82768CE8, 82768D00, 8274BFC0.
// FP mode: flush-to-zero goes off where the original loads a float (it is only ever moved, never computed with).
// Falls back to the original when r1 is not 16-byte aligned.
// Not reproduced (lean): the dead stack, the volatile registers left, r4..r10 leftovers at indirect calls (not arguments).
//
// Verify in game: only for a context that records (C+456 == [0x833B98B8] + 144: the callees then write only C and its buffer).
//   The virtual getters (textures, +76 of O+304) run twice then; that they have no side effects is not proven, so
//   there is no in-game verify by default; default lean since v0.2.4 (offline check + fights played with it on).
//
// Offline check (tools/equiv/equiv_draw_item_build.cpp on the phone, 2026-12-22): 2 x 25,000 cases (seeds 1, 2), 0 differences in
//   memory, call log (arguments, order, memory at each call), r3, non-volatile registers and FP mode; every line of the original
//   was reached (llvm-cov). Speed (same harness, empty stand-ins, 2 blocks and 2 submeshes): about 1430 -> 340 ns.
//
// --ufc3_nf_draw_item_build = off | verifylean | lean.

#pragma once

#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>

#include "ufc3_pch.h"  // REX_CALL_INDIRECT_FUNC
#include "../native_fn.h"

REXCVAR_DECLARE(std::string, ufc3_nf_draw_item_build);

REX_EXTERN(__imp__sub_8276E778);
REX_EXTERN(sub_8273E658);
REX_EXTERN(sub_82768B20);
REX_EXTERN(sub_82768DE0);
REX_EXTERN(sub_8275D860);

namespace ufc3::nf_draw_item_build {

constexpr uint32_t kFrameSize = 1504;
constexpr uint32_t kConstTable = 0x833C7CE0, kDevice = 0x833B98B8, kFrame = 0x833C80B4;
constexpr uint32_t kFillModes = 0x833220FC, kVec = 0x820E1720, kZ = 0x82139DDC, kW = 0x8217AB68;

inline uint32_t U32(const uint8_t* base, uint32_t a) {
  uint32_t u;
  std::memcpy(&u, base + a, 4);
  return __builtin_bswap32(u);
}
inline void Put(uint8_t* base, uint32_t a, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(base + a, &v, 4);
}
inline void Move(uint8_t* base, uint32_t to, uint32_t from, uint32_t bytes) {  // bytes: 4 or 16
  uint8_t t[16];
  std::memcpy(t, base + from, bytes);
  std::memcpy(base + to, t, bytes);
}

// The write position and the commands.
struct Out {
  uint8_t* base;
  uint32_t cur, packet, block;
  void W(uint32_t off, uint32_t v) { Put(base, cur + off, v); }
  void Cmd2(uint32_t type, uint32_t a) { W(0, type); W(4, a); cur += 16; }
  void Cmd3(uint32_t type, uint32_t a, uint32_t b) { W(0, type); W(4, a); W(8, b); cur += 16; }
  void Cmd4(uint32_t type, uint32_t a, uint32_t b, uint32_t c) { W(0, type); W(4, a); W(8, b); W(12, c); cur += 16; }
  void Cmd5(uint32_t type, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    W(0, type); W(4, a); W(8, b); W(12, c); W(16, d); cur += 32;
  }
  void State(uint32_t reg, uint32_t v) { Cmd3(0x40000, reg, v); }
  void Vec(uint32_t reg, uint32_t from) {
    W(0, reg);
    W(4, 1);
    Move(base, (cur + 16) & ~15u, from & ~15u, 16);
    cur += 32;
  }
  void Begin(uint32_t type) {  // a counted block: its count is the 16-byte units after its first one
    W(0, type);
    Put(base, packet + 24, cur);
    block = cur;
    cur += 16;
  }
  void End() { Put(base, block + 4, uint32_t(int32_t(cur - (block + 16)) >> 4)); }
};

inline void CallVirtual(PPCContext& ctx, uint8_t* base, uint32_t object, uint32_t slot, uint32_t lr) {
  const uint32_t fn = U32(base, U32(base, object) + slot);
  ctx.r3.u64 = object;
  ctx.ctr.u64 = fn;
  ctx.lr = lr;
  REX_CALL_INDIRECT_FUNC(fn);
}

// The parameter blocks: rows of col .. col + n words, one row per 16 bytes.
inline void Rows(uint8_t* base, uint32_t desc, uint32_t from, uint32_t to) {
  const uint32_t w = U32(base, desc + 4);
  const uint32_t words = ((w >> 5) & 3) + 1, rows = ((w >> 9) & 0x3FF) + 1;
  to += 4 * ((w >> 7) & 3);
  if (words == 4) {
    for (uint32_t i = 0; i < rows; ++i, from += 16, to += 16) Move(base, to, from, 16);
    return;
  }
  for (uint32_t i = 0; i < rows; ++i, to += 16)
    for (uint32_t k = 0; k < words; ++k, from += 4) Move(base, to + 4 * k, from, 4);
}

inline void Params(PPCContext& ctx, uint8_t* base, uint32_t a, Out& out) {
  for (int32_t i = 0; i < int32_t(U32(base, a + 4)); ++i) {
    const uint32_t e = U32(base, a + 12) + 104u * uint32_t(i);
    const uint32_t size = U32(base, e + 96) + 1;
    out.W(4, uint32_t(i));
    out.W(8, size);
    const uint32_t data = out.cur + 16;
    out.cur += size * 16;
    for (uint32_t j = 0; j < 24; j += 12) {
      const int32_t floats = int32_t(U32(base, e + j));
      if (floats > 0) {
        const uint32_t origin = U32(base, e + 100);  // (again: a texture getter of the first shader may have run)
        uint32_t rec = U32(base, e + 24 + j);
        for (int32_t k = 0; k < floats; ++k, rec += 12) {
          const uint32_t from = U32(base, rec + 4);
          if (!from) continue;
          ctx.fpscr.disableFlushMode();
          Rows(base, U32(base, rec), from, data + ((U32(base, rec + 8) - origin) & ~3u));
        }
      }
      for (int32_t k = 0; k < int32_t(U32(base, e + j + 8)); ++k) {
        const uint32_t rec = U32(base, e + 24 + j + 8) + 12u * uint32_t(k);
        const uint32_t from = U32(base, rec + 4);
        if (!from) continue;
        const uint32_t index = U32(base, from);
        const uint32_t to = data + ((U32(base, rec + 8) - U32(base, e + 100)) & ~3u);
        Put(base, to, 0);
        if (index == 0xFFFFFFFFu) continue;
        if (const uint32_t t = U32(base, a + 36)) {
          if (const uint32_t object = U32(base, t + 8 * index + 4)) {
            CallVirtual(ctx, base, object, 20, 0x8276ED3C);
            Put(base, to, ctx.r3.u32);
            continue;
          }
        }
        if (const uint32_t t = U32(base, a + 28)) {
          if (const uint32_t object = U32(base, t + 4 * index)) {
            CallVirtual(ctx, base, object, 20, 0x8276EDAC);
            Put(base, to, ctx.r3.u32);
          }
        }
      }
    }
  }
}

// After the first shader change of the packet: the current render target's textures (none in most passes).
inline void Targets(PPCContext& ctx, uint8_t* base, Out& out) {
  ctx.r3.s64 = -1;
  ctx.lr = 0x8276F568;
  sub_8275D860(ctx, base);
  const uint32_t t = ctx.r3.u32;
  if (U32(base, t + 2340)) {
    out.Begin(0x20004);
    out.Cmd4(12, U32(base, t + 2336), 2, 1);
    out.End();
  } else if (const uint32_t depth = U32(base, t + 2100)) {
    out.Begin(0x20003);
    out.Cmd4(0, depth, 2, 0);
    out.End();
    out.Begin(0x20004);
    out.Cmd4(11, depth, 2, 1);
    out.Cmd4(12, depth, 2, 1);
    out.End();
  }
  if (U32(base, t + 2464)) {
    if (const uint32_t s = U32(base, t + 4 * (U32(base, t + 2468) + 613))) {
      out.Begin(0x20004);
      out.Cmd4(13, s, 2, 1);
      out.End();
      out.Cmd4(0x40001, 13, 28, 0);
    }
  }
}

inline void Build(PPCContext& ctx, uint8_t* base) {
  const uint32_t o = ctx.r3.u32, c = ctx.r4.u32;
  const uint64_t entry_r1 = ctx.r1.u64, entry_lr = ctx.lr;
  const uint32_t sp = ctx.r1.u32 - kFrameSize;
  Put(base, ctx.r1.u32 - 8, uint32_t(entry_lr));
  Put(base, sp, ctx.r1.u32);
  Put(base, sp + 1524, o);  // the caller's parameter area
  Put(base, sp + 1532, c);
  ctx.r1.u64 = (entry_r1 & 0xFFFFFFFF00000000ull) | sp;

  ctx.r3.u64 = U32(base, kConstTable);
  ctx.r5.s64 = 48;
  ctx.r6.u64 = uint64_t(o) + 364;
  ctx.lr = 0x8276E7B8;
  sub_8273E658(ctx, base);
  if (U32(base, o + 1144)) {
    ctx.r4.u64 = U32(base, c + 152) == 1 ? 2 : 1;
    ctx.r5.s64 = 0;
    CallVirtual(ctx, base, c, 104, 0x8276E804);
  }
  uint32_t used;
  if (U32(base, o + 1164)) {
    used = U32(base, o + 1168);
    ctx.lr = 0x8276E838;
  } else {
    used = sp + 128;
    ctx.r3.u64 = o;
    ctx.r4.u64 = used;
    ctx.r5.s64 = 512;
    ctx.r6.s64 = 0;
    ctx.lr = 0x8276E850;
    sub_82768B20(ctx, base);
    ctx.lr = 0x8276E870;
  }
  ctx.r3.u64 = c;
  ctx.r4.u64 = U32(base, o + 188);
  ctx.r5.u64 = U32(base, o + 400);
  ctx.r6.u64 = used;
  ctx.r7.s64 = 0;
  sub_82768DE0(ctx, base);

  // The packet header.
  const uint32_t a = o + 800;
  const uint32_t packet = U32(base, c + 492 + 4 * U32(base, U32(base, kFrame) + 40)) + 16 * U32(base, c + 488);
  Out out{base, packet + 32, packet, packet + 32};
  Put(base, packet, 97);
  Put(base, packet + 8, 0);
  Put(base, packet + 16, c);
  Put(base, packet + 28, out.cur);
  Put(base, packet + 24, out.cur);
  const uint32_t index_units = (4 * U32(base, a + 4) + 15) / 16 + 1;
  out.W(0, 0x10000);
  out.W(8, index_units);
  out.cur += 16 * index_units;
  Params(ctx, base, a, out);
  out.End();

  const uint32_t s36 = U32(base, c + 36), s44 = U32(base, c + 44), s40 = U32(base, c + 40), s108 = U32(base, c + 108),
                 s140 = U32(base, c + 140), s120 = U32(base, c + 120);
  const uint32_t first_const = (U32(base, o + 896) == 1 ? 1u : 0u) + U32(base, o + 1148);
  CallVirtual(ctx, base, U32(base, o + 304), 76, 0x8276EEA0);
  const uint32_t mesh = ctx.r3.u32;
  const uint32_t visible = U32(base, o + 632);
  const uint32_t cull_on = U32(base, c + 152) == 1 ? 2 : 6;
  const bool two = U32(base, o + 368) == 2;
  const int32_t submeshes = int32_t(U32(base, o + 696));
  const uint32_t lod = U32(base, o + 336);

  uint32_t vs = 0, ps = ~0u, cull = ~0u, fill = ~0u, decl = 0;
  bool first = true, first_tess = true;
  for (int pass = 0; pass < (two ? 2 : 1); ++pass) {
    if (two && pass == 1) {
      out.State(48, 0);
      out.State(96, 1);
      out.State(104, 1);
      out.State(100, 240);
      if (s108 == 2) out.State(44, 4);
      else if (s108 == 6) out.State(44, 1);
    } else if (two) {
      out.State(48, 1);
      out.State(96, 1);
      out.State(104, 6);
      out.State(100, 240);
      switch (s108) {
        case 2: out.State(44, 6); break;
        case 3: out.State(44, 4); break;
        case 5: out.State(44, 1); break;
        case 6: out.State(44, 3); break;
        default: break;
      }
    }
    if (submeshes <= 0) {
      if (vs) out.Cmd2(0x50001, vs);
      continue;
    }
    // (sub_8275D860, the only call in the loop, stores nothing outside its frame)
    const uint32_t sub_table = U32(base, mesh + 20), shaders = U32(base, o + 744 + 4 * lod), decls_at = o + 752 + 4 * lod;
    for (uint32_t m = 0; m < uint32_t(submeshes); ++m) {
      const uint32_t sub = sub_table + 184 * m;
      if (!U32(base, visible + 4 * U32(base, sub + 96))) continue;
      const uint32_t new_vs = U32(base, shaders + 4 * m);
      if (!new_vs) continue;
      const uint32_t new_ps = U32(base, sub + 144), new_cull = U32(base, sub + 140) & 2;
      const uint32_t streams = U32(base, sub + 100);
      const bool changed = new_vs != vs || new_ps != ps;
      if (changed && vs) out.Cmd2(0x50001, vs);
      if (new_cull != cull) {
        out.State(56, new_cull ? cull_on : 0);
        cull = new_cull;
      }
      if (changed) {
        out.Cmd5(0x50000, new_vs, new_ps, first_const, 0);
        vs = new_vs;
        ps = new_ps;
        if (first) {
          Targets(ctx, base, out);
          first = false;
        }
        if (first_tess && int32_t(streams) > 1 && lod) {
          if (U32(base, o + 1396) != 0xFFFFFFFFu) {
            out.Begin(0x20000);
            ctx.fpscr.disableFlushMode();
            out.W(0, U32(base, o + 1396));
            out.W(4, 1);
            uint8_t v[16];
            std::memcpy(v, base + o + 340, 8);
            std::memcpy(v + 8, base + kZ, 4);
            std::memcpy(v + 12, base + kW, 4);
            std::memcpy(base + ((out.cur + 16) & ~15u), v, 16);
            out.cur += 32;
            out.End();
          }
          first_tess = false;
        }
        out.Begin(0x20002);
        out.Vec(189, o + 384);
        out.Vec(190, o + 384);
        out.End();
        out.Begin(0x20001);
        out.Vec(191, kVec);
        out.End();
      }
      const uint32_t new_fill = U32(base, sub + 92);
      if (new_fill != fill) {
        out.Cmd4(0xA0000, 0, U32(base, kFillModes + 4 * new_fill), 5);
        fill = new_fill;
      }
      const uint32_t new_decl = U32(base, U32(base, decls_at) + 4 * m);
      if (new_decl != decl) {
        out.Cmd2(0x60000, new_decl);
        decl = new_decl;
      }
      const uint32_t block = U32(base, U32(base, a + 24) + 4 * m);
      out.Cmd2(0x30000, block);
      const uint32_t range = U32(base, a + 52) + 12 * U32(base, U32(base, a + 56) + 4 * block);
      const uint32_t begin = U32(base, range + 4);
      out.Cmd3(0x90000, begin, begin + U32(base, range + 8));
      out.Cmd4(0xA0001, 74, U32(base, sub + 8), U32(base, o + 764) + 40 * m);

      const uint32_t geo = U32(base, o + 676);
      const uint32_t vbs = U32(base, U32(base, geo + 32) + 4 * m);
      if (int32_t(streams) > 1) {
        const uint32_t mask = U32(base, o + 332);
        uint32_t slot = 1;
        for (uint32_t s = 1; s < streams; ++s) {
          const uint32_t bit = (s - 1) & 0x3F;
          if (bit >= 32 || !((mask >> bit) & 1)) continue;
          out.Cmd5(0x60001, slot++, U32(base, vbs + 4 * s), 0, 12);
        }
      }
      out.Cmd2(0x60002, U32(base, U32(base, geo + 36) + 4 * m));
      out.Cmd5(0x60001, 0, U32(base, vbs), 0, U32(base, U32(base, geo + 20) + 8 * m + 4));
      uint16_t count;
      std::memcpy(&count, base + U32(base, geo + 24) + 2 * m, 2);
      out.Cmd5(0x70000, 6, 0, 0, uint32_t(int32_t(int16_t(__builtin_bswap16(count))) - 2));
    }
    if (vs) out.Cmd2(0x50001, vs);
  }

  // The end: the size, then the context's packet count and write position.
  const uint32_t units = (out.cur - packet) / 16;
  Put(base, packet + 20, out.cur);
  Put(base, packet + 8, units);
  const uint32_t count_at = c + 500 + 4 * U32(base, U32(base, kFrame) + 40);
  Put(base, count_at, U32(base, count_at) + 1);
  Put(base, c + 488, U32(base, c + 488) + units + 1);
  if (two) {
    const auto restore = [&](uint32_t slot, uint32_t v, uint32_t lr) {
      ctx.r4.u64 = v;
      ctx.r5.s64 = 1;
      CallVirtual(ctx, base, c, slot, lr);
    };
    restore(92, s140, 0x827701D0);
    restore(12, s36, 0x827701F0);
    restore(16, s40, 0x82770210);
    restore(20, s44, 0x82770230);
    restore(60, s108, 0x82770250);
    restore(72, s120, 0x82770270);
  }
  ctx.r3.s64 = 1;
  ctx.r1.u64 = entry_r1;
  ctx.lr = uint32_t(entry_lr);
}

inline void Run(PPCContext& ctx, uint8_t* base) {
  if (ctx.r1.u32 & 15) [[unlikely]] {
    __imp__sub_8276E778(ctx, base);
    return;
  }
  Build(ctx, base);
}

struct Spec {
  static constexpr const char* kName = "draw_item_build";
  static constexpr uint32_t kGuest = 0x8276E778;
  static constexpr uint32_t kRegs = native_fn::kR3;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_draw_item_build)); }
  // An upper bound of what the call appends to the buffer (packet and callees), in bytes; 0 = not plausible.
  static uint32_t Bound(const PPCContext& ctx, uint8_t* base) {
    const uint32_t o = ctx.r3.u32;
    const uint32_t blocks = U32(base, o + 804), submeshes = U32(base, o + 696), bones = U32(base, o + 188);
    if (blocks > 1024 || submeshes > 1024 || bones > 512) return 0;
    uint64_t n = 4096 + 52ull * bones + 4ull * blocks;
    for (uint32_t i = 0; i < blocks; ++i) n += 16ull * (uint64_t(U32(base, U32(base, o + 812) + 104 * i + 96)) + 1);
    n += 2ull * submeshes * (640 + 32 * 16);  // (up to 16 vertex streams)
    return n > 1u << 20 ? 0 : uint32_t(n);
  }
  static bool VerifyEligible(const PPCContext& ctx, uint8_t* base) {
    return U32(base, ctx.r4.u32 + 456) == U32(base, U32(base, kDevice) + 144) && Bound(ctx, base) != 0;
  }
  static void Writes(const PPCContext& ctx, uint8_t* base, native_fn::Ranges& out) {
    const uint32_t c = ctx.r4.u32;
    out.Add(ctx.r1.u32 + 20, 12);
    out.Add(c, 512);
    out.Add(U32(base, c + 492 + 4 * U32(base, U32(base, kFrame) + 40)) + 16 * U32(base, c + 488), Bound(ctx, base));
  }
  static void Native(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
};

}  // namespace ufc3::nf_draw_item_build
