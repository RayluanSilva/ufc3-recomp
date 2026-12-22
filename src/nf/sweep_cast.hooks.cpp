// ufc3: the hook and cvar of nf/sweep_cast.h (through the native function factory, native_fn.h).
#include "sweep_cast.h"

REXCVAR_DEFINE_STRING(ufc3_nf_sweep_cast, "lean", "UFC3",
                      "Native sweep-and-prune ray cast (sub_830B8C38): off | lean, no in-game verify (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_830B8C38, ufc3::nf_sweep_cast::Spec)
