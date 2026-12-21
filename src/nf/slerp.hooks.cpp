// ufc3: the hook and cvar of nf/slerp.h (through the native function factory, native_fn.h).
// Default "lean" after the 2026-12-21 fight run in verifylean (APK 510784): 0 mismatching bytes in the declared outputs.
#include "slerp.h"

REXCVAR_DEFINE_STRING(ufc3_nf_slerp, "lean", "UFC3",
                      "Native quaternion slerp (sub_8238EAE8): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_8238EAE8, ufc3::nf_slerp::Spec)
