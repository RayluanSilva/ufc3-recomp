// ufc3: the mod starts with what the original game's runs on this phone already prepared.
//
// Undisputed Reborn has a cache folder of its own, empty at first, and each effect drawn for the first time makes a pipeline: a
// freeze. Its shaders are the original game's (measured 2026-12-22: 211 of 211 shaders and 328 of 330 pipelines of the mod's cache
// were already in the original's). So before the shader storage opens, the records only the original's cache has are added to the
// mod's (mod_cache_merge.h), and the SDK may start from the original's driver cache (vulkan_disk_pipeline_cache_seed: used only when
// it is the running driver's). The original's files are only read.

#include <cstdio>
#include <filesystem>
#include <system_error>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "mod_cache_merge.h"

namespace ufc3 {
namespace {
namespace fs = std::filesystem;

mod_cache::Bytes ReadAll(const fs::path& path) {
  mod_cache::Bytes out;
  std::error_code ec;
  const auto size = fs::file_size(path, ec);
  if (ec || !size) return out;
  FILE* f = std::fopen(path.string().c_str(), "rb");
  if (!f) return out;
  out.resize(size_t(size));
  if (std::fread(out.data(), 1, out.size(), f) != out.size()) out.clear();
  std::fclose(f);
  return out;
}

// Whole file or nothing.
bool Replace(const fs::path& path, const mod_cache::Bytes& data) {
  const fs::path part = path.string() + ".part";
  FILE* f = std::fopen(part.string().c_str(), "wb");
  if (!f) return false;
  bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
  ok = std::fclose(f) == 0 && ok;
  std::error_code ec;
  if (ok) fs::rename(part, path, ec);
  if (!ok || ec) fs::remove(part, ec);
  return ok && !ec;
}
}  // namespace

void SeedModCache(const fs::path& original, const fs::path& mod) {
  const fs::path from = original / "shaders" / "shareable", to = mod / "shaders" / "shareable";
  std::error_code ec;
  if (!fs::is_directory(from, ec)) return;  // the original game never ran here
  fs::create_directories(to, ec);
  for (const char* name : {"5451087D.xsh", "5451087D.native.fbo.vk.xnps"}) {
    const fs::path file = to / name;
    const mod_cache::Bytes other = ReadAll(from / name);
    mod_cache::Bytes own = ReadAll(file);
    if (own.empty() && fs::exists(file, ec) && fs::file_size(file, ec)) continue;  // there but unreadable: leave it
    const size_t added = mod_cache::Join(own, other, name[8] == '.' && name[9] == 'x');
    if (added && !Replace(file, own)) {
      REXLOG_WARN("[mod] shader cache: cannot write {}", file.string());
    } else {
      REXLOG_INFO("[mod] shader cache: {} records of the original game added to {}", added, name);
    }
  }
  const fs::path driver = from / "5451087D.vkpc";
  if (fs::exists(driver, ec)) rex::cvar::SetFlagByName("vulkan_disk_pipeline_cache_seed", driver.string());
}
}  // namespace ufc3
