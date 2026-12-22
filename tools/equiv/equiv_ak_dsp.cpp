// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated originals and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started) of nf/ak_dsp.h: sub_82F9EFB8 (the Vorbis
// inverse MDCT) and sub_82F73420 (the mono int16 resampler) as the game compiles them (orig_ak_dsp.inc, the generated C++) vs the
// native versions, on random inputs. The guest's .rdata is not known offline, so the permute controls are random (whole words
// mostly, any bytes sometimes, then with FPCR.DN as below: both sides must agree on any control), the float constants and the trigonometry table random or
// special; the nibble table is the real bit reversal, sometimes random even values.
// Compares the whole work area and the FP mode (the host word and the cached one), r3 for the resampler, and that every byte the
// original changes lies in the ranges Writes() declares.
// Half the cases run with the host's default-NaN bit (FPCR.DN) on for both sides: NaN payloads then do not depend on operand order,
// and any differing bit counts. In the others a NaN against another NaN is accepted (a byte-wise control could turn such a payload
// difference into a non-NaN one, so they get whole-word controls only).
// Result (2026-12-22): 2 x 25,000 random cases of each function (seeds 1, 2; half of them with DN): 0 mismatching words but NaN
// against NaN in the no-DN half of the MDCT, FP mode and r3 equal, every changed byte declared. Time on the phone (approximate):
// the MDCT x2.8 to x5.0 (n 256..4096), the resampler x7.6 to x8.5 (1,024 frames).
// Usage: equiv_ak_dsp [cases] [seed]          the check (each case runs both functions once)
//        equiv_ak_dsp time                    timing: the real sizes, no specials, best of several repetitions
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

#include "nf/ak_dsp.h"

#define ppc_trap(...) ((void)0)  // a step of 0: never made here (the real one logs)
#include "orig_ak_dsp.inc"

static long g_fallback;
extern "C" void __imp__sub_82F9EFB8(PPCContext& ctx, uint8_t* base) { ++g_fallback; orig_sub_82F9EFB8(ctx, base); }
extern "C" void __imp__sub_82F73420(PPCContext& ctx, uint8_t* base) { ++g_fallback; orig_sub_82F73420(ctx, base); }

namespace {
namespace N = ufc3::nf_ak_dsp;
uint8_t* g_base;
std::mt19937_64 rng;
constexpr uint32_t W = 0x40000000, kSize = 0x18000, kStack = 0x50010000;
uint8_t start[kSize], out_orig[kSize];
long hist[2][2], fp_bad[2], r3_bad, outside[2], bad[2];
bool g_dn;  // FPCR.DN on for both sides in this case
uint64_t R() { return rng(); }
void SetDn(PPCContext& c, bool on) { c.fpscr.setcsr((c.fpscr.getcsr() & ~(1u << 25)) | (on ? 1u << 25 : 0)); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutU32(uint32_t a, uint32_t u) { N::PutU32(g_base + a, u); }
void PutU16(uint32_t a, uint16_t u) { N::PutU16(g_base + a, u); }
void PutF(uint32_t a, float f) { PutU32(a, __builtin_bit_cast(uint32_t, f)); }
float Special() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0xFFC00001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0xBF800000, 0x7F800000, 0xFF800000, 0x00800000, 0x7F7FFFFF};
  return __builtin_bit_cast(float, b[R() % 14]);
}
float Tiny() { return __builtin_bit_cast(float, uint32_t(R() & 0x81FFFFFF)); }  // denormals and the smallest normals

bool IsNan(uint32_t u) { return (u & 0x7F800000) == 0x7F800000 && (u & 0x7FFFFF); }

void RunPair(PPCContext a, void (*orig)(PPCContext&, uint8_t*), void (*native)(PPCContext&, uint8_t*),
             const ufc3::native_fn::Ranges& ranges, bool check_ranges, int which, long cs) {
  PPCContext b = a;
  const bool flush = R() & 1;
  std::memcpy(start, g_base + W, kSize);
  SetDn(a, g_dn);
  a.fpscr.InitHost();
  if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
  orig(a, g_base);
  const uint32_t fa = a.fpscr.getcsr();
  a.fpscr.disableFlushModeUnconditional();
  a.fpscr.csr = fa;
  std::memcpy(out_orig, g_base + W, kSize);
  std::memcpy(g_base + W, start, kSize);
  SetDn(b, g_dn);
  b.fpscr.InitHost();
  if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
  native(b, g_base);
  const uint32_t fb = b.fpscr.getcsr(), cb = b.fpscr.csr;
  b.fpscr.disableFlushModeUnconditional();
  SetDn(b, false);
  if (((fa ^ fb) | (fa ^ cb)) & decltype(a.fpscr)::GuestMask) ++fp_bad[which];
  if (which == 1 && a.r3.u64 != b.r3.u64) ++r3_bad;
  bool any = false, out = false;
  for (uint32_t off = 0; off < kSize; off += 4) {
    uint32_t sw, ow, nw;
    std::memcpy(&sw, start + off, 4), std::memcpy(&ow, out_orig + off, 4), std::memcpy(&nw, g_base + W + off, 4);
    if (check_ranges && sw != ow)
      for (uint32_t i = off; i < off + 4; ++i) {
        if (start[i] == out_orig[i]) continue;
        bool in = false;
        for (int r = 0; r < ranges.n && !in; ++r) in = W + i - ranges.r[r].addr < ranges.r[r].size;
        out |= !in;
      }
    if (ow == nw) continue;
    ow = __builtin_bswap32(ow), nw = __builtin_bswap32(nw);
    const bool nan2 = !g_dn && IsNan(ow) && IsNan(nw);
    ++hist[which][nan2];
    if (nan2) continue;
    any = true;
    static int shown[2];
    if (shown[which]++ < 12)
      std::printf("%s case %ld (r3 %u): +%X orig %08X native %08X start %08X\n", which ? "RESAMPLE" : "IMDCT", cs, a.r3.u32, off, ow, nw,
                  __builtin_bswap32(sw));
  }
  bad[which] += any;
  outside[which] += out;
}

// The MDCT's constants and tables. kind 0: plain; 1: specials / odd controls sprinkled in.
void PutTables(int kind) {
  static const uint32_t floats[] = {0, 16, 32, 48, 64, 80, 96};
  for (uint32_t o = 0; o <= 816; o += 16) {
    bool f = false;
    for (uint32_t x : floats) f |= x == o;
    if (f) {
      for (uint32_t i = 0; i < 16; i += 4) PutF(N::kC + o + i, kind && R() % 24 == 0 ? Special() : R() & 1 ? 1.f : -1.f);
      if (o == 96) for (uint32_t i = 0; i < 16; i += 4) PutF(N::kC + o + i, 0.5f);
    } else if (kind && g_dn && R() % 32 == 0) {
      for (uint32_t i = 0; i < 16; i += 4) PutU32(N::kC + o + i, uint32_t(R()));  // any bytes
    } else {
      for (uint32_t i = 0; i < 16; i += 4) PutU32(N::kC + o + i, 0x00010203u + 0x04040404u * uint32_t(R() % 8));
    }
  }
  for (uint32_t o = 0; o < 8256 + 256; o += 4)
    PutF(N::kT + o, kind && R() % 512 == 0 ? Special() : float(std::cos(U(0, 6.3))));
  for (uint32_t i = 0; i < 16; ++i) {
    const uint32_t r = ((i & 1) << 3) | ((i & 2) << 1) | ((i & 4) >> 1) | (i >> 3);
    g_base[N::kT + 8256 + i] = uint8_t(kind && R() % 16 == 0 ? R() % 16 : r);
  }
  PutF(0x82001840u, kind && R() % 8 == 0 ? Special() : 0.5f);
}

PPCContext ImdctCase(uint32_t n, int data_kind) {
  const uint32_t d = W + 0x1000 + 16 * uint32_t(R() % 16);
  const double amp = std::exp2(U(-20, 16));
  for (uint32_t i = 0; i < n; ++i) {
    float v = float(U(-amp, amp));
    if (data_kind == 1 && R() % 64 == 0) v = Special();
    if (data_kind == 2) v = Tiny();
    if (data_kind == 3 && i > n / 8) v = 0.f;
    PutF(d + 4 * i, v);
  }
  PPCContext a{};
  a.r1.u64 = kStack;
  a.r3.u64 = n;
  a.r4.u64 = d;
  return a;
}

PPCContext ResampleCase(bool plain) {
  PPCContext a{};
  const uint32_t in = W + 0x40, ob = W + 0x80, st = W + 0xC0, data = W + 0x1000 + 2 * uint32_t(R() % 16), out = W + 0x8000 + 4 * uint32_t(R() % 8);
  PutF(N::kScale, plain || R() % 16 ? 1.f / 2147483648.f : Special());
  const uint32_t frames = plain ? 1024 : R() % 16 == 0 ? uint32_t(R() % 3) : uint32_t(R() % 1200);
  const uint32_t inoff = plain ? 0 : uint32_t(R() % 64), outoff = plain ? 0 : uint32_t(R() % 64);
  const bool loud = R() & 1;
  for (uint32_t i = 0; i < 0x5000; i += 2) PutU16(data - 2 + i, loud ? uint16_t(R()) : uint16_t(int16_t(U(-300, 300))));
  PutU32(in, data);
  PutU16(in + 14, uint16_t(frames));
  PutU32(ob, out);
  PutU16(ob + 14, uint16_t(R()));
  PutU16(st, uint16_t(R()));
  PutU32(st + 24, inoff);
  PutU32(st + 28, outoff);
  uint32_t step = uint32_t(65536 * std::exp2(U(-2, 2)));
  if (!plain && R() % 16 == 0) step = 65536;
  if (!plain && R() % 256 == 0) step = 1 + uint32_t(R() % 4096);
  uint32_t pos = uint32_t(R() & 0xFFFF);
  if (!plain && R() % 4 == 0) pos = uint32_t(R() % 0x50000);
  PutU32(st + 32, pos);
  PutU32(st + 36, step);
  a.r1.u64 = kStack;
  a.r3.u64 = in;
  a.r4.u64 = ob;
  a.r5.u64 = outoff + (plain ? 1024 : R() % 8 == 0 ? uint32_t(R() % 8) : uint32_t(R() % 1100));
  a.r6.u64 = st;
  return a;
}

double Best(const PPCContext& a, void (*fn)(PPCContext&, uint8_t*)) {
  double best = 1e30;
  for (int rep = 0; rep < 60; ++rep) {
    double ns = 0;
    for (int i = 0; i < 40; ++i) {
      std::memcpy(g_base + W, start, kSize);
      PPCContext x = a;
      x.fpscr.InitHost();
      x.fpscr.disableFlushModeUnconditional();
      const auto t0 = std::chrono::steady_clock::now();
      fn(x, g_base);
      ns += std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count();
      x.fpscr.disableFlushModeUnconditional();
    }
    best = std::min(best, ns / 40);
  }
  return best;
}
}  // namespace

int main(int argc, char** argv) {
  const bool timing = argc > 1 && std::strcmp(argv[1], "time") == 0;
  const long cases = argc > 1 && !timing ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  for (uint32_t i = 0; i < kSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
  if (timing) {
    PutTables(0);
    for (uint32_t n : {256u, 512u, 1024u, 2048u, 4096u}) {
      const PPCContext a = ImdctCase(n, 0);
      std::memcpy(start, g_base + W, kSize);
      const double o = Best(a, orig_sub_82F9EFB8), v = Best(a, N::Imdct);
      std::printf("imdct n %u: orig %.0f ns, native %.0f ns (x%.2f)\n", n, o, v, o / v);
    }
    for (int i = 0; i < 4; ++i) {
      const PPCContext a = ResampleCase(true);
      const uint32_t step = N::U32(g_base + a.r6.u32 + 36);
      std::memcpy(start, g_base + W, kSize);
      const double o = Best(a, orig_sub_82F73420), v = Best(a, N::Resample);
      std::printf("resample step %.3f: orig %.0f ns, native %.0f ns (x%.2f)\n", step / 65536.0, o, v, o / v);
    }
    return 0;
  }
  long sizes[14] = {}, fall[2] = {};
  for (long c = 0; c < cases; ++c) {
    {
      if (c % 4 == 0) {
        g_dn = R() & 1;
        PutTables(R() % 3 == 0);
      }
      const int lg = 6 + int(R() % 8);
      // The big sizes less often (time); a few calls the native version hands back (unaligned data).
      const int l = lg > 11 && R() % 4 ? 8 + 3 * int(R() & 1) : lg;
      ++sizes[l];
      PPCContext a = ImdctCase(1u << l, int(R() % 6));
      if (R() % 512 == 0) a.r4.u64 += 4;
      ufc3::native_fn::Ranges ranges;
      N::ImdctSpec::Writes(a, g_base, ranges);
      const long f = g_fallback;
      RunPair(a, orig_sub_82F9EFB8, N::Imdct, ranges, N::ImdctOk(a), 0, c);
      fall[0] += g_fallback - f;
    }
    {
      PPCContext a = ResampleCase(false);
      ufc3::native_fn::Ranges ranges;
      N::ResampleSpec::Writes(a, g_base, ranges);
      const long f = g_fallback;
      RunPair(a, orig_sub_82F73420, N::Resample, ranges, N::ResampleSpec::VerifyEligible(a, g_base), 1, c);
      fall[1] += g_fallback - f;
    }
  }
  std::printf("imdct sizes 64..8192:");
  for (int l = 6; l <= 13; ++l) std::printf(" %ld", sizes[l]);
  std::puts("");
  for (int w = 0; w < 2; ++w)
    std::printf("%s: %ld cases (%ld handed back), %ld mismatching, words: other %ld, NaN/NaN %ld; %ld FP-mode, %ld undeclared%s", w ? "ak_resample" : "ak_imdct",
                cases, fall[w], bad[w], hist[w][0], hist[w][1], fp_bad[w], outside[w], w ? "" : "\n");
  std::printf(", %ld r3\n", r3_bad);
  return hist[0][0] || hist[1][0] || fp_bad[0] || fp_bad[1] || outside[0] || outside[1] || r3_bad ? 1 : 0;
}
