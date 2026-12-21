// ufc3: the hook and cvar of nf/memcpy_fwd.h (the game's forward memcpy sub_82EFCAC0 through the native function factory).
// Default "on" since 2026-12-21 (run ufc3_001, APK 510547): verify 272,081 calls, 0 mismatching (one guard-band byte 29 bytes before a
// 61 KB copy changed by another thread, not by either version); in-fight profile: __imp__sub_82EFCAC0 0.43% of samples (off) -> gone (on).
#include "memcpy_fwd.h"

REXCVAR_DEFINE_STRING(ufc3_nf_memcpy_fwd, "on", "UFC3",
                      "Native memcpy (sub_82EFCAC0): off | verify | on | lean | verifylean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82EFCAC0, ufc3::nf_memcpy_fwd::Spec)
