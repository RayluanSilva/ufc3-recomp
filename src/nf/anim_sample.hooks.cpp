// ufc3: the hook and cvar of nf/anim_sample.h (through the native function factory, native_fn.h).
// Default "verifylean" until a full run shows 0 mismatching calls; then "lean".
#include "anim_sample.h"

REXCVAR_DEFINE_STRING(ufc3_nf_anim_sample, "verifylean", "UFC3",
                      "Native animation sampler (sub_82236550): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82236550, ufc3::nf_anim_sample::Spec)
