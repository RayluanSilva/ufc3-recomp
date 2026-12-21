// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_82236550 (+ the sub_82235F58 it calls)
// as the game compiles them (orig_anim.inc, the generated C++) vs ufc3::nf_anim_sample::Run, on random clips.
// Usage: equiv_anim [cases] [seed]
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

#include "nf/anim_sample.h"

#include "orig_anim.inc"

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
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x00000001, 0x80000001, 0x007FFFFF, 0x3F800000, 0x4F000000, 0xCF000000};
  return Bits(b[R() % 9]);
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 200000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  using namespace ufc3::nf_anim_sample;
  namespace E = ufc3::nf_euler_mat4;
  constexpr uint32_t W = 0x40000000, kSize = 0x90000, kStack = 0x50010000;
  static uint8_t start[kSize], out_orig[kSize];
  // The euler table and constants: the real shape (that function is checked on its own by equiv_euler).
  for (uint32_t i = 0; i < 16384; ++i) PutF(E::kTable + 4 * i, float(std::sin(i * 6.283185307179586 / 65536.0)));
  PutF(E::kScale, float(65536.0 / 6.283185307179586)); PutF(E::kZero, 0.f); PutF(E::kOne, 1.f);
  long bad = 0, fp_bad = 0, path_b = 0, early = 0;
  for (long c = 0; c < cases; ++c) {
    if (c == 0) for (uint32_t i = 0; i < kSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
    for (uint32_t base_r : {0x1000u, 0x20000u, 0x30000u, 0x40000u, 0x50000u, 0x70000u})
      for (uint32_t i = 0; i < 0x2800; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + base_r + i, &v, 8); }
    // Constants: plausible ranges (a NaN or an infinity in the wrap bounds / period could loop forever in both versions).
    const bool odd = R() % 8 == 0;
    PutF(kK28, odd && (R() & 1) ? SmallSpecial() : float(U(-0.05, 0.05)));
    PutF(kK27, odd && (R() & 1) ? SmallSpecial() : float(U(-0.05, 0.05)));
    PutF(kK26, odd ? Special() : float(U(-2, 2)));
    PutF(kK25, odd ? Special() : float(U(-2, 2)));
    const float hi = float(U(0.5, 4.0));
    PutF(kK30, hi);
    PutF(kK29, R() % 4 ? -hi : float(U(-4.0, -0.5)));
    PutF(kK31, float(U(1.0, 8.0)));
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
      if (b < 37) PutU32(C + 8 * (b + 13), W + 0x50000 + 16 * uint32_t(R() % 512));
    }
    for (uint32_t i = 0; i < 64 * 80; i += 4) PutF(W + 0x60000 + i, float(U(-100, 100)));
    // Arguments.
    PPCContext a{};
    a.r1.u64 = kStack;
    a.r3.u64 = C;
    a.f1.f64 = R() % 12 == 0 ? double(Special()) : double(float(U(-2, 10)));
    a.r5.u64 = W + 0x80000 + 4 * uint32_t(R() % 16);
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
    std::memcpy(start, g_base + W, kSize);
    const bool flush = R() & 1;
    a.fpscr.InitHost();  // the host word itself (the conditional forms trust the cached csr)
    if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
    orig_sub_82236550(a, g_base);
    const uint32_t fp_a = a.fpscr.csr;
    std::memcpy(out_orig, g_base + W, kSize);
    std::memcpy(g_base + W, start, kSize);
    b.fpscr.InitHost();  // the host word itself (the conditional forms trust the cached csr)
    if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
    Run(b, g_base);
    const uint32_t fp_b = b.fpscr.csr;
    if (std::memcmp(out_orig, g_base + W, kSize) != 0) {
      if (++bad <= 8) {
        uint32_t off = 0;
        while (out_orig[off] == g_base[W + off]) ++off;
        std::printf("MISMATCH case %ld: byte %08X (out %08X +%d) orig %02X native %02X; frames %d n %d path %s r6 %d f1 %a\n", c,
                    W + off, b.r5.u32, int(W + off) - int(b.r5.u32), out_orig[off], g_base[W + off], frames, n,
                    b.r8.u32 ? "B" : "A", int32_t(b.r6.u32), b.f1.f64);
      }
    }
    if ((fp_a ^ fp_b) & decltype(a.fpscr)::GuestMask) ++fp_bad;
  }
  std::printf("anim_sample: %ld cases (%ld path B, %ld early return), %ld mismatching, %ld FP-mode mismatches\n", cases, path_b,
              early, bad, fp_bad);
  return bad || fp_bad ? 1 : 0;
}
