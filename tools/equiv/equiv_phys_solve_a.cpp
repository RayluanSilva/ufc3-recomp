// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_830C33D0 (the physics constraint solver) as
// the game compiles it (orig_phys_solve_a.inc, the generated C++, with its real leaves sub_824B4398 / sub_824BCDA0) vs
// ufc3::nf_phys_solve_a::RunSolve. Each case is a random set of accumulators and a random command stream with every command
// type. The guest calls (sub_830BF760, sub_830BFA20, sub_830C0408, sub_830D61C0) are stand-ins: they log their arguments and a
// hash of the memory they may read, change the bodies, their command, the results and the volatile registers from a seed made
// of that log, and sometimes return with flush on. Memory, the logs, r3, the kept registers and the FP mode are compared.
// Usage: equiv_phys_solve_a [cases] [seed] [speed [type]]   (speed: only the timing, of one command type)
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <vector>

#include "nf/phys_solve_a.h"

static long g_traps;
#define ppc_trap(ctx, base, type) (void)++g_traps  // an unused command type: only counted here
#include "orig_phys_solve_a.inc"
#undef ppc_trap

extern "C" void __imp__sub_830C33D0(PPCContext& ctx, uint8_t* base) { orig_sub_830C33D0(ctx, base); }

namespace S = ufc3::nf_phys_solve_a;
namespace {
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
uint32_t N(uint32_t n) { return uint32_t(R() % n); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
void PutU16(uint32_t a, uint32_t u) { uint16_t h = __builtin_bswap16(uint16_t(u)); std::memcpy(g_base + a, &h, 2); }
uint32_t GetU32(uint32_t a) { uint32_t u; std::memcpy(&u, g_base + a, 4); return __builtin_bswap32(u); }
void PutF(uint32_t a, double d) { const float f = float(d); uint32_t u; std::memcpy(&u, &f, 4); PutU32(a, u); }
bool IsNan(uint32_t u) { return (u & 0x7FFFFFFF) > 0x7F800000; }
uint32_t Canon(uint32_t u) { return IsNan(u) ? 0x7FC00000 : u; }
uint32_t SpecialBits() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0x4F000000, 0xCF000000, 0x7F800000, 0xFF800000, 0x00800000, 0x7F7FFFFF};
  return b[N(14)];
}
int g_special;  // one value in this many is special (0: none)
bool g_tiny;    // many values near the denormals
void F(uint32_t a, double lo, double hi) {
  if (g_special && N(uint32_t(g_special)) == 0) PutU32(a, SpecialBits());
  else if (g_tiny && N(3) == 0) PutF(a, U(lo, hi) * std::ldexp(1.0, -int(100 + N(40))));
  else if (g_tiny && N(3) == 0) PutF(a, U(lo, hi) * std::ldexp(1.0, -int(40 + N(40))));
  else PutF(a, U(lo, hi));
}
void Vec(uint32_t a, double lo, double hi) { for (uint32_t i = 0; i < 16; i += 4) F(a + i, lo, hi); }
void Set(uint32_t a, double x, double y, double z, double w) { PutF(a, x), PutF(a + 4, y), PutF(a + 8, z), PutF(a + 12, w); }

constexpr uint32_t W = 0x40000000, kSize = 0x10000, kStack = W + 0xF000;
constexpr uint32_t I = W + 0x100, B = W + 0x1000, J = W + 0x4000, E = W + 0x8000, kBodies = 12;
uint8_t start[kSize], out_orig[kSize];
std::map<uint32_t, long> hist;
long nan_words, all_words, type_count[34], other_nan;
std::vector<uint32_t> g_log;
bool g_quiet;  // speed: the stand-ins do nothing
uint32_t g_key_result;
}  // namespace

static void Stub(PPCContext& ctx, uint32_t who) {
  if (g_quiet) return;
  const uint32_t j = ctx.r6.u32, e = ctx.r7.u32, frame = ctx.r4.u32, bodies = ctx.r5.u32;
  uint64_t h = 1469598103934665603ull;
  const auto mix = [&](uint32_t u) { h = (h ^ u) * 1099511628211ull; };
  for (uint32_t u : {who, ctx.r1.u32, uint32_t(ctx.lr), ctx.r3.u32, frame, bodies, j, e, GetU32(frame), GetU32(frame + 4)}) g_log.push_back(u), mix(u);
  for (uint32_t a = I; a < I + 0x200; a += 4) mix(Canon(GetU32(a)));
  for (uint32_t a = bodies; a < bodies + 128 * kBodies; a += 4) mix(Canon(GetU32(a)));
  for (uint32_t a = j; a < j + 64; a += 4) mix(Canon(GetU32(a)));
  for (uint32_t a = E; a < E + 0x800; a += 4) mix(Canon(GetU32(a)));
  g_log.push_back(uint32_t(h >> 32));
  std::mt19937_64 r(h);
  const auto f = [&] { return double(int64_t(r() >> 1)) / 9.3e18 * 2 - 1; };
  for (uint32_t i = 0; i < kBodies && g_base[bodies + 128 * i] < 3; ++i) for (uint32_t k = 4; k < 24; ++k) if (r() % 4 == 0) PutF(bodies + 128 * i + 4 * k, f());
  for (uint32_t k = 6; k < 12; ++k) PutF(j + 4 * k, f());
  const uint32_t rows = GetU32(who == 0x830C0408 ? j + 4 : j) >> 16;  // 1, 3 or 6 results a row, as the real ones
  for (uint32_t k = 0; k < rows * (who == 0x830BF760 ? 1 : who == 0x830BFA20 ? 3 : 6); ++k) PutF(e + 4 * k, f());
  for (uint32_t i = 4; i <= 512; i += 4) PutU32(ctx.r1.u32 - i, 0xDEADBEEF);
  ctx.r0.u64 = 0xDEADC0DE;
  for (int i = 3; i < 13; ++i) (&ctx.r0)[i].u64 = 0xDEADC0DE;
  for (int i = 0; i < 14; ++i) (&ctx.f0)[i].u64 = 0x7FF8DEADDEADC0DEull;
  for (int i = 0; i < 126; ++i) std::memset((&ctx.v0)[i].u8, 0xDE, 16);
  if (r() & 1) ctx.fpscr.enableFlushModeUnconditional(); else ctx.fpscr.disableFlushModeUnconditional();
}
REX_FUNC(sub_830BF760) { Stub(ctx, 0x830BF760); }
REX_FUNC(sub_830BFA20) { Stub(ctx, 0x830BFA20); }
REX_FUNC(sub_830C0408) { Stub(ctx, 0x830C0408); }
REX_FUNC(sub_830D61C0) {
  for (uint32_t u : {ctx.r1.u32, uint32_t(ctx.lr), ctx.r3.u32}) g_log.push_back(u);
  g_base[ctx.r3.u32] = uint8_t(g_key_result);
  ctx.r3.u64 = ctx.r4.u64 = ctx.r5.u64 = ctx.r6.u64 = ctx.r7.u64 = 0xDEADC0DE;
  if (g_key_result & 2) ctx.fpscr.enableFlushModeUnconditional();
}

namespace {
void FillConsts(bool odd) {
  const auto K = [&](uint32_t a, double x, double y, double z, double w) {
    Set(a, x, y, z, w);
    if (odd) for (uint32_t i = 0; i < 16; i += 4) if (N(12) == 0) { if (N(3)) PutF(a + i, U(-2, 2)); else PutU32(a + i, SpecialBits()); }
  };
  K(S::kTable + 16, 0, 0, 0, 1);
  K(S::kTable + 32, 1, 1, 1, 1);
  K(S::kTable + 256, .5, .5, .5, .5);
  K(S::kTable + 384, 1, 0, 0, 0);
  K(S::kTable + 400, 0, 1, 0, 0);
  K(S::kTable + 416, 0, 0, 1, 0);
  K(S::kTable + 464, 1e-6, 1e-6, 1e-6, 1e-6);
  K(S::kTable + 496, 1, -1, -1, 1);
  if (N(2)) K(S::kTable + 496, -1, -1, 1, 1);
  K(S::kOnes, 1, 1, 1, 1);
  K(S::kHalf, .5, .5, .5, .5);
  K(S::kRotW, -.5, -.5, -.5, -.5);
  Set(S::kZeros, 0, 0, 0, 0);
  if (odd && N(4) == 0) { const double z = U(-.2, .2); Set(S::kZeros, z, z, z, z); }
  if (odd && N(16) == 0) PutF(S::kZeros + 4 * N(4), 1.5);  // not a splat: the fallback
  for (uint32_t i = 0; i < 16; i += 4) {
    PutU32(S::kAbs + i, 0x7FFFFFFF);
    PutU32(S::kConj + i, i < 12 ? 0x80000000 : 0);
    PutU32(S::kSelMask + i, (i / 4) % 2 ? 0xFFFFFFFF : 0);
    if (N(2)) PutU32(S::kSelMask + i, N(2) ? 0xFFFFFFFF : 0);
    PutU32(S::kWMask + i, i < 12 ? 0 : 0xFFFFFFFF);
    PutF(S::kMaxSpeed + i, N(3) ? 50 : 3);
  }
  K(S::kReset, 0, 0, 0, 0);
  PutF(S::kOneF, odd && N(4) == 0 ? U(.5, 2) : 1);
  PutF(S::kZeroF, odd && N(4) == 0 ? U(-1, 1) : 0);
  for (int t = 0; t < 34; ++t) g_base[S::kSizes + t] = uint8_t(1 + N(6));
  g_base[S::kKeyFlag] = 1;
}

uint32_t RandomType(int focus) {
  static const uint8_t kinds[] = {1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 30, 31, 32, 21, 24, 23, 25};
  return focus && N(3) ? uint32_t(focus) : kinds[N(sizeof(kinds))];
}
uint32_t Header(uint32_t j) {
  g_base[j + 3] = 1;
  const uint32_t a = N(kBodies - 1);
  uint32_t b = N(kBodies - 1);
  if (N(16)) while (b == a) b = N(kBodies - 1);
  PutU16(j + 4, a);
  PutU16(j + 6, b);
  return j + 16;
}
// A stream of n commands.
void FillStream(int n, int focus) {
  for (uint32_t i = 0; i < 0x3000; i += 4) F(J + i, -1, 1);
  uint32_t j = J;
  if (N(12) == 0) {
    g_base[j + 3] = 2;
    PutU32(j + 4, 32);
    j += 32;
  }
  j = Header(j);
  uint32_t last = 0;
  for (int i = 0; i < n && j < J + 0x2C00; ++i) {
    uint32_t t = last && N(2) ? last : RandomType(focus);
    if (last == 21 && N(3) == 0) t = 24;
    if (last == 25 && N(2)) t = N(2) ? 23 : 24;
    last = t;
    ++type_count[t];
    g_base[j] = uint8_t(N(64));
    g_base[j + 1] = uint8_t(N(256));
    g_base[j + 2] = 0x80;
    g_base[j + 3] = uint8_t(t);
    const double k = N(4) ? .3 : 1;
    const auto lim = [&](uint32_t off, double lo, double hi) { F(j + off, lo, hi); };
    switch (t) {
      case 1: j = Header(j); break;
      case 2: PutU32(j + 4, 16 * (1 + N(3))); j += GetU32(j + 4); break;
      case 3: j += 16; break;
      case 5: case 17: case 18: lim(28, -k, k); j += 48; break;
      case 6: case 19: case 20: lim(28, -k, k); lim(44, 0, .5); j += 48; break;
      case 7: lim(28, 0, k); lim(48, 0, 1); lim(52, 0, 1); j += 64; break;
      case 8: lim(28, 0, k); lim(48, -1, 1); lim(52, -1, 1); if (N(2)) lim(48, 0, .2), lim(52, -.2, 0); j += 64; break;
      case 9: lim(28, -k, k); lim(48, 0, .6); j += 64; break;
      case 10: lim(48, 0, .3); lim(52, -.3, 0); lim(60, 0, 1); lim(64, 0, 1); j += 80; break;
      case 11: j += 64; break;
      case 12: lim(12, -k, k); j += 32; break;
      case 13: lim(12, 0, k); lim(32, -1, 1); lim(36, -1, 1); lim(40, .5, 1.5); j += 48; break;
      case 14: lim(12, -k, k); lim(32, 0, .6); j += 48; break;
      case 15: lim(32, 0, .3); lim(36, -.3, 0); lim(44, .5, 1.5); j += 64; break;
      case 16: lim(48, 0, 1); lim(52, 0, N(2) ? .2 : 3); lim(56, 0, 1); lim(60, 0, 1); lim(28, .2, 1); lim(44, .2, 1); j += 64; break;
      case 21: case 22: lim(44, 0, k); lim(92, 0, k); lim(76, 0, k); lim(96, -.1, .1); j += 112; break;
      case 23: lim(44, 0, k); lim(92, 0, k); lim(96, -.1, .1); lim(100, 0, .8); j += 112; break;
      case 24: lim(44, 0, k); lim(92, 0, k); lim(108, 0, k); lim(128, -.1, .1); lim(132, 0, .8); j += 144; break;
      case 25: lim(64, 0, .8); j += 80; break;
      case 26: for (uint32_t i = 0; i < 32; i += 4) lim(i, 0, 1); g_base[j + 3] = 26; j += 32; break;
      case 27: PutU32(j + 16, N(2)); j += 32; break;
      case 28: j += 96; break;
      case 30: case 31: PutU16(j, 1 + N(3)); PutU32(j + 4, 64); j += 64; break;
      case 32: PutU16(j + 4, 1 + N(2)); PutU32(j + 16, 64); j += 64; break;
    }
  }
  static const uint8_t ends[] = {4, 29, 33, 100};
  g_base[j + 3] = N(40) ? 0 : ends[N(4)];
}
void FillInput(int n, int focus) {
  std::memset(g_base + W, 0, kSize);
  for (uint32_t i = 0; i < 0x400; i += 4) F(I + i, -.5, .5);
  Vec(I + 16, -.2, .2);
  for (uint32_t i = 0; i < 16; i += 4) PutF(I + 48 + i, .016), PutF(I + 64 + i, U(.5, 60));
  if (g_special || g_tiny) F(I + 48, 0, .1), F(I + 64, 0, 2), F(I + 288, 0, 2);
  F(I + 8, 0, 1);
  F(I + 268, 0, .05);
  F(I + 0, 0, 2);
  for (uint32_t c = 0; c < 4; ++c) F(I + 100 + 28 * c, .2, 1), F(I + 104 + 28 * c, .2, 1), F(I + 108 + 28 * c, .5, 1), F(I + 112 + 28 * c, 0, 2);
  PutU32(I + 276, N(32) == 0 ? 0 : 1 + N(3));
  PutU32(I + 280, N(16) == 0 ? 0 : 1 + N(3));
  const uint32_t used = kBodies - (N(4) ? 1 : 1 + N(5));
  for (uint32_t b = 0; b < kBodies; ++b) {
    const uint32_t p = B + 128 * b;
    for (uint32_t i = 0; i < 128; i += 4) F(p + i, -1, 1);
    g_base[p] = b == used ? 3 : uint8_t(N(3));
    PutU32(p + 4, N(4));
    for (uint32_t i = 48; i < 64; i += 4) F(p + i, 0, 1);
    if (N(3) == 0) for (uint32_t i = 16; i < 48; i += 4) F(p + i, -.05, .05);  // slow
    if (N(4) == 0) for (uint32_t i = 48; i < 64; i += 4) PutF(p + i, 0);       // fixed
    if (N(3) == 0) {  // a rotation matrix with a chosen largest axis: the quaternion's four cases
      const double s[4][3] = {{1, 1, 1}, {1, -1, -1}, {-1, 1, -1}, {-1, -1, 1}};
      const uint32_t k = N(4);
      for (uint32_t r = 0; r < 3; ++r) for (uint32_t c = 0; c < 3; ++c) PutF(p + 64 + 16 * r + 4 * c, (r == c ? s[k][r] : 0) + U(-.2, .2));
    }
  }
  for (uint32_t i = 0; i < 0x1000; i += 4) F(E + i, N(2) ? 0 : -.3, .5);
  FillStream(n, focus);
}

long bad, fp_bad, reg_bad, log_bad, fallbacks, listed, outside;
bool SameKept(const PPCContext& a, const PPCContext& b) {
  return a.r1.u64 == b.r1.u64 && a.r2.u64 == b.r2.u64 && !std::memcmp(&a.r13, &b.r13, sizeof(a.r13) * 19) &&
         !std::memcmp(&a.f14, &b.f14, sizeof(a.f14) * 18) && !std::memcmp(&a.v126, &b.v126, sizeof(a.v126) * 2) && a.r3.u32 == b.r3.u32;
}
const char* Where(uint32_t a, char* s) {
  if (a >= B && a < B + 128 * kBodies) std::sprintf(s, "body%+u", (a - B) % 128);
  else if (a >= J && a < J + 0x3000) std::sprintf(s, "stream");
  else if (a >= E && a < E + 0x1000) std::sprintf(s, "result");
  else std::sprintf(s, "%08X", a);
  return s;
}
void RunPair(long cs) {
  PPCContext a{};
  for (int i = 13; i < 32; ++i) (&a.r0)[i].u64 = R();
  for (int i = 14; i < 32; ++i) (&a.f0)[i].u64 = R();
  for (int i = 126; i < 128; ++i) for (int j = 0; j < 4; ++j) (&a.v0)[i].u32[j] = uint32_t(R());
  a.r1.u64 = kStack - (N(200) == 0 ? 8 : 0);
  a.r3.u64 = I, a.r4.u64 = J, a.r5.u64 = B, a.r6.u64 = E;
  const uint8_t key = N(50) ? 1 : 0;
  g_key_result = N(4);
  fallbacks += (a.r1.u32 & 15) != 0;
  PPCContext b = a;
  const bool flush = R() & 1;
  std::memcpy(start, g_base + W, kSize);
  std::vector<uint32_t> log_a;
  g_base[S::kKeyFlag] = key;
  g_log.clear();
  a.fpscr.InitHost();
  if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
  ufc3::native_fn::Ranges ranges;  // what verify in the game would compare: every write of the original must be in it
  const bool eligible = S::Spec::VerifyEligible(a, g_base);
  if (eligible) S::Spec::Writes(a, g_base, ranges);
  orig_sub_830C33D0(a, g_base);
  const uint32_t fa = a.fpscr.getcsr();
  log_a.swap(g_log);
  std::memcpy(out_orig, g_base + W, kSize);
  std::memcpy(g_base + W, start, kSize);
  g_base[S::kKeyFlag] = key;
  b.fpscr.InitHost();
  if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
  S::RunSolve(b, g_base);
  const uint32_t fb = b.fpscr.getcsr();
  b.fpscr.disableFlushModeUnconditional();
  if (((fa ^ fb) | (a.fpscr.csr ^ fb)) & decltype(a.fpscr)::GuestMask) ++fp_bad;
  if (!SameKept(a, b)) ++reg_bad;
  if (log_a != g_log && log_bad++ < 10) std::printf("case %ld: guest call logs differ (%zu / %zu words)\n", cs, log_a.size(), g_log.size());
  if (eligible && !ranges.overflow) {
    ++listed;
    bool out = false;
    for (uint32_t off = 0; off < kSize; ++off) {
      const uint32_t addr = W + off;
      if (out_orig[off] == start[off] || (addr < a.r1.u32 && addr >= W + 0xC000)) continue;
      bool in = false;
      for (int i = 0; i < ranges.n; ++i) in |= addr - ranges.r[i].addr < ranges.r[i].size;
      if (!in && !out && outside < 10) std::printf("case %ld: write outside the declared ranges: %08X\n", cs, addr);
      out |= !in;
    }
    outside += out;
  }
  bool any = false;
  for (uint32_t off = 0; off < kSize; off += 4) {
    const uint32_t addr = W + off;
    if (addr < a.r1.u32 && addr >= W + 0xC000) continue;
    uint32_t ow, nw;
    std::memcpy(&ow, out_orig + off, 4);
    std::memcpy(&nw, g_base + addr, 4);
    ow = __builtin_bswap32(ow);
    nw = __builtin_bswap32(nw);
    if (addr >= B && addr < B + 128 * kBodies) ++all_words, nan_words += IsNan(ow);
    if (ow == nw) continue;
    if (IsNan(ow) && IsNan(nw)) { ++other_nan; continue; }
    any = true;
    char s[32];
    ++hist[addr >= B && addr < B + 128 * kBodies ? (addr - B) % 128 : addr >= E && addr < E + 0x1000 ? 0x1000 : addr];
    static int shown = 0;
    if (shown++ < 24) std::printf("case %ld: %s orig %08X native %08X\n", cs, Where(addr, s), ow, nw);
  }
  if (any) ++bad;
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  if (argc > 3) {
    g_quiet = true;
    static const int focus[] = {0, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 19, 21, 23, 24, 25};
    for (int f : focus) {
      if (argc > 4 && atoi(argv[4]) != f) continue;
      std::vector<std::vector<uint8_t>> in;
      FillConsts(false);
      for (int i = 0; i < 16; ++i) {
        FillInput(24, 0);
        if (f) {  // one header and 24 commands of the type
          uint32_t j = Header(J);
          static const uint8_t size[33] = {0, 16, 0, 16, 0, 48, 48, 64, 64, 64, 80, 64, 32, 48, 48, 64, 64, 48, 48, 48, 48, 112, 112, 112, 144, 80};
          for (int k = 0; k < 24; ++k) g_base[j + 3] = uint8_t(f), j += size[f];
          g_base[j + 3] = 0;
        }
        PutU32(I + 276, 1);
        PutU32(I + 280, 4);
        in.emplace_back(g_base + W, g_base + W + kSize);
      }
      double best[2] = {1e9, 1e9};
      for (int rep = 0; rep < (argc > 4 ? 200 : 20); ++rep) for (int w = 0; w < 2; ++w) {
        double ns = 0;
        for (auto& v : in) {
          std::memcpy(g_base + W, v.data(), kSize);
          PPCContext c{};
          c.fpscr.InitHost();
          c.fpscr.disableFlushModeUnconditional();
          const auto t0 = std::chrono::steady_clock::now();
          for (int k = 0; k < 4; ++k) {
            c.r1.u64 = kStack, c.r3.u64 = I, c.r4.u64 = J, c.r5.u64 = B, c.r6.u64 = E;
            if (w) S::RunSolve(c, g_base); else orig_sub_830C33D0(c, g_base);
          }
          ns += std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count();
        }
        best[w] = std::min(best[w], ns / 64);
      }
      std::printf("speed: 24 commands of type %2d, 4 micro steps: original %.2f us, native %.2f us (%.1fx)\n", f, best[0] / 1000, best[1] / 1000, best[0] / best[1]);
    }
    return 0;
  }
  for (long c = 0; c < cases; ++c) {
    const uint32_t kind = N(8);
    g_special = kind == 0 ? 60 : kind == 1 ? 1500 : 0;
    g_tiny = kind == 2;
    FillConsts(kind < 2);
    FillInput(1 + int(N(20)), N(3) ? 0 : int(5 + N(21)));
    RunPair(c);
  }
  std::printf("phys_solve_a: %ld cases (%ld r1 fallback), %ld mismatching, %ld FP-mode, %ld register, %ld call log mismatches; NaN in %.2f%% of body words, NaN pairs %ld\n",
              cases, fallbacks, bad, fp_bad, reg_bad, log_bad, 100.0 * double(nan_words) / double(all_words), other_nan);
  std::printf("  declared writes checked in %ld cases, %ld with a write outside them\n", listed, outside);
  std::printf("  unused types ending a stream: %ld; commands:", g_traps);
  for (int t = 0; t < 34; ++t) if (type_count[t]) std::printf(" %d:%ld", t, type_count[t]);
  std::puts("");
  for (auto& [a, n] : hist) std::printf("  hist %04X: %ld\n", a, n);
  return bad || outside || fp_bad || reg_bad || log_bad ? 1 : 0;
}
