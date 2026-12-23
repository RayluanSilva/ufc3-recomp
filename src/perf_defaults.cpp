// ufc3: generic SDK performance flags, applied at start unless the launcher (command line) or ufc3.toml set them.
// Recovered 2026-12-07 from the WWE 2K15 port's log ("[wwe2k15] modified: ... (source: 4)", its last run): the 2K15
// list began as wwe2k14-recomp's Android app defaults (io.github.jarrodfeng.wwe2k14). Kept here: only flags with no game
// address or WWE meaning. Left out: gpu_d3d_* / wwe2k14_* (2K15 addresses), crowd flags, and the gpu_native* group,
// which belongs to TRUE NATIVE (docs/perf_true_native_2k15.txt). Switch: --ufc3_perf_defaults=false.

#include <string>
#include <string_view>

#include <rex/cvar.h>
#include <rex/logging.h>


REXCVAR_DEFINE_BOOL(ufc3_perf_defaults, true, "UFC3", "Apply the recovered generic performance flags at start");
REXCVAR_DEFINE_BOOL(ufc3_true_native, false, "UFC3",
                    "Experimental: the SDK side of the 2K15 TRUE NATIVE set (gpu_native 2 + its flags, crowd ones left out)");
REXCVAR_DEFINE_BOOL(ufc3_shadows, true, "UFC3",
                    "false = the fighters' shadow-map passes are not drawn (about 7 ms less GPU time a fight frame)");
REXCVAR_DEFINE_BOOL(ufc3_fix_ground_dark, false, "UFC3",
                    "Skip the pass (VS 46637FEB5DBCA2B1) that darkens the fighters lying on the mat");
REXCVAR_DEFINE_STRING(ufc3_true_native_set, "min", "UFC3",
                      "TRUE NATIVE flags: min (gpu_native 2 + truth frames on host render targets) | full (+ the 2K15 set)");

namespace ufc3 {

namespace {
struct Flag {
  std::string_view name, value;
};
constexpr Flag kPerfDefaults[] = {
    {"log_max_file_size_mb", "100"},
    {"log_max_files", "10"},
    {"timer_queue_sleep", "true"},
    {"present_guest_frames_once", "true"},
    {"present_ui_idle_wait", "true"},
    {"present_every_frame", "true"},
    {"present_ui_idle_wait_ms", "8"},
    {"vulkan_require_vertex_pipeline_stores_and_atomics", "false"},
    {"vulkan_require_geometry_shader", "false"},
    {"vulkan_require_fill_mode_non_solid", "false"},
    {"present_display_timing", "true"},
    {"gpu_quirks_mobile_no_gs", "true"},
    {"gpu_quirks_vertex_input_phone", "true"},
    {"present_render_pass_clear", "false"},
    {"present_keep_paint_pipeline", "true"},
    {"kernel_timestamp_tick_ms", "4"},
    {"kernel_cs_spin_pause", "8"},
    {"gpu_allow_invalid_fetch_constants", "true"},
    {"gpu_wait_reg_mem_spin", "true"},
    {"gpu_wait_reg_mem_sleep_us", "100"},
    {"gpu_type0_bulk_writes", "true"},
    {"gpu_type0_block_split", "true"},
    {"gpu_rt_cache_skip_unchanged", "true"},
    {"gpu_request_ranges_fast", "true"},
    {"gpu_make_valid_skip_arm", "true"},
    {"gpu_tex_planes_unwatched", "true"},
    {"gpu_tex_planes_nohash", "true"},
    {"gpu_upload_skip_unchanged", "true"},
    {"gpu_request_textures_skip_unchanged", "true"},
    {"gpu_tex_bind_memo", "15"},
    {"vulkan_merge_adjacent_barriers", "true"},
    {"vulkan_hoist_tight_barrier", "true"},
    {"vulkan_hoist_skin_overlap", "true"},
    {"readback_resolve_batch", "true"},
    {"readback_resolve_batch_min_bytes", "16385"},
    {"vulkan_async_submit", "true"},
    {"vulkan_deferred_descriptor_writes", "true"},
    {"vulkan_submit_on_wait", "true"},
    {"vulkan_reuse_texture_bindings", "true"},
    // 2026-12-19: ~520 of ~1480 texture set lookups a frame wrote a new set (190 layout, 313 generation misses,
    // [s6][CP5]); keep 8 recent sets per stage and match the rest by content (see the cvars in the SDK).
    {"vulkan_reuse_texture_bindings_ways", "8"},
    {"vulkan_reuse_texture_bindings_content", "true"},
    {"vulkan_async_swap", "true"},
    {"vulkan_repeat_owned_without_layout", "true"},
    {"gpu_fast_clear", "true"},
    {"vulkan_float_constant_runs", "true"},
    {"vulkan_vertex_residency_cache_off", "true"},
    {"vulkan_viewport_info_cache", "true"},
    {"vulkan_constants_dynamic_offsets", "true"},
    {"vulkan_uniform_pool_device_local", "true"},
    {"vulkan_device_local_upload_min_heap_mb", "128"},
    {"gpu_skip_noop_draws", "true"},
    {"vulkan_repeat_draw_merge", "true"},
    {"vulkan_repeat_draw_fast", "true"},
    {"vulkan_pipeline_no_submit_wait", "true"},
    {"vulkan_upload_hoist", "2"},
    {"vulkan_upload_hoist_merge", "true"},
    {"vulkan_texture_transcode", "true"},
    {"vulkan_texture_transcode_eac", "true"},  // DXN / DXT5A as EAC: half the memory of RG8 / R8 (slightly lossy)
    {"vulkan_texture_transcode_dxt5", "true"},  // DXT5 as ASTC 4x4 dual plane: a quarter of RGBA8's memory
    {"vulkan_texture_load_direct", "true"},
    {"vulkan_texture_load_direct_unscaled", "true"},
    {"vulkan_texture_native_storage_small", "true"},
    {"vulkan_texture_load_direct_unscaled_any_page", "true"},
    {"vulkan_sampler_param_cache", "true"},
    {"vulkan_texture_sample_written_early", "true"},
    {"vulkan_texture_load_eager", "true"},
    {"vulkan_texture_load_direct_depth", "true"},
    // ufc3 (2026-12-14, 720p fight capture): per frame the frame-end page clear made ~1660 pages be hashed again and
    // re-watched (~2 ms of the GPU thread, plus an mprotect each), and none of them had changed ("clear + changed
    // 0", "stale with clear_memory_page_state=false: 0 in total"). Xenia's default is false too.
    {"clear_memory_page_state", "false"},
    // Fewer mprotect calls for the ~390 write watches a frame (joined runs; never a lost invalidation).
    {"gpu_protect_batch", "true"},
    // The fight's vertex ring (a 3 MB block rewritten ~20 pages a frame, run 022): a region that takes many write faults over many pages
    // goes unwatched (hashed at each request) - no access violation and VirtualProtect pair per write.
    {"gpu_hot_regions", "512"},
    // (2026-12-19) Pages written every frame (vertex data where a texture once was): ~183 a frame were refused as hot only
    // because a texture had EVER watched them, so each paid a fault and a re-arm (95% of the command thread's mprotect).
    // Hot after 2 frames running, refused only while a watch is linked on them now (SDK HotPagesFrameEndOnly: works with
    // clear_memory_page_state=false).
    {"gpu_hot_pages_frames", "2"},
    // 2026-12-19: pages firing every 2nd-3rd frame (the 0x14D00000 block) count too. Check [s7][PROTECT] faults vs
    // "MakeRangeValid calls with hot pages" in [s95][HOTPAGES] after a fight; 0 turns it off.
    {"gpu_hot_pages_gap", "2"},
    {"gpu_hot_pages_live_watch", "true"},
    // 2026-12-23: cheaper lookups on the command thread, same results (the list of dropped pages was scanned for every
    // sampled page; ~20 passes a fight frame are dropped, so the list is seldom empty).
    {"gpu_cp_trim", "true"},
    // Loads that rewrite the whole image (~11 a frame) start from the undefined layout: no preserve of old contents.
    {"vulkan_texture_load_discard_old", "true"},
};
// TRUE NATIVE: the 2K15 run's gpu_native* / owned-frame flags (docs/perf_true_native_2k15.txt) minus the four crowd
// flags (WWE shader hashes), plus gpu_native 2 (the 2K15 game code turned that on through its D3D-layer hook).
// fbo path (no fragment shader interlock on phones): mode 2 runs only with truth frames on host render targets
constexpr Flag kTrueNativeMin[] = {
    {"gpu_native", "2"},
    {"gpu_native_truth", "true"},
    {"gpu_native_truth_host_rt", "true"},
};
constexpr Flag kTrueNative[] = {
    {"depth_float24_convert_in_pixel_shader", "true"},
    {"gpu_native_half2", "2"},
    {"gpu_native_half2_skip_gpr_draws", "true"},
    {"execute_unclipped_draw_vs_on_cpu", "true"},
    {"gpu_native_trust_geometry_pages", "true"},
    {"gpu_native_lean_benign_writes", "true"},
    {"gpu_native_lean_draws", "true"},
    {"gpu_native_lean_multi_base", "true"},
    {"gpu_native_lean_state_cache", "true"},
    {"gpu_native_readback_quiet_frames", "30"},
    {"gpu_native_vertex_endian_spec", "true"},
    {"gpu_native_ps_texture_spec", "true"},
    {"gpu_native_ps_mul_mode", "2"},
    {"gpu_native_ps_implicit_lod", "true"},
    {"gpu_native_fma", "3"},
    {"gpu_native_ps_epilogue_spec", "true"},
    {"gpu_native_vs_mul_mode", "1"},
    {"gpu_native_vs_mul_fetch_finite", "true"},
    {"render_target_path_vulkan", "fbo"},
    {"gpu_native_truth_defer_dest_use", "true"},
    {"gpu_native_truth_defer_dest_use_scaled", "true"},
    {"gpu_native_truth_fill_cube_faces", "true"},
    {"gpu_native_truth_direct_resolve_scaled", "true"},
    {"gpu_native_truth_skip_writeback", "true"},
    {"gpu_native_truth_texture_fill_scaled", "true"},
    {"gpu_native_truth_texture_fill_scaled_kinds", "32"},
    {"gpu_native_truth_prewarm", "false"},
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
    {"gpu_native_index_no_restart", "true"},
    {"gpu_native_index_stitch", "true"},
    {"gpu_native_skin_bind_lean", "true"},
    {"gpu_native_skin_with_input", "true"},
    {"gpu_native_skin_once", "true"},
    {"gpu_owned_copy_lean", "7"},
    {"gpu_owned_restore_skip", "5"},
    {"gpu_owned_graph", "9"},
    {"gpu_native_owned_frame_defined_start_16", "true"},
    {"gpu_native_owned_frame", "true"},
    {"gpu_native_owned_frame_budget_mb", "1024"},
    {"gpu_native_owned_frame_hold_msaa_clears", "true"},
    {"gpu_native_owned_frame_chains", "true"},
    {"gpu_native_owned_frame_dead_relearn", "true"},
    {"gpu_native_owned_frame_strip_batch", "true"},
    {"gpu_owned_image_format_list", "true"},
    {"gpu_owned_transient_attachments", "true"},
    {"gpu_native_owned_frame_continue_copy", "true"},
    {"gpu_native_owned_frame_restore_draw", "true"},
    {"gpu_native_owned_frame_carry_passes", "true"},
    {"gpu_native_owned_frame_tiles_memo", "true"},
    {"gpu_native_owned_only", "true"},
    {"gpu_native_epilogue_spec_swap", "true"},
    {"gpu_native_vertex_input", "2"},
};

struct Counts { int set = 0, kept = 0, failed = 0, deferred = 0; };
void Apply(const Flag& f, Counts& c) {
  if (!rex::cvar::GetFlagInfo(f.name)) {
    // Not registered yet: the GPU library (librexgpu-xenos.so) loads after this point. The value waits and applies
    // when the flag registers (config priority: the launcher's command line still wins).
    if (rex::cvar::PendingCommandLineValue(f.name)) { ++c.kept; return; }
    if (rex::cvar::DeferFlagValue(f.name, f.value)) ++c.deferred; else ++c.failed;
    return;
  }
  if (rex::cvar::GetFlagSource(f.name) >= rex::cvar::Source::kConfig) { ++c.kept; return; }  // the player's choice wins
  if (rex::cvar::SetFlagByName(f.name, f.value)) ++c.set; else ++c.failed;
}
}  // namespace

void ApplyPerfDefaults() {
  // TRUE NATIVE: any gpu_debug_skip_vertex_shader makes the SDK's typed front end refuse every draw ("special mode",
  // owned_front_own.cpp), and under the cut a refused draw is dropped: a black screen (phone run 089, 2026-12-07).
  // So under TRUE NATIVE the debug-skip options below are left out (logged).
  const bool tn = rex::cvar::GetFlagByName("ufc3_d3d_owned") == "true";
  if (tn && (REXCVAR_GET(ufc3_fix_ground_dark) || !REXCVAR_GET(ufc3_shadows))) {
    REXLOG_WARN("[ufc3] TRUE NATIVE on: ground-dark skip ignored, shadows off = shadow maps once every 4 frames (gpu_shadow_rate_div; the debug shader skip turns the typed path off)");
  }
  // Off by default (the user asked for every shader on): vertex shader 46637FEB5DBCA2B1 (pixel shader 0F97AF10714F6B0D,
  // 2 draws a frame), picked in live tests for the fighters going dark on the ground; not confirmed.
  if (!tn && REXCVAR_GET(ufc3_fix_ground_dark)) {
    Counts c;
    Apply({"gpu_debug_skip_vertex_shader", "46637FEB5DBCA2B1"}, c);
    REXLOG_INFO("[ufc3] ground-dark skip on ({} set, {} for the GPU library, {} kept)", c.set, c.deferred, c.kept);
  }
  // Shadows off: the fight's shadow-map pass, vertex shaders BF1BAAC66917127F / 1E6883FCCDE1F688 with pixel shader
  // A4A965C189287B99. Skipped as PAIRS (gpu_debug_skip_pairs, SDK patch): both shaders listed AND a shadow-map surface (pitch
  // 481-560 or 280). The game draws real geometry with these shaders too - the creator's body, a second camera's view, and
  // (2026-12-08) the fighters' skin damage / sweat maps every match frame: skipping them whole, even only in matches, gave
  // red blotches on the fighters and a broken VS screen (that whole skip was ~8 ms; the pair skip ~1 ms).
  if (!tn && !REXCVAR_GET(ufc3_shadows)) {
    Counts c;
    Apply({"gpu_debug_skip_vertex_shader", "BF1BAAC66917127F,1E6883FCCDE1F688,B6C9863F710683EC"}, c);
    Apply({"gpu_debug_skip_pixel_shader", "A4A965C189287B99"}, c);
    Apply({"gpu_debug_skip_pairs", "true"}, c);
    REXLOG_INFO("[ufc3] shadows off ({} set, {} for the GPU library, {} kept)", c.set, c.deferred, c.kept);
  }
  // The old SDK-only TRUE NATIVE lists: only when the D3D-layer stack (src/tn/d3d_owned.h) is not on.
  if (REXCVAR_GET(ufc3_true_native) && rex::cvar::GetFlagByName("ufc3_d3d_owned") != "true") {
    Counts c;
    const bool full = REXCVAR_GET(ufc3_true_native_set) == "full";
    for (const auto& f : kTrueNativeMin) Apply(f, c);
    if (full) for (const auto& f : kTrueNative) Apply(f, c);
    REXLOG_INFO("[ufc3] TRUE NATIVE (experimental, set {}): {} set, {} for the GPU library, {} kept, {} failed", full ? "full" : "min", c.set, c.deferred,
                c.kept, c.failed);
  }
  if (!REXCVAR_GET(ufc3_perf_defaults)) {
    REXLOG_INFO("[ufc3] perf defaults off (ufc3_perf_defaults=false)");
    return;
  }
  Counts c;
  for (const auto& f : kPerfDefaults) Apply(f, c);
  REXLOG_INFO("[ufc3] perf defaults: {} set, {} for the GPU library (applied when it loads), {} kept from config / "
              "launcher, {} failed", c.set, c.deferred, c.kept, c.failed);
}

// Every flag not at its compiled-in default, with its source (same line format as the 2K15 port's log).
void LogModifiedFlags() {
  for (const auto& name : rex::cvar::ListFlags()) {
    auto src = rex::cvar::GetFlagSource(name);
    if (src == rex::cvar::Source::kDefault) continue;
    REXLOG_INFO("[ufc3] modified: {} = '{}' (source: {})", name, rex::cvar::GetFlagByName(name), int(src));
  }
}

// Shadows off, the fight itself (measured 2026-12-08, 720p, Adreno 830: GPU ~18-19 -> ~15-16 ms on top of the pair skip,
// picture unchanged): while a round is fought (mode word 0x833CE4D4 = 0x6C, screen_navi.cpp's InFight) the listed shaders'
// draws are skipped into every surface they use then (SDK gpu_debug_skip_pitches; census: the shadow maps 560/280, the
// depth-only B6C9863F pre-pass at 1280 and 640, and 1E6883FC's small targets 80-400). NOT before the round: on select, the
// VS screen, the entrance and between rounds these shaders draw the fighters and their skin maps (skipping there gave
// broken panels / red blotches). Outside the fight phase the pair skip alone (shadow-map surfaces). From the navi poller.
// The surfaces skipped in the fight phase (live). 2026-12-08: 1280 / 640 (the screen-sized ones) left out - the phase word
// stays 9 between rounds, where the corner screen draws the fighters with these shaders (three copies of the picture).
REXCVAR_DEFINE_STRING(ufc3_fight_skip_pitches, "560,280,80,120,160,200,240,320,400", "UFC3",
                      "Shadows off: surface pitches skipped for the shadow shaders while a round is fought. Live");
bool InFight();  // screen_navi.cpp
void SyncShadows(const uint8_t* base) {
  if (REXCVAR_GET(ufc3_shadows) || rex::cvar::GetFlagByName("ufc3_d3d_owned") == "true") return;
  static int last = -1;
  static std::string last_list;
  auto load = [&](uint32_t a) { return __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + a)); };
  const int fight = load(0x833CE4D4u) == 0x6C && InFight() ? 1 : 0;
  const std::string list = REXCVAR_GET(ufc3_fight_skip_pitches);
  if (fight == last && list == last_list) return;
  if (!rex::cvar::SetFlagByName("gpu_debug_skip_pitches", fight ? list : "")) return;
  last = fight;
  last_list = list;
  REXLOG_INFO("[ufc3] shadows off: {}", fight ? "fight phase, every shadow-shader surface skipped" : "pair skip only");
}

}  // namespace ufc3

