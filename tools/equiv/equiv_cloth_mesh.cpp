// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_82663618 (cloth two-bone vertex
// transform) and sub_8265D388 (four surface probes + distances, with the original probe sub_8265CC30 and its callees) as the
// game compiles them (orig_cloth_mesh.inc, the generated C++) vs ufc3::nf_cloth_mesh::RunMesh / Surface4Spec::Lean, on random
// inputs (specials sometimes, outputs over the inputs sometimes). The native probes run in both ways: directly (the probe's
// mode lean) and through the hooked guest function (off: here the original probe).
// The time base (mftb) is a counter set per case, the same for both runs.
// Usage: equiv_cloth_mesh [cases] [seed] [speed]
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

#include "native_fn.h"

namespace ufc3::native_fn {  // the shim has no mode cells: the probe's mode is set per case
inline Mode g_mode = Mode::kOff;
template <class Spec>
inline Mode CachedMode() { return g_mode; }
}  // namespace ufc3::native_fn

#include "nf/cloth_mesh.h"

#include "orig_cloth_mesh.inc"

static bool g_native_probe;  // the hooked probe: the original, or cloth.h's native version (speed only)
static long g_hook_calls;
extern "C" void __imp__sub_82663618(PPCContext& ctx, uint8_t* base) { orig_sub_82663618(ctx, base); }
extern "C" void __imp__sub_8265D388(PPCContext& ctx, uint8_t* base) { orig_sub_8265D388(ctx, base); }
extern "C" void __imp__sub_8265CC30(PPCContext& ctx, uint8_t* base) { orig_sub_8265CC30(ctx, base); }
extern "C" void sub_8265CC30(PPCContext& ctx, uint8_t* base) {
  ++g_hook_calls;
  if (!g_native_probe || !ufc3::nf_cloth::RunSurface(ctx, base)) orig_sub_8265CC30(ctx, base);
}
static uint64_t g_tb;
uint64_t rex::chrono::Clock::QueryGuestTickCount() { return g_tb; }

namespace {
namespace C = ufc3::nf_cloth;
namespace M = ufc3::nf_cloth_mesh;
using ufc3::native_fn::Mode;
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
void PutU16(uint32_t a, uint16_t u) { u = __builtin_bswap16(u); std::memcpy(g_base + a, &u, 2); }
float Bits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
void PutF(uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); PutU32(a, u); }
float Special() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0x4F000000, 0xCF000000, 0x7F800000, 0xFF800000, 0x00800000, 0x7F7FFFFF};
  return Bits(b[R() % 14]);
}
float Odd() { return R() % 2 ? Special() : float(U(1e-38, 1e-18)) * (R() % 2 ? 1.f : -1.f); }  // specials or tiny
float Val(double lo, double hi, int special_in) { return R() % special_in == 0 ? Odd() : float(U(lo, hi)); }
void PutVec(uint32_t a, float x, float y, float z, float w) { PutF(a, x); PutF(a + 4, y); PutF(a + 8, z); PutF(a + 12, w); }

constexpr uint32_t W = 0x40000000, kSize = 0x40000, kStack = W + 0x3C000;
uint8_t start[kSize], out_orig[kSize];

void PutConstants(bool odd) {  // as equiv_cloth.cpp
  using namespace ufc3::nf_cloth;
  for (uint32_t i = 0; i < 4; ++i) PutU32(kAbs + 4 * i, odd && R() % 4 == 0 ? uint32_t(R()) : 0x7FFFFFFFu);
  PutVec(kMask, 1.f, 1.f, 1.f, R() % 2 ? 0.f : 1.f);
  if (odd && R() % 3 == 0) PutVec(kMask, Bits(uint32_t(R())), Bits(uint32_t(R())), Bits(uint32_t(R())), Bits(uint32_t(R())));
  if (odd && R() % 2) PutVec(kWeights, float(R() % 9), float(R() % 9), float(R() % 9), Val(-2, 9, 4));
  else PutVec(kWeights, 1.f, 4.f, 2.f, 0.f);
  if (odd && R() % 2) PutVec(kW, Val(-1, 1, 3), Val(-1, 1, 3), Val(-1, 1, 3), Val(-1, 1, 3));
  else PutVec(kW, 0.f, 0.f, 0.f, R() % 2 ? 1.f : 0.f);
  PutVec(kRcp, 1.f, 1.f, 1.f, 1.f);
  PutVec(kRsq, .5f, .5f, .5f, .5f);
  if (odd && R() % 3 == 0) PutVec(kRsq, Val(0, 1, 3), Val(0, 1, 3), Val(0, 1, 3), Val(0, 1, 3));
  PutVec(kOff, 1.f, 1.f, 1.f, R() % 2 ? 0.f : 1.f);
  PutVec(kMagic, 131072.f, 131072.f, 131072.f, 131072.f);
  if (odd && R() % 3 == 0) { const float m = R() % 2 ? 8388608.f : Val(0, 1e6, 3); PutVec(kMagic, m, m, m, m); }
  PutF(kZero, odd && R() % 3 == 0 ? Special() : 0.f);
  PutF(kOne, odd && R() % 3 == 0 ? (R() % 2 ? Odd() : float(U(-3, 3))) : 1.f);
  PutF(kHalf, odd && R() % 3 == 0 ? Odd() : .5f);
  PutF(kTwo, odd && R() % 3 == 0 ? Odd() : 2.f);
  PutF(kC0, odd && R() % 3 == 0 ? Odd() : -1.f);
}
void PutMatrix(uint32_t a, bool odd, double t) {  // a random rotation + translation (sometimes odd values)
  double q[4], n = 0;
  for (double& v : q) { v = U(-1, 1); n += v * v; }
  n = std::sqrt(n);
  for (double& v : q) v /= n;
  const double x = q[0], y = q[1], z = q[2], w = q[3];
  const double m[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)},
                          {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)},
                          {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)}};
  for (int r = 0; r < 3; ++r) PutVec(a + 16 * r, float(m[r][0]), float(m[r][1]), float(m[r][2]), 0.f);
  PutVec(a + 48, float(U(-t, t)), float(U(-t, t)), float(U(-t, t)), 1.f);
  if (odd) for (uint32_t e = 0; e < 16; ++e) if (R() % 6 == 0) PutF(a + 4 * e, Odd());
}

// An output over the weight list makes indices of float bits: the stores then land up to 16 MB past the window. Those pages are
// zeroed before each run, or the second run would read what the first one left there.
bool g_stray;
void ClearStray() {
  if (g_stray) madvise(g_base + W + kSize, 0x1100000, MADV_DONTNEED);
}

long hist[2][2][5], bad[2], fp_bad[2], reg_bad[2];  // hist: [function][NaN/NaN][vector element of the word, 4 = a distance]
void RunPair(PPCContext a, void (*orig)(PPCContext&, uint8_t*), void (*native)(PPCContext&, uint8_t*), int which, long cs) {
  PPCContext b = a;
  const PPCContext in = a;
  const bool flush = R() & 1;
  std::memcpy(start, g_base + W, kSize);
  a.fpscr.InitHost();
  if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
  ClearStray();
  orig(a, g_base);
  const uint32_t fa = a.fpscr.getcsr();
  std::memcpy(out_orig, g_base + W, kSize);
  std::memcpy(g_base + W, start, kSize);
  b.fpscr.InitHost();
  if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
  ClearStray();
  native(b, g_base);
  const uint32_t fb = b.fpscr.getcsr();
  b.fpscr.disableFlushModeUnconditional();
  if (((fa ^ fb) | (a.fpscr.csr ^ (fb & decltype(a.fpscr)::GuestMask))) & decltype(a.fpscr)::GuestMask) ++fp_bad[which];
  if (b.r1.u64 != in.r1.u64 || std::memcmp(&b.r13, &in.r13, sizeof(b.r13) * 19) || std::memcmp(&b.f14, &in.f14, sizeof(b.f14) * 18))
    ++reg_bad[which];
  bool any = false;
  const uint32_t sp = in.r1.u32;
  if (std::memcmp(out_orig, g_base + W, kSize) == 0) return;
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
    ++hist[which][nan2][which && addr - in.r8.u32 < 16 ? 4 : (addr >> 2) & 3];
    if (nan2) continue;
    any = true;
    static int shown = 0;
    if (shown < 20) {
      ++shown;
      std::printf("%s case %ld: addr %08X (+%X) orig %08X native %08X\n", which ? "SURFACE4" : "MESH", cs, addr, off, ow, nw);
    }
  }
  if (any) ++bad[which];
}

// --- the inputs of sub_82663618
constexpr uint32_t kL = W + 0x100, kA = W + 0x200, kB = W + 0x400, kT = W + 0x600, kThr = W + 0x800, kProf = W + 0x900,
                   kRec = W + 0xA00, kList = W + 0x1000, kVerts = W + 0x2000;
long m_live, m_alias, m_fallback, m_entries, m_counts[6];
PPCContext MeshCase(bool odd) {
  static const uint32_t strides[] = {16, 16, 32, 48, 64, 12, 0, 255};
  const uint32_t nv = 1 + uint32_t(R() % 100);
  const uint32_t n = R() % 4 == 0 ? uint32_t(R() % 9) : uint32_t(R() % 100);
  ++m_counts[std::min(n, 5u)];
  m_entries += n;
  uint32_t vb[3];
  int k = 0;
  for (const uint32_t o : {kA, kB, kT}) {
    vb[k] = kVerts + 0x6800 * k + 4 * uint32_t(R() % 4 == 0 ? R() % 4 : 0);
    PutU32(o + 8, vb[k]);
    g_base[o + 16] = uint8_t(strides[R() % 8]);
    PutMatrix(o + (k == 2 ? 160 : 96), odd, 5);
    ++k;
  }
  for (uint32_t a = kVerts; a < kVerts + 0xD000; a += 16)
    PutVec(a, Val(-2, 2, odd ? 16 : 4000), Val(-2, 2, odd ? 16 : 4000), Val(-2, 2, odd ? 16 : 4000), R() % 2 ? 1.f : Val(-1, 1, 4));
  for (uint32_t i = 0; i < n; ++i) {
    PutU16(kList + 8 * i, uint16_t(R() % nv));
    PutU16(kList + 8 * i + 2, uint16_t(R()));
    PutF(kList + 8 * i + 4, R() % 8 == 0 ? float(R() % 2) : Val(0, 1, odd ? 6 : 1000));
  }
  PutU32(kL + 16, kList);
  PutU32(kL + 20, n);
  g_stray = false;
  if (R() % 8 == 0) {  // the output over a source (in place), a matrix, the weight list or its pointer
    ++m_alias;
    switch (R() % 5) {
      case 0: PutU32(kT + 8, vb[0]); break;
      case 1: PutU32(kT + 8, vb[1] + 16); break;
      case 2: PutU32(kT + 8, kT + 160); break;
      case 3: PutU32(kT + 8, kList); g_stray = true; break;
      default: PutU32(kT + 8, kL + 16); g_base[kT + 16] = 0; break;
    }
  }
  PutU32(kThr, kThr + 0x40);
  PutU32(kThr + 0x40 + 12, kProf);
  const uint32_t cur = kRec + 12 * uint32_t(R() % 4);
  const uint32_t end = R() % 2 ? cur : R() % 2 ? cur + 12 : cur + 120;
  if (cur < end) ++m_live;
  PutU32(kProf + 4, cur);
  PutU32(kProf + 12, end);
  g_tb = R();
  if (!M::KOk(C::U32(g_base, M::kOne))) ++m_fallback;
  PPCContext a{};
  a.r1.u64 = kStack - (R() % 64 == 0 ? 8 : 0);
  a.r3.u64 = kL;
  a.r4.u64 = kA;
  a.r5.u64 = R() % 32 == 0 ? kA : kB;
  a.r6.u64 = R() % 32 == 0 ? kB : kT;
  if (a.r6.u32 == kB) PutMatrix(kB + 160, odd, 5);
  a.r13.u64 = kThr;
  return a;
}

// --- the inputs of sub_8265D388
constexpr uint32_t kShape = W + 0x1000, kData = W + 0x10000, kPts = W + 0x31000, kOutP = W + 0x32000, kOutN = W + 0x33000,
                   kDist = W + 0x34000, kF1s = W + 0x35000;
long s_alias, s_misaligned, s_status[4], s_direct, s_faces[7];
PPCContext SurfaceCase(bool odd) {
  const uint32_t S = kShape + 16 * uint32_t(R() % 16);
  const uint32_t dim = R() % 32 == 0 ? uint32_t(R() % 3) : 1 + uint32_t(R() % 64), stride = 2 * dim + uint32_t(R() % 12);
  PutU16(S + 12, uint16_t(dim));
  PutU16(S + 14, uint16_t(stride));
  PutU32(S + 32, kData + uint32_t(R() % 64));
  for (uint32_t f = 0; f < 6; ++f) PutU32(S + 44 + 4 * f, f * stride * (dim + 4) + uint32_t(R() % 8));
  PutMatrix(S + 80, odd, 50);
  const float sc = float(dim) + float(U(-1, 1));
  const int sp = odd ? 6 : 200;
  PutVec(S + 144, R() % sp ? sc : Special(), R() % sp ? sc : Special(), R() % sp ? sc : Special(),
         R() % sp ? float(U(8, 300)) : R() % 2 ? Special() : float(U(1e30, 1e38)));
  const uint32_t P = kPts + 16 * uint32_t(R() % 4);
  if (R() % 16 == 0) PutVec(S + 128, 0.f, 0.f, 0.f, 0.f);  // points at the origin: a zero direction
  for (uint32_t i = 0; i < 4; ++i) {
    PutVec(P + 16 * i, Val(-60, 60, odd ? 10 : 400), Val(-60, 60, odd ? 10 : 400), Val(-60, 60, odd ? 10 : 400),
           R() % 16 ? 1.f : Special());
    if (R() % 16 == 0) PutVec(P + 16 * i, 0.f, R() % 2 ? 0.f : -0.f, 0.f, 1.f);
    if (R() % 16 == 0) PutVec(P + 16 * i, float(U(-1e-19, 1e-19)), float(U(-1e-19, 1e-19)), float(U(-1e-19, 1e-19)), 1.f);
    PutF(kF1s + 4 * i, Val(-1, 1, 8));
  }
  PPCContext a{};
  a.r1.u64 = kStack - (R() % 64 == 0 ? 8 : 0);
  if (a.r1.u32 & 15) ++s_misaligned;
  a.r3.u64 = S;
  a.r4.u64 = P + (R() % 16 == 0 ? 4 : 0);
  a.r5.u64 = kF1s;
  a.r6.u64 = kOutP + 4 * uint32_t(R() % 16);
  a.r7.u64 = kOutN + 4 * uint32_t(R() % 16);
  a.r8.u64 = kDist + 4 * uint32_t(R() % 8);
  switch (R() % 24) {  // overlaps
    case 0: a.r6.u64 = P; ++s_alias; break;
    case 1: a.r6.u64 = P + 16; ++s_alias; break;
    case 2: a.r7.u64 = a.r6.u64; ++s_alias; break;
    case 3: a.r7.u64 = P + 16; ++s_alias; break;
    case 4: a.r6.u64 = S + 80 + 16 * uint32_t(R() % 2); ++s_alias; break;
    case 5: a.r7.u64 = S + 80 + 16 * uint32_t(R() % 2); ++s_alias; break;
    case 6: a.r8.u64 = P + 4 * uint32_t(R() % 8); ++s_alias; break;
    default: break;
  }
  return a;
}
void CountPaths(const PPCContext& in) {  // diagnostic: cloth.h's fast window per probe, on the unchanged memory
  std::memcpy(start, g_base + W, kSize);
  C::Consts K;
  PPCContext t = in;
  t.fpscr.InitHost();
  t.fpscr.disableFlushModeUnconditional();
  C::LoadConsts(g_base, K);
  for (uint32_t i = 0; i < 4; ++i) {
    M::SetProbeArgs(t, {in.r3.u32, in.r4.u32, in.r6.u32, in.r7.u32}, i);
    C::Mid md;
    const int s = C::FastAll(t, g_base, K, md);
    ++s_status[s];
    if (s == 0) ++s_faces[md.face];
  }
  std::memcpy(g_base + W, start, kSize);
}

void Speed() {
  std::memcpy(start, g_base + W, kSize);
  auto time = [&](const PPCContext& in, auto fn, int reps) {
    double best = 1e30;
    for (int k = 0; k < 15; ++k) {
      PPCContext c = in;
      c.fpscr.InitHost();
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < reps; ++i) {
        c.r1 = in.r1; c.r3 = in.r3; c.r4 = in.r4; c.r5 = in.r5; c.r6 = in.r6; c.r7 = in.r7; c.r8 = in.r8;
        fn(c, g_base);
      }
      best = std::min(best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / reps);
    }
    return best;
  };
  PutConstants(false);
  PPCContext m = MeshCase(false);
  m.r1.u64 = kStack; m.r5.u64 = kB; m.r6.u64 = kT;
  PutU32(kT + 8, kVerts + 0xD000);
  for (const uint32_t o : {kA, kB, kT}) g_base[o + 16] = 16;
  for (uint32_t i = 0; i < 100; ++i) { PutU16(kList + 8 * i, uint16_t(i)); PutF(kList + 8 * i + 4, float(U(0, 1))); }
  PutU32(kProf + 12, 0);  // markers off
  for (const uint32_t n : {4u, 20u, 100u}) {
    PutU32(kL + 20, n);
    const double o = time(m, orig_sub_82663618, 2000), v = time(m, M::RunMesh, 2000);
    std::printf("speed mesh x%u: original %.0f ns, native %.0f ns (%.2fx)\n", n, o, v, o / v);
  }
  PPCContext s;
  do {  // an ordinary case: every probe on the fast path
    PutConstants(false);
    s = SurfaceCase(false);
    s.r1.u64 = kStack;
    std::fill(std::begin(s_status), std::end(s_status), 0);
    CountPaths(s);
  } while (s_status[0] != 4 || s.r6.u32 < kOutP || s.r6.u32 >= kOutN || s.r7.u32 < kOutN || s.r7.u32 >= kDist || s.r8.u32 < kDist);
  g_native_probe = false;
  const double o = time(s, orig_sub_8265D388, 2000);
  g_native_probe = true;
  const double h = time(s, orig_sub_8265D388, 2000);
  ufc3::native_fn::g_mode = Mode::kLean;
  const double v = time(s, M::Surface4Spec::Lean, 2000);
  std::printf("speed surface4: original %.0f ns, original + native probe %.0f ns, native %.0f ns (%.2fx, %.2fx)\n", o, h, v,
              o / v, h / v);
  std::memcpy(g_base + W, start, kSize);
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  for (uint32_t i = 0; i < kSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
  if (argc > 3) { Speed(); return 0; }
  for (long c = 0; c < cases; ++c) {
    const bool odd = R() % 8 == 0;
    PutConstants(odd);
    RunPair(MeshCase(odd), orig_sub_82663618, M::RunMesh, 0, c);
    ClearStray();
    g_stray = false;
    PutConstants(odd);
    for (uint32_t i = 0; i < 0x400; i += 8) {  // new texels in places
      const uint64_t v = R();
      std::memcpy(g_base + kData + 8 * (R() % 0x3000), &v, 8);
    }
    const PPCContext s = SurfaceCase(odd);
    if (!(s.r1.u32 & 15)) CountPaths(s);
    const bool direct = R() % 4 != 0;
    s_direct += direct;
    ufc3::native_fn::g_mode = direct ? Mode::kLean : R() % 2 ? Mode::kOff : Mode::kVerifyLean;
    g_hook_calls = 0;
    RunPair(s, orig_sub_8265D388, M::Surface4Spec::Lean, 1, c);
    const long want = direct && !(s.r1.u32 & 15) ? 4 : 8;  // the original's four, and the native's when not direct
    if (g_hook_calls != want) { std::printf("case %ld: %ld probe calls, expected %ld\n", c, g_hook_calls, want); ++bad[1]; }
  }
  std::printf("cloth_mesh: %ld cases (%ld entries; counts 0..4: %ld %ld %ld %ld %ld; %ld overlapping, %ld live markers, %ld fallback), "
              "%ld mismatching, %ld FP-mode, %ld register mismatches\n", cases, m_entries, m_counts[0], m_counts[1], m_counts[2],
              m_counts[3], m_counts[4], m_alias, m_live, m_fallback, bad[0], fp_bad[0], reg_bad[0]);
  std::printf("cloth_surface4: %ld cases (%ld direct, %ld overlapping, %ld fallback; probes fast %ld, slow %ld, fast + slow tail %ld, original %ld; "
              "faces %ld %ld %ld %ld %ld %ld), %ld mismatching, %ld FP-mode, %ld register mismatches\n", cases, s_direct, s_alias, s_misaligned,
              s_status[0], s_status[1], s_status[2], s_status[3], s_faces[0], s_faces[1], s_faces[2], s_faces[3], s_faces[4],
              s_faces[5], bad[1], fp_bad[1], reg_bad[1]);
  for (int w = 0; w < 2; ++w)
    for (int k = 0; k < 2; ++k)
      std::printf("%s %s by element (x y z w, distance): %ld %ld %ld %ld %ld\n", w ? "surface4" : "mesh    ", k ? "NaN/NaN" : "other  ",
                  hist[w][k][0], hist[w][k][1], hist[w][k][2], hist[w][k][3], hist[w][k][4]);
  return bad[0] || bad[1] || fp_bad[0] || fp_bad[1] || reg_bad[0] || reg_bad[1] ? 1 : 0;
}
