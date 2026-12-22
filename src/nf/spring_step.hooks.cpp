// ufc3: the hooks and cvars of nf/spring_step.h (through the native function factory, native_fn.h).
#include "spring_step.h"

REXCVAR_DEFINE_STRING(ufc3_nf_spring_step, "lean", "UFC3",
                      "Native spring-grid object step (sub_82DD6BA0): off | verifylean | lean (ufc3_nf_all overrides). Live");
REXCVAR_DEFINE_STRING(ufc3_nf_box_test, "lean", "UFC3",
                      "Native box overlap test (sub_82CFCE78): off | verifylean | lean (ufc3_nf_all overrides). Live");

REXCVAR_DEFINE_BOOL(ufc3_spring_watch, false, "UFC3",
                    "Diagnostic: log the spring-grid nodes that fly away (the exploding corner flag), nf/spring_watch.h. Live");

UFC3_NATIVE_FN(sub_82DD6BA0, ufc3::nf_spring_step::StepSpec)
UFC3_NATIVE_FN(sub_82CFCE78, ufc3::nf_spring_step::BoxSpec)
