// ufc3: the hook and cvar of nf/phys_solve_a.h (through the native function factory, native_fn.h).
#include "phys_solve_a.h"

REXCVAR_DEFINE_STRING(ufc3_nf_phys_solve_a, "lean", "UFC3",
                      "Native constraint solver of the fighters' physics (sub_830C33D0): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_830C33D0, ufc3::nf_phys_solve_a::Spec)
