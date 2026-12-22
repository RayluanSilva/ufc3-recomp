// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_830CD1A8 (the physics constraint
// builder) as the game compiles it (orig_phys_solve_b.inc, the generated C++, with its real leaf callees sub_830CA388,
// sub_824BF028, sub_830D1BE0, sub_830D1D10) vs ufc3::nf_phys_solve_b::Run, on random atom lists of the native types.
// Memory, the non-volatile registers and the FP mode are compared; lists with one other atom must go to the original with
// nothing stored before. The callees of the other atoms are stand-ins that stop the check: no list reaches them.
// Usage: equiv_phys_solve_b [cases] [seed] [speed]   (speed: only the timing)
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <unistd.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <random>

#include <rex/thread/mutex.h>

#include "nf/phys_solve_b.h"

#define COLD(n) REX_FUNC(n) { std::puts("unexpected call: " #n); _exit(3); }
COLD(sub_824B4B30) COLD(sub_824B4B70) COLD(sub_824B52F8) COLD(sub_824B53A0) COLD(sub_824BCD68) COLD(sub_824BCDA0) COLD(sub_825E0B58)
COLD(sub_830D0208) COLD(sub_830D0240) COLD(sub_830D1B28) COLD(sub_830D1B58) COLD(sub_830D1B80) COLD(sub_830D1E60) COLD(sub_830D1FD8)
COLD(sub_830D22C0) COLD(sub_830D2560) COLD(sub_830D26F8) COLD(sub_830D2CB8) COLD(sub_830D2E60) COLD(sub_830D2F98) COLD(sub_830CD1A8)

namespace rex::runtime {
PPCFunc* ResolveIndirectFunction(uint32_t) { std::puts("unexpected indirect call"); _exit(3); }
}
namespace rex::thread {
std::recursive_mutex& global_critical_region::mutex() { static std::recursive_mutex m; return m; }
}

#include "orig_phys_solve_b.inc"

namespace S = ufc3::nf_phys_solve_b;

namespace {
constexpr uint32_t W = 0x40000000, kSize = 0x10000, kStack = W + 0xF000;
constexpr uint32_t kAtoms = W + 0x1000, kQ = W + 0x2000, kBodyA = W + 0x2100, kBodyB = W + 0x2200, kTa = W + 0x2300, kTb = W + 0x2380;
constexpr uint32_t kOutPtr = W + 0x2400, kResults = W + 0x2800, kList = W + 0x3000, kOut = W + 0x4000;
uint8_t* g_base;
uint8_t start[kSize], out_orig[kSize];
bool g_fell_back, g_expect_cold;
long early_stores;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
bool One(int in) { return R() % uint64_t(in) == 0; }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void Put32(uint32_t a, uint32_t v) { S::Put32(g_base, a, v); }
void PutF(uint32_t a, double v) { S::PutF(g_base, a, float(v)); }
bool IsNan(uint32_t u) { return (u & 0x7FFFFFFF) > 0x7F800000; }
}  // namespace

extern "C" void __imp__sub_830CD1A8(PPCContext& ctx, uint8_t* base) {
  g_fell_back = true;
  if (std::memcmp(g_base + W, start, kSize)) ++early_stores;
  if (!g_expect_cold) orig_sub_830CD1A8(ctx, base);
}

namespace {
int g_special;  // one float in this many is a special value (0: none)
void PutV(uint32_t a, double lo, double hi, bool inf = true) {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF, 0x3F800000,
                               0x00800000, 0x80800000, 0x1F000000, 0x9F000000, 0x7F800000, 0xFF800000, 0x7F7FFFFF};
  if (g_special && One(g_special)) Put32(a, b[R() % (inf ? 15 : 12)]);
  else PutF(a, U(lo, hi));
}
void PutVec(uint32_t a, double s) { for (uint32_t i = 0; i < 16; i += 4) PutV(a + i, -s, s); }
// Three axes (a random rotation, sometimes the unit axes, sometimes tiny or huge numbers).
void PutAxes(uint32_t a) {
  const int kind = int(R() % 16);
  double x[4];
  for (double& v : x) v = U(-1, 1);
  const double n = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2] + x[3] * x[3]) + 1e-9;
  for (double& v : x) v /= n;
  if (kind == 0) x[0] = 1, x[1] = x[2] = x[3] = 0;
  const double w = x[0], i = x[1], j = x[2], k = x[3];
  const double m[9] = {1 - 2 * (j * j + k * k), 2 * (i * j + k * w), 2 * (i * k - j * w), 2 * (i * j - k * w), 1 - 2 * (i * i + k * k),
                       2 * (j * k + i * w),     2 * (i * k + j * w), 2 * (j * k - i * w), 1 - 2 * (i * i + j * j)};
  const double s = kind == 1 ? 1e-20 : kind == 2 ? 1e-38 : kind == 3 ? 1e10 : 1;
  for (int r = 0; r < 3; ++r)
    for (int e = 0; e < 4; ++e) {
      if (g_special && One(g_special * 4)) PutV(a + 16 * r + 4 * e, -1, 1);
      else PutF(a + 16 * r + 4 * e, e == 3 ? U(-1, 1) : s * m[3 * r + e]);
    }
}
void CopyAxes(uint32_t to, uint32_t from, bool negate) {
  for (uint32_t i = 0; i < 48; i += 4) Put32(to + i, S::U32(g_base, from + i) ^ (negate ? 0x80000000u : 0));
}

void Constants() {
  for (uint32_t i = 0; i < 16; i += 4) {
    PutF(S::kWeights + i, 1);
    PutF(S::kHalf + i, 0.5);
    Put32(S::kSign + i, 0x80000000);
    PutF(S::kBall9 + i, i == 12 ? 1 : 0);
    PutF(S::kBall78 + i, i == 0 ? 1 : 0);
  }
  // What sub_830CA388 reads besides.
  for (uint32_t v : {0x820683C0u, 0x82068410u, 0x82068260u, 0x82068170u}) for (uint32_t i = 0; i < 16; i += 4) PutF(v + i, v == 0x82068170u ? 0 : v == 0x82068410u ? 1e-6 : 1);
  for (uint32_t r = 0; r < 3; ++r) for (uint32_t e = 0; e < 4; ++e) PutF(0x8336BDE0 + 16 * r + 4 * e, r == e);
  PutF(0x820BF9FC, 0.5);
  PutF(0x820BF2AC, 1e10);
  for (uint32_t i = 0; i < 8; ++i) PutF(0x8219EE70 + 4 * i, 0.25 * i);
  static const uint8_t next[8] = {0, 16, 32, 0, 16, 32, 0, 0};
  std::memcpy(g_base + S::kNext, next, 8);
  PutF(S::kEps, 1.1920929e-7);
  PutF(S::kAtanA, 0.0793); PutF(S::kAtanB, 0.28); PutF(S::kAtanTop, 1.5707964);
  PutF(S::kZero, 0); PutF(S::kOne, 1); PutF(S::kPi, 3.1415927); PutF(S::kTwoPi, 6.2831855); PutF(S::kMinCone, 0.01);
  PutF(S::kAngle, 1); PutF(S::kHalfF, 0.5); PutF(S::kTwistA, 0.8); PutF(S::kTwistB, 0.9);
  PutF(S::kTwistAdd, 0); PutF(S::kTwistAdd + 4, -3.1415927); PutF(S::kTwistMul, 1); PutF(S::kTwistMul + 4, -1);
}

uint32_t g_end;       // of the atoms
long made[32][2];     // atoms by type, off / on
void Atom(uint32_t& p, int type, bool on) {
  for (uint32_t i = 0; i < 160; i += 4) Put32(p + i, uint32_t(R()));
  S::Put16(g_base, p, uint16_t(type));
  S::Put8(g_base, p + 2, on ? 1 + uint8_t(R() % 3) : 0);
  ++made[type][on];
  switch (type) {
    case 0: S::Put16(g_base, p, 0); p += 4; return;  // (the caller puts the next atom at the aligned place)
    case 2:
      PutAxes(p + 16); PutVec(p + 64, 1);
      PutAxes(p + 80); PutVec(p + 128, 1);
      if (One(6)) CopyAxes(p + 80, p + 16, One(2));
      break;
    case 3: PutVec(p + 16, 2); PutVec(p + 32, 2); break;
    case 5: S::Put8(g_base, p + 2, on); S::Put8(g_base, p + 4, uint8_t(R() % 8)); PutV(p + 8, -2, 2); PutV(p + 12, 0, 2); break;
    case 12: S::Put8(g_base, p + 2, uint8_t(R() % 3)); break;
    case 14: S::Put8(g_base, p + 3, uint8_t(R() % 3)); PutV(p + 4, -3, 0); PutV(p + 8, 0, 3); PutV(p + 12, 0, 1); break;
    case 15: case 16:
      S::Put8(g_base, p + 3, uint8_t(R() % (One(8) ? 4 : 3))); S::Put8(g_base, p + 4, uint8_t(R() % (One(8) ? 4 : 3)));
      S::Put8(g_base, p + 5, uint8_t(R() % 2)); S::Put8(g_base, p + 6, One(3) ? uint8_t(R() % 2) : uint8_t(4 * (1 + R() % 20)));
      PutV(p + 8, -3, 0); PutV(p + 12, 0, 3); PutV(p + 16, 0, 1);
      break;
    case 17: {
      const uint32_t n = One(8) ? 0 : 1 + uint32_t(R() % 3);
      S::Put8(g_base, p + 4, uint8_t(n)); S::Put8(g_base, p + 3, uint8_t(R() % (5 - n)));
      if (One(6)) PutF(p + 8, One(2) ? 0. : -0.); else PutV(p + 8, 0, 20);
      break;
    }
    case 18: if (One(2)) S::Put8(g_base, p + 2, 1), Put32(p + 16, 0); break;
  }
  p += S::kSize[type];
}

void Fill(int cold) {
  g_special = One(4) ? (One(2) ? 12 : 60) : 0;
  for (uint32_t i = 0; i < 0x4000; i += 4) Put32(kResults + i, uint32_t(R()));  // the results, the output
  for (uint32_t i = 0; i < 0x400; i += 4) PutV(kResults + i, -6, 6, false);
  for (uint32_t i = 0; i < 128; i += 4) PutV(kQ + i, 0, 2);
  PutV(kQ + 8, -60, 60); PutV(kQ + 12, 0, 0.1); PutV(kQ + 4, 0, 0.1);
  PutAxes(kBodyA + 64); PutAxes(kBodyB + 64);
  for (uint32_t b : {kBodyA, kBodyB}) {
    PutVec(b + 32, 1); PutVec(b + 112, 1);
    for (uint32_t i = 48; i < 64; i += 4) PutV(b + i, 0, 1);
  }
  PutAxes(kTa); PutVec(kTa + 48, 3);
  PutAxes(kTb); PutVec(kTb + 48, 3);
  if (One(6)) CopyAxes(kTb, kTa, One(2));
  Put32(kQ + 48, kBodyA); Put32(kQ + 52, kBodyB); Put32(kQ + 56, kTa); Put32(kQ + 60, kTb);
  Put32(kQ + 100, kResults);
  Put32(kQ + 104, One(2) ? kList : 0);
  Put32(kList, uint32_t(R() % 140));
  Put32(kOutPtr, kOut + (One(8) ? 16 * uint32_t(R() % 8) : 0));

  uint32_t p = kAtoms;
  if (One(12)) { g_end = p; if (cold < 0) return; }
  static const int types[] = {3, 12, 14, 15, 16, 17, 18, 19, 23, 15, 16, 14};
  bool ball = false;
  const int n = One(20) ? int(20 + R() % 12) : 1 + int(R() % 8), at = cold < 0 ? -1 : int(R() % uint64_t(n));
  if (!One(5)) Atom(p, 2, true);
  for (int i = 0; i < n && p < kAtoms + 0xE00; ++i) {
    if (i == at) {
      const uint32_t q = p;
      switch (cold) {
        case 0: {
          static const int other[] = {1, 4, 6, 7, 8, 9, 10, 11, 13, 20, 21, 22, 24, 25, 26, 27, 28, 29, 30, 31, 32, 77, 65535};
          p += 16; S::Put16(g_base, q, uint16_t(other[R() % 23])); break;
        }
        case 1: Atom(p, 18, true); S::Put8(g_base, q + 2, 1); Put32(q + 16, 4); break;
        case 2: Atom(p, One(2) ? 19 : 23, true); break;
        case 3: Atom(p, 5, One(2)); Atom(p, 5, One(2)); break;
        case 4: Atom(p, 17, true); S::Put8(g_base, q + 3, 2); S::Put8(g_base, q + 4, 3); break;
        case 5: for (int k = 0; k < 33; ++k) Atom(p, 12, true); break;
      }
      continue;
    }
    if (!ball && One(5)) { Atom(p, 5, One(3)); ball = true; continue; }
    if ((p & 15) && One(3)) {  // type 0, then an atom at the boundary
      S::Put16(g_base, p, 0);
      ++made[0][1];
      p = (p + 15) & ~15u;
    }
    const int t = types[R() % 12];
    if ((t == 3) && One(4)) { Atom(p, 2, true); continue; }
    Atom(p, t, t == 18 || t == 19 || t == 23 ? false : !One(5));
  }
  g_end = p;
}

// (v14-v31: the original uses them without saving them, so they are not kept.)
bool SameKept(const PPCContext& a, const PPCContext& b) {
  return a.r1.u64 == b.r1.u64 && a.r2.u64 == b.r2.u64 && !std::memcmp(&a.r13, &b.r13, sizeof(a.r13) * 19) &&
         !std::memcmp(&a.f14, &b.f14, sizeof(a.f14) * 18) &&
         !std::memcmp(&a.v64, &b.v64, sizeof(a.v64) * 64);
}
std::map<uint32_t, long> hist;
long bad, fp_bad, reg_bad, nan_words, fallback, cold_ok, cold_bad, undeclared, fallback_bad;

PPCContext Args() {
  PPCContext a{};
  for (int i = 0; i < 19; ++i) (&a.r13)[i].u64 = R();
  for (int i = 14; i < 32; ++i) (&a.f0)[i].u64 = R();
  for (int i = 14; i < 128; ++i) if (i < 32 || i >= 64) for (int j = 0; j < 4; ++j) (&a.v0)[i].u32[j] = uint32_t(R());
  a.r1.u64 = kStack;
  a.r3.u64 = kAtoms;
  a.r4.u64 = g_end - kAtoms;
  a.r5.u64 = kQ;
  a.r6.u64 = kOutPtr;
  return a;
}
void SetMode(PPCContext& c, bool flush) {
  c.fpscr.InitHost();
  if (flush) c.fpscr.enableFlushModeUnconditional(); else c.fpscr.disableFlushModeUnconditional();
}

void RunPair(long cs) {
  PPCContext a = Args();
  if (One(200)) a.r1.u64 -= 8;
  PPCContext b = a;
  const bool flush = R() & 1;
  ufc3::native_fn::Ranges ranges;
  S::Spec::Writes(a, g_base, ranges);
  std::memcpy(start, g_base + W, kSize);
  SetMode(a, flush);
  orig_sub_830CD1A8(a, g_base);
  const uint32_t fa = a.fpscr.getcsr();
  std::memcpy(out_orig, g_base + W, kSize);
  std::memcpy(g_base + W, start, kSize);
  g_fell_back = g_expect_cold = false;
  SetMode(b, flush);
  S::Run(b, g_base);
  const uint32_t fb = b.fpscr.getcsr();
  b.fpscr.disableFlushModeUnconditional();
  fallback += g_fell_back;
  if (g_fell_back != ((a.r1.u32 & 15) != 0)) ++fallback_bad;
  if (((fa ^ fb) | (a.fpscr.csr ^ fb)) & decltype(a.fpscr)::GuestMask) ++fp_bad;
  if (!SameKept(a, b)) ++reg_bad;
  bool any = false;
  for (uint32_t off = 0; off < kSize; off += 4) {
    const uint32_t addr = W + off;
    if (addr < kStack && kStack - addr <= 8192) continue;
    uint32_t ow, nw, sw;
    std::memcpy(&ow, out_orig + off, 4);
    std::memcpy(&nw, g_base + addr, 4);
    std::memcpy(&sw, start + off, 4);
    if (ow != sw && !g_fell_back && addr - kList >= 0x400) {
      bool in = false;
      for (int i = 0; i < ranges.n; ++i) in |= addr >= ranges.r[i].addr - 3 && addr < ranges.r[i].addr + ranges.r[i].size;
      undeclared += !in;
    }
    if (ow == nw) continue;
    ow = __builtin_bswap32(ow);
    nw = __builtin_bswap32(nw);
    if (IsNan(ow) && IsNan(nw)) { ++nan_words; continue; }
    any = true;
    ++hist[addr];
    static int shown = 0;
    if (shown++ < 20) std::printf("case %ld: addr %08X orig %08X native %08X (special %d)\n", cs, addr, ow, nw, g_special);
  }
  bad += any;
}
void RunCold() {
  PPCContext b = Args();
  std::memcpy(start, g_base + W, kSize);
  g_fell_back = false;
  g_expect_cold = true;
  SetMode(b, false);
  S::Run(b, g_base);
  b.fpscr.disableFlushModeUnconditional();
  if (g_fell_back) ++cold_ok; else ++cold_bad;
}

void Speed(const char* name, std::initializer_list<std::pair<int, bool>> list) {
  rng.seed(7);
  g_end = kAtoms;
  Fill(-1);
  g_special = 0;
  for (uint32_t i = 0; i < 0x400; i += 4) PutF(kResults + i, U(-1, 1));
  PutAxes(kTa); PutVec(kTa + 48, 3); PutAxes(kTb); PutVec(kTb + 48, 3);
  PutAxes(kBodyA + 64); PutAxes(kBodyB + 64);
  for (uint32_t b : {kBodyA, kBodyB}) for (uint32_t i = 48; i < 64; i += 4) PutF(b + i, 0.5);
  for (uint32_t i = 0; i < 48; i += 4) PutF(kQ + i, 0.5);
  PutF(kQ + 64, 1); PutF(kQ + 68, 1);
  Put32(kQ + 104, 0);
  uint32_t p = kAtoms;
  for (auto [t, on] : list) {
    const uint32_t q = p;
    if (t == 2 || t == 5) p = (p + 15) & ~15u, S::Put16(g_base, q, 0);
    const uint32_t at = p;
    Atom(p, t, on);
    if (t == 5) S::Put8(g_base, at + 2, 0);
    if (t == 17) S::Put8(g_base, at + 4, 1), S::Put8(g_base, at + 3, 0), PutF(at + 8, 5);
    if (t == 15 || t == 16) S::Put8(g_base, at + 3, 0), S::Put8(g_base, at + 4, 1), S::Put8(g_base, at + 6, 8);
  }
  g_end = p;
  g_expect_cold = false;
  g_fell_back = false;
  const uint32_t head = S::U32(g_base, kOutPtr);
  double best[2] = {1e9, 1e9};
  for (int k = 0; k < 30; ++k)
    for (int w = 0; w < 2; ++w) {
      PPCContext a = Args();
      SetMode(a, false);
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < 4000; ++i) {
        Put32(kOutPtr, head);
        a.r3.u64 = kAtoms; a.r4.u64 = g_end - kAtoms; a.r5.u64 = kQ; a.r6.u64 = kOutPtr;
        if (w) S::Run(a, g_base); else orig_sub_830CD1A8(a, g_base);
      }
      best[w] = std::min(best[w], std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / 4000);
    }
  std::printf("speed %s: original %.0f ns, native %.0f ns%s\n", name, best[0], best[1], g_fell_back ? " (FELL BACK)" : "");
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  Constants();
  if (argc > 3) {
    Speed("ragdoll (2 23 19 17 16 15 15 5)", {{2, true}, {23, false}, {19, false}, {17, true}, {16, true}, {15, true}, {15, true}, {5, true}});
    Speed("hinge (2 23 18 17 14 12 5)", {{2, true}, {23, false}, {18, false}, {17, true}, {14, true}, {12, true}, {5, true}});
    Speed("ball (3 5)", {{3, true}, {5, true}});
    Speed("ragdoll without 5", {{2, true}, {23, false}, {19, false}, {17, true}, {16, true}, {15, true}, {15, true}});
    return 0;
  }
  for (long c = 0; c < cases; ++c) {
    // The constants keep the game's shape; now and then other values of the ones that are free.
    if (One(4)) {
      PutF(S::kTwistMul, U(-2, 2)); PutF(S::kTwistMul + 4, U(-2, 2)); PutF(S::kTwistAdd, U(-3, 3)); PutF(S::kTwistAdd + 4, U(-3, 3));
      PutF(S::kTwistA, U(-1, 1)); PutF(S::kTwistB, U(-1, 1)); PutF(S::kMinCone, One(3) ? 0. : U(0, 1)); PutF(S::kEps, One(4) ? 0.001 : 1.1920929e-7);
      PutF(S::kAngle, One(2) ? 1. : U(-2, 2)); PutF(S::kHalfF, U(0.1, 1)); PutF(S::kOne, One(4) ? U(0.5, 2) : 1.);
      for (uint32_t i = 0; i < 16; i += 4) PutF(S::kWeights + i, U(0.5, 1.5));
    }
    Fill(-1);
    RunPair(c);
    if (c % 8 == 0) {
      Fill(int(c / 8 % 6));
      if (g_end != kAtoms) RunCold();
    }
  }
  std::printf("phys_solve_b: %ld cases, %ld mismatching, %ld FP-mode, %ld register mismatches; NaN/NaN words %ld; %ld to the original (r1), %ld wrongly\n",
              cases, bad, fp_bad, reg_bad, nan_words, fallback, fallback_bad);
  std::printf("  other lists: %ld to the original, %ld NOT; stores before a fallback: %ld; words stored outside Writes(): %ld\n", cold_ok, cold_bad,
              early_stores, undeclared);
  std::printf("  atoms (off / on):");
  for (int t = 0; t < 32; ++t) if (made[t][0] + made[t][1]) std::printf(" %d: %ld / %ld;", t, made[t][0], made[t][1]);
  std::puts("");
  for (auto& [a, n] : hist) std::printf("  hist %08X (output%+d): %ld\n", a, int(a - kOut), n);
  return bad || fp_bad || reg_bad || cold_bad || early_stores || undeclared || fallback_bad ? 1 : 0;
}
