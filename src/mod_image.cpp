// ufc3: the Undisputed Reborn variant (UFC3_REBORN, libmain_reborn.so). Its recompiled code was generated from the mod's
// default.xex with the mod's own patches written into it (tools/reborn/make_xex.py). The player's folder has the plain
// default.xex, so the same patches go into the loaded image here, before the first guest instruction: the patched tables,
// strings and data must match the code. Nothing in the mod's folder is changed.
//
// The patches are linked in (generated/reborn/reborn_delta.bin): "RBD1", count, then per run: address, length, the
// original bytes, the patched bytes. Every original byte is compared first: another version of the mod must not run here.

#include <cstdlib>
#include <cstring>
#include <string>

#include <rex/logging.h>
#include <rex/system/xmemory.h>
#include <rex/ui/windowed_app.h>

__asm__(
    ".section .rodata\n"
    ".balign 16\n"
    ".hidden ufc3_reborn_delta\n"
    ".hidden ufc3_reborn_delta_end\n"
    ".globl ufc3_reborn_delta\n"
    ".globl ufc3_reborn_delta_end\n"
    "ufc3_reborn_delta:\n"
    ".incbin \"" UFC3_REBORN_DELTA "\"\n"
    "ufc3_reborn_delta_end:\n"
    ".previous\n");
extern "C" const uint8_t ufc3_reborn_delta[];
extern "C" const uint8_t ufc3_reborn_delta_end[];

namespace ufc3 {
namespace {
uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

template <typename F>
void ForEachRun(F&& f) {
  const uint8_t* p = ufc3_reborn_delta + 8;
  for (uint32_t n = Be32(ufc3_reborn_delta + 4); n; --n) {
    const uint32_t address = Be32(p), size = Be32(p + 4);
    f(address, size, p + 8, p + 8 + size);
    p += 8 + size_t(size) * 2;
  }
}
}  // namespace

bool ApplyModImage(rex::memory::Memory* memory) {
  uint32_t runs = 0, bytes = 0, wrong = 0;
  ForEachRun([&](uint32_t address, uint32_t size, const uint8_t* from, const uint8_t*) {
    if (std::memcmp(memory->TranslateVirtual<const uint8_t*>(address), from, size)) {
      if (!wrong++) REXLOG_ERROR("[ufc3][mod] the loaded default.xex is not Reborn 1.2's: first difference at {:08X}", address);
    }
  });
  if (wrong) {
    REXLOG_ERROR("[ufc3][mod] {} patched places differ: this version of the mod is not supported by this build", wrong);
    std::_Exit(1);  // the code of one version over the data of another only crashes later
  }
  ForEachRun([&](uint32_t address, uint32_t size, const uint8_t*, const uint8_t* to) {
    auto* heap = memory->LookupHeap(address);
    const uint32_t page = heap->page_size(), lo = address & ~(page - 1), hi = (address + size + page - 1) & ~(page - 1);
    uint32_t old = 0;
    heap->Protect(lo, hi - lo, rex::memory::kMemoryProtectRead | rex::memory::kMemoryProtectWrite, &old);
    std::memcpy(memory->TranslateVirtual<uint8_t*>(address), to, size);
    if (old) heap->Protect(lo, hi - lo, old);
    ++runs;
    bytes += size;
  });
  REXLOG_INFO("[ufc3][mod] Undisputed Reborn 1.2: {} patches applied ({} bytes)", runs, bytes);
  return true;
}
}  // namespace ufc3
