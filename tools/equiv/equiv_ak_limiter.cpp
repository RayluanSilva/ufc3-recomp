// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_82FA6AE0 (the Wwise 5.1 look-ahead peak
// limiter) as the game compiles it (orig_ak_limiter.inc, the generated C++) vs ufc3::nf_ak_limiter::Run, on random limiter
// states and audio-like buffers (sines / noise in [-1, 1] and louder, silence, denormal tails, specials), separate, in-place and
// crossed output buffers, random delay / window lengths and positions (wrapping, out of range, specials) and constants.
// Also checks that every byte the original changes lies in the ranges Spec::Writes declares before the call.
// Usage: equiv_ak_limiter [cases] [seed] [real|x] [debug case]   (real: no specials anywhere, for a timing closer to the game's;
// debug case: for that case, the first sample count at which the two differ and the words that differ)
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

#include "nf/ak_limiter.h"

#include "orig_ak_limiter.inc"

namespace {
uint8_t* g_base;
std::mt19937_64 rng;
bool g_real = false;
long g_debug_case = -1;
constexpr uint32_t W = 0x40000000;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutF(uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
float Bits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
float Special() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0xFFC00001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0xBF800000, 0x7F800000, 0xFF800000, 0x4F000000, 0x7F7FFFFF};
  return Bits(b[R() % 14]);
}
float Val() { return g_real || R() % 48 ? float(U(-1, 1)) : Special(); }
// A small integer as the float the limiter keeps (sometimes fractional, negative zero or a special that converts boundedly).
float Pos(int lo, int hi) {
  const int v = lo + int(R() % uint64_t(hi - lo + 1));
  switch (g_real ? 23 : R() % 24) {
    case 0: return Bits(0x7FC00000);         // NaN -> 0x80000000
    case 1: return Bits(0xFF800000);         // -inf -> 0x80000000
    case 2: return float(v) + float(U(0, 0.999));
    case 3: return -0.f;
    default: return float(v);
  }
}
// One channel of audio-like input.
void Audio(uint32_t a, uint32_t n) {
  const int kind = int(R() % 8);
  const double amp = R() % 3 ? U(0, 1) : U(1, 6), f = U(0.001, 0.4), ph = U(0, 6.3);
  float tail = float(U(1e-37, 1e-35));
  for (uint32_t i = 0; i < n; ++i) {
    float v;
    switch (kind) {
      case 0: v = 0.f; break;
      case 1: v = tail; tail *= 0.5f; break;  // a denormal tail
      case 2: v = float(U(-amp, amp)); break;
      default: v = float(amp * std::sin(ph + f * i)); break;
    }
    if (!g_real && R() % 512 == 0) v = Special();
    PutF(a + 4 * i, v);
  }
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_real = argc > 3 && std::strcmp(argv[3], "real") == 0;
  g_debug_case = argc > 4 ? atol(argv[4]) : -1;
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  namespace A = ufc3::nf_ak_limiter;
  constexpr uint32_t kSize = 0x40000, kStack = 0x50010000;
  static uint8_t start[kSize], out_orig[kSize];
  static long hist[2][3];
  long rerolled = 0, bad = 0, fp_bad = 0, outside = 0, overflow = 0, empty = 0, inplace = 0, crossed = 0, samples = 0;
  double ns_orig = 0, ns_native = 0;
  for (long c = 0; c < cases; ++c) {
    const bool odd = !g_real && R() % 8 == 0;
    // The constants (guest .rdata / .data, not known offline): plausible values, sometimes specials.
    PutF(A::kK0, odd && (R() & 1) ? Special() : float(U(0.3, 1.2)));
    PutF(A::kK13, odd && (R() & 1) ? Special() : float(U(-1.2, -0.3)));
    PutF(A::kK7, odd && (R() & 1) ? Special() : float(U(0.25, 4)));
    PutF(A::kK6, odd && (R() & 1) ? Special() : 0.f);
    PutF(A::kK5, odd && (R() & 1) ? Special() : float(U(0.5, 2.5)));
    PutF(A::kK4, odd && (R() & 1) ? Special() : float(U(1, 60)));
    if (c == 0) for (uint32_t i = 0; i < kSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
    // The limiter's state: random floats, then the fields it reads as integers.
    const uint32_t S = W + 0x1000;
    for (uint32_t a = S; a < S + 0xC000; a += 4) PutF(a, Val());
    const int len_l = R() % 16 == 0 ? int(R() % 6) - 1 : int(1 + R() % (R() % 4 ? 128 : 600));
    const int len_m = R() % 16 == 0 ? int(R() % 4) - 1 : int(1 + R() % 96);
    PutF(S + 24, Pos(len_l, len_l));
    PutF(S + 68, Pos(len_m, len_m));
    PutF(S + 28, Pos(44, 600));
    PutF(S + 32, Pos(0, 1500));
    PutF(S + 64, Pos(0, 1500));
    PutF(S + 5112, Pos(-3, len_l + 3));
    PutF(S + 72, Pos(-3, len_m + 3));
    PutF(S + 5144, Pos(-2, 40));
    PutF(S + 44, Pos(0, 40));
    for (uint32_t o = 36; o <= 60; o += 4) if (o != 44) PutF(S + o, R() % 3 ? float(U(0, 1)) : Val());
    for (uint32_t i = 0; i < 128; ++i) PutF(S + 5164 + 4 * i, g_real || R() % 64 ? float(U(0, 1)) : Special());
    // Arguments: six inputs, six outputs (separate, in place or crossed), the count.
    const uint32_t n = R() % 24 == 0 ? 0 : uint32_t(1 + R() % (R() % 8 ? 256 : 1024));
    // A delay row that sweeps over S+24 (the delay length, reread every sample) lets the limiter rewrite its own length, and the
    // next sample's row addresses go anywhere in the 4 GB; the original's stores there outlive the memory restore between the
    // two runs (only the window is restored) and the native run reads them back. Such cases get a plain delay base instead.
    {
      auto fi = [&](uint32_t o) { uint32_t u; std::memcpy(&u, g_base + S + o, 4); u = __builtin_bswap32(u); float f; std::memcpy(&f, &u, 4);
                                  return A::Ctiwz(double(f)); };
      const uint32_t l = fi(24), db = fi(28);
      uint32_t pp = fi(5112);
      bool hit = false;
      for (uint32_t i = 0; i < n && !hit; ++i, pp = A::Wrap(pp, l))
        for (uint32_t k = 0; k < 3; ++k) hit |= ((db + pp + k * (l + 1)) & 0x3FFFFFFFu) == 6;
      if (hit) { PutF(S + 28, float(44 + R() % 556)); ++rerolled; }
    }
    samples += n;
    empty += n == 0;
    uint32_t in[6], out[6];
    const int mode = int(R() % 6);
    inplace += mode == 0;
    crossed += mode == 1;
    for (int k = 0; k < 6; ++k) {
      in[k] = W + 0x10000 + 0x1000 * uint32_t(k);
      out[k] = mode == 0 ? in[k] : mode == 1 ? in[(k + 1) % 6] : W + 0x18000 + 0x1000 * uint32_t(k);
      Audio(in[k], 1024);
      for (uint32_t i = 0; i < 1024; ++i) PutF(out[k] + 4 * i, mode >= 2 ? Val() : 0.f);
      if (mode < 2) Audio(in[k], 1024);
    }
    PPCContext a{};
    a.r1.u64 = kStack;
    a.r3.u64 = S;
    a.r4.u64 = in[0], a.r5.u64 = in[1], a.r6.u64 = in[2], a.r7.u64 = in[3], a.r8.u64 = in[4], a.r9.u64 = in[5];
    a.r10.u64 = out[0];
    PutU32(kStack + 84, out[1]);
    PutU32(kStack + 92, out[2]);
    PutU32(kStack + 100, out[3]);
    PutU32(kStack + 108, out[4]);
    PutU32(kStack + 116, out[5]);
    PutU32(kStack + 124, n);
    if (c == g_debug_case) {  // debug: the first sample count at which the two differ, and the words that differ then
      std::memcpy(start, g_base + W, kSize);
      for (uint32_t k = 1; k <= n; ++k) {
        PutU32(kStack + 124, k);
        std::memcpy(g_base + W, start, kSize);
        PPCContext x = a; orig_sub_82FA6AE0(x, g_base);
        std::memcpy(out_orig, g_base + W, kSize);
        std::memcpy(g_base + W, start, kSize);
        PPCContext y = a; A::Run(y, g_base);
        if (std::memcmp(out_orig, g_base + W, kSize) == 0) continue;
        std::printf("DEBUG case %ld: first difference at n = %u\n", c, k);
        for (uint32_t off = 0; off < kSize; off += 4) {
          uint32_t ow, nw;
          std::memcpy(&ow, out_orig + off, 4); std::memcpy(&nw, g_base + W + off, 4);
          if (ow != nw) std::printf("  S%+d orig %08X native %08X\n", int(W + off - S), __builtin_bswap32(ow), __builtin_bswap32(nw));
        }
        break;
      }
      std::memcpy(g_base + W, start, kSize);
      PutU32(kStack + 124, n);
    }
    PPCContext b = a;
    ufc3::native_fn::Ranges ranges;
    A::Spec::Writes(a, g_base, ranges);
    overflow += ranges.overflow;
    std::memcpy(start, g_base + W, kSize);
    const bool flush = R() & 1;
    if (flush) a.fpscr.enableFlushMode(); else a.fpscr.disableFlushMode();
    auto t0 = std::chrono::steady_clock::now();
    orig_sub_82FA6AE0(a, g_base);
    auto t1 = std::chrono::steady_clock::now();
    ns_orig += std::chrono::duration<double, std::nano>(t1 - t0).count();
    const uint32_t fp_a = a.fpscr.csr;
    std::memcpy(out_orig, g_base + W, kSize);
    std::memcpy(g_base + W, start, kSize);
    if (flush) b.fpscr.enableFlushMode(); else b.fpscr.disableFlushMode();
    t0 = std::chrono::steady_clock::now();
    A::Run(b, g_base);
    t1 = std::chrono::steady_clock::now();
    ns_native += std::chrono::duration<double, std::nano>(t1 - t0).count();
    const uint32_t fp_b = b.fpscr.csr;
    // Every byte the original changed must be declared.
    if (!ranges.overflow) {
      for (uint32_t off = 0; off < kSize; ++off) {
        if (start[off] == out_orig[off]) continue;
        const uint32_t ga = W + off;
        bool in_range = false;
        for (int r = 0; r < ranges.n && !in_range; ++r) in_range = ga - ranges.r[r].addr < ranges.r[r].size;
        if (!in_range) {
          if (outside++ < 4) std::printf("OUTSIDE case %ld: %08X changed, not declared (n %u, L %d, M %d)\n", c, ga, n, len_l, len_m);
          break;
        }
      }
    }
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
        const int region = ga >= W + 0x10000 && ga < W + 0x20000 ? 1 : ga >= S && ga < S + 0xC000 ? 0 : 2;
        ++hist[nan2][region];
        static int shown_total = 0;
        if (!nan2 && shown_total < 12 && shown++ < 3 && ++shown_total)
          std::printf("MISMATCH case %ld: %08X (S+%d) orig %08X native %08X; n %u L %d M %d mode %d\n", c, ga, int(ga - S), ow, nw, n,
                      len_l, len_m, mode);
        if (!nan2 && shown == 1 && shown_total <= 12) {
          auto fld = [&](uint32_t o) { uint32_t u; std::memcpy(&u, start + (S - W) + o, 4); u = __builtin_bswap32(u); float f; std::memcpy(&f, &u, 4); return int32_t(A::Ctiwz(double(f))); };
          std::printf("  fields: hold %d p %d w %d M %d L %d q %d db %d pb %d reload %d; k6 %08X\n", fld(5144), fld(5112), fld(64), fld(68),
                      fld(24), fld(72), fld(28), fld(32), fld(44), __builtin_bswap32(*(uint32_t*)(g_base + A::kK6)));
        }
      }
    }
    if ((fp_a ^ fp_b) & decltype(a.fpscr)::GuestMask) ++fp_bad;
  }
  std::printf("ak_limiter: %ld cases (%ld samples, %ld empty, %ld in place, %ld crossed, %ld overflow), %ld mismatching, "
              "%ld FP-mode mismatches, %ld undeclared writes, %ld delay bases replaced; time orig %.1f ms native %.1f ms (x%.2f)\n",
              cases, samples, empty, inplace, crossed, overflow, bad, fp_bad, outside, rerolled, ns_orig / 1e6, ns_native / 1e6,
              ns_orig / (ns_native > 0 ? ns_native : 1));
  for (int k = 0; k < 2; ++k)
    std::printf("%s words: state %ld, audio buffers %ld, other %ld\n", k ? "NaN/NaN" : "other  ", hist[k][0], hist[k][1], hist[k][2]);
  return hist[0][0] || hist[0][1] || hist[0][2] || fp_bad || outside ? 1 : 0;
}
