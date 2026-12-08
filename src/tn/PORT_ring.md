# PORT_ring: the no-ring queue (2K14 d3d_noring) for UFC 3

## Files
- `src/tn/d3d_noring.h`: from 2K14 `src/d3d_noring.h` (the queue, the hand-over, EmitInterrupt, AfterVdSwap, TakeRecord).
- `src/tn/d3d_noring.hooks.cpp`: from 2K14 `src/d3d_noring.hooks.cpp` (the 11 hooks). Compile this unit.
- `src/tn/owner_timing.h`: the 4 owner_timing answers (Fence / Interrupt / Flip / Submit) as `return false` stubs. UFC has no owner
  renderer and no scene-timing callbacks, so 2K14's owner_timing (scene_timing_fixed, boot submit and the rest) is not ported.
- `src/tn/cvars_ring.cpp`: cvar definitions. Compile this unit.
- `src/tn/sdk_scene_cb.diff`: the SDK edit (already applied to `toolchain/rexglue-sdk-src/src/graphics/d3d_noring.cpp`).

Includes the header expects in `src/tn/`: `d3d_layer.h` (group "draw": `dl::Ld32/St32/Ld64/St64`), `guest_frame.h`, `half2_cp.h`,
`guest_view.h`, `guest_gpu_only.h`, `census_flush.h` (shared helpers). `d3d_textures.h` (group "tex") is included only if it exists
(`__has_include`).

## Hooks (UFC <- 2K14). All of them fall back to `__imp__` when `wwe2k14_d3d_noring` is 0 (the default)
| UFC | 2K14 | what |
|---|---|---|
| 0x8236F808 | 0x82CB5EF0 | ring submit: pieces go to the queue (level >= 1) |
| 0x8236FC98 | 0x82CB63D0 | segment-end fence pair: Fence item (bookkeeping +13480 / +13484) |
| 0x82370068 | 0x82CB6510 | interrupt emitter: Interrupt / FlipHandshake item |
| 0x8237B930 | 0x82CB3300 | flip handshake: the level hand-over + one FlipHandshake item. lr ids 0x8237B94C / 58 / 7C / 0x8237BAE4 |
| 0x8237BAF8 | 0x82CB34E0 | front-buffer packet: Registers item; calls the handshake when +24264 bit 0x4 is set |
| 0x82374A08 | 0x82CB21F8 | 0x5C8 / 0xE00 / 0xE40 flush: Registers item |
| 0x82375058 | 0x82CA8CD0 | window scissor (plain case): Registers item; surfaces +12688 / +12976 |
| 0x82377BF8 | 0x82CAB868 | bin state + scissor restore: bin ops (+12956 / +12960), then the original with r4 = 1 |
| 0x82380298 | 0x82CB7770 | extents-wrapper decision: its last SET_BIN_MASK_LO packet becomes a bin op (recording test +13472) |
| 0x8236FAD8 | 0x82CB61C0 | kick coherency handshake: dropped at level 3 when `wwe2k14_d3d_drop_coher` is on |
| 0x82378C98 | 0x82CBAEE0 | 11044 bits 12-13 + 0x5C8 / 0xF01: Registers item |
Called directly: 0x82387880 (profiling helper), 0x82380298, 0x82370460 (kick), 0x8237B930. Every target is a `sub_X:` start in ufc3_d3d.lst.
Constants: flip scheduler 0x8237B6D0, device holder 0x82000A28 / 0x82000A2C, offsets per map_B (all -128 above 12100). Each one has a
`// UFC: 2K14 -> UFC` comment. I checked the handshake, front buffer, fence, emitter, flush, scissor, bin restore, 0x82378C98 and
coherency listings against the transcriptions.

## What differs from 2K14
- device+24584 does not exist in UFC. The handshake waits iff flag == 0. The front-buffer packet tests only (+24264 & 4).
- Scene timing: `kSceneBegin = kSceneEnd = 0`, and EmitInterrupt also checks callback != 0. No SceneTiming item is ever produced.
- Coherency drop: UFC 0x8236FAD8 keeps one range qword. Drop condition: `Ld64(dev+12128) == 0x00000000FFFFFFFF` (the 2K14 `+12256 == 0`
  test is removed). In UFC the count is 11 * ((range != empty) + (byte 11070 bit 0x04)), so with the range empty the same 11-dword block is dropped.

## Cvars defined (cvars_ring.cpp; 2K14 defaults)
wwe2k14_d3d_noring (0), wwe2k14_d3d_noring_from_frame (0), wwe2k14_d3d_noring_verify (0), wwe2k14_d3d_noring_defer (1),
wwe2k14_d3d_drop_coher (false), wwe2k14_d3d_noring_scissor (1), wwe2k14_nf_lean (false), wwe2k14_nf_reg_save (false).
The ring files do not read wwe2k14_nf_lean or wwe2k14_nf_reg_save. They are defined because they are this group's, and 2K14's d3d_owned
preset sets them by name. Drop them if nobody uses them.

## SDK edit (scene callbacks): integrator must set them for UFC
`kSceneBeginCb / kSceneEndCb` (2K14 0x82C16978 / 0x82C16980) are now the uint32 cvars `gpu_d3d_scene_begin_cb` / `gpu_d3d_scene_end_cb`.
Their defaults are the 2K14 values, and 0 means never match. **UFC must set both to 0**, e.g. in OnPreSetup or perf_defaults:
`rex::cvar::SetFlagByName("gpu_d3d_scene_begin_cb", "0"); rex::cvar::SetFlagByName("gpu_d3d_scene_end_cb", "0");`
(or `{"gpu_d3d_scene_begin_cb","0"}, {"gpu_d3d_scene_end_cb","0"}` in a defaults table). Strictly it does not matter, because the UFC exe never
emits a SceneTiming item, but it keeps 2K14 addresses out of UFC.

## Glue the integrator owns (as in 2K14, not done here)
- `wwe2k14::d3d_noring::AfterVdSwap(base, buffer_guest)` is called from the VdSwap override after `VdSwap_entry` (level >= 2 Present item).
- `wwe2k14::d3d_noring::TakeRecord(base, dev, w, n)` is called from `d3d_layer::WriteRing` (level 3), owned by group "draw".

## Left on the fallback / open questions
- **The no-ring mode never turns on unless `wwe2k14_force_no_msaa` reads "true"**. TickTransition keeps the 2K14 gate: "the scene tiles
  without it". UFC has no such cvar, so with any `wwe2k14_d3d_noring` value the mode stays off and logs one warning. The integrator has
  two options: (a) define or alias it once UFC's scene is known to be single-tile, or (b) change that gate. `Recording()` still protects the tiling modes.
- Comment-only addresses with no UFC map (fence-done test 2K14 0x82CB5A20, tiling end 0x82CCA850, scissor callers 0x82CB04D0 /
  0x82CAB280) are written as "(unmapped 82CB....)". The scene close 0x82C22650 is a game caller that was not found in UFC (comment only).
- Nothing was built (per the brief).
