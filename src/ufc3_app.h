// ufc3 - ReXGlue Recompiled Project (UFC Undisputed 3, Xbox 360 -> Android)

#pragma once

#include <filesystem>

#include <rex/rex_app.h>
#include <rex/runtime.h>
#include <rex/system/xmemory.h>
#include <rex/cvar.h>

#include "tn/d3d_owned.h"  // TRUE NATIVE: the D3D-layer stack's flag set

namespace ufc3 {
void ApplyPerfDefaults();                                       // perf_defaults.cpp
void LogModifiedFlags();                                        // perf_defaults.cpp
void StartFrameStats();
void PollNavi();                                                // screen_navi.cpp
int CurrentTouchSet();
void SyncFrameRate(uint8_t* base);                               // frame_rate.cpp: the 30 fps mode's rate per screen                                          // screen_navi.cpp: the touch set for the screen
void DumpGuestImage(const uint8_t* data, size_t size);  // frame_stats.cpp                                         // frame_stats.cpp
#if defined(__ANDROID__)
void InstallAndroidDriver();                                    // android_driver.cpp
#endif
void PrepareDlc(const std::filesystem::path& user_root, uint32_t title_id);  // dlc.cpp
}  // namespace ufc3

class Ufc3App : public rex::ReXApp {
 public:
  // Config and logging are up, the runtime is not: the recovered generic performance flags go in here (the
  // launcher's command line and ufc3.toml still win), then every changed flag is logged once.
  void OnPostInitLogging() override {
    // TRUE NATIVE (launcher switch ufc3_true_native) = the whole D3D-layer stack (src/tn, ufc3_d3d_owned). Its flags go
    // first, so where a generic perf default disagrees the TRUE NATIVE value wins (both only set flags still at default).
    if (rex::cvar::GetFlagByName("ufc3_true_native") == "true" &&
        rex::cvar::GetFlagSource("ufc3_d3d_owned") == rex::cvar::Source::kDefault) {
      rex::cvar::SetFlagByName("ufc3_d3d_owned", "true");
    }
    ufc3::d3d_owned::Apply();
    ufc3::ApplyPerfDefaults();
  }

  // The GPU library is loaded and its flags registered: log every flag that is not at its default.
  void OnPostSetup() override {
    ufc3::LogModifiedFlags();
    ufc3::StartFrameStats();  // FPS overlay, perf CSV, driver trial file, ADPF hint
  }

  // Before the game's first instruction: the DLC packs of the launcher's folder become content folders.
  void OnPreLaunchModule() override {
    ufc3::PrepareDlc(user_data_root(), 0x5451087D);
    ufc3::DumpGuestImage(runtime()->memory()->TranslateVirtual<const uint8_t*>(uint32_t(PPCImageConfig.image_base)),
                         size_t(PPCImageConfig.image_size));
  }

  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<Ufc3App>(new Ufc3App(ctx, "ufc3",
        PPCImageConfig));
  }

  // Without a GPU plugin the runtime logs "no GPU emulation loaded" and shows nothing.
  void OnPreSetup(rex::RuntimeConfig& config) override {
    if (config.gpu_plugin.empty()) config.gpu_plugin = "xenos";
#if defined(__ANDROID__)
    ufc3::InstallAndroidDriver();  // before anything starts Vulkan
#endif
  }

#if defined(__ANDROID__)
  // SDL_main made the app's files folder (Android/data/com.recomp.ufc3/files) the working folder.
  //   files/game   the game (default.xex + DAT + ...), pushed with tools\android\push_game.ps1
  //   files/user   saves / profile
  //   files/logs   the log (the SDK's default)
  void OnConfigurePaths(rex::PathConfig& paths) override {
    auto files = std::filesystem::current_path();
    if (paths.game_data_root.empty()) paths.game_data_root = files / "game";
    paths.user_data_root = files / "user";
    paths.cache_root = files / "cache";
  }
#endif
};
