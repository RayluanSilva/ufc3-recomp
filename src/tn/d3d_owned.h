#pragma once
// UFC 3 port of wwe2k14-recomp src/d3d_owned.h (group "tex"): one switch, --ufc3_d3d_owned (default false), for the whole D3D-layer
// stack (TRUE NATIVE) - the game's Direct3D calls to our own renderer plus the owned-frame chains and textures by game object.
// Each switch is set only if left at its default, so any of them can still be overridden on the command line / ufc3.toml.
//
// The list is the union of three sources, minus what is WWE-only:
//   1. 2K14's d3d_owned.h kFlags (Session 87-95 final state);
//   2. the 2K15 TRUE NATIVE build's "modified:" lines (recuperado_2k15 wwe2k15.log - it ran on this phone) for the D3D-layer flags,
//      the pace gate (2K14 android_pace.h piece 3) and the present;
//   3. docs/perf_true_native_2k15.txt (the 2K15 gpu_native / truth / owned-frame list) and the renderer base 2K15's launcher gave
//      (gpu_native 2, gpu_native_truth, gpu_native_truth_host_rt: perf_defaults.cpp kTrueNativeMin).
// Left out (each checked):
//   - the crowd: gpu_native_own_crowd_all / _lean / _merge, gpu_native_crowd_input, gpu_d3d_own_crowd, gpu_scene_crowd_density_track
//     (the SDK's crowd path keys off WWE's instanced crowd vertex shaders D5E2FCC9 / C1028A64 / 183CC64A and the WWE scene crowd),
//     wwe2k14_scene_crowd_cards (WWE game cvar);
//   - wwe2k14_s95_lean: replaced by its generic SDK flags (kernel_cs_spin_pause 8, kernel_timestamp_tick_ms 4, present_ui_idle_wait_ms 8);
//     its other three (wwe2k14_low_power_spin_us / _sleep_us, wwe2k14_load_turbo_vblank_hz) are 2K14 game cvars with no UFC code;
//   - wwe2k14_nf_lean / wwe2k14_nf_reg_save: 2K14 native functions, not ported;
//   - gpu_native_swap_skip_translation(_pixel): needs WWE's registered shader replacements (gpu_native_vs_swap); 2K15 dropped them too;
//   - gpu_m6_variant_log / gpu_m6_store: the translation store made by 2K14's precompile mode; the 2K15 phone build ran without them;
//   - 2K14's ApplyIntegrated (PC integrated-GPU defaults): Android only matters here.
// Not needed from 2K14 OnPreSetup: native_frame::Apply (this function turns its gpu_native_frame back off) and low_ram::Apply (only has
// to run BEFORE this to keep its smaller budget; nothing here reads its output). android_pace::Apply's piece 3 (the pace gate) is here.
//
// Per-game SDK constants (src/tn/sdk_*.diff; SDK defaults are 2K14's) are set by ApplyGameConstants, called at the top of Apply whether
// the switch is on or not: they only matter when the D3D layer runs, and a wrong 2K14 address must never be read in UFC.

#include <rex/cvar.h>
#include <rex/logging.h>

#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

REXCVAR_DECLARE(bool, ufc3_d3d_owned);
REXCVAR_DECLARE(int32_t, ufc3_render_height);
REXCVAR_DECLARE(bool, ufc3_shadows);  // (perf_defaults.cpp)

namespace ufc3::d3d_owned {

// The GPU library (librexgpu-xenos.so on Android) registers its flags after OnPreSetup: an unregistered flag gets its value deferred
// (applied at registration with config priority; the command line still wins), as perf_defaults.cpp does.
// Returns true when the value was set or deferred.
inline bool SetIfDefault(std::string_view name, std::string_view value, bool over_runtime = false) {
  if (!rex::cvar::GetFlagInfo(name)) {
    if (rex::cvar::PendingCommandLineValue(name)) return false;  // the launcher's value wins
    return rex::cvar::DeferFlagValue(name, value);
  }
  const auto src = rex::cvar::GetFlagSource(name);
  if (src == rex::cvar::Source::kDefault || (over_runtime && src == rex::cvar::Source::kRuntime)) {
    return rex::cvar::SetFlagByName(name, value);
  }
  return false;
}

// The value a flag will have (registered: now; not yet: the command line's, else `fallback`, what this file deferred).
inline std::string Effective(std::string_view name, std::string_view fallback) {
  if (rex::cvar::GetFlagInfo(name)) return rex::cvar::GetFlagByName(name);
  if (auto v = rex::cvar::PendingCommandLineValue(name)) return *v;
  return std::string(fallback);
}

inline std::string Signed(uint32_t address) { return std::to_string(int32_t(address)); }

// UFC's values for the SDK's per-game constants (the SDK's defaults are WWE 2K14's).
inline void ApplyGameConstants() {
  // The D3D library's clear shaders the record clear reads from the image (map_C_copy.md: the clear core 0x8238E350 loads 0x820174F0
  // and memcpy's 108 bytes from +40). UFC: 2K14 0x82082A38 -> 0x82017518 (VS, 27 dwords), 0x82082A10 -> 0x820174F0 (PS, 9 dwords).
  SetIfDefault("gpu_d3d_clear_vs_address", Signed(0x82017518u));
  SetIfDefault("gpu_d3d_clear_ps_address", Signed(0x820174F0u));
  // The game's frame-rate word (60 / 50 / 30 / 25): the Yuke's timing block 0x833C80B8 + 8 (src/frame_rate.cpp), the same block as
  // 2K14's 0x8392DC38 + 8. UFC: 2K14 0x8392DC40 -> 0x833C80C0. Read by the SDK's decouple blend gate (gpu_d3d_decouple, off by default).
  SetIfDefault("gpu_d3d_decouple_word_address", Signed(0x833C80C0u));
  // The scene-timing callbacks (SDK d3d_noring.cpp, 2K14 0x82C16978 / 0x82C16980): UFC has none (map_B), 0 = never match.
  SetIfDefault("gpu_d3d_scene_begin_cb", "0");
  SetIfDefault("gpu_d3d_scene_end_cb", "0");
  // UFC's render-target textures (fighter-select panels, the fight's downsample/post chain) are sampled through bindings that declare mip
  // levels; the 2K14 rule served those only from a feedback texture, so every such read was a "reader refusal" and, under owned-only, sampled
  // guest memory the left-out copy never wrote (garbage / black). Serve the base level from our image instead.
  SetIfDefault("gpu_owned_serve_mip_base", "true");
  // UFC clears its targets through the resolve (D3DRESOLVE_CLEAR*: ~11 clearing resolves a frame on fighter select, log "a CLEARING resolve
  // (no pending clear exists)"); 2K14 never does, and the owned resolve skips that clear, so the next pass on the surface had no cleared start
  // (owned-only drops "start/coverage", fallback "start"). Hand the resolve's clear to the owned frame as a clear record.
  SetIfDefault("gpu_d3d_resolve_clear_record", "true");
  // The fighter-select passes on 0/16 (depth 0x2D0) begin with a stencil-tested, depth-tested draw that is neither covering nor cleared (the
  // surface's clear is a stencil-only Clear the owned frame cannot take): 2K14's OwnedConvertible refuses any depth/stencil start, so the whole
  // pass was dropped (owned-only "start/coverage", fallback "start"). Resume the record holding that depth, else a defined depth/stencil start.
  SetIfDefault("gpu_owned_start_depth", "true");
  // Fighter-select panels: 480x720 rectangles of the 1280x720 surface (and 64x64 tiles) copied to texture origins no owned page held were LOST
  // every frame (owned_steps.cpp "a rectangle into a page nothing of ours holds"): serve each from an image of its own.
  SetIfDefault("gpu_owned_rect_page_new", "true");
  // UFC's stencil-only Clear calls (~6 a frame, lost): cleared inside the open owned pass that keeps that stencil.
  SetIfDefault("gpu_owned_stencil_clear_in_pass", "true");
  // ~1k a fight were still lost: the pass kept depth but no defined stencil. A clear of its whole box defines it (and the pass keeps stencil after).
  SetIfDefault("gpu_owned_stencil_clear_adopt", "true");
  // Shadow maps every other frame (run 020: the 512x512 / 256x256 shadow passes were ~3 ms of a 16 ms GPU frame; the launcher's
  // "shadows off" is ignored under TRUE NATIVE). The fighters' map shader A4A965C1 also draws their skin damage maps, so only the
  // shadow-map surfaces (pitch 560 / 280) are halved; a skipped frame's readers keep the previous frame's map.
  // Create-a-fighter (black head): the 1024x1024 head texture is copied from a pass that starts away from the origin, outside its draws' box
  // - served from our image instead of dropped (unwritten memory).
  SetIfDefault("gpu_owned_nonorigin_serve", "true");
  // ... and its atlas is built in stages: a draw away from the origin of that 2080-wide surface keeps the earlier passes' pixels (black head top,
  // transparent shorts thighs).
  SetIfDefault("gpu_owned_atlas_keep", "true");
  // The safety net for every other case: a colour copy of the pending pass about to be dropped is written into its texture's memory from our
  // image instead (a texture of unwritten / stale bytes was every one of these glitches: result-screen garbage, the black head).
  SetIfDefault("gpu_owned_drop_writeback", "true");
  // ... and every other colour copy too (2026-12-19): the arena replay screens (an old fighter picture instead of the replay), the purple
  // crowd / seats and the broken textures were textures the game read from memory a GPU-only copy never wrote.
  SetIfDefault("gpu_owned_copy_wb_all", "true");
  SetIfDefault("gpu_shadow_half_rate", "true");
  SetIfDefault("gpu_shadow_half_rate_ps", "A4A965C189287B99");
  SetIfDefault("gpu_shadow_half_rate_pitches", "560,280");
  // The launcher's "shadows off" cannot skip the maps under TRUE NATIVE (the debug shader skip turns the typed path off; perf_defaults.cpp), and a
  // map never drawn would leave its readers unwritten memory. So it lowers their rate instead: once every 4 frames (2026-12-19; ~1.5 ms of a
  // fight frame at half rate -> ~0.75 ms), the frames between reusing the last map - the proven half-rate path.
  if (!REXCVAR_GET(ufc3_shadows)) SetIfDefault("gpu_shadow_rate_div", "4");
  // Dynamic resolution (gpu_native_owned_draw_ratio, frame_stats.cpp's controller): the scene pass it scales is the back buffer's size,
  // the launcher's render height (render_size.cpp: 848 x 480 at 480p), not 2K14's 1280 x 720.
  if (const int32_t h = REXCVAR_GET(ufc3_render_height); h >= 144 && h < 720) {
    SetIfDefault("gpu_native_owned_dres_scene_height", std::to_string(h));
  }
  // Fight black: draws refused for good (k_16_16_16_16_FLOAT targets, ~80 a frame) held EVERY frame back as "async placeholders" in the typed
  // draw entry, so nothing was presented ("swaps given our image 0"). Refused claims no longer hold the frame.
  SetIfDefault("gpu_owned_refused_no_hold", "true");
  // Fight scene: k_16_16_16_16_FLOAT targets get an owned colour class (RGBA16_SFLOAT images, served as pages to the float textures they resolve into)
  // instead of being refused ("colour format"). Off: --gpu_owned_float16_class=false.
  SetIfDefault("gpu_owned_float16_class", "true");
  // Batch 3 (run_tn6): lost copies written back from our image (k_16_16 -> k_8 shadow-map copies converted; the P2 panel's rectangle into the middle
  // of a texture); cube-strip faces from cleared passes into our cubes (the character lighting cubes: reader refusals, dark fighters); a resolve's
  // clear of one strip face no longer replaces the strip's pass; multi-target draws drawn into target 0 instead of dropped.
  SetIfDefault("gpu_owned_wb_convert", "true");
  SetIfDefault("gpu_owned_cube_any_start", "true");
  SetIfDefault("gpu_d3d_resolve_clear_keep_pass", "true");
  SetIfDefault("gpu_owned_mrt_first_target", "true");
  // Career / created fighters: the DXT5 compressor's second output (the colour half of every block) and its scaled copies - else the skin is black or old memory.
  SetIfDefault("gpu_owned_mrt_second_target", "true");
  // The same compressor as the original game runs it: one draw that writes the DXT5 blocks straight into memory (memexport).
  SetIfDefault("gpu_owned_memexport", "true");
  // Batch 4 (run_tn7): D24S8 depth copies into k_24_8 textures served as our depth image (shadow / depth-based terms); RGBA8 -> k_5_6_5 copies
  // written back.
  SetIfDefault("gpu_owned_depth_copy_unorm", "true");
  SetIfDefault("gpu_owned_wb_565", "true");
  SetIfDefault("gpu_owned_colourless_resume", "true");
  // (presentation: the full-screen depth / stencil-only draw after a depth clear, held by no pass, was dropped - a pass gets that depth, cleared as the
  // depth start rules do, and the draw joins it. Hot-reloadable: off live to compare.)
  SetIfDefault("gpu_owned_colourless_depth_start", "true");
  // (run ufc3_006: the dropped ones had clears held for their depth (begin those clears' pass and join it) or a record holding the depth that the resume
  // skipped only because clears were held for another surface.)
  SetIfDefault("gpu_owned_colourless_held_start", "true");
  SetIfDefault("gpu_owned_colourless_resume_held", "true");
  // Batch 7 (run_tn11): strip faces of cubes we derive are also written into memory (the fighters' 64x64 tiles read as 2D - the shorts swap);
  // a screen-wide draw whose pipeline is still being made waits for it instead of being skipped (a skipped composite = a black frame).
  SetIfDefault("gpu_owned_cube_derived_writeback", "true");
  SetIfDefault("gpu_native_truth_pipeline_skip_min_pitch", "4096");
  SetIfDefault("gpu_owned_copy_box_pass", "true");  // (the exposure chain copies at a scene's first frames: served from the pass whose box holds them)
  SetIfDefault("gpu_owned_float_drop_fill", "true");  // (batch 8: a dropped exposure-chain copy gets a defined 1.0 float page, not unwritten memory)
}

// OnPreSetup, before the GPU library loads (beside ApplyPerfDefaults).
inline void Apply() {
  ApplyGameConstants();
  if (!REXCVAR_GET(ufc3_d3d_owned)) return;
  static constexpr std::pair<const char*, const char*> kFlags[] = {
      // The renderer TRUE NATIVE feeds: NATIVE mode 2 with truth frames on host render targets (2K15's launcher; perf_defaults
      // kTrueNativeMin). The fbo path: no fragment shader interlock on phones.
      {"gpu_native", "2"},
      {"gpu_native_truth", "true"},
      {"gpu_native_truth_host_rt", "true"},
      // The owned frame and its Session 87 steps.
      {"gpu_native_owned_frame", "true"},
      {"gpu_native_owned_frame_hold_msaa_clears", "true"},
      {"gpu_native_owned_frame_continue_copy", "true"},
      {"gpu_native_owned_frame_restore_draw", "true"},
      {"gpu_native_owned_frame_carry_passes", "true"},
      {"gpu_native_owned_frame_tiles_memo", "true"},
      {"gpu_native_owned_frame_dead_relearn", "true"},
      {"gpu_native_owned_frame_strip_batch", "true"},
      {"gpu_native_owned_frame_defined_start_16", "true"},
      {"gpu_native_owned_frame_chains", "true"},
      {"gpu_native_owned_frame_budget_mb", "1024"},  // (2K14 Session 92; a low-RAM rule run before this keeps its smaller value)
      // The owned-only latch (no truth path under TRUE NATIVE) and no truth images made ahead.
      {"gpu_native_owned_only", "true"},
      {"gpu_native_truth_prewarm", "false"},
      // M3: resolves to the owned frame without registers, the present as data.
      {"gpu_d3d_owned_resolve", "true"},
      {"gpu_d3d_owned_present", "true"},
      // M5a / M5b: sync items as plain stores + direct waits, pacing on the vblank event, the kick's coherency handshake dropped.
      {"gpu_d3d_sync_direct", "true"},
      {"gpu_d3d_sync_events", "true"},
      {"wwe2k14_d3d_drop_coher", "true"},
      // M4f, THE CUT: the record decoder draws the game's items from its typed state (bits 0, 5, 6, 7).
      {"gpu_d3d_owned_front", "225"},
      // Session 93-95 CPU pieces.
      {"gpu_d3d_typed_memo_reuse", "true"},
      {"gpu_d3d_typed_timers", "false"},
      {"gpu_d3d_inline_host_ring", "true"},
      {"gpu_d3d_inline_vertex_ring", "true"},
      {"gpu_d3d_sampler_memo_fix", "true"},
      {"gpu_d3d_typed_latch", "true"},
      {"gpu_d3d_replbind_memo", "true"},
      {"gpu_d3d_decode_timer_sample", "true"},
      {"gpu_make_valid_skip_arm", "true"},
      {"gpu_native_epilogue_spec_swap", "true"},
      {"gpu_owned_graph", "9"},
      {"gpu_owned_copy_lean", "7"},
      {"gpu_d3d_cull_ours", "true"},
      {"gpu_d3d_typed_lean_bind", "true"},
      {"wwe2k14_d3d_record_lean", "true"},  // (2K14 only: not in the 2K15 log; game-side trims that cannot change a record's bytes)
      {"gpu_owned_image_format_list", "true"},
      {"gpu_owned_transient_attachments", "true"},
      {"gpu_quirks_mobile_no_gs", "true"},
      // Stage 1: the draw state leaves the command stream.
      {"wwe2k14_d3d_layer", "true"},
      {"wwe2k14_d3d_copy_mip", "true"},
      {"wwe2k14_d3d_copy_depthonly", "true"},
      // Stage 2: no ring.
      {"gpu_d3d_noring", "1"},
      {"wwe2k14_d3d_noring", "3"},
      // Stage 3: our renderer fed from the records.
      {"gpu_native_lean_multi_base", "true"},
      {"vulkan_repeat_owned_without_layout", "true"},
      {"gpu_native_lean_state_cache", "true"},
      {"gpu_d3d_direct", "true"},
      {"gpu_d3d_own_input", "true"},
      {"gpu_d3d_own_full", "true"},
      {"gpu_d3d_own_copy", "true"},
      // Stage 4: textures by game object (src/tn/d3d_textures.h).
      {"wwe2k14_d3d_textures", "2"},
      // Session 95 speed list (2K14 + 2K15 phone).
      {"present_keep_paint_pipeline", "true"},
      {"present_render_pass_clear", "false"},
      {"gpu_d3d_wall", "255"},
      {"vulkan_float_constant_runs", "true"},
      {"gpu_native_skin_once", "true"},
      {"gpu_native_skin_with_input", "true"},
      {"gpu_native_skin_bind_lean", "true"},
      {"gpu_native_vertex_input", "2"},
      {"gpu_native_index_no_restart", "true"},
      {"gpu_native_index_stitch", "true"},
      // ufc3 perf (2026-12-19): IndexPool::MarkOverlapping walked every entry at each watched write (0.6% of the process, the game's render
      // thread, TN fight profile); 64 KiB page buckets find the same entries (SDK Session 95; marks identical, init-only).
      {"gpu_native_index_pool_buckets", "true"},
      // ufc3 perf (2026-12-19, TN fight profile): the command thread's idle loop yielded 500 times before waiting on its event, every time the
      // queue ran dry (sched_yield 1.6% of the process); the no-ring wake (sync events) signals that wait, so 32 yields are enough.
      {"gpu_cp_idle_spin", "32"},
      {"gpu_d3d_draw_record", "1"},
      {"gpu_owned_restore_skip", "5"},
      {"gpu_d3d_inline_merge", "true"},
      {"gpu_native_readback_quiet_frames", "30"},
      {"gpu_tex_bind_memo", "15"},
      {"vulkan_hoist_skin_overlap", "true"},
      {"gpu_tex_planes_unwatched", "true"},
      {"gpu_tex_planes_nohash", "true"},
      {"gpu_d3d_draw_slot", "1"},
      // wwe2k14_s95_lean's generic part (2K14 app_pre_setup.cpp applies it right after d3d_owned).
      {"kernel_cs_spin_pause", "8"},
      {"kernel_timestamp_tick_ms", "4"},
      {"present_ui_idle_wait_ms", "8"},
      // present_every_frame (2K14 sets it for the Vulkan paint; the 2K15 phone build had it).
      {"present_every_frame", "true"},
      // 2K15 phone build (source 4), generic, not in perf_defaults.cpp: the precise vblank timer with 2K14 native_frame's 250 us spin,
      // and the system-constants skip.
      {"gpu_vblank_precise_timer", "true"},
      {"gpu_vblank_precise_timer_spin_us", "250"},
      {"vulkan_system_constants_skip", "true"},
      // docs/perf_true_native_2k15.txt (the 2K15 TRUE NATIVE list), the entries not already above, crowd ones left out.
      {"depth_float24_convert_in_pixel_shader", "true"},
      {"gpu_native_half2", "2"},
      {"gpu_native_half2_skip_gpr_draws", "true"},
      {"execute_unclipped_draw_vs_on_cpu", "true"},
      {"gpu_native_trust_geometry_pages", "true"},
      {"gpu_native_lean_benign_writes", "true"},
      {"gpu_native_lean_draws", "true"},
      {"gpu_native_vertex_endian_spec", "true"},
      {"gpu_native_ps_texture_spec", "true"},
      {"gpu_native_ps_mul_mode", "2"},
      {"gpu_native_ps_implicit_lod", "true"},
      {"gpu_native_fma", "3"},
      {"gpu_native_ps_epilogue_spec", "true"},
      {"gpu_native_vs_mul_mode", "1"},
      {"gpu_native_vs_mul_fetch_finite", "true"},
      {"gpu_native_truth_defer_dest_use", "true"},
      {"gpu_native_truth_defer_dest_use_scaled", "true"},
      {"gpu_native_truth_fill_cube_faces", "true"},
      {"gpu_native_truth_direct_resolve_scaled", "true"},
      {"gpu_native_truth_skip_writeback", "true"},
      {"gpu_native_truth_texture_fill_scaled", "true"},
      {"gpu_native_truth_texture_fill_scaled_kinds", "32"},
      {"gpu_native_truth_batch_resolves", "true"},
      {"gpu_native_truth_drop_dead_resolves", "1"},
      {"gpu_native_truth_cover_outdated", "true"},
      {"gpu_native_truth_batch_rename", "true"},
      {"gpu_native_truth_direct_resolve_scaled_texture", "true"},
      {"gpu_native_truth_direct_resolve_scaled_full", "true"},
      {"gpu_native_truth_fill_direct", "true"},
      {"gpu_native_truth_direct_resolve_scaled_small", "true"},
      {"gpu_native_truth_direct_resolve_depth", "true"},
      {"gpu_native_truth_fill_direct_depth", "true"},
      {"gpu_native_truth_fill_direct_small", "true"},
      {"gpu_native_truth_direct_resolve_full_1x", "true"},
      {"gpu_native_truth_direct_resolve_scaled_full_texture", "true"},
      {"gpu_native_truth_batch_fills", "true"},
      {"gpu_native_truth_skip_restores", "true"},
      {"gpu_native_truth_skip_repeat_resolves", "true"},
      {"gpu_native_truth_lazy_pass_deps", "true"},
      {"gpu_native_truth_lazy_pass_style", "1"},
      {"gpu_native_truth_rename_depth", "true"},
      {"gpu_native_truth_color_none", "true"},
      {"gpu_native_truth_pass_dont_care", "true"},
      {"gpu_native_truth_clear_attachments", "true"},
      {"gpu_native_truth_dedupe_state", "true"},
      {"gpu_native_truth_defer_memory_resolves", "true"},
      {"gpu_native_truth_fill_rename_check", "true"},
      {"gpu_native_truth_alias_direct_lazy_flush", "true"},
      {"gpu_native_truth_alias_direct_rgba16", "true"},
      {"gpu_native_truth_defer_full_resolves", "true"},
      {"gpu_native_truth_drop_dead_copies", "true"},
      {"gpu_native_truth_drop_dead_passes", "true"},
      {"gpu_native_truth_carry_copies", "true"},
      {"gpu_native_truth_serve_copies", "true"},
      {"gpu_native_truth_serve_ahead", "true"},
      {"gpu_native_truth_exact_rows", "true"},
      {"gpu_native_truth_skip_writeback_depth", "true"},
      {"gpu_native_truth_defer_depth_resolves", "true"},
      {"gpu_native_truth_alias_direct", "true"},
      {"gpu_native_truth_texture_only_cube_faces", "true"},
      {"gpu_native_truth_skip_writeback_scaled", "true"},
#if defined(__ANDROID__)
      // The SDK's rule on class phone: without this master switch it takes vertex input and no-restart back (gpu_quirks_apply.cpp).
      {"gpu_quirks_vertex_input_phone", "true"},
#endif
  };
  int set = 0;
  for (const auto& [name, value] : kFlags) {
    if (SetIfDefault(name, value)) ++set;
  }
  REXLOG_INFO("[ufc3][d3d_owned] the D3D-layer stack on: {} of {} switches set (the rest given on the command line / config)", set,
              std::size(kFlags));
  // 2K14 M1b: TRUE NATIVE needs no native-frame answers side (the D3D feed answers): gpu_native_frame off unless the user gave it.
  if (SetIfDefault("gpu_native_frame", "false", true)) {
    REXLOG_INFO("[ufc3][d3d_owned] the native frame's answers side off (gpu_native_frame=false)");
  }
  // 2K14 M2d: with the owned-only latch nothing draws through the EDRAM model: host render targets, no EDRAM buffer.
  if (SetIfDefault("render_target_path_vulkan", "fbo", true)) {
    REXLOG_INFO("[ufc3][d3d_owned] host render targets (render_target_path_vulkan=fbo)");
  }
#if defined(__ANDROID__)
  // 2K14 android_pace.h piece 3 (Session 92 M5c; the 2K15 phone build had it): the pace gate under TRUE NATIVE, only with both sync
  // switches on.
  const bool direct = Effective("gpu_d3d_sync_direct", "true") == "true";
  const bool events = Effective("gpu_d3d_sync_events", "true") == "true";
  if (direct && events) {
    if (SetIfDefault("gpu_d3d_pace_gate", "true")) REXLOG_INFO("[ufc3][d3d_owned] pace gate: gpu_d3d_pace_gate=true");
  } else {
    REXLOG_INFO("[ufc3][d3d_owned] pace gate: not set (gpu_d3d_sync_direct={} gpu_d3d_sync_events={}: the gate needs both)", direct,
                events);
  }
#endif
}

}  // namespace ufc3::d3d_owned
