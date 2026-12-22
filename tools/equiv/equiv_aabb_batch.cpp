// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_825C5C70 (the batch update of the
// entities' quantized boxes, with the real pair sort sub_825C6AA8) as the game compiles it (orig_aabb_batch.inc, the generated
// C++) vs ufc3::nf_aabb_batch::Run. Every other callee (the shapes' and containers' virtual functions, the stack allocator's slow
// paths, the sweep setup sub_8305A640) is a stand-in that adds its address, r1, lr, argument registers, the FP mode and a hash of
// the whole test memory to a trace, then changes memory, trashes the volatile registers, sometimes leaves flush on, and answers
// with values drawn from the trace: the same on both sides as long as the traces agree. Memory (all but the dead stack), the
// traces, the non-volatile registers and the FP mode are compared. The time base is a counter restarted per run.
// Usage: equiv_aabb_batch [cases] [seed] [speed]   (speed: only the timing)
#include "ufc3_pch.h"

#include <sys/mman.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <vector>

static long g_cov[32];
static bool g_count;
#define UFC3_NF_COV(i) (g_count ? void(++g_cov[i]) : void())
#include "nf/aabb_batch.h"

#include "orig_aabb_batch.inc"

extern "C" void __imp__sub_825C5C70(PPCContext& ctx, uint8_t* base) { orig_sub_825C5C70(ctx, base); }
static uint64_t g_tb;
uint64_t rex::chrono::Clock::QueryGuestTickCount() { return g_tb += 77; }
namespace rex::runtime {
PPCFunc* ResolveIndirectFunction(uint32_t a) {
  std::printf("unresolved indirect call %08X\n", a);
  std::abort();
}
}  // namespace rex::runtime

namespace N = ufc3::nf_aabb_batch;
namespace {
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
double U(double lo, double hi) { return lo + (hi - lo) * (double(R() >> 11) / 9007199254740992.0); }
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
void PutU16(uint32_t a, uint16_t u) { u = __builtin_bswap16(u); std::memcpy(g_base + a, &u, 2); }
uint32_t GetU32(uint32_t a) { uint32_t u; std::memcpy(&u, g_base + a, 4); return __builtin_bswap32(u); }
void PutF(uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); PutU32(a, u); }
constexpr uint32_t kSpecial[] = {0x00000000, 0x80000000, 0x7FC00000, 0x7F800001, 0x00000001, 0x80000001, 0x007FFFFF, 0xFFC00001,
                                 0x3F800000, 0x4F000000, 0xCF000000, 0x7F800000, 0xFF800000, 0x00800000, 0x7F7FFFFF, 0x4EFFFFFF};

constexpr uint32_t W = 0x40000000, kSize = 0x10000, kStack = W + 0xE000;
constexpr uint32_t kDead = 0x3000;  // below the caller's r1: not compared
constexpr uint32_t kInfo = W + 0x100, kList = W + 0x200, kTls = W + 0x300, kTlsPtr = W + 0x380, kLifo = W + 0x400, kProf = W + 0x440;
constexpr uint32_t kProfBuf = W + 0x480, kVt = W + 0x500, kState = W + 0x600, kEnt = W + 0x1000, kShape = W + 0x2000;
constexpr uint32_t kArrays = W + 0x3000, kHeap = W + 0x7000, kHeap2 = W + 0x9000;  // (kHeap2 .. +0x2000: the slow allocations)
constexpr uint32_t kFn = 0x82300000;

// Per-run state of the stand-ins (host side, restarted for each run).
struct Run {
  std::vector<uint64_t> trace;
  uint64_t h = 0;
  uint32_t bump = 0;
};
Run* g_run;
uint64_t g_seed;
bool g_odd, g_quiet;
int g_n, g_keys;       // what the containers answer
uint32_t g_maxkey;
double g_span;         // the size of the boxes
long g_calls[10];

uint64_t Mix(uint64_t h, uint64_t v) { h = (h ^ v) * 0x9E3779B97F4A7C15ull; return h ^ (h >> 29); }
struct Draw {
  uint64_t s;
  uint64_t operator()() { s += 0x9E3779B97F4A7C15ull; uint64_t z = s; z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull; z = (z ^ (z >> 27)) * 0x94D049BB133111EBull; return z ^ (z >> 31); }
  double U(double lo, double hi) { return lo + (hi - lo) * (double((*this)() >> 11) / 9007199254740992.0); }
  void F(uint32_t a, double lo, double hi) {
    if ((*this)() % (g_odd ? 12 : 3000) == 0) PutU32(a, kSpecial[(*this)() % 16]);
    else PutF(a, float(U(lo, hi)));
  }
};
Draw Enter(int id, PPCContext& ctx, int regs, bool f1) {
  Run& r = *g_run;
  if (g_count) ++g_calls[id];
  uint64_t h = Mix(r.h, uint64_t(id) + 1);
  h = Mix(h, ctx.r1.u64);
  h = Mix(h, ctx.lr);
  h = Mix(h, ctx.r13.u64);
  for (int i = 0; i < regs; ++i) h = Mix(h, (i ? (&ctx.r4)[i - 1] : ctx.r3).u64);  // (r3 comes first in the context, then r0, r1, r2, r4..)
  if (f1) h = Mix(h, std::isnan(ctx.f1.f64) ? 1 : ctx.f1.u64);
  h = Mix(h, ctx.fpscr.csr & decltype(ctx.fpscr)::GuestMask);
  if (GetU32(ctx.r1.u32) != ctx.r1.u32 + 1728) h = Mix(h, 0xBAD);
  for (uint32_t a = W; a < kStack - kDead; a += 8) { uint64_t v; std::memcpy(&v, g_base + a, 8); h = (std::rotl(h, 5) ^ v) * 0x517CC1B727220A95ull; }
  r.h = Mix(h, 3);
  r.trace.push_back(r.h);
  return Draw{r.h};
}
void Leave(PPCContext& ctx, Draw& d, uint64_t r3) {
  for (uint32_t i = 4; i <= 256; i += 4) PutU32(ctx.r1.u32 - i, 0xDEADBEEF);
  for (int i = 0; i < 9; ++i) (&ctx.r4)[i].u64 = 0xDEADC0DEDEADC0DEull;
  ctx.r0.u64 = 0xDEADC0DE;
  ctx.ctr.u64 = 0xDEADC0DE;
  for (int i = 0; i < 14; ++i) (&ctx.f0)[i].u64 = 0x7FF8DEADDEADC0DEull;
  for (int i = 0; i < 64; ++i) if (i < 14 || i >= 32) std::memset((&ctx.v0)[i].u8, 0xDE, 16);
  ctx.r3.u64 = r3;
  switch (d() % 4) {
    case 0: ctx.fpscr.enableFlushModeUnconditional(); break;
    case 1: break;
    default: ctx.fpscr.disableFlushModeUnconditional();
  }
}
// Change something the caller reads again after the call (the quantization vectors, the entity's motion).
void Disturb(Draw& d, uint32_t motion) {
  if (d() % 8 == 0) d.F(kInfo + 32 + 4 * uint32_t(d() % 12), 0.1, 40);
  if (motion && d() % 8 == 0) d.F(motion + 4 * uint32_t(16 + d() % 25), -3, 3);
  if (d() % 64 == 0) PutU32(kLifo + 12, GetU32(kLifo + 12) + 16);
}
uint32_t NewKey(Draw& d) { const uint32_t k = uint32_t(d()) & g_maxkey; return k == 0xFFFFFFFFu ? 5 : k; }

void StubGetContainer(PPCContext& ctx, uint8_t*) {
  if (g_quiet) { ctx.r3.u64 = ctx.r3.u32 + 0x20; return; }
  const uint32_t s = ctx.r3.u32;
  Draw d = Enter(0, ctx, 1, false);
  Leave(ctx, d, s + 0x20);
}
void StubCount(PPCContext& ctx, uint8_t*) {
  if (g_quiet) { ctx.r3.u64 = uint64_t(g_n); return; }
  Draw d = Enter(1, ctx, 1, false);
  Leave(ctx, d, uint32_t(g_n));
}
void StubFirst(PPCContext& ctx, uint8_t*) {
  if (g_quiet) { PutU32(kState, 1); ctx.r3.u64 = 1; return; }
  Draw d = Enter(2, ctx, 1, false);
  Disturb(d, 0);
  PutU32(kState, 1);
  Leave(ctx, d, g_keys > 0 ? NewKey(d) : 0xFFFFFFFFull | (d() & 1 ? 0xFFFFFFFF00000000ull : 0));
}
void StubNext(PPCContext& ctx, uint8_t*) {
  if (g_quiet) { const uint32_t i = GetU32(kState); PutU32(kState, i + 1); ctx.r3.u64 = i < uint32_t(g_keys) ? i + 1 : 0xFFFFFFFF; return; }
  Draw d = Enter(3, ctx, 2, false);
  Disturb(d, 0);
  const uint32_t i = GetU32(kState);
  PutU32(kState, i + 1);
  Leave(ctx, d, int(i) < g_keys ? NewKey(d) : 0xFFFFFFFFull);
}
void StubChild(PPCContext& ctx, uint8_t*) {
  if (g_quiet) { ctx.r3.u64 = kShape; return; }
  const uint32_t buf = ctx.r5.u32;
  Draw d = Enter(4, ctx, 3, false);
  uint32_t child = kShape + 0x40 * uint32_t(d() % 4);
  if (d() & 1) PutU32(child = buf + 16 * uint32_t(d() % 4), kVt);  // built in the caller's buffer
  Leave(ctx, d, child);
}
void StubBox(PPCContext& ctx, uint8_t*) {
  const uint32_t m = ctx.r4.u32, out = ctx.r6.u32;
  if (g_quiet) { for (int i = 0; i < 4; ++i) PutF(out + 4 * i, 1.f + i), PutF(out + 16 + 4 * i, 1.5f + i); return; }
  const uint64_t r5 = ctx.r5.u64;
  ctx.r5.u64 = 0;  // (nominally the tolerance's register slot: a leftover in both, not an argument)
  Draw d = Enter(5, ctx, 4, true);
  ctx.r5.u64 = r5;
  const bool flat = d() % 16 == 0;
  for (uint32_t i = 0; i < 4; ++i) {
    const double c = d.U(-4, 4);
    d.F(out + 4 * i, c, c);
    if (flat) PutU32(out + 16 + 4 * i, GetU32(out + 4 * i));
    else d.F(out + 16 + 4 * i, c, c + g_span);
  }
  Disturb(d, m);
  Leave(ctx, d, d());
}
uint32_t Bump(uint32_t size) {
  const uint32_t p = kHeap2 + g_run->bump;
  g_run->bump += (size + 127) & ~127u;
  if (g_run->bump > 0x2000) { std::puts("stand-in heap exhausted"); std::abort(); }
  return p;
}
void Reg(int i, PPCFunc* f) {
  const uint32_t addr = kFn + 16 * uint32_t(i);
  std::memcpy(g_base + REX_IMAGE_BASE + REX_IMAGE_SIZE + uint64_t(addr - REX_CODE_BASE) * 2, &f, sizeof(f));
}
}  // namespace

REX_FUNC(sub_824BE8C8) {
  if (g_quiet) std::abort();
  const uint32_t size = ctx.r4.u32;
  Draw d = Enter(6, ctx, 2, false);
  const uint32_t p = Bump(size);
  Leave(ctx, d, p);
}
REX_FUNC(sub_824BEBF0) {
  if (g_quiet) std::abort();
  Draw d = Enter(7, ctx, 3, false);
  if (d() % 4 == 0) PutU32(kLifo + 20, uint32_t(d()));
  Leave(ctx, d, d());
}
REX_FUNC(sub_8305A640) {
  const uint32_t m = ctx.r3.u32, s = ctx.r4.u32;
  if (g_quiet) {
    PutU32(s, m);
    for (uint32_t i = 16; i < 416; i += 4) PutF(s + i, (i & 63) == 0 ? 0.5f : 0.1f);
    PutU32(s + 272, 1);
    return;
  }
  Draw d = Enter(8, ctx, 2, false);
  for (uint32_t i = 4; i < 416; i += 4) d.F(s + i, -1.2, 1.2);
  PutU32(s, d() % 8 ? m : kEnt + 0x300);
  static const uint32_t steps[] = {0, 1, 1, 1, 2, 3, 4, 0xFFFFFFFFu};
  const uint32_t n = steps[d() % 8];
  if (g_count) ++g_cov[24 + std::min(n, 5u)];
  PutU32(s + 272, n);
  Disturb(d, m);
  Leave(ctx, d, d());
}

namespace {
uint8_t start[kSize], out_orig[kSize];
void Fill(bool odd) {
  g_odd = odd;
  Draw d{R()};
  for (uint32_t i = 0; i < kStack - kDead - W; i += 8) { const uint64_t v = R(); std::memcpy(g_base + W + i, &v, 8); }
  static const float highs[] = {65535.f, 2147483520.f, 1e6f, 32767.f};
  static const float spans[] = {0.02f, 0.5f, 2.f, 60.f};
  g_span = spans[R() % 4];
  const float high = highs[R() % 4], scale = float(std::exp(U(0, 14)));
  PutF(N::kHalf, 0.5f);
  PutF(N::kSpin, float(U(0.1, 4)));
  for (uint32_t i = 0; i < 16; i += 4) {
    PutF(N::kOneV + i, 1.f); PutF(N::kRsq + i, 0.5f); PutF(N::kLow + i, 0.f); PutF(N::kHigh + i, high);
    if (odd && R() % 16 == 0) PutU32((R() & 1 ? N::kLow : N::kHigh) + i, kSpecial[R() % 16]);
    if (odd && R() % 16 == 0) PutU32((R() & 1 ? N::kOneV : N::kRsq) + i, kSpecial[R() % 16]);
    d.F(kInfo + 32 + i, 0, 20);
    d.F(kInfo + 48 + i, 0, 20);
    d.F(kInfo + 64 + i, scale, scale);
  }
  if (odd && R() % 8 == 0) PutU32(R() & 1 ? N::kHalf : N::kSpin, kSpecial[R() % 16]);
  d.F(kInfo + 12, 0, 0.2);
  // The virtual tables: a shape's and a container's (its slots 4, 8, 12, 20; the shape's 16 and 28).
  const auto slot = [](uint32_t off, int i) { PutU32(kVt + off, kFn + 16 * uint32_t(i)); };
  slot(16, 0); slot(4, 1); slot(8, 2); slot(12, 3); slot(20, 4); slot(28, 5);
  for (uint32_t i = 0; i < 4; ++i) {
    PutU32(kShape + 0x40 * i, kVt);
    PutU32(kShape + 0x40 * i + 0x20, kVt);
    PutU32(kShape + 0x40 * i + 12, i == 0 ? 17 : 3 + i);
  }
  for (uint32_t i = 0; i < 4; ++i) {
    const uint32_t e = kEnt + 0x200 * i;
    PutU32(e + 16, kShape + 0x40 * uint32_t(R() % 4));
    PutU16(e + 82, R() % 3 ? uint16_t(1 + R() % 16) : 0);
    PutU32(e + 84, kArrays + 0x400 * i);
    PutU32(e + 88, kArrays + 0x400 * i + 0x300);
    for (uint32_t f = 0; f < 176; f += 4) d.F(e + 240 + f, -3, 3);
    d.F(e + 240 + 160, 0, 1);  // the radius, the angular part
    d.F(e + 240 + 156, 0, 1);
    if (R() % 8 == 0) for (uint32_t f : {156u, 160u}) PutU32(e + 240 + f, uint32_t(R()) & 0x00FFFFFF);  // around the denormals
    if (R() % 8 == 0) std::memcpy(g_base + e + 240 + 64, g_base + e + 240 + 80, 16);           // at rest
  }
  // The containers.
  const int pick = int(R() % 16);
  g_n = pick == 0 ? 0 : pick == 1 ? -1 : pick < 5 ? 1 : 2 + int(R() % 15);
  g_keys = g_n < 0 ? 0 : g_n && R() % 8 == 0 ? int(R() % uint32_t(g_n)) : g_n;
  g_maxkey = R() & 1 ? 0xFFFFFFFFu : 0xFFu;
  // The stack allocator.
  PutU32(kTlsPtr, kTls);
  PutU32(kTls + 8, kLifo);
  PutU32(kTls + 12, kProf);
  const uint32_t top = kHeap + 128 * uint32_t(R() % 4);
  PutU32(kLifo + 8, R() % 4 ? 0x2000 : 128 * uint32_t(R() % 5));
  PutU32(kLifo + 12, top);
  PutU32(kLifo + 16, R() % 4 ? kHeap + 0x2000 : top + 128 * uint32_t(R() % 7));
  PutU32(kLifo + 20, R() % 4 ? kHeap - 128 : top + 128 * uint32_t(R() % 7));
  // The profiler's buffer: off, one slot, two slots.
  const uint32_t room = uint32_t(R() % 4);
  PutU32(kProf + 4, kProfBuf);
  PutU32(kProf + 12, kProfBuf + (room < 2 ? 0 : 12 * (room - 1)));
}
uint32_t g_const[24];
uint32_t ConstAddr(int i) {
  static const uint32_t v[] = {N::kOneV, N::kRsq, N::kLow, N::kHigh};
  return i < 16 ? v[i / 4] + 4 * uint32_t(i % 4) : i == 16 ? N::kHalf : N::kSpin;
}
// v14..v31 are volatile in this ABI (the original overwrites them without saving them): not compared.
bool SameKept(const PPCContext& a, const PPCContext& b) {
  return a.r1.u64 == b.r1.u64 && a.r2.u64 == b.r2.u64 && !std::memcmp(&a.r13, &b.r13, sizeof(a.r13) * 19) &&
         !std::memcmp(&a.f14, &b.f14, sizeof(a.f14) * 18) && !std::memcmp(&a.v64, &b.v64, sizeof(a.v64) * 64);
}
void Speed() {
  g_quiet = true;
  g_n = g_keys = 4;
  PutF(N::kHalf, 0.5f);
  for (int kind = 0; kind < 3; ++kind) {
    Fill(false);
    g_n = g_keys = kind == 2 ? 12 : 4;
    PutU32(kProf + 12, kProfBuf);
    PutU32(kLifo + 8, 0x2000); PutU32(kLifo + 12, kHeap); PutU32(kLifo + 16, kHeap + 0x2000); PutU32(kLifo + 20, 0);
    for (uint32_t i = 0; i < 16; ++i) PutU32(kList + 4 * i, kEnt + 0x200 * (i % 4));
    for (uint32_t i = 0; i < 4; ++i) {
      const uint32_t e = kEnt + 0x200 * i;
      PutU32(e + 16, kShape + (kind ? 0x40 : 0));
      PutU16(e + 82, 16);
      for (uint32_t f = 0; f < 176; f += 4) PutF(e + 240 + f, 0.25f + 0.01f * float(f));
    }
    double best[2] = {1e9, 1e9};
    for (int k = 0; k < 40; ++k) for (int which = 0; which < 2; ++which) {
      PPCContext a{};
      a.r1.u64 = kStack; a.r13.u64 = kTlsPtr;
      a.fpscr.InitHost();
      a.fpscr.disableFlushModeUnconditional();
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < 1000; ++i) {
        a.r3.u64 = kInfo; a.r4.u64 = kList; a.r5.u64 = 16;
        if (which) N::Run(a, g_base); else orig_sub_825C5C70(a, g_base);
      }
      best[which] = std::min(best[which], std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / 16000);
    }
    std::printf("speed, per entity (%s): original %.1f ns, native %.1f ns\n",
                kind == 0 ? "simple shape" : kind == 1 ? "container of 4" : "container of 12", best[0], best[1]);
  }
}
}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  PPCFunc* stubs[] = {StubGetContainer, StubCount, StubFirst, StubNext, StubChild, StubBox};
  for (int i = 0; i < 6; ++i) Reg(i, stubs[i]);
  if (argc > 3) { Speed(); return 0; }
  long bad = 0, trace_bad = 0, fp_bad = 0, reg_bad = 0, calls = 0;
  std::map<uint32_t, long> hist;
  for (long c = 0; c < cases; ++c) {
    Fill(R() % 6 == 0);
    PPCContext a{};
    for (int i = 14; i < 32; ++i) (&a.r14)[i - 14].u64 = R();
    for (int i = 14; i < 32; ++i) (&a.f0)[i].u64 = R();
    for (int i = 14; i < 128; ++i) if (i < 32 || i >= 64) for (int j = 0; j < 4; ++j) (&a.v0)[i].u32[j] = uint32_t(R());
    const int count = R() % 16 == 0 ? -int(R() % 2) : 1 + int(R() % 3);
    for (int i = 0; i < 3; ++i) PutU32(kList + 4 * uint32_t(i), kEnt + 0x200 * uint32_t(R() % 4));
    a.r1.u64 = kStack - (R() % 64 == 0 ? 8 : 0);
    a.r3.u64 = kInfo; a.r4.u64 = kList; a.r5.s64 = count; a.r13.u64 = kTlsPtr;
    a.lr = 0x12345678;
    PPCContext b = a;
    const bool flush = R() & 1;
    for (int i = 0; i < 18; ++i) g_const[i] = GetU32(ConstAddr(i));
    std::memcpy(start, g_base + W, kSize);
    Run ra, rb;
    ra.h = rb.h = R();
    a.fpscr.InitHost();
    if (flush) a.fpscr.enableFlushModeUnconditional(); else a.fpscr.disableFlushModeUnconditional();
    g_run = &ra; g_tb = 1000; g_count = false;
    orig_sub_825C5C70(a, g_base);
    const uint32_t fa = a.fpscr.getcsr();
    std::memcpy(out_orig, g_base + W, kSize);
    std::memcpy(g_base + W, start, kSize);
    for (int i = 0; i < 18; ++i) PutU32(ConstAddr(i), g_const[i]);
    b.fpscr.InitHost();
    if (flush) b.fpscr.enableFlushModeUnconditional(); else b.fpscr.disableFlushModeUnconditional();
    g_run = &rb; g_tb = 1000; g_count = true;
    N::Run(b, g_base);
    const uint32_t fb = b.fpscr.getcsr();
    b.fpscr.disableFlushModeUnconditional();
    calls += long(ra.trace.size());
    if (((fa ^ fb) | (a.fpscr.csr ^ fb)) & decltype(a.fpscr)::GuestMask) ++fp_bad;
    if (ra.trace != rb.trace) {
      size_t i = 0;
      while (i < ra.trace.size() && i < rb.trace.size() && ra.trace[i] == rb.trace[i]) ++i;
      if (trace_bad++ < 10) std::printf("case %ld: traces differ at call %zu of %zu / %zu\n", c, i, ra.trace.size(), rb.trace.size());
    }
    if (!SameKept(a, b) && reg_bad++ < 5) {
      std::printf("case %ld: r1 %d r2 %d", c, a.r1.u64 == b.r1.u64, a.r2.u64 == b.r2.u64);
      for (int i = 0; i < 19; ++i) if ((&a.r13)[i].u64 != (&b.r13)[i].u64) std::printf(" r%d", 13 + i);
      for (int i = 0; i < 18; ++i) if ((&a.f14)[i].u64 != (&b.f14)[i].u64) std::printf(" f%d", 14 + i);
      for (int i = 14; i < 128; ++i) if (i >= 64 && std::memcmp(&(&a.v0)[i], &(&b.v0)[i], 16)) std::printf(" v%d", i);
      std::printf("\n");
    }
    bool any = false;
    for (uint32_t off = 0; off < kSize; off += 4) {
      const uint32_t addr = W + off;
      if (addr < a.r1.u32 && a.r1.u32 - addr <= kDead) continue;
      uint32_t ow, nw;
      std::memcpy(&ow, out_orig + off, 4);
      std::memcpy(&nw, g_base + addr, 4);
      if (ow == nw) continue;  // (integers and raw copies only: NaN pairs count as differences too)
      any = true;
      ++hist[addr];
      static int shown = 0;
      if (shown++ < 20) std::printf("case %ld: addr %08X orig %08X native %08X\n", c, addr, __builtin_bswap32(ow), __builtin_bswap32(nw));
    }
    bad += any;
  }
  std::printf("aabb_batch: %ld cases (%ld callee calls), %ld mismatching, %ld traces, %ld FP-mode, %ld register mismatches\n", cases,
              calls, bad, trace_bad, fp_bad, reg_bad);
  static const char* names[32] = {"or<0", "or>=2048", "or>=256", "no shift", "alloc fast", "alloc too big", "alloc no room", "free fast",
                                  "free too big", "free not top", "free not last-in", "no key", "sorted", "one child", "n<0", "n=0",
                                  "mark in", "mark out", "r1 fallback", "type 17", "no room for children", "count<=0", "", "",
                                  "steps 0", "steps 1", "steps 2", "steps 3", "steps 4", "steps<0", "", ""};
  bool hole = false;
  for (int i = 0; i < 32; ++i) if (names[i][0]) { std::printf("%s %ld; ", names[i], g_cov[i]); hole |= !g_cov[i]; }
  std::printf("\n  %s\n", hole ? "SOME PATH NOT COVERED" : "every path covered");
  for (auto& [a, n] : hist) std::printf("  hist %08X: %ld\n", a, n);
  return bad || trace_bad || fp_bad || reg_bad || (hole && cases >= 10000) ? 1 : 0;
}
