// ufc3: the hooks and cvars of nf/spring_grid.h (through the native function factory, native_fn.h).
// Default "lean": fight run 2026-12-21 (ufc3_005) link 5.1M + setup 75k verified calls, 0 mismatching; offline 50k cases each, 0 differences.
#include "spring_grid.h"

REXCVAR_DEFINE_STRING(ufc3_nf_spring_link, "lean", "UFC3",
                      "Native spring-grid link force (sub_82DD72A0): off | verifylean | lean (ufc3_nf_all overrides). Live");
REXCVAR_DEFINE_STRING(ufc3_nf_spring_setup, "lean", "UFC3",
                      "Native spring-grid setup (sub_82DD8228): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82DD72A0, ufc3::nf_spring_grid::LinkSpec)
UFC3_NATIVE_FN(sub_82DD8228, ufc3::nf_spring_grid::SetupSpec)
