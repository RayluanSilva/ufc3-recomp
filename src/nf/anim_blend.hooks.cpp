// ufc3: the hook and cvar of nf/anim_blend.h (through the native function factory, native_fn.h).
// Default "verifylean" until a full run shows 0 mismatching calls; then "lean".
#include "anim_blend.h"

REXCVAR_DEFINE_STRING(ufc3_nf_anim_blend, "verifylean", "UFC3",
                      "Native blended animation sampler (sub_822376C8): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_822376C8, ufc3::nf_anim_blend::Spec)
