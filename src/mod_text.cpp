// ufc3: a mod's texts in the game's language.
//
// The mod renamed its fighters in the English texts only (DAT/ytx/EN/generic.ytx). The other languages lack 1,100 of the ids its
// roster uses and still have the original names for 500 more: on a Portuguese game Islam Makhachev is "Mirko Ross". So before the
// game starts, the language's texts are written to the cache folder with those entries taken from the English table
// (mod_text_merge.h, mod_text_ids.h), and the game's DAT\ytx\<language> is pointed there. The mod's folder is not changed.
// A mod of files on the original's code (ufc3_mod_files) gets the same, with the original game's texts as the reference.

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

REXCVAR_DEFINE_BOOL(ufc3_mod_files, false, "UFC3", "The game folder is a mod's files on the original game's code (launcher page MODS)");
REXCVAR_DEFINE_STRING(ufc3_mod_original, "", "UFC3", "The original game's folder, to know which texts the mod changed");
REXCVAR_DEFINE_STRING(ufc3_save_folder, "", "UFC3", "Folder of the saves under files/ (empty = user)");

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

[[maybe_unused]] bool Renamed(uint64_t key) {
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

bool ModFiles() { return REXCVAR_GET(ufc3_mod_files); }

std::string SaveFolder() {
  const std::string name = REXCVAR_GET(ufc3_save_folder);
  return name.empty() || name.find_first_of("/\\") != std::string::npos || name.front() == '.' ? "user" : name;
}

void PrepareModText(rex::filesystem::VirtualFileSystem* vfs, const fs::path& game, const fs::path& cache) {
  const char* language = LanguageFolder();
  if (!language || !vfs) return;
  const fs::path from = game / "DAT" / "ytx" / language, english = game / "DAT" / "ytx" / "EN", to = cache / "text" / language;
  std::error_code ec;
  fs::remove_all(to, ec);
  fs::create_directories(to, ec);
  uint32_t files = 0, merged = 0, texts = 0;
#if !defined(UFC3_REBORN)
  const fs::path original = REXCVAR_GET(ufc3_mod_original).empty() ? fs::path() : fs::path(REXCVAR_GET(ufc3_mod_original)) / "DAT" / "ytx";
#endif
  // The whole folder goes over: the game opens a file through its folder.
  for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
    const fs::path name = it->path().filename();
    std::vector<uint8_t> own, en, out;
    if (!ReadAll(it->path(), own)) {
      REXLOG_WARN("[ufc3][mod] texts: could not read {}", it->path().string());
      return;
    }
    if (ReadAll(english / name, en)) {
      uint32_t kept = 0;
#if defined(UFC3_REBORN)
      const bool names = name == "generic.ytx";
      out = mod_text::Merge(en, own, [&](uint64_t key) { return names && Renamed(key); }, &kept);
#else
      // Another mod: what changed is what differs from the original game's files, when they are here (else only the missing ids).
      std::vector<uint8_t> en0, own0;
      if (!original.empty()) {
        ReadAll(original / "EN" / name, en0);
        ReadAll(original / language / name, own0);
      }
      const mod_text::Table a(en), b(own), a0(en0), b0(own0);
      out = mod_text::Merge(en, own, mod_text::Changes{a, b, a0, b0}, &kept);
#endif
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
  if (!merged) {
    REXLOG_INFO("[ufc3][mod] texts: nothing changed only in English");
    return;
  }
  constexpr char kMount[] = "\\Device\\Ufc3ModText";
  auto device = std::make_unique<rex::filesystem::HostPathDevice>(kMount, to, true);
  if (!device->Initialize() || !vfs->RegisterDevice(std::move(device))) return;
  vfs->RegisterSymbolicLink(std::string("\\Device\\Harddisk0\\Partition1\\DAT\\ytx\\") + language, kMount);
  REXLOG_INFO("[ufc3][mod] texts: {} with {} entries of the mod's English in {} of {} files", language, texts, merged, files);
}
}  // namespace ufc3
