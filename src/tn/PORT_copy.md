# PORT_copy: clear / resolve / GPR split / tiling (group "copy")

## Files written (all in src/tn)
- `d3d_layer_copy.h`: from 2K14 `d3d_layer_copy.h` (Clear, Resolve, GPR split, census, fallbacks).
- `d3d_layer_copy.hooks.cpp`: the 7 hooks.
- `d3d_resolve_mip.h`: from 2K14; only the bpe table address changed (0x820823B0 -> 0x82012898). BlockDims 0x8236CAA8 checked: same compares.
- `d3d_copy_layout.h`: copied unchanged (kAbi 3, the same as the SDK's kD3dCopyAbi).
- `owner_null_copy.h`: from 2K14, with UFC addresses. **Compiled off** (`kOwnerModeExists = false`): UFC has no owner renderer (see the ring group's owner_timing.h).
- `d3d_core_flush.h`: NEW. The partial dirty flush UFC inlined into both cores (see below).
- `cvars_copy.cpp`: the cvar definitions.
- Uses, but does not copy: `d3d_hiz.h` and `d3d_layer.h` (draw group), `d3d_noring.h` and `d3d_textures.h` (included by the hooks .cpp as in 2K14: WriteRing calls TakeRecord), `census_flush.h`, `guest_frame.h`, `half2_cp.h`, `feed_seen.h`.

## Hooks (UFC <- 2K14)
| UFC | 2K14 | role | taken / fallback |
|---|---|---|---|
| 0x8238E7B8 | 0x82CB52B8 | Clear wrapper (same args: r4 count, r5 rects, r6 flags, r7 ARGB, f1 depth, r9 stencil. The core 0x8238E000 takes a built rect, so the wrapper is the match) | record, or original |
| 0x8238D4F0 | 0x82CAFB88 | Resolve wrapper (stack args at entry r1+92 / +100, checked) | record, or original |
| 0x82371D40 | 0x82CB0F58 | GPR split (tail 0x823712B8, lr 0x82371E20) | dropped, tail run |
| 0x82380408 | 0x82CB78E0 | BeginTiling (likely) | counted pass-through |
| 0x82380A70 | 0x82CB7C50 | EndTiling (likely) | counted pass-through |
| 0x82380778 / 0x82380F28 | none | the second begin/end-like pair (map_C) | counted pass-through |

All hooks run the original when `wwe2k14_d3d_layer` or `wwe2k14_d3d_copy` is off.

## The UFC difference: the inlined dirty flush (checked in the listing)
Both cores contain the same **partial** flush: clear 0x8238E14C-E2F0 (after the empty-rect exit), resolve 0x8238C95C-CB00 (when params == 0).
- What it flushes: the HiZ pre-pass when `+40 & main`; main blocks 0x2200 / 0x2180 / 0x2000 / 0x2100; fetch block 0x2280; misc block 0x2300. These are the same rotations as F1's IndexedDraw.
- What it does not flush: VS/PS floats, the shader bind (bits 17-20), fetch constants, misc 0x2380, clip planes and 0x4900.
- The hook now writes those runs, plus the 0x82374A08 runs (0x5C8, and 0xE00 / 0xE40), as **one F1 token**. It uses F1's opcode, magic and `dl::g_seq`, and goes ahead of the copy record. Then it clears the masks exactly as the listing does.
- The pre-pass case falls back (reason `prepass`), as F1 does.
- The draw group exposes no shared helper, so this is a local copy (`d3d_core_flush.h`).

## Other changes vs 2K14
- ComputeResolve: `case 50` removed.
- Resolve device effects, re-read in UFC:
  - 11070 &= ~8.
  - Depth-clear flags.
  - 0x82374A08 (always called when L136 == 0).
  - The arm (11072 |= 0xC0, +32 top bits) now also on a depth-clearing resolve. The test is on L144, so 2K14's `else if` was wrong.
  - +10776 = +10788 = 0.
- New fallback `res_flags`: flags 0x4000 / 0x8000 with the globals 0x833604CC / 0x833604D0 at 0 (L144 / L136).
- New fallback `oom_mode`: byte 11069 & 0x20.
- New fallback `no_token`: dirty runs pending while F1's token ABI is absent.
- The clear shader cvars `gpu_d3d_clear_vs_address` / `_ps_address` (from the SDK patch) are set once, before the first clear record, to 0x82017518 / 0x820174F0.
- Globals:
  - bpe table 0x82012898, zero point 0x820174E8, depth scale 0x8200E140, default colour 0x820DA580.
  - 0x83946FD0/D4/D8 -> 0x833604C8/CC/D0.
- Device offsets 12816 / 12832 / 13024 / 12288 / 13052 -> -128.

## Resolve clears (follow-up: fight res_clear fallbacks)
The resolve no longer refuses a float-depth clear or a non-zero colour clear: the `res_clear` reason is no longer produced.
- **Depth clear**: transcribed from 0x8238BAD0, the r4 = 0 path (`DepthClear`).
  - Integer formats: `fctidz(d * [0x8200E140]) << 8 | stencil`.
  - Float formats (device+10376 bit 16): the 20e4 packing 0x8238BA68 (`Float24Depth`), with stencil in the low byte.
  - Also +10792 (RB_TILE_CLEAR): `fctidz(d * [0x820174B0])`, or `(v >> 21) & 0x7FF` for float. It is or'd with `((stencil != byte 10562) << 11) ^ ((~w10560 & 0x20) << 6)`.
  - Device stores, as the original: +10796, +10792, misc |= 0x300.
- **Colour clear**: the library's own helper 0x8238C068 is **called**, not transcribed (`ColourClear`).
  - Arguments are set as the core sets them at 0x8238C8B4-C8C4: r4 = 0, r5 = src, and v1 = the colour vector. v1 is loaded lane-reversed, as lvx128 does: lane k = element 3 - k.
  - The packer 0x8238BBF0 is a 16-way jump table over the colour format, with byte tables in .rdata and a CRT call. Calling it makes every format exact, so there is no per-format fallback.
  - It is pure: it writes only +10800, +10804 and misc |= 0xC0.
  - The argument registers are saved and restored around the call.
- **Order**: the helpers run before the core flush, as in the original. Their misc bits are flushed with it, so the token carries 0x231C-0x231F.
- **Fallback checks**: the pre-pass and token-ABI checks moved ahead of the helpers. A failure after them restores the shadows and the argument registers.
- **Meaning matches the SDK**: it writes kDepthClear / kColorClear / kColorClearLo straight into RB_DEPTH_CLEAR / RB_COLOR_CLEAR / _LO (d3d_copy_records.cpp:418-420). The library's flush sends the same shadows to those registers.
- **Verify mode**:
  - Depth and tile clear: the transcription is compared with +10796 / +10792.
  - Colour clear: the helper is run after the original, its writes are put back, and the result is compared with +10800 / +10804. This checks the source argument and the lane order.
  - All values are logged.

## Cvars defined (cvars_copy.cpp)
`wwe2k14_d3d_copy` (true), `wwe2k14_d3d_copy_verify` (0), `wwe2k14_d3d_copy_depthonly` (false), `wwe2k14_d3d_copy_mip` (false), `wwe2k14_owner_null_copy` (true, unused in UFC).
Not defined here: `wwe2k14_d3d_layer`, `wwe2k14_rdr_owner`, `wwe2k14_d3d_layer_owner_null` (declared in d3d_layer.h, draw group).

## Left on the fallback
- Clears with rectangles.
- Tiling / extents mode (11068 & 0x31).
- HiZ tiling path.
- Depth-only clears unless `_depthonly`.
- Resolve: params, format 61, 3D, fence 0, level/slice unless `_mip`, flags 0x4000/0x8000 (`res_flags`).
- The HiZ pre-pass in the core flush.
- Tiling calls: pass-through only.

## Open questions
1. The clear colour convention (ARGB / 255) is still UNCONFIRMED. UFC uses vupkd3d + scale/bias at 0x820175A0 / 0x82017590, which were not read: their data is not in the listing.
2. BeginTiling / EndTiling are "likely" only. Which pair is Begin/EndTiling and which is Begin/EndZPass is unsettled.
3. `SetFlagByName` for the clear-shader cvars runs from the game thread on the first clear. The integrator may prefer to move it to startup (main.cpp).
4. Not compiled (per the brief). Every SDK symbol used exists: `rex::cvar::GetFlagByName` / `SetFlagByName`, `PhysicalHostOffset`, `REX_HOOK_RAW` / `REX_EXTERN`.
