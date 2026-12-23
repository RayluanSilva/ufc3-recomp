// ufc3: which screen the game is on, for the per-screen touch buttons (TouchPad sets).
//
// Found by dumping the game's globals (ufc3_dump_globals) three times per screen on 18 screens over three boots and
// keeping the words that never changed within a kind of screen (2026-12-07):
//   0x833CE4D4  the game's mode: 0x56 the menus (main menu, rules, match options, the creator's first menu),
//               0x58 fighter select, 0x5C the fighter creator (every tab, its dialogs), 0x6C a match
//   0x833DEE64  1 while a match is paused
//   0x83574A08  the match object (null outside a match; the game leaves the mode at 0x6C after one), and in it:
//     +14920  how the fight was decided: 0 not yet, 3 / 4 ... after it (0x82B85818 writes it with the winner); back to 0 when
//             the menu after the replays opens
//     +14928  the winner, -1 until there is one and again when a rematch is set up
//     +15728  bit 0x800: the round is being fought. The match's update (0x82B4A510) writes it every frame, in the training
//             arena too; clear in the entrances and the round card
// Until 2026-12-22 the match's phase was read from 0x83578D74. That is only the runtime's count of open files (0x82F916A0 +1,
// 0x82F91958 -1): it fits a first UFC exhibition and is off by one in a rematch, PRIDE and IBJJF, whose fights had no buttons.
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
bool OnFighterSelect(const uint8_t* base);
namespace {
constexpr uint32_t kMode = 0x833CE4D4, kPaused = 0x833DEE64, kMatch = 0x83574A08;
// TouchPad's sets (the same numbers as the 2K15 port's, so its layouts carry over).
constexpr int kSetFull = 0, kSetFight = 1, kSetMenu = 2, kSetPause = 3, kSetEntrance = 4, kSetSelect = 5,
              kSetCreate = 9;
std::atomic<int> g_set{kSetMenu};

uint32_t Load32(const uint8_t* base, uint32_t a) { return __builtin_bswap32(*reinterpret_cast<const uint32_t*>(base + a)); }

// The match modes: 6C a fight; the training arena is 66 from fighter select (2026-12-19 phone log 004: 58 -> 5A -> 66) and 70
// from the creator (2026-12-14 logs: 5C -> 62 / 6A -> 70). Every mode from 60 up is taken as a match: the menus, select, venue
// select and the creator are below 0x60.
bool MatchMode(uint32_t mode) { return mode >= 0x60 && mode < 0x80; }

// The match object's state, as the poller last read it.
struct Match {
  bool exists = false;
  uint32_t decided = 0, winner = 0, round = 0;
  bool Decided() const { return decided != 0 || winner != ~0u; }
  bool operator==(const Match&) const = default;
};
std::atomic<bool> g_fighting{false};

Match ReadMatch(const uint8_t* base) {
  Match m;
  const uint32_t object = Load32(base, kMatch);
  if (!object || (object & 3)) return m;
  // Asked of the heap first: the object is freed at the end of the match.
  auto* memory = REX_KERNEL_STATE()->memory();
  for (uint32_t a : {object + 14920, object + 14928, object + 15728}) {
    uint32_t prot = 0;
    auto* heap = memory->LookupHeap(a);
    if (!heap || !heap->QueryProtect(a, &prot) || !(prot & rex::memory::kMemoryProtectRead)) return m;
  }
  m.exists = true;
  m.decided = Load32(base, object + 14920);
  m.winner = Load32(base, object + 14928);
  m.round = Load32(base, object + 15728) & 0x800;
  return m;
}

// True while the players can fight (or the fight is paused). A knockout decides the fight at once, but the player can go on hitting
// until the referee stops it: the round bit stays on for those 7-8 s (2026-12-22 phone log) and first clears at the cut to the
// scenes. From there it is over until the next fight is set up: the bit comes back in the replays and in the results menu (a draw
// has no winner there, so the end is remembered).
bool Fighting(uint32_t mode, const Match& m) {
  static int clear = 3;
  static bool over = false, after = false;  // over: no more hitting; after: decided, still hitting
  if (!MatchMode(mode) || !m.exists) {
    over = false;
    after = false;
  } else if (m.Decided()) {
    after = true;
    if (!m.round || m.decided == 0) over = true;  // the cut to the scenes, or already the results menu
  } else if (!m.round) {
    over = false;
    after = false;
  } else if (after) {
    over = true;
  }
  if (!MatchMode(mode) || !m.exists || over) clear = 3;
  else if (m.round || mode > 0x6C) clear = 0;  // (the creator's arena)
  else if (clear < 3) ++clear;                 // the bit has to be clear for three polls
  return clear < 3;
}

int SetFor(uint32_t mode, uint32_t paused, const Match& m, bool fighting) {
  switch (mode) {
    case 0x58: return kSetSelect;
    case 0x5C: return kSetCreate;
    default:
      if (!MatchMode(mode)) return kSetMenu;
      if (!m.exists) return kSetSelect;  // loading, or the menus after the match (mode still 6C, the pause word too)
      if (paused == 1) return kSetPause;
      // The entrances, the replays, the result: nothing to fight with, so no buttons: the gesture set (tap = A to go on).
      return fighting ? kSetFight : kSetEntrance;
  }
}
}  // namespace

// While a round is fought (perf_defaults.cpp: the shadows).
bool InFight() { return g_fighting.load(std::memory_order_relaxed); }

// The game's own pause menu is open (tn/background_pause.h).
bool GamePaused() { return Load32(REX_KERNEL_STATE()->memory()->TranslateVirtual<const uint8_t*>(0), kPaused) == 1; }

// Fighter select by either path: mode 58, or mode 6C after a match (frame_rate.cpp: the game's 60 there too).
bool OnFighterSelect(const uint8_t* base) {
  const uint32_t mode = Load32(base, kMode);
  return mode == 0x58 || (mode == 0x6C && Load32(base, kMatch) == 0);
}

int CurrentTouchSet() { return g_set.load(std::memory_order_relaxed); }

// Every 250 ms. A trace waits for nothing: the SDK writes it on the next frame.
void AutoTexTrace(uint32_t mode, uint32_t paused, bool match, bool fighting) {
  static int done = 0, wait = 0;
  if (done >= REXCVAR_GET(ufc3_tex_trace_auto) || !MatchMode(mode) || paused == 1 || !match) return;
  if (wait-- > 0) return;
  wait = fighting ? 23 : 7;
  ++done;
  rex::cvar::SetFlagByName("gpu_tex_trace", std::to_string(done));
  REXLOG_WARN("[ufc3][tex-trace] {} asked: mode {:X} {}", done, mode, fighting ? "fight" : "scene");  // (warn: kept with log_level=warn)
}

void PollNavi() {
  auto* ks = REX_KERNEL_STATE();
  if (!ks || !ks->memory()) return;
  const uint8_t* base = ks->memory()->TranslateVirtual<const uint8_t*>(0);
  const uint32_t mode = Load32(base, kMode), paused = Load32(base, kPaused);
  const Match match = ReadMatch(base);
  const bool fighting = Fighting(mode, match);
  g_fighting.store(fighting && !match.Decided(), std::memory_order_relaxed);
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
  AutoTexTrace(mode, paused, match.exists, fighting);
  static uint32_t last_mode = ~0u, last_paused = ~0u;
  static Match last_match;
  static int last_set = -1;
  const int set = SetFor(mode, paused, match, fighting);
  if (mode != last_mode || paused != last_paused || !(match == last_match) || set != last_set) {
    REXLOG_WARN("[ufc3][screen] mode {:X} paused {} match {} decided {} winner {} round {} -> touch set {}", mode, paused, match.exists ? 1 : 0,
                match.decided, static_cast<int32_t>(match.winner), match.round ? 1 : 0, set);
    last_mode = mode;
    last_paused = paused;
    last_match = match;
    last_set = set;
  }
  g_set.store(set, std::memory_order_relaxed);
}
}  // namespace ufc3

// TouchOverlay.nativeContext(): the touch set for the screen the game is on.
extern "C" JNIEXPORT jlong JNICALL Java_com_recomp_ufc3_TouchOverlay_nativeContext(JNIEnv*, jclass) {
  return ufc3::CurrentTouchSet();
}
