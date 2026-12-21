// ufc3 (2026-12-21): a native version of sub_8238EAE8, the vector quaternion slerp (0.81% of the fight's samples on
// CInstanceThread, self time). A leaf of 273 VMX instructions, no branches, no memory writes. Written from the UFC listing and
// its generated C++ (DEFINE_REX_FUNC(sub_8238EAE8)), one statement per instruction, the same simde operations in the same
// operand order; the register copies (vor) become plain values and the compiler drops what is dead or constant.
//
// Arguments (vector registers): v1 = q0, v2 = q1 (x y z w each), v3 = t (the callers splat it; only its elements 2 and 3 are read,
// as vsldoi does). Result: v1 = w0 * q0 + w1 * q1, from c = dot(q0, q1): the sign of c flips w1 (shortest arc);
//   |c| < 1 - 2^-16: theta = atan2(sqrt(1 - c^2), |c|) (rational atan, range reduced with the 0x82019E50..0x82019E9F constants),
//     w0 = sin((1 - t) theta) / sin theta, w1 = sin(t theta) / sin theta (odd polynomial to x^23, 0x820036E0..0x8200377F);
//   else the lerp weights 1 - t, t. Reciprocals and the rsqrt are the generated code's exact divisions, refined Newton steps
//   included (vrefp / vrsqrtefp are 1 / x and 1 / sqrt x there).
//   Constants read from guest memory at every call like the original (lvx: 0x82019E50, 60, 70, 80, 90 and 0x820036E0, F0,
//   0x82003700, 0x82003770).
//   FP mode: the original turns flush-to-zero on (enableFlushMode) before its first float operation and returns with it on;
//   so does this version (callers' next scalar FP op turns it off again, as nf/anim_blend.h already mirrors after the call).
// Not reproduced (lean): the other vector registers it leaves (v0, v3-v13, v21-v31, v44-v63: v21-v31 are non-volatile in the
// ABI, but the original overwrites them, so no caller can count on them; the four callers read only v1 after the call) and
// r8-r11 (the constant addresses).
// The result register v1 is not in native_fn.h's kRegs enum (kV2 only): verify cannot compare it at run time; the offline
// checker tools/equiv/equiv_slerp.cpp does (0 non-NaN differences, see its header).
//
// --ufc3_nf_slerp = off | verifylean | lean (default verifylean until a full run shows 0 mismatching calls).

#pragma once

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc/intrinsics.h>
#include <simde/x86/avx2.h>
#include <simde/x86/sse4.1.h>

#include "../native_fn.h"

REXCVAR_DECLARE(std::string, ufc3_nf_slerp);

namespace ufc3::nf_slerp {

using V = simde__m128;

constexpr uint32_t k36E0 = 0x820036E0u, k36F0 = 0x820036F0u, k3700 = 0x82003700u, k3770 = 0x82003770u;
constexpr uint32_t k9E50 = 0x82019E50u, k9E60 = 0x82019E60u, k9E70 = 0x82019E70u, k9E80 = 0x82019E80u, k9E90 = 0x82019E90u;

// Each one the generated code's expression for the instruction (host lane order: a register's bytes reversed).
inline simde__m128i I(V a) { return simde_mm_castps_si128(a); }
inline V F(simde__m128i a) { return simde_mm_castsi128_ps(a); }
inline V SplatI(int x) { return F(simde_mm_set1_epi32(x)); }                                   // vspltisw
inline V Dot(V a, V b) { return simde_mm_dp_ps(a, b, 0xFF); }                                  // vmsum4fp128
inline V Slw(V a, V b) { return F(simde_mm_sllv_epi32(I(a), simde_mm_and_si128(I(b), simde_mm_set1_epi32(0x1F)))); }
template <int N> inline V Sldoi(V a, V b) { return F(simde_mm_alignr_epi8(I(a), I(b), 16 - N)); }
template <int N> inline V Csx(V a) {                                                            // vcsxwfp128
  if constexpr (N == 0) return simde_mm_cvtepi32_ps(I(a));
  else return simde_mm_mul_ps(simde_mm_cvtepi32_ps(I(a)), F(simde_mm_set1_epi32((127 - N) << 23)));
}
template <int E> inline V Splat(V a) { return F(simde_mm_shuffle_epi32(I(a), (3 - E) * 0x55)); }  // vspltw (PPC element E)
template <int M> inline V Shuf(V a) { return F(simde_mm_shuffle_epi32(I(a), M)); }               // vpermwi128 (host imm)
inline V Load(uint8_t* base, uint32_t a) {                                                     // lvx
  return F(rex::ppc::ByteReverse128(simde_mm_load_si128(reinterpret_cast<const simde__m128i*>(native_fn::Host(base, a & ~15u)))));
}
inline V Or(V a, V b) { return F(simde_mm_or_si128(I(a), I(b))); }
inline V Xor(V a, V b) { return F(simde_mm_xor_si128(I(a), I(b))); }
inline V And(V a, V b) { return F(simde_mm_and_si128(I(a), I(b))); }
inline V Andc(V a, V b) { return F(simde_mm_andnot_si128(I(b), I(a))); }                        // a & ~b
inline V Sel(V a, V b, V m) {                                                                   // vsel: m ? b : a, bitwise
  return F(simde_mm_or_si128(simde_mm_andnot_si128(I(m), I(a)), simde_mm_and_si128(I(m), I(b))));
}
inline V Add(V a, V b) { return simde_mm_add_ps(a, b); }
inline V Sub(V a, V b) { return simde_mm_sub_ps(a, b); }
inline V Mul(V a, V b) { return simde_mm_mul_ps(a, b); }
inline V Madd(V a, V b, V c) { return simde_mm_add_ps(simde_mm_mul_ps(a, b), c); }             // vmaddfp: a * b + c, unfused
inline V Nmsub(V a, V b, V c) {                                                                 // vnmsubfp: -(a * b - c)
  return simde_mm_xor_ps(simde_mm_sub_ps(simde_mm_mul_ps(a, b), c), F(simde_mm_set1_epi32(int(0x80000000))));
}
inline V CmpGt(V a, V b) { return simde_mm_cmpgt_ps(a, b); }
inline V CmpEq(V a, V b) { return simde_mm_cmpeq_ps(a, b); }
inline V CmpEqW(V a, V b) { return F(simde_mm_cmpeq_epi32(I(a), I(b))); }
inline V Re(V a) { return simde_mm_div_ps(simde_mm_set1_ps(1), a); }                            // vrefp
inline V Rsqrte(V a) { return simde_mm_div_ps(simde_mm_set1_ps(1), simde_mm_sqrt_ps(a)); }      // vrsqrtefp
inline V Rfin(V a) { return simde_mm_round_ps(a, SIMDE_MM_FROUND_TO_NEAREST_INT | SIMDE_MM_FROUND_NO_EXC); }

// The whole instruction stream, register names as the original's. Out of line and behind a barrier: it runs entirely after
// the caller has turned flush-to-zero on.
[[gnu::noinline]] inline V Slerp(uint8_t* base, V v1, V v2, V v3) {
  asm volatile("" : "+w"(v1), "+w"(v2), "+w"(v3));
  simde__m128 v60 = v1;
  simde__m128 v59 = SplatI(0);
  simde__m128 v58 = SplatI(-1);
  simde__m128 v61 = SplatI(1);
  simde__m128 v63 = SplatI(-8);
  simde__m128 v62 = Dot(v60, v2);
  simde__m128 v57 = simde_mm_setr_ps(1.0f, 0.0f, 3.0f, 3.0f);
  simde__m128 v56 = Slw(v58, v58);
  simde__m128 v55 = Sldoi<8>(v3, v59);
  simde__m128 v53 = Csx<16>(v61);
  simde__m128 v13 = v59;
  simde__m128 v54 = Slw(v58, v58);
  simde__m128 v8 = Csx<1>(v61);
  simde__m128 v9 = Splat<3>(v57);
  simde__m128 v52 = Slw(v58, v63);
  simde__m128 v12 = v56;
  v56 = Sldoi<12>(v56, v59);
  simde__m128 v4 = Splat<3>(v57);
  v63 = Load(base, k9E90);
  simde__m128 v48 = Shuf<0x15>(v57);
  simde__m128 v50 = v58;
  simde__m128 v51 = Splat<0>(v63);
  v56 = Xor(v55, v56);
  simde__m128 v49 = Splat<1>(v63);
  simde__m128 v47 = Splat<2>(v63);
  v63 = Splat<3>(v63);
  simde__m128 v0 = Splat<3>(v57);
  v56 = Add(v48, v56);
  v55 = Sub(v9, v53);
  simde__m128 v11 = CmpGt(v59, v62);
  v11 = Sel(v13, v12, v11);
  v53 = v11;
  v62 = Xor(v62, v53);
  v11 = v62;
  simde__m128 v27 = CmpGt(v55, v62);
  v13 = v62;
  v12 = Re(v62);
  v55 = And(v62, v54);
  simde__m128 v30 = CmpEq(v62, v59);
  simde__m128 v10 = v62;
  simde__m128 v6 = v62;
  simde__m128 v7 = Nmsub(v13, v11, v9);
  v62 = Slw(v62, v61);
  v9 = CmpEqW(v55, v59);
  simde__m128 v29 = CmpEqW(v62, v52);
  simde__m128 v5 = Nmsub(v10, v12, v4);
  v3 = v12;
  v62 = v7;
  v13 = Rsqrte(v62);
  v11 = Mul(v62, v8);
  v12 = Madd(v12, v5, v12);
  v10 = Mul(v13, v13);
  v55 = CmpEq(v13, v13);
  v4 = Nmsub(v6, v12, v4);
  simde__m128 v21 = CmpEq(v12, v12);
  v8 = Nmsub(v11, v10, v8);
  v13 = Madd(v13, v8, v13);
  v48 = CmpEq(v8, v8);
  v13 = Mul(v62, v13);
  v11 = Xor(v48, v55);
  v11 = Sel(v13, v7, v11);
  v7 = v58;
  v55 = v11;
  v62 = And(v55, v54);
  simde__m128 v26 = CmpEq(v55, v59);
  v61 = Slw(v55, v61);
  v54 = Or(v51, v62);
  v11 = v62;
  v10 = Or(v47, v62);
  v51 = Or(v49, v62);
  v13 = v54;
  simde__m128 v28 = CmpEqW(v61, v52);
  v6 = v51;
  v8 = Sel(v13, v11, v9);
  v13 = Or(v63, v62);
  v11 = Sel(v13, v10, v9);
  v13 = v51;
  v5 = v8;
  v1 = v8;
  v8 = Sel(v13, v11, v29);
  v13 = Madd(v12, v4, v12);
  v12 = Sel(v7, v6, v30);
  v51 = Csx<0>(v58);
  v52 = Slw(v50, v50);
  v63 = Load(base, k9E80);
  v62 = Load(base, k9E70);
  simde__m128 v31 = v59;
  v11 = Sel(v12, v5, v26);
  v10 = Splat<1>(v63);
  v4 = Splat<2>(v63);
  v50 = Splat<0>(v63);
  v47 = Splat<3>(v63);
  v12 = Sel(v11, v8, v28);
  v49 = Splat<0>(v62);
  v48 = Splat<2>(v62);
  v30 = v50;
  v63 = Load(base, k9E50);
  v11 = Sel(v3, v13, v21);
  v3 = Splat<3>(v57);
  simde__m128 v23 = Splat<0>(v63);
  simde__m128 v22 = Splat<1>(v63);
  v61 = Load(base, k9E60);
  v21 = Splat<2>(v63);
  simde__m128 v45 = Mul(v55, v11);
  v11 = v12;
  v12 = Sel(v1, v12, v28);
  v26 = Splat<0>(v61);
  simde__m128 v25 = Splat<1>(v61);
  simde__m128 v24 = Splat<2>(v61);
  v13 = Sel(v11, v12, v29);
  simde__m128 v46 = Splat<3>(v62);
  v61 = Splat<3>(v61);
  simde__m128 v44 = v13;
  v57 = Andc(v45, v52);
  v11 = CmpGt(v57, v0);
  v5 = v57;
  v13 = Re(v57);
  v6 = v57;
  v8 = v57;
  v12 = Sel(v4, v10, v11);
  v4 = Nmsub(v5, v13, v0);
  v10 = v13;
  v7 = Sel(v31, v30, v11);
  v31 = Splat<3>(v63);
  v13 = Madd(v13, v4, v13);
  v4 = Nmsub(v6, v13, v0);
  v5 = CmpEq(v13, v13);
  v13 = Madd(v13, v4, v13);
  v6 = Sel(v10, v13, v5);
  v5 = Splat<1>(v62);
  v10 = Re(v55);
  v13 = Sel(v8, v6, v11);
  v63 = Add(v13, v49);
  v8 = v13;
  v30 = Madd(v13, v5, v13);
  v1 = CmpGt(v13, v48);
  v13 = Re(v63);
  v4 = v63;
  v57 = Add(v30, v51);
  v5 = v63;
  v29 = Sel(v7, v12, v1);
  v63 = Load(base, k3770);
  v51 = Xor(v47, v52);
  v12 = v13;
  v30 = Nmsub(v4, v13, v0);
  v13 = Madd(v13, v30, v13);
  v49 = Splat<3>(v63);
  v62 = Load(base, k36E0);
  v28 = Splat<3>(v62);
  v30 = Nmsub(v5, v13, v0);
  v4 = CmpEq(v13, v13);
  v13 = Madd(v13, v30, v13);
  v7 = Sel(v12, v13, v4);
  v13 = Mul(v57, v7);
  v12 = Sel(v8, v13, v1);
  v13 = Mul(v12, v12);
  v57 = Andc(v12, v52);
  v1 = CmpGt(v46, v57);
  v8 = Add(v13, v61);
  v7 = Madd(v13, v31, v21);
  v8 = Madd(v13, v8, v24);
  v24 = CmpEqW(v44, v58);
  v7 = Madd(v13, v7, v22);
  v8 = Madd(v13, v8, v25);
  v25 = Splat<1>(v62);
  v7 = Madd(v13, v7, v23);
  v23 = CmpGt(v51, v45);
  v8 = Madd(v13, v8, v26);
  v26 = Splat<2>(v62);
  v61 = Mul(v7, v13);
  v7 = v50;
  v62 = Load(base, k3700);
  v13 = Re(v8);
  v4 = v8;
  v5 = v8;
  v31 = Nmsub(v4, v13, v0);
  v8 = v13;
  v13 = Madd(v13, v31, v13);
  v0 = Nmsub(v5, v13, v0);
  v4 = CmpEq(v13, v13);
  v0 = Madd(v13, v0, v13);
  v13 = Sel(v8, v0, v4);
  v4 = CmpGt(v45, v47);
  v8 = v44;
  v0 = Mul(v61, v13);
  v0 = Madd(v12, v0, v12);
  v13 = Sel(v0, v12, v1);
  v1 = CmpGt(v59, v45);
  v0 = Xor(v13, v52);
  v12 = Sel(v13, v0, v11);
  v11 = Splat<1>(v63);
  v13 = v59;
  v63 = Load(base, k36F0);
  v0 = Xor(v50, v52);
  v30 = Splat<1>(v63);
  v5 = Add(v12, v29);
  v12 = v54;
  v29 = Splat<0>(v63);
  v31 = Splat<2>(v63);
  v21 = Sel(v12, v13, v9);
  v13 = v55;
  v9 = v55;
  v22 = Nmsub(v13, v10, v3);
  v13 = v56;
  v12 = Xor(v5, v52);
  v6 = Sel(v5, v12, v1);
  v1 = Splat<3>(v63);
  v5 = Splat<1>(v62);
  v12 = Sel(v6, v7, v4);
  v4 = Splat<0>(v62);
  v6 = Splat<2>(v62);
  v7 = Splat<3>(v62);
  v23 = Sel(v12, v0, v23);
  v0 = Madd(v10, v22, v10);
  v12 = Add(v23, v21);
  v3 = Nmsub(v9, v0, v3);
  v23 = Sel(v8, v12, v24);
  v24 = CmpEq(v0, v0);
  v8 = Mul(v56, v23);
  v0 = Madd(v0, v3, v0);
  v63 = Mul(v8, v49);
  v9 = Sel(v10, v0, v24);
  v12 = Rfin(v63);
  v0 = Nmsub(v11, v12, v8);
  v63 = Mul(v0, v0);
  v12 = Mul(v63, v0);
  v11 = Mul(v12, v63);
  v12 = Madd(v25, v12, v0);
  v0 = Mul(v11, v63);
  v11 = Madd(v26, v11, v12);
  v12 = Mul(v0, v63);
  v11 = Madd(v28, v0, v11);
  v0 = Mul(v12, v63);
  v11 = Madd(v29, v12, v11);
  v12 = Mul(v0, v63);
  v11 = Madd(v30, v0, v11);
  v0 = Mul(v12, v63);
  v11 = Madd(v31, v12, v11);
  v12 = Mul(v0, v63);
  v11 = Madd(v1, v0, v11);
  v0 = Mul(v12, v63);
  v11 = Madd(v4, v12, v11);
  v12 = Mul(v0, v63);
  v11 = Madd(v5, v0, v11);
  v0 = Mul(v12, v63);
  v12 = Madd(v6, v12, v11);
  v0 = Madd(v7, v0, v12);
  v0 = Mul(v0, v9);
  v12 = Sel(v13, v0, v27);
  v63 = Splat<0>(v12);
  v62 = Splat<1>(v12);
  v13 = Mul(v60, v63);
  v0 = Xor(v62, v53);
  v1 = Madd(v2, v0, v13);
  return v1;
}

inline void Run(PPCContext& ctx, uint8_t* base) {
  ctx.fpscr.enableFlushMode();
  const V r = Slerp(base, simde_mm_load_ps(ctx.v1.f32), simde_mm_load_ps(ctx.v2.f32), simde_mm_load_ps(ctx.v3.f32));
  simde_mm_store_ps(ctx.v1.f32, r);
}

struct Spec {
  static constexpr const char* kName = "slerp";
  static constexpr uint32_t kGuest = 0x8238EAE8;
  static constexpr uint32_t kRegs = 0;  // the result is v1, which the kRegs enum cannot name (see the header)
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_slerp)); }
  static void Writes(const PPCContext&, uint8_t*, native_fn::Ranges&) {}  // no memory writes
  static void Native(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
};

}  // namespace ufc3::nf_slerp
