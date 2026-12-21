// ufc3: the hook and cvar of nf/mat4_mul.h (through the native function factory, native_fn.h).
// Default "off" after the 2026-12-21 fight run: 785 calls gave a NaN of the other sign (FFC00000 vs 7FC00000) for a tiny gain.
#include "mat4_mul.h"

REXCVAR_DEFINE_STRING(ufc3_nf_mat4_mul, "off", "UFC3",
                      "Native 4x4 matrix product (sub_82221EA8): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82221EA8, ufc3::nf_mat4_mul::Spec)
