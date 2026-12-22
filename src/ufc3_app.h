// ufc3 - ReXGlue Recompiled Project (UFC Undisputed 3, Xbox 360 -> Android)

#pragma once

#include <filesystem>
#include <string>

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
bool ApplyModImage(rex::memory::Memory* memory);                 // mod_image.cpp: the mod's patches in the loaded image
// mod_text.cpp: the texts a mod changed only in English, in the game's language; ModFiles() = a mod of files on the original's code
void PrepareModText(rex::filesystem::VirtualFileSystem* vfs, const std::filesystem::path& game, const std::filesystem::path& cache);
bool ModFiles();
std::string SaveFolder();
// mod_cache.cpp: the shaders and pipelines the original game already prepared on this phone
void SeedModCache(const std::filesystem::path& original, const std::filesystem::path& mod);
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
#if !defined(UFC3_REBORN)
    if (ufc3::ModFiles())
#endif
      ufc3::PrepareModText(runtime()->file_system(), game_data_root(), cache_root());
#if defined(UFC3_REBORN)
    ufc3::SeedModCache(cache_root().parent_path() / "cache", cache_root());  // before the shader storage opens
#endif
    ufc3::DumpGuestImage(runtime()->memory()->TranslateVirtual<const uint8_t*>(uint32_t(PPCImageConfig.image_base)),
                         size_t(PPCImageConfig.image_size));
  }

#if defined(UFC3_REBORN)
  // The recompiled code is the mod's executable with its patches built in: the loaded image gets the same patches.
  void OnPostLoadXexImage() override { ufc3::ApplyModImage(runtime()->memory()); }
#endif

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
#if defined(UFC3_REBORN)
    paths.user_data_root = files / "user_reborn";  // the mod's roster does not fit the original game's saves
    paths.cache_root = files / "cache_reborn";
#else
    paths.user_data_root = files / ufc3::SaveFolder();  // "user", or a mod's own
    paths.cache_root = files / "cache";
#endif
  }
#endif
};
