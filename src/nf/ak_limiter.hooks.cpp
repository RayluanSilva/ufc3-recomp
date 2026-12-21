// ufc3: the hook and cvar of nf/ak_limiter.h (through the native function factory, native_fn.h).
// Default "verifylean" until a full run shows 0 mismatching calls; then "lean".
#include "ak_limiter.h"

REXCVAR_DEFINE_STRING(ufc3_nf_ak_limiter, "verifylean", "UFC3",
                      "Native Wwise 5.1 peak limiter (sub_82FA6AE0): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82FA6AE0, ufc3::nf_ak_limiter::Spec)
