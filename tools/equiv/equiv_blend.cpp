// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_822376C8 (+ sub_82235F58 and the slerp
// sub_827A4488 / sub_8238EAE8 it calls) as the game compiles them (orig_blend.inc, the generated C++) vs ufc3::nf_anim_blend::Run,
// on random clips blended into random output matrices.
// Usage: equiv_blend [cases] [seed]
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

#include "nf/anim_blend.h"

#include "orig_blend.inc"

namespace {
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutF(uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
void PutU16(uint32_t a, uint16_t u) { u = __builtin_bswap16(u); std::memcpy(g_base + a, &u, 2); }
float Bits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
float SmallSpecial() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x00000001, 0x80000001, 0x007FFFFF, 0x3C000000};
  return Bits(b[R() % 7]);
}
float Special() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0x4F000000, 0xCF000000, 0x7F800000};
  return Bits(b[R() % 11]);
}
// A random rotation (from a random unit quaternion) with a random translation, sometimes with odd values.
void PutMatrix(uint32_t a) {
  if (R() % 16 == 0) {
    for (uint32_t e = 0; e < 16; ++e) PutF(a + 4 * e, R() % 3 ? float(U(-2, 2)) : Special());
    return;
  }
  double q[4], n = 0;
  for (double& v : q) { v = U(-1, 1); n += v * v; }
  n = std::sqrt(n);
  for (double& v : q) v /= n;
  const double x = q[0], y = q[1], z = q[2], w = q[3];
  const double m[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)},
                          {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)},
                          {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)}};
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) PutF(a + 16 * r + 4 * c, float(m[r][c]));
    PutF(a + 16 * r + 12, 0.f);
  }
  for (int c = 0; c < 3; ++c) PutF(a + 48 + 4 * c, R() % 12 ? float(U(-100, 100)) : Special());
  PutF(a + 60, R() % 8 ? 1.f : Special());
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  using namespace ufc3::nf_anim_sample;
  namespace E = ufc3::nf_euler_mat4;
  namespace B = ufc3::nf_anim_blend;
  constexpr uint32_t W = 0x40000000, kSize = 0x90000, kStack = 0x50010000;
  static uint8_t start[kSize], out_orig[kSize];
  for (uint32_t i = 0; i < 16384; ++i) PutF(E::kTable + 4 * i, float(std::sin(i * 6.283185307179586 / 65536.0)));
  static long hist[4][17];
  long bad = 0, fp_bad = 0, path_b = 0, early = 0, fallback = 0;
  for (long c = 0; c < cases; ++c) {
    // The slerp's constants (0x8200xxxx / 0x8202xxxx, not known offline): plausible floats, renewed now and then.
    if (c % 256 == 0)
      for (uint32_t a = 0x82000000; a < 0x82030000; a += 4) PutF(a, R() % 4 ? float(U(-2, 2)) : float(U(0, 1)));
    PutF(E::kScale, float(65536.0 / 6.283185307179586));
    if (c == 0) for (uint32_t i = 0; i < kSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
    for (uint32_t base_r : {0x1000u, 0x20000u, 0x30000u, 0x40000u, 0x50000u, 0x70000u})
      for (uint32_t i = 0; i < 0x2800; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + base_r + i, &v, 8); }
    const bool odd = R() % 8 == 0;
    PutF(kK28, odd && (R() & 1) ? SmallSpecial() : float(U(-0.05, 0.05)));
    PutF(kK27, odd && (R() & 1) ? SmallSpecial() : float(U(-0.05, 0.05)));
    PutF(kK26, odd ? Special() : float(U(-2, 2)));
    PutF(kK25, odd ? Special() : float(U(-2, 2)));
    const float hi = float(U(0.5, 4.0));
    PutF(kK30, hi);
    PutF(kK29, R() % 4 ? -hi : float(U(-4.0, -0.5)));
    PutF(kK31, float(U(1.0, 8.0)));
    PutF(B::kHalf, odd && (R() & 1) ? Special() : 0.5f);
    PutF(B::kTwo, odd && (R() & 1) ? Special() : 2.f);
    PutF(E::kZero, odd && (R() & 1) ? Special() : 0.f);
    PutF(E::kOne, odd && (R() & 1) ? Special() : 1.f);
    // The next-axis tables: the usual 1 2 0, sometimes other values in 0..2, rarely a word the native version refuses.
    for (uint32_t t = 0; t < 4; ++t)
      for (uint32_t e = 0; e < 3; ++e)
        PutU32(B::kTables + 12 * t + 4 * e, R() % 8 ? (e + 1) % 3 : uint32_t(R() % 3));
    if (R() % 64 == 0) PutU32(B::kTables + 4 * uint32_t(R() % 12), 3 + uint32_t(R() % 4));
    // The clip.
    const uint32_t C = W + 0x1000;
    const int32_t frames = R() % 16 == 0 ? int32_t(R() % 3) - 1 : int32_t(1 + R() % 64);
    PutU32(C + 728, uint32_t(frames));
    PutF(C + 744, R() % 10 == 0 ? Special() : float(U(0, 40)));
    const int32_t n = R() % 16 == 0 ? int32_t(R() % 2) - 1 : int32_t(1 + R() % 24);
    PutU32(C + 736, uint32_t(n));
    PutU32(C + 700, W + 0x20000 + 16 * uint32_t(R() % 64));
    PutU32(C + 704, W + 0x30000 + 16 * uint32_t(R() % 64));
    PutU32(C + 716, W + 0x40000 + uint32_t(R() % 256));
    PutU32(C + 732, uint32_t(R() % 65));
    for (uint32_t b = 0; b < 48; ++b) {
      g_base[C + 2 * b] = uint8_t(R() % 3);
      g_base[C + 2 * b + 1] = uint8_t(R() % 3);
      PutU16(C + 500 + 4 * b, uint16_t(int16_t(int32_t(R() % 464) - 64)));
      PutU16(C + 502 + 4 * b, uint16_t(int16_t(int32_t(R() % 464) - 64)));
    }
    for (uint32_t i = 0; i < 64 * 80; i += 4) PutF(W + 0x60000 + i, R() % 64 ? float(U(-100, 100)) : Special());
    // Arguments and the output matrices it blends into.
    PPCContext a{};
    a.r1.u64 = kStack;
    a.r3.u64 = C;
    a.f1.f64 = R() % 12 == 0 ? double(Special()) : double(float(U(-2, 10)));
    a.f2.f64 = R() % 12 == 0 ? double(Special()) : R() % 4 ? U(0, 1) : double(float(U(0, 1)));
    a.r5.u64 = W + 0x80000 + 4 * uint32_t(R() % 16);
    for (uint32_t m = 0; m < 26; ++m) PutMatrix(a.r5.u32 + 64 * m);
    a.r7.u64 = W + 0x60000;
    if (R() & 1) {
      ++path_b;
      a.r6.u64 = uint32_t(R() % 16 == 0 ? int32_t(R() % 2) - 1 : int32_t(1 + R() % 24));
      a.r8.u64 = W + 0x70000;
      for (uint32_t j = 0; j < 32; ++j) PutU32(W + 0x70000 + 4 * j, uint32_t(int32_t(R() % 28) - 2));
    } else {
      a.r6.u64 = uint32_t(R());
      a.r8.u64 = 0;
    }
    if (frames <= 0) ++early;
    PPCContext b = a;
    const uint32_t out0 = a.r5.u32;
    std::memcpy(start, g_base + W, kSize);
    const bool flush = R() & 1;
    a.fpscr.InitHost();  // the host word itself (the conditional forms trust the cached csr)
    if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
    orig_sub_822376C8(a, g_base);
    const uint32_t fp_a = a.fpscr.csr;
    std::memcpy(out_orig, g_base + W, kSize);
    std::memcpy(g_base + W, start, kSize);
    b.fpscr.InitHost();  // the host word itself (the conditional forms trust the cached csr)
    if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
    if (!B::Run(b, g_base)) {
      ++fallback;
      orig_sub_822376C8(b, g_base);
    }
    const uint32_t fp_b = b.fpscr.csr;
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
        const int32_t rel = int32_t(W + off - out0);
        ++hist[nan2 + 2 * (b.r8.u32 != 0)][rel >= 0 && rel < 64 * 26 ? (rel % 64) / 4 : 16];
        static int other_shown = 0;
        if (!nan2 && other_shown < 14) { ++other_shown;
          std::printf("OTHER case %ld: matrix %d word %d orig %08X native %08X path %s f2 %a\n", c, rel / 64, (rel % 64) / 4, ow, nw,
                      b.r8.u32 ? "B" : "A", b.f2.f64); }
        if (bad <= 4 && shown++ < 2)
          std::printf("MISMATCH case %ld: matrix %d word %d orig %08X native %08X; path %s\n", c, rel / 64, (rel % 64) / 4, ow,
                      nw, b.r8.u32 ? "B" : "A");
      }
    }
    if ((fp_a ^ fp_b) & decltype(a.fpscr)::GuestMask) ++fp_bad;
  }
  std::printf("anim_blend: %ld cases (%ld path B, %ld early return, %ld fallback), %ld mismatching, %ld FP-mode mismatches\n", cases,
              path_b, early, fallback, bad, fp_bad);
  for (int k = 0; k < 4; ++k) {
    std::printf("%s %s by word:", k & 2 ? "B" : "A", k & 1 ? "NaN/NaN" : "other  ");
    for (int w = 0; w < 17; ++w) std::printf(" %ld", hist[k][w]);
    std::printf("\n");
  }
  // NaN against NaN with other payload bits: the generated original's compiler commuted some operands in path B only (its
  // two paths are the same instructions); both are NaN, and the Xbox's own payload rules are neither's.
  long other = 0;
  for (int k = 0; k < 4; k += 1) if (!(k & 1)) for (long v : hist[k]) other += v;
  std::printf("words differing other than NaN vs NaN: %ld\n", other);
  return other || fp_bad ? 1 : 0;
}
