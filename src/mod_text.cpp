// ufc3: Undisputed Reborn's fighter names in the other languages.
//
// The mod renamed its fighters in the English texts only (DAT/ytx/EN/generic.ytx). The other languages lack 1,100 of the ids its
// roster uses and still have the original names for 500 more: on a Portuguese game Islam Makhachev is "Mirko Ross". So before the
// game starts, the language's texts are written to the cache folder with those entries taken from the English table
// (mod_text_merge.h, mod_text_ids.h), and the game's DAT\ytx\<language> is pointed there. The mod's folder is not changed.

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include <rex/cvar.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/vfs.h>
#include <rex/logging.h>
#include <rex/system/flags.h>

#include "mod_text_ids.h"
#include "mod_text_merge.h"

namespace ufc3 {
namespace {
namespace fs = std::filesystem;

bool ReadAll(const fs::path& path, std::vector<uint8_t>& out) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return false;
  std::error_code ec;
  const auto size = fs::file_size(path, ec);
  out.resize(ec ? 0 : size);
  const bool ok = !out.empty() && std::fread(out.data(), 1, out.size(), f) == out.size();
  std::fclose(f);
  return ok;
}

bool WriteAll(const fs::path& path, const std::vector<uint8_t>& data) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
  return std::fclose(f) == 0 && ok;
}

bool Renamed(uint64_t key) {
  auto less = [](const mod_text::Id& a, uint64_t k) { return (uint64_t(a.section) << 32 | a.id) < k; };
  const auto* e = std::end(mod_text::kRenamed);
  const auto* i = std::lower_bound(std::begin(mod_text::kRenamed), e, key, less);
  return i != e && (uint64_t(i->section) << 32 | i->id) == key;
}

const char* LanguageFolder() {
  switch (REXCVAR_GET(user_language)) {  // XLanguage
    case 3: return "DE";
    case 4: return "FR";
    case 5: return "ES";
    case 6: return "IT";
    case 9: return "PT";
    default: return nullptr;  // English: the mod's own
  }
}
}  // namespace

void PrepareModText(rex::filesystem::VirtualFileSystem* vfs, const fs::path& game, const fs::path& cache) {
  const char* language = LanguageFolder();
  if (!language || !vfs) return;
  const fs::path from = game / "DAT" / "ytx" / language, english = game / "DAT" / "ytx" / "EN", to = cache / "text" / language;
  std::error_code ec;
  fs::remove_all(to, ec);
  fs::create_directories(to, ec);
  uint32_t files = 0, merged = 0, texts = 0;
  // The whole folder goes over: the game opens a file through its folder.
  for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
    const fs::path name = it->path().filename();
    std::vector<uint8_t> own, en, out;
    if (!ReadAll(it->path(), own)) {
      REXLOG_WARN("[ufc3][mod] texts: could not read {}", it->path().string());
      return;
    }
    if (ReadAll(english / name, en)) {
      const bool names = name == "generic.ytx";
      uint32_t kept = 0;
      out = mod_text::Merge(en, own, [&](uint64_t key) { return names && Renamed(key); }, &kept);
      if (!out.empty()) {
        ++merged;
        texts += kept;
      }
    }
    if (!WriteAll(to / name, out.empty() ? own : out)) {
      REXLOG_WARN("[ufc3][mod] texts: could not write {}", (to / name).string());
      return;
    }
    ++files;
  }
  if (ec || !files) {
    REXLOG_WARN("[ufc3][mod] texts: {} not read ({})", from.string(), ec.message());
    return;
  }
  constexpr char kMount[] = "\\Device\\Ufc3ModText";
  auto device = std::make_unique<rex::filesystem::HostPathDevice>(kMount, to, true);
  if (!device->Initialize() || !vfs->RegisterDevice(std::move(device))) return;
  vfs->RegisterSymbolicLink(std::string("\\Device\\Harddisk0\\Partition1\\DAT\\ytx\\") + language, kMount);
  REXLOG_INFO("[ufc3][mod] texts: {} with {} entries of the mod's English in {} of {} files", language, texts, merged, files);
}
}  // namespace ufc3
