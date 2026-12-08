# PORT_draw: the draw group (2K14 D3D layer F1 / F3 + half2 hooks) ported to UFC 3

Not built (as the brief asks). Every SDK symbol used was checked in `toolchain/rexglue-sdk-src/include`. Every hooked or called
address was checked to be a `sub_X:` start in `ufc3_d3d.lst`.

## Files written (src/tn/)
- Shared helpers (the other groups include them): `guest_frame.h`, `run_log.h` (scans `logs/ufc3_NNN.log`), `guest_view.h`,
  `guest_gpu_only.h`, `half2_cp.h`, `census_flush.h`, `feed_seen.h` (empty macros only), and also
  `renderer_adapter/census_flush.h`, a one-line forwarder so the copied `#include "renderer_adapter/census_flush.h"` still resolves.
- Port: `d3d_layer.h`, `d3d_shader_bind.h`, `d3d_hiz.h`, `d3d_inline_types.h`, `d3d_layer_inline.h`, `half2_hooks.h`,
  `half2_hooks.hooks.cpp`, `cvars_draw.cpp`.
- To compile, `half2_hooks.hooks.cpp` needs the ring group's `d3d_noring.h` and `owner_timing.h`, and the tex group's
  `d3d_textures.h`. Those files hold the inline definitions that `d3d_layer.h` only declares: `TakeRecord`, `NoteWriter`, `OnDraw`.
  All three are present in src/tn now. `d3d_layer_copy.h` is no longer included by `half2_hooks.h`, because nothing here uses it.

## Hooks installed (UFC address <- 2K14 address)
| UFC | 2K14 | what | default (all cvars off) |
|---|---|---|---|
| 0x82384100 | 0x82CB19E0 | DrawIndexedVertices: OwnerNullDraw / layered record (0x7C) / AroundWriter kind 1 | original |
| 0x823832E8 | 0x82CB1520 | BeginVertices: inline record Begin / AroundWriter kind 2 | original |
| 0x823832D8 | 0x82CB1510 | EndVertices: inline record End (0x7E token) | original |
| 0x8238E000 | 0x82CB4B00 | clear core: AroundWriter kind 3 (attribution only) | original |
| 0x8238C3A0 | 0x82CAEA30 | resolve core: AroundWriter kind 4 (attribution only) | original |
| 0x8237F3B0 | 0x82CBE210 | VS IM_LOAD_IMMEDIATE copy (half2 compare mode only) | original |
| 0x8237E960 | 0x82CBD7C0 | float bank flush (half2 compare mode only) | original |
| 0x8237F500 | 0x82CBE368 | literal-constant loader (half2 compare mode only) | original |
| 0x8237BD60 | 0x82CB37C0 | present: half2 state log / detached switch. **It also advances `wwe2k14::g_guest_frame`** (2K14 did that in FrameStats::OnSwap). The census lines and the ring group's no-ring "from frame" rule depend on it | original + frame++ |
| 0x82370460 | 0x82CB6EA8 | kick / segment switch: AroundBoundary (half2 logging only) | original |
| 0x82383CE8 | (none) | DrawVertices: the indexed draw's flush + DMA DRAW chunks over a static sequential index buffer (`AutoIndexDraw`) | original |
| 0x823837A8 | (none) | BeginIndexedVertices: the inline record, de-indexed at EndVertices (`d3d_inline::BeginIndexed` / `End`) | original |

The record code also calls: the reservation 0x82370698 (2K14 0x82CB70E0), the segment switch 0x82370460, the VS patch routine
0x8237EAB0 (2K14 0x82CBD910, with lr 0x8237F710). The caller lr is 0x82384108.

Changed constants (each has a `// UFC:` comment in the code):
- prim table 0x82003670
- index buffer +12684
- viz +12435 / +12370
- VS / PS objects +12944 / +12940
- declaration +12120 (-120)
- stride array +12776, stride mirrors +12136 / +12144
- +12688 (in place of 12816), +12156 (in place of 12284), +13776 / +13784 (in place of 13904 / 13912)
- inline end / data / dwords +13716 / +13720 / +13728

## Checked in the UFC listing (not only taken from the maps)
- The DrawIndexedVertices chunk loop 0x82384364-0x8238456C matches the C++ chunk logic exactly: split rule, overlap, swap bits,
  32-bit form, viz & 0x13F, 0x2102 base vertex.
- The HiZ-word function 0x8237E038 matches HizPrepass() instruction by instruction.
- In the shader bind 0x8237F788, the pixel-shader branch, the interpolator compare, the binned test, the vertex-shader branch, and
  the 10528 / 10532 words all match Plan().
  - The UFC-only details do not change a plan: the variant-1 choice sits only on the no-pixel-shader branch (already Fail::kNoPs),
    and when 11068 bit 0x80 is set, UFC uses the copy path instead of the slot cache (same patched bytes).
- The literal table walk 0x8237F500 matches AddLiterals().
- The BeginVertices stride rule (+12776 / +12136 / +12944) and fetch bit 0 clear match.

## Cvars defined (cvars_draw.cpp)
| cvar | default |
|---|---|
| `wwe2k14_d3d_layer` | false |
| `wwe2k14_rdr_owner` | **false** (see below) |
| `wwe2k14_d3d_layer_owner_null` | true |
| `wwe2k14_d3d_bind_verify` | false |
| `wwe2k14_d3d_record_lean` | false |
| `wwe2k14_d3d_rec_timer` | false |
| `wwe2k14_d3d_inline` | true |

`wwe2k14_rdr_owner` defaults to false here, unlike 2K14's stream-free build, which pinned it true. UFC has no owner renderer, and
true combined with `owner_null` would turn every indexed and inline draw into bookkeeping only, so nothing would be drawn.

## Left on the fallback (and why)
- DrawVertices and BeginIndexedVertices fall back to the original (PM4) only when the layer is off or a check fails. A fallback
  is counted per reason, plus "UFC draws left on PM4 (fell back)" in the `[d3d]` census line, and logged once.
- 2K14 hooks not ported:
  - 0x82CB5D80 begin-segment boundary: map B has only a guess for the UFC address. It is logging-only.
  - 0x82CBABB0 gamma ramp: not found in UFC, and its only user was the WWE renderer.

## UFC-only writers under the TRUE NATIVE cut (second pass)
Under the cut, `D3dDirectAccess::CutDraw` (SDK `vulkan/native/owned_front_own.cpp` ~2010) drops non-DMA draws, and PM4 never
reaches ExecutePacket. Both writers are now rewritten in the game hook. The SDK is unchanged.
- **DrawVertices 0x82383CE8** (`d3d_layer.h`: `LayeredDraw(ctx, base, sequential=true)`, the IndexedDraw body made shared).
  - Listing checked: r3 dev, r4 prim, r5 start vertex, r6 count.
  - The flush 0x82383CE8-0x82383F44 has the same calls, shadows, order and mask clears as DrawIndexedVertices.
  - Each chunk writes 0x2102 <- start vertex, then DRAW_INDX 0xC0012201 {viz & 0x13F, (n << 16) | prim | 0x80}.
  - The split is the same; the next chunk starts at vertex start + n - overlap. The multiplier is read only past 65,535 (twllei).
  - The rewrite: DMA chunks, 16-bit, swap k8in16, base = a static buffer of indices 0..65535 (big-endian), base vertex = the
    chunk's start vertex.
  - The buffer (`SeqIndexBuffer`) is allocated and filled once, then never written. It is taken from the SDK's own physical reserve
    (`rex::memory::D3dLayerTakePhysicalReserve`, 128 KB of the 3.25 MB, logged in `[d3d][mem]`). If the reserve is used up,
    it comes from `SystemHeapAlloc(kSystemHeapPhysical)` instead.
  - Primitive types taken: 1-6, 8, 12-14. Anything else falls back (`auto_prim`).
  - New fallback reasons: `auto_prim`, `seq_index_buffer`. The shared reasons are `extents_mode`, `oom_mode`, `shader_bind`,
    `prepass`, `half2_full` and `bad_prim` (no multiplier, only past 65,535).
- **BeginIndexedVertices 0x823837A8** (`d3d_layer_inline.h`: `BeginIndexed` -> `BeginImpl`, shared with Begin; `End` de-indexes).
  - Listing checked: D3DDevice_BeginIndexedVertices(dev r3, prim r4, BaseVertexIndex r5 (-> 0x2102), NumVertices r6,
    IndexCount r7, IndexFormat r8 (bit 2 = 32-bit, bits 0-1 = DMA swap), stride r9, ppIndexData r10, ppVertexData = 9th arg at
    caller sp+84).
  - The stride rule is BeginVertices'. The flush is BeginVertices', except that fetch bit 0 is not cleared (the draw's 6 slot-31
    words overwrite it anyway).
  - The original takes two 0x8236F240 blocks: vertices (count * stride / 4 dwords), then indices (count or (count+1)/2 dwords).
  - Slot 31 <- {0,0,0,0, vtx|3, size}. The DMA DRAW_INDX is 0xC0032201.
  - Bookkeeping: +13720 / +13724 / +13728 / +13732. Then *ppVertexData / *ppIndexData, return r3 = 0.
  - Ours: vertices at the thread scratch, indices 16-aligned after them, the same bookkeeping and outputs. slot31_words = 0.
    The record's vertex count = the index count.
  - At End: vertex[base + index[i]] is copied to position i (valid for any primitive type). An index past NumVertices gives a
    zero vertex, counted as `biv_bad_indices`. The result goes out through the 0x7E inline record path.
  - End still acts only on a draw that Begin or BeginIndexed opened (`t_open.active`).
  - Primitive reset (third pass, after the phone run showed `index_restart` fallbacks in the fight):
    - Reset is PA_SU_SC_MODE_CNTL (0x2205, shadow +10568) bit 21. The value is VGT_MULTI_PRIM_IB_RESET_INDX (0x2103, shadow
      +10456; UFC's setter is 0x82376938).
    - As in the SDK's primitive processor, the decoded index is compared with the register. A 16-bit list never matches a
      value above 0xFFFF.
    - Line strip (3), triangle fan (5), triangle strip (6): End splits the stream at reset indices and expands each strip into
      a list: a LINE LIST (2) for line strips, a TRIANGLE LIST (4) for fans and strips.
    - Strip winding: odd triangle (s[j], s[j+2], s[j+1]). Fan triangle: (s[j+1], s[j+2], s[0]). Degenerate triangles are kept.
    - The list goes out in token-sized slices. Each slice is one inline record with the same state runs (idempotent) and its own
      sequence. Begin only checks that one primitive fits.
    - Lists (1, 2, 4, 8, 13): reset does not apply (the SDK's behaviour), so they get the plain de-index. A reset-valued index
      there is out of range: zero vertex, counted.
    - Other strip types under reset (line loop, quad strip, polygon, the 2D ones): still `index_restart`, the original runs.
    - Census: "restart-expanded to a list" (`biv_expanded`).
  - New inline fallback reasons: `index_format` (other than 16-bit none/8in16, 32-bit none/8in32), `index_restart` (see
    above), `indexed_args` (0 vertices or stride, null out-pointers).
    The shared reasons are `too_big` (de-indexed bytes > 40,000, or the scratch), `shader_bind`, `hiz_prepass` and `extents_mode`.
- Call sites seen: DrawVertices (prim 4, start 0, count 6). BeginIndexedVertices sub_82785B58 (format from the object, 1 = 16-bit)
  and 0x8278B03C (prim 4, base 0, format 1, stride 36).
- Not built or run. To check in a run:
  - the `[d3d]` census: "DrawVertices taken", "BeginIndexedVertices de-indexed", and left on PM4 = 0;
  - the `[d3d][mem]` line for the sequential buffer.
## Open questions
0. The cut's typed draw reads the sequential buffer as a normal DMA index buffer (physical address from the SDK reserve). Check
   in a run that nothing in the cut treats reserve addresses as special.
1. `VerifyCopy` (diagnostic, behind `wwe2k14_d3d_bind_verify`, default off) still reads the 2K14 slot-cache stamps (decl+48,
   vs+40, vs+48). These were not re-checked against UFC 0x8237F648.
2. The clear core 0x8238E000 is "likely" in map A and "sure" in map C. It is used here only as the half2 kind-3 attribution
   wrapper. If the copy group hooks 0x8238E000 or 0x8238C3A0 directly, the two REX_HOOK_RAWs collide: the integrator should keep one
   and chain the other.
3. The tex group's `d3d_textures.h` includes `d3d_noring.h`, and `d3d_layer_copy.h` includes `owner_null_copy.h`, which was not
   present yet when this was written. Neither is mine.
