// ufc3: joins two shader storage files of the SDK (used by mod_cache.cpp; no engine headers, so it is tested on the PC).
// .xsh  = the guest shaders seen so far: 'XESH', version, then {u64 hash, u32 dwords (31 bits) + type (1 bit), microcode}
// .xnps = the pipelines made so far:     'XNPS', version, modification version, record size, then {u64 hash, record}
#pragma once

#include <cstdint>
#include <cstring>
#include <unordered_set>
#include <vector>

#define XXH_INLINE_ALL
#include <xxhash.h>

namespace ufc3::mod_cache {
using Bytes = std::vector<uint8_t>;

template <typename T>
T At(const Bytes& b, size_t at) {
  T v;
  std::memcpy(&v, b.data() + at, sizeof(v));
  return v;
}

// Calls record(hash, start, end) for each whole record whose hash matches; returns where the good part ends (0: not such a file).
template <typename F>
size_t Walk(const Bytes& b, bool shaders, F&& record) {
  const size_t header = shaders ? 8 : 16;
  if (b.size() < header || At<uint32_t>(b, 0) != (shaders ? 0x48534558u : 0x53504E58u)) return 0;
  const size_t fixed = shaders ? 0 : At<uint32_t>(b, 12);
  if (!shaders && (!fixed || fixed > 4096)) return 0;
  const size_t head = shaders ? 12 : 8;
  size_t at = header;
  while (b.size() - at >= head) {
    const uint64_t hash = At<uint64_t>(b, at);
    const size_t size = shaders ? size_t(At<uint32_t>(b, at + 8) & 0x7FFFFFFFu) * 4 : fixed;
    if (b.size() - at - head < size || XXH3_64bits(b.data() + at + head, size) != hash) break;
    record(hash, at, at + head + size);
    at += head + size;
  }
  return at;
}

// Adds to `own` the records only `other` has; returns how many. Files of different versions are not joined.
inline size_t Join(Bytes& own, const Bytes& other, bool shaders) {
  const size_t header = shaders ? 8 : 16;
  std::unordered_set<uint64_t> have;
  size_t added = 0;
  const auto none = [](uint64_t, size_t, size_t) {};
  if (!Walk(other, shaders, none)) return 0;
  if (own.empty()) own.assign(other.begin(), other.begin() + header);
  const size_t good = Walk(own, shaders, [&](uint64_t h, size_t, size_t) { have.insert(h); });
  if (!good || std::memcmp(own.data(), other.data(), header) != 0) return 0;
  own.resize(good);  // (a torn tail: the SDK cuts it too)
  Walk(other, shaders, [&](uint64_t h, size_t from, size_t to) {
    if (!have.insert(h).second) return;
    own.insert(own.end(), other.begin() + from, other.begin() + to);
    ++added;
  });
  return added;
}
}  // namespace ufc3::mod_cache
