// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated originals and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_8273FC90 and sub_82371440 as the game
// compiles them (orig_small_vmx.inc) vs ufc3::nf_small_vmx::RunXform / RunConsts, on random data, counts and alignments, with
// outputs overlapping the inputs. Usage: equiv_small_vmx [cases] [seed] [speed]
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>

#include "nf/small_vmx.h"

#include "orig_small_vmx.inc"

namespace {
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
constexpr uint32_t W = 0x40000000, kSize = 0x2000, kStack = 0x50010000;
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
uint32_t Word(int special_in) {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x00800000, 0x7F7FFFFF, 0x3F800000, 0x7F800000, 0xFF800000};
  if (R() % special_in == 0) return b[R() % 12];
  if (R() % 64 == 0) return uint32_t(R());
  const float f = float(int64_t(R() % 2000001) - 1000000) / 997.f * (R() % 32 == 0 ? 1e-38f : 1.f);
  uint32_t u;
  std::memcpy(&u, &f, 4);
  return u;
}
bool NaN(uint32_t be) { return (__builtin_bswap32(be) & 0x7FFFFFFF) > 0x7F800000; }

using Fn = void (*)(PPCContext&, uint8_t*);
struct Result { long bad = 0, nan = 0, fp = 0; long hist[4] = {}; };
uint8_t start[kSize], out_orig[kSize];
void Compare(PPCContext a, Fn orig, Fn native, bool floats, Result& res) {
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
  if (((fa ^ fb) | (a.fpscr.csr ^ b.fpscr.csr)) & decltype(a.fpscr)::GuestMask) ++res.fp;
  for (uint32_t i = 0; i < kSize; i += 4) {
    uint32_t x, y;
    std::memcpy(&x, out_orig + i, 4);
    std::memcpy(&y, g_base + W + i, 4);
    if (x == y) continue;
    if (floats && NaN(x) && NaN(y)) ++res.nan;
    else ++res.bad, ++res.hist[(i / 4) & 3];
  }
}
void Speed(const char* name, PPCContext a, Fn orig, Fn native) {
  double best[2] = {1e30, 1e30};
  for (int rep = 0; rep < 7; ++rep)
    for (int w = 0; w < 2; ++w) {
      const Fn fn = w ? native : orig;
      PPCContext t = a;
      t.fpscr.InitHost();
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < 200000; ++i) {
        t.r3.u64 = a.r3.u64; t.r4.u64 = a.r4.u64; t.r5.u64 = a.r5.u64;  // the original advances them
        t.r6.u64 = a.r6.u64; t.r7.u64 = a.r7.u64;
        asm volatile("" ::: "memory");
        fn(t, g_base);
        asm volatile("" ::: "memory");
      }
      const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / 200000;
      if (ns < best[w]) best[w] = ns;
    }
  std::printf("speed %s: original %.1f ns, native %.1f ns (%.2fx)\n", name, best[0], best[1], best[0] / best[1]);
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 40000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  namespace S = ufc3::nf_small_vmx;
  Result x, k;
  long x_alias = 0, k_alias = 0;
  for (long c = 0; c < cases; ++c) {
    // Transform.
    for (uint32_t i = 0; i < kSize; i += 4) PutU32(W + i, Word(c % 4 == 0 ? 6 : 200));
    PutU32(S::kXformW, R() % 4 ? 0x3F800000u : Word(2));
    PPCContext a{};
    a.r1.u64 = kStack;
    a.r3.u64 = W + 0x200 + uint32_t(R() % 2 ? R() % 64 : 16 * (R() % 4));
    a.r4.u64 = W + 0x800 + uint32_t(R() % 2 ? R() % 64 : 16 * (R() % 4));
    a.r5.u64 = W + 0x1000 + uint32_t(R() % 2 ? R() % 64 : 16 * (R() % 4));
    a.r6.u64 = R() % 16 == 0 ? uint64_t(-int64_t(R() % 4)) : R() % 24;
    switch (R() % 8) {
      case 0: a.r4.u64 = a.r5.u64 + uint64_t(int64_t(R() % 161) - 80); ++x_alias; break;
      case 1: a.r4.u64 = a.r3.u64 + uint64_t(int64_t(R() % 161) - 80); ++x_alias; break;
      default: break;
    }
    Compare(a, orig_sub_8273FC90, S::RunXform, true, x);
    // Constants.
    for (uint32_t i = 0; i < kSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
    PPCContext d{};
    d.r1.u64 = kStack;
    d.r3.u64 = W + 8 * uint32_t(R() % 16);
    d.r4.u64 = R() % 64;
    d.r5.u64 = W + 0x1000 + uint32_t(R() % 64);
    d.r6.u64 = R() % 40;
    d.r7.u64 = R();
    switch (R() % 8) {  // source over the destination or the mask
      case 0: d.r5.u64 = S::ConstsDst(d) + uint64_t(int64_t(R() % 161) - 80); ++k_alias; break;
      case 1: d.r5.u64 = d.r3.u64 + R() % 16; d.r4.u64 = uint64_t(int64_t(-120) + int64_t(R() % 4)); ++k_alias; break;
      default: break;
    }
    Compare(d, orig_sub_82371440, S::RunConsts, false, k);
  }
  std::printf("xform_points: %ld cases (%ld overlapping), %ld non-NaN word diffs, %ld NaN/NaN, %ld FP mode diffs; by lane %ld %ld %ld %ld\n",
              cases, x_alias, x.bad, x.nan, x.fp, x.hist[0], x.hist[1], x.hist[2], x.hist[3]);
  std::printf("shader_consts: %ld cases (%ld overlapping), %ld word diffs, %ld FP mode diffs; by lane %ld %ld %ld %ld\n",
              cases, k_alias, k.bad, k.fp, k.hist[0], k.hist[1], k.hist[2], k.hist[3]);
  if (argc > 3) {
    for (uint32_t i = 0; i < kSize; i += 4) PutU32(W + i, Word(1000000));
    PutU32(S::kXformW, 0x3F800000u);
    for (int n : {4, 8, 64}) {
      PPCContext a{};
      a.r1.u64 = kStack; a.r3.u64 = W + 0x200; a.r4.u64 = W + 0x800; a.r5.u64 = W + 0x1000; a.r6.u64 = n;
      char name[32];
      std::snprintf(name, sizeof name, "xform x%d", n);
      Speed(name, a, orig_sub_8273FC90, S::RunXform);
    }
    for (int n : {1, 4, 32}) {
      PPCContext a{};
      a.r1.u64 = kStack; a.r3.u64 = W; a.r4.u64 = 0; a.r5.u64 = W + 0x1004; a.r6.u64 = n; a.r7.u64 = 1;
      char name[32];
      std::snprintf(name, sizeof name, "consts x%d", n);
      Speed(name, a, orig_sub_82371440, S::RunConsts);
    }
  }
  return x.bad || x.fp || k.bad || k.fp ? 1 : 0;
}
