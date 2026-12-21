// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_8265CC30 (+ sub_824BCC10, sub_824BCC50
// and the leaf sub_8265C980 it calls) and sub_8265C980 on its own, as the game compiles them (orig_cloth.inc, the generated C++),
// vs ufc3::nf_cloth::RunSurface / RunLeaf, on random body shapes, points and directions (outputs sometimes overlapping the inputs).
// Usage: equiv_cloth [cases] [seed]
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

#include "nf/cloth.h"

#include "orig_cloth.inc"

namespace {
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutF(uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
void PutU16(uint32_t a, uint16_t u) { u = __builtin_bswap16(u); std::memcpy(g_base + a, &u, 2); }
float Bits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
float Special() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0x4F000000, 0xCF000000, 0x7F800000, 0xFF800000};
  return Bits(b[R() % 12]);
}
float Odd() { return R() % 2 ? Special() : float(U(1e-38, 1e-18)) * (R() % 2 ? 1.f : -1.f); }  // specials or tiny
float Val(double lo, double hi, int special_in) { return R() % special_in == 0 ? Special() : float(U(lo, hi)); }
void PutVec(uint32_t a, float x, float y, float z, float w) { PutF(a, x); PutF(a + 4, y); PutF(a + 8, z); PutF(a + 12, w); }

// Plausible constants (their real values are not known offline), sometimes odd ones.
void PutConstants(bool odd) {
  using namespace ufc3::nf_cloth;
  for (uint32_t i = 0; i < 4; ++i) PutU32(kAbs + 4 * i, odd && R() % 4 == 0 ? uint32_t(R()) : 0x7FFFFFFFu);
  PutVec(kMask, 1.f, 1.f, 1.f, R() % 2 ? 0.f : 1.f);  // the compare mask to 1.0 / 0.0 per lane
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
  PutF(kOne, odd && R() % 3 == 0 ? Odd() : 1.f);
  PutF(kHalf, odd && R() % 3 == 0 ? Odd() : .5f);
  PutF(kTwo, odd && R() % 3 == 0 ? Odd() : 2.f);
  PutF(kC0, odd && R() % 3 == 0 ? Odd() : -1.f);
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  namespace C = ufc3::nf_cloth;
  constexpr uint32_t W = 0x40000000, kSize = 0x40000, kStack = 0x50010000;
  static uint8_t start[kSize], out_orig[kSize];
  // [0] surface other, [1] surface NaN/NaN, [2] leaf other, [3] leaf NaN/NaN; words: 0-3 point, 4-7 normal / leaf r5..r9, 8 rest
  static long hist[4][9];
  long bad[2] = {0, 0}, fp_bad[2] = {0, 0}, fallback[2] = {0, 0}, faces[6] = {}, sfaces[7] = {}, paths[4] = {}, aliased = 0;
  for (uint32_t i = 0; i < kSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
  for (long c = 0; c < cases; ++c) {
    const bool odd = R() % 8 == 0;
    PutConstants(odd);
    // The body shape.
    const uint32_t S = W + 0x1000 + 16 * uint32_t(R() % 16);
    const uint32_t dim = R() % 32 == 0 ? uint32_t(R() % 3) : 1 + uint32_t(R() % 64);
    const uint32_t stride = 2 * dim + uint32_t(R() % 12);
    PutU16(S + 12, uint16_t(dim));
    PutU16(S + 14, uint16_t(stride));
    const uint32_t data = W + 0x10000 + uint32_t(R() % 64);
    PutU32(S + 32, data);
    for (uint32_t f = 0; f < 6; ++f) PutU32(S + 44 + 4 * f, f * stride * (dim + 4) + uint32_t(R() % 8));
    for (uint32_t i = 0; i < 0x20000; i += 8) { const uint64_t v = R(); std::memcpy(g_base + 0x10000 + W + i, &v, 8); }
    {  // the matrix: a random rotation + translation (sometimes odd values); the scale
      double q[4], n = 0;
      for (double& v : q) { v = U(-1, 1); n += v * v; }
      n = std::sqrt(n);
      for (double& v : q) v /= n;
      const double x = q[0], y = q[1], z = q[2], w = q[3];
      const double m[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)},
                              {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)},
                              {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)}};
      for (int r = 0; r < 3; ++r) PutVec(S + 80 + 16 * r, float(m[r][0]), float(m[r][1]), float(m[r][2]), 0.f);
      PutVec(S + 128, float(U(-50, 50)), float(U(-50, 50)), float(U(-50, 50)), 1.f);
      if (odd) for (uint32_t e = 0; e < 16; ++e) if (R() % 6 == 0) PutF(S + 80 + 4 * e, Special());
      const float sc = float(dim) + float(U(-1, 1));
      PutVec(S + 144, R() % 24 ? sc : Special(), R() % 24 ? sc : Special(), R() % 24 ? sc : Special(),
             R() % 24 ? float(U(8, 300)) : R() % 2 ? Special() : float(U(1e30, 1e38)));
    }
    // The point, near the body.
    const uint32_t P = W + 0x31000 + 16 * uint32_t(R() % 4);
    const bool zero_dir = R() % 32 == 0;
    {
      const float ax = R() % 8 == 0 ? 0.f : float(U(-2, 2)), ay = R() % 8 == 0 ? 0.f : float(U(-2, 2)),
                  az = R() % 8 == 0 ? 0.f : float(U(-2, 2));
      // point = row3-ish offset + a direction (sometimes on an axis, sometimes zero length in local space)
      PutVec(P, Val(-60, 60, 40) + ax, Val(-60, 60, 40) + ay, Val(-60, 60, 40) + az, R() % 16 ? 1.f : Special());
      if (zero_dir) {  // local = 0: the point at the inverse transform of 0 is not easy; take the matrix's translation zero instead
        PutVec(S + 128, 0.f, 0.f, 0.f, 0.f);
        PutVec(P, 0.f, R() % 2 ? 0.f : -0.f, 0.f, 1.f);
      }
    }
    PPCContext a{};
    a.r1.u64 = kStack - (R() % 64 == 0 ? 8 : 0);
    a.r3.u64 = S;
    a.r4.u64 = P;
    a.r6.u64 = W + 0x32000 + 4 * uint32_t(R() % 16);
    a.r7.u64 = W + 0x33000 + 4 * uint32_t(R() % 16);
    switch (R() % 16) {  // overlaps
      case 0: a.r6.u64 = S + 80 + 16 * uint32_t(R() % 5); ++aliased; break;  // the point output over the matrix / scale
      case 1: a.r7.u64 = a.r6.u64; ++aliased; break;
      case 2: a.r6.u64 = P; ++aliased; break;
      case 3: a.r7.u64 = S + 80 + 16 * uint32_t(R() % 5); ++aliased; break;
      default: break;
    }
    a.f1.f64 = U(-1, 1);
    {  // which face the surface probe takes (diagnostic: the native version's own first window)
      PPCContext t = a;
      C::W1Out w1;
      const uint32_t m = S + 80;
      C::Consts K;
      C::LoadConsts(g_base, K);
      C::Window1(t, C::Ld(g_base, P), C::Ld(g_base, m), C::Ld(g_base, m + 16), C::Ld(g_base, m + 32), C::Ld(g_base, m + 48),
                 C::Ld(g_base, S + 144), K, w1);
      ++sfaces[w1.axis < 3 ? 2 * w1.axis + w1.below : 6];
    }
    PPCContext b = a;
    const uint32_t out_p = a.r6.u32, out_n = a.r7.u32;
    const bool flush = R() & 1;
    std::memcpy(start, g_base + W, kSize);
    if (flush) a.fpscr.enableFlushMode(); else a.fpscr.disableFlushMode();
    orig_sub_8265CC30(a, g_base);
    const uint32_t fp_a = a.fpscr.csr;
    std::memcpy(out_orig, g_base + W, kSize);
    std::memcpy(g_base + W, start, kSize);
    {  // which path the native version takes (diagnostic: its fast window on a copy)
      PPCContext t = b;
      C::Consts K;
      C::LoadConsts(g_base, K);
      C::Mid md;
      if (!(t.r1.u32 & 15)) ++paths[C::FastAll(t, g_base, K, md)];
      std::memcpy(g_base + W, start, kSize);
    }
    if (flush) b.fpscr.enableFlushMode(); else b.fpscr.disableFlushMode();
    if (!C::RunSurface(b, g_base)) {
      ++fallback[0];
      orig_sub_8265CC30(b, g_base);
    }
    const uint32_t fp_b = b.fpscr.csr;
    auto compare = [&](int which, uint32_t o1, uint32_t o2, long cs) {
      bool any = false;
      for (uint32_t off = 0; off < kSize; off += 4) {
        uint32_t ow, nw;
        std::memcpy(&ow, out_orig + off, 4);
        std::memcpy(&nw, g_base + W + off, 4);
        if (ow == nw) continue;
        any = true;
        ow = __builtin_bswap32(ow);
        nw = __builtin_bswap32(nw);
        const bool nan2 = (ow & 0x7F800000) == 0x7F800000 && (ow & 0x7FFFFF) && (nw & 0x7F800000) == 0x7F800000 && (nw & 0x7FFFFF);
        const uint32_t addr = W + off;
        int word = 8;
        if (addr - (o1 & ~15u) < 16) word = int((addr - (o1 & ~15u)) / 4);
        else if (o2 && addr - (o2 & ~15u) < 16) word = 4 + int((addr - (o2 & ~15u)) / 4);
        ++hist[2 * which + nan2][word];
        static int shown = 0;
        if (!nan2 && shown < 16) {
          ++shown;
          std::printf("%s case %ld: addr %08X word %d orig %08X native %08X\n", which ? "LEAF" : "SURFACE", cs, addr, word, ow, nw);
        }
      }
      return any;
    };
    if (compare(0, out_p, out_n, c)) ++bad[0];
    if ((fp_a ^ fp_b) & decltype(a.fpscr)::GuestMask) ++fp_bad[0];

    // The leaf on its own: a direction (normalized or not, on axes, ties, specials) and five outputs (sometimes over it).
    {
      const uint32_t D = W + 0x34000 + 4 * uint32_t(R() % 8);
      float d[4];
      for (float& v : d) v = float(U(-1, 1));
      if (R() % 4 == 0) d[R() % 3] = R() % 2 ? 0.f : -0.f;
      if (R() % 6 == 0) { const uint32_t i = uint32_t(R() % 3), j = (i + 1 + uint32_t(R() % 2)) % 3; d[j] = R() % 2 ? d[i] : -d[i]; }
      if (R() % 8 == 0) d[R() % 4] = Special();
      if (R() % 4 == 0) {  // normalized as the surface probe feeds it
        const double n = std::sqrt(double(d[0]) * d[0] + double(d[1]) * d[1] + double(d[2]) * d[2]);
        if (n > 0) for (int i = 0; i < 3; ++i) d[i] = float(d[i] / n);
      }
      PutVec(D, d[0], d[1], d[2], d[3]);
      PPCContext la{};
      la.r1.u64 = kStack - (R() % 64 == 0 ? 4 : 0);
      la.r3.u64 = S;
      la.r4.u64 = D;
      const uint32_t o = W + 0x35000;
      la.r5.u64 = o + 4 * uint32_t(R() % 4);
      la.r6.u64 = o + 16 + 4 * uint32_t(R() % 4);
      la.r7.u64 = o + 32 + 4 * uint32_t(R() % 4);
      la.r8.u64 = o + 48 + 4 * uint32_t(R() % 4);
      la.r9.u64 = o + 64 + 4 * uint32_t(R() % 4);
      if (R() % 8 == 0) la.r5.u64 = D + 4 * uint32_t(R() % 4);  // the face over the direction (re-read after it)
      if (R() % 16 == 0) la.r5.u64 = S + 144 + 4 * uint32_t(R() % 4);  // ... over the scale (read after it)
      if (R() % 16 == 0) la.r6.u64 = la.r9.u64;
      PPCContext lb = la;
      const uint32_t r5 = la.r5.u32;
      const bool lflush = R() & 1;
      std::memcpy(start, g_base + W, kSize);
      if (lflush) la.fpscr.enableFlushMode(); else la.fpscr.disableFlushMode();
      sub_8265C980(la, g_base);
      const uint32_t lfp_a = la.fpscr.csr;
      std::memcpy(out_orig, g_base + W, kSize);
      std::memcpy(g_base + W, start, kSize);
      if (lflush) lb.fpscr.enableFlushMode(); else lb.fpscr.disableFlushMode();
      if (!C::RunLeaf(lb, g_base)) {
        ++fallback[1];
        sub_8265C980(lb, g_base);
      }
      const uint32_t lfp_b = lb.fpscr.csr;
      uint32_t face;
      std::memcpy(&face, out_orig + (r5 - W), 4);
      face = __builtin_bswap32(face);
      if (face < 6) ++faces[face];
      if (compare(1, r5 & ~15u, 0, c)) ++bad[1];
      if ((lfp_a ^ lfp_b) & decltype(la.fpscr)::GuestMask) ++fp_bad[1];
    }
  }
  std::printf("cloth_surface: %ld cases (%ld with overlapping outputs, %ld fallback; faces %ld %ld %ld %ld %ld %ld), %ld mismatching, "
              "%ld FP-mode mismatches\n", cases, aliased, fallback[0], sfaces[0], sfaces[1], sfaces[2], sfaces[3], sfaces[4], sfaces[5],
              bad[0], fp_bad[0]);
  std::printf("cloth_surface paths: fast %ld, slow %ld, fast + slow tail %ld, original %ld\n", paths[0], paths[1], paths[2], paths[3]);
  std::printf("cloth_texel: %ld cases (%ld fallback; faces %ld %ld %ld %ld %ld %ld), %ld mismatching, %ld FP-mode mismatches\n",
              cases, fallback[1], faces[0], faces[1], faces[2], faces[3], faces[4], faces[5], bad[1], fp_bad[1]);
  long other = 0;
  for (int k = 0; k < 4; ++k) {
    std::printf("%s %s by word:", k & 2 ? "texel  " : "surface", k & 1 ? "NaN/NaN" : "other  ");
    for (int w = 0; w < 9; ++w) std::printf(" %ld", hist[k][w]);
    std::printf("\n");
    if (!(k & 1)) for (long v : hist[k]) other += v;
  }
  std::printf("words differing other than NaN vs NaN: %ld\n", other);
  return other || fp_bad[0] || fp_bad[1] ? 1 : 0;
}
