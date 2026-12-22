// ufc3: the hook and cvar of nf/aabb_batch.h (through the native function factory, native_fn.h).
#include "aabb_batch.h"

REXCVAR_DEFINE_STRING(ufc3_nf_aabb_batch, "lean", "UFC3",
                      "Native batch update of the entities' quantized bounding boxes (sub_825C5C70): off | verifylean | lean "
                      "(ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_825C5C70, ufc3::nf_aabb_batch::Spec)
