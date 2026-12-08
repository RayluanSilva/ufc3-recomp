// UFC 3 port (src/tn, group "ring"): the part of wwe2k14-recomp\src\owner_timing.h that d3d_noring needs.
// In 2K14, owner mode (wwe2k14_rdr_owner + wwe2k14_owner_timing: the WWE renderer draws, the SDK's command processor draws nothing)
// answers the fence, interrupt, flip and ring submit on its own guest thread, and the four d3d_noring hooks ask it first. UFC has no
// owner renderer, and map_B says UFC has no scene-timing callbacks (2K14 0x82C16978 / 0x82C16980, readers 0x824D7988 / 0x827F09E0,
// scale float 0x8392E974: none), so owner_timing's scene_timing_fixed piece has nothing to act on. The four answers are therefore
// "not taken": every hook goes on to its own (no-ring or original) path, as 2K14 does with owner mode off.
#pragma once

#include <cstdint>

#include <rex/ppc/context.h>

namespace wwe2k14::owner_timing {

inline bool Active() { return false; }

// 0x8236FC98 (2K14 0x82CB63D0): the segment-end fence pair.
inline bool Fence(PPCContext&, uint8_t*) { return false; }
// 0x82370068 (2K14 0x82CB6510): the interrupt emitter.
inline bool Interrupt(PPCContext&, uint8_t*) { return false; }
// 0x8237B930 (2K14 0x82CB3300): the present's flip handshake.
inline bool Flip(PPCContext&, uint8_t*) { return false; }
// 0x8236F808 (2K14 0x82CB5EF0): the ring submit.
inline bool Submit(PPCContext&, uint8_t*) { return false; }

}  // namespace wwe2k14::owner_timing
