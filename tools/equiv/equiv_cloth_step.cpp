// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_826595F8 (cloth particle copy and
// sphere push) and sub_826600B8 (cloth point constraint) as the game compiles them (orig_cloth_step.inc, the generated C++) vs
// ufc3::nf_cloth_step::RunStep / RunPoint, on random particles, matrices, lists and constants (specials sometimes).
// The time base (mftb) is a value set per case, the same for both runs. The acos constants are fdlibm-like (the game's own are
// not available offline); its code is compared through the angle in every case with |cosine| < 1.
// Usage: equiv_cloth_step [cases] [seed] [speed]
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

#include "nf/cloth_step.h"

#include "orig_cloth_step.inc"

extern "C" void __imp__sub_826595F8(PPCContext& ctx, uint8_t* base) { orig_sub_826595F8(ctx, base); }
static uint64_t g_tb;
uint64_t rex::chrono::Clock::QueryGuestTickCount() { return g_tb; }

namespace {
namespace S = ufc3::nf_cloth_step;
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutU8(uint32_t a, uint32_t u) { g_base[a] = uint8_t(u); }
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
void PutU16(uint32_t a, uint32_t v) { const uint16_t u = __builtin_bswap16(uint16_t(v)); std::memcpy(g_base + a, &u, 2); }
void PutD(uint32_t a, double d) { uint64_t u; std::memcpy(&u, &d, 8); u = __builtin_bswap64(u); std::memcpy(g_base + a, &u, 8); }
float FromBits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
void PutF(uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); PutU32(a, u); }
// Special values as bit patterns (a float variable could quiet the signaling NaN).
uint32_t SpecialBits() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0x4F000000, 0xCF000000, 0x7F800000, 0xFF800000, 0x00800000, 0x7F7FFFFF};
  return b[R() % 14];
}
void PutVal(uint32_t a, double lo, double hi, int special_in) {
  if (R() % special_in == 0) PutU32(a, SpecialBits());
  else PutF(a, float(U(lo, hi)));
}
void PutVec(uint32_t a, float x, float y, float z, float w) { PutF(a, x); PutF(a + 4, y); PutF(a + 8, z); PutF(a + 12, w); }

constexpr uint32_t W = 0x40000000, kSize = 0x20000, kStack = W + 0x1C000;
uint8_t start[kSize], out_orig[kSize];
long hist[2][2];  // [function][NaN/NaN]
long region[2][32];  // differing words per 4 KiB of the window

void PutConstants(bool odd) {
  PutF(S::kZero, 0.f);
  PutF(S::kOne, 1.f);
  PutF(S::kDetEps, R() % 2 ? 1e-6f : 1.1920929e-7f);
  PutF(S::kPi, 3.14159265f);
  PutF(S::kDeg, 57.2957795f);
  PutF(S::kTurn, 360.f);
  PutVec(S::kRcp, 1.f, 1.f, 1.f, 1.f);
  for (int k : {80, 160})
    for (int i = 0; i < 4; ++i) PutU32(S::kSigns + k + 4 * i, ((i & 1) != 0) == (k == 160) ? 0x80000000u : 0u);
  const uint32_t a = S::kAcos;
  PutF(a, 0.f); PutF(a + 4, 1.f); PutF(a + 8, 2.f); PutF(a + 12, .5f);
  PutD(a + 16, 0.0); PutD(a + 24, M_PI / 2); PutD(a + 32, M_PI); PutD(a + 40, M_PI / 2);
  // (z + 2) * fdlibm's p (4 terms) and q, both over its last q coefficient
  const double p[4] = {1.66666666666666657415e-01, -3.25565818622400915405e-01, 2.01212532134862925881e-01, -4.00555345006794114027e-02};
  const double q[5] = {1.0, -2.40339491173441421878e+00, 2.02094576023350569471e+00, -6.88283971605453293030e-01, 7.70381505559019352791e-02};
  for (int i = 0; i < 5; ++i) PutD(a + 48 + 8 * i, ((i < 4 ? 2 * p[i] : 0) + (i ? p[i - 1] : 0)) / q[4]);
  for (int i = 0; i < 5; ++i) PutD(a + 88 + 8 * i, (2 * q[i] + (i ? q[i - 1] : 0)) / q[4]);
  if (odd && R() % 3 == 0) for (int i = 0; i < 4; ++i) PutVal(S::kHalf + 4 * i, 0, 1, 3);
  else PutVec(S::kHalf, .5f, .5f, .5f, .5f);
  for (int i = 0; i < 4; ++i) PutVal(S::kPointEps + 4 * i, 0, 1e-6, odd ? 4 : 1000000);
  if (odd) for (int i = 0; i < 4; ++i) PutVal(S::kPointMax + 4 * i, -1, 1, 3);
  else { const float m = R() % 2 ? 0.f : float(U(-1, 1)); PutVec(S::kPointMax, m, m, m, m); }
}

// A bone matrix (rotation rows, translation row), sometimes scaled, singular, with special values.
long singular;
void PutMatrix(uint32_t a, bool odd, double tr) {
  double q[4], l = 0;
  for (double& v : q) { v = U(-1, 1); l += v * v; }
  l = std::sqrt(l) + 1e-9;
  for (double& v : q) v /= l;
  const double x = q[0], y = q[1], z = q[2], w = q[3], s = R() % 8 ? 1.0 : U(0.1, 3);
  const double m[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)},
                          {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)},
                          {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)}};
  for (int i = 0; i < 3; ++i) PutVec(a + 16 * i, float(m[i][0] * s), float(m[i][1] * s), float(m[i][2] * s), 0.f);
  PutVec(a + 48, float(U(-tr, tr)), float(U(-tr, tr)), float(U(-tr, tr)), 1.f);
  if (R() % 24 == 0) { ++singular; std::memset(g_base + a + 16 * (R() % 3), 0, 16); }
  if (odd && R() % 3 == 0) for (int i = 0; i < 16; ++i) if (R() % 12 == 0) PutU32(a + 4 * i, SpecialBits());
}

bool Compare(int which, long cs, uint32_t sp) {
  bool any = false;
  const uint32_t frame = sp - S::kFrame + 160;  // the two products: kept by the native version
  for (uint32_t off = 0; off < kSize; off += 4) {
    const uint32_t addr = W + off;
    if (addr < sp && sp - addr <= 16384 && !(which == 0 && addr >= frame && addr < frame + 128)) continue;
    uint32_t ow, nw;
    std::memcpy(&ow, out_orig + off, 4);
    std::memcpy(&nw, g_base + addr, 4);
    if (ow == nw) continue;
    ow = __builtin_bswap32(ow);
    nw = __builtin_bswap32(nw);
    const bool nan2 = (ow & 0x7FFFFFFF) > 0x7F800000 && (nw & 0x7FFFFFFF) > 0x7F800000;
    // Two NaNs: payloads may differ, but a quiet one against a signaling one is a difference.
    const bool ok = nan2 && ((ow ^ nw) & 0x00400000) == 0;
    ++hist[which][ok];
    if (ok) continue;
    ++region[which][off >> 12];
    any = true;
    static int shown = 0;
    if (shown < 20) {
      ++shown;
      std::printf("%s case %ld: addr %08X (+%X) orig %08X native %08X\n", which ? "POINT" : "STEP", cs, addr, off, ow, nw);
    }
  }
  return any;
}

uint32_t fp_bad[2], reg_bad[2];
void RunPair(PPCContext a, void (*orig)(PPCContext&, uint8_t*), void (*native)(PPCContext&, uint8_t*), int which) {
  for (int i = 0; i < 19; ++i) (&a.r13)[i].u64 = i ? R() : a.r13.u64;
  for (int i = 0; i < 18; ++i) (&a.f14)[i].u64 = R();
  for (auto* v : {&a.v124, &a.v125, &a.v126, &a.v127}) for (uint32_t& u : v->u32) u = uint32_t(R());
  PPCContext b = a;
  const PPCContext in = a;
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
  if (((fa ^ fb) | (a.fpscr.csr ^ b.fpscr.csr)) & decltype(a.fpscr)::GuestMask) ++fp_bad[which];
  b.fpscr.disableFlushModeUnconditional();
  for (const PPCContext* c : {&a, &b})
    if (c->r1.u64 != in.r1.u64 || std::memcmp(&c->r13, &in.r13, 19 * 8) || std::memcmp(&c->f14, &in.f14, 18 * 8) ||
        std::memcmp(&c->v124, &in.v124, 64)) ++reg_bad[which];
  if (which == 0 && a.r3.u64 != b.r3.u64) ++reg_bad[which];
}
void Point(PPCContext& ctx, uint8_t* base) { S::RunPoint(ctx, base); }

constexpr uint32_t kObj = W + 0x100, kBufA = W + 0x200, kBufB = W + 0x240, kBones = W + 0x280, kThr = W + 0x300, kProf = W + 0x380,
                   kRec = W + 0x400, kList = W + 0x1000, kMats = W + 0x2000, kP1 = W + 0x4000, kN1 = W + 0x7000, kP2 = W + 0xA000,
                   kN2 = W + 0xD000, kPos = W + 0x10000, kPts = W + 0x11000, kBone = W + 0x12000;
long pushed, matched, live, fallback;

PPCContext StepCase(uint32_t n, bool odd, bool plain) {
  static const uint32_t strides[] = {12, 16, 16, 24, 32};
  const int sp_in = odd ? 24 : 1000000;
  for (int i = 0; i < 8; ++i) PutMatrix(kMats + 64 * i, odd, 0.5);
  PutU32(kBones + 8, kMats);
  const uint32_t s1 = plain ? 16 : strides[R() % 5], s2 = plain ? 16 : strides[R() % 5];
  const uint32_t t1 = plain ? 16 : strides[R() % 5], t2 = plain ? 16 : strides[R() % 5];
  const uint32_t shift = plain ? 0 : 4 * uint32_t(R() % 4);
  PutU32(kBufA + 8, kP1 + shift); PutU8(kBufA + 16, s1); PutU32(kBufA + 36, !plain && R() % 8 == 0 ? 0 : kN1); PutU8(kBufA + 44, t1);
  PutU32(kBufB + 8, kP2 + (plain ? 0 : 4 * uint32_t(R() % 4))); PutU8(kBufB + 16, s2);
  PutU32(kBufB + 36, !plain && R() % 8 == 0 ? 0 : kN2); PutU8(kBufB + 44, t2);
  const uint32_t f1 = plain ? 0 : uint32_t(R() % 20), f2 = plain ? 0 : uint32_t(R() % 20);
  PutU32(kObj + 48, f1); PutU32(kObj + 52, f2);
  if (!(R() % 16) && f1 * t1 == 0 && !plain) PutU32(kBufA + 36, 0);
  PutU32(kObj + 28, n);
  PutF(kObj + 44, 1.f);
  if (R() % 4 == 0 && !plain) PutVal(kObj + 44, 0.1, 2, sp_in);
  for (int k = 0; k < 2; ++k) {
    const uint32_t o = kObj + 72 + 64 * k;
    PutU32(o, uint32_t(R() % 8)); PutU32(o + 4, uint32_t(R() % 8));
    PutVal(o + 8, 0.2, 0.9, sp_in);
    if (odd && R() % 4 == 0) PutF(o + 8, float(std::ldexp(U(1, 2), -int(R() % 120))));  // tiny radii: the slow loop
    if (plain) { PutF(o + 12, -400.f); PutF(o + 16, float(U(400, 800))); }
    else { const double lo = U(-20, 160); PutF(o + 12, float(lo)); PutF(o + 16, float(lo + (R() % 16 ? U(5, 200) : 0))); }
    if (odd && R() % 6 == 0) PutVal(o + 12 + 4 * (R() % 2), 0, 180, 1);
    for (int i = 0; i < 3; ++i) { PutVal(o + 24 + 4 * i, -0.3, 0.3, sp_in); PutVal(o + 40 + 4 * i, -1, 1, sp_in); }
  }
  for (uint32_t i = 0; i < 0x2000; i += 4) {  // both source streams (at most 220 * 32 bytes)
    PutVal(kP1 + i, -0.8, 0.8, sp_in * 4);
    PutVal(kN1 + i, -1, 1, sp_in * 4);
  }
  if (odd && R() % 3 == 0) {  // a cloth shrunk to nothing around the origin, with tiny spheres
    const int e = -int(R() % 130);
    for (uint32_t i = 0; i < 0x2000; i += 4) PutF(kP1 + i, float(std::ldexp(U(-1, 1), e)));
    for (int i = 0; i < 8; ++i) PutVec(kMats + 64 * i + 48, 0.f, 0.f, 0.f, 1.f);
    for (int k = 0; k < 2; ++k) {
      PutF(kObj + 72 + 64 * k + 8, float(std::ldexp(U(0.5, 2), e)));
      for (int i = 0; i < 3; ++i) PutF(kObj + 72 + 64 * k + 24 + 4 * i, float(std::ldexp(U(-.3, .3), e)));
    }
  }
  uint32_t ne = 0;  // the list: ascending particle indices
  const uint32_t every = plain ? 2 : 1 + uint32_t(R() % 4);
  for (uint32_t i = 0; i < n; ++i)
    if (R() % every == 0) { PutU16(kList + 4 * ne, (R() & 0x7FFF) | (R() % 2 ? 0x8000 : 0)); PutU16(kList + 4 * ne + 2, i); ++ne; }
  for (uint32_t i = ne; i < ne + 4; ++i) { PutU16(kList + 4 * i, uint32_t(R())); PutU16(kList + 4 * i + 2, uint32_t(R() % 300)); }
  matched += ne;
  PutU32(kObj + 32, kList);
  PutU32(kObj + 36, R() % 16 || plain ? ne : uint32_t(R() % (ne + 3)));
  PutU32(kThr, kThr + 0x40);
  PutU32(kThr + 0x40 + 12, kProf);
  const uint32_t cur = kRec + 12 * uint32_t(R() % 4), end = plain || R() % 2 ? cur : cur + 12 * uint32_t(1 + R() % 4);
  live += cur < end;
  PutU32(kProf + 4, cur);
  PutU32(kProf + 12, end);
  PPCContext a{};
  a.r1.u64 = kStack - (!plain && R() % 64 == 0 ? 8 : 0);
  fallback += (a.r1.u32 & 15) != 0;
  for (uint32_t i = 0; i < 128; i += 4) PutVal(a.r1.u32 - S::kFrame + 160 + i, -1, 1, odd ? 16 : 100000);  // the stale products
  a.r3.u64 = kObj; a.r4.u64 = kBufA; a.r5.u64 = kBones; a.r6.u64 = !plain && R() % 32 == 0 ? kBufA : kBufB;
  a.r13.u64 = kThr;
  return a;
}

PPCContext PointCase(bool odd) {
  const int sp_in = odd ? 12 : 1000000;
  const uint32_t c = kList + 4 * uint32_t(R() % 64), i = uint32_t(R() % 200), j = uint32_t(R() % 60);
  static const uint32_t strides[] = {16, 32, 48, 12};
  PutU16(c, i); PutU16(c + 2, j);
  PutVal(c + 4, 0, 0.6, sp_in);
  const uint32_t st = strides[R() % 4];
  PutU32(kBone + 8, kPts); PutU8(kBone + 16, st);
  PutMatrix(kBone + 96, odd, 0.5);
  for (int k = 0; k < 4; ++k) {
    PutVal(((kPts + st * j) & ~15u) + 4 * k, -0.5, 0.5, sp_in);
    PutVal(kPos + 16 * i + 4 * k, -0.8, 0.8, sp_in);
  }
  const float s = float(U(0, 1));
  PutVec(kBone + 0x100, s, s, s, s);
  if (odd) for (int k = 0; k < 4; ++k) PutVal(kBone + 0x100 + 4 * k, 0, 1, 3);
  if (R() % 16 == 0) {  // the particle on the point
    for (int k = 0; k < 3; ++k) PutVec(kBone + 96 + 16 * k, k == 0, k == 1, k == 2, 0.f);
    PutVec(kBone + 144, 0.f, 0.f, 0.f, 0.f);
    std::memcpy(g_base + kPos + 16 * i, g_base + ((kPts + st * j) & ~15u), 16);
    if (R() % 2) PutVec(S::kPointEps, 0.f, 0.f, 0.f, 0.f);
  }
  PPCContext a{};
  a.r1.u64 = kStack;
  a.r3.u64 = kPos; a.r4.u64 = c; a.r5.u64 = kBone; a.r6.u64 = kBone + 0x100;
  return a;
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  for (uint32_t i = 0; i < kSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
  long bad[2] = {};
  for (long c = 0; c < cases; ++c) {
    const bool odd = R() % 4 == 0;
    PutConstants(odd);
    {
      const uint32_t n = R() % 32 == 0 ? 0 : 1 + uint32_t(R() % 200);
      const PPCContext a = StepCase(n, odd, false);
      RunPair(a, orig_sub_826595F8, S::RunStep, 0);
      if (Compare(0, c, a.r1.u32)) ++bad[0];
      // pushed: the destination differs from the plain copy
      const auto rd = [&](uint32_t x) { uint32_t u; std::memcpy(&u, g_base + x, 4); return __builtin_bswap32(u); };
      if (a.r6.u32 == kBufB) {
        const uint32_t s1 = g_base[kBufA + 16], s2 = g_base[kBufB + 16];
        const uint32_t x = rd(kBufA + 8) + rd(kObj + 48) * s1, y = rd(kBufB + 8) + rd(kObj + 52) * s2;
        for (uint32_t i = 0; i < n; ++i) pushed += std::memcmp(g_base + x + i * s1, g_base + y + i * s2, 12) != 0;
      }
    }
    for (int k = 0; k < 4; ++k) {
      const PPCContext a = PointCase(odd);
      RunPair(a, orig_sub_826600B8, Point, 1);
      if (Compare(1, c, a.r1.u32)) ++bad[1];
    }
  }
  std::printf("cloth_step_a: %ld cases (%ld listed, %ld pushed particles, %ld live markers, %ld fallback; %ld singular matrices), "
              "%ld mismatching, %u FP-mode, %u register mismatches; NaN/NaN words %ld\n",
              cases, matched, pushed, live, fallback, singular, bad[0], fp_bad[0], reg_bad[0], hist[0][1]);
  std::printf("cloth_point: %ld cases, %ld mismatching, %u FP-mode, %u register mismatches; NaN/NaN words %ld\n", cases * 4, bad[1],
              fp_bad[1], reg_bad[1], hist[1][1]);
  for (int w = 0; w < 2; ++w)
    for (int i = 0; i < 32; ++i) if (region[w][i]) std::printf("  %s: +%05X %ld words\n", w ? "point" : "step", i << 12, region[w][i]);
  if (argc > 3) {
    PutConstants(false);
    const auto time = [&](const PPCContext& in, auto fn, int reps) {
      double best = 1e30;
      std::memcpy(start, g_base + W, kSize);
      for (int r = 0; r < 15; ++r) {
        PPCContext t = in;
        t.fpscr.InitHost();
        t.fpscr.disableFlushModeUnconditional();
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < reps; ++i) { t.r3 = in.r3; t.r4 = in.r4; t.r5 = in.r5; t.r6 = in.r6; fn(t, g_base); asm volatile("" ::: "memory"); }
        best = std::min(best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / reps);
        t.fpscr.disableFlushModeUnconditional();
        std::memcpy(g_base + W, start, kSize);
      }
      return best;
    };
    for (uint32_t n : {20u, 200u}) {
      const PPCContext a = StepCase(n, false, true);
      const double o = time(a, orig_sub_826595F8, 1000), v = time(a, S::RunStep, 1000);
      std::printf("speed step x%u particles: original %.0f ns, native %.0f ns (%.2fx)\n", n, o, v, o / v);
    }
    // The caller's loop: 64 constraints on different particles (the calls overlap in the core, as in the game).
    const PPCContext p = PointCase(false);
    for (uint32_t i = 0; i < 64; ++i) {
      PutU16(kList + 16 * i, (i * 37) % 200);
      PutU16(kList + 16 * i + 2, i % 60);
      PutF(kList + 16 * i + 4, float(U(0, 0.6)));
    }
    for (uint32_t i = 0; i < 200 * 16; i += 4) PutF(kPos + i, float(U(-0.8, 0.8)));
    for (uint32_t i = 0; i < 60 * 48; i += 4) PutF(kPts + i, float(U(-0.5, 0.5)));
    void (*volatile po)(PPCContext&, uint8_t*) = orig_sub_826600B8;
    void (*volatile pn)(PPCContext&, uint8_t*) = Point;
    const auto loop = [&](void (*volatile& fn)(PPCContext&, uint8_t*)) {
      return [&fn](PPCContext& t, uint8_t* base) {
        const PPCContext in = t;
        for (uint32_t i = 0; i < 64; ++i) {
          t.r3 = in.r3; t.r5 = in.r5; t.r6 = in.r6;
          t.r4.u64 = kList + 16 * i;
          fn(t, base);
        }
      };
    };
    const double o = time(p, loop(po), 2000) / 64, v = time(p, loop(pn), 2000) / 64;
    std::printf("speed point: original %.1f ns, native %.1f ns (%.2fx)\n", o, v, o / v);
  }
  return bad[0] || bad[1] || fp_bad[0] || fp_bad[1] || reg_bad[0] || reg_bad[1] ? 1 : 0;
}
