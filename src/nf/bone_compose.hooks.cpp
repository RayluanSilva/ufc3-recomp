// ufc3: the hook and cvar of nf/bone_compose.h (through the native function factory, native_fn.h).
// Default "lean" after the 2026-12-21 fight run in verifylean (APK 510784): 0 mismatching bytes in the declared outputs.
#include "bone_compose.h"

REXCVAR_DEFINE_STRING(ufc3_nf_bone_compose, "lean", "UFC3",
                      "Native bone composition (sub_82D592C8): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82D592C8, ufc3::nf_bone_compose::Spec)
