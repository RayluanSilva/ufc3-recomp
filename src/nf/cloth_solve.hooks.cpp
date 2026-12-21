// ufc3: the hooks and cvars of nf/cloth_solve.h (through the native function factory, native_fn.h).
// Default "lean": fight run 2026-12-21 (ufc3_005) links 42k + contacts 21k verified calls, 0 in-range mismatches (5 reports: one byte outside, changed by another thread); offline 50k each.
#include "cloth_solve.h"

REXCVAR_DEFINE_STRING(ufc3_nf_cloth_links, "lean", "UFC3",
                      "Native cloth distance constraints (sub_82660C18): off | verifylean | lean (ufc3_nf_all overrides). Live");
REXCVAR_DEFINE_STRING(ufc3_nf_cloth_contacts, "lean", "UFC3",
                      "Native cloth plane contacts (sub_826934C0): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82660C18, ufc3::nf_cloth_solve::LinksSpec)
UFC3_NATIVE_FN(sub_826934C0, ufc3::nf_cloth_solve::ContactsSpec)
