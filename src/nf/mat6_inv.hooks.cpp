// ufc3: the hook and cvar of nf/mat6_inv.h (through the native function factory, native_fn.h).
// Default "lean": fight run 2026-12-21 (ufc3_005) 530k verified calls, 0 mismatching; offline 80k cases bit-identical but NaN payloads.
#include "mat6_inv.h"

REXCVAR_DEFINE_STRING(ufc3_nf_mat6_inv, "lean", "UFC3",
                      "Native 6x6 matrix inverse (sub_8312E900): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_8312E900, ufc3::nf_mat6_inv::Spec)
