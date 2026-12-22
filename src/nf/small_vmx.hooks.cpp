// ufc3: the hooks and cvars of nf/small_vmx.h (through the native function factory, native_fn.h).
#include "small_vmx.h"

REXCVAR_DEFINE_STRING(ufc3_nf_xform_points, "lean", "UFC3",
                      "Native point transform by a matrix (sub_8273FC90): off | verifylean | lean (ufc3_nf_all overrides). Live");
REXCVAR_DEFINE_STRING(ufc3_nf_shader_consts, "lean", "UFC3",
                      "Native vertex shader constant upload (sub_82371440): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_8273FC90, ufc3::nf_small_vmx::XformSpec)
UFC3_NATIVE_FN(sub_82371440, ufc3::nf_small_vmx::ConstsSpec)
