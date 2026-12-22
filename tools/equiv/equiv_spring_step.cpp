// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_82DD6BA0 (spring grid object step,
// with the real getter sub_82EA6B30 and a stand-in for the probe sub_82EA6E30) and sub_82CFCE78 (box test) as the game compiles
// them (orig_spring_step.inc, the generated C++) vs ufc3::nf_spring_step::RunStep / RunBox. The stand-in logs its r1 / r3 / f1,
// changes the object, the probe and the time constant, trashes the volatile registers and sometimes returns with flush on.
// Memory, r3 (box test), the non-volatile registers and the FP mode are compared.
// Usage: equiv_spring_step [cases] [seed] [speed]   (speed: only the timing)
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>

#include "nf/spring_step.h"

#include "orig_spring_step.inc"

extern "C" void __imp__sub_82DD6BA0(PPCContext& ctx, uint8_t* base) { orig_sub_82DD6BA0(ctx, base); }
extern "C" void __imp__sub_82CFCE78(PPCContext& ctx, uint8_t* base) { orig_sub_82CFCE78(ctx, base); }

namespace S = ufc3::nf_spring_step;
namespace {
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
uint32_t GetU32(uint32_t a) { uint32_t u; std::memcpy(&u, g_base + a, 4); return __builtin_bswap32(u); }
float Bits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
void PutF(uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); PutU32(a, u); }
uint32_t SpecialBits() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0x4F000000, 0xCF000000, 0x7F800000, 0xFF800000, 0x00800000, 0x7F7FFFFF};
  return b[R() % 14];
}
// special_in: one in this many is a special value.
void PutV(uint32_t a, double lo, double hi, int special_in) {
  if (R() % special_in == 0) PutU32(a, SpecialBits());
  else PutF(a, float(U(lo, hi)));
}

constexpr uint32_t W = 0x40000000, kSize = 0x10000, kStack = W + 0xC000;
constexpr uint32_t O = W + 0x1000, P = W + 0x2000, kScript = W + 0x3000, kLog = W + 0x3800, kBoxes = W + 0x4000;
uint8_t start[kSize], out_orig[kSize];
std::map<uint32_t, long> hist[2];
long nan_words[2], quiet_diff;  // quiet_diff: NaN pairs of which one is signaling
bool g_quiet_probe;  // speed runs: the stand-in does nothing

bool IsNan(uint32_t u) { return (u & 0x7FFFFFFF) > 0x7F800000; }
}  // namespace

// The stand-in of the probe (script: count, then address / value pairs; the word before: leave flush on).
REX_FUNC(sub_82EA6E30) {
  if (g_quiet_probe) return;
  PutU32(kLog, ctx.r3.u32);
  PutU32(kLog + 4, ctx.r1.u32);
  const uint64_t f1 = std::isnan(ctx.f1.f64) ? 0x7FF8000000000000ull : ctx.f1.u64;  // (which NaN of two: the compiler's operand order)
  PutU32(kLog + 8, uint32_t(f1 >> 32));
  PutU32(kLog + 12, uint32_t(f1));
  PutU32(kLog + 16, ctx.fpscr.csr & decltype(ctx.fpscr)::GuestMask);
  const uint32_t n = GetU32(kScript);
  for (uint32_t i = 0; i < n; ++i) PutU32(GetU32(kScript + 16 + 8 * i), GetU32(kScript + 20 + 8 * i));
  for (uint32_t i = 4; i <= 512; i += 4) PutU32(ctx.r1.u32 - i, 0xDEADBEEF);
  ctx.r3.u64 = ctx.r4.u64 = ctx.r5.u64 = ctx.r6.u64 = ctx.r7.u64 = ctx.r8.u64 = ctx.r9.u64 = ctx.r10.u64 = ctx.r11.u64 = 0xDEADC0DE;
  for (int i = 0; i < 14; ++i) (&ctx.f0)[i].u64 = 0x7FF8DEADDEADC0DEull;
  for (int i = 0; i < 64; ++i) if (i < 14 || i >= 32) std::memset((&ctx.v0)[i].u8, 0xDE, 16);
  if (GetU32(kScript + 4)) ctx.fpscr.enableFlushModeUnconditional();
}

namespace {
uint32_t g_const[8];
const uint32_t kConstAddr[8] = {S::kMode, S::kRate, S::kTime + 28, S::kTime + 56, S::kEps, S::kZero, S::kOne, S::kOne};
void SaveConst() { for (int i = 0; i < 8; ++i) g_const[i] = GetU32(kConstAddr[i]); }
void RestoreConst() { for (int i = 0; i < 8; ++i) PutU32(kConstAddr[i], g_const[i]); }

bool SameKept(const PPCContext& a, const PPCContext& b) {
  return a.r1.u64 == b.r1.u64 && a.r2.u64 == b.r2.u64 && !std::memcmp(&a.r13, &b.r13, sizeof(a.r13) * 19) &&
         !std::memcmp(&a.f14, &b.f14, sizeof(a.f14) * 18) && !std::memcmp(&a.v14, &b.v14, sizeof(a.v14) * 18) &&
         !std::memcmp(&a.v64, &b.v64, sizeof(a.v64) * 64);
}
long bad[2], fp_bad[2], reg_bad[2];
long cov[16];

template <class Orig, class Native>
uint32_t RunPair(int which, long cs, PPCContext a, Orig orig, Native native) {
  for (int i = 13; i < 32; ++i) (&a.r0)[i].u64 = R();
  for (int i = 14; i < 32; ++i) (&a.f0)[i].u64 = R();
  for (int i = 14; i < 128; ++i) if (i < 32 || i >= 64) for (int j = 0; j < 4; ++j) (&a.v0)[i].u32[j] = uint32_t(R());
  PPCContext b = a;
  const bool flush = R() & 1;
  SaveConst();
  std::memcpy(start, g_base + W, kSize);
  a.fpscr.InitHost();
  if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
  orig(a, g_base);
  const uint32_t fa = a.fpscr.getcsr();
  std::memcpy(out_orig, g_base + W, kSize);
  std::memcpy(g_base + W, start, kSize);
  RestoreConst();
  b.fpscr.InitHost();
  if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
  native(b, g_base);
  const uint32_t fb = b.fpscr.getcsr();
  RestoreConst();
  b.fpscr.disableFlushModeUnconditional();
  if (((fa ^ fb) | (a.fpscr.csr ^ fb)) & decltype(a.fpscr)::GuestMask) ++fp_bad[which];
  if (!SameKept(a, b) || (which == 1 && a.r3.u64 != b.r3.u64)) {
    if (reg_bad[which]++ < 10) std::printf("%d case %ld: registers differ (r3 %llX / %llX)\n", which, cs,
                                           (unsigned long long)a.r3.u64, (unsigned long long)b.r3.u64);
  }
  bool any = false;
  for (uint32_t off = 0; off < kSize; off += 4) {
    const uint32_t addr = W + off;
    if (addr < a.r1.u32 && a.r1.u32 - addr <= 4096) continue;
    uint32_t ow, nw;
    std::memcpy(&ow, out_orig + off, 4);
    std::memcpy(&nw, g_base + addr, 4);
    if (ow == nw) continue;
    ow = __builtin_bswap32(ow);
    nw = __builtin_bswap32(nw);
    if (IsNan(ow) && IsNan(nw)) { ++nan_words[which]; quiet_diff += ((ow ^ nw) & 0x00400000) != 0; continue; }
    any = true;
    ++hist[which][addr];
    static int shown = 0;
    if (shown++ < 20) std::printf("%d case %ld: addr %08X (O%+d) orig %08X native %08X\n", which, cs, addr, int(addr - O), ow, nw);
  }
  if (any) ++bad[which];
  return uint32_t(a.r3.u64);
}

void FillStep(bool odd, bool probe) {
  const int sp = odd ? 6 : 400;
  PutU32(S::kMode, R() % 4 ? 1 : uint32_t(R() % 3));
  PutV(S::kRate, 0.5, 2, sp);
  PutV(S::kTime + 28, 0.01, 0.05, sp);
  PutV(S::kTime + 56, 0.01, 0.05, sp);
  PutF(S::kEps, R() % 4 ? 0.001f : float(U(0, 0.5)));
  if (R() % (odd ? 8 : 400) == 0) PutU32(S::kEps, SpecialBits());
  PutF(S::kZero, 0.f);
  PutF(S::kOne, 1.f);
  if (odd && R() % 4 == 0) PutU32(S::kZero, SpecialBits());
  if (odd && R() % 4 == 0) PutU32(S::kOne, SpecialBits());
  for (uint32_t i = 0; i < 256; i += 4) PutU32(O + i, uint32_t(R())), PutU32(P + i, uint32_t(R())), PutU32(P + 0x100 + i, uint32_t(R()));
  for (uint32_t v : {16u, 32u, 48u, 64u, 80u, 112u})
    for (uint32_t i = 0; i < 4; ++i) PutV(O + v + 4 * i, -1, 1, i == 3 ? 4 : sp);
  if (R() % 2) for (uint32_t i = 0; i < 12; i += 4) PutF(O + 48 + i, Bits(GetU32(O + 16 + i)) + float(U(-0.2, 0.2)));
  if (R() % 3 == 0) for (uint32_t i = 0; i < 12; i += 4) PutF(O + 32 + i, Bits(GetU32(O + 48 + i)) + (R() % 2 ? 0.f : float(U(-0.002, 0.002))));
  if (R() % 16 == 0) for (uint32_t i = 0; i < 12; i += 4) PutF(O + 64 + i, 0.f), PutF(O + 80 + i, 0.f), PutU32(O + 16 + i, GetU32(O + 48 + i)), PutU32(O + 32 + i, GetU32(O + 48 + i));
  if (R() % 16 == 0) for (uint32_t v : {16u, 32u, 48u, 64u, 80u}) for (uint32_t i = 0; i < 12; i += 4) PutU32(O + v + i, uint32_t(R()) & 0x81FFFFFF);  // tiny
  PutV(O + 132, 0, 2, sp);
  PutV(O + 136, 0, 3, sp);
  PutV(O + 140, R() % 4 ? 0 : -1, 1, R() % 4 ? sp : 4);
  uint32_t p = P + (R() % 16 == 0 ? 4 * uint32_t(R() % 4) : 0);
  const auto probe_obj = [&](uint32_t q) {
    for (uint32_t i = 0; i < 4; ++i) PutV(q + 48 + 4 * i, -1.5, 1.5, i == 3 ? 4 : sp);
    PutU32(q + 80, R() % 4 ? 1 : uint32_t(R() % 3));
  };
  probe_obj(p);
  probe_obj(P + 0x100);
  PutU32(O + 240, p);
  uint32_t n = 0;
  if (probe) {
    const auto put = [&](uint32_t a, uint32_t v) { PutU32(kScript + 16 + 8 * n, a); PutU32(kScript + 20 + 8 * n, v); ++n; };
    const auto f = [&] { const float x = float(U(-1, 1)); uint32_t u; std::memcpy(&u, &x, 4); return u; };
    put(p + 80, uint32_t(R() % 4 != 0));
    put(p + 48 + 4 * uint32_t(R() % 4), f());
    if (R() % 4 == 0) {
      static const uint32_t at[] = {16, 28, 32, 48, 60, 64, 72, 76, 112, 120, 140};
      put(O + at[R() % 11], f());
      if (R() % 2) put(O + 240, P + 0x100);
      if (R() % 2) put(S::kTime + 56, f());
      if (R() % 2) put(S::kRate, f());
    }
  }
  PutU32(kScript, n);
  PutU32(kScript + 4, R() % 4 == 0);
}

void FillBox(bool odd) {
  const int kind = int(R() % 4);
  for (uint32_t i = 0; i < 128; i += 4) {
    const bool half = (i & 16) != 0;
    if (odd && R() % 5 == 0) PutU32(kBoxes + i, SpecialBits());
    else if (kind == 0) PutF(kBoxes + i, float(int(R() % 17) - (half ? 0 : 8)) * (half ? 0.125f : 0.25f));  // touching faces
    else if (kind == 1) PutU32(kBoxes + i, uint32_t(R()) & 0x81FFFFFF);  // around the denormals
    else PutV(kBoxes + i, half ? 0 : -1, 1, (i & 12) == 12 ? 4 : 1000);
  }
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  if (argc > 3) {
    g_quiet_probe = true;
    const auto time = [&](PPCContext a, auto fn, uint32_t reset) {  // best of 15 x 20000 calls, ns
      double best = 1e9;
      for (int k = 0; k < 15; ++k) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 20000; ++i) {
          PPCContext& t = a;
          t.r3.u64 = reset;
          fn(t, g_base);
        }
        best = std::min(best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / 20000);
      }
      return best;
    };
    for (int mode : {1, 0}) for (int probe : {0, 1}) {
      FillStep(false, false);
      PutU32(S::kMode, uint32_t(mode));
      for (uint32_t v : {16u, 32u, 48u, 64u, 80u, 112u}) for (uint32_t i = 0; i < 4; ++i) PutF(O + v + 4 * i, 0.1f * float(i + 1) + 0.01f * float(v));
      PutF(S::kRate, 1.f); PutF(S::kTime + 28, 0.016f); PutF(S::kTime + 56, 0.016f);
      PutF(O + 132, 0.5f); PutF(O + 136, 1.f); PutF(O + 140, 0.5f);
      PutU32(O + 240, P); PutU32(P + 80, 1);
      for (uint32_t i = 0; i < 4; ++i) PutF(P + 48 + 4 * i, 2.f);
      PPCContext a{};
      a.r1.u64 = kStack; a.r4.u64 = uint64_t(probe);
      a.fpscr.InitHost();
      a.fpscr.disableFlushModeUnconditional();
      const auto with_r4 = [&](auto fn) { return [=](PPCContext& c, uint8_t* b) { c.r4.u64 = uint64_t(probe); fn(c, b); }; };
      const double o1 = time(a, with_r4(orig_sub_82DD6BA0), O), n1 = time(a, with_r4(S::RunStep), O);
      std::printf("speed step mode %d probe %d (empty stand-in): original %.1f ns, native %.1f ns\n", mode, probe, o1, n1);
    }
    for (int hit : {0, 1}) {
      for (uint32_t i = 0; i < 64; i += 4) PutF(kBoxes + i, (i & 16) ? 0.5f : (i < 32 ? 0.f : (hit ? 0.75f : 3.f)));
      PPCContext a{};
      a.r1.u64 = kStack;
      a.fpscr.InitHost();
      a.fpscr.disableFlushModeUnconditional();
      const auto with_r4 = [&](auto fn) { return [=](PPCContext& c, uint8_t* b) { c.r4.u64 = kBoxes + 32; fn(c, b); }; };
      const double o1 = time(a, with_r4(orig_sub_82CFCE78), kBoxes), n1 = time(a, with_r4(S::RunBox), kBoxes);
      std::printf("speed box hit %d: original %.1f ns, native %.1f ns\n", hit, o1, n1);
    }
    return 0;
  }
  long fallback = 0, hits = 0;
  for (long c = 0; c < cases; ++c) {
    const bool odd = R() % 8 == 0;
    {
      const bool probe = R() & 1;
      FillStep(odd, probe);
      PPCContext a{};
      a.r1.u64 = kStack - (R() % 64 == 0 ? 8 : 0);
      a.r3.u64 = O;
      a.r4.u64 = probe ? 1 : (R() % 4 ? 0 : 2 + R() % 5);
      if (a.r1.u32 & 15) ++fallback;
      const uint32_t mode = GetU32(S::kMode) == 1;
      const uint32_t v = GetU32(O + 140);
      RunPair(0, c, a, orig_sub_82DD6BA0, S::RunStep);
      ++cov[mode * 2 + probe];                         // paths
      uint32_t moved;
      std::memcpy(&moved, out_orig + (O + 164 - W), 4);
      ++cov[4 + (moved != 0)];                         // the report
      if (mode && Bits(v) > 0) {                       // held at the distance limit
        float x[3], y[3];
        for (int i = 0; i < 3; ++i) {
          uint32_t w0, w1;
          std::memcpy(&w0, out_orig + (O + 48 - W) + 4 * i, 4);
          std::memcpy(&w1, out_orig + (O + 16 - W) + 4 * i, 4);
          x[i] = Bits(__builtin_bswap32(w0));
          y[i] = Bits(__builtin_bswap32(w1));
        }
        const float l = std::sqrt((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) + (x[2] - y[2]) * (x[2] - y[2]));
        ++cov[6 + (std::fabs(l - Bits(v)) < 1e-5f)];
      }
    }
    {
      FillBox(odd);
      PPCContext a{};
      a.r1.u64 = kStack;
      a.r3.u64 = kBoxes + (R() % 16 == 0 ? 4 * (R() % 8) : 0);
      a.r4.u64 = kBoxes + 32 + (R() % 16 == 0 ? R() % 32 : 0);
      hits += RunPair(1, c, a, orig_sub_82CFCE78, S::RunBox) == 1;
    }
  }
  std::printf("spring_step: %ld cases (%ld r1 fallback), %ld mismatching, %ld FP-mode, %ld register mismatches; NaN/NaN words %ld (quiet bit %ld)\n",
              cases, fallback, bad[0], fp_bad[0], reg_bad[0], nan_words[0], quiet_diff);
  std::printf("  coverage: other mode %ld / probe %ld, mode 1 %ld / probe %ld; still %ld, moved %ld; free %ld, at the limit %ld\n", cov[0],
              cov[1], cov[2], cov[3], cov[4], cov[5], cov[6], cov[7]);
  std::printf("box_test: %ld cases (%ld overlapping), %ld mismatching, %ld FP-mode, %ld register mismatches\n", cases, hits, bad[1],
              fp_bad[1], reg_bad[1]);
  for (int w = 0; w < 2; ++w) for (auto& [a, n] : hist[w]) std::printf("  hist %d: %08X (O%+d): %ld\n", w, a, int(a - O), n);
  return bad[0] || bad[1] || fp_bad[0] || fp_bad[1] || reg_bad[0] || reg_bad[1] ? 1 : 0;
}
