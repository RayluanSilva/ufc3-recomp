// ufc3: the hook and cvar of nf/memcpy_vmx.h (through the native function factory, native_fn.h).
// Default "off" after the 2026-12-21 fight run: 0 mismatches but slower than the recompiled original (0.59x).
#include "memcpy_vmx.h"

REXCVAR_DEFINE_STRING(ufc3_nf_memcpy_vmx, "off", "UFC3",
                      "Native vector memcpy (sub_823C81F8, lean only): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_823C81F8, ufc3::nf_memcpy_vmx::Spec)
