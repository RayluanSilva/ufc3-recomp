// ufc3 port of wwe2k14 src/half2_hooks.hooks.cpp: the strong definitions of half2_hooks.h (the hooks). Every hook runs the
// original (__imp__sub_X) when its switch is off, so the default game is unchanged. UFC addresses: see half2_hooks.h's header.
// WWE-only parts removed: the present's frame_tick / thumbnails / frame_split timing, the gamma-ramp hook (0x82CBABB0, no UFC
// match, its only user was the WWE renderer), the begin-segment boundary hook (0x82CB5D80, no sure UFC match).
#include "half2_hooks.h"

#include "guest_frame.h"

#include <algorithm>
#include <string>
#include <rex/cvar.h>
#include <rex/hash.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

//@ hook_units: mark replaces=1 wrap=0 lines=32
REX_EXTERN(__imp__sub_8237F3B0);  // UFC: 2K14 0x82CBE210 -> 0x8237F3B0 (the patched vertex-shader copy)
// The patched vertex-shader copy (see g_vs_inline_ucode): where it went, recorded only while Half 2 is on.
REX_HOOK_RAW(sub_8237F3B0) {
  using namespace wwe2k14::half2;
  rex::graphics::CommandProcessor* cp = Cp();
  if (!cp || !cp->half2_full()) {  // (Session 50: the compare mode only)
    __imp__sub_8237F3B0(ctx, base);
    return;
  }
  const uint32_t device = ctx.r3.u32, vs = ctx.r5.u32, variant = ctx.r10.u32;  // (UFC call sites: r3 dev, r5 vs, r10 variant)
  const uint32_t bytes = Load32(base, vs + Load32(base, vs + 8 * (variant + 112)) + 876) & ~3u;
  const uint32_t before = Load32(base, device + kWritePointerOffset);
  __imp__sub_8237F3B0(ctx, base);
  const uint32_t after = Load32(base, device + kWritePointerOffset);
  if (after != before && bytes) g_vs_inline_ucode = after - bytes + 4;
}
// The float constants' sources (FloatSources): recorded only while Half 2 is on; the writers always run.
REX_HOOK_RAW(sub_8237E960) {  // UFC: 2K14 0x82CBD7C0 -> 0x8237E960 (r4 mask, r5 first register, r6 shadow)
  if (auto* cp = wwe2k14::half2::Cp(); cp && cp->half2_full()) {  // (Session 50: the compare mode only)
    wwe2k14::half2::SyncGeneration(cp);
    wwe2k14::half2::RecordShadowFlush(ctx.r4.u64, ctx.r5.u32);
  }
  __imp__sub_8237E960(ctx, base);
}
REX_HOOK_RAW(sub_8237F500) {  // UFC: 2K14 0x82CBE368 -> 0x8237F500 (r4 table, r5 data)
  if (auto* cp = wwe2k14::half2::Cp(); cp && cp->half2_full()) {  // (Session 50: the compare mode only)
    wwe2k14::half2::SyncGeneration(cp);
    wwe2k14::half2::RecordLiterals(base, ctx.r4.u32, ctx.r5.u32);
  }
  __imp__sub_8237F500(ctx, base);
}


// ufc3 diagnostic (shorts on fighter select): with ufc3_diag_draws = N, the next N DrawIndexedVertices calls made while the screen word
// 0x833CE4D4 is 0x58 log the vertex shader object and every vertex fetch (address, dwords, XXH3 of the bytes at call time); the SDK's
// gpu_diag_upload_log is on for the same window (the GPU side: what each upload read). Live, logging only.
REXCVAR_DEFINE_INT32(ufc3_diag_draws, 0, "UFC3", "Diagnostic: log the next N fighter-select DrawIndexedVertices calls ([diag][call]). Live");
REXCVAR_DEFINE_INT32(ufc3_select_original, 0, "UFC3",
                     "Fighter select: 1 = indexed draws by the library's writer, 2 = the cloth draws only (layered elsewhere). Live");
namespace ufc3_diag {
inline uint32_t L32(const uint8_t* b, uint32_t a) { return __builtin_bswap32(*reinterpret_cast<const uint32_t*>(b + a)); }
// Fighter select (screen word 0x58): 1 = every indexed draw by the library's own writer (its packets in the segment, as stock), 2 = only
// the cloth draws (vertex shader objects A1ECC100 / A1ECD5E0, the shorts). 0 = the layered draw everywhere.
inline bool SelectOriginal(PPCContext& ctx, uint8_t* base) {
  const int32_t m = REXCVAR_GET(ufc3_select_original);
  if (!m || L32(base, 0x833CE4D4u) != 0x58) return false;
  if (m == 1) return true;
  const uint32_t vs = L32(base, ctx.r3.u32 + 12944);
  return vs == 0xA1ECC100u || vs == 0xA1ECD5E0u;
}
inline void OnDraw(PPCContext& ctx, uint8_t* base) {
  static int32_t left = 0;
  static uint32_t seq = 0;
  const int32_t want = REXCVAR_GET(ufc3_diag_draws);
  if (want > 0 && left == 0) {
    left = want;
    seq = 0;
    rex::cvar::SetFlagByName("gpu_diag_upload_log", "true");
    REXLOG_INFO("[diag] armed: {} select draws", want);
  }
  if (left <= 0) return;
  if (L32(base, 0x833CE4D4u) != 0x58) return;
  const uint32_t dev = ctx.r3.u32;
  std::string out;
  for (uint32_t slot = 0; slot < 32; ++slot) {
    for (uint32_t k = 0; k < 3; ++k) {
      const uint32_t d0 = L32(base, dev + 1152 + 24 * slot + 8 * k), d1 = L32(base, dev + 1152 + 24 * slot + 8 * k + 4);
      if ((d0 & 3u) != 3u) continue;
      const uint32_t addr = d0 & 0x1FFFFFFCu, dwords = (d1 >> 2) & 0xFFFFFFu;
      if (!addr || !dwords) continue;
      const uint8_t* p = REX_KERNEL_MEMORY()->TranslatePhysical<const uint8_t*>(addr);
      const size_t len = std::min<size_t>(size_t(dwords) * 4, 65536);
      out += fmt::format(" f{}.{}={:08X}+{}:{:016X}", slot, k, addr, dwords * 4, p ? XXH3_64bits(p, len) : 0ull);
    }
  }
  if (!out.empty()) REXLOG_INFO("[diag][call] {} vs {:08X} r4 {:08X}{}", seq, L32(base, dev + 12944), ctx.r4.u32, out);
  ++seq;
  if (--left == 0) {
    rex::cvar::SetFlagByName("ufc3_diag_draws", "0");
    rex::cvar::SetFlagByName("gpu_diag_upload_log", "false");
    REXLOG_INFO("[diag] done");
  }
}
}  // namespace ufc3_diag

//@ hook_units: after=c2b7df6201fd#9 replaces=0 wrap=0 lines=11
// SKIP-ORIGINAL: the indexed draw: owner mode keeps device bookkeeping only, the layered writer replaces the library packets (its
// fallback runs the original, noted); otherwise AroundWriter runs the original.
REX_HOOK_RAW(sub_82384100) {  // UFC: 2K14 0x82CB19E0 -> 0x82384100 (DrawIndexedVertices)
  ufc3_diag::OnDraw(ctx, base);
  if (wwe2k14::d3d_layer::OwnerNullDraw(ctx, base)) return;  // owner mode only (wwe2k14_rdr_owner, off in UFC: no owner renderer)
  if (REXCVAR_GET(wwe2k14_d3d_layer) && !ufc3_diag::SelectOriginal(ctx, base)) {
    wwe2k14::half2::AroundWriter<LayeredWriterNoted>(1, ctx, base);
    return;
  }
  wwe2k14::half2::AroundWriter<__imp__sub_82384100>(1, ctx, base);
}

//@ hook_units: after=fb462ef7f602#1 replaces=0 wrap=0 lines=28
// SKIP-ORIGINAL: BeginVertices: owner mode keeps device bookkeeping only, the layer's Begin takes the draw end to end (no library
// packets); otherwise AroundWriter runs the original.
REX_HOOK_RAW(sub_823832E8) {  // UFC: 2K14 0x82CB1520 -> 0x823832E8 (BeginVertices)
  if (wwe2k14::d3d_inline::OwnerNullBegin(ctx, base)) return;
  if (wwe2k14::d3d_inline::Begin(ctx, base)) return;
  wwe2k14::half2::AroundWriter<__imp__sub_823832E8>(2, ctx, base);
}
// SKIP-ORIGINAL: EndVertices: owner mode keeps device bookkeeping only, the layer's End takes the draw end to end; otherwise the
// original runs.
REX_HOOK_RAW(sub_823832D8) {  // UFC: 2K14 0x82CB1510 -> 0x823832D8 (EndVertices)
  if (wwe2k14::d3d_inline::OwnerNullEnd(ctx, base)) return;  // (before End: both use the open-draw record)
  if (wwe2k14::d3d_inline::End(ctx, base)) return;
  __imp__sub_823832D8(ctx, base);
}
// The library's clear core and resolve core: attributed as kinds 3 / 4 (r3 = the device in both).
REX_HOOK_RAW(sub_8238E000) {  // UFC: 2K14 0x82CB4B00 -> 0x8238E000 (clear core)
  wwe2k14::half2::AroundWriter<__imp__sub_8238E000>(3, ctx, base);
}
REX_HOOK_RAW(sub_8238C3A0) {  // UFC: 2K14 0x82CAEA30 -> 0x8238C3A0 (resolve core)
  wwe2k14::half2::AroundWriter<__imp__sub_8238C3A0>(4, ctx, base);
}

// UFC only (no 2K14 hook): the two library draw writers 2K14 never had. Under the TRUE NATIVE cut the SDK's draw entry
// D3dDirectAccess::CutDraw (vulkan/native/owned_front_own.cpp) drops every DRAW whose initiator is not source_select = DMA, and
// PM4 never reaches ExecutePacket there, so both are rewritten in the game hook (no SDK change):
//   DrawVertices 0x82383CE8 (r3 dev, r4 prim, r5 start vertex, r6 count; DRAW_INDX 0xC0012201, auto-index): the indexed draw's
//     flush + DMA DRAW chunks over a static sequential 16-bit index buffer, base vertex = the start vertex
//     (d3d_layer.h LayeredDraw(sequential) / SeqIndexBuffer).
//   BeginIndexedVertices 0x823837A8 (inline vertices + inline indices): BeginVertices' inline record, de-indexed at EndVertices
//     (d3d_layer_inline.h BeginIndexed / End; End acts only on a draw Begin / BeginIndexed opened).
// With wwe2k14_d3d_layer off: the original only (one cvar load). On, a call that fails a check runs the original (PM4), counted
// per reason and in the [d3d] census's "left on PM4" counts, and logged once.
REX_EXTERN(__imp__sub_82383CE8);
REX_EXTERN(__imp__sub_823837A8);
namespace wwe2k14::d3d_layer {
inline void NotePm4Draw(std::atomic<uint64_t>& counter, std::atomic<bool>& told, const char* what) {
  counter.fetch_add(1, std::memory_order_relaxed);
  if (!told.exchange(true, std::memory_order_relaxed)) {
    REXLOG_WARN("[d3d] {} fell back to the original (PM4; the reason is in the fallback counts; counted in the [d3d] census; "
                "under the TRUE NATIVE cut such draws are dropped by the SDK)",
                what);
  }
}
inline std::atomic<bool> g_told_dv{false}, g_told_biv{false};
}  // namespace wwe2k14::d3d_layer
REX_HOOK_RAW(sub_82383CE8) {  // UFC: DrawVertices
  if (REXCVAR_GET(wwe2k14_d3d_layer)) {
    if (wwe2k14::d3d_layer::AutoIndexDraw(ctx, base)) return;
    wwe2k14::d3d_layer::NotePm4Draw(wwe2k14::d3d_layer::g_stats.pm4_draw_vertices, wwe2k14::d3d_layer::g_told_dv,
                                    "DrawVertices 0x82383CE8 (non-indexed)");
  }
  __imp__sub_82383CE8(ctx, base);
}
REX_HOOK_RAW(sub_823837A8) {  // UFC: BeginIndexedVertices
  if (REXCVAR_GET(wwe2k14_d3d_layer)) {
    if (wwe2k14::d3d_inline::BeginIndexed(ctx, base)) return;
    wwe2k14::d3d_layer::NotePm4Draw(wwe2k14::d3d_layer::g_stats.pm4_begin_indexed, wwe2k14::d3d_layer::g_told_biv,
                                    "BeginIndexedVertices 0x823837A8 (inline indices)");
  }
  __imp__sub_823837A8(ctx, base);
}

//@ hook_units: after=b2a5459849c6#3 replaces=0 wrap=0 lines=42
REX_HOOK_RAW(sub_8237BD60) {  // UFC: 2K14 0x82CB37C0 -> 0x8237BD60 (present)
  using namespace wwe2k14::half2;
  // UFC: the guest frame clock (2K14 advanced it in FrameStats::OnSwap at VdSwap; UFC has no such hook): once per present.
  wwe2k14::g_guest_frame.fetch_add(1, std::memory_order_relaxed);
  rex::graphics::CommandProcessor* cp = Cp();
  if (!cp || !cp->half2_logging()) {
    const uint32_t device = ctx.r3.u32;
    __imp__sub_8237BD60(ctx, base);
    if (g_no_gpu_set) {  // (step 3) logging switched off while detached: the library back to the ring
      uint8_t* flag = NoGpuByte(base, device);
      *flag = uint8_t(*flag & ~0x02);
      g_no_gpu_set = false;
      if (cp) cp->Half2DetachedSwitch(false, Load32(base, device + kWritePointerOffset) + 4);
    }
    return;
  }
  const uint32_t device = ctx.r3.u32;
  cp->Half2LogCall(5, Load32(base, device + kWritePointerOffset) + 4);
  __imp__sub_8237BD60(ctx, base);
  cp->Half2LogCallEnd(Load32(base, device + kWritePointerOffset) + 4);
  // Session 51 step 3 (gpu_native_detached 2): at the end of a present, the library's no-GPU mode on or off - device byte 11069
  // bit 0x02 (unchanged offset in UFC; the kick 0x82370460 sets it on its own path). Only a bit this hook set is cleared again.
  // Bit 0x10 of the same byte is per-frame (set by 0x8237B930, cleared by the present): left alone.
  uint8_t* flag = NoGpuByte(base, device);
  const bool want = cp->half2_detached_wanted(), on = (*flag & 0x02) != 0;
  if (want && !on) {
    *flag = uint8_t(*flag | 0x02);
    g_no_gpu_set = true;
    cp->Half2DetachedSwitch(true, Load32(base, device + kWritePointerOffset) + 4);
  } else if (!want && on && g_no_gpu_set) {
    *flag = uint8_t(*flag & ~0x02);
    g_no_gpu_set = false;
    cp->Half2DetachedSwitch(false, Load32(base, device + kWritePointerOffset) + 4);
  }
  // The present's own wait for the previous frame, which the no-GPU mode drops (the SDK waits for the command thread).
  cp->Half2DetachedPace();
}
REX_HOOK_RAW(sub_82370460) { wwe2k14::half2::AroundBoundary<__imp__sub_82370460>(ctx, base); }  // UFC: 2K14 0x82CB6EA8 -> 0x82370460
