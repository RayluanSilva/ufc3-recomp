#pragma once
// ufc3 (2026-12-23): the game stands still while the app is in the background. SDL stops its own event loop and the audio devices there, but
// the guest kept running: a fight went on without the player, with the CPU and the GPU busy behind another app. SDL calls the event watchers
// at the moment of the pause (SDL_androidevents.c Android_OnPause), so the thread that swaps the game's frames waits at the end of the
// current frame and the rest of the guest runs dry behind it; loads and saves already started on other threads finish.
#include <chrono>

#include <rex/cvar.h>

#if defined(__ANDROID__)
#include <SDL3/SDL.h>

#include <atomic>
#include <condition_variable>
#include <mutex>

#include <rex/logging.h>

REXCVAR_DEFINE_BOOL(ufc3_background_pause, true, "UFC3", "The game stops while the app is in the background and goes on when it comes back. Live");

namespace ufc3 {
bool InFight();     // screen_navi.cpp: a round is being fought (not decided)
bool GamePaused();  // screen_navi.cpp: the game's own pause menu is open
}

namespace ufc3::background_pause {

inline std::mutex g_mutex;
inline std::condition_variable g_change;
inline bool g_background = false;

// The fight comes back in the game's pause menu: START is held for the player until the menu is open, at most half a second.
inline std::atomic<int64_t> g_start_until{0};  // steady clock, ms; 0 = not pressing
inline int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline bool PressStart() {
  const int64_t until = g_start_until.load(std::memory_order_relaxed);
  if (!until) return false;
  if (GamePaused() || NowMs() > until) {
    REXLOG_WARN("[ufc3][background] pause menu {}", GamePaused() ? "open" : "did not open");
    g_start_until.store(0, std::memory_order_relaxed);
    return false;
  }
  return true;
}

// Inside SDL's watcher lock: only the flag is set here.
inline bool SDLCALL Watch(void*, SDL_Event* event) {
  bool background;
  switch (event->type) {
    case SDL_EVENT_DID_ENTER_BACKGROUND: background = true; break;
    case SDL_EVENT_DID_ENTER_FOREGROUND:
    case SDL_EVENT_QUIT:         // (closed from the background: nothing may stay blocked)
    case SDL_EVENT_TERMINATING: background = false; break;
    default: return true;
  }
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_background = background;
  }
  g_change.notify_all();
  return true;
}

// Called by the thread that swaps, once a frame.
inline void Wait() {
  static const bool watching = SDL_AddEventWatch(Watch, nullptr);
  if (!watching || !REXCVAR_GET(ufc3_background_pause)) return;
  std::unique_lock<std::mutex> lock(g_mutex);
  if (!g_background) return;
  const bool fight = InFight() && !GamePaused();
  const auto since = std::chrono::steady_clock::now();
  REXLOG_WARN("[ufc3][background] the game is paused");
  g_change.wait(lock, [] { return !g_background; });
  REXLOG_WARN("[ufc3][background] the game goes on after {:.1f} s",
              std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count());
  if (fight) g_start_until.store(NowMs() + 500, std::memory_order_relaxed);
}

}  // namespace ufc3::background_pause
#else
namespace ufc3::background_pause {
inline void Wait() {}
inline bool PressStart() { return false; }
}
#endif
