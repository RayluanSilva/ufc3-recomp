// ufc3: the hook and cvar of nf/slerp.h (through the native function factory, native_fn.h).
// Default "verifylean" until a full run shows 0 mismatching calls; then "lean". (Verify cannot compare the result, v1: see slerp.h.)
#include "slerp.h"

REXCVAR_DEFINE_STRING(ufc3_nf_slerp, "verifylean", "UFC3",
                      "Native quaternion slerp (sub_8238EAE8): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_8238EAE8, ufc3::nf_slerp::Spec)
