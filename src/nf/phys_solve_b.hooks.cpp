// ufc3: the hook and cvar of nf/phys_solve_b.h (through the native function factory, native_fn.h).
#include "phys_solve_b.h"

REXCVAR_DEFINE_STRING(ufc3_nf_phys_solve_b, "verifylean", "UFC3",
                      "Native physics constraint builder (sub_830CD1A8): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_830CD1A8, ufc3::nf_phys_solve_b::Spec)
