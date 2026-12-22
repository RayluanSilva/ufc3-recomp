// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_830B8C38 (ray cast through a three-axis
// sweep and prune) as the game compiles it (orig_sweep_cast.inc, the generated C++) vs ufc3::nf_sweep_cast::Run, on random
// broad phases: boxes, sorted endpoints with the end marker, cached axes, 0..4 casts and collectors.
// Every callee is a stand-in (the collectors, the heap's two slots, the stack allocator's slow paths): it logs its address, r1,
// lr, r3-r5, the FP mode and a hash of all the compared memory, then changes memory (handles, cast count, node bytes, nodes,
// input) and returns values drawn from that log, trashes the volatile registers and sometimes leaves flush on.
// Compared: the logs, memory, the non-volatile registers and the FP mode. Every branch of the original is counted both ways.
// Usage: equiv_sweep_cast [cases] [seed] [speed]   (speed: only the timing)
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <unistd.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <vector>

#include "nf/sweep_cast.h"

#include "orig_sweep_cast_sv.inc"
#include "orig_sweep_cast.inc"   // orig_sub_830B8C38: as compiled in the game (timing)
// The same code again with every if counted (the comparison runs this one).
long g_cov[8192][2];
inline bool Cov(int line, bool c) { ++g_cov[line][c]; return c; }
#define orig_sub_830B8C38 counted_sub_830B8C38
#define if(...) if (Cov(__LINE__, bool(__VA_ARGS__)))
#include "orig_sweep_cast.inc"
#undef if
#undef orig_sub_830B8C38

extern "C" void __imp__sub_830B8C38(PPCContext& ctx, uint8_t* base) { orig_sub_830B8C38(ctx, base); }

namespace rex::runtime {
PPCFunc* ResolveIndirectFunction(uint32_t a) {
  std::printf("unresolved indirect call %08X\n", a);
  std::abort();
}
}  // namespace rex::runtime

namespace S = ufc3::nf_sweep_cast;
namespace {
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
void PutU16(uint32_t a, uint32_t v) { uint16_t u = __builtin_bswap16(uint16_t(v)); std::memcpy(g_base + a, &u, 2); }
uint32_t GetU32(uint32_t a) { uint32_t u; std::memcpy(&u, g_base + a, 4); return __builtin_bswap32(u); }
uint32_t Bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
void PutF(uint32_t a, double f) { PutU32(a, Bits(float(f))); }
uint32_t SpecialBits() {
  static const uint32_t b[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF,
                               0x3F800000, 0x4F000000, 0xCF000000, 0x7F800000, 0xFF800000, 0x00800000, 0x7F7FFFFF, 0x80400000};
  return b[R() % 15];
}
bool IsNan(uint32_t u) { return (u & 0x7FFFFFFF) > 0x7F800000; }

constexpr uint32_t W = 0x40000000, kSize = 0x10000, kStack = 0x50010000;
constexpr uint32_t T = W + 0x100, In = W + 0x300, kTls = W + 0x400, kPool = W + 0x500, kCols = W + 0x600, kVts = W + 0x700;
constexpr uint32_t kTargets = W + 0x800, kFracs = W + 0xA00, kFracs2 = W + 0xC00, kBytes = W + 0x1000, kNodes = W + 0x2000;
constexpr uint32_t kNodes2 = W + 0x6000, kEnds = W + 0xA000;  // 3 x 0x1000, a second (cached) set after it
constexpr uint32_t kFnCol = 0x82300000, kFnAlloc = 0x82300100, kFnFree = 0x82300110;
uint8_t start[kSize], out_orig[kSize], stack0[0x2000];
std::map<uint32_t, long> hist;
long nan_words;
int g_nodes;
bool g_quiet, g_mutate;

std::vector<uint64_t> g_trace;
long g_calls[5];
uint64_t Mix(uint64_t h, uint64_t v) { h = (h ^ v) * 0x9E3779B97F4A7C15ull; return h ^ (h >> 29); }
// Logs the call; the returned seed decides what the stand-in does.
uint64_t Enter(PPCContext& ctx, uint32_t who) {
  uint64_t h = 1;
  for (uint32_t i = 0; i < 0xD000; i += 8) { uint64_t v; std::memcpy(&v, g_base + W + i, 8); h = Mix(h, v); }
  g_trace.insert(g_trace.end(), {who, ctx.r1.u32, uint64_t(uint32_t(ctx.lr)), ctx.r3.u32, ctx.r4.u32, who == kFnAlloc || who == 1 ? 0 : ctx.r5.u32,
                                 ctx.fpscr.getcsr() & decltype(ctx.fpscr)::GuestMask, h});
  for (size_t i = g_trace.size() - 8; i < g_trace.size(); ++i) h = Mix(h, g_trace[i]);
  return Mix(h, g_trace.size());
}
void Leave(PPCContext& ctx, uint64_t h) {
  for (uint32_t i = 4; i <= 256; i += 4) PutU32(ctx.r1.u32 - i, 0xDEADBEEF);
  for (PPCRegister* r : {&ctx.r0, &ctx.r4, &ctx.r5, &ctx.r6, &ctx.r7, &ctx.r8, &ctx.r9, &ctx.r10, &ctx.r11, &ctx.r12, &ctx.ctr}) r->u64 = 0xDEADC0DEDEADC0DEull;
  for (int i = 0; i < 14; ++i) if (i != 1) (&ctx.f0)[i].u64 = 0x7FF8DEADDEADC0DEull;
  for (int i = 0; i < 64; ++i) if (i < 14 || i >= 32) std::memset((&ctx.v0)[i].u8, 0xDE, 16);
  std::memset(&ctx.cr0, 0, sizeof(ctx.cr0) * 8);
  if (h & 1) ctx.fpscr.enableFlushModeUnconditional(); else ctx.fpscr.disableFlushModeUnconditional();
}
void StubAlloc(PPCContext& ctx, uint8_t*) {
  if (g_quiet) { ctx.r3.u64 = kBytes; return; }
  ++g_calls[0];
  uint64_t h = Enter(ctx, kFnAlloc);
  const uint32_t at = ctx.r4.u32;
  g_trace.push_back(GetU32(at));
  if (h % 8 == 0) PutU32(at, h % 16 ? 0 : (uint32_t(h >> 32) | (h & 32 ? 0x80000000u : 0)));
  h >>= 6;
  if (g_mutate && h % 8 == 0) PutU32(T + 164, GetU32(T + 164) - uint32_t(h >> 8) % 3);
  for (uint32_t i = 0; i < 1024; i += 8) std::memset(g_base + kBytes + i, int(h >> (i % 40)), 8);
  ctx.r3.u64 = kBytes | (h & 0xFFFFFFFF00000000ull);
  Leave(ctx, h >> 5);
}
void StubFree(PPCContext& ctx, uint8_t*) {
  if (g_quiet) return;
  ++g_calls[1];
  const uint64_t h = Enter(ctx, kFnFree);
  ctx.r3.u64 = h;
  Leave(ctx, h >> 5);
}
void StubCollect(PPCContext& ctx, uint8_t*) {
  if (g_quiet) { ctx.f1.f64 = 1.0; return; }
  ++g_calls[2];
  uint64_t h = Enter(ctx, kFnCol);
  if (g_mutate) {
    const uint32_t n = uint32_t(g_nodes), k = 1 + uint32_t(h >> 40) % (n - 1);
    switch (h % 24) {
      case 0: PutU32(kNodes + 16 * k + 12, uint32_t(h >> 20)); break;               // a handle
      case 1: PutU32(In + 16, uint32_t(h >> 8) % 5); break;                         // the cast count
      case 2: g_base[kBytes + k] = (h >> 8) & 1 ? 0x77 : uint8_t(h >> 12); break;   // a node byte (not the end marker's)
      case 3: PutU32(T + 160, (h >> 8) & 1 ? kNodes2 : kNodes); break;              // other nodes
      case 4: PutU32(In + 4 * (uint32_t(h >> 8) % 3), Bits(float(uint32_t(h >> 12) % 1000) * 0.01f)); break;  // the start point
      case 5: PutU32(In + 20, kTargets + 16 * (uint32_t(h >> 8) % 4)); break;
      case 6: PutU32(kFracs + 4 * (uint32_t(h >> 8) % 4), Bits(float(uint32_t(h >> 12) % 100) * 0.01f)); break;
      default: break;
    }
  }
  h = Mix(h, 7);
  double f = double(uint32_t(h) % 1024) / 900.0;
  if (h >> 60 == 0) f = double(std::bit_cast<float>(uint32_t(h >> 20) & 0x807FFFFFu));  // a denormal
  if (h >> 58 == 63) f = std::nan("");
  if (h >> 58 == 62) f = double(uint32_t(h)) / 4294967296.0;                            // not a float
  if (h >> 58 == 61) f = -f;
  ctx.f1.f64 = f;
  ctx.r3.u64 = h;
  Leave(ctx, h >> 5);
}
void Register(uint32_t addr, PPCFunc* f) {
  std::memcpy(g_base + REX_IMAGE_BASE + REX_IMAGE_SIZE + uint64_t(addr - REX_CODE_BASE) * 2, &f, sizeof(f));
}

// A broad phase of n nodes (node 0 = the end marker); returns whether the flushed walk is likely used.
void Fill(int n, bool odd, bool mutate_consts) {
  g_nodes = n;
  for (uint32_t i = 0; i < 0x1000; i += 4) PutU32(W + i, uint32_t(R()));
  for (uint32_t i = 0; i < 0x400; i += 4) PutF(kFracs + i, U(0, 1));  // (a cast count that grew reads past the filled ones)
  PutF(S::kOne, odd && R() % 8 == 0 ? U(0.1, 1.9) : 1.0);
  PutF(S::kDone, odd && R() % 8 == 0 ? U(2, 9) : 2.0);
  PutF(S::kFar, odd && R() % 8 == 0 ? -U(3, 9) : -3.4e38);
  PutF(S::kEps, R() % 8 ? 1e-5 : (R() & 1 ? U(0, 1e-3) : U(0.1, 1)));
  PutF(S::kZero, 0.0);
  for (uint32_t i = 0; i < 4; ++i) {
    PutF(S::kClamp + 4 * i, 65534.0);
    PutF(S::kBias + 4 * i, 65536.0);
    PutU32(S::kFlip + 4 * i, 16u << i);
    PutU32(S::kLow + 4 * i, mutate_consts && R() % 2 ? 0x0001FFFF : 0x0000FFFF);
    PutU32(S::kAxis + 4 * i, i);
    for (uint32_t k = 0; k < 4; ++k) PutU32(S::kLane + 16 * i + 4 * k, i == k ? 0xFFFFFFFF : 0);
  }
  PutU32(S::kHeap, kVts);
  PutU32(kVts + 12, kFnAlloc);
  PutU32(kVts + 16, kFnFree);
  PutU32(kVts + 0x40 + 4, kFnCol);
  for (uint32_t i = 0; i < 128; i += 4) PutU32(kCols + i, kVts + 0x40);

  const double scale = U(400, 6000), range = 65535.0 / scale;  // boxes in 0..range after the offset
  double off[3];
  for (int i = 0; i < 4; ++i) {
    if (i < 3) off[i] = U(0, range);
    PutF(T + 64 + 4 * i, i < 3 ? off[i] : 0);
    PutF(T + 96 + 4 * i, i < 3 ? scale : 0);
  }
  PutF(T + 220, R() % 4 ? 0.5 : 0.0);
  PutU32(T + 160, kNodes);
  PutU32(T + 164, R() % 64 == 0 ? uint32_t(-1 - int(R() % 4)) : uint32_t(n - (R() % 8 == 0 ? int(R() % 3) : 0)));
  for (uint32_t i = 0; i < 0x8000; i += 4) PutU32(kNodes + i, uint32_t(R()) & (R() % 4 ? ~1u : ~0u));
  const bool extreme = odd && R() % 3 == 0;  // every time of the walk in or near the denormal range
  const bool dense = extreme || R() % 3 == 0, unsorted = R() % 32 == 0;
  const uint32_t grid = R() % 4 ? 1 : 256;  // coarse values: many equal endpoints
  for (int set = 0; set < 2; ++set) {
    for (uint32_t ax = 0; ax < 3; ++ax) {
      std::vector<std::pair<uint32_t, uint32_t>> e;
      const bool big = R() & 1;
      for (int k = 1; k < n; ++k) {
        const double c = U(0, 65000), h = dense ? U(0, 65000) : R() % 4 == 0 ? U(0, 40000) : U(0, big ? 12000 : 3000);
        const uint32_t lo = uint32_t(std::clamp(c - h, extreme ? 0.0 : 1.0, 65000.0)) / grid * grid & ~1u, hi = uint32_t(std::clamp(c + h, 2.0, 65500.0)) / grid * grid | 1u;
        e.push_back({lo, k});
        e.push_back({hi, k});
      }
      std::stable_sort(e.begin(), e.end(), [](auto& a, auto& b) { return a.first < b.first; });
      if (unsorted) std::shuffle(e.begin(), e.end(), rng);
      e.insert(e.begin(), {0, 0});
      e.push_back({0xFFFF, 0});
      const uint32_t at = kEnds + 0x1000 * ax + 0x3000 * uint32_t(set && false);
      const uint32_t p = set ? at + 0x800 : at;
      for (size_t i = 0; i < e.size(); ++i) PutU16(p + 4 * uint32_t(i), e[i].first), PutU16(p + 4 * uint32_t(i) + 2, e[i].second);
      const uint32_t h = (set ? W + 0x380 : T + 172) + 12 * ax;
      PutU32(h, p);
      PutU32(h + 4, uint32_t(e.size()));
    }
  }
  PutU32(In + 28, R() % 3 ? 0 : W + 0x380);
  const uint32_t casts = R() % 16 == 0 ? 0 : 1 + uint32_t(R() % 4 ? 0 : R() % 4);
  PutU32(In + 16, casts);
  PutU32(In + 20, kTargets);
  PutU32(In + 24, R() % 8 ? 16 : 32);
  const auto coord = [&](int i) { return i == 3 ? 0.0 : (R() % 16 ? U(0, range) : U(-0.2, 1.2) * range) - off[i]; };
  for (int i = 0; i < 4; ++i) PutF(In + 4 * i, coord(i));
  for (uint32_t c = 0; c < 8; ++c)
    for (uint32_t i = 0; i < 4; ++i) {
      if (R() % 6 == 0) PutU32(kTargets + 16 * c + 4 * i, GetU32(In + 4 * i));  // parallel to a plane
      else PutF(kTargets + 16 * c + 4 * i, coord(int(i)));
    }
  if (extreme) {
    for (uint32_t i = 0; i < 3; ++i) {
      PutF(T + 64 + 4 * i, 0.0);
      PutF(T + 96 + 4 * i, 1.0);
      PutU32(In + 4 * i, R() & 1 ? uint32_t(R() % 0x01800000) : Bits(float(U(0, 60000))));
      for (uint32_t c = 0; c < 8; ++c) PutU32(kTargets + 16 * c + 4 * i, uint32_t(0x7D000000 + R() % 0x2700000) | uint32_t(R() % 2) << 31);
    }
    PutF(T + 220, 0.0);
  } else if (odd) {
    if (R() & 1) {  // denormal-range axes: unit scale, no offsets, tiny coordinates or huge targets
      for (uint32_t i = 0; i < 3; ++i) if (R() % 3) {
        PutF(T + 64 + 4 * i, 0.0);
        PutF(T + 96 + 4 * i, R() % 2 ? 1.0 : U(0.5, 2));
        PutF(T + 220, 0.0);
        PutU32(In + 4 * i, R() % 4 == 0 ? SpecialBits() : uint32_t(R() % 0x10000000));
        for (uint32_t c = 0; c < 8; ++c) if (R() % 2)
          PutU32(kTargets + 16 * c + 4 * i, R() % 2 ? uint32_t(0x7E000000 + R() % 0x1800000) | uint32_t(R() % 2) << 31 : uint32_t(R() % 0x3F800000));
      }
    } else {
      for (int k = 0; k < 3; ++k) PutU32(kTargets + 4 * uint32_t(R() % 32), SpecialBits());
      if (R() % 3 == 0) PutU32(In + 4 * uint32_t(R() % 3), SpecialBits());
      if (R() % 3 == 0) PutU32(T + 64 + 4 * uint32_t(R() % 3), SpecialBits());
      if (R() % 4 == 0) PutU32(T + 96 + 4 * uint32_t(R() % 3), SpecialBits());
      if (R() % 4 == 0) PutU32(T + 220, SpecialBits());
    }
  }
  // The thread's stack allocator.
  PutU32(kTls, kTls + 0x40);
  PutU32(kTls + 0x48, kPool);
  PutU32(kPool + 8, R() % 8 ? 4096 : uint32_t(R() % 200));
  PutU32(kPool + 12, kFracs);
  PutU32(kPool + 16, R() % 8 ? kFracs + 0x4000 : kFracs + uint32_t(R() % 200));
  PutU32(kPool + 20, R() % 8 ? 0 : kFracs);
}

long g_case;
int g_phase;
void Stuck(int) {
  std::printf("case %ld does not end (%s)\n", g_case, g_phase ? "native" : "original");
  std::fflush(stdout);
  std::_Exit(3);
}
long bad, fp_bad, reg_bad, trace_bad;
template <class Orig, class Native>
void RunPair(long cs, PPCContext a, Orig orig, Native native) {
  for (int i = 14; i < 32; ++i) (&a.r14)[i - 14].u64 = R();
  for (int i = 14; i < 32; ++i) (&a.f0)[i].u64 = R();
  for (int i = 14; i < 128; ++i) if (i < 32 || i >= 64) for (int j = 0; j < 4; ++j) (&a.v0)[i].u32[j] = uint32_t(R());
  PPCContext b = a;
  const bool flush = R() & 1;
  std::memcpy(start, g_base + W, kSize);
  for (uint32_t i = 0; i < sizeof(stack0); i += 4) PutU32(kStack - 0x1000 + i, uint32_t(R()));
  // The step left in the frame of an axis the ray is parallel to: 4 or -4 (its walk then ends; other values would not).
  for (uint32_t i = 0; i < 3; ++i) PutU32(a.r1.u32 - 544 + 240 + 4 * i, R() & 1 ? 4 : uint32_t(-4));
  std::memcpy(stack0, g_base + kStack - 0x1000, sizeof(stack0));
  g_trace.clear();
  a.fpscr.InitHost();
  if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
  g_case = cs, g_phase = 0;
  alarm(5);
  orig(a, g_base);
  g_phase = 1;
  const uint32_t fa = a.fpscr.getcsr();
  std::vector<uint64_t> ta;
  ta.swap(g_trace);
  std::memcpy(out_orig, g_base + W, kSize);
  static uint8_t stack1[sizeof(stack0)];
  std::memcpy(stack1, g_base + kStack - 0x1000, sizeof(stack0));
  std::memcpy(g_base + W, start, kSize);
  std::memcpy(g_base + kStack - 0x1000, stack0, sizeof(stack0));
  b.fpscr.InitHost();
  if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
  native(b, g_base);
  const uint32_t fb = b.fpscr.getcsr();
  b.fpscr.disableFlushModeUnconditional();
  if (((fa ^ fb) | (a.fpscr.csr ^ fa) | (b.fpscr.csr ^ (fb & ~decltype(b.fpscr)::FlushMask))) & decltype(a.fpscr)::GuestMask) ++fp_bad;
  if (a.r1.u64 != b.r1.u64 || a.r2.u64 != b.r2.u64 || std::memcmp(&a.r13, &b.r13, sizeof(a.r13) * 19) || std::memcmp(&a.f14, &b.f14, sizeof(a.f14) * 18) ||
      std::memcmp(&a.v14, &b.v14, 16 * 18) || std::memcmp(&a.v64, &b.v64, 16 * 64)) {
    if (reg_bad++ < 10) std::printf("case %ld: registers differ\n", cs);
  }
  if (ta != g_trace) {
    if (trace_bad++ < 10) {
      size_t i = 0;
      while (i < ta.size() && i < g_trace.size() && ta[i] == g_trace[i]) ++i;
      std::printf("case %ld: call logs differ at %zu (%zu / %zu): %llX / %llX\n", cs, i, ta.size(), g_trace.size(),
                  (unsigned long long)(i < ta.size() ? ta[i] : 0), (unsigned long long)(i < g_trace.size() ? g_trace[i] : 0));
    }
  }
  bool any = std::memcmp(stack1 + (a.r1.u32 - (kStack - 0x1000)), g_base + a.r1.u32, kStack + 0x1000 - a.r1.u32) != 0;
  if (std::memcmp(out_orig, g_base + W, kSize)) for (uint32_t off = 0; off < kSize; off += 4) {
    uint32_t ow, nw;
    std::memcpy(&ow, out_orig + off, 4);
    std::memcpy(&nw, g_base + W + off, 4);
    if (ow == nw) continue;
    ow = __builtin_bswap32(ow);
    nw = __builtin_bswap32(nw);
    if (IsNan(ow) && IsNan(nw)) { ++nan_words; continue; }
    any = true;
    ++hist[W + off];
    static int shown = 0;
    if (shown++ < 20) std::printf("case %ld: addr %08X orig %08X native %08X\n", cs, W + off, ow, nw);
  }
  if (any) ++bad;
}
}  // namespace

// The stack allocator's slow paths.
REX_EXTERN(sub_824BE8C8) {
  if (g_quiet) { ctx.r3.u64 = kFracs2; return; }
  ++g_calls[3];
  const uint64_t h = Enter(ctx, 1);
  ctx.r3.u64 = kFracs2;
  if (h % 4 == 0) PutU32(kPool + 12, kFracs2 + ctx.r4.u32);
  Leave(ctx, h >> 5);
}
REX_EXTERN(sub_824BEBF0) {
  if (g_quiet) return;
  ++g_calls[4];
  const uint64_t h = Enter(ctx, 2);
  PutU32(kPool + 12, ctx.r4.u32);
  Leave(ctx, h >> 5);
}

int main(int argc, char** argv) {
  signal(SIGALRM, Stuck);
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  Register(kFnCol, StubCollect);
  Register(kFnAlloc, StubAlloc);
  Register(kFnFree, StubFree);
  PPCContext a{};
  a.r1.u64 = kStack;
  a.r3.u64 = T;
  a.r4.u64 = In;
  a.r5.u64 = kCols;
  a.r6.u64 = 16;
  a.r13.u64 = kTls;
  if (argc > 3) {  // whole calls, empty callees, one cast; short and long rays
    g_quiet = true;
    for (int n : {24, 60, 200}) for (double len : {0.02, 0.2, 1.0}) {
      double sum[2] = {};
      constexpr int kScenes = 24;
      for (int s = 0; s < kScenes; ++s) {
        Fill(n, false, false);
        PutU32(In + 16, 1);
        PutU32(kPool + 8, 4096);
        PutU32(kPool + 16, kFracs + 0x4000);
        PutU32(kPool + 20, 0);
        for (uint32_t i = 0; i < 3; ++i) {
          const float from = std::bit_cast<float>(GetU32(In + 4 * i)), to = std::bit_cast<float>(GetU32(kTargets + 4 * i));
          PutF(kTargets + 4 * i, from + (to - from) * len);
        }
        const auto time = [&](auto fn) {
          PPCContext c = a;
          c.fpscr.InitHost();
          c.fpscr.disableFlushModeUnconditional();
          double best = 1e18;
          for (int k = 0; k < 10; ++k) {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < 100; ++i) {
              c.r3.u64 = T; c.r4.u64 = In; c.r5.u64 = kCols; c.r6.u64 = 16;
              fn(c, g_base);
            }
            best = std::min(best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / 100);
          }
          return best;
        };
        sum[0] += time(orig_sub_830B8C38) / kScenes;
        sum[1] += time(S::Run) / kScenes;
      }
      std::printf("speed %3d nodes, ray %.2f of the span: original %.0f ns, native %.0f ns (%.1fx)\n", n, len, sum[0], sum[1], sum[0] / sum[1]);
    }
    return 0;
  }
  long fallback = 0, tiny = 0;
  for (long c = 0; c < cases; ++c) {
    const bool odd = R() % 3 == 0;
    g_mutate = R() % 3 == 0;
    Fill(2 + int(R() % 16 ? R() % (R() % 4 ? 30 : 200) : R() % 4), odd, R() % 16 == 0);
    PPCContext x = a;
    x.r1.u64 = kStack - (R() % 256 == 0 ? 8 : 0);
    x.r6.u64 = 4 << (R() % 4);
    if (x.r1.u32 & 15) ++fallback, g_mutate = false, PutU32(In + 16, 0);  // (the original's walk would not end there)
    for (PPCRegister* r : {&x.r7, &x.r8, &x.r9, &x.r10, &x.r11, &x.r12}) r->u64 = R();
    tiny += odd;
    RunPair(c, x, counted_sub_830B8C38, S::Run);
  }
  std::printf("sweep_cast: %ld cases (%ld odd inputs, %ld r1 fallback), %ld mismatching, %ld call logs, %ld FP-mode, %ld register mismatches; NaN/NaN words %ld\n",
              cases, tiny, fallback, bad, trace_bad, fp_bad, reg_bad, nan_words);
  std::printf("  calls: heap alloc %ld, free %ld, collectors %ld, pool alloc %ld, free %ld\n", g_calls[0] / 2, g_calls[1] / 2, g_calls[2] / 2, g_calls[3] / 2, g_calls[4] / 2);
  int sides = 0, never = 0;
  for (int l = 0; l < 8192; ++l) if (g_cov[l][0] | g_cov[l][1]) for (int s = 0; s < 2; ++s) {
    ++sides;
    if (!g_cov[l][s]) ++never, std::printf("  never: line %d of orig_sweep_cast.inc %s\n", l, s ? "taken" : "not taken");
  }
  std::printf("  branch sides of the original hit: %d of %d\n", sides - never, sides);
  for (auto& [addr, n] : hist) std::printf("  hist %08X: %ld\n", addr, n);
  return bad || fp_bad || reg_bad || trace_bad ? 1 : 0;
}
