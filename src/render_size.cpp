// ufc3: render below 720p (--ufc3_render_height=540 etc.), the picture scaled up to the screen.
//
// 0x8273AAA8 fills the game's video settings from XGetVideoMode: +0 / +4 the back buffer (always 1280 x 720, or
// 1024 x 768 in the VGA mode), +8 / +12 the display size. 0x8273B6C0 copies +0 / +4 to the device object +164 / +168
// and into D3DPRESENT_PARAMETERS, then calls Direct3D_CreateDevice (0x82374F80); the game's render targets follow it.
// The size block of 0x82748AE8 (timing block +44..+52) is written but nobody reads it.
//
// The hook lets the game fill the struct, then replaces the back buffer size: height as asked, width 16:9 rounded to 16.

#include <atomic>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

REXCVAR_DEFINE_INT32(ufc3_render_height, 0, "UFC3",
                     "Game render height below 720 (e.g. 540, 480, 360); 0 = the game's 720p");

REX_EXTERN(__imp__sub_8273AAA8);

namespace {
uint32_t Load32(uint8_t* base, uint32_t a) { return __builtin_bswap32(*reinterpret_cast<uint32_t*>(base + a)); }
void Store32(uint8_t* base, uint32_t a, uint32_t v) { *reinterpret_cast<uint32_t*>(base + a) = __builtin_bswap32(v); }
}  // namespace

REX_HOOK_RAW(sub_8273AAA8) {
  const uint32_t out = ctx.r3.u32;
  __imp__sub_8273AAA8(ctx, base);
  const int32_t h = REXCVAR_GET(ufc3_render_height);
  if (h < 144 || h >= 720) return;
  const uint32_t old_w = Load32(base, out), old_h = Load32(base, out + 4);
  if (old_w != 1280 || old_h != 720) return;  // VGA mode: leave it
  const uint32_t nh = static_cast<uint32_t>(h);
  const uint32_t nw = ((nh * 16 / 9) + 8) / 16 * 16;
  Store32(base, out, nw);
  Store32(base, out + 4, nh);
  REXLOG_INFO("[ufc3][res] back buffer {}x{} -> {}x{}", old_w, old_h, nw, nh);
}
