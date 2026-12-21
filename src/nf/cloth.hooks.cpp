// ufc3: the hooks and cvars of nf/cloth.h (through the native function factory, native_fn.h).
// Default "lean" after the 2026-12-21 fight run in verifylean (APK 510784): 0 mismatching bytes in the declared outputs.
#include "cloth.h"

REXCVAR_DEFINE_STRING(ufc3_nf_cloth_surface, "lean", "UFC3",
                      "Native cloth body-surface probe (sub_8265CC30): off | verifylean | lean (ufc3_nf_all overrides). Live");
REXCVAR_DEFINE_STRING(ufc3_nf_cloth_texel, "lean", "UFC3",
                      "Native cloth cube-map texel lookup (sub_8265C980): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_8265CC30, ufc3::nf_cloth::SurfaceSpec)
UFC3_NATIVE_FN(sub_8265C980, ufc3::nf_cloth::TexelSpec)
