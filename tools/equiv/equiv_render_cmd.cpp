// Kept in tools/equiv (tools/equiv/run.sh builds it with the generated original and runs it on the phone).
// Offline equivalence check (a plain binary on the phone, the game is not started): sub_82767DE0 (render command list) and
// sub_8278B588 (recorded display list) as the game compiles them (orig_render_cmd.inc, the generated C++) vs
// ufc3::nf_render_cmd::RunCmdList / RunDisplayList. Every callee (and the two kinds of indirect target) is a stand-in that
// appends to a trace: its address, lr, r1 + back chain, the argument registers its generated code reads, the constants it is
// given, the FP mode and a hash of the device, the lists and the globals; then changes list words, the device and the globals,
// trashes the volatile registers and the stack below r1, sometimes leaves flush on, and returns a value - all from a seed made of
// the trace. Traces, memory, r3 (command list), lr, the non-volatile registers and the FP mode are compared.
// Usage: equiv_render_cmd [cases] [seed] [speed]   (speed: only the timing, with empty callees)
#include "ufc3_pch.h"

#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <vector>

#include "nf/render_cmd.h"

#include "orig_render_cmd.inc"

extern "C" void __imp__sub_82767DE0(PPCContext& ctx, uint8_t* base) { orig_sub_82767DE0(ctx, base); }
extern "C" void __imp__sub_8278B588(PPCContext& ctx, uint8_t* base) { orig_sub_8278B588(ctx, base); }

namespace S = ufc3::nf_render_cmd;
namespace {
uint8_t* g_base;
std::mt19937_64 rng;
uint64_t R() { return rng(); }
uint32_t Below(uint32_t n) { return uint32_t(R() % n); }
void PutU32(uint32_t a, uint32_t u) { u = __builtin_bswap32(u); std::memcpy(g_base + a, &u, 4); }
void PutU16(uint32_t a, uint32_t u) { const uint16_t v = __builtin_bswap16(uint16_t(u)); std::memcpy(g_base + a, &v, 2); }
uint32_t GetU32(uint32_t a) { uint32_t u; std::memcpy(&u, g_base + a, 4); return __builtin_bswap32(u); }
void PutF(uint32_t a, float f) { uint32_t u; std::memcpy(&u, &f, 4); PutU32(a, u); }
// (r3 comes first in PPCContext, then r0, r1, r2, r4, ...)
PPCRegister& Gpr(PPCContext& c, int i) { return i == 3 ? c.r3 : i < 3 ? (&c.r0)[i] : (&c.r4)[i - 4]; }
bool IsNan(uint32_t u) { return (u & 0x7FFFFFFF) > 0x7F800000; }
uint32_t SpecialBits() {
  static const uint32_t b[] = {0, 0x80000000, 0x7FC00000, 0x7F800001, 1, 0x80000001, 0x007FFFFF, 0x3F800000, 0x7F800000, 0xFF800000, 0x7F7FFFFF};
  return b[R() % 11];
}

constexpr uint32_t W = 0x40000000, kStack = W + 0x7800;
constexpr uint32_t kDev = W, kList = W + 0x800, kRdr = W + 0xC00, kPal = W + 0xE00, kGameObj = W + 0xE20, kDepth = W + 0xE80;
constexpr uint32_t kRemap = W + 0x1000, kIdx = W + 0x1100, kPtrs = W + 0x1200, kOut = W + 0x1300, kTab0 = W + 0x1400;
constexpr uint32_t kCmd = W + 0x2000, kNest = W + 0x4000, kNest2 = W + 0x4800, kRows = W + 0x5000;
constexpr uint32_t kFnState = 0x82230000, kFnSampler = 0x82230010, kFnCallback = 0x82230020;
struct Win { uint32_t addr, size; };
const Win kWin[] = {{W, 0x8000}, {0x833B9800, 0x100}, {0x833C8000, 0x5000}};
constexpr uint32_t kTotal = 0x8000 + 0x100 + 0x5000;
void Save(uint8_t* to) { for (const Win& w : kWin) std::memcpy(to, g_base + w.addr, w.size), to += w.size; }
void Load(const uint8_t* from) { for (const Win& w : kWin) std::memcpy(g_base + w.addr, from, w.size), from += w.size; }

// ---- the stand-ins ----------------------------------------------------------------------------------------------------------
std::vector<uint64_t> g_trace;
std::map<uint32_t, long> g_seen;  // call sites (lr)
bool g_quiet, g_count_sites;
struct Mut { uint32_t addr, kind; };  // a list word a callee may change: 0 any, 1 slot, 2 field or -1, 3 small count, 4 small step
std::vector<Mut> g_mut;
long g_changed;

uint64_t Mix(uint64_t h, uint64_t v) { h = (h ^ v) * 0x9E3779B97F4A7C15ull; return h ^ (h >> 29); }
uint64_t HashMem(uint64_t h, uint32_t a, uint32_t size) {
  for (uint32_t i = 0; i + 8 <= size; i += 8) { uint64_t v; std::memcpy(&v, g_base + a + i, 8); h = Mix(h, v); }
  return h;
}

[[gnu::noinline]] void Stub(PPCContext& ctx, uint32_t id, uint32_t live) {
  const size_t from = g_trace.size();
  const auto t = [&](uint64_t v) { g_trace.push_back(v); };
  t(id);
  t(ctx.lr);
  t(ctx.r1.u64);
  t(GetU32(ctx.r1.u32));
  t(ctx.fpscr.csr & decltype(ctx.fpscr)::GuestMask);
  for (int i = 3; i <= 10; ++i) if (live >> i & 1) t(Gpr(ctx, i).u64);
  if (live & 1) t(std::isnan(ctx.f1.f64) ? 0x7FF8000000000000ull : ctx.f1.u64);
  if (id == 0x8238D4F0) {
    t(GetU32(ctx.r1.u32 + 92));
    t(GetU32(ctx.r1.u32 + 100));
    for (uint32_t i = 0; i < 16; i += 4) { const uint32_t v = GetU32(ctx.r10.u32 + i); t(IsNan(v) ? 0x7FC00000 : v); }
  }
  if (id == 0x82371440 || id == 0x82371518) t(HashMem(1, ctx.r5.u32, std::min<uint32_t>(ctx.r6.u32, 256) * 16));
  uint64_t h = HashMem(7, kDev, 0x7000);
  h = HashMem(h, 0x833CCB28, 8);
  t(h);
  if (g_count_sites) ++g_seen[uint32_t(ctx.lr)];
  uint64_t s = 99;
  for (size_t i = from; i < g_trace.size(); ++i) s = Mix(s, g_trace[i]);
  const auto next = [&] { s = Mix(s, 0x1234567); return s >> 11; };
  // Changes.
  for (int k = 0; k < 3 && !g_mut.empty(); ++k) {
    const Mut& m = g_mut[next() % g_mut.size()];
    const uint32_t v = uint32_t(next());
    PutU32(m.addr, m.kind == 1 ? v % 32 : m.kind == 2 ? (v & 1 ? 0xFFFFFFFFu : v >> 1) : m.kind == 3 ? v % 20 : m.kind == 4 ? v % 200 : v);
  }
  if (next() % 2) PutU32(kDev + 1152 + 4 * uint32_t(next() % 192), uint32_t(next()));
  if (next() % 2) PutU32(kDev + 24 + 4 * uint32_t(next() % 2), uint32_t(next()));
  if (next() % 4 == 0) PutU32(kDepth + 196 - 128, uint32_t(next() % 2));
  if (next() % 16 == 0) PutU32(S::kParamBlock, uint32_t(next()));  // (both walkers keep it in a register)
  if (next() % 16 == 0) PutU32(S::kParamTable, uint32_t(next()));
  for (uint32_t i = 4; i <= 64; i += 4) PutU32(ctx.r1.u32 - i, 0xDEADBEEF);
  for (int i = 0; i <= 12; ++i) if (i != 1 && i != 2) Gpr(ctx, i).u64 = next();
  for (int i = 0; i < 14; ++i) (&ctx.f0)[i].u64 = 0x7FF8DEADDEADC0DEull;
  for (int i = 0; i < 64; ++i) if (i < 14 || i >= 32) std::memset((&ctx.v0)[i].u8, 0xDE, 16);
  if (id == 0x82747178) ctx.r3.u64 = kPal;
  if (next() % 3 == 0) ctx.fpscr.enableFlushModeUnconditional(); else if (next() % 2) ctx.fpscr.disableFlushModeUnconditional();
}
}  // namespace

#define STUBS(S) \
  S(8236B478, 0x18) S(8236B540, 0x8) S(8236B550, 0x38) S(8236B600, 0x8) S(8236C538, 0x8) S(8236C5B8, 0x48) S(8236C608, 0x48) \
  S(8236E9D8, 0x78) S(82371440, 0xF8) S(82371518, 0xF8) S(823715F0, 0x78) S(82371BB8, 0x18) S(82371D40, 0x78) \
  S(82376BE8, 0x38) S(82376D90, 0x38) S(82377610, 0x18) S(82377758, 0x1F8) S(82377900, 0x18) S(82377F58, 0x18) \
  S(823786F0, 0x38) S(82384100, 0xF8) S(8238D4F0, 0x7F9) S(8238E7B8, 0x6F9) S(82747178, 0x18) S(82747A58, 0x18) \
  S(82747AC0, 0x18) S(82747B68, 0x8) S(82747BC0, 0x8) S(827579B0, 0x8) S(82757AB0, 0x8) S(82757AC0, 0x8) S(82761338, 0x8) \
  S(82761390, 0x8) S(827613E8, 0x8) S(82761438, 0x8) S(827615A0, 0x8) S(827615B0, 0x8) S(827615C0, 0x0) S(827615D0, 0x0) \
  S(82761700, 0x0) S(82761AF8, 0x8) S(82761B60, 0x8) S(82761BD0, 0x8) S(82761BE0, 0x0) S(82765298, 0x8) S(82767C30, 0x8) \
  S(82767C90, 0x8) S(82767D00, 0x8) S(82767D60, 0x8) S(82779EF8, 0x8) S(82779F40, 0x8) S(82779F88, 0x8) S(8277B070, 0x8) \
  S(8277D948, 0x78) S(8277D9D8, 0x8) S(8277DE98, 0x38) S(8277E9E0, 0x8) S(8277F230, 0x8) S(8277F488, 0x8) S(8277F498, 0x8) \
  S(8277F6C8, 0x0) S(8277F7E0, 0x0) S(8277F7F0, 0x0) S(8277F800, 0x0) S(8277F810, 0x0) S(82780928, 0x18) S(82780A58, 0x18) \
  S(82780C28, 0x18) S(82780E00, 0x18) S(82780FD8, 0x18) S(827811B0, 0x18) S(827813B0, 0x18) S(827813F8, 0x8) S(82781630, 0x8) \
  S(827818D8, 0x8) S(827819B8, 0x18) S(82781BE8, 0x8) S(82781D10, 0x8) S(82781EE8, 0x8) S(827820C0, 0x8) S(82782298, 0x8) \
  S(82782470, 0x8) S(82782670, 0x18) S(82785B58, 0x8) S(8278A980, 0x8) S(8278B0C8, 0x8) S(8278B0F0, 0x8) S(8278B140, 0x8) \
  S(8278B180, 0x8) S(8278B588, 0x8) S(8278C658, 0x8) S(8278C668, 0x8) S(8278C6F8, 0x8) S(8278C8B8, 0x8) S(8278C918, 0x8) \
  S(8278CA40, 0x8) S(8278CB68, 0x0) S(8278CB78, 0x0) S(8278CCF8, 0x8) S(8278CDA8, 0x8) S(8278CDC0, 0x8) S(8278CEC0, 0x8) \
  S(8278CED8, 0x8) S(8278CEE8, 0x8) S(8278CEF8, 0x0) S(82FF1F80, 0x18)
#define S(a, live)                                            \
  extern "C" [[gnu::noinline]] void sub_##a(PPCContext& __restrict ctx, uint8_t* base) { \
    if (g_quiet) { if (0x##a == 0x82747178) ctx.r3.u64 = kPal; return; }                  \
    Stub(ctx, 0x##a, live);                                   \
  }
STUBS(S)
#undef S
static void FnState(PPCContext& ctx, uint8_t*) { if (!g_quiet) Stub(ctx, kFnState, 0x18); }
static void FnSampler(PPCContext& ctx, uint8_t*) { if (!g_quiet) Stub(ctx, kFnSampler, 0x38); }
static void FnCallback(PPCContext& ctx, uint8_t*) { if (!g_quiet) Stub(ctx, kFnCallback, 0x8); }
namespace rex::runtime {
PPCFunc* ResolveIndirectFunction(uint32_t a) { std::printf("bad indirect target %08X\n", a); std::abort(); }
}

namespace {
// The call sites of each function (every bl / bctrl of the original).
const uint32_t kSites[2][128] = {{
    0x82768060, 0x8276806C, 0x82768078, 0x82768084, 0x82768090, 0x8276809C, 0x827680A8, 0x827680B4, 0x827680C0, 0x827680CC,
    0x827680D8, 0x827680E4, 0x827680F0, 0x827680FC, 0x82768120, 0x8276812C, 0x8276814C, 0x82768158, 0x82768164, 0x82768170,
    0x82768184, 0x827681BC, 0x827681F4, 0x82768200, 0x82768238, 0x82768244, 0x82768274, 0x82768280, 0x8276828C, 0x82768298,
    0x827682A4, 0x827682B8, 0x827682CC, 0x827682E8, 0x82768324, 0x82768334, 0x82768344, 0x82768354, 0x82768364, 0x82768374,
    0x82768384, 0x82768394, 0x827683A0, 0x827683AC, 0x827683BC, 0x827683CC, 0x8276840C, 0x82768418, 0x82768424, 0x82768430,
    0x8276843C, 0x82768448, 0x82768454, 0x82768464, 0x82768478, 0x8276848C, 0x82768498, 0x827684A4, 0x827684B0, 0x827684BC,
    0x827684C8, 0x827684D4, 0x827684E0, 0x827684EC, 0x827684F8, 0x82768514, 0x8276852C, 0x82768544, 0x82768564, 0x82768578,
    0x82768594, 0x827685B8, 0x827685CC, 0x827685D8, 0x827685E4, 0x827685F0, 0x827685FC, 0x82768608, 0x82768614, 0x82768620,
    0x8276862C, 0x82768638, 0x82768644, 0x82768660, 0x8276866C, 0x82768678, 0x82768684, 0x82768690, 0x8276869C, 0x827686B4,
    0x827686C0, 0x827686CC, 0x827686D8, 0x827686E4, 0x827686F0, 0x827686FC, 0x82768708, 0x82768714,
}, {
    0x8278B6D8, 0x8278B744, 0x8278B7B4, 0x8278B7E8, 0x8278B840, 0x8278B884, 0x8278B91C, 0x8278B92C, 0x8278BA50, 0x8278BAB4,
    0x8278BB18, 0x8278BB54, 0x8278BBA4, 0x8278BBF0, 0x8278BC88, 0x8278BC98, 0x8278BD30, 0x8278BD44, 0x8278BD58, 0x8278BD90,
    0x8278BDB0, 0x8278BDD8, 0x8278BE0C, 0x8278BE24, 0x8278BEAC, 0x8278BEC0, 0x8278BED0, 0x8278BEDC, 0x8278BEE8, 0x8278BEFC,
    0x8278BFBC, 0x8278BFFC, 0x8278C10C, 0x8278C11C, 0x8278C1F0, 0x8278C218,
}};

uint8_t start[kTotal], out_orig[kTotal];
std::map<uint32_t, long> hist[2];
long nan_words[2], bad[2], fp_bad[2], reg_bad[2], trace_bad[2], calls[2];
enum { kFieldKeep, kFieldSet, kWrapKeep, kWrapSet, kBoneSkip, kBoneCopy, kNested, kNested2, kNestEmpty, kNestLast, kEmptyBody, kEmptyList,
       kTableOp, kZCount, kBadType, kEndStep, kCountStop, kNoCount, kNoBuffer, kNullObj, kPastEnd, kBonesNone, kCovN };
const char* kCovName[] = {"filter kept", "filter set", "wrap kept", "wrap set", "bone skipped", "bone copied", "nested list", "nested in nested",
                          "nested empty", "nested as last packet", "empty body", "empty list", "table built", "zero-count constants",
                          "bad type stops", "last command (-1)", "count stops", "no commands", "no buffer", "null object", "position at end", "0 bones"};
long cov[kCovN];

bool SameKept(const PPCContext& a, const PPCContext& b) {
  return a.r1.u64 == b.r1.u64 && a.r2.u64 == b.r2.u64 && a.lr == b.lr && !std::memcmp(&a.r13, &b.r13, sizeof(a.r13) * 19) &&
         !std::memcmp(&a.f14, &b.f14, sizeof(a.f14) * 18) && !std::memcmp(&a.v14, &b.v14, sizeof(a.v14) * 18) &&
         !std::memcmp(&a.v64, &b.v64, sizeof(a.v64) * 64);
}

template <class Orig, class Native>
void RunPair(int which, long cs, uint32_t r3, Orig orig, Native native) {
  PPCContext a{};
  for (int i = 0; i < 32; ++i) Gpr(a, i).u64 = R(), (&a.f0)[i].u64 = R();
  for (int i = 0; i < 128; ++i) for (int j = 0; j < 4; ++j) (&a.v0)[i].u32[j] = uint32_t(R());
  a.r1.u64 = kStack;
  a.r3.u64 = r3;
  a.lr = 0x82747000 + 4 * Below(1000);
  PPCContext b = a;
  const bool flush = R() & 1;
  const auto begin = [&](PPCContext& c) {
    c.fpscr.InitHost();
    if (flush) c.fpscr.enableFlushModeUnconditional(); else c.fpscr.disableFlushModeUnconditional();
    g_trace.clear();
  };
  Save(start);
  begin(a);
  g_count_sites = true;
  orig(a, g_base);
  g_count_sites = false;
  const uint32_t fa = a.fpscr.getcsr();
  const std::vector<uint64_t> ta = g_trace;
  Save(out_orig);
  Load(start);
  begin(b);
  native(b, g_base);
  const uint32_t fb = b.fpscr.getcsr();
  b.fpscr.disableFlushModeUnconditional();
  calls[which] += long(ta.size());
  if (((fa ^ fb) | (a.fpscr.csr ^ fb)) & decltype(a.fpscr)::GuestMask) ++fp_bad[which];
  if (!SameKept(a, b) || (which == 0 && a.r3.u64 != b.r3.u64)) {
    if (reg_bad[which]++ < 10) std::printf("%d case %ld: registers differ (r3 %llX / %llX, lr %llX / %llX)\n", which, cs, (unsigned long long)a.r3.u64,
                                           (unsigned long long)b.r3.u64, (unsigned long long)a.lr, (unsigned long long)b.lr);
  }
  if (ta != g_trace) {
    size_t i = 0;
    while (i < ta.size() && i < g_trace.size() && ta[i] == g_trace[i]) ++i;
    size_t site = std::min(i, ta.size() - 1);  // (the call it is in: its lr follows its address)
    while (site > 0 && (ta[site] >> 28 != 8 || ta[site + 1] >> 28 != 8)) --site;
    if (trace_bad[which]++ < 10) std::printf("%d case %ld: traces differ (call %08X from %08X, word %zu) at %zu of %zu / %zu: %llX / %llX\n", which, cs,
                                             uint32_t(ta[site]), uint32_t(ta[site + 1]), i - site, i, ta.size(), g_trace.size(),
                                             (unsigned long long)(i < ta.size() ? ta[i] : 0), (unsigned long long)(i < g_trace.size() ? g_trace[i] : 0));
  }
  bool any = false;
  uint32_t off = 0;
  for (const Win& w : kWin) {
    for (uint32_t i = 0; i < w.size; i += 4, off += 4) {
      const uint32_t addr = w.addr + i;
      if (addr < kStack && kStack - addr <= 1024) continue;
      uint32_t ow, nw;
      std::memcpy(&ow, out_orig + off, 4);
      std::memcpy(&nw, g_base + addr, 4);
      if (ow == nw) continue;
      ow = __builtin_bswap32(ow);
      nw = __builtin_bswap32(nw);
      if (IsNan(ow) && IsNan(nw)) { ++nan_words[which]; continue; }
      any = true;
      ++hist[which][addr];
      static int shown = 0;
      if (shown++ < 20) std::printf("%d case %ld: addr %08X orig %08X native %08X\n", which, cs, addr, ow, nw);
    }
  }
  bad[which] += any;
}

void Common() {
  g_mut.clear();
  for (uint32_t a = W; a < W + 0x5000; a += 8) { const uint64_t v = R(); std::memcpy(g_base + a, &v, 8); }
  for (int i = 0; i < 64; ++i) { const uint64_t v = R(); std::memcpy(g_base + kRows + 8 * Below(0x300), &v, 8); }
  for (uint32_t i = 0; i < 101; ++i) PutU32(kDev + 64 + 4 * i, kFnState);
  for (uint32_t i = 0; i < 60; ++i) PutU32(kDev + 468 + 4 * i, kFnSampler);
  PutU32(kRdr + 456, kDev);
  PutU32(S::kGame, kGameObj);
  PutU32(kGameObj + 44, Below(2));
  PutU32(S::kDepthOwner, kDepth - 128);  // (+196 = kDepth + 68)
  PutU32(kDepth + 68, Below(2));
  PutF(S::kOne, 1.f);
  PutF(S::kByteToUnit, 1.f / 255.f);
  if (Below(16) == 0) PutU32(S::kOne, SpecialBits());
  if (Below(16) == 0) PutU32(S::kByteToUnit, SpecialBits());
  // The bone palette object: remap table (of the bones from [+8] on) and rows.
  const uint32_t first = Below(3) ? 0 : Below(1000);
  PutU32(kPal, kRemap + 2 * first);
  PutU32(kPal + 4, kRows + 48);
  PutU32(kPal + 8, first);
  for (uint32_t i = 0; i < 64; ++i) PutU16(kRemap + 2 * i, Below(100));
  if (Below(4) == 0) PutU16(kRemap + 2 * Below(64), 0xFFFF);  // (a negative bone: row -1)
  for (uint32_t i = 0; i < 64; ++i) PutU16(kIdx + 2 * i, Below(5) == 0 ? 0x8000 | Below(0x8000) : Below(64));
  for (uint32_t i = 0; i < 32; ++i) PutU32(kPtrs + 4 * i, Below(3) ? uint32_t(R()) : 0);
  for (uint32_t i = 0; i < 8; ++i) PutU32(kTab0 + 4 * i, kTab0 + 0x40 + 16 * Below(16));
  PutU32(S::kParamTable, kTab0);
  PutU32(S::kParamBlock, kTab0 + 0x40 + 16 * Below(16));
}

void M(uint32_t a, uint32_t kind) { g_mut.push_back({a, kind}); }
uint32_t FieldOrKeep() { return Below(3) == 0 ? 0xFFFFFFFFu : uint32_t(R()) & 0x7FFFFFFF; }

// One packet at p; returns its end. depth: 0 the outer list, 1 / 2 nested ones.
uint32_t Packet(uint32_t p, int depth) {
  static const uint32_t ops[] = {0x10000, 0x10001, 0x10002, 0x10003, 0x10004, 0x10005, 0x20000, 0x20001, 0x20002, 0x20003, 0x20004, 0x30000,
                                 0x40000, 0x40001, 0x50000, 0x50001, 0x60000, 0x60001, 0x60002, 0x70000, 0x80000, 0x80001, 0x80002, 0x80003,
                                 0x80004, 0x80005, 0x80006, 0xA0000, 0xA0001, 0xA0002, 0xB0000};
  const uint32_t op = ops[Below(31)];
  PutU32(p, op);
  const auto small = [&](uint32_t a, uint32_t v, uint32_t kind) { PutU32(a, v); M(a, kind); };
  switch (op) {
    case 0x10000: {
      ++cov[kTableOp];
      const uint32_t slots = 2;  // (units of the table: 8 entries)
      uint32_t q = p + 16 * (1 + slots);
      PutU32(p + 8, 1 + slots);
      for (uint32_t i = 0; i < 8; ++i) PutU32(p + 16 + 4 * i, kTab0 + 0x40 + 16 * i);
      for (uint32_t n = Below(4); n; --n) {
        const uint32_t size = 17;
        PutU32(q + 4, Below(8));
        PutU32(q + 8, size);
        q += size * 16;
      }
      PutU32(p + 4, (q - p) / 16 - 1);
      return q;
    }
    case 0x10001: case 0x10002: case 0x10003: case 0x10004: case 0x10005: case 0x20003: case 0x20004: {
      const uint32_t n = Below(5);
      if (n == 0) ++cov[kEmptyBody];
      PutU32(p + 4, n);
      p += 16;
      for (uint32_t i = 0; i < n; ++i, p += 16) {
        const bool tex = op != 0x10001 && op != 0x10002 && op != 0x10003, sampler = op == 0x10005 || op == 0x20004;
        if (tex) {
          small(p, Below(sampler ? 32 : 100), sampler ? 1 : 4);
          if (op < 0x20000) small(p + 4, Below(16), 1); else small(p + 4, uint32_t(R()), 0);
          if (sampler) {
            const uint32_t f = FieldOrKeep(), w = FieldOrKeep();
            ++cov[f == ~0u ? kFieldKeep : kFieldSet];
            ++cov[w == ~0u ? kWrapKeep : kWrapSet];
            small(p + 8, f, 2);
            small(p + 12, w, 2);
          }
        } else {
          const uint32_t c = Below(8);
          if (c == 0) ++cov[kZCount];
          small(p, Below(300), 4);
          small(p + 4, Below(16), 1);
          small(p + 8, c, 3);
        }
      }
      return p;
    }
    case 0x20000: case 0x20001: case 0x20002: {
      const uint32_t head = p;
      p += 16;
      for (uint32_t n = Below(4); n; --n) {
        const uint32_t c = Below(4) == 0 ? Below(12) : 1 + Below(3);
        small(p, Below(16) == 0 ? uint32_t(R()) : Below(260), 4);
        PutU32(p + 4, c);  // (never changed by a stand-in: it is the walk's step)
        for (uint32_t i = 0; i < c * 4; ++i) if (Below(4) == 0) M(p + 16 + 4 * i, 0);
        p += 16 * (c + 1);
      }
      if (p == head + 16) ++cov[kEmptyBody];
      PutU32(head + 4, (p - head) / 16 - 1);
      return p;
    }
    case 0x30000: PutU32(p + 4, Below(8)); return p + 16;
    case 0x40000: PutU32(p + 4, 4 * Below(101)); small(p + 8, uint32_t(R()), 0); return p + 16;
    case 0x40001: PutU32(p + 8, 4 * Below(60)); small(p + 4, Below(32), 1); small(p + 12, uint32_t(R()), 0); return p + 16;
    case 0x50000: PutU32(p + 4, kPtrs + 4 * Below(24)); small(p + 8, uint32_t(R()), 0); small(p + 12, uint32_t(R()), 0); small(p + 16, uint32_t(R()), 0); return p + 32;
    case 0x60000: PutU32(p + 4, kPtrs + 4 * Below(24)); return p + 16;
    case 0x60001: small(p + 4, Below(8) ? Below(96) : uint32_t(R()), 4); for (uint32_t i = 8; i < 20; i += 4) small(p + i, uint32_t(R()), 0); return p + 32;
    case 0x70000: small(p + 4, Below(16), 1); for (uint32_t i = 8; i < 20; i += 4) small(p + i, Below(4) ? Below(5000) : uint32_t(R()), 0); return p + 32;
    case 0x80000: case 0x80006:
      for (uint32_t i = 4; i < (op == 0x80000 ? 32u : 48u); i += 4) small(p + i, uint32_t(R()), 0);
      { const uint32_t z = p + (op == 0x80000 ? 20 : 32); if (Below(3) == 0) PutU32(z, SpecialBits()); else PutF(z, float(R() % 1000) / 999.f); }
      return p + (op == 0x80000 ? 32 : 48);
    case 0xA0000: small(p + 4, uint32_t(R()), 0); small(p + 8, Below(100), 4); small(p + 12, uint32_t(R()), 0); return p + 16;
    case 0xA0001: case 0xA0002: {
      const uint32_t n = Below(8) == 0 ? 0 : Below(20);
      if (n == 0) ++cov[kBonesNone];
      small(p + 4, Below(190), 4);
      small(p + 8, n, 3);
      PutU32(p + 12, kIdx + 2 * Below(20));
      if (op == 0xA0001) for (uint32_t i = 0; i < n; ++i) { int16_t v; std::memcpy(&v, g_base + GetU32(p + 12) + 2 * i, 2); ++cov[int16_t(__builtin_bswap16(uint16_t(v))) < 0 ? kBoneSkip : kBoneCopy]; }
      return p + 16;
    }
    case 0xB0000: { const uint32_t n = Below(6); PutU32(p + 4, n); return p + 16 * (n + 1); }
    default: for (uint32_t i = 4; i < 16; i += 4) small(p + i, uint32_t(R()), 0); return p + 16;  // 5.1, 6.2, 8.1 - 8.5
  }
}

uint32_t FillList(uint32_t p, uint32_t limit, int depth) {
  uint32_t n = depth ? Below(6) : Below(16) == 0 ? 0 : 1 + Below(20);
  if (n == 0) ++cov[depth ? kNestEmpty : kEmptyList];
  bool nest = depth < 2 && Below(3) == 0;
  while (n-- && p + 0x380 < limit) {
    if (nest && Below(4) == 0) {
      nest = Below(2) && depth == 0;
      ++cov[depth ? kNested2 : kNested];
      if (n == 0) ++cov[kNestLast];
      const uint32_t at = depth ? kNest2 : kNest;
      PutU32(p, 0x90000);
      PutU32(p + 4, at);
      PutU32(p + 8, FillList(at, at + 0x800, depth + 1));
      nest = false;  // (one per list: the nested area is built once)
      p += 16;
    } else {
      p = Packet(p, depth);
    }
  }
  return p;
}

void FillDisplay() {
  Common();
  PutU32(kCmd + 16, kRdr);
  PutU32(kCmd + 20, FillList(kCmd + 32, kNest, 0));
}

void FillCmd() {
  Common();
  const uint32_t buf = GetU32(kGameObj + 44);
  const uint32_t skip = Below(4) == 0 ? Below(8) : 0;  // the position it starts at
  uint32_t p = kCmd + 16 * skip, n = 0;
  const uint32_t want = 1 + Below(24);
  for (; n < want; ++n) {
    uint32_t type = 2 + Below(98);
    if (Below(60) == 0) { static const uint32_t b[] = {0, 1, 3, 100, 101, 0x80000000, 0xFFFFFFFF, 0x7FFFFFFF}; type = b[Below(8)]; ++cov[kBadType]; }
    const uint32_t units = 3 + Below(3);
    PutU32(p, type);
    PutU32(p + 4, kRdr);
    PutU32(p + 8, units - 1);
    for (uint32_t i = 16; i < 48; i += 4) { PutU32(p + i, Below(4) ? Below(300) : uint32_t(R())); M(p + i, 0); }
    const auto ptr = [&](uint32_t off, uint32_t v) { PutU32(p + off, v); for (size_t i = g_mut.size(); i-- > 0;) if (g_mut[i].addr == p + off) { g_mut.erase(g_mut.begin() + long(i)); break; } };
    switch (type) {
      case 56: ptr(16, kPtrs + 4 * Below(32)); cov[kNullObj] += GetU32(GetU32(p + 16)) == 0; break;
      case 70: ptr(20, kPtrs + 4 * Below(32)); break;
      case 71: ptr(24, kOut + 4 * Below(32)); break;
      case 72: case 76: if (Below(3) == 0) PutU32(p + 16, 0), ++cov[kNullObj]; break;
      case 73: ptr(16, kPtrs + 4 * Below(32)); ptr(20, kOut + 4 * Below(32)); break;
      case 74: case 78: ptr(16, kPtrs + 4 * Below(32)); break;
      case 75: ptr(28, kOut + 4 * Below(32)); break;
      case 77: ptr(16, kPtrs + 4 * Below(32)); ptr(20, kOut + 4 * Below(32)); break;
      case 81: ptr(16, Below(16)); break;
      case 83: ptr(28, Below(65536) << 16 | Below(16)); break;
      case 98: ptr(16, kFnCallback); break;
      case 19: case 31: M(p + 20, 3); break;
      default: break;
    }
    if (Below(40) == 0) PutU32(p + 8, 0xFFFFFFFF), ++cov[kEndStep];
    p += 16 * units;
  }
  PutU32(p, 3);
  PutU32(kList + 456, kDev);
  PutU32(kList + 484, skip);
  PutU32(kList + 480, (p - kCmd) / 16 + (Below(2) ? 100 : 0));
  if (Below(12) == 0) PutU32(kList + 480, Below((p - kCmd) / 16 + 1)), ++cov[kPastEnd];
  M(kList + 484, 4);
  if (Below(4) == 0) M(kList + 480, 4);
  PutU32(kList + (buf + 123) * 4, Below(50) ? kCmd : (++cov[kNoBuffer], 0));
  PutU32(kList + ((buf ^ 1) + 123) * 4, Below(50) ? uint32_t(R()) | 1 : 0);
  uint32_t count = n;
  if (Below(8) == 0) count = Below(n + 1), ++cov[count ? kCountStop : kNoCount];
  PutU32(kList + (buf + 125) * 4, count);
  if (Below(4) == 0) M(kList + (buf + 125) * 4, 3);
}

// ---- timing: a plausible stream, empty callees ------------------------------------------------------------------------------
template <class F> double Best(F fn) {
  double best = 1e18;
  for (int k = 0; k < 40; ++k) {
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 2000; ++i) fn();
    best = std::min(best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / 2000);
  }
  return best;
}
void Speed() {
  g_quiet = true;
  const auto pair = [&](const char* name, uint32_t r3, auto orig, auto native, auto reset) {
    PPCContext c{};
    c.r1.u64 = kStack;
    c.fpscr.InitHost();
    c.fpscr.disableFlushModeUnconditional();
    double o = 1e18, n = 1e18;
    for (int r = 0; r < 3; ++r) {
      o = std::min(o, Best([&] { reset(); c.r3.u64 = r3; orig(c, g_base); }));
      n = std::min(n, Best([&] { reset(); c.r3.u64 = r3; native(c, g_base); }));
    }
    std::printf("speed %s (empty callees): original %.0f ns, native %.0f ns (x%.2f)\n", name, o, n, o / n);
  };
  for (int bones : {-1, 0, 20, 60}) {
    Common();
    for (uint32_t i = 0; i < 64; ++i) PutU16(kRemap + 2 * i, i), PutU16(kIdx + 2 * i, i);
    uint32_t p = kCmd + 32;
    const auto w = [&](std::initializer_list<uint32_t> v) { uint32_t q = p; for (uint32_t x : v) PutU32(q, x), q += 4; p += uint32_t(v.size() + 3) / 4 * 16; };
    if (bones > 0) w({0xA0001, 12, uint32_t(bones), kIdx});
    if (bones < 0) for (int i = 0; i < 8; ++i) w({0x70000, 4, 0, 0, 100, 0, 0, 0});
    else {
      w({0x20000, 5, 0, 0}); w({0, 4, 0, 0}); p += 64;
      w({0x20002, 3, 0, 0}); w({30, 2, 0, 0}); p += 32;
      w({0x20004, 4, 0, 0}); for (uint32_t i = 0; i < 4; ++i) w({i, 0x1000, 9, i & 1 ? 2 : 0xFFFFFFFFu});
      for (uint32_t i = 0; i < 6; ++i) w({0x40000, 4 * i, 1, 0});
      w({0x60000, kPtrs, 0, 0}); w({0x60001, 0, 1, 2, 3, 0, 0, 0}); w({0x60002, 1, 0, 0}); w({0x70000, 4, 0, 0, 100, 0, 0, 0});
    }
    PutU32(kCmd + 16, kRdr);
    PutU32(kCmd + 20, p);
    char name[64];
    std::snprintf(name, sizeof name, bones < 0 ? "display list, 8 draws" : "display list, one mesh, %d bones", bones);
    pair(name, kCmd, orig_sub_8278B588, S::RunDisplayList, [] {});
  }
  for (int mixed : {0, 1}) {
    FillCmd();
    static const uint32_t mix[] = {81, 79, 80, 83, 66, 70, 19, 31, 65, 97, 97, 8, 9, 10, 12, 20};
    for (uint32_t i = 0; i < 128; ++i) {
      const uint32_t p = kCmd + 48 * i;
      PutU32(p, mixed ? mix[(i * 7 + i / 16) % 16] : 97);
      PutU32(p + 4, kRdr); PutU32(p + 8, 2);
      for (uint32_t k = 16; k < 48; k += 4) PutU32(p + k, 4);
      if (GetU32(p) == 70) PutU32(p + 20, kPtrs);
    }
    PutU32(kList + 480, 384);
    PutU32(kList + 492, kCmd); PutU32(kList + 496, kCmd); PutU32(kList + 500, 128); PutU32(kList + 504, 128);
    PutU32(kGameObj + 44, 0);
    pair(mixed ? "command list, 128 mixed commands" : "command list, 128 display lists", kList, orig_sub_82767DE0, S::RunCmdList, [] { PutU32(kList + 484, 0); });
  }
}
}  // namespace

int main(int argc, char** argv) {
  const long cases = argc > 1 ? atol(argv[1]) : 20000;
  rng.seed(argc > 2 ? strtoull(argv[2], nullptr, 10) : 4242);
  g_base = static_cast<uint8_t*>(mmap(nullptr, 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED) { std::puts("mmap failed"); return 2; }
  const auto put_fn = [](uint32_t a, PPCFunc* f) { std::memcpy(g_base + REX_IMAGE_BASE + REX_IMAGE_SIZE + uint64_t(a - uint32_t(REX_CODE_BASE)) * 2, &f, 8); };
  put_fn(kFnState, FnState);
  put_fn(kFnSampler, FnSampler);
  put_fn(kFnCallback, FnCallback);
  for (uint32_t i = 0; i < 40; ++i) PutU32(S::kPrims + 4 * i, i < 12 ? i % 4 : uint32_t(R()));
  if (argc > 3) { Speed(); return 0; }
  signal(SIGALRM, [](int) { std::printf("stuck in a case (a walker that never ends)\n"); std::fflush(stdout); _exit(1); });
  for (long c = 0; c < cases; ++c) {
    alarm(20);
    FillCmd();
    RunPair(0, c, kList, orig_sub_82767DE0, S::RunCmdList);
    FillDisplay();
    RunPair(1, c, kCmd, orig_sub_8278B588, S::RunDisplayList);
  }
  int fail = 0;
  static const char* const names[2] = {"cmd_list", "display_list"};
  for (int w = 0; w < 2; ++w) {
    int sites = 0, hit = 0;
    long least = 1L << 60;
    for (uint32_t s : kSites[w]) if (s) { ++sites; if (const long n = g_seen[s]) ++hit, least = std::min(least, n); else std::printf("  %s: call site %08X never reached\n", names[w], s); }
    std::printf("%s: %ld cases, %ld memory, %ld trace, %ld FP-mode, %ld register mismatches; NaN/NaN words %ld; call sites %d of %d (least %ld times), %ld trace words\n",
                names[w], cases, bad[w], trace_bad[w], fp_bad[w], reg_bad[w], nan_words[w], hit, sites, least, calls[w]);
    fail |= bad[w] || trace_bad[w] || fp_bad[w] || reg_bad[w] || hit != sites;
    for (auto& [a, n] : hist[w]) std::printf("  hist %d: %08X: %ld\n", w, a, n);
  }
  std::printf("  built:");
  for (int i = 0; i < kCovN; ++i) { std::printf(" %s %ld%s", kCovName[i], cov[i], i + 1 < kCovN ? "," : "\n"); fail |= cov[i] == 0; }
  return fail ? 1 : 0;
}
