// ufc3: the hooks and cvars of nf/ak_dsp.h (through the native function factory, native_fn.h).
#include "ak_dsp.h"

REXCVAR_DEFINE_STRING(ufc3_nf_ak_imdct, "lean", "UFC3",
                      "Native Vorbis inverse MDCT (sub_82F9EFB8): off | verifylean | lean (ufc3_nf_all overrides). Live");
REXCVAR_DEFINE_STRING(ufc3_nf_ak_resample, "lean", "UFC3",
                      "Native Wwise mono 16-bit resampler (sub_82F73420): off | verifylean | lean (ufc3_nf_all overrides). Live");

UFC3_NATIVE_FN(sub_82F9EFB8, ufc3::nf_ak_dsp::ImdctSpec)
UFC3_NATIVE_FN(sub_82F73420, ufc3::nf_ak_dsp::ResampleSpec)
