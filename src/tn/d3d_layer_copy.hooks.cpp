// ufc3 port (copy group), from wwe2k14-recomp src/d3d_layer_copy.hooks.cpp: the strong definitions of d3d_layer_copy.h's hooks.
// UFC addresses: Clear wrapper 0x82CB52B8 -> 0x8238E7B8, Resolve wrapper 0x82CAFB88 -> 0x8238D4F0, GPR split 0x82CB0F58 -> 0x82371D40,
// BeginTiling / EndTiling 0x82CB78E0 / 0x82CB7C50 -> 0x82380408 / 0x82380A70 (likely), plus UFC's 0x82380778 / 0x82380F28
// (begin / end-like, unsettled: all four counted pass-through, map_C's advice). Every hook runs the original when its cvar is off.
#include "d3d_layer_copy.h"
#include "d3d_noring.h"    // hook_units: defines wwe2k14::d3d_noring::TakeRecord (declared only in d3d_layer.h; WriteRing calls it)
#include "d3d_textures.h"  // hook_units: defines wwe2k14::d3d_tex::OnDraw (declared only in d3d_layer.h)

// SKIP-ORIGINAL: owner mode answers a clear with its device bookkeeping only (owner_null_copy::Clear; never active in UFC), and
// d3d_copy::Clear takes the ones it handles; the original runs for the rest
REX_HOOK_RAW(sub_8238E7B8) {  // UFC: 2K14 0x82CB52B8 -> 0x8238E7B8
  if (wwe2k14::owner_null_copy::Clear(ctx, base)) return;
  if (!wwe2k14::d3d_copy::Clear(ctx, base)) __imp__sub_8238E7B8(ctx, base);
}
// SKIP-ORIGINAL: likewise for a resolve
REX_HOOK_RAW(sub_8238D4F0) {  // UFC: 2K14 0x82CAFB88 -> 0x8238D4F0
  if (wwe2k14::owner_null_copy::Resolve(ctx, base)) return;
  if (!wwe2k14::d3d_copy::Resolve(ctx, base)) __imp__sub_8238D4F0(ctx, base);
}
// SKIP-ORIGINAL: d3d_copy::GprSplit replaces the GPR split when it handles the call (its dirty-bit tail runs on the real ring); the
// original runs when it declines
REX_HOOK_RAW(sub_82371D40) {  // UFC: 2K14 0x82CB0F58 -> 0x82371D40
  if (!wwe2k14::d3d_copy::GprSplit(ctx, base)) __imp__sub_82371D40(ctx, base);
}
// BeginTiling / EndTiling (and UFC's second begin / end-like pair): counted pass-through.
REX_HOOK_RAW(sub_82380408) {  // UFC: 2K14 0x82CB78E0 -> 0x82380408 (BeginTiling, likely)
  if (REXCVAR_GET(wwe2k14_d3d_layer)) wwe2k14::d3d_copy::Fallback(wwe2k14::d3d_copy::kTilingCall, "BeginTiling 0x82380408");
  __imp__sub_82380408(ctx, base);
}
REX_HOOK_RAW(sub_82380A70) {  // UFC: 2K14 0x82CB7C50 -> 0x82380A70 (EndTiling, likely)
  if (REXCVAR_GET(wwe2k14_d3d_layer)) wwe2k14::d3d_copy::Fallback(wwe2k14::d3d_copy::kTilingCall, "EndTiling 0x82380A70");
  __imp__sub_82380A70(ctx, base);
}
REX_HOOK_RAW(sub_82380778) {  // UFC only (begin-like: clears twice, 11068 |= 8; caller 0x8273ACD8)
  if (REXCVAR_GET(wwe2k14_d3d_layer)) wwe2k14::d3d_copy::Fallback(wwe2k14::d3d_copy::kTilingCall, "begin-like 0x82380778");
  __imp__sub_82380778(ctx, base);
}
REX_HOOK_RAW(sub_82380F28) {  // UFC only (its end-like pair; caller 0x8273AD20)
  if (REXCVAR_GET(wwe2k14_d3d_layer)) wwe2k14::d3d_copy::Fallback(wwe2k14::d3d_copy::kTilingCall, "end-like 0x82380F28");
  __imp__sub_82380F28(ctx, base);
}
