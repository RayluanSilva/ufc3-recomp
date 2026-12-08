// UFC 3 port (src/tn, group "copy"): the definitions of the cvars src/tn/d3d_layer_copy.h and src/tn/owner_null_copy.h declare.
// Defaults and help text are the 2K14 ones (wwe2k14-recomp\src\cvars\cvars_1..4.cpp); the help text names the UFC addresses.
#include <cstdint>

#include <rex/cvar.h>

//@ src/tn/d3d_layer_copy.h
REXCVAR_DEFINE_BOOL(wwe2k14_d3d_copy, true, "wwe2k14",
                    "Session 87 (D3D layer F2): with --wwe2k14_d3d_layer, the library's Clear (UFC 0x8238E7B8: one colour target + "
                    "depth + stencil, no rectangles) and Resolve (UFC 0x8238D4F0) go to the SDK as records and the GPR split "
                    "(UFC 0x82371D40) is dropped (needs an SDK build whose gpu_d3d_copy_abi matches; anything else runs the "
                    "original function, counted)");
REXCVAR_DEFINE_INT32(wwe2k14_d3d_copy_verify, 0, "wwe2k14",
                     "Session 87 (D3D layer F2, diagnostic): for the first N resolves, build the record, run the original "
                     "resolve and compare the device shadows it leaves with the record (logged); no record is sent for them");
REXCVAR_DEFINE_BOOL(wwe2k14_d3d_copy_depthonly, false, "wwe2k14",
                    "Session 87 (D3D layer F2): take depth / stencil-only Clears as records too (drawn by the SDK's clear_stock). Off (the "
                    "default): the original writer, whose packets the owned frame holds as a pass start");
REXCVAR_DEFINE_BOOL(wwe2k14_d3d_copy_mip, false, "wwe2k14",
                    "Session 87 (D3D layer F2): take Resolves with a mip level / slice / cube face as records (the transcription of "
                    "0x82CA78F8 = UFC 0x8236D790 in d3d_resolve_mip.h); off: the original resolve. The verify mode computes them "
                    "either way");

//@ src/tn/owner_null_copy.h
REXCVAR_DEFINE_BOOL(wwe2k14_owner_null_copy, true, "wwe2k14",
                    "Session 100 (strip-360 B3): in owner mode the library's clears and resolves leave only their device bookkeeping (no "
                    "packets for the old command processor); false: the originals run as before. (UFC: no owner mode yet, unused)");
