// ufc3: the hook and cvar of nf/euler_mat4.h (through the native function factory, native_fn.h).
// Default "lean" after the 2026-12-21 fight run in verifylean: 0 mismatching bytes in the outputs (only a byte 57 before them, another thread's counter).
#include "euler_mat4.h"

REXCVAR_DEFINE_STRING(ufc3_nf_euler_mat4, "lean", "UFC3",
                      "Native Euler angles -> matrix (sub_82235F58): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82235F58, ufc3::nf_euler_mat4::Spec)
