// ufc3: the game's text tables (DAT/ytx/<language>/*.ytx) and the merge mod_text.cpp needs.
//
// File, big-endian: "DUMY", 16, ..., +0x18 "POF0", +0x1C the size of the data; the data from 0x20; then the POF0 list of where the
// data has offsets to relocate. Data: section count, 8, then per section: its hash, entry count, offset of its entries (id, offset of
// a zero-terminated UTF-16 text). Offsets count from 0x20.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ufc3::mod_text {

struct Table {
  const std::vector<uint8_t>& file;
  uint32_t data = 0;                              // size of the data
  std::unordered_map<uint64_t, uint32_t> texts;   // section << 32 | id -> offset of the text
  std::vector<std::pair<uint64_t, uint32_t>> slots;  // the same key, position (in the file) of the entry's text offset
  bool ok = false;

  uint32_t At(size_t o) const {
    return uint32_t(file[o]) << 24 | uint32_t(file[o + 1]) << 16 | uint32_t(file[o + 2]) << 8 | file[o + 3];
  }
  // The text's bytes with its terminator; 0 = it runs out of the data.
  uint32_t Length(uint32_t text) const {
    for (uint32_t o = text; uint64_t(o) + 2 <= data; o += 2)
      if (!file[0x20 + o] && !file[0x21 + o]) return o + 2 - text;
    return 0;
  }

  explicit Table(const std::vector<uint8_t>& f) : file(f) {
    if (f.size() < 0x28 || std::memcmp(f.data(), "DUMY", 4) || std::memcmp(f.data() + 0x18, "POF0", 4)) return;
    data = At(0x1C);
    if (data < 8 || uint64_t(data) + 0x20 > f.size()) return;
    const uint32_t sections = At(0x20);
    if (sections > (data - 8) / 12) return;
    for (uint32_t s = 0; s < sections; ++s) {
      const uint32_t o = 0x28 + s * 12, hash = At(o), count = At(o + 4), entries = At(o + 8);
      if (entries > data || count > (data - entries) / 8) return;
      for (uint32_t i = 0; i < count; ++i) {
        const uint32_t e = 0x20 + entries + i * 8, text = At(e + 4);
        if (text >= data || !Length(text)) return;
        const uint64_t key = uint64_t(hash) << 32 | At(e);
        texts.emplace(key, text);
        slots.emplace_back(key, e + 4);
      }
    }
    ok = true;
  }
};

// Which English texts a mod changed: the ones that differ from the original game's, unless the mod changed the language's too.
struct Changes {
  const Table &en, &lang, &original_en, &original_lang;

  static bool Same(const Table& a, uint32_t ta, const Table& b, uint32_t tb) {
    const uint32_t n = a.Length(ta);
    return n == b.Length(tb) && !std::memcmp(a.file.data() + 0x20 + ta, b.file.data() + 0x20 + tb, n);
  }
  static bool Same(const Table& a, const Table& b, uint64_t key) {
    const auto x = a.texts.find(key), y = b.texts.find(key);
    return x != a.texts.end() && y != b.texts.end() && Same(a, x->second, b, y->second);
  }
  bool operator()(uint64_t key) const {
    if (!original_en.ok || !original_lang.ok || !original_en.texts.count(key)) return false;
    return !Same(en, original_en, key) && Same(lang, original_lang, key);
  }
};

// The mod's English table with every text the language has, except where keep_english(key): the ids the language does not have and
// those it names wrongly stay English. The entries keep their places, so the POF0 list stays right; the language's texts go where
// the replaced English ones were, and what does not fit goes after them (the game loads the file whole: it should not grow much).
// Empty = not two tables of this format, or nothing to do (kept = 0).
template <typename Keep>
std::vector<uint8_t> Merge(const std::vector<uint8_t>& english, const std::vector<uint8_t>& language, Keep&& keep_english,
                           uint32_t* kept) {
  *kept = 0;
  const Table en(english), lang(language);
  if (!en.ok || !lang.ok) return {};

  std::vector<uint8_t> state(en.data, 0);  // of each byte: 1 = in a replaced English text, 2 = in one that stays
  auto mark = [&](uint32_t text, uint8_t value) {
    for (uint32_t o = text, e = text + en.Length(text); o < e; ++o) state[o] = std::max(state[o], value);
  };
  std::vector<std::pair<uint32_t, size_t>> replaced;  // the language's text, the entry's position
  for (const auto& [key, slot] : en.slots) {
    const auto t = lang.texts.find(key);
    const bool keep = t == lang.texts.end() || keep_english(key);
    mark(en.At(slot), keep ? 2 : 1);
    if (keep) ++*kept;
    else replaced.emplace_back(t->second, slot);
  }
  if (!*kept) return {};

  std::vector<std::pair<uint32_t, uint32_t>> room;  // start, end
  for (uint32_t o = 0; o < en.data; ++o) {
    if (state[o] != 1) continue;
    if (!room.empty() && room.back().second == o) ++room.back().second;
    else room.emplace_back(o, o + 1);
  }
  std::vector<uint8_t> out(english.begin(), english.begin() + 0x20 + en.data);
  std::unordered_map<uint32_t, uint32_t> moved;
  auto put = [&](size_t o, uint32_t v) {
    for (int i = 0; i < 4; ++i) out[o + i] = uint8_t(v >> (24 - 8 * i));
  };
  for (const auto& [text, slot] : replaced) {
    const auto [m, added] = moved.emplace(text, 0);
    if (added) {
      const uint32_t size = lang.Length(text);
      const uint8_t* from = language.data() + 0x20 + text;
      const auto r = std::find_if(room.begin(), room.end(), [&](const auto& x) { return x.second - x.first >= size; });
      if (r != room.end()) {
        m->second = r->first;
        r->first += size;
        std::copy(from, from + size, out.begin() + 0x20 + m->second);
      } else {
        m->second = uint32_t(out.size() - 0x20);
        out.insert(out.end(), from, from + size);
      }
    }
    put(slot, m->second);
  }
  while ((out.size() - 0x20 - en.data) % 16) out.push_back(0);
  put(0x1C, uint32_t(out.size() - 0x20));
  out.insert(out.end(), english.begin() + 0x20 + en.data, english.end());
  return out;
}

}  // namespace ufc3::mod_text
