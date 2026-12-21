// ufc3: the hook and cvar of nf/anim_sample.h (through the native function factory, native_fn.h).
// Default "lean" after the 2026-12-21 fight run in verifylean: 0 mismatching bytes in the outputs (only a byte 57 before them, another thread's counter).
#include "anim_sample.h"

REXCVAR_DEFINE_STRING(ufc3_nf_anim_sample, "lean", "UFC3",
                      "Native animation sampler (sub_82236550): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82236550, ufc3::nf_anim_sample::Spec)
