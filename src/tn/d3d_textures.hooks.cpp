// d3d_textures.hooks.cpp: the strong definitions of d3d_textures.h (hooks). UFC 3 port of wwe2k14-recomp src/d3d_textures.hooks.cpp
// (group "tex"; map scratchpad tn/map_D_tex.md). Dropped: the WWE engine unmap hook 0x82BD47F0 and the movie plane flush hook 0x827FB540.
#include "d3d_textures.h"

namespace wwe2k14::d3d_tex {
// ------------------------------------------------------------------------------------------------------------------------------
// The hooks
// ------------------------------------------------------------------------------------------------------------------------------
// 0x8236E658 (UFC: 2K14 0x82CA87C0 -> 0x8236E658) create texture (r3 width, r4 height, r5 depth / array, r6 levels, r7 allocation flag,
// r8 format word, r9 0, r10 type code; returns the object in r3 or 0; map H 1.1): the original runs, the object is registered at its return.
REX_HOOK_RAW(sub_8236E658) {
  if (!Mode()) {
    __imp__sub_8236E658(ctx, base);
    return;
  }
  const uint32_t lr = uint32_t(ctx.lr);
  const uint32_t args[8] = {ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32, ctx.r9.u32, ctx.r10.u32};
  __imp__sub_8236E658(ctx, base);
  OnCreate(base, ctx.r3.u32, lr, args);
}

// 0x8236BF48 (UFC: 2K14 0x82CAD760 -> 0x8236BF48) destroy resource (r3 = the resource; every kind goes through it, only registered
// textures are acted on): the id is retired before the library waits for the GPU and frees the blocks.
REX_HOOK_RAW(sub_8236BF48) {
  if (Mode()) OnDestroy(base, ctx.r3.u32);
  __imp__sub_8236BF48(ctx, base);
}

// 0x8236DD50 (UFC: 2K14 0x82CA7EB8 -> 0x8236DD50) the library's texture lock core (reached by branch from LockRect 0x8236E4C0 and the
// surface lock 0x8236E948): r3 the texture, r5 face / slice, r6 level. 2K14 ran readback_ours::OnLock here (the WWE read-back site
// table, renderer_game/): WWE-only, so in UFC this is a pass-through - the hook point for a UFC read-back table later.
REX_HOOK_RAW(sub_8236DD50) {
  __imp__sub_8236DD50(ctx, base);
}

// 0x8236CA08 (UFC: 2K14 0x82CA6BE0 -> 0x8236CA08) the unlock flush (r3 = the texture header): the engine says the object's memory was
// written. Trace: which objects, when relative to the first bind. Cut: a Changed item for a defined object.
// (2K14 called rdr_scene::live::guest_tex_dirty::NoteFlush first: WWE scene_live, dropped.)
REX_HOOK_RAW(sub_8236CA08) {
  const int mode = Mode();
  if (!mode) {
    __imp__sub_8236CA08(ctx, base);
    return;
  }
  const uint32_t addr = ctx.r3.u32;
  const uint32_t lr = uint32_t(ctx.lr);
  Counters& c = g_reg.c;
  c.flushes.fetch_add(1, std::memory_order_relaxed);
  if (t_via_unmap) c.flush_via_unmap.fetch_add(1, std::memory_order_relaxed);
  if (t_loader_depth) c.flush_in_loader.fetch_add(1, std::memory_order_relaxed);
  Obj o;
  const bool reg = FindLive(addr, o);
  if (reg) {
    c.flush_registered.fetch_add(1, std::memory_order_relaxed);
    c.flush_by_kind[o.kind].fetch_add(1, std::memory_order_relaxed);
    (o.bound_ever ? c.flush_after_bind : c.flush_before_bind).fetch_add(1, std::memory_order_relaxed);
    if (mode == 1 && LogRoom()) {
      REXLOG_INFO("[d3d][tex] flush obj={:08X} id={} creator={} kind={} lr={:08X} via_unmap={} in_loader={} bound_ever={}", addr, o.id, o.creator,
                  kKindNames[o.kind], lr, t_via_unmap, t_loader_depth != 0, o.bound_ever);
    }
  }
  __imp__sub_8236CA08(ctx, base);
  if (reg && o.defined_sent && Sending()) {
    const std::vector<uint32_t> q = {kOpChanged, o.id, 0, 0};
    PushOps(base, 0, false, q);
    c.changed_pushed.fetch_add(1, std::memory_order_relaxed);
  }
}

// 0x82391990 (UFC: 2K14 0x82CCCF30 -> 0x82391990) the D3DX-style create from file image (called through the thunks 0x82392168 /
// 0x823921D8 / 0x82392250): the textures created inside it are the file-loaded statics; the trace logs the caller and what the call
// made / flushed.
REX_HOOK_RAW(sub_82391990) {
  if (!Mode()) {
    __imp__sub_82391990(ctx, base);
    return;
  }
  const uint32_t lr = uint32_t(ctx.lr);
  ++t_loader_depth;
  t_loader_lr = lr;
  const uint64_t created_before = t_loader_created;
  g_reg.c.loader_calls.fetch_add(1, std::memory_order_relaxed);
  __imp__sub_82391990(ctx, base);
  --t_loader_depth;
  const uint64_t made = t_loader_created - created_before;
  g_reg.c.loader_objects.fetch_add(made, std::memory_order_relaxed);
  if (Mode() == 1 && LogRoom()) {
    REXLOG_INFO("[d3d][tex] loader 0x82391990 called from {:08X}: made {} texture object(s), result {:08X}", lr, made, ctx.r3.u32);
  }
}

}  // namespace wwe2k14::d3d_tex
