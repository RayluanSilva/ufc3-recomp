# PORT_tex: textures by game object, the TRUE NATIVE flag set, SDK per-game constants

## Files written (src/tn/)
- `d3d_textures.h`, `d3d_textures.hooks.cpp`: port of wwe2k14-recomp d3d_textures.*. Includes `d3d_noring.h`, `guest_view.h` and `census_flush.h` (same folder).
- `d3d_owned.h`: `ufc3::d3d_owned::Apply()` + `ApplyGameConstants()`. Header only.
- `cvars_tex.cpp`: cvar definitions.
- `sdk_clear_shader_addresses.diff`, `sdk_decouple_frame_word.diff`: the SDK edits (git diff in toolchain/rexglue-sdk-src).

## Hooks installed (UFC <- 2K14). Each one runs its original when `wwe2k14_d3d_textures` = 0 (the default)
| UFC | 2K14 | what |
|---|---|---|
| 0x8236E658 | 0x82CA87C0 | create texture: registers the object when it returns |
| 0x8236BF48 | 0x82CAD760 | destroy resource: retires the id |
| 0x8236DD50 | 0x82CA7EB8 | texture lock core: **pass-through only** (2K14 ran WWE readback_ours here) |
| 0x8236CA08 | 0x82CA6BE0 | unlock flush: sends a Changed item |
| 0x82391990 | 0x82CCCF30 | D3DX create from file image: its objects are marked as file statics |

All five start a `sub_` in ufc3_all.lst. SetTexture 0x8236E9D8 is not hooked (2K14 did not hook it either). Its pointer array moved from dev+12920 to dev+12792 in `OnDraw`.

Dropped: the hooks on 0x82BD47F0 (engine unmap; `t_via_unmap` now stays false) and 0x827FB540 (movie plane flush; `PlaneFlushChanged` is kept but nothing calls it). Also dropped: every renderer_game/* and scene_live/* call (readback_ours, guest_tex_dirty, q2d_tap, movie_planes_tap, scene_screens). The `kCreators` table now holds only the library entries: d3dx_load 0x82391990 (kFileStatic) and d3dx_from_surface 0x82399BE8 (kUnknown). The 17 WWE game creators are gone, and so is the special case for 0x82BD4690/4720. Textures that UFC's own game code creates are therefore "unmapped" (kUnknown). That is the SDK's conservative kind: the memory watch stays on.

## Cvars defined (cvars_tex.cpp)
`wwe2k14_d3d_textures` (int, 0, range 0-2), `wwe2k14_d3d_textures_log_max` (int, 6000), `ufc3_d3d_owned` (bool, false).
Used here but defined elsewhere: `wwe2k14_d3d_record_lean` is declared in d3d_textures.h. The draw group defines it (2K14 cvars_5.cpp).

## d3d_owned list (138 + 3 switches; each one is set only while still at its default; GPU-library flags are deferred as in perf_defaults.cpp)
It is the union of:
- 2K14 kFlags;
- the D3D-layer flags, pace gate and present_every_frame from the 2K15 log's "modified:" lines;
- docs/perf_true_native_2k15.txt;
- gpu_native 2 / truth / truth_host_rt;
- the generic part of s95_lean (kernel_cs_spin_pause 8, kernel_timestamp_tick_ms 4, present_ui_idle_wait_ms 8);
- three generic 2K15 flags (gpu_vblank_precise_timer + spin 250, vulkan_system_constants_skip).

It then turns gpu_native_frame off and sets render_target_path_vulkan=fbo, overriding runtime values, as 2K14 did. On Android it also sets gpu_d3d_pace_gate, but only when both sync flags are on (piece 3 of 2K14 android_pace).

Left out:
- **Crowd:** own_crowd_all/lean/merge, crowd_input, gpu_d3d_own_crowd, scene_crowd_density_track. The SDK help texts say they key off WWE's crowd shaders D5E2FCC9 / C1028A64 / 183CC64A.
- **WWE game cvars:** crowd_cards, nf_lean, nf_reg_save, the low_power / load_turbo part of s95_lean.
- **swap_skip_translation(_pixel):** needs WWE's shader replacements.
- **gpu_m6_store / m6_variant_log:** not in the 2K15 phone build.
- **ApplyIntegrated.**

native_frame::Apply and low_ram::Apply are not ported. d3d_owned does not read their output: it switches native_frame off again, and low_ram only has to run before it.

## SDK per-game constants (defaults = 2K14, so 2K14 is unchanged)
- `gpu_d3d_clear_vs_address` / `gpu_d3d_clear_ps_address` (int32, d3d_copy_records.cpp). These are the same names the 2K15 build used. UFC sets them to 0x82017518 / 0x820174F0.
- `gpu_d3d_decouple_word_address` (int32, decouple_blend.cpp). 0 = no frame word, so the blend stays off. UFC sets it to **0x833C80C0** (timing block 0x833C80B8 + 8, the rate word in frame_rate.cpp; 2K14's was 0x8392DC38 + 8).
- `ApplyGameConstants()` sets all three on every start, as signed decimal, whether the switch is on or not.

## Other 2K14 addresses in SDK code (grep of src/ and include/, comments excluded)
- `gpu_d3d_scene_begin_cb` / `gpu_d3d_scene_end_cb` (d3d_noring.cpp): already turned into cvars by the ring group (sdk_scene_cb.diff). UFC has no equivalent (map_B), so they should be **0**. Ring group or integrator: make sure something sets them. d3d_owned does not.
- Everything else is a comment or a help string: command_processor.cpp, half2*.cpp, the d3d_noring.h / d3d_inline_draw.h / d3d_copy.h enum comments, the d3d_copy_records listing notes.

## Open questions / risks
- Textures made by the D3DX loader are typed kFileStatic, so the SDK may drop their memory watch (d3d_tex.cpp:131). That is safe only if UFC never rewrites a loaded texture from the CPU. Check it with a trace run (`--wwe2k14_d3d_textures=1`).
- The UFC creator table is not built (20 game callers of 0x8236E658). The census creator table from a trace run would fill it.
- Integrator:
  - call `ufc3::d3d_owned::Apply()` in pre-setup next to `ApplyPerfDefaults()`, before the GPU library loads;
  - add cvars_tex.cpp and d3d_textures.hooks.cpp to the build;
  - the SDK must be rebuilt for the 3 new cvars.
