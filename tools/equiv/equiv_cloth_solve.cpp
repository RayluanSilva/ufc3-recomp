// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_82660C18 (cloth distance constraints)
// and sub_826934C0 (cloth plane contacts) as the game compiles them (orig_cloth_solve.inc, the generated C++) vs
// ufc3::nf_cloth_solve::RunLinks / RunContacts, on random particles, links, contacts and constants (specials sometimes).
// The time base (mftb) is a counter set per case, the same for both runs.
// Usage: equiv_cloth_solve [cases] [seed]
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

#include "nf/cloth_solve.h"

#include "orig_cloth_solve.inc"

extern "C" void __imp__sub_82660C18(PPCContext& ctx, uint8_t* base) { orig_sub_82660C18(ctx, base); }
extern "C" void __imp__sub_826934C0(PPCContext& ctx, uint8_t* base) { orig_sub_826934C0(ctx, base); }
static uint64_t g_tb;
uint64_t rex::chrono::Clock::QueryGuestTickCount() { return g_tb; }

namespace {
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
float Val(double lo, double hi, int special_in) { return R() % special_in == 0 ? Special() : float(U(lo, hi)); }
void PutVec(uint32_t a, float x, float y, float z, float w) { PutF(a, x); PutF(a + 4, y); PutF(a + 8, z); PutF(a + 12, w); }

constexpr uint32_t W = 0x40000000, kSize = 0x40000, kStack = W + 0x30000;
uint8_t start[kSize], out_orig[kSize];
long hist[2][2];  // [function][NaN/NaN]

void PutConstants(bool odd) {
  namespace S = ufc3::nf_cloth_solve;
  PutF(S::kZero, odd && R() % 3 == 0 ? Special() : 0.f);
  if (odd && R() % 2) PutVec(S::kK, Val(-1, 1, 3), Val(-1, 1, 3), Val(-1, 1, 3), Val(-1, 1, 3));
  else PutVec(S::kK, 0.f, 0.f, 0.f, R() % 2 ? 1.f : 0.f);
  if (odd && R() % 3 == 0) PutVec(S::kHalf, Val(0, 1, 3), Val(0, 1, 3), Val(0, 1, 3), Val(0, 1, 3));
  else PutVec(S::kHalf, .5f, .5f, .5f, .5f);
}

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
      std::printf("%s case %ld: addr %08X (+%X) orig %08X native %08X\n", which ? "CONTACTS" : "LINKS", cs, addr, off, ow, nw);
    }
  }
  return any;
}

// Particles around a cloth: positions (16 bytes each) at pos, records (inverse mass at +4) at rec.
void FillParticles(uint32_t pos, uint32_t rec, uint32_t n, bool odd) {
  for (uint32_t i = 0; i < n; ++i) {
    PutVec(pos + 16 * i, Val(-1, 1, odd ? 16 : 4000), Val(0, 2, odd ? 16 : 4000), Val(-1, 1, odd ? 16 : 4000),
           R() % 2 ? 1.f : Val(-1, 1, 4));
    for (uint32_t k = 0; k < 16; k += 4) PutU32(rec + 16 * i + k, uint32_t(R()));
    PutF(rec + 16 * i + 4, R() % 8 == 0 ? 0.f : Val(0, 1, odd ? 6 : 1000));
    PutF(rec + 16 * i + 8, Val(0, 0.1, odd ? 6 : 1000));    // a radius
    PutF(rec + 16 * i + 12, Val(0, 1, odd ? 6 : 1000));    // a friction
  }
}

uint32_t fp_bad[2];
void RunPair(PPCContext a, void (*orig)(PPCContext&, uint8_t*), void (*native)(PPCContext&, uint8_t*), int which) {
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
  if (((fa ^ fb) | (a.fpscr.csr ^ b.fpscr.csr)) & decltype(a.fpscr)::GuestMask) ++fp_bad[which];
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  namespace S = ufc3::nf_cloth_solve;
  for (uint32_t i = 0; i < kSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
  long bad[2] = {}, fallback = 0, took = 0, contacts = 0, markers = 0, zero_len = 0;
  const uint32_t pos = W + 0x1000, rec = W + 0x5000, prev = W + 0x9000, links = W + 0xD000, cset = W + 0x11000,
                 cloth = W + 0x15000, thr = W + 0x16000, prof = W + 0x16100, recp = W + 0x16800;
  for (long c = 0; c < cases; ++c) {
    const bool odd = R() % 8 == 0;
    PutConstants(odd);
    const uint32_t np = 2 + uint32_t(R() % 200);
    FillParticles(pos, rec, np, odd);
    // --- sub_82660C18
    {
      const uint32_t n = R() % 32 == 0 ? 0 : 1 + uint32_t(R() % 120);
      for (uint32_t i = 0; i < n; ++i) {
        const uint32_t l = links + 12 * i;
        const uint16_t a = uint16_t(R() % np), b = uint16_t(R() % 16 == 0 ? a : R() % np);
        if (a == b) ++zero_len;
        PutU16(l, a);
        PutU16(l + 2, b);
        PutF(l + 4, Val(0, 0.5, odd ? 8 : 2000));
        PutF(l + 8, Val(0, 1, odd ? 8 : 2000));
      }
      PPCContext a{};
      a.r1.u64 = kStack;
      a.r3.u64 = R() % 64 == 0 ? uint64_t(-int64_t(R() % 3)) : n;
      a.r4.u64 = pos;
      a.r5.u64 = rec;
      a.r6.u64 = links;
      RunPair(a, orig_sub_82660C18, S::RunLinks, 0);
      if (Compare(0, c, a.r1.u32)) ++bad[0];
    }
    // --- sub_826934C0
    {
      FillParticles(prev, rec + 0x2000, np, odd);  // prev positions (the record words there unused)
      const uint32_t n = R() % 32 == 0 ? 0 : 1 + uint32_t(R() % 60);
      for (uint32_t i = 0; i < n; ++i) {
        const uint32_t p = cset + 0x100 + 48 * i;
        const float nx = float(U(-1, 1)), ny = float(U(-1, 1)), nz = float(U(-1, 1));
        const float l = std::sqrt(nx * nx + ny * ny + nz * nz) + 1e-6f;
        PutVec(p, Val(-1, 1, odd ? 16 : 4000), Val(0, 2, odd ? 16 : 4000), Val(-1, 1, odd ? 16 : 4000), Val(0, 1, 4));
        PutVec(p + 16, nx / l, ny / l, nz / l, R() % 2 ? 0.f : Val(-1, 1, 4));
        PutVec(p + 32, Val(-0.1, 0.1, odd ? 8 : 1000), Val(-0.1, 0.1, odd ? 8 : 1000), Val(-0.1, 0.1, odd ? 8 : 1000),
               Val(-1, 1, 4));
        PutU16(cset + 0x2000 + 2 * i, uint16_t(R() % np));
      }
      PutU32(cset + 0, cset + 0x100);
      PutU32(cset + 4, cset + 0x2000);
      PutU32(cset + 20, R() % 64 == 0 ? uint32_t(-int32_t(R() % 3)) : n);
      PutU32(cloth + 8, cloth + 0x100);
      PutU32(cloth + 0x100 + 52, rec);
      PutU32(cloth + 12, pos);
      PutU32(cloth + 24, prev);
      // the profiler buffer: live (cursor below the end) or not, sometimes one slot left
      PutU32(thr, thr + 0x40);
      PutU32(thr + 0x40 + 12, prof);
      const uint32_t cur = recp + 12 * uint32_t(R() % 4);
      const uint32_t end = R() % 2 ? cur : R() % 2 ? cur + 12 : cur + 120;
      if (cur < end) ++markers;
      PutU32(prof + 4, cur);
      PutU32(prof + 12, end);
      g_tb = R();
      PPCContext a{};
      a.r1.u64 = kStack - (R() % 64 == 0 ? 8 : 0);
      if (a.r1.u32 & 15) ++fallback;
      a.r3.u64 = cset;
      a.r4.u64 = cloth;
      a.r13.u64 = thr;
      a.f1.f64 = R() % 16 == 0 ? double(Special()) : R() % 8 == 0 ? U(-1, 1) : double(float(U(0, 1)));
      contacts += n;
      RunPair(a, orig_sub_826934C0, S::RunContacts, 1);
      if (Compare(1, c, a.r1.u32)) ++bad[1];
      if (std::memcmp(out_orig + (prev - W), start + (prev - W), 16 * np)) ++took;
    }
  }
  std::printf("cloth_links: %ld cases (%ld zero-length links), %ld mismatching, %u FP-mode mismatches; NaN/NaN words %ld\n",
              cases, zero_len, bad[0], fp_bad[0], hist[0][1]);
  std::printf("cloth_contacts: %ld cases (%ld contacts, %ld cases with one taken, %ld with live markers, %ld fallback), "
              "%ld mismatching, %u FP-mode mismatches; NaN/NaN words %ld\n",
              cases, contacts, took, markers, fallback, bad[1], fp_bad[1], hist[1][1]);
  {  // speed: 100 links / 50 contacts, the same input every time
    PutConstants(false);
    FillParticles(pos, rec, 200, false);
    PPCContext a{};
    a.r1.u64 = kStack; a.r3.u64 = 100; a.r4.u64 = pos; a.r5.u64 = rec; a.r6.u64 = links;
    PPCContext b{};
    b.r1.u64 = kStack; b.r3.u64 = cset; b.r4.u64 = cloth; b.r13.u64 = thr; b.f1.f64 = 0.5;
    PutU32(cset + 20, 50);
    PutU32(prof + 12, 0);  // markers off
    a.fpscr.InitHost();
    b.fpscr.InitHost();
    auto time = [&](PPCContext& ctx, auto fn, int reps) {
      std::memcpy(start, g_base + W, kSize);
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < reps; ++i) { PPCContext t = ctx; fn(t, g_base); }
      const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / reps;
      std::memcpy(g_base + W, start, kSize);
      return ns;
    };
    std::printf("speed links x100: original %.0f ns, native %.0f ns\n", time(a, orig_sub_82660C18, 2000),
                time(a, S::RunLinks, 2000));
    std::printf("speed contacts x50: original %.0f ns, native %.0f ns\n", time(b, orig_sub_826934C0, 2000),
                time(b, S::RunContacts, 2000));
  }
  return bad[0] || bad[1] || fp_bad[0] || fp_bad[1] ? 1 : 0;
}
