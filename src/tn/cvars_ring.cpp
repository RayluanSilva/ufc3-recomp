// UFC 3 port (src/tn, group "ring"): the definitions of the cvars src/tn/d3d_noring.h declares, plus the two native-function cvars
// assigned to this group (wwe2k14_nf_lean / wwe2k14_nf_reg_save: NOT read by the ring files; defined so that code which sets them by
// name, e.g. 2K14's d3d_owned.h preset, finds them). Defaults and help text are the 2K14 ones (wwe2k14-recomp\src\cvars\cvars_1..5.cpp);
// the help text names the UFC addresses.
#include <cstdint>
#include <string>

#include <rex/cvar.h>

//@ src/tn/d3d_noring.h
REXCVAR_DEFINE_INT32(wwe2k14_d3d_noring, 0, "wwe2k14",
                     "Session 87 (D3D layer stage 2, experimental): 0 = off; 1 = segments through a host queue instead of the "
                     "ring; 2 = also the fences, flip handshake, scene timing and the present as typed items; 3 = also the F1-F3 "
                     "record tokens (needs the half2 attribution decision). Needs an SDK build with gpu_d3d_noring_abi");

REXCVAR_DEFINE_INT32(wwe2k14_d3d_noring_from_frame, 0, "wwe2k14",
                     "Session 87 (D3D layer stage 2): the first guest frame the no-ring mode may start at (the hand-over from the "
                     "ring happens at a frame boundary: the open segment is kicked and the GPU idled first)");

REXCVAR_DEFINE_INT32(wwe2k14_d3d_noring_verify, 0, "wwe2k14",
                     "Session 87 (D3D layer stage 2, diagnostic): for the first N flip handshakes run the ORIGINAL 0x8237B930 and "
                     "compare the argument word our transcription computes with the one it passes to the interrupt emitter (logged)");

REXCVAR_DEFINE_INT32(wwe2k14_d3d_noring_defer, 1, "wwe2k14",
                     "Session 87 (D3D layer stage 2): 1 = the queue releases entries at the moment the library kicks a segment (the ring's own visibility to the command thread; keeps the replay's time-driven content equal to the ring path), 0 = at once");

REXCVAR_DEFINE_BOOL(wwe2k14_d3d_drop_coher, false, "wwe2k14",
                    "Session 92 (M5b): at noring level 3 the kick's coherency handshake 0x8236FAD8 (COHER_STATUS_HOST / SIZE / BASE + WAIT_REG_MEM on 0xA31, "
                    "a segment piece every frame, no guest code reads 0xA31) is not emitted; counted in the block's coher_dropped. Default off = unchanged");

REXCVAR_DEFINE_INT32(wwe2k14_d3d_noring_scissor, 1, "wwe2k14",
                     "Session 87 (D3D layer stage 2): 1 = the library's window scissor setter 0x82375058 (~160 calls a frame) is a typed register item, 0 = the original writer (its packets travel in the segment pieces)");

REXCVAR_DEFINE_BOOL(ufc3_piece_snapshot, true, "UFC3",
                    "No-ring levels: each published segment piece is copied at publish time into a ring of our own (the consumer reads the "
                    "copy, never library ring space written again since). Fixes the fighter-select waistband swap. Live");

//@ (assigned to group "ring"; not used by its files) 2K14 src/native_fn.h, src/nf/reg_save.h
REXCVAR_DEFINE_BOOL(wwe2k14_nf_lean, false, "wwe2k14",
                    "Session 95: every native function with a lean version runs it (a function whose own cvar is off); "
                    "settable live");

REXCVAR_DEFINE_BOOL(wwe2k14_nf_reg_save, false, "wwe2k14",
                    "Session 95: native register save / restore helpers (__savegprlr, __restgprlr, __savefpr, __restfpr)");
