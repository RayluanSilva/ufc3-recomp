// ufc3: which screen the game is on, for the per-screen touch buttons (TouchPad sets).
//
// Found by dumping the game's globals (ufc3_dump_globals) three times per screen on 18 screens over three boots and
// keeping the words that never changed within a kind of screen (2026-12-07):
//   0x833CE4D4  the game's mode: 0x56 the menus (main menu, rules, match options, the creator's first menu),
//               0x58 fighter select, 0x5C the fighter creator (every tab, its dialogs), 0x6C a match
//   0x833DEE64  1 while a match is paused
//   0x83578D74  0xA during a match's cinematics (the versus screen, the referee), 9 while fighting / paused
// (The game's own button bar is drawn from sprites per screen, and its SetNavi number changes on few screens.)
// PollNavi() reads them from the frame-stats thread every 250 ms; TouchOverlay.nativeContext() returns the set.

#include <jni.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

// Diagnostic: set ufc3_dump_globals=<tag> (live) to write the game's globals (0x83000000-0x8363FFFF) to
// <files>/g_<tag>.bin, for finding more screen variables by comparing dumps taken on different screens.
REXCVAR_DEFINE_STRING(ufc3_dump_globals, "", "UFC3", "Diagnostic: dump the game's globals to files/g_<tag>.bin");

// Diagnostic (the purple seats and the wrong replay screens, TRUE NATIVE only): in a match, one frame traced (SDK gpu_tex_trace: draws,
// textures, picture) every 2 s of the cinematics and the result, and every 6 s of the fight.
REXCVAR_DEFINE_INT32(ufc3_tex_trace_auto, 0, "UFC3", "Diagnostic: the most frames to trace by themselves in the matches of this run (0 = off)");

namespace ufc3 {
void SyncFrameRate(uint8_t* base);  // frame_rate.cpp
void SyncShadows(const uint8_t* base);  // perf_defaults.cpp
bool InMatchPhase(uint32_t phase);
bool OnFighterSelect(const uint8_t* base);
namespace {
constexpr uint32_t kMode = 0x833CE4D4, kPaused = 0x833DEE64, kMatchPhase = 0x83578D74;
// TouchPad's sets (the same numbers as the 2K15 port's, so its layouts carry over).
constexpr int kSetFull = 0, kSetFight = 1, kSetMenu = 2, kSetPause = 3, kSetEntrance = 4, kSetSelect = 5,
              kSetCreate = 9;
std::atomic<int> g_set{kSetMenu};

uint32_t Load32(const uint8_t* base, uint32_t a) { return __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + a)); }

// The match modes: 6C a fight; the training arena is 66 from fighter select (2026-12-19 phone log 004: 58 -> 5A -> 66, phase 8,
// the pause flag like 6C) and 70 from the creator (2026-12-14 logs: 5C -> 62 / 6A -> 70, phase 8 / 9). Every mode from 60 up is
// taken as a match: the menus, select, venue select and the creator are below 0x60, and the modes a fight only passes through
// while loading (62, 66, 68, 6A) do so in phase A, the cinematics set (no buttons) either way.
bool MatchMode(uint32_t mode) { return mode >= 0x60 && mode < 0x80; }

int SetFor(uint32_t mode, uint32_t paused, uint32_t phase) {
  if (MatchMode(mode)) mode = 0x6C;
  switch (mode) {
    case 0x58: return kSetSelect;
    case 0x5C: return kSetCreate;
    case 0x6C:
      if (paused == 1) return kSetPause;
      // A: the cinematics; B: the fight is over (result, decision, replays: 2026-12-14 log 027 ends "phase 9 -> B"). Neither has
      // anything to fight with, so no buttons: the gesture set (tap = A to go on). 2026-12-19, the user: buttons only in the fight.
      if (phase == 0xA || phase == 0xB) return kSetEntrance;
      return InMatchPhase(phase) ? kSetFight : kSetSelect;  // after the match: fighter select (mode still 6C)
    default: return kSetMenu;
  }
}
}  // namespace

// The match's own phases (0x83578D74): A cinematics, 8 / 9 / B the fight (between rounds, fighting, its end). After the
// match the game goes back to fighter select without leaving mode 6C, with the phase at 7 (2026-12-19 log: "mode 6C
// paused 0 phase 7" on fighter select). Any other phase in mode 6C is that screen.
bool InMatchPhase(uint32_t phase) { return phase == 0x8 || phase == 0x9 || phase == 0xA || phase == 0xB; }

// Fighter select by either path: mode 58, or mode 6C after a match (frame_rate.cpp: the game's 60 there too).
bool OnFighterSelect(const uint8_t* base) {
  const uint32_t mode = Load32(base, kMode);
  return mode == 0x58 || (mode == 0x6C && Load32(base, kPaused) != 1 && !InMatchPhase(Load32(base, kMatchPhase)));
}

int CurrentTouchSet() { return g_set.load(std::memory_order_relaxed); }

// Every 250 ms. A trace waits for nothing: the SDK writes it on the next frame.
void AutoTexTrace(uint32_t mode, uint32_t paused, uint32_t phase) {
  static int done = 0, wait = 0;
  if (done >= REXCVAR_GET(ufc3_tex_trace_auto) || !MatchMode(mode) || paused == 1 || !InMatchPhase(phase)) return;
  if (wait-- > 0) return;
  wait = phase == 0xA || phase == 0xB ? 7 : 23;
  ++done;
  rex::cvar::SetFlagByName("gpu_tex_trace", std::to_string(done));
  REXLOG_WARN("[ufc3][tex-trace] {} asked: mode {:X} phase {:X}", done, mode, phase);  // (warn: kept with log_level=warn)
}

void PollNavi() {
  auto* ks = REX_KERNEL_STATE();
  if (!ks || !ks->memory()) return;
  const uint8_t* base = ks->memory()->TranslateVirtual<const uint8_t*>(0);
  SyncFrameRate(ks->memory()->TranslateVirtual<uint8_t*>(0));
  SyncShadows(base);
  static std::string dumped;
  const std::string tag = REXCVAR_GET(ufc3_dump_globals);
  if (!tag.empty() && tag != dumped) {
    dumped = tag;
    const std::string path = "/sdcard/Android/data/com.recomp.ufc3/files/g_" + tag + ".bin";
    if (FILE* f = std::fopen(path.c_str(), "wb")) {
      std::fwrite(base + 0x83000000u, 1, 0x640000, f);
      // then, per global word that points into the guest heaps, the first word it points at (an object's vtable)
      for (uint32_t a = 0x83000000u; a < 0x83640000u; a += 4) {
        const uint32_t p = Load32(base, a);
        uint32_t v = 0, prot = 0;
        const bool heap = !(p & 3) && ((p >= 0x40000000u && p < 0x80000000u) || (p >= 0xA0000000u && p < 0xFFFF0000u));
        auto* heap_of = heap ? ks->memory()->LookupHeap(p) : nullptr;
        if (heap_of && heap_of->QueryProtect(p, &prot) && (prot & rex::memory::kMemoryProtectRead))
          v = *reinterpret_cast<const uint32_t*>(base + p);
        std::fwrite(&v, 4, 1, f);
      }
      std::fclose(f);
      REXLOG_INFO("[ufc3][dump] {}", path);
    }
  }
  const uint32_t mode = Load32(base, kMode), paused = Load32(base, kPaused), phase = Load32(base, kMatchPhase);
  AutoTexTrace(mode, paused, phase);
  static uint32_t last_mode = ~0u, last_paused = ~0u, last_phase = ~0u;
  const int set = SetFor(mode, paused, phase);
  if (mode != last_mode || paused != last_paused || phase != last_phase) {
    REXLOG_INFO("[ufc3][screen] mode {:X} paused {} phase {:X} -> touch set {}", mode, paused, phase, set);
    last_mode = mode;
    last_paused = paused;
    last_phase = phase;
  }
  g_set.store(set, std::memory_order_relaxed);
}
}  // namespace ufc3

// TouchOverlay.nativeContext(): the touch set for the screen the game is on.
extern "C" JNIEXPORT jlong JNICALL Java_com_recomp_ufc3_TouchOverlay_nativeContext(JNIEnv*, jclass) {
  return ufc3::CurrentTouchSet();
}
