// ufc3: the hooks and cvars of nf/cloth_mesh.h (through the native function factory, native_fn.h).
#include "cloth_mesh.h"

REXCVAR_DEFINE_STRING(ufc3_nf_cloth_mesh, "lean", "UFC3",
                      "Native cloth two-bone vertex transform (sub_82663618): off | verifylean | lean (ufc3_nf_all overrides). Live");
REXCVAR_DEFINE_STRING(ufc3_nf_cloth_surface4, "lean", "UFC3",
                      "Native four cloth surface probes + distances (sub_8265D388): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82663618, ufc3::nf_cloth_mesh::MeshSpec)
UFC3_NATIVE_FN(sub_8265D388, ufc3::nf_cloth_mesh::Surface4Spec)
