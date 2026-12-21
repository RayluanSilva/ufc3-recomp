// ufc3 (2026-12-21): a native version of sub_82235F58, Euler angles -> 4x4 rotation + translation matrix (1.20% of the fight's
// samples on CInstanceThread; called by sub_822376C8 and sub_82236550, the animation curve samplers, and two more callers).
// Written from the UFC listing (tools/asm_listing.py) and its generated C++ (generated/default, DEFINE_REX_FUNC(sub_82235F58)).
//
// The guest function (a leaf, no frame): r3 = three float angles, r4 = three float translations, r5 = the 64-byte output.
//   - each angle a: x = float(a * K) (K = the float at 0x820012DC), i = low 16 bits of trunc_i64(x) (fctidz, read back through
//     the stack word r1-16 as a halfword), minus 1 when a < Z (Z = the float at 0x82139DDC; the comparison is false for NaN);
//   - S(i) = sine from the quarter-wave float table T at 0x833CEE50 (16384 entries): i < 0x4000: T[i]; < 0x8000: T[0x7FFF - i];
//     < 0xC000: -T[i - 0x8000]; else -T[0xFFFF - i]. The cosine is S((i + 0x4000) & 0xFFFF);
//   - with (sa, ca), (sb, cb), (sc, cc) for the three angles, every product rounded to float, fmadds / fmsubs as the generated
//     code does them (a double fma, then rounded to float):
//       [0] cc*cb   [4] sc*cb   [8] -sb   [12] Z
//       [16] fma(cc*sb, sa, -(sc*ca))   [20] fma(cc, ca, (sc*sb)*sa)   [24] cb*sa   [28] Z
//       [32] fma(cc*sb, ca, sc*sa)      [36] fma(sc*sb, ca, -(cc*sa))  [40] cb*ca   [44] Z
//       [48] [52] [56] r4[0..2]   [60] the float at 0x8217AB68 (1.0 in a running game; read, not assumed)
//   - FP mode: the original turns flush-to-zero off (lfs) and leaves it off; this does the same.
// The constants and the table are read from guest memory on every call, as the original does. The stores keep the original's
// order, and the angles are all read before the first store, so an output overlapping an input gives the same bytes.
// Not reproduced (lean): the volatile registers the original leaves (r6-r11, f0-f13, cr6) and its dead stack word r1-16.
// Offline check (a plain binary on the phone running this and the generated original side by side, 2026-12-21):
//   real table and constants: 1,000,000 random cases (angles incl. NaN / inf / denormals / index boundaries, overlapping
//   output), 0 mismatching bytes, FP mode equal;
//   random tables and constants (NaNs included): 1,000,000 cases, 430 mismatching, every one a NaN in both versions with a
//   different sign / payload (which NaN operand a multiply or fma keeps follows the compilers' operand order). The table and
//   the constants are fixed game data with no NaN.
//
// --ufc3_nf_euler_mat4 = off | verifylean | lean (default verifylean until a full run shows 0 mismatching calls).

#pragma once

#include <cstdint>
#include <cstring>
#include <cmath>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc/intrinsics.h>

#include "../native_fn.h"

REXCVAR_DECLARE(std::string, ufc3_nf_euler_mat4);

namespace ufc3::nf_euler_mat4 {

constexpr uint32_t kScale = 0x82000000u + 4828u;   // lis -32256 + 4828
constexpr uint32_t kZero = 0x82140000u - 25124u;   // lis -32236 - 25124
constexpr uint32_t kOne = 0x82180000u - 21656u;    // lis -32232 - 21656
constexpr uint32_t kTable = 0x833D0000u - 4528u;   // lis -31939 - 4528

inline double LoadF(uint8_t* base, uint32_t a) {  // lfs: a big-endian float widened to double
  uint32_t u;
  std::memcpy(&u, native_fn::Host(base, a), 4);
  u = __builtin_bswap32(u);
  float f;
  std::memcpy(&f, &u, 4);
  double d = double(f);
  // The widening must really happen: the original's lfs / stfs round trip quiets a signaling NaN (offline check, 2026-12-21),
  // and without this barrier the compiler folds float(double(f)) back to the untouched bits.
  asm volatile("" : "+w"(d));
  return d;
}
inline void StoreF(uint8_t* base, uint32_t a, double d) {  // stfs: rounded to float, big-endian
  const float f = float(d);
  uint32_t u;
  std::memcpy(&u, &f, 4);
  u = __builtin_bswap32(u);
  std::memcpy(native_fn::Host(base, a), &u, 4);
}
// The original stores the 1.0 constant's and the translations' bits as loaded (its compiler folded that lfs / stfs pair: a signaling NaN stays
// signaling there, unlike the zero constant's, which it quiets; offline check 2026-12-21).
inline uint32_t LoadBits(uint8_t* base, uint32_t a) {
  uint32_t u;
  std::memcpy(&u, native_fn::Host(base, a), 4);
  return u;
}
inline void StoreBits(uint8_t* base, uint32_t a, uint32_t u) { std::memcpy(native_fn::Host(base, a), &u, 4); }
inline double Neg(double d) {  // fneg: the sign bit flipped
  uint64_t u;
  std::memcpy(&u, &d, 8);
  u ^= 0x8000000000000000ull;
  std::memcpy(&d, &u, 8);
  return d;
}
inline double Muls(double a, double b) { return double(float(a * b)); }

// The 16-bit table index of one angle.
inline uint32_t Index(double a, double k, double z) {
  const double x = Muls(a, k);
  uint32_t i = uint32_t(uint64_t(rex::ppc::cvt_f64_i64_trunc(x))) & 0xFFFF;
  if (a < z) i = (i - 1) & 0xFFFF;
  return i;
}
inline double Sine(uint8_t* base, uint32_t i) {
  if (i < 0x8000) return LoadF(base, kTable + 4 * (i < 0x4000 ? i : 0x7FFF - i));
  return Neg(LoadF(base, kTable + 4 * (i < 0xC000 ? i - 0x8000 : 0xFFFF - i)));
}

// in = the three angles, tr = the three translations, o = the output (guest addresses). The FP mode must already be
// flush-to-zero off (Run does it; nf/anim_sample.h calls this after its own loads did it).
inline void RunAt(uint8_t* base, uint32_t in, uint32_t tr, uint32_t o) {
  const double a0 = LoadF(base, in), z = LoadF(base, kZero), k = LoadF(base, kScale);
  const uint32_t i0 = Index(a0, k, z);
  const double sa = Sine(base, i0), ca = Sine(base, (i0 + 0x4000) & 0xFFFF);
  const uint32_t i1 = Index(LoadF(base, in + 4), k, z);
  const double sb = Sine(base, i1), cb = Sine(base, (i1 + 0x4000) & 0xFFFF);
  const uint32_t i2 = Index(LoadF(base, in + 8), k, z);
  const double sc = Sine(base, i2), cc = Sine(base, (i2 + 0x4000) & 0xFFFF);

  const double f7 = Muls(sc, sb);
  StoreF(base, o + 12, z);
  StoreF(base, o + 4, Muls(sc, cb));
  const double f6 = Muls(cc, sb);
  StoreF(base, o + 28, z);
  const double f5 = Muls(sc, ca);
  StoreF(base, o + 44, z);
  const double f4 = Muls(sc, sa);
  const double f3 = Muls(cc, sa);
  StoreF(base, o + 8, Neg(sb));
  StoreF(base, o + 0, Muls(cc, cb));
  StoreF(base, o + 24, Muls(cb, sa));
  StoreF(base, o + 40, Muls(cb, ca));
  const double f2 = Muls(f7, sa);
  const uint32_t one = LoadBits(base, kOne);
  StoreF(base, o + 16, double(float(std::fma(f6, sa, -f5))));
  StoreF(base, o + 32, double(float(std::fma(f6, ca, f4))));
  StoreF(base, o + 36, double(float(std::fma(f7, ca, -f3))));
  StoreF(base, o + 20, double(float(std::fma(cc, ca, f2))));
  StoreBits(base, o + 48, LoadBits(base, tr));  // copied as bits, as the original's folded lfs / stfs do
  StoreBits(base, o + 52, LoadBits(base, tr + 4));
  StoreBits(base, o + 56, LoadBits(base, tr + 8));
  StoreBits(base, o + 60, one);
}
inline void Run(PPCContext& ctx, uint8_t* base) {
  ctx.fpscr.disableFlushMode();
  RunAt(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32);
}

struct Spec {
  static constexpr const char* kName = "euler_mat4";
  static constexpr uint32_t kGuest = 0x82235F58;
  static constexpr uint32_t kRegs = 0;
  static native_fn::Mode GetMode() { return native_fn::ModeFromCvar(REXCVAR_GET(ufc3_nf_euler_mat4)); }
  static void Writes(const PPCContext& ctx, uint8_t*, native_fn::Ranges& out) { out.Add(ctx.r5.u32, 64); }
  static void Native(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
  static void Lean(PPCContext& ctx, uint8_t* base) { Run(ctx, base); }
};

}  // namespace ufc3::nf_euler_mat4
