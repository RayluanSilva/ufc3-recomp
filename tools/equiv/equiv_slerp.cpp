// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): the vector quaternion slerp sub_8238EAE8 as
// the game compiles it (orig_slerp.inc, the generated C++) vs ufc3::nf_slerp::Run, on random quaternion pairs (unit, near-equal,
// opposite, non-unit, sometimes special lanes) and t (mostly [0, 1], splat as the callers do, sometimes not).
// Compared: v1 (the result, all 16 bytes), the FP mode word, and the guest memory around the stack pointer and the constants
// (the function writes none). Two constant sets: "real" (values inferred from the code: atan range reduction with sqrt 3,
// pi / 6 .. pi, a rational atan, the sine series to x^23, 1 / 2pi; also checked against a double-precision slerp) and random
// floats (renewed every 64 cases, sometimes specials).
// Usage: equiv_slerp [cases] [seed] [real|random|both] [bench]
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

#include "nf/slerp.h"

#include "orig_slerp.inc"

namespace {
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutF(uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
float Bits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
float Special() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0xBF800000, 0x7F800000, 0xFF800000, 0x3F7FFFFF};
  return Bits(b[R() % 12]);
}
// A guest vector of 4 floats (PPC element order) at a.
void PutVec(uint32_t a, const float* e) { for (int i = 0; i < 4; ++i) PutF(a + 4 * i, e[i]); }
// A PPC vector register from its elements (host layout: the bytes reversed, element 0 in host lane 3).
void SetReg(PPCVRegister& v, const float* e) { for (int i = 0; i < 4; ++i) v.f32[3 - i] = e[i]; }

constexpr double kPi = 3.14159265358979323846;
void RealConstants() {
  const double s3 = std::sqrt(3.0);
  const float c9E90[4] = {float(kPi), float(kPi / 2), float(kPi / 4), float(3 * kPi / 4)};
  const float c9E80[4] = {float(kPi / 2), float(kPi / 3), float(kPi / 6), 1e20f};
  const float c9E70[4] = {float(s3), float(s3 - 1), float(2 - s3), 1.0f / 4096};
  // atan x = x + x * P(x^2) / Q(x^2): P = x^2 (p3 x^6 + p2 x^4 + p1 x^2 + p0), Q = x^8 + q3 x^6 + q2 x^4 + q1 x^2 + q0 (a scaled Pade).
  const float c9E50[4] = {-5000.f, 0.f, 0.f, 0.f};      // p0 p1 p2 p3
  const float c9E60[4] = {15000.f, 9000.f, 0.f, 0.f};   // q0 q1 q2 q3
  double f = 1;
  float sn[12];
  for (int k = 1; k < 12; ++k) { f *= (2 * k) * (2 * k + 1); sn[k] = float((k & 1 ? -1 : 1) / f); }
  const float c36E0[4] = {0.f, sn[1], sn[2], sn[3]};
  const float c36F0[4] = {sn[4], sn[5], sn[6], sn[7]};
  const float c3700[4] = {sn[8], sn[9], sn[10], sn[11]};
  const float c3770[4] = {0.f, float(2 * kPi), 0.f, float(1 / (2 * kPi))};
  namespace S = ufc3::nf_slerp;
  PutVec(S::k9E90, c9E90); PutVec(S::k9E80, c9E80); PutVec(S::k9E70, c9E70); PutVec(S::k9E60, c9E60); PutVec(S::k9E50, c9E50);
  PutVec(S::k36E0, c36E0); PutVec(S::k36F0, c36F0); PutVec(S::k3700, c3700); PutVec(S::k3770, c3770);
}
void RandomConstants() {
  for (uint32_t a = 0x82003600; a < 0x82003800; a += 4) PutF(a, R() % 16 ? float(U(-2, 2)) : Special());
  for (uint32_t a = 0x82019E00; a < 0x82019F00; a += 4) PutF(a, R() % 16 ? float(U(-2, 2)) : Special());
}

void UnitQuat(double* q) {
  double n = 0;
  for (int i = 0; i < 4; ++i) { q[i] = U(-1, 1); n += q[i] * q[i]; }
  n = std::sqrt(n);
  for (int i = 0; i < 4; ++i) q[i] /= n;
}
// q0 and q1 (PPC element order).
void Pair(float* a, float* b) {
  double q0[4], q1[4];
  UnitQuat(q0);
  const int kind = int(R() % 8);
  if (kind <= 2) {
    UnitQuat(q1);
  } else {  // near-equal or near-opposite, from 1e-7 to 1e-1 apart
    const double eps = std::pow(10.0, U(-7, -1)), sg = kind >= 6 ? -1 : 1;
    double n = 0;
    for (int i = 0; i < 4; ++i) { q1[i] = sg * q0[i] + (R() % 4 ? U(-eps, eps) : 0); n += q1[i] * q1[i]; }
    for (int i = 0; i < 4; ++i) q1[i] /= std::sqrt(n);
  }
  for (int i = 0; i < 4; ++i) { a[i] = float(q0[i]); b[i] = float(q1[i]); }
  if (R() % 16 == 0) for (int i = 0; i < 4; ++i) b[i] = a[i];                    // identical
  if (R() % 16 == 0) for (int i = 0; i < 4; ++i) b[i] = -a[i];                   // exactly opposite
  if (R() % 16 == 0) for (int i = 0; i < 4; ++i) b[i] *= float(U(0.5, 2));      // not unit
  if (R() % 24 == 0) (R() & 1 ? a : b)[R() % 4] = Special();
  if (R() % 48 == 0) for (int i = 0; i < 4; ++i) (R() & 1 ? a : b)[i] = Special();
  // Denormal and near-denormal lanes (flush-to-zero matters there): 0 .. 2^-120.
  if (R() % 8 == 0) for (int i = 0, n = int(1 + R() % 4); i < n; ++i) (R() & 1 ? a : b)[R() % 4] = float(U(-1, 1) * std::ldexp(1.0, -int(100 + R() % 50)));
}

// Double-precision slerp (shortest arc), for the "real" constants' sanity line.
void RefSlerp(const float* a, const float* b, double t, double* o) {
  double c = 0;
  for (int i = 0; i < 4; ++i) c += double(a[i]) * b[i];
  const double sg = c < 0 ? -1 : 1;
  c = std::fabs(c);
  double w0 = 1 - t, w1 = t;
  if (c < 1 - 1.0 / 65536) {
    const double th = std::acos(c), s = std::sin(th);
    w0 = std::sin((1 - t) * th) / s;
    w1 = std::sin(t * th) / s;
  }
  for (int i = 0; i < 4; ++i) o[i] = w0 * a[i] + sg * w1 * b[i];
}
bool IsNan(uint32_t u) { return (u & 0x7F800000) == 0x7F800000 && (u & 0x7FFFFF); }
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  const char* which = argc > 3 ? argv[3] : "both";
  const bool bench = argc > 4 && !std::strcmp(argv[4], "bench");
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  // Compared memory: the stack window and the two constant areas.
  struct Win { uint32_t a, n; } wins[] = {{0x4000F000, 0x2000}, {0x82003600, 0x200}, {0x82019E00, 0x100}};
  constexpr uint32_t kStack = 0x40010000;
  static uint8_t snap[3][0x2000];
  long hist[2][5] = {};  // [NaN vs NaN][word 0..3 of v1, 4 = memory]
  long bad = 0, fp_bad = 0, mem_bad = 0, real_cases = 0, lerp_cases = 0;
  double max_err = 0;
  long ref_n = 0;
  for (long c = 0; c < cases; ++c) {
    const bool real = !std::strcmp(which, "real") || (std::strcmp(which, "random") && (c & 1));
    if (real) { RealConstants(); ++real_cases; }
    else if (c % 64 == 0 || (c & 1)) RandomConstants();
    for (auto& w : wins) if (w.a == 0x4000F000) for (uint32_t i = 0; i < w.n; i += 8) { const uint64_t v = R(); std::memcpy(g_base + w.a + i, &v, 8); }
    for (int k = 0; k < 3; ++k) std::memcpy(snap[k], g_base + wins[k].a, wins[k].n);
    float q0[4], q1[4], tv[4];
    Pair(q0, q1);
    const double t = R() % 10 == 0 ? (R() % 3 ? (R() & 1 ? 0.0 : 1.0) : U(-1, 2)) : U(0, 1);
    for (float& x : tv) x = float(t);
    if (R() % 16 == 0) for (float& x : tv) x = float(U(-1, 2));
    if (R() % 32 == 0) tv[R() % 4] = Special();
    if (R() % 32 == 0) for (float& x : tv) x = float(U(0, 1) * std::ldexp(1.0, -int(100 + R() % 50)));
    PPCContext a{};
    a.r1.u64 = kStack;
    SetReg(a.v1, q0);
    SetReg(a.v2, q1);
    SetReg(a.v3, tv);
    for (int i = 0; i < 4; ++i) a.v4.f32[i] = float(U(-1, 1));  // a register the slerp overwrites before reading
    PPCContext b = a;
    const bool flush = R() & 1;
    a.fpscr.InitHost();  // the host word itself (the conditional forms trust the cached csr)
    if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
    orig_sub_8238EAE8(a, g_base);
    const uint32_t fp_a = a.fpscr.csr;
    for (int k = 0; k < 3; ++k) if (std::memcmp(snap[k], g_base + wins[k].a, wins[k].n)) { ++mem_bad; ++hist[0][4]; std::memcpy(g_base + wins[k].a, snap[k], wins[k].n); }
    b.fpscr.InitHost();
    if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
    ufc3::nf_slerp::Run(b, g_base);
    const uint32_t fp_b = b.fpscr.csr;
    for (int k = 0; k < 3; ++k) if (std::memcmp(snap[k], g_base + wins[k].a, wins[k].n)) { ++mem_bad; ++hist[0][4]; }
    if ((fp_a ^ fp_b) & decltype(a.fpscr)::GuestMask) ++fp_bad;
    if (std::memcmp(a.v1.u8, b.v1.u8, 16)) {
      ++bad;
      for (int e = 0; e < 4; ++e) {
        const uint32_t ow = a.v1.u32[3 - e], nw = b.v1.u32[3 - e];
        if (ow == nw) continue;
        const bool nan2 = IsNan(ow) && IsNan(nw);
        ++hist[nan2][e];
        static int shown = 0;
        if (!nan2 && shown++ < 12)
          std::printf("MISMATCH case %ld (%s): element %d orig %08X native %08X; q0 %a %a %a %a q1 %a %a %a %a t %a\n", c,
                      real ? "real" : "random", e, ow, nw, q0[0], q0[1], q0[2], q0[3], q1[0], q1[1], q1[2], q1[3], double(tv[3]));
      }
    }
    // Sanity of the inferred constants: the original against a double slerp, for ordinary unit inputs and t in [0, 1].
    if (real && t >= 0 && t <= 1 && tv[0] == float(t) && tv[2] == float(t) && tv[3] == float(t)) {
      bool ok = true;
      double n0 = 0, n1 = 0, dot = 0;
      for (int i = 0; i < 4; ++i) { ok &= std::isfinite(q0[i]) && std::isfinite(q1[i]); n0 += q0[i] * q0[i]; n1 += q1[i] * q1[i]; dot += q0[i] * q1[i]; }
      if (ok && std::fabs(n0 - 1) < 1e-5 && std::fabs(n1 - 1) < 1e-5 && std::fabs(dot) > 1e-3) {
        double o[4];
        RefSlerp(q0, q1, double(float(t)), o);
        if (std::fabs(dot) >= 1 - 1.0 / 65536) ++lerp_cases;
        for (int e = 0; e < 4; ++e) {
          const double err = std::fabs(double(a.v1.f32[3 - e]) - o[e]);
          if (err > max_err) max_err = err;
        }
        ++ref_n;
      }
    }
  }
  std::printf("slerp: %ld cases (%ld real constants, %ld lerp-range), %ld mismatching v1, %ld memory, %ld FP-mode mismatches\n", cases,
              real_cases, lerp_cases, bad, mem_bad, fp_bad);
  std::printf("other   by element (0-3, memory): %ld %ld %ld %ld %ld\n", hist[0][0], hist[0][1], hist[0][2], hist[0][3], hist[0][4]);
  std::printf("NaN/NaN by element (0-3, memory): %ld %ld %ld %ld %ld\n", hist[1][0], hist[1][1], hist[1][2], hist[1][3], hist[1][4]);
  if (ref_n) std::printf("real constants vs double slerp: %ld cases, max abs error %.3g\n", ref_n, max_err);
  long other = 0;
  for (long v : hist[0]) other += v;
  std::printf("words differing other than NaN vs NaN: %ld\n", other);
  if (bench) {
    RealConstants();
    PPCContext a{};
    a.r1.u64 = kStack;
    float q0[4], q1[4], tv[4] = {0.3f, 0.3f, 0.3f, 0.3f};
    Pair(q0, q1);
    SetReg(a.v1, q0); SetReg(a.v2, q1); SetReg(a.v3, tv);
    PPCContext b = a;
    constexpr int kN = 2000000;
    double ns[2];
    for (int k = 0; k < 2; ++k) {
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < kN; ++i) {
        PPCContext& x = k ? b : a;
        SetReg(x.v1, q0);
        asm volatile("" ::: "memory");
        if (k) ufc3::nf_slerp::Run(x, g_base); else orig_sub_8238EAE8(x, g_base);
      }
      ns[k] = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / kN;
    }
    std::printf("bench: original %.1f ns, native %.1f ns per call (%.2fx)\n", ns[0], ns[1], ns[0] / ns[1]);
  }
  return other || fp_bad || mem_bad ? 1 : 0;
}
