// ufc3: the hooks and cvars of nf/render_cmd.h (through the native function factory, native_fn.h).
#include "render_cmd.h"

REXCVAR_DEFINE_STRING(ufc3_nf_cmd_list, "lean", "UFC3",
                      "Native render command list walker (sub_82767DE0): off | lean (ufc3_nf_all overrides; its callees draw, so verify runs the original). Live");
REXCVAR_DEFINE_STRING(ufc3_nf_display_list, "lean", "UFC3",
                      "Native recorded display list walker (sub_8278B588): off | lean (ufc3_nf_all overrides; its callees draw, so verify runs the original). Live");

UFC3_NATIVE_FN(sub_82767DE0, ufc3::nf_render_cmd::CmdListSpec)
UFC3_NATIVE_FN(sub_8278B588, ufc3::nf_render_cmd::DisplayListSpec)
