// ufc3: the hook and cvar of nf/ak_limiter.h (through the native function factory, native_fn.h).
// Default "lean" after the 2026-12-21 fight run in verifylean (APK 510784): 0 mismatching bytes in the declared outputs.
#include "ak_limiter.h"

REXCVAR_DEFINE_STRING(ufc3_nf_ak_limiter, "lean", "UFC3",
                      "Native Wwise 5.1 peak limiter (sub_82FA6AE0): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82FA6AE0, ufc3::nf_ak_limiter::Spec)
