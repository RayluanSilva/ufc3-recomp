// ufc3: DLC packs (Xbox 360 STFS/LIVE/PIRS files, as on the console's HD: Content\0000000000000000\5451087D\00000002\*).
// The SDK's ContentManager offers the game every folder in <user>/0000000000000000/5451087D/00000002/ (marketplace
// content lives under xuid 0). So each pack found in the DLC folder (the launcher's --ufc3_dlc_dir) is extracted ONCE into
// such a folder, read with the SDK's STFS reader in 4 MB pieces (the SDK's vfs_dump wants a 512 MB buffer: too much on a
// phone). A pack the player switched off in the launcher (--ufc3_dlc_off=name,name) is moved aside to
// <user>/dlc_disabled/ (kept, so switching it back on costs no new extraction).

#include <algorithm>
#include <filesystem>
#include <queue>
#include <span>
#include <string>
#include <system_error>
#include <vector>

#include <rex/cvar.h>
#include <rex/filesystem/devices/stfs_container_device.h>
#include <rex/filesystem/file.h>
#include <rex/logging.h>
#include <rex/string.h>

REXCVAR_DEFINE_BOOL(ufc3_dlc, true, "UFC3", "Offer the DLC packs of ufc3_dlc_dir to the game");
REXCVAR_DEFINE_STRING(ufc3_dlc_dir, "", "UFC3", "Folder with the DLC pack files (STFS), as on the console's HD");
REXCVAR_DEFINE_STRING(ufc3_dlc_off, "", "UFC3", "Comma-separated pack file names the player switched off");

namespace rex::filesystem {
namespace {

namespace fs = std::filesystem;
constexpr char kMarker[] = ".ufc3_extracted";

bool ExtractPack(const fs::path& pack, const fs::path& dest) {
  StfsContainerDevice device("", pack);
  if (!device.Initialize()) {
    REXLOG_WARN("[ufc3][dlc] '{}': not a readable STFS pack", rex::path_to_utf8(pack.filename()));
    return false;
  }
  auto tmp = dest;
  tmp += ".part";
  std::error_code ec;
  fs::remove_all(tmp, ec);
  fs::create_directories(tmp, ec);

  std::vector<uint8_t> buf(4u << 20);
  size_t files = 0, bytes = 0;
  std::queue<Entry*> queue;
  queue.push(device.ResolvePath("/"));
  while (!queue.empty()) {
    Entry* entry = queue.front();
    queue.pop();
    for (auto& child : entry->children()) queue.push(child.get());
    auto out_path = tmp / rex::to_path(entry->path());
    if (entry->attributes() & kFileAttributeDirectory) {
      fs::create_directories(out_path, ec);
      continue;
    }
    fs::create_directories(out_path.parent_path(), ec);
    File* in = nullptr;
    if (entry->Open(FileAccess::kFileReadData, &in) != X_STATUS_SUCCESS || !in) {
      REXLOG_WARN("[ufc3][dlc] could not open {} in the pack", entry->path());
      continue;
    }
    FILE* out = rex::filesystem::OpenFile(out_path, "wb");
    if (!out) {
      in->Destroy();
      REXLOG_ERROR("[ufc3][dlc] could not write {}", rex::path_to_utf8(out_path));
      fs::remove_all(tmp, ec);
      return false;
    }
    size_t size = entry->size(), off = 0;
    while (off < size) {
      size_t want = std::min(buf.size(), size - off), got = 0;
      if (in->ReadSync(std::span<uint8_t>(buf.data(), want), off, &got) != X_STATUS_SUCCESS || got == 0) break;
      fwrite(buf.data(), 1, got, out);
      off += got;
    }
    fclose(out);
    in->Destroy();
    ++files;
    bytes += off;
  }
  if (FILE* m = rex::filesystem::OpenFile(tmp / kMarker, "wb")) fclose(m);
  fs::remove_all(dest, ec);
  fs::rename(tmp, dest, ec);
  if (ec) {
    REXLOG_ERROR("[ufc3][dlc] rename to {} failed: {}", rex::path_to_utf8(dest), ec.message());
    return false;
  }
  auto name = rex::string::to_utf8(device.header().metadata.display_name(XLanguage::kEnglish));
  REXLOG_INFO("[ufc3][dlc] extracted '{}' ({}): {} files, {:.1f} MB", rex::path_to_utf8(pack.filename()), name, files,
              bytes / 1048576.0);
  return true;
}

}  // namespace
}  // namespace rex::filesystem

namespace ufc3 {

// Before the game starts: make the content folder match the DLC folder and the launcher's on / off choices.
void PrepareDlc(const std::filesystem::path& user_root, uint32_t title_id) {
  namespace fs = std::filesystem;
  std::error_code ec;
  std::string dir = REXCVAR_GET(ufc3_dlc_dir);
  fs::path content = user_root / "0000000000000000" / fmt::format("{:08X}", title_id) / "00000002";
  fs::path disabled = user_root / "dlc_disabled";
  std::string off_list = "," + std::string(REXCVAR_GET(ufc3_dlc_off)) + ",";
  bool all_off = !REXCVAR_GET(ufc3_dlc);

  // Packs present in the content folder but switched off (or with DLC off) go aside.
  if (fs::is_directory(content, ec)) {
    for (auto& e : fs::directory_iterator(content, ec)) {
      if (!e.is_directory()) continue;
      auto n = rex::path_to_utf8(e.path().filename());
      if (n.ends_with(".part")) { fs::remove_all(e.path(), ec); continue; }
      if (all_off || off_list.find("," + n + ",") != std::string::npos) {
        fs::create_directories(disabled, ec);
        fs::remove_all(disabled / n, ec);
        fs::rename(e.path(), disabled / n, ec);
        REXLOG_INFO("[ufc3][dlc] '{}' switched off", n);
      }
    }
  }
  if (all_off || dir.empty() || !fs::is_directory(dir, ec)) {
    REXLOG_INFO("[ufc3][dlc] DLC {} (folder '{}')", all_off ? "off" : "folder missing", dir);
    return;
  }
  fs::create_directories(content, ec);
  int offered = 0, found = 0;
  for (auto& e : fs::directory_iterator(dir, ec)) {
    if (!e.is_regular_file()) continue;
    auto n = rex::path_to_utf8(e.path().filename());
    if (n.ends_with(".part")) continue;
    ++found;
    if (off_list.find("," + n + ",") != std::string::npos) continue;
    fs::path dest = content / n;
    if (!fs::exists(dest / ".ufc3_extracted", ec)) {
      if (fs::exists(disabled / n / ".ufc3_extracted", ec)) {  // switched back on: no new extraction
        fs::remove_all(dest, ec);
        fs::rename(disabled / n, dest, ec);
      } else if (!rex::filesystem::ExtractPack(e.path(), dest)) {
        continue;
      }
    }
    ++offered;
  }
  REXLOG_INFO("[ufc3][dlc] DLC folder {}: {} pack(s) found, {} offered to the game", dir, found, offered);
}

}  // namespace ufc3
