// ufc3 port, group "draw": the definitions of the cvars declared (REXCVAR_DECLARE) only in the draw group's headers
// (d3d_layer.h, d3d_shader_bind.h, d3d_layer_inline.h). Names kept from 2K14 (the SDK queries wwe2k14_d3d_layer by name).
// 2K14 defaults and help texts, except wwe2k14_rdr_owner (see below).

#include <cstdint>
#include <string>

#include <rex/cvar.h>

// d3d_layer.h
REXCVAR_DEFINE_BOOL(wwe2k14_d3d_layer, false, "wwe2k14",
                    "Session 87 (D3D layer F1, experimental): the library's indexed-draw writer is replaced by a record "
                    "built from the device object (register runs, shader identity, the draw) that the command processor "
                    "applies directly; needs an SDK build with gpu_d3d_layer_abi, a counted, logged fallback runs the "
                    "original writer");
// UFC: default FALSE (2K14's stream-free build pinned it true: there the WWE renderer owned the window). UFC has no owner
// renderer; true here with wwe2k14_d3d_layer_owner_null would turn every indexed draw and inline draw into bookkeeping only
// (nothing drawn).
REXCVAR_DEFINE_BOOL(wwe2k14_rdr_owner, false, "wwe2k14",
                    "Owner mode (a renderer of the game's own draws owns the window; the old path draws nothing). UFC has no "
                    "such renderer: keep false");
REXCVAR_DEFINE_BOOL(wwe2k14_d3d_layer_owner_null, true, "wwe2k14",
                    "Session 100 (speed): in owner mode (--wwe2k14_rdr_owner, the old path draws nothing) the library's indexed draw "
                    "(or the layer's) is replaced by the device bookkeeping it leaves (the shader bind's device words, the dirty masks and "
                    "flush flags cleared as the flush does): no packets or record for a command processor that would not draw them");

// d3d_shader_bind.h
REXCVAR_DEFINE_BOOL(wwe2k14_d3d_bind_verify, false, "wwe2k14",
                    "Session 87 (D3D layer shader bind): compare each patched vertex-shader copy with the shader object's own "
                    "microcode when the library's slot cache says it holds the same patch (declaration id and strides equal), "
                    "and count / log differences ([d3d] bind verify)");
REXCVAR_DEFINE_BOOL(wwe2k14_d3d_record_lean, false, "wwe2k14",
                    "Session 94 (idea 5, game-thread cost of TRUE NATIVE's record building): per-call trims in the D3D layer that "
                    "cannot change a record's bytes - the texture slot walk visits only the dirty slots (no shadow reads of the "
                    "clean ones) and the patched vertex-shader copy is found by a per-thread cache validated by comparing the "
                    "source bytes instead of hashing them ([d3d][rec] lines)");
REXCVAR_DEFINE_BOOL(wwe2k14_d3d_rec_timer, false, "wwe2k14",
                    "Session 94: time the game thread's D3D record building on 1 guest frame in 8 and print [d3d][rec] every 600 "
                    "frames (diagnostic; off = no clock reads, no line; a bench pair passes it in both arms)");

// d3d_layer_inline.h
REXCVAR_DEFINE_BOOL(wwe2k14_d3d_inline, true, "wwe2k14",
                    "Session 87 (D3D layer F3, experimental, active only with wwe2k14_d3d_layer): the library's inline-vertex draw pair "
                    "(BeginVertices / EndVertices: HUD, sprites, particles, post-effect quads) becomes one record + token "
                    "executed by the command processor; a draw with a flush block that is not a plain shadow read is counted "
                    "and left to the original pair");
