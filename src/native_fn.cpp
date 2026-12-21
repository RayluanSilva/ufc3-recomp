// ufc3: the cvars of native_fn.h (the native function factory, ported from wwe2k14-recomp) and a compile check of its templates.
// No function is hooked yet: each native version comes with its own spec (src/nf/<name>.h + <name>.hooks.cpp, as in wwe2k14-recomp),
// starts in mode "verify" on the phone, and is turned "on" only after a full run with 0 mismatching calls.
#include "native_fn.h"

REXCVAR_DEFINE_STRING(ufc3_nf_all, "", "UFC3",
                      "Native functions: off | verify | on | lean | verifylean for every function (empty = each its own cvar). Live");
REXCVAR_DEFINE_BOOL(ufc3_nf_verify_strict, false, "UFC3",
                    "Native functions, verify: also compare the volatile registers, CR, CTR, XER and the 512 stack bytes below r1");
REXCVAR_DEFINE_INT32(ufc3_nf_log_s, 10, "UFC3", "Native functions: seconds between the [ufc3][nf] count lines (0 = none)");
REXCVAR_DEFINE_BOOL(ufc3_nf_lean, false, "UFC3", "Native functions: lean mode for every function that has one (when ufc3_nf_all is empty)");
REXCVAR_DEFINE_BOOL(ufc3_nf_poison, false, "UFC3",
                    "Native functions, lean: garbage over the registers and stack bytes Lean does not promise (proves no reader)");

namespace ufc3::native_fn {
namespace {
// Never hooked, never called: only makes the compiler build every path of Dispatch (off, on, lean, verify) once.
struct CompileCheck {
  static constexpr const char* kName = "compile_check";
  static constexpr uint32_t kGuest = 0;
  static constexpr uint32_t kRegs = kR3;
  static Mode GetMode() { return Mode::kOff; }
  static void Writes(const PPCContext& ctx, uint8_t*, Ranges& out) { out.Add(ctx.r3.u32, 4); }
  static void Native(PPCContext& ctx, uint8_t*) { ctx.r3.u64 = 0; }
  static void Lean(PPCContext& ctx, uint8_t*) { ctx.r3.u64 = 0; }
};
}  // namespace
template void Dispatch<CompileCheck>(PPCContext&, uint8_t*, void (*)(PPCContext&, uint8_t*));
}  // namespace ufc3::native_fn
