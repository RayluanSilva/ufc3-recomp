// ufc3: the hook and cvar of nf/draw_item_build.h (through the native function factory, native_fn.h).
#include "draw_item_build.h"

REXCVAR_DEFINE_STRING(ufc3_nf_draw_item_build, "lean", "UFC3",
                      "Native draw packet builder (sub_8276E778): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_8276E778, ufc3::nf_draw_item_build::Spec)
