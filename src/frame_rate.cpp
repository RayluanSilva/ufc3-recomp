// ufc3: the game's own 30 fps mode everywhere (--ufc3_fps=30), at normal speed.
//
// The Yuke's engine keeps its frame rate in a timing block at 0x833C80B8 (the same block as WWE 2K14's 0x8392DC38,
// wwe2k14-recomp src/step_rate.h): +8 the rate word (60 / 50 / 30 / 25), +12 a lock, +28 / +32 / +56 / +60 the step
// fields (float), +36 ms per update (int). Its three writers:
//   0x82748C20 set(rate)  only 25 / 30 / 50 / 60 (0 = 60), writes every field for that rate
//   0x82748D38 halve      60 -> 30, 50 -> 25 (what the cinematics run at)
//   0x82748DC8 restore    30 -> 60, 25 -> 50 unless the lock +12 is set
// At 30 the engine steps 1/30 s per update and presents every other vblank (the 360's own 30 fps cinematics), so the
// game runs at real speed. A 30 Hz guest vblank (video_mode_refresh_rate=30) instead keeps the 1/60 s step and plays
// in slow motion.
//
// --ufc3_fps=30: set(60) becomes set(30) (set(50) becomes set(25)) and restore is skipped, so every scene stays at the
// game's 30. 60 (the default) leaves the game alone.
// Except fighter select, venue / referee select and the fighter creator (the mode word 0x833CE4D4 = 0x58 / 0x5A / 0x5C, screen_navi.cpp): their
// fighters' idle animations step a fixed 1/60 s per frame and played in slow motion at 30 (seen 2026-12-07), so there
// the game keeps its 60. The game calls set / restore when it changes screens, so the rate follows the screen.

#include <atomic>
#include <cstdint>
#include <string>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

REXCVAR_DEFINE_INT32(ufc3_fps, 60, "UFC3", "Game frame rate: 60 (the game's own) or 30 (its 30 fps mode everywhere)");

REXCVAR_DEFINE_BOOL(ufc3_fps_select60, true, "UFC3",
                    "30 fps mode: keep the game's 60 on fighter select and in the creator");

REX_EXTERN(__imp__sub_82748C20);
REX_EXTERN(__imp__sub_82748DC8);

namespace {
constexpr uint32_t kMode = 0x833CE4D4, kRate = 0x833C80B8 + 8;

uint32_t Load32(const uint8_t* base, uint32_t a) { return __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + a)); }
uint32_t Mode(const uint8_t* base) { return Load32(base, kMode); }

bool Want30(const uint8_t* base) {
  if (REXCVAR_GET(ufc3_fps) != 30) return false;
  if (!REXCVAR_GET(ufc3_fps_select60)) return true;
  const uint32_t m = Mode(base);
  return m != 0x58 && m != 0x5A && m != 0x5C && m != 0x5E;  // 0x5E: venue / referee select (run_tn12 log: "screen 5E" right after 58) - slow motion at 30
}

void LogOnce(const uint8_t* base, const char* what, uint32_t asked, uint32_t given) {
  static std::atomic<int> n{0};
  if (n.fetch_add(1) < 40)
    REXLOG_INFO("[ufc3][fps] {} {} -> {} (mode {:X}, rate now {})", what, asked, given, Mode(base), Load32(base, kRate));
}
}  // namespace

// The block's fields that set(rate) writes (it writes nothing else), as set(60) and set(30) leave them: taken at the
// game's first set(60), so SyncFrameRate can switch the rate when the screen changes without a game call.
constexpr uint32_t kFields[] = {8, 28, 32, 36, 56, 60};
uint32_t g_snap60[6], g_snap30[6];
std::atomic<bool> g_snapped{false};

void Snap(const uint8_t* base, uint32_t* to) {
  for (int i = 0; i < 6; ++i) to[i] = *reinterpret_cast<const uint32_t*>(base + 0x833C80B8u + kFields[i]);
}

// set(rate)
REX_HOOK_RAW(sub_82748C20) {
  if (REXCVAR_GET(ufc3_fps) == 30) {
    const uint32_t r = ctx.r3.u32;
    if (!g_snapped.load() && (r == 60 || r == 0)) {
      __imp__sub_82748C20(ctx, base);
      Snap(base, g_snap60);
      ctx.r3.u64 = 30;
      __imp__sub_82748C20(ctx, base);
      Snap(base, g_snap30);
      g_snapped.store(true);
      ctx.r3.u64 = r;
    }
    const uint32_t to = !Want30(base) ? r : (r == 60 || r == 0) ? 30u : r == 50 ? 25u : r;
    LogOnce(base, "set", r, to);
    ctx.r3.u64 = to;
  }
  __imp__sub_82748C20(ctx, base);
}

// restore (30 -> 60). In 30 fps mode it instead makes the rate the screen's: 30 on most screens, the game's 60 on
// fighter select and in the creator.
REX_HOOK_RAW(sub_82748DC8) {
  if (REXCVAR_GET(ufc3_fps) != 30) {
    __imp__sub_82748DC8(ctx, base);
    return;
  }
  const bool want30 = Want30(base);
  const uint32_t r = Load32(base, kRate);
  const uint32_t to = want30 ? (r == 60 ? 30u : r == 50 ? 25u : r) : (r == 25 || r == 50 ? 50u : 60u);
  if (to != r) {
    ctx.r3.u64 = to;
    __imp__sub_82748C20(ctx, base);
  }
  LogOnce(base, "restore", r, to);
}

namespace ufc3 {
// From the frame-stats thread (screen_navi.cpp PollNavi, every 250 ms): fighter select and the creator open without a
// set / restore call, so when the screen changes between them and the rest, write the fields set(60) / set(30) would.
// Only between 30 and 60 (a 25 / 50 game is left alone); word stores, the game reads the block once per frame.
void SyncFrameRate(uint8_t* base) {
  // The presenter's display-timing pace follows the game's rate word (30 fps mode: every frame 2 cycles of a 60 Hz panel
  // instead of a 60 fps pace that the 30 fps frames only half fill - uneven frame times). 2026-12-08.
  {
    static uint32_t paced = 0;
    const uint32_t rate = Load32(base, kRate);
    const uint32_t want = rate == 30 || rate == 25 || rate == 50 ? rate : 60;
    if (want != paced && rex::cvar::SetFlagByName("present_target_fps", std::to_string(want))) {
      paced = want;
      REXLOG_INFO("[ufc3][fps] present pace {} fps (rate word {})", want, rate);
    }
  }
  if (REXCVAR_GET(ufc3_fps) != 30 || !g_snapped.load()) return;
  static int last = -1;
  const int want30 = Want30(base) ? 1 : 0;
  if (want30 == last) return;
  last = want30;
  const uint32_t r = Load32(base, kRate);
  if (r != 30 && r != 60) return;
  const uint32_t* from = want30 ? g_snap30 : g_snap60;
  for (int i = 0; i < 6; ++i) *reinterpret_cast<uint32_t*>(base + 0x833C80B8u + kFields[i]) = from[i];
  REXLOG_INFO("[ufc3][fps] screen {:X}: rate {} -> {}", Mode(base), r, want30 ? 30 : 60);
}
}  // namespace ufc3
