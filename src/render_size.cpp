// ufc3: render below 720p (--ufc3_render_height=540 etc.), the picture scaled up to the screen.
//
// 0x8273AAA8 fills the game's video settings from XGetVideoMode: +0 / +4 the back buffer (always 1280 x 720, or
// 1024 x 768 in the VGA mode), +8 / +12 the display size. 0x8273B6C0 copies +0 / +4 to the device object +164 / +168
// and into D3DPRESENT_PARAMETERS, then calls Direct3D_CreateDevice (0x82374F80); the game's render targets follow it.
// The size block of 0x82748AE8 (timing block +44..+52) is written but nobody reads it.
//
// The hook lets the game fill the struct, then replaces the back buffer size: height as asked, width 16:9 rounded to 16.
//
// The other half: once the device is created, its size reference (+164 / +168) goes back to 1280x720 (hook on
// 0x8273B6C0 below), so the UI, 2D, video and layout code that was written only for 720p keeps working. The readers
// that size GPU things (render targets, viewports, resolves, the movie rect, fighter-select thumbnails, 3D camera
// viewports) are redirected to the real back buffer size (+16 / +20) in the generated code by
// tools/patch_render_size.py, driven by tools/render_size_redirects.json; the build script runs it before compiling.
// The hook on 0x8273F7B8 (2D screen size 1280x720) is kept as a safety net for the 2D system.

#include <atomic>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

REXCVAR_DEFINE_INT32(ufc3_render_height, 0, "UFC3",
                     "Game render height below 720 (e.g. 540, 480, 360); 0 = the game's 720p");

REX_EXTERN(__imp__sub_8273AAA8);
REX_EXTERN(__imp__sub_8273F7B8);
REX_EXTERN(__imp__sub_8273B6C0);
REX_EXTERN(__imp__sub_82371518);

namespace {
uint32_t Load32(uint8_t* base, uint32_t a) { return __builtin_bswap32(*reinterpret_cast<uint32_t*>(base + a)); }
void Store32(uint8_t* base, uint32_t a, uint32_t v) { *reinterpret_cast<uint32_t*>(base + a) = __builtin_bswap32(v); }
float LoadF(uint8_t* base, uint32_t a) { const uint32_t u = Load32(base, a); float f; std::memcpy(&f, &u, 4); return f; }
void StoreF(uint8_t* base, uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); Store32(base, a, u); }
constexpr uint32_t kRenderDevice = 0x833B98B8;  // global pointer to the game's render device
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

// 0x8273F7B8(r3 = 2D system, f1 / f2, f3 = width, f4 = height): stores them at +132..+144. See the top of the file.
REX_HOOK_RAW(sub_8273F7B8) {
  if (ctx.f3.f64 > 0 && ctx.f4.f64 > 0 && (ctx.f3.f64 < 1280 || ctx.f4.f64 < 720)) {
    REXLOG_INFO("[ufc3][res] 2D screen {}x{} -> 1280x720", ctx.f3.f64, ctx.f4.f64);
    ctx.f3.f64 = 1280.0;
    ctx.f4.f64 = 720.0;
  }
  __imp__sub_8273F7B8(ctx, base);
}

// 0x8273B6C0(r3 = render device): creates the D3D device with the small back buffer (+16 / +20, the present
// parameters, and +164 / +168). Once it is done, +164 / +168 go back to 1280x720: the game's own size reference,
// read by its UI, 2D, video and screen code, which were made only for 720p. The readers that size GPU things
// (render targets, viewports, resolves) read +16 / +20 instead (tools/patch_render_size.py, run on the generated
// code before the build), so they keep the real small size.
REX_HOOK_RAW(sub_8273B6C0) {
  const uint32_t dev = ctx.r3.u32;
  __imp__sub_8273B6C0(ctx, base);
  if (!dev) return;
  const uint32_t w = Load32(base, dev + 164), h = Load32(base, dev + 168);
  if (w == 0 || h == 0 || (w >= 1280 && h >= 720)) return;
  Store32(base, dev + 164, 1280);
  Store32(base, dev + 168, 720);
  REXLOG_INFO("[ufc3][res] device size reference {}x{} -> 1280x720 (back buffer stays {}x{})", w, h,
              Load32(base, dev + 16), Load32(base, dev + 20));
}


// 0x82371518(r3 = D3D device, r4 = first register, r5 = source, r6 = vec4 count): SetPixelShaderConstantF (the
// device's PS constant shadow is at (register + 376) * 16; VS constants, 0x82371440, at (register + 120) * 16).
// 0x827628E8 builds one per-frame screen block from the device size reference (1280x720): c24 = {w/2, -h/2, w/2,
// h/2}, c25 = {1/w, 1/h}. The 2D system's vertex shaders need it in layout units (VS bank, left alone). The only pixel
// shader that reads it is the fighters' silhouette edge blend (skinned meshes, sampling the resolved scene at
// pixel position * c25): with 1/1280 against 848 real pixels it fetched the scene 1.5x enlarged from the top-left,
// a ghost outline of the fighters. Here the PS copy of that block gets the real back buffer size.
REX_HOOK_RAW(sub_82371518) {
  const uint32_t dev = ctx.r3.u32, reg = ctx.r4.u32, count = ctx.r6.u32;
  __imp__sub_82371518(ctx, base);
  if (reg > 25 || reg + count <= 24) return;
  const uint32_t game_dev = Load32(base, kRenderDevice);
  if (!game_dev) return;
  const uint32_t w = Load32(base, game_dev + 16), h = Load32(base, game_dev + 20);
  if (w == 0 || h == 0 || (w >= 1280 && h >= 720)) return;
  if (reg <= 24) {  // c24 = {w/2, -h/2, w/2, h/2}
    const uint32_t c = dev + (24 + 376) * 16;
    if (LoadF(base, c) == 640.0f && LoadF(base, c + 4) == -360.0f && LoadF(base, c + 8) == 640.0f &&
        LoadF(base, c + 12) == 360.0f) {
      StoreF(base, c, w * 0.5f);
      StoreF(base, c + 4, h * -0.5f);
      StoreF(base, c + 8, w * 0.5f);
      StoreF(base, c + 12, h * 0.5f);
    }
  }
  if (reg + count > 25) {  // c25 = {1/w, 1/h, ...}
    const uint32_t c = dev + (25 + 376) * 16;
    if (LoadF(base, c) == 1.0f / 1280.0f && LoadF(base, c + 4) == 1.0f / 720.0f) {
      StoreF(base, c, 1.0f / static_cast<float>(w));
      StoreF(base, c + 4, 1.0f / static_cast<float>(h));
    }
  }
}
