// ufc3: the hooks and cvars of nf/cloth_step.h (through the native function factory, native_fn.h).
#include "cloth_step.h"

REXCVAR_DEFINE_STRING(ufc3_nf_cloth_step_a, "lean", "UFC3",
                      "Native cloth particle copy + sphere push (sub_826595F8): off | verifylean | lean (ufc3_nf_all overrides). Live");
REXCVAR_DEFINE_STRING(ufc3_nf_cloth_point, "lean", "UFC3",
                      "Native cloth point constraint (sub_826600B8): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_826595F8, ufc3::nf_cloth_step::StepSpec)
UFC3_NATIVE_FN(sub_826600B8, ufc3::nf_cloth_step::PointSpec)
