// ufc3: the hook and cvar of nf/memcpy_vmx.h (through the native function factory, native_fn.h).
// Default "verifylean" until a full run shows 0 mismatching calls; then "lean".
#include "memcpy_vmx.h"

REXCVAR_DEFINE_STRING(ufc3_nf_memcpy_vmx, "verifylean", "UFC3",
                      "Native vector memcpy (sub_823C81F8, lean only): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_823C81F8, ufc3::nf_memcpy_vmx::Spec)
