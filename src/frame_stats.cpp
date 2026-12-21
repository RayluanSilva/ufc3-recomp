// ufc3: frame statistics from the SDK's present counter (rex::perf::frame_events, bumped at every guest frame that reaches
// vkQueuePresentKHR). A thread samples it 4 times a second for:
//   - the FPS overlay (GameActivity.nativeFps over JNI: fps, GPU ms per frame)
//   - perf_log_csv (the SDK's flag, unused by the SDK itself): one line a second, time,fps,frame_ms,last_gap_ms,gpu_ms
//   - the driver trial file (ufc3_driver_trial): removed after 600 presented frames, so the launcher knows the chosen
//     driver got past the boot
//   - Android: the ADPF performance hint (ufc3_perf_hint): the busiest game threads in one hint session, a 60 fps target
//     and the measured frame time reported, so the CPU governor gives a slow frame its clocks (wwe2k14-recomp Session 64
//     did the same per frame; here per sample).

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/perf/frame_events.h>

#include "native_fn.h"

#if defined(__ANDROID__)
#include <dirent.h>
#include <dlfcn.h>
#include <jni.h>
#include <unistd.h>
#include <cerrno>
#include <sys/resource.h>
#endif

REXCVAR_DEFINE_BOOL(ufc3_fps_stats, false, "UFC3", "Measure the GPU time per frame too (FPS overlay)");
REXCVAR_DEFINE_INT32(ufc3_io_priority, -10, "UFC3", "Android: nice value for the game's disc reader thread (0 = leave it)");
REXCVAR_DEFINE_BOOL(ufc3_perf_hint, true, "UFC3", "Android: ADPF performance hint for the busiest game threads");
REXCVAR_DEFINE_INT32(ufc3_perf_hint_work_pct, 130, "UFC3",
                     "Android ADPF: on-time frames report the busiest hinted thread's CPU time per frame times this percent (the work, "
                     "not the frame interval: at a locked 30 fps the interval always equals the target, so the governor never lowered "
                     "the clocks). A late frame reports its interval. 0 = always the interval (the old report)")
    .range(0, 400);
REXCVAR_DEFINE_BOOL(ufc3_dynamic_res, false, "UFC3",
                    "Dynamic resolution (TRUE NATIVE): the fight scene is drawn smaller while the GPU is near its frame budget, back to "
                    "full when it is light (sets gpu_native_owned_draw_ratio once a second)");
REXCVAR_DEFINE_INT32(ufc3_dynamic_res_high_pct, 80, "UFC3", "Dynamic resolution: GPU time above this percent of the frame budget lowers the ratio")
    .range(10, 100);
REXCVAR_DEFINE_INT32(ufc3_dynamic_res_low_pct, 60, "UFC3", "Dynamic resolution: GPU time below this percent for 3 s raises the ratio")
    .range(5, 95);
REXCVAR_DEFINE_INT32(ufc3_dynamic_res_min, 75, "UFC3", "Dynamic resolution: lowest scene size, percent of each side").range(50, 100);
REXCVAR_DEFINE_STRING(ufc3_driver_trial, "", "UFC3", "Trial file removed after 600 presented frames");
REXCVAR_DEFINE_STRING(ufc3_live_flags, "", "UFC3", "Diagnosis: name=value file re-applied whenever it changes");

namespace ufc3 {
void PollNavi();  // screen_navi.cpp
namespace {

std::atomic<float> g_fps{0.f}, g_gpu_ms{0.f};
constexpr uint64_t kTrialFrames = 600;

#if defined(__ANDROID__)
// ADPF through dlsym (API 33+; the app's minimum is 28).
struct PerfHint {
  using GetManager = void* (*)();
  using Create = void* (*)(void*, const int32_t*, size_t, int64_t);
  using Report = int (*)(void*, int64_t);
  using Close = void (*)(void*);
  using UpdateTarget = int (*)(void*, int64_t);
  GetManager get_manager = nullptr;
  Create create = nullptr;
  Report report = nullptr;
  Close close = nullptr;
  UpdateTarget update_target = nullptr;
  void* manager = nullptr;
  void* session = nullptr;
  // The frame time the session aims for: follows the presented rate (30 or 60). A fixed 16.7 ms target at 30 fps saw
  // every 33 ms frame as twice over budget, so the governor kept the CPU at top clocks the whole fight (heat).
  int64_t target_ns = 16'666'667;
  std::vector<int32_t> tids;
  std::unordered_map<int32_t, uint64_t> last_ticks;

  bool Init() {
    void* lib = dlopen("libandroid.so", RTLD_NOW);
    if (!lib) return false;
    get_manager = reinterpret_cast<GetManager>(dlsym(lib, "APerformanceHint_getManager"));
    create = reinterpret_cast<Create>(dlsym(lib, "APerformanceHint_createSession"));
    report = reinterpret_cast<Report>(dlsym(lib, "APerformanceHint_reportActualWorkDuration"));
    close = reinterpret_cast<Close>(dlsym(lib, "APerformanceHint_closeSession"));
    update_target = reinterpret_cast<UpdateTarget>(dlsym(lib, "APerformanceHint_updateTargetWorkDuration"));
    if (!get_manager || !create || !report || !close) return false;
    manager = get_manager();
    return manager != nullptr;
  }

  // utime + stime of every thread of this process (clock ticks).
  static std::unordered_map<int32_t, uint64_t> ThreadTicks() {
    std::unordered_map<int32_t, uint64_t> out;
    DIR* d = opendir("/proc/self/task");
    if (!d) return out;
    while (dirent* e = readdir(d)) {
      int32_t tid = atoi(e->d_name);
      if (tid <= 0) continue;
      char path[64], buf[512];
      snprintf(path, sizeof(path), "/proc/self/task/%d/stat", tid);
      FILE* f = fopen(path, "r");
      if (!f) continue;
      size_t n = fread(buf, 1, sizeof(buf) - 1, f);
      fclose(f);
      buf[n] = 0;
      const char* p = strrchr(buf, ')');  // the name may hold spaces
      if (!p) continue;
      unsigned long long ut = 0, st = 0;
      // after ")": state(3) ... utime is field 14, stime 15
      if (sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &ut, &st) == 2) out[tid] = ut + st;
    }
    closedir(d);
    return out;
  }

  // CPU seconds the busiest hinted thread used since the last call (only the hinted threads' stat files are read).
  std::unordered_map<int32_t, uint64_t> work_ticks;
  double BusiestThreadSeconds() {
    const double hz = double(sysconf(_SC_CLK_TCK));
    double best = 0.0;
    std::unordered_map<int32_t, uint64_t> now;
    for (int32_t tid : tids) {
      char path[64], buf[512];
      snprintf(path, sizeof(path), "/proc/self/task/%d/stat", tid);
      FILE* f = fopen(path, "r");
      if (!f) continue;
      size_t n = fread(buf, 1, sizeof(buf) - 1, f);
      fclose(f);
      buf[n] = 0;
      const char* p = strrchr(buf, ')');
      unsigned long long ut = 0, st = 0;
      if (!p || sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &ut, &st) != 2) continue;
      now[tid] = ut + st;
      auto it = work_ticks.find(tid);
      if (it != work_ticks.end() && ut + st >= it->second) best = std::max(best, double(ut + st - it->second) / hz);
    }
    work_ticks = std::move(now);
    return best;
  }

  // Every few seconds: the threads that used at least a quarter of a core since the last pick (at most 8).
  void Repick(double seconds) {
    auto now = ThreadTicks();
    const double hz = double(sysconf(_SC_CLK_TCK));
    std::vector<std::pair<double, int32_t>> busy;
    for (auto& [tid, ticks] : now) {
      auto it = last_ticks.find(tid);
      if (it == last_ticks.end() || ticks < it->second) continue;
      double share = double(ticks - it->second) / hz / seconds;
      if (share >= 0.25) busy.push_back({share, tid});
    }
    last_ticks = std::move(now);
    std::sort(busy.rbegin(), busy.rend());
    if (busy.size() > 8) busy.resize(8);
    std::vector<int32_t> pick;
    for (auto& b : busy) pick.push_back(b.second);
    std::sort(pick.begin(), pick.end());
    if (pick.empty() || pick == tids) return;
    if (session) close(session);
    session = create(manager, pick.data(), pick.size(), target_ns);
    tids = session ? pick : std::vector<int32_t>{};
    REXLOG_INFO("[ufc3] perf hint: {} busy thread(s){}", pick.size(), session ? "" : " - createSession failed");
  }
};
#endif

// ufc3_live_flags: a text file of "name=value" lines, read again whenever it changes (checked once a second), each line
// applied with SetFlagByName. Lets a test change SDK flags (shader skip lists, perf switches) in a running fight
// without a restart; adb pushes the file. Lines starting with # are ignored.
void PollLiveFlags(std::chrono::steady_clock::time_point now) {
  static std::string path = REXCVAR_GET(ufc3_live_flags);
  static std::chrono::steady_clock::time_point last;
  static std::string last_text;
  if (path.empty() || now - last < std::chrono::seconds(1)) return;
  last = now;
  FILE* f = fopen(path.c_str(), "r");
  if (!f) return;
  std::string text;
  char buf[4096];
  while (size_t n = fread(buf, 1, sizeof(buf), f)) text.append(buf, n);
  fclose(f);
  if (text == last_text) return;
  last_text = text;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t end = text.find('\n', pos);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(pos, end - pos);
    pos = end + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string name = line.substr(0, eq), value = line.substr(eq + 1);
    const bool ok = rex::cvar::SetFlagByName(name, value);
    REXLOG_INFO("[ufc3][live] {} = '{}'{}", name, value, ok ? "" : " (failed)");
  }
}

void Run() {
  using clock = std::chrono::steady_clock;
  auto& ev = rex::perf::frame_events::Get();
  std::string csv_path = rex::cvar::GetFlagByName("perf_log_csv");
  // The GPU time (timestamp queries) is measured for the overlay and for the CSV's gpu_ms column (it stayed 0 when
  // only the CSV was on).
  if (REXCVAR_GET(ufc3_fps_stats) || !csv_path.empty()) ev.measure_gpu.store(true, std::memory_order_relaxed);
  FILE* csv = csv_path.empty() ? nullptr : fopen(csv_path.c_str(), "w");
  if (csv) {
    fputs("time_s,fps,frame_ms,last_gap_ms,gpu_ms\n", csv);
    REXLOG_INFO("[ufc3] perf CSV: {}", csv_path);
  } else if (!csv_path.empty()) {
    REXLOG_WARN("[ufc3] perf CSV: cannot write {}", csv_path);
  }
  std::string trial = REXCVAR_GET(ufc3_driver_trial);

#if defined(__ANDROID__)
  PerfHint hint;
  bool hint_on = REXCVAR_GET(ufc3_perf_hint) && hint.Init();
  REXLOG_INFO("[ufc3] perf hint (ADPF): {}", hint_on ? "on" : (REXCVAR_GET(ufc3_perf_hint) ? "not available" : "off"));
  auto last_pick = clock::now();
#endif

  const auto start = clock::now();
  uint64_t frames_window[4] = {};
  clock::time_point times_window[4];
  for (auto& t : times_window) t = start;
  uint64_t last_presents = ev.presents.load(std::memory_order_acquire);
  for (auto& f : frames_window) f = last_presents;
  auto last_sample = start, last_csv = start;
#if defined(__ANDROID__)
  auto last_io_scan = start;
  std::vector<int> io_raised;
#endif
  int slot = 0;
  // (The ratio only acts under TRUE NATIVE, the owned scene pass; elsewhere the flag is absent or inert.)
  // (The GPU library registers the flag when it loads: looked up at each sample until it is there.)
  const bool dres_wanted = REXCVAR_GET(ufc3_dynamic_res);
  bool dres_on = false;
  if (dres_wanted) ev.measure_gpu.store(true, std::memory_order_relaxed);
  double dres_ratio = 1.0;
  float dres_gpu_sum = 0.f;
  int dres_samples = 0, dres_light = 0;
  auto last_dres = start;
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    const auto now = clock::now();
#if defined(__ANDROID__)
    ufc3::native_fn::RefreshModes();  // native functions: a live cvar change reaches the hooks within 250 ms
#endif
    const uint64_t presents = ev.presents.load(std::memory_order_acquire);
    // 1 s window over the last 4 samples
    const int oldest = slot;
    const double span = std::chrono::duration<double>(now - times_window[oldest]).count();
    const float fps = span > 0 ? float(double(presents - frames_window[oldest]) / span) : 0.f;
    frames_window[slot] = presents;
    times_window[slot] = now;
    slot = (slot + 1) & 3;
    g_fps.store(fps, std::memory_order_relaxed);
    const float gpu_ms = float(ev.gpu_frame_us.load(std::memory_order_relaxed)) / 1000.f;
    g_gpu_ms.store(gpu_ms, std::memory_order_relaxed);

    if (!trial.empty() && presents >= kTrialFrames) {
      if (remove(trial.c_str()) == 0) REXLOG_INFO("[driver] {} frames presented: trial file removed", kTrialFrames);
      trial.clear();
    }
    if (csv && now - last_csv >= std::chrono::seconds(1)) {
      last_csv = now;
      fprintf(csv, "%.1f,%.1f,%.2f,%.2f,%.2f\n", std::chrono::duration<double>(now - start).count(), fps,
              fps > 0 ? 1000.f / fps : 0.f, ev.present_gap_us.load(std::memory_order_relaxed) / 1000.f, gpu_ms);
      fflush(csv);
    }
    // Dynamic resolution: once a second, the scene pass's draw ratio from the GPU time against the frame budget.
    if (dres_wanted && !dres_on && rex::cvar::GetFlagInfo("gpu_native_owned_draw_ratio")) {
      dres_on = true;
      last_dres = now;
      REXLOG_INFO("[ufc3][dres] dynamic resolution on: down above {}% of the frame budget, up below {}%, never below {}%",
                  REXCVAR_GET(ufc3_dynamic_res_high_pct), REXCVAR_GET(ufc3_dynamic_res_low_pct), REXCVAR_GET(ufc3_dynamic_res_min));
    }
    if (dres_on) {
      dres_gpu_sum += gpu_ms;
      ++dres_samples;
      if (now - last_dres >= std::chrono::seconds(1)) {
        last_dres = now;
        const float avg = dres_gpu_sum / float(dres_samples);
        dres_gpu_sum = 0.f;
        dres_samples = 0;
        const float budget = (fps > 0.f && fps < 45.f) ? 33.333f : 16.667f;
        const float load = avg / budget * 100.f;
        const double min_ratio = std::clamp(REXCVAR_GET(ufc3_dynamic_res_min) / 100.0, 0.5, 1.0);
        double next = dres_ratio;
        if (avg > 0.f && load > float(REXCVAR_GET(ufc3_dynamic_res_high_pct))) {
          next = std::max(min_ratio, dres_ratio - 0.05);  // heavy: down at once
          dres_light = 0;
        } else if (avg > 0.f && load < float(REXCVAR_GET(ufc3_dynamic_res_low_pct))) {
          if (++dres_light >= 3) {  // light for 3 s: up one step
            next = std::min(1.0, dres_ratio + 0.05);
            dres_light = 0;
          }
        } else {
          dres_light = 0;
        }
        if (next != dres_ratio) {
          dres_ratio = next;
          rex::cvar::SetFlagByName("gpu_native_owned_draw_ratio", std::to_string(dres_ratio));
          REXLOG_INFO("[ufc3][dres] ratio {:.2f} (GPU {:.1f} ms of {:.1f}, {:.0f} fps)", dres_ratio, avg, budget, fps);
        }
      }
    }
#if defined(__ANDROID__)
    if (hint_on) {
      const double since = std::chrono::duration<double>(now - last_pick).count();
      if (since >= 4.0 || hint.tids.empty()) {
        hint.Repick(since);
        last_pick = now;
      }
      // 30 or 60: below 45 presented fps the game is in its 30 fps mode (or a 60 scene running slow, which the 33 ms
      // target still lets the governor see).
      const int64_t want_ns = (fps > 0.f && fps < 45.f) ? int64_t(33'333'333) : int64_t(16'666'667);
      if (want_ns != hint.target_ns) {
        hint.target_ns = want_ns;
        if (hint.session && hint.update_target) hint.update_target(hint.session, want_ns);
        REXLOG_INFO("[ufc3] perf hint: target {:.1f} ms", want_ns / 1e6);
      }
      const uint64_t n = presents - last_presents;
      const double busiest_s = hint.session ? hint.BusiestThreadSeconds() : 0.0;  // (read every sample: the delta spans one)
      if (hint.session && n > 0) {
        const double sample = std::chrono::duration<double>(now - last_sample).count();
        const int64_t interval_ns = int64_t(sample / double(n) * 1e9);
        int64_t actual_ns = interval_ns;
        // On time (not past the target by more than 5%): the work, so a light frame lets the clocks come down. The clock
        // tick is 10 ms, so the busiest thread's time is coarse over one 250 ms sample; the margin covers it and the hand-off
        // between threads. Late: the interval, so the governor sees the miss as before.
        const int32_t pct = REXCVAR_GET(ufc3_perf_hint_work_pct);
        if (pct > 0 && interval_ns <= hint.target_ns + hint.target_ns / 20) {
          const int64_t work_ns = int64_t(busiest_s / double(n) * 1e9 * pct / 100.0);
          actual_ns = std::min(interval_ns, std::max<int64_t>(work_ns, 1'000'000));
        }
        hint.report(hint.session, actual_ns);
      }
    }
#endif
#if defined(__ANDROID__)
    // The game's disc reader (guest thread "CFileReadThread"; it ran at nice -4, below the render threads at -20): raised to
    // -10 so the loads between screens and rounds wait less for the CPU (2026-12-08). Rescanned every 4 s (threads come
    // and go); each thread set once.
    if (REXCVAR_GET(ufc3_io_priority) != 0 && now - last_io_scan >= std::chrono::seconds(4)) {
      last_io_scan = now;
      if (DIR* d = opendir("/proc/self/task")) {
        while (dirent* e = readdir(d)) {
          const int tid = atoi(e->d_name);
          if (tid <= 0 || std::find(io_raised.begin(), io_raised.end(), tid) != io_raised.end()) continue;
          char path[64], name[32] = {};
          snprintf(path, sizeof(path), "/proc/self/task/%d/comm", tid);
          if (FILE* f = fopen(path, "r")) {
            if (fgets(name, sizeof(name), f)) name[strcspn(name, "\n")] = 0;
            fclose(f);
          }
          if (strncmp(name, "CFileRead", 9) != 0) continue;
          io_raised.push_back(tid);
          const int r = setpriority(PRIO_PROCESS, tid, REXCVAR_GET(ufc3_io_priority));
          REXLOG_INFO("[ufc3] disc reader {} (tid {}) nice {}: {}", name, tid, REXCVAR_GET(ufc3_io_priority),
                      r == 0 ? "set" : strerror(errno));
        }
        closedir(d);
      }
    }
#endif
    last_presents = presents;
    last_sample = now;
    PollLiveFlags(now);
    PollNavi();
  }
}

}  // namespace

// OnPostSetup: the GPU library and its flags are loaded.
void StartFrameStats() { std::thread(Run).detach(); }

}  // namespace ufc3

#if defined(__ANDROID__)
// GameActivity's FPS overlay: {fps, GPU ms per frame (0 = not measured)}.
extern "C" JNIEXPORT jfloatArray JNICALL Java_com_recomp_ufc3_GameActivity_nativeFps(JNIEnv* env, jclass) {
  jfloatArray out = env->NewFloatArray(2);
  const jfloat v[2] = {ufc3::g_fps.load(std::memory_order_relaxed), ufc3::g_gpu_ms.load(std::memory_order_relaxed)};
  env->SetFloatArrayRegion(out, 0, 2, v);
  return out;
}
#endif

// Diagnosis: the loaded game image (the XEX's decompressed PE, before the first guest instruction) written to a file.
REXCVAR_DEFINE_STRING(ufc3_dump_image, "", "UFC3", "Write the loaded game image to this file at start (diagnosis)");
namespace ufc3 {
void DumpGuestImage(const uint8_t* data, size_t size) {
  const std::string path = REXCVAR_GET(ufc3_dump_image);
  if (path.empty() || !data) return;
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) { REXLOG_WARN("[ufc3] image dump: cannot write {}", path); return; }
  size_t n = fwrite(data, 1, size, f);
  fclose(f);
  REXLOG_INFO("[ufc3] image dump: {} bytes -> {}", n, path);
}
}  // namespace ufc3
