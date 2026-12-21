// ufc3: the hook and cvar of nf/anim_blend.h (through the native function factory, native_fn.h).
// Default "lean" after the 2026-12-21 fight run in verifylean: 0 mismatching bytes in the outputs (only a byte 57 before them, another thread's counter).
#include "anim_blend.h"

REXCVAR_DEFINE_STRING(ufc3_nf_anim_blend, "lean", "UFC3",
                      "Native blended animation sampler (sub_822376C8): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_822376C8, ufc3::nf_anim_blend::Spec)
