// ufc3: the hook and cvar of nf/euler_mat4.h (through the native function factory, native_fn.h).
// Default "verifylean" until a full run shows 0 mismatching calls; then "lean".
#include "euler_mat4.h"

REXCVAR_DEFINE_STRING(ufc3_nf_euler_mat4, "verifylean", "UFC3",
                      "Native Euler angles -> matrix (sub_82235F58): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82235F58, ufc3::nf_euler_mat4::Spec)
