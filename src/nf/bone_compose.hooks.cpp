// ufc3: the hook and cvar of nf/bone_compose.h (through the native function factory, native_fn.h).
// Default "verifylean" until a full run shows 0 mismatching calls; then "lean".
#include "bone_compose.h"

REXCVAR_DEFINE_STRING(ufc3_nf_bone_compose, "verifylean", "UFC3",
                      "Native bone composition (sub_82D592C8): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82D592C8, ufc3::nf_bone_compose::Spec)
