# PORT_nomsaa: port of wwe2k14 --wwe2k14_force_no_msaa (tiling_hooks.h). Result: nothing to port

Short version: UFC 3 does not build an MSAA, tiled scene. The engine code that would tile is there but never
runs, and the D3D library is never in a tiling mode during the fight. So no `ufc3_force_no_msaa` patch was written,
and no code or codegen change was made. The fight being black has another cause (see the end of this file).

## What UFC has where 2K14 has its scene-target builder

2K14: sub_82C22AF8 builds a scene object's MSAA colour/depth targets from a 256-byte layout at object+12
(sub_82C222D0). Open sub_82C224A0 -> BeginTiling. Close sub_82C22650 -> EndTiling.

UFC (static reading of ufc3_all.lst; the listing has no per-line addresses, so they were counted from the `sub_` labels):

| UFC | What it is | Evidence |
|---|---|---|
| 0x827805B0 | scene open (2K14 sub_82C224A0) | if obj+40 == 0: SetRenderTarget(0, obj+20) 0x823786F0, SetDepthStencil(obj+24) 0x82378418, then BeginTiling 0x82380408 with rects = table + obj[0]*248 + 8 and count = table + obj[0]*248 + 4; then obj+40 = 1 |
| 0x827806C8 | scene close (2K14 sub_82C22650) | per-tile loop over the same table entry: 0x82380298 (tile select) + resolve 0x8238D4F0, then EndTiling 0x82380A70 |
| 0x820EA990 | layout table: entries of 248 bytes (+4 tile count, +8 up to 15 rects x1,y1,x2,y2) | `lis -32241 / addi -22128`. Only the open and close functions use it. It is a static table, unlike 2K14's per-object 256-byte layout that a builder fills |
| 0x82780500 (via 0x82780920) | scene object release: obj+4..+24 released (0x8236C538), obj+0 = 0 | only caller: device destroy 0x8273BA60 |
| 0x8273A998 / 0x8273AC58 | render commands (thunks 0x8277F7E0 / 0x8277F7F0) that open / close `render device+188` | run only if device+176 (frame begun), device+184 and device+188 (scene object) are all non-zero |
| 0x8273B6C0 | render device creation (2K14 sub_82BA8018). Device global = 0x833B98B8 (`lis -31940`, -26440) | sets device+184 = device+188 = 0. Present params at device+16, zeroed with memset(124), so the MSAA type at device+32 stays 0. CreateDevice 0x82374F80; back buffers made with CreateSurface 0x8236E778 using MultiSample = device+32 (0) |

Nothing stores a non-zero value at device+184 / +188. Every `stw`/`std` at +184/+188 in a function that loads the
device global was checked: only 0x8273B6C0 (stores 0) and 0x8273BA60 (destroy, stores 0) touch them. No scene-object
builder exists, so the 2K14-style scene targets are never created. BeginTiling 0x82380408 has a single caller,
0x827805B0, and no address-of reference.

The MSAA argument of CreateSurface 0x8236E778 (r6) is 0, or comes from a 0 source, at every caller in the game:

- 0x8273B6C0: device+32, which is 0.
- 0x82381FA0: the library's CreateDevice. It uses the present params +16, i.e. device+32.
- render command 59, 0x82761AF8 (the only builder is 0x82761EC0, and its only caller 0x82785498 passes r8 = 0).
- 0x82761B60: reads command+28; no builder that writes a non-zero value was found.
- Every other caller passes `li r6,0`.

The other library entry that sets a tile count is BeginCommandBuffer 0x82372A00 (it writes device+12996 and ORs
byte 11068 with 0x30). Its only caller, 0x82784EE0, passes 0 tile rects (`li r9,0`).

2K14's target creation 0x82CA88E0 / 0x82CA82F0 maps to 0x8236E778 / 0x8236E188 at the texture delta 0x93A168.
0x8236E778 calls 0x8236E188, and its callers pass (width, height, format, multisample, params), which matches.

## Runtime check (scratchpad tn\run_fight.log, fight scene, about 1350 draws a frame)

- Calls to BeginTiling, EndTiling and the 0x82380778 / 0x82380F28 pair are counted as copy fallback `tiling_call`
  (d3d_layer_copy.hooks.cpp). A library copy inside a tiling mode (byte 11068 & 0x31) is counted as `tiling`. Over
  frames 0-5400, both counts are **0**. The only copy fallback is `res_clear`: 0 in menus, then 3178 / 6479 / 5777 /
  16260 / 28195 for each 600-frame window in the fight.
- The SDK says "sequence repeats = tiling replays", but that number counts any token that runs again (command-buffer
  replays too). In the fight it is about 200 repeats per about 7400 tokens. A 4-strip tiled scene would replay about 3
  tokens out of every 4.
- The emulated-draw breakdown shows "msaa 0.0" for every window. The render targets that appear in the log are
  "msaa 0".

## EDRAM fit (2K14 FitsEdramWithoutMsaa, for the record)

1x colour + depth, 32-bit, with a tile of 80x16 pixels. 1280x720 = 16 x 45 = 720 tiles per target, 1440 for both, out
of 2048: it fits. 960x540 (`ufc3_render_height=540`) = 12 x 34 = 408 tiles per target, 816 for both: it fits. That is
already what UFC does, because its targets are 1x.

## Code state (left as it was on purpose)

- No tiling_nomsaa.cpp. No config\*.toml was added and ufc3_manifest.toml `includes` was not changed, so codegen does not need to be re-run.
- The d3d_noring.h TickTransition gate still reads `wwe2k14_force_no_msaa`. The placeholder in vdswap_tn.cpp
  still defaults to true. That is the correct value for UFC, because the scene is one tile. run_fight.log shows the
  gate open: "[d3d][noring] on at guest frame 0: level 3". If the name bothers you, rename it, but that is cosmetic.
  `Recording()` still sends any library tiling or recording mode back to the ring.
- If UFC ever turns out to tile (for example a console-only setting), the place for a patch is 0x827805B0 /
  0x827806C8 (force a 1-tile entry). Don't add a builder hook: UFC has no builder.

## Where the black fight probably comes from instead (not investigated here)

- `res_clear` copy fallbacks appear only in the fight and grow to thousands a window: Resolve 0x8238D4F0 with a
  clear, declined by d3d_layer_copy.h, so the original runs on the ring path.
- "[native][frame] ... native scene 0.0, post 1345.8": every fight draw is classed as post, none as scene.
- "[d3d][record] refused by: claim 22225, no pipeline 23174, cover 44552, index 31952".
