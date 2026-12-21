// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_8312E900 (+ the copy sub_830D47F8 it
// calls) as the game compiles them (orig_mat6_inv.inc, the generated C++) vs ufc3::nf_mat6_inv::Run, on random 6x6 matrices:
// mostly spatial-inertia-like ones (symmetric positive definite, masses and inertias of a body part), some plain random ones,
// near-singular ones, and odd words (zeros, denormals, NaN, sNaN, inf) in the entries, the carried 4th lane and the constant.
// Usage: equiv_mat6_inv [cases] [seed]   (prints the mismatches, a per-region histogram and the time of each version)
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

#include "nf/mat6_inv.h"

#include "orig_mat6_inv.inc"

namespace rex::runtime {
PPCFunc* ResolveIndirectFunction(uint32_t a) {
  std::printf("unresolved indirect call %08X\n", a);
  std::abort();
}
}  // namespace rex::runtime

namespace {
uint8_t* g_base;
std::mt19937_64 rng;
constexpr uint32_t W = 0x40000000;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutF(uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
float Bits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
float Special() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0x4F000000, 0xCF000000, 0x7F800000, 0x00800000, 0x80800000, 0x00400000};
  return Bits(b[R() % 14]);
}

// The 6x6 matrix m (row-major) into the 12-vector layout at a: vector 6h + 3b + q = row 3b + q, columns 3h .. 3h + 2.
void PutMatrix(uint32_t a, const double m[6][6], int odd) {
  for (int h = 0; h < 2; ++h)
    for (int r = 0; r < 6; ++r) {
      const uint32_t v = a + 16 * (6 * h + r);
      for (int l = 0; l < 3; ++l) PutF(v + 4 * l, float(m[r][3 * h + l]));
      PutF(v + 12, R() % 2 ? 0.f : float(U(-10, 10)));
    }
  for (int k = 0; k < odd; ++k) PutF(a + 4 * uint32_t(R() % 48), Special());
}

void Matrix(double (&m)[6][6]) {
  const int kind = int(R() % 16);
  if (kind < 10) {
    // A body part: mass mu, inertia I (SPD 3x3), offset c: [[I + mu [c]x[c]x^T, mu [c]x], [mu [c]x^T, mu 1]], sometimes
    // with the blocks swapped, scaled, or with a small asymmetric noise.
    const double mu = std::exp(U(std::log(0.05), std::log(120.0)));
    double L[3][3], I[3][3], c[3], X[3][3];
    for (auto& r : L) for (auto& x : r) x = U(-0.3, 0.3);
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) {
      I[i][j] = (i == j ? mu * U(0.002, 0.2) : 0);
      for (int k = 0; k < 3; ++k) I[i][j] += mu * L[i][k] * L[j][k];
    }
    for (auto& x : c) x = R() % 4 ? U(-0.5, 0.5) : 0;
    X[0][0] = X[1][1] = X[2][2] = 0;
    X[0][1] = -c[2]; X[0][2] = c[1]; X[1][0] = c[2]; X[1][2] = -c[0]; X[2][0] = -c[1]; X[2][1] = c[0];
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) {
      double s = 0;
      for (int k = 0; k < 3; ++k) s += X[i][k] * X[j][k];
      m[i][j] = I[i][j] + mu * s;
      m[i][3 + j] = mu * X[i][j];
      m[3 + i][j] = mu * X[j][i];
      m[3 + i][3 + j] = i == j ? mu : 0;
    }
    if (kind == 9) for (auto& r : m) for (auto& x : r) x += U(-1e-3, 1e-3) * mu;
    if (kind == 8) {
      double t[6][6];
      for (int i = 0; i < 6; ++i) for (int j = 0; j < 6; ++j) t[i][j] = m[(i + 3) % 6][(j + 3) % 6];
      std::memcpy(m, t, sizeof t);
    }
  } else if (kind < 13) {
    for (int i = 0; i < 6; ++i) for (int j = 0; j < 6; ++j) m[i][j] = U(-2, 2) + (i == j ? (R() % 2 ? 4 : 0) : 0);
  } else if (kind < 15) {
    // Near singular: a rank-deficient part plus a tiny diagonal.
    double v[6][2];
    for (auto& r : v) for (auto& x : r) x = U(-1, 1);
    const double eps = std::pow(10.0, -double(R() % 40));
    for (int i = 0; i < 6; ++i) for (int j = 0; j < 6; ++j) m[i][j] = v[i][0] * v[j][0] + v[i][1] * v[j][1] + (i == j ? eps : 0);
  } else {
    // Tiny / huge scales (denormal and overflow territory).
    const double s = std::pow(2.0, double(int(R() % 260) - 130));
    for (int i = 0; i < 6; ++i) for (int j = 0; j < 6; ++j) m[i][j] = (U(-1, 1) + (i == j ? 3 : 0)) * s;
  }
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 40000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  namespace N = ufc3::nf_mat6_inv;
  constexpr uint32_t kSize = 0x4000, kStack = 0x50010000, kIn = W + 0x1000, kOut = W + 0x2000;
  static uint8_t start[kSize], out_orig[kSize];
  static long hist[2][2];
  long bad = 0, fp_bad = 0, odd_c = 0, aliased = 0, refused = 0;
  uint64_t ns_orig = 0, ns_native = 0;
  for (long c = 0; c < cases; ++c) {
    const bool oddc = R() % 32 == 0;
    odd_c += oddc;
    PutF(N::kOne, oddc ? (R() % 2 ? Special() : float(U(-3, 3))) : 1.f);
    if (c == 0) for (uint32_t i = 0; i < kSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
    for (uint32_t i = kOut; i < kOut + 256; i += 8) { const uint64_t v = R(); std::memcpy(g_base + i, &v, 8); }
    double m[6][6];
    Matrix(m);
    const int odd = R() % 8 == 0 ? int(1 + R() % 4) : 0;
    const bool alias = R() % 16 == 0;
    aliased += alias;
    const uint32_t in = alias ? kOut : kIn + 4 * uint32_t(R() % 4 == 0 ? R() % 4 : 0);
    PutMatrix(in & ~15u, m, odd);
    PPCContext a{};
    a.r1.u64 = kStack;
    a.r3.u64 = kOut;
    a.r4.u64 = in;
    PPCContext b = a;
    std::memcpy(start, g_base + W, kSize);
    const bool flush = R() & 1;
    a.fpscr.InitHost();  // the host word itself (the conditional forms trust the cached csr)
    if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
    auto t0 = std::chrono::steady_clock::now();
    orig_sub_8312E900(a, g_base);
    auto t1 = std::chrono::steady_clock::now();
    const uint32_t fp_a = a.fpscr.getcsr();
    std::memcpy(out_orig, g_base + W, kSize);
    std::memcpy(g_base + W, start, kSize);
    b.fpscr.InitHost();
    if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
    auto t2 = std::chrono::steady_clock::now();
    if (!N::Run(b, g_base)) ++refused;
    auto t3 = std::chrono::steady_clock::now();
    ns_orig += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
    ns_native += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(t3 - t2).count());
    const uint32_t fp_b = b.fpscr.getcsr();
    if (std::memcmp(out_orig, g_base + W, kSize) != 0) {
      ++bad;
      int shown = 0;
      for (uint32_t off = 0; off < kSize; off += 4) {
        uint32_t ow, nw;
        std::memcpy(&ow, out_orig + off, 4);
        std::memcpy(&nw, g_base + W + off, 4);
        if (ow == nw) continue;
        ow = __builtin_bswap32(ow);
        nw = __builtin_bswap32(nw);
        const bool nan2 = (ow & 0x7F800000) == 0x7F800000 && (ow & 0x7FFFFF) && (nw & 0x7F800000) == 0x7F800000 && (nw & 0x7FFFFF);
        const uint32_t ga = W + off;
        ++hist[nan2][ga >= kOut && ga < kOut + 192 ? 0 : 1];
        if (!nan2 && bad <= 8 && shown++ < 3)
          std::printf("MISMATCH case %ld: %08X orig %08X native %08X; odd %d alias %d in %08X c %08X\n", c, ga, ow, nw, odd, alias,
                      in, __builtin_bswap32(*(uint32_t*)(g_base + N::kOne)));
      }
    }
    if ((fp_a ^ fp_b) & decltype(a.fpscr)::GuestMask) ++fp_bad;
  }
  std::printf("mat6_inv: %ld cases (%ld odd constant, %ld aliased, %ld refused), %ld mismatching, %ld FP-mode mismatches\n", cases,
              odd_c, aliased, refused, bad, fp_bad);
  for (int k = 0; k < 2; ++k) std::printf("%s words: out %ld, other %ld\n", k ? "NaN/NaN" : "other  ", hist[k][0], hist[k][1]);
  std::printf("time: original %.0f ns/call, native %.0f ns/call (%.2fx)\n", double(ns_orig) / cases, double(ns_native) / cases,
              double(ns_orig) / double(ns_native ? ns_native : 1));
  return hist[0][0] || hist[0][1] || fp_bad || refused ? 1 : 0;
}
