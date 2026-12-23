#include <algorithm>
#include <chrono>
// ufc3 - TRUE NATIVE glue: the VdSwap override (as wwe2k14 src/kernel_vdswap.cpp, only the D3D-layer part).
// VdSwap_entry forms the swap's words; with the no-ring levels on, AfterVdSwap() queues them for the consumer
// (a no-op while wwe2k14_d3d_noring is 0, the default).
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/input/input.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>
#include <rex/system/xtypes.h>

#include "background_pause.h"
#include "d3d_noring.h"
#include "d3d_textures.h"   // defines wwe2k14::d3d_tex::OnDraw (declared only in d3d_layer.h)
#include "owner_timing.h"   // defines the owner_timing answers d3d_noring.h declares

// wwe2k14 had a game patch behind this name (no MSAA, so the scene is one tile). UFC has no such patch: here it is only
// the no-ring gate of d3d_noring.h TickTransition. Default on: d3d_noring's Recording() still keeps the tiling modes
// (BeginTiling's recording, the extents wrapper) on the ring, so a tiled scene falls back instead of breaking.
REXCVAR_DEFINE_BOOL(wwe2k14_force_no_msaa, true, "UFC3",
                    "UFC: lets the no-ring levels (wwe2k14_d3d_noring) turn on; tiled passes still use the ring");

REXCVAR_DEFINE_INT32(ufc3_hitch_ms, 50, "UFC3", "Log game frames slower than this many ms ([ufc3][hitch]; 0 = off). Live");

namespace rex::kernel::xboxkrnl {
void VdSwap_entry(mapped_void buffer_ptr, mapped_void fetch_ptr, mapped_void unk2, mapped_void unk3,
                  mapped_void unk4, mapped_u32 frontbuffer_ptr, mapped_u32 texture_format_ptr,
                  mapped_u32 color_space_ptr, mapped_u32 width, mapped_u32 height);
}  // namespace rex::kernel::xboxkrnl

namespace rex::kernel::xam {
u32 XamInputGetState_entry(u32 user_index, u32 flags, ppc_ptr_t<rex::input::X_INPUT_STATE> input_state);
}

namespace ufc3 {
void VdSwapOverride(mapped_void buffer_ptr, mapped_void fetch_ptr, mapped_void unk2, mapped_void unk3, mapped_void unk4,
                    mapped_u32 frontbuffer_ptr, mapped_u32 texture_format_ptr, mapped_u32 color_space_ptr,
                    mapped_u32 width, mapped_u32 height) {
  background_pause::Wait();
  {  // ufc3 (2026-12-08): game-frame hitches - a swap later than ufc3_hitch_ms after the previous one is logged, with a
     // count every 600 swaps (stutter hunting at 30 fps: 33 ms is the normal step).
    using clock = std::chrono::steady_clock;
    static clock::time_point last{};
    static uint64_t swaps = 0, hitches = 0;
    static double worst = 0;
    const auto now = clock::now();
    const int32_t limit = REXCVAR_GET(ufc3_hitch_ms);
    if (limit > 0 && last.time_since_epoch().count()) {
      const double ms = std::chrono::duration<double, std::milli>(now - last).count();
      if (ms > limit) {
        ++hitches;
        worst = std::max(worst, ms);
        REXLOG_WARN("[ufc3][hitch] game frame took {:.1f} ms", ms);
      }
      if (++swaps % 600 == 0) {
        REXLOG_WARN("[ufc3][hitch] last 600 game frames: {} over {} ms, worst {:.1f} ms", hitches, limit, worst);
        hitches = 0;
        worst = 0;
      }
    }
    last = now;
  }
  rex::kernel::xboxkrnl::VdSwap_entry(buffer_ptr, fetch_ptr, unk2, unk3, unk4, frontbuffer_ptr, texture_format_ptr,
                                      color_space_ptr, width, height);
  wwe2k14::d3d_noring::AfterVdSwap(REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(0), buffer_ptr.guest_address());
}

// Back from the background in a fight: START is down for player 1 until the game's pause menu is open (background_pause.h).
u32 XamInputGetStateOverride(u32 user_index, u32 flags, ppc_ptr_t<rex::input::X_INPUT_STATE> input_state) {
  const u32 result = rex::kernel::xam::XamInputGetState_entry(user_index, flags, input_state);
  const uint32_t user = uint32_t(user_index) & 0xFF;
  if (uint32_t(result) == 0 && input_state && (user == 0 || user == 0xFF) && background_pause::PressStart()) {
    input_state->gamepad.buttons = uint16_t(uint16_t(input_state->gamepad.buttons) | rex::input::X_INPUT_GAMEPAD_START);
    input_state->packet_number = uint32_t(input_state->packet_number) + 0x40000000u;  // (a changed state has another number)
  }
  return result;
}
}  // namespace ufc3

REX_HOOK(__imp__VdSwap, ufc3::VdSwapOverride)
REX_HOOK(__imp__XamInputGetState, ufc3::XamInputGetStateOverride)
