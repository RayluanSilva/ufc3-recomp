// UFC 3 port, group "tex": the definitions of the cvars src/tn/d3d_textures.h and src/tn/d3d_owned.h declare (2K14 defaults and help,
// wwe2k14-recomp src/cvars/cvars_0.cpp / cvars_1.cpp). Not here: wwe2k14_d3d_record_lean (draw group), the d3d_layer / noring / copy cvars.
#include <cstdint>

#include <rex/cvar.h>

REXCVAR_DEFINE_INT32(wwe2k14_d3d_textures, 0, "wwe2k14",
                     "Session 87 (D3D layer stage 4, textures): 0 = off; 1 = registry + trace logging only; 2 = the cut: texture "
                     "objects registered from the create / destroy hooks, a slot's object id carried to the SDK, whose texture "
                     "cache binds by the object's identity (needs the layer, no-ring level 3 and gpu_d3d_tex_abi)")
    .range(0, 2);
REXCVAR_DEFINE_INT32(wwe2k14_d3d_textures_log_max, 6000, "wwe2k14",
                     "Session 87 (D3D layer stage 4, textures): at most N create / destroy / flush lines in the trace mode (the rest "
                     "are counted in the census)");

REXCVAR_DEFINE_BOOL(ufc3_d3d_owned, false, "UFC3",
                    "Experimental TRUE NATIVE (port of wwe2k14_d3d_owned): the whole D3D-layer stack in one switch - the game's Direct3D "
                    "calls go to our own renderer (no command ring, no register file, our own shaders, textures by game object, the "
                    "owned-frame chains). Sets each of its switches only if left at its default (src/tn/d3d_owned.h). Default off");
