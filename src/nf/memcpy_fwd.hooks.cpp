// ufc3: the hook and cvar of nf/memcpy_fwd.h (the game's forward memcpy sub_82EFCAC0 through the native function factory).
#include "memcpy_fwd.h"

REXCVAR_DEFINE_STRING(ufc3_nf_memcpy_fwd, "verify", "UFC3",
                      "Native memcpy (sub_82EFCAC0): off | verify | on | lean | verifylean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82EFCAC0, ufc3::nf_memcpy_fwd::Spec)
