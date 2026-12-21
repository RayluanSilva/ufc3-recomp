// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_82DD72A0 (spring link force) and
// sub_82DD8228 (spring grid setup) as the game compiles them (orig_spring_grid.inc, the generated C++) vs
// ufc3::nf_spring_grid::RunLink / RunSetup, on random grids, nodes, parameters and constants (specials sometimes).
// Usage: equiv_spring_grid [cases] [seed]
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

#include "nf/spring_grid.h"

#include "orig_spring_grid.inc"

extern "C" void __imp__sub_82DD72A0(PPCContext& ctx, uint8_t* base) { orig_sub_82DD72A0(ctx, base); }
extern "C" void __imp__sub_82DD8228(PPCContext& ctx, uint8_t* base) { orig_sub_82DD8228(ctx, base); }

namespace {
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
float Bits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
void PutF(uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); PutU32(a, u); }
float Special() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0x4F000000, 0xCF000000, 0x7F800000, 0xFF800000, 0x00800000, 0x7F7FFFFF};
  return Bits(b[R() % 14]);
}
float Val(double lo, double hi, int special_in) { return R() % special_in == 0 ? Special() : float(U(lo, hi)); }

constexpr uint32_t W = 0x40000000, kSize = 0x40000, kStack = W + 0x30000;
uint8_t start[kSize], out_orig[kSize];
long hist[2][2];  // [function][NaN/NaN]

void PutConstants(bool odd) {
  namespace S = ufc3::nf_spring_grid;
  PutF(S::kZero, odd && R() % 3 == 0 ? Special() : 0.f);
  PutF(S::kOne, odd && R() % 3 == 0 ? Special() : 1.f);
  PutF(S::kSub, Val(-1, 1, odd ? 3 : 1000));
  PutF(S::kKind, Val(0, 2, odd ? 3 : 1000));
  static const int32_t tab[8] = {1, 0, 0, 1, 1, 1, -1, 1};
  for (uint32_t i = 0; i < 8; ++i) PutU32(S::kTab + 4 * i, uint32_t(odd && R() % 4 == 0 ? int32_t(R() % 5) - 2 : tab[i]));
  for (uint32_t off = 5480; off < 5660; off += 4) PutF(S::kPar + off, Val(0, 1.5, odd ? 4 : 200));
}

// Compare the whole region but the dead stack; returns true if any word differs.
bool Compare(int which, long cs, uint32_t sp) {
  bool any = false;
  for (uint32_t off = 0; off < kSize; off += 4) {
    const uint32_t addr = W + off;
    if (addr < sp && sp - addr <= 16384) continue;
    uint32_t ow, nw;
    std::memcpy(&ow, out_orig + off, 4);
    std::memcpy(&nw, g_base + addr, 4);
    if (ow == nw) continue;
    ow = __builtin_bswap32(ow);
    nw = __builtin_bswap32(nw);
    const bool nan2 = (ow & 0x7F800000) == 0x7F800000 && (ow & 0x7FFFFF) && (nw & 0x7F800000) == 0x7F800000 && (nw & 0x7FFFFF);
    ++hist[which][nan2];
    if (nan2) continue;
    any = true;
    static int shown = 0;
    if (shown < 20) {
      ++shown;
      std::printf("%s case %ld: addr %08X (+%u) orig %08X native %08X\n", which ? "SETUP" : "LINK", cs, addr, off, ow, nw);
    }
  }
  return any;
}

void FillNodes(uint32_t grid, uint32_t nodes, bool odd) {
  for (uint32_t n = 0; n < nodes; ++n) {
    const uint32_t a = grid + 256 * n;
    for (uint32_t i = 0; i < 256; i += 4) PutU32(a + i, uint32_t(R()));
    const float x = float(U(-1, 1)), y = float(U(-1, 1)), z = float(U(-1, 1));
    for (uint32_t v : {16u, 48u}) {
      const float e = R() % 4 ? float(U(-0.1, 0.1)) : 0.f;
      PutF(a + v, x + e);
      PutF(a + v + 4, R() % 8 ? y : Val(-1, 1, 2));
      PutF(a + v + 8, R() % 32 ? z + e : Special());
      PutF(a + v + 12, R() % 2 ? 1.f : Special());
    }
    for (uint32_t k = 0; k < 4; ++k) PutF(a + 144 + 4 * k, Val(0.01, 1, odd ? 4 : 64));
    PutF(a + 160, Val(0, 2, odd ? 4 : 64));
  }
}

PPCContext MakeCtx() {
  PPCContext c{};
  c.r1.u64 = kStack - (R() % 64 == 0 ? 8 : 0);
  return c;
}

template <class Orig, class Native>
bool RunPair(PPCContext a, Orig orig, Native native, uint32_t& fp_bad) {
  PPCContext b = a;
  const bool flush = R() & 1;
  std::memcpy(start, g_base + W, kSize);
  a.fpscr.InitHost();
  if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
  orig(a, g_base);
  const uint32_t fa = a.fpscr.getcsr();
  std::memcpy(out_orig, g_base + W, kSize);
  std::memcpy(g_base + W, start, kSize);
  b.fpscr.InitHost();
  if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
  native(b, g_base);
  const uint32_t fb = b.fpscr.getcsr();
  if (((fa ^ fb) | (a.fpscr.csr ^ b.fpscr.csr)) & decltype(a.fpscr)::GuestMask) ++fp_bad;
  return true;
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  namespace S = ufc3::nf_spring_grid;
  for (uint32_t i = 0; i < kSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
  long bad[2] = {}, zero_len = 0, fallback = 0, damped = 0;
  uint32_t fp_bad[2] = {};
  const uint32_t O = W + 0x100;
  for (long c = 0; c < cases; ++c) {
    const bool odd = R() % 8 == 0;
    PutConstants(odd);
    const uint32_t grid = W + 0x1000 + (R() % 16 == 0 ? 4 * uint32_t(R() % 4) : 0);
    // --- sub_82DD72A0
    {
      const uint32_t nodes = 1 + uint32_t(R() % 32);
      FillNodes(grid, nodes, odd);
      PutU32(O + 24, grid);
      PPCContext a = MakeCtx();
      a.r3.u64 = O;
      a.r5.u64 = R() % nodes;
      a.r6.u64 = R() % 16 == 0 ? a.r5.u64 : R() % nodes;
      if (a.r5.u64 == a.r6.u64) ++zero_len;
      a.r7.u64 = R() % 4;
      a.r4.u64 = R() % 8 == 0 ? grid + 256 * uint32_t(R() % nodes) + 48 + 4 * uint32_t(R() % 30)  // over a node
                               : W + 0x20000 + 4 * uint32_t(R() % 16);
      a.f1.f64 = R() % 16 == 0 ? double(Special()) : R() % 8 == 0 ? U(-1, 1) : double(float(U(-1, 1)));
      if (a.r1.u32 & 15) ++fallback;
      RunPair(a, orig_sub_82DD72A0, S::RunLink, fp_bad[0]);
      if (Compare(0, c, a.r1.u32)) ++bad[0];
    }
    // --- sub_82DD8228
    {
      int32_t w = int32_t(R() % 9), h = int32_t(R() % 9);
      if (R() % 32 == 0) w = -int32_t(R() % 3);
      if (R() % 32 == 0) h = -int32_t(R() % 3);
      const uint32_t cells = uint32_t(std::max(w, 0) * std::max(h, 0));
      int32_t count = R() % 4 == 0 ? int32_t(R() % 70) : int32_t(cells);
      if (R() % 32 == 0) count = -int32_t(R() % 3);
      const uint32_t nodes = std::max<uint32_t>(cells, uint32_t(std::max(count, 0)));
      FillNodes(grid, nodes + 1, odd);
      for (uint32_t i = 0; i < 128; i += 4) PutU32(O + i, uint32_t(R()));
      PutU32(O + 16, uint32_t(count));
      static const uint32_t kinds[] = {0, 1, 5, 2, 3};
      PutU32(O + 20, R() % 8 == 0 ? uint32_t(R() % 100) : kinds[R() % 5]);
      PutU32(O + 24, grid);
      PutU32(O + 64, uint32_t(w));
      PutU32(O + 68, uint32_t(h));
      PutF(O + 32, Val(-2, 2, 16)); PutF(O + 36, Val(-2, 2, 16)); PutF(O + 40, Val(-2, 2, 16)); PutF(O + 44, Val(-2, 2, 8));
      PutF(O + 116, Val(-1, 3, 16));
      if (R() % 2) {  // border stiffness below one more often
        for (uint32_t off : {5492u, 5496u, 5500u}) PutF(S::kPar + off, Val(0, 0.99, odd ? 6 : 100));
        ++damped;
      }
      PPCContext a = MakeCtx();
      a.r3.u64 = O;
      if (a.r1.u32 & 15) ++fallback;
      RunPair(a, orig_sub_82DD8228, S::RunSetup, fp_bad[1]);
      if (Compare(1, c, a.r1.u32)) ++bad[1];
    }
  }
  std::printf("spring_link: %ld cases (%ld zero length), %ld mismatching, %u FP-mode mismatches; NaN/NaN words %ld\n", cases,
              zero_len, bad[0], fp_bad[0], hist[0][1]);
  std::printf("spring_setup: %ld cases (%ld with low border stiffness), %ld mismatching, %u FP-mode mismatches; NaN/NaN words %ld\n",
              cases, damped, bad[1], fp_bad[1], hist[1][1]);
  std::printf("fallback (r1 not aligned): %ld\n", fallback);
  {  // speed: an 8 x 8 grid, the same input every time
    PutConstants(false);
    const uint32_t grid = W + 0x1000;
    FillNodes(grid, 64, false);
    PutU32(O + 16, 64); PutU32(O + 20, 1); PutU32(O + 24, grid); PutU32(O + 64, 8); PutU32(O + 68, 8);
    PutF(O + 116, 1.5f); PutF(O + 44, 1.f);
    for (uint32_t off : {5492u, 5496u, 5500u}) PutF(S::kPar + off, 0.5f);
    PPCContext a = MakeCtx();
    a.r1.u64 = kStack;
    a.r3.u64 = O;
    a.r4.u64 = W + 0x20000; a.r5.u64 = 3; a.r6.u64 = 4; a.r7.u64 = 1; a.f1.f64 = 0.5;
    a.fpscr.InitHost();
    const int N = 20000;
    auto time = [&](auto fn, int reps) {
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < reps; ++i) { PPCContext t = a; fn(t, g_base); }
      return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / reps;
    };
    std::printf("speed link: original %.0f ns, native %.0f ns\n", time(orig_sub_82DD72A0, N), time(S::RunLink, N));
    std::printf("speed setup 8x8: original %.0f ns, native %.0f ns\n", time(orig_sub_82DD8228, N / 10), time(S::RunSetup, N / 10));
  }
  return bad[0] || bad[1] || fp_bad[0] || fp_bad[1] ? 1 : 0;
}
