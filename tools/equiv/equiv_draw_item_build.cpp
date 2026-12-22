// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_8276E778 (the draw packet builder) as the
// game compiles it (orig_draw_item_build.inc, the generated C++, with its real small callees and sub_8275D860 / 823C30B8) vs
// ufc3::nf_draw_item_build::Run. Stand-ins for sub_8273E658, sub_82768B20, sub_82768DE0 and every virtual: each logs its address,
// arguments, r1, lr, FP mode and a hash of the memory it could read, then (from a seed made of the log, so the same on both
// sides) changes the item and the context, returns values, trashes the volatile registers and sometimes leaves flush on.
// Compared: the log, all memory but the dead stack, r3, the non-volatile registers, lr and the FP mode.
// Usage: equiv_draw_item_build [cases] [seed] [speed]   (speed: only the timing)
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <vector>

#include "nf/draw_item_build.h"

#include "orig_draw_item_build.inc"

extern "C" void __imp__sub_8276E778(PPCContext& ctx, uint8_t* base) { orig_sub_8276E778(ctx, base); }
namespace rex::runtime {
PPCFunc* ResolveIndirectFunction(uint32_t a) {
  std::printf("unresolved indirect call %08X\n", a);
  std::abort();
}
}  // namespace rex::runtime

namespace D = ufc3::nf_draw_item_build;
namespace {
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
uint32_t N(uint32_t n) { return uint32_t(R() % n); }
void P32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
uint32_t G32(uint32_t a) { uint32_t u; std::memcpy(&u, g_base + a, 4); return __builtin_bswap32(u); }

constexpr uint32_t W = 0x40000000, kSize = 0x80000;
constexpr uint32_t O = W + 0x1000, C = W + 0x2000, kVt = W + 0x3000, kTex = W + 0x3800, kModel = W + 0x3C00, kTls = W + 0x3E00;
constexpr uint32_t T = W + 0x4000, kMesh = W + 0x5000, kSubs = W + 0x6000, kTab = W + 0x7000, kBlocks = W + 0x9000, kRecs = W + 0xA000;
constexpr uint32_t kDesc = W + 0xE000, kSrc = W + 0x20000, kBuf = W + 0x30000, kStack = W + 0x70000;
constexpr uint32_t kGlobal = W + 0x800, kTargets = 0x833C88C0, kCode = 0x82300000;
constexpr uint32_t kSubMax = 6, kBlockMax = 5;

uint8_t start[kSize], out_orig[kSize];
std::vector<uint64_t> g_log;
bool g_big;    // the case has a very long parameter or very many streams or a stand-in moved the buffer or
               // changed a count (Spec::Bound does not promise to cover those)
bool g_quiet;  // speed runs: the stand-ins do nothing but return
std::map<uint32_t, long> hist;
long g_calls[8];

uint64_t Mix(uint64_t h, uint64_t v) { h = (h ^ v) * 0x9E3779B97F4A7C15ull; return h ^ (h >> 29); }
uint64_t HashOf(uint32_t a, uint32_t bytes) {
  uint64_t h = 1, v;
  for (uint32_t i = 0; i < bytes; i += 8) std::memcpy(&v, g_base + a + i, 8), h = Mix(h, v);
  return h;
}
struct Small {  // the stand-ins' generator (rng must not advance differently on the two sides)
  uint64_t s;
  uint32_t operator()(uint32_t n) { s = Mix(s, 0x1234567); return uint32_t((s >> 20) % n); }
};
Small Enter(PPCContext& ctx, uint32_t who, int args) {
  g_log.push_back(who);
  for (int i = 0; i < args; ++i) g_log.push_back(i ? (&ctx.r4)[i - 1].u64 : ctx.r3.u64);
  g_log.push_back(ctx.r1.u64);
  g_log.push_back(ctx.lr);
  g_log.push_back(ctx.fpscr.csr & decltype(ctx.fpscr)::GuestMask);
  g_log.push_back(HashOf(O, 0x1200));    // the item, the context
  g_log.push_back(HashOf(kBuf, 0x3000));  // the buffer so far
  g_log.push_back(HashOf(G32(ctx.r1.u32) + 16, 32));
  uint64_t h = 7;
  for (uint64_t v : g_log) h = Mix(h, v);
  return {h};
}
void Leave(PPCContext& ctx, Small& s, uint32_t r3) {
  if (s(2)) {
    static const uint32_t f[] = {36, 40, 44, 108, 120, 140, 152};
    const uint32_t k = f[s(7)];
    P32(C + k, k == 108 ? s(8) : k == 152 ? s(3) : s(1000));
  }
  if (s(6) == 0) P32(O + 368, s(4));
  if (s(6) == 0) P32(O + 696, s(kSubMax)), g_big = true;
  if (s(6) == 0) P32(O + 336, s(2));
  if (s(8) == 0) P32(O + 1148, s(1000));
  if (s(8) == 0) P32(O + 896, s(3));
  if (s(8) == 0) P32(O + 1144, s(2)), P32(O + 1164, s(2));
  if (s(10) == 0) P32(O + 836, 0);
  if (s(10) == 0) P32(O + 828, 0);
  if (s(10) == 0) P32(O + 804, s(kBlockMax)), g_big = true;
  if (s(12) == 0) P32(kBlocks + 104 * s(kBlockMax) + 12 * s(2) + 8, s(4));
  if (s(12) == 0) P32(kBlocks + 104 * s(kBlockMax) + 100, 4 * s(4));
  if (s(12) == 0) P32(kGlobal + 40, s(2)), g_big = true;
  for (uint32_t i = 4; i <= 512; i += 4) P32(ctx.r1.u32 - i, 0xDEADBEEF);
  for (int i = 0; i < 13; ++i) if (i != 2 && i != 3) (&ctx.r3)[i].u64 =  // (r3, r0, r1, r2, r4 ..)
      0xDEADC0DE00000000ull | s(1u << 31);
  for (int i = 0; i < 14; ++i) (&ctx.f0)[i].u64 = 0x7FF8DEADDEADC0DEull;
  for (int i = 0; i < 64; ++i) if (i < 14 || i >= 32) std::memset((&ctx.v0)[i].u8, 0xDE, 16);
  ctx.ctr.u64 = 0xDEAD;
  ctx.lr = 0xDEAD0000;
  ctx.r3.u64 = r3;
  if (s(4) == 0) ctx.fpscr.enableFlushModeUnconditional();
}
void Append(Small& s) {  // like a recorded state: some bytes at the write position, which moves
  const uint32_t at = G32(C + 492 + 4 * G32(kGlobal + 40)) + 16 * G32(C + 488), n = s(4);
  for (uint32_t i = 0; i < 16 * n; i += 4) P32(at + i, s(1u << 31));
  P32(C + 488, G32(C + 488) + n);
}

void Virtual(PPCContext& ctx, uint8_t*) {  // the slot is in the table's fake address
  const uint32_t slot = (ctx.ctr.u32 - kCode) / 16, r3 = ctx.r3.u32;
  if (g_quiet) {
    if (r3 == kModel) ctx.r3.u64 = kMesh;
    else if (r3 != C) ctx.r3.u64 = r3 + 4;
    return;
  }
  // (the texture and mesh getters get the object only: what the other argument registers hold differs per call site)
  Small s = Enter(ctx, 0x1000 + slot, r3 == C ? 3 : 1);
  ++g_calls[r3 == C ? 4 : r3 == kModel ? 5 : 6];
  if (r3 == C) Append(s);
  Leave(ctx, s, r3 == kModel ? kMesh : s(1u << 31));
}
}  // namespace

REX_FUNC(sub_8273E658) {
  if (g_quiet) return;
  Small s = Enter(ctx, 1, 4);
  ++g_calls[1];
  Append(s);
  Leave(ctx, s, s(100));
}
REX_FUNC(sub_82768B20) {
  if (g_quiet) return;
  Small s = Enter(ctx, 2, 4);
  ++g_calls[2];
  const uint32_t to = ctx.r4.u32;
  for (uint32_t i = 0; i < 512; i += 4) P32(to + i, s(1u << 31));
  Leave(ctx, s, s(100));
}
REX_FUNC(sub_82768DE0) {
  if (g_quiet) return;
  Small s = Enter(ctx, 3, 5);
  g_log.push_back(HashOf(ctx.r6.u32, 512));
  ++g_calls[3];
  Append(s);
  Leave(ctx, s, s(100));
}

namespace {
uint32_t Word() {
  static const uint32_t b[] = {0, 0x80000000, 0x7FC00000, 0x7F800001, 0xFF800123, 1, 0x80000001, 0x007FFFFF, 0x7F800000, 0xFFFFFFFF};
  return N(4) ? uint32_t(R()) : b[N(10)];
}
void Fill(bool speed) {
  g_big = false;
  for (uint32_t i = 0; i < 0x20000; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
  for (uint32_t i = 0; i < 0x4400; i += 4) P32(kSrc + i, Word());
  for (uint32_t i = 0; i < 0x1000; i += 8) { const uint64_t v = R(); std::memcpy(g_base + kBuf + i, &v, 8); }
  for (uint32_t i = 0; i < 64; i += 4) P32(kStack + i, uint32_t(R()));
  const auto pick = [&](uint32_t n) { return speed ? 1 : N(n); };
  // globals
  P32(D::kConstTable, uint32_t(R()));
  P32(D::kFrame, kGlobal);
  P32(kGlobal + 40, N(2));
  for (uint32_t i = 0; i < 32; i += 4) P32(D::kFillModes + i, uint32_t(R()));
  for (uint32_t i = 0; i < 16; i += 4) P32(D::kVec + i, Word());
  P32(D::kZ, N(4) ? 0 : Word());
  P32(D::kW, N(4) ? 0x3F800000 : Word());
  P32(kTls + 256, kTls);
  P32(kTls + 332, 0x77);
  for (uint32_t i = 0; i < 512; i += 4) P32(kTargets + i, uint32_t(R()) | 0x100);
  const uint32_t at = kTargets + 16 * N(32);
  P32(at, 0);
  P32(at + 4, 0x77);
  P32(at + 8, T);
  P32(T + 2340, !speed && N(3) == 0);
  if (speed || N(3)) P32(T + 2100, 0);
  P32(T + 2464, !speed && N(2));
  P32(T + 2468, N(4));
  if (N(4) == 0) for (uint32_t i = 0; i < 4; ++i) P32(T + 4 * (613 + i), 0);
  // objects
  for (uint32_t i = 0; i < 128; i += 4) P32(kVt + i, kCode + 16 * (i / 4));
  for (uint32_t i = 0; i < 16; ++i) P32(kTex + 16 * i, kVt);
  P32(kModel, kVt);
  P32(C, kVt);
  P32(C + 108, speed ? 1 : N(9));
  P32(C + 152, N(3));
  P32(C + 492, kBuf);
  P32(C + 496, kBuf + 0x20000);
  P32(C + 488, N(8));
  // the item
  const uint32_t subs = speed ? 2 : N(kSubMax), blocks = speed ? 2 : N(kBlockMax);
  P32(O + 188, N(100));
  P32(O + 1144, !speed && N(2));
  P32(O + 1164, N(2));
  P32(O + 1168, W + 0x40 + N(64));
  P32(O + 896, N(3));
  P32(O + 304, kModel);
  P32(O + 632, kTab);
  P32(O + 368, speed ? 1 : (N(2) ? 2 : N(4)));
  P32(O + 696, N(40) ? subs : -subs);
  P32(O + 336, pick(2));
  P32(O + 332, N(8) ? uint32_t(R()) | 1 : 0);
  if (speed || N(3) == 0) P32(O + 1396, ~0u);
  P32(O + 676, O + 0x700);
  P32(O + 804, blocks);
  P32(O + 812, kBlocks);
  P32(O + 824, kTab + 0x40);
  P32(O + 852, kTab + 0x100);
  P32(O + 856, kTab + 0x80);
  P32(O + 836, speed || N(3) ? kTab + 0x200 : 0);
  P32(O + 828, N(4) ? kTab + 0x300 : 0);
  for (uint32_t i = 0; i < 16; ++i) {
    P32(kTab + 4 * i, speed || N(5));                               // visible
    P32(kTab + 0x40 + 4 * i, N(8));                                 // submesh -> block
    P32(kTab + 0x80 + 4 * i, N(8));                                 // block -> range
    P32(kTab + 0x200 + 8 * i + 4, speed || N(3) ? kTex + 16 * N(16) : 0);
    P32(kTab + 0x300 + 4 * i, N(3) ? kTex + 16 * N(16) : 0);
    P32(kTab + 0x380 + 4 * i, speed ? 7 : N(8) ? 1 + N(2) : 0);     // vertex shaders, lod 0 / 1
    P32(kTab + 0x3C0 + 4 * i, speed ? 7 : N(8) ? 1 + N(2) : 0);
    P32(kTab + 0x400 + 4 * i, speed ? 9 : N(3));                    // declarations, lod 0 / 1 / 2
    P32(kTab + 0x500 + 4 * i, kTab + 0x600 + 0x120 * (i % 6));      // vertex streams
  }
  P32(O + 744, kTab + 0x380);
  P32(O + 748, kTab + 0x3C0);
  P32(O + 752, kTab + 0x400);  // (O+752 is both lod 2's shaders and lod 0's declarations)
  P32(O + 756, kTab + 0x420);
  P32(O + 0x700 + 32, kTab + 0x500);
  P32(O + 0x700 + 36, kTab + 0x540);
  P32(O + 0x700 + 20, kTab + 0x580);
  P32(O + 0x700 + 24, kTab + 0x5C1 + N(8));
  P32(kMesh + 20, kSubs);
  for (uint32_t i = 0; i < kSubMax; ++i) {
    const uint32_t s = kSubs + 184 * i;
    P32(s + 96, N(16));
    P32(s + 92, speed ? 1 : N(16) ? N(3) : 7);
    P32(s + 100, speed ? 2 : N(3) ? N(5) : N(12) ? N(3) - 1 : 70);
    g_big |= G32(s + 100) == 70;
    P32(s + 144, speed ? 5 : N(16) ? N(3) : ~0u);
    if (speed) P32(s + 140, 2);
  }
  // the parameter blocks
  uint32_t rec = kRecs;
  for (uint32_t b = 0; b < kBlockMax; ++b) {
    const uint32_t e = kBlocks + 104 * b;
    P32(e + 96, speed ? 16 : N(24));
    P32(e + 100, 4 * N(4) + (N(8) ? 0 : N(4)));
    for (uint32_t j = 0; j < 24; j += 12) {
      const uint32_t floats = speed ? 6 : N(6), textures = speed ? 3 : N(5);
      P32(e + j, N(30) ? floats : -1);
      P32(e + j + 8, N(30) ? textures : -1);
      P32(e + 24 + j, rec);
      for (uint32_t k = 0; k < floats; ++k, rec += 12) {
        const uint32_t d = kDesc + 8 * N(256);
        P32(rec, d);
        const uint32_t rows = !speed && N(3000) == 0 ? 1023 : speed ? N(2) : N(4) ? N(4) : N(9);
        g_big |= rows == 1023;
        P32(d + 4, (uint32_t(R()) & ~0x7FFE0u) | (speed ? 3 : N(4)) << 5 | (speed ? 0 : N(4)) << 7 | rows << 9);
        P32(rec + 4, speed || N(8) ? kSrc + 4 * N(64) : 0);
        P32(rec + 8, 16 + 4 * N(60) + (N(8) ? 0 : N(4)));
      }
      P32(e + 24 + j + 8, rec);
      for (uint32_t k = 0; k < 6; ++k, rec += 12) {
        const uint32_t v = kDesc + 0xC00 + 4 * N(64);
        P32(v, speed || N(8) ? N(16) : ~0u);
        P32(rec + 4, speed || N(8) ? v : 0);
        P32(rec + 8, 16 + 4 * N(60) + (N(8) ? 0 : N(4)));
      }
    }
  }
}

bool SameKept(const PPCContext& a, const PPCContext& b) {
  return a.r1.u64 == b.r1.u64 && a.r2.u64 == b.r2.u64 && !std::memcmp(&a.r13, &b.r13, sizeof(a.r13) * 19) &&
         !std::memcmp(&a.f14, &b.f14, sizeof(a.f14) * 18) && !std::memcmp(&a.v14, &b.v14, sizeof(a.v14) * 18) &&
         !std::memcmp(&a.v64, &b.v64, sizeof(a.v64) * 64) && a.r3.u64 == b.r3.u64 && uint32_t(a.lr) == uint32_t(b.lr);
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  for (uint32_t i = 0; i < 32; ++i) {
    PPCFunc* f = Virtual;
    std::memcpy(g_base + REX_IMAGE_BASE + REX_IMAGE_SIZE + uint64_t(kCode + 16 * i - REX_CODE_BASE) * 2, &f, sizeof(f));
  }
  if (argc > 3) {
    g_quiet = true;
    double sum[2] = {};
    for (int set = 0; set < 8; ++set) {
      Fill(true);
      PPCContext a{};
      a.r1.u64 = kStack;
      a.r13.u64 = kTls;
      a.fpscr.InitHost();
      a.fpscr.disableFlushModeUnconditional();
      const uint32_t at = G32(C + 488);
      double best[2] = {1e9, 1e9};
      for (int k = 0; k < 30; ++k) for (int which = 0; which < 2; ++which) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 1000; ++i) {
          a.r3.u64 = O;
          a.r4.u64 = C;
          P32(C + 488, at);
          if (which) D::Run(a, g_base); else orig_sub_8276E778(a, g_base);
        }
        best[which] = std::min(best[which], std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / 1000);
      }
      sum[0] += best[0] / 8;
      sum[1] += best[1] / 8;
    }
    std::printf("speed (2 blocks, 24 rows sets, 12 textures, 2 submeshes; empty stand-ins): original %.0f ns, native %.0f ns\n", sum[0], sum[1]);
    return 0;
  }
  long bad = 0, fp_bad = 0, reg_bad = 0, log_bad = 0, fallback = 0, packets = 0, outside = 0, ranged = 0, words = 0;
  for (long cs = 0; cs < cases; ++cs) {
    Fill(false);
    PPCContext a{};
    for (int i = 0; i < 32; ++i) (&a.r3)[i].u64 = R();
    for (int i = 0; i < 32; ++i) (&a.f0)[i].u64 = R();
    for (int i = 0; i < 128; ++i) for (int j = 0; j < 4; ++j) (&a.v0)[i].u32[j] = uint32_t(R());
    a.r1.u64 = kStack - (N(64) == 0 ? 8 : 0);
    fallback += (a.r1.u32 & 15) != 0;
    a.r3.u64 = O;
    a.r4.u64 = C;
    a.r13.u64 = kTls;
    a.lr = 0x82775CCC;
    PPCContext b = a;
    const bool flush = R() & 1;
    std::memcpy(start, g_base + W, kSize);
    const auto run = [&](PPCContext& c, auto fn) {
      g_log.clear();
      c.fpscr.InitHost();
      if (flush) c.fpscr.enableFlushModeUnconditional(); else c.fpscr.disableFlushModeUnconditional();
      fn(c, g_base);
      return c.fpscr.getcsr();
    };
    ufc3::native_fn::Ranges ranges;
    const bool bounded = D::Spec::Bound(a, g_base) != 0;
    D::Spec::Writes(a, g_base, ranges);
    const uint32_t fa = run(a, orig_sub_8276E778);
    const std::vector<uint64_t> log_a = g_log;
    std::memcpy(out_orig, g_base + W, kSize);
    std::memcpy(g_base + W, start, kSize);
    const uint32_t fb = run(b, D::Run);
    b.fpscr.disableFlushModeUnconditional();
    fp_bad += (((fa ^ fb) | (a.fpscr.csr ^ fb)) & decltype(a.fpscr)::GuestMask) != 0;
    reg_bad += !SameKept(a, b);
    if (log_a != g_log) {
      if (log_bad++ < 5) {
        const size_t i = std::mismatch(log_a.begin(), log_a.end(), g_log.begin(), g_log.end()).first - log_a.begin();
        std::printf("case %ld: logs differ at %zu (%zu / %zu words): %llX / %llX\n", cs, i, log_a.size(), g_log.size(),
                    (unsigned long long)(i < log_a.size() ? log_a[i] : 0), (unsigned long long)(i < g_log.size() ? g_log[i] : 0));
      }
    }
    bool any = false;
    for (uint32_t off = 0; off < kSize; off += 4) {
      const uint32_t addr = W + off;
      uint32_t ow, nw;
      std::memcpy(&ow, out_orig + off, 4);
      std::memcpy(&nw, g_base + addr, 4);
      if (ow == nw || (addr < a.r1.u32 && a.r1.u32 - addr <= 4096)) continue;
      any = true;
      ++words;
      ++hist[addr];
      static int shown = 0;
      if (shown++ < 20) std::printf("case %ld: addr W+%X orig %08X native %08X\n", cs, off, __builtin_bswap32(ow), __builtin_bswap32(nw));
    }
    bad += any;
    if (!g_big && bounded) {  // the verify mode's declared range of the command buffer holds every write there
      const auto& buf = ranges.r[ranges.n - 1];
      ++ranged;
      bool out = false;
      for (uint32_t off = kBuf - W; off < kStack - 0x2000 - W; off += 4)
        out |= std::memcmp(start + off, out_orig + off, 4) && W + off - buf.addr >= buf.size;
      outside += out;
    }
    ++packets;
  }
  std::printf("draw_item_build: %ld cases (%ld r1 fallback), %ld mismatching (%ld words), %ld call log, %ld register, %ld FP-mode mismatches\n",
              packets, fallback, bad, words, log_bad, reg_bad, fp_bad);
  std::printf("  calls (both sides): const %ld, used bones %ld, bones %ld, context virtuals %ld, mesh %ld, textures %ld\n", g_calls[1],
              g_calls[2], g_calls[3], g_calls[4], g_calls[5], g_calls[6]);
  std::printf("  writes past Spec::Writes: %ld of %ld cases checked\n", outside, ranged);
  int lines = 0;
  for (auto& [addr, n] : hist) if (lines++ < 40) std::printf("  hist W+%X: %ld\n", addr - W, n);
  return outside || bad || log_bad || reg_bad || fp_bad ? 1 : 0;
}
