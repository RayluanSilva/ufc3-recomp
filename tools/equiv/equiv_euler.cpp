// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (runs on the phone as a plain binary, the game is not started):
// sub_82235F58 as the game compiles it (orig_sub_82235F58.inc, the generated C++) vs ufc3::nf_euler_mat4::Run,
// on random inputs; guest memory is a 4 GB anonymous mapping. Usage: equiv_euler [cases] [seed]
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <random>

#include "nf/euler_mat4.h"

#include "orig_sub_82235F58.inc"

namespace {
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }

void PutF(uint32_t a, float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  u = __builtin_bswap32(u);
  std::memcpy(g_base + a, &u, 4);
}
void PutBits(uint32_t a, uint32_t u) {
  u = __builtin_bswap32(u);
  std::memcpy(g_base + a, &u, 4);
}

constexpr double kRealK = 65536.0 / 6.283185307179586;  // angle units per radian (the likely game value)

float Special() {
  static const uint32_t bits[] = {0x00000000, 0x80000000, 0x7F800000, 0xFF800000, 0x7FC00000, 0xFFC00001, 0x7F800001,
                                  0x00000001, 0x80000001, 0x007FFFFF, 0x7F7FFFFF, 0xFF7FFFFF, 0x3F800000, 0xBF800000,
                                  0x4F000000, 0xCF000000, 0x5F000000, 0xDF000000, 0x46FFFE00, 0x47000000};
  float f;
  std::memcpy(&f, &bits[R() % (sizeof(bits) / 4)], 4);
  return f;
}
float Angle(float k) {
  switch (R() % 6) {
    case 0: return float(U(-7.0, 7.0));
    case 1: return float(U(-1e4, 1e4));
    case 2: { uint32_t u = uint32_t(R()); float f; std::memcpy(&f, &u, 4); return f; }
    case 3: return Special();
    case 4: {  // right at a table index boundary (k != 0)
      const double n = double(int64_t(R() % 300000) - 150000);
      const double e = (R() & 1) ? std::nextafter(1.0, 2.0) : std::nextafter(1.0, 0.0);
      return k != 0.f ? float(n * e / k) : 0.f;
    }
    default: return float(U(-0.001, 0.001));
  }
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 2000000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 12345);
  const bool real_only = argc > 3 && argv[3][0] == 'r';
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE,
                                      MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  using namespace ufc3::nf_euler_mat4;
  constexpr uint32_t kWin = 0x40000000, kWinSize = 0x2000, kStack = 0x50010000;
  static uint8_t start[kWinSize], out_orig[kWinSize];
  long bad = 0, fp_bad = 0, non_nan = 0;
  for (long c = 0; c < cases; ++c) {
    // Constants and table: mostly the real shape, sometimes random bits.
    const bool real = real_only || (R() % 10) < 7;
    const float k = real ? float(kRealK) : (R() & 1 ? Special() : float(U(-1e5, 1e5)));
    if (c % 4096 == 0 || !real) {
      for (uint32_t i = 0; i < 16384; ++i) {
        if (real && (real_only || (R() % 64))) PutF(kTable + 4 * i, float(std::sin(i * 6.283185307179586 / 65536.0)));
        else PutBits(kTable + 4 * i, uint32_t(R()));
      }
    }
    PutF(kScale, k);
    PutF(kZero, real ? 0.f : (R() & 1 ? Special() : float(U(-2, 2))));
    PutF(kOne, real ? 1.f : Special());
    // Inputs and output in one window; the output sometimes overlaps an input.
    for (uint32_t i = 0; i < kWinSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + kWin + i, &v, 8); }
    const uint32_t r3 = kWin + 0x400 + 4 * uint32_t(R() % 64), r4 = kWin + 0x800 + 4 * uint32_t(R() % 64);
    uint32_t r5 = kWin + 0x1000 + 4 * uint32_t(R() % 64);
    if (R() % 8 == 0) r5 = r3 - 64 + 4 * uint32_t(R() % 32);
    else if (R() % 8 == 0) r5 = r4 - 64 + 4 * uint32_t(R() % 32);
    for (int j = 0; j < 3; ++j) { PutF(r3 + 4 * j, Angle(k)); if (R() % 4) PutF(r4 + 4 * j, float(U(-500, 500))); else PutBits(r4 + 4 * j, uint32_t(R()) | (R() & 1 ? 0x7F800000u : 0)); }
    std::memcpy(start, g_base + kWin, kWinSize);
    const bool flush = R() & 1;

    PPCContext a{};
    a.r1.u64 = kStack; a.r3.u64 = r3; a.r4.u64 = r4; a.r5.u64 = r5;
    PPCContext b = a;
    a.fpscr.InitHost();  // the host word itself (the conditional forms trust the cached csr)
    if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
    orig_sub_82235F58(a, g_base);
    std::memcpy(out_orig, g_base + kWin, kWinSize);
    const uint32_t fp_a = a.fpscr.csr;

    std::memcpy(g_base + kWin, start, kWinSize);
    b.fpscr.InitHost();  // the host word itself (the conditional forms trust the cached csr)
    if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
    Run(b, g_base);
    const uint32_t fp_b = b.fpscr.csr;

    if (std::memcmp(out_orig, g_base + kWin, kWinSize) != 0) {
      for (uint32_t w = 0; w < kWinSize; w += 4) {
        uint32_t x, y;
        std::memcpy(&x, out_orig + w, 4); std::memcpy(&y, g_base + kWin + w, 4);
        x = __builtin_bswap32(x); y = __builtin_bswap32(y);
        const bool xn = (x & 0x7F800000u) == 0x7F800000u && (x & 0x7FFFFF), yn = (y & 0x7F800000u) == 0x7F800000u && (y & 0x7FFFFF);
        if (x != y && !(xn && yn)) { ++non_nan; break; }
      }
      if (++bad <= 8) {
        uint32_t off = 0;
        while (out_orig[off] == g_base[kWin + off]) ++off;
        off &= ~3u;
        uint32_t in[3];
        std::memcpy(in, start + (r3 - kWin), 12);
        std::printf("MISMATCH case %ld: first byte %08X (r5 %08X +%d) orig %08X native %08X; k %a angles %08X %08X %08X\n", c,
                    kWin + off, r5, int(kWin + off) - int(r5), __builtin_bswap32(*(uint32_t*)(out_orig + off)), __builtin_bswap32(*(uint32_t*)(g_base + kWin + off)), double(k),
                    __builtin_bswap32(in[0]), __builtin_bswap32(in[1]), __builtin_bswap32(in[2]));
      }
    }
    if ((fp_a ^ fp_b) & decltype(a.fpscr)::GuestMask) ++fp_bad;
  }
  std::printf("euler_mat4: %ld cases, %ld mismatching (%ld not NaN vs NaN), %ld FP-mode mismatches\n", cases, bad, non_nan, fp_bad);
  return non_nan || fp_bad ? 1 : 0;
}
