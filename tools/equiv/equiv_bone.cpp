// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_82D592C8 (+ the getter sub_8228DCF8 and
// mat4_mul sub_82221EA8 it calls) as the game compiles them (orig_bone.inc, the generated C++) vs ufc3::nf_bone_compose::Run, on
// random skeletons. The listener's two callbacks and the provider's getter are host stubs reached through the generated code's
// own indirect-call table: they count their calls and touch the matrices, so order and count show in the compared memory.
// Usage: equiv_bone [cases] [seed]
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

#include "nf/bone_compose.h"

#include "orig_bone.inc"

namespace rex::runtime {
PPCFunc* ResolveIndirectFunction(uint32_t a) {
  std::printf("unresolved indirect call %08X\n", a);
  std::abort();
}
}  // namespace rex::runtime

namespace {
uint8_t* g_base;
std::mt19937_64 rng;
constexpr uint32_t W = 0x40000000;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutF(uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
uint32_t GetU32(uint32_t a) { uint32_t u; std::memcpy(&u, g_base + a, 4); return __builtin_bswap32(u); }
float Bits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
float Special() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0x4F000000, 0xCF000000, 0x7F800000};
  return Bits(b[R() % 11]);
}
float Val() { return R() % 64 ? float(U(-2, 2)) : Special(); }

constexpr uint32_t kListener = W + 0xA000, kVt = W + 0xA100, kProvider = W + 0x3000, kPvt = W + 0x3100;
constexpr uint32_t kFnPre = 0x82300000, kFnPost = 0x82300010, kFnGet = 0x82300020, kLog = W + 0xB000;
// Listener slot 1 (before): counts, and nudges the first local matrix (read after it by both versions).
void StubPre(PPCContext& ctx, uint8_t*) {
  PutU32(kLog, GetU32(kLog) * 3 + 1);
  const uint32_t s = ctx.r4.u32;
  PutF(GetU32(s + 176) + 4, float(GetU32(kLog) % 7));
}
// Listener slot 2 (after): counts, and copies the first skinning word out (written before it by both versions).
void StubPost(PPCContext& ctx, uint8_t*) {
  PutU32(kLog, GetU32(kLog) * 5 + 2);
  const uint32_t s = ctx.r4.u32;
  PutU32(kLog + 4, GetU32(GetU32(s + 4 * (GetU32(s + 860) + 213))));
}
// The provider's getter: r3 = a matrix chosen by the index in r4.
void StubGet(PPCContext& ctx, uint8_t*) {
  PutU32(kLog + 8, GetU32(kLog + 8) + 1);
  ctx.r3.u64 = W + 0x7000 + 64 * (ctx.r4.u32 % 8);
}
void Register(uint32_t addr, PPCFunc* f) {
  std::memcpy(g_base + REX_IMAGE_BASE + REX_IMAGE_SIZE + uint64_t(addr - REX_CODE_BASE) * 2, &f, sizeof(f));
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  namespace E = ufc3::nf_euler_mat4;
  constexpr uint32_t kSize = 0x90000, kStack = 0x50010000;
  static uint8_t start[kSize], out_orig[kSize];
  Register(kFnPre, StubPre);
  Register(kFnPost, StubPost);
  Register(kFnGet, StubGet);
  long bad = 0, fp_bad = 0, early = 0, listened = 0, provided = 0, aliased = 0;
  static long hist[2][3];
  for (long c = 0; c < cases; ++c) {
    const bool odd = R() % 8 == 0;
    PutF(E::kZero, odd && (R() & 1) ? Special() : 0.f);
    PutF(E::kOne, odd && (R() & 1) ? Special() : 1.f);
    if (c == 0) for (uint32_t i = 0; i < kSize; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
    for (uint32_t a = W + 0x7000; a < W + 0x7200; a += 4) PutF(a, Val());
    // The skeleton.
    const uint32_t S = W + 0x1000;
    for (uint32_t a = S; a < S + 1400; a += 4) PutU32(a, uint32_t(R()));
    for (uint32_t a = S + 32; a < S + 160; a += 4) PutF(a, Val());
    const int32_t count = R() % 16 == 0 ? int32_t(R() % 2) - 1 : int32_t(1 + R() % 40);
    PutU32(S + 848, 3);
    PutU32(S + 860, uint32_t(R() % 8));
    PutU32(S + 4 * (GetU32(S + 860) + 213), W + 0x60000);
    PutU32(S + 1320, W + 0x8000);
    const bool alias = R() % 8 == 0;
    aliased += alias;
    PutU32(S + 176, W + 0x20000);
    PutU32(S + 180, alias ? W + 0x20000 : W + 0x30000);
    PutU32(S + 184, R() % 16 ? W + 0x40000 : 0);
    PutU32(S + 188, uint32_t(count));
    PutU32(S + 308, W + 0x50000);
    PutU32(S + 164, uint32_t(R() % 16));
    const bool provider = R() & 1;
    provided += provider;
    PutU32(S + 16, provider ? kProvider : 0);
    PutU32(kProvider, kPvt);
    PutU32(kPvt + 8, kFnGet);
    for (uint32_t base_r : {0x20000u, 0x30000u, 0x50000u})
      for (uint32_t a = W + base_r; a < W + base_r + 64 * 44; a += 4) PutF(a, Val());
    for (int32_t i = 0; i < 44; ++i) {
      const uint32_t rec = W + 0x40000 + 48 + 80 * uint32_t(i);
      PutU32(rec, R() % 4 == 0 ? uint32_t(-1) : uint32_t(R() % 3 ? (i ? R() % uint32_t(i) : 0) : R() % 44));
      PutU32(rec + 8, uint32_t(R() % 4));
    }
    for (uint32_t a = W + 0x9000; a < W + 0x9010; a += 4) PutF(a, Val());
    PutU32(kListener, kVt);
    PutU32(kVt + 4, kFnPre);
    PutU32(kVt + 8, kFnPost);
    PutU32(kLog, 0);
    PutU32(kLog + 8, 0);
    // Arguments.
    PPCContext a{};
    a.r1.u64 = kStack;
    a.r3.u64 = S;
    a.r4.u64 = uint32_t(int32_t(R() % 6) - 1);
    a.r5.u64 = R() & 1 ? W + 0x9000 : 0;
    const bool listen = R() & 1;
    listened += listen;
    a.r7.u64 = listen ? kListener : 0;
    if (int32_t(a.r4.u32) < 0 || a.r4.u32 >= 3) ++early;
    PPCContext b = a;
    std::memcpy(start, g_base + W, kSize);
    const bool flush = R() & 1;
    a.fpscr.InitHost();  // the host word itself (the conditional forms trust the cached csr)
    if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
    orig_sub_82D592C8(a, g_base);
    const uint32_t fp_a = a.fpscr.csr;
    std::memcpy(out_orig, g_base + W, kSize);
    std::memcpy(g_base + W, start, kSize);
    b.fpscr.InitHost();  // the host word itself (the conditional forms trust the cached csr)
    if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
    ufc3::nf_bone_compose::Run(b, g_base);
    const uint32_t fp_b = b.fpscr.csr;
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
        const int region = ga >= W + 0x60000 && ga < W + 0x70000 ? 1 : ga >= W + 0x20000 && ga < W + 0x40000 ? 0 : 2;
        ++hist[nan2][region];
        if (bad <= 6 && shown++ < 3)
          std::printf("MISMATCH case %ld: %08X orig %08X native %08X; count %d inst %d listener %d provider %d alias %d\n", c, ga, ow,
                      nw, count, int32_t(b.r4.u32), listen, provider, alias);
      }
    }
    if ((fp_a ^ fp_b) & decltype(a.fpscr)::GuestMask) ++fp_bad;
  }
  std::printf("bone_compose: %ld cases (%ld out of range, %ld listener, %ld provider, %ld aliased), %ld mismatching, %ld FP-mode mismatches\n",
              cases, early, listened, provided, aliased, bad, fp_bad);
  for (int k = 0; k < 2; ++k)
    std::printf("%s words: global %ld, skinning %ld, other %ld\n", k ? "NaN/NaN" : "other  ", hist[k][0], hist[k][1], hist[k][2]);
  return hist[0][0] || hist[0][1] || hist[0][2] || fp_bad ? 1 : 0;
}
