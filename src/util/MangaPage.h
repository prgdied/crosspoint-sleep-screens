#pragma once
// Local addition: saves the current .xtc/.xtch page as a BMP in the page's own gray levels.
// No Arduino includes, so the pure parts also build in a host test.

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace mangapage {

inline size_t pageBytes(uint16_t w, uint16_t h, uint8_t bitDepth) {
  return bitDepth == 2 ? static_cast<size_t>(w) * ((static_cast<size_t>(h) + 7) / 8) * 2
                       : (static_cast<size_t>(w) + 7) / 8 * h;
}

inline size_t rowBytes(uint16_t w, uint8_t bitDepth) {
  return (static_cast<size_t>(w) * (bitDepth == 2 ? 4 : 1) + 31) / 32 * 4;
}

// A FAT32-safe name that keeps its spaces.
inline std::string cleanName(const std::string& in) {
  std::string out;
  for (const char c : in) {
    if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) continue;
    out += strchr("\\/:*?\"<>|", c) ? '-' : c;
  }
  if (out.size() > 80) {
    size_t cut = 80;
    while (cut > 0 && (out[cut] & 0xC0) == 0x80) --cut;  // never split a UTF-8 character
    out.resize(cut);
  }
  while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
  const size_t start = out.find_first_not_of(" .");
  return start == std::string::npos ? "Manga" : out.substr(start);
}

// "Berserk v01" / "Berserk Vol. 1" / "One Piece Chapter 12" -> the series alone.
inline std::string seriesName(const std::string& title) {
  static constexpr const char* WORDS[] = {"volume", "vol.", "vol", "chapter", "ch.", "ch", "part", "v", "c"};
  std::string low;
  for (const char c : title) low += static_cast<char>(tolower(static_cast<unsigned char>(c)));
  for (size_t at = low.find(' ', 1); at != std::string::npos; at = low.find(' ', at + 1)) {
    for (const char* word : WORDS) {
      const size_t len = strlen(word);
      if (low.compare(at + 1, len, word) != 0) continue;
      size_t digit = at + 1 + len;
      while (digit < low.size() && low[digit] == ' ') ++digit;
      if (digit < low.size() && isdigit(static_cast<unsigned char>(low[digit]))) {
        std::string series = title.substr(0, at);
        while (!series.empty() && strchr(" -,:", series.back())) series.pop_back();
        if (!series.empty()) return cleanName(series);
      }
    }
  }
  return cleanName(title);
}

// The same for an ebook, from its file name alone, so other programs can tell without opening it:
// "\u2b58 Red Rising - Golden Son.epub" (a download from Kavita, the mark says how far it is read) -> "Red Rising", also with
// "Pierce Brown - " in front of the mark,
// "014_little_women.epub" -> "Little Women", anything else -> the name as it is.
inline std::string bookSeries(const std::string& path) {
  static constexpr const char* MARKS[] = {"\xE2\xAD\x98 ", "\xE2\x97\x94 ", "\xE2\x97\x91 ", "\xE2\x97\x95 ", "\xE2\xAC\xA4 "};
  std::string name = path.substr(path.rfind('/') + 1);
  const size_t dot = name.rfind('.');
  if (dot != std::string::npos && dot > 0) name.resize(dot);
  for (const char* mark : MARKS) {
    size_t at = name.find(mark);
    while (at != std::string::npos && at != 0 && (at < 3 || name.compare(at - 3, 3, " - ") != 0)) at = name.find(mark, at + 1);
    if (at == std::string::npos) continue;
    name.erase(0, at + strlen(mark));
    const size_t dash = name.find(" - ");
    if (dash != std::string::npos && dash > 0) name.resize(dash);
    return cleanName(name);
  }
  if (name.find('_') != std::string::npos && name.find(' ') == std::string::npos) {
    size_t digits = 0;
    while (digits < name.size() && name[digits] >= '0' && name[digits] <= '9') ++digits;
    if (digits > 0 && digits + 1 < name.size() && name[digits] == '_') name.erase(0, digits + 1);
    char before = ' ';
    for (char& c : name) {
      if (c == '_') c = ' ';
      if (before == ' ' && c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
      before = c;
    }
  }
  return cleanName(name);
}

// Out: size_t write(const uint8_t*, size_t).
template <typename Out>
bool writeHeader(Out& out, uint16_t w, uint16_t h, uint8_t bits) {
  const uint32_t stride = (static_cast<uint32_t>(w) * bits + 31) / 32 * 4;
  const uint32_t colors = bits == 1 ? 2 : 4;
  const uint32_t offset = 54 + colors * 4;
  uint8_t hdr[70] = {'B', 'M'};
  const auto put32 = [&hdr](size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) hdr[at + i] = static_cast<uint8_t>(v >> (8 * i));
  };
  put32(2, offset + stride * h);
  put32(10, offset);
  put32(14, 40);
  put32(18, w);
  put32(22, h);  // bottom-up, the order every viewer reads
  hdr[26] = 1;
  hdr[28] = bits;
  put32(34, stride * h);
  put32(38, 2835);
  put32(42, 2835);
  put32(46, colors);
  put32(50, colors);
  for (uint32_t i = 0; i < colors; ++i) {
    const uint8_t v = static_cast<uint8_t>(255 * i / (colors - 1));
    hdr[54 + i * 4] = hdr[55 + i * 4] = hdr[56 + i * 4] = v;
  }
  return out.write(hdr, offset) == offset;
}

// The page as it is. row: rowBytes() of scratch space.
template <typename Out>
bool writeBmp(Out& out, const uint8_t* page, uint16_t w, uint16_t h, uint8_t bitDepth, uint8_t* row) {
  const bool gray = bitDepth == 2;
  const uint32_t stride = rowBytes(w, bitDepth);
  // 4-bit for the grays: 2-bit BMPs would be smaller, but most programs refuse them.
  if (!writeHeader(out, w, h, gray ? 4 : 1)) return false;

  // 2-bit pages: two bit planes, columns right to left, 0 = white, 1 = dark, 2 = light, 3 = black.
  static constexpr uint8_t TO_BMP[4] = {3, 1, 2, 0};
  const size_t colBytes = (static_cast<size_t>(h) + 7) / 8;
  const uint8_t* plane2 = page + colBytes * w;
  const size_t srcRow = (static_cast<size_t>(w) + 7) / 8;
  for (int y = h - 1; y >= 0; --y) {
    memset(row, 0, stride);
    if (gray) {
      for (uint16_t x = 0; x < w; ++x) {
        const size_t at = (static_cast<size_t>(w) - 1 - x) * colBytes + y / 8;
        const int bit = 7 - (y % 8);
        const uint8_t v = static_cast<uint8_t>((((page[at] >> bit) & 1) << 1) | ((plane2[at] >> bit) & 1));
        row[x / 2] |= TO_BMP[v] << (x % 2 ? 0 : 4);
      }
    } else {
      memcpy(row, page + y * srcRow, srcRow);
    }
    if (out.write(row, stride) != stride) return false;
  }
  return true;
}

// Gray of one source pixel, 0 = black to 255 = white.
inline uint8_t grayAt(const uint8_t* page, uint16_t w, uint16_t h, uint8_t bitDepth, int x, int y) {
  if (bitDepth != 2) return (page[y * ((w + 7) / 8) + x / 8] >> (7 - x % 8)) & 1 ? 255 : 0;
  static constexpr uint8_t GRAY[4] = {255, 85, 170, 0};
  const size_t colBytes = (static_cast<size_t>(h) + 7) / 8;
  const size_t at = (static_cast<size_t>(w) - 1 - x) * colBytes + y / 8;
  const int bit = 7 - y % 8;
  return GRAY[(((page[at] >> bit) & 1) << 1) | ((page[at + colBytes * w] >> bit) & 1)];
}

// The part of the page that fills the screen without the white bars around the art. 16.16 fixed point.
struct Crop {
  int32_t x, y, step;  // step: source pixels per screen pixel
};
inline Crop fillCrop(const uint8_t* page, uint16_t w, uint16_t h, uint8_t bitDepth) {
  int left = w, right = -1, top = h, bottom = -1;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      if (grayAt(page, w, h, bitDepth, x, y) == 255) continue;
      if (x < left) left = x;
      if (x > right) right = x;
      if (y < top) top = y;
      bottom = y;
    }
  }
  if (right < 0) return {0, 0, 1 << 16};  // blank page
  const int cw = right - left + 1, ch = bottom - top + 1;
  // Zoom until the bars are gone in both directions, at most 1.25x: never more than a tenth off each side.
  int64_t step = (static_cast<int64_t>(cw) << 16) / w;
  const int64_t stepH = (static_cast<int64_t>(ch) << 16) / h;
  if (stepH < step) step = stepH;
  if (step < (4 << 16) / 5) step = (4 << 16) / 5;
  const auto start = [step](int from, int size, int screen) {
    const int64_t view = step * screen;
    int64_t at = (static_cast<int64_t>(2 * from + size) << 15) - view / 2;
    const int64_t last = (static_cast<int64_t>(screen) << 16) - view;
    return static_cast<int32_t>(at < 0 ? 0 : at > last ? last : at);
  };
  return {start(left, cw, w), start(top, ch, h), static_cast<int32_t>(step)};
}

// For dark art: 255 * (v / 255) ^ 0.45, every 15th value. Black and white stay as they are, shadows come up.
inline int lift(int v) {
  static constexpr uint8_t CURVE[18] = {0,   71,  97,  117, 133, 147, 159, 171, 182,
                                        191, 201, 210, 218, 226, 234, 241, 248, 255};
  const int i = v / 15;
  return i >= 17 ? 255 : CURVE[i] + (CURVE[i + 1] - CURVE[i]) * (v % 15) / 15;
}

inline size_t filledScratch(uint16_t w) { return rowBytes(w, 2) + (static_cast<size_t>(w) + 2) * 2 * sizeof(int16_t); }

// Writes 2-bit pages zoomed to fill the screen; scratch: filledScratch() bytes, 2-byte aligned.
template <typename Out>
bool writeFilledBmp(Out& out, const uint8_t* page, uint16_t w, uint16_t h, uint8_t bitDepth, uint8_t* scratch,
                    bool lighter = false) {
  const Crop crop = fillCrop(page, w, h, bitDepth);
  if (crop.step >= 1 << 16 && !lighter) return writeBmp(out, page, w, h, bitDepth, scratch);
  if (!writeHeader(out, w, h, 4)) return false;
  int16_t* err = reinterpret_cast<int16_t*>(scratch);
  int16_t* next = err + w + 2;
  uint8_t* row = scratch + (static_cast<size_t>(w) + 2) * 2 * sizeof(int16_t);
  const size_t stride = rowBytes(w, 2);
  memset(scratch, 0, filledScratch(w));
  const auto split = [](int32_t at, int limit, int& low, int& high, int& part) {
    if (at < 0) at = 0;
    low = at >> 16;
    part = (at >> 8) & 0xFF;
    if (low > limit - 1) low = limit - 1;
    high = low + 1 < limit ? low + 1 : low;
  };
  for (int y = h - 1; y >= 0; --y) {
    int y0, y1, fy;
    split(crop.y + y * crop.step + crop.step / 2 - (1 << 15), h, y0, y1, fy);
    memset(row, 0, stride);
    memset(next, 0, (static_cast<size_t>(w) + 2) * sizeof(int16_t));
    int carry = 0;
    for (int x = 0; x < w; ++x) {
      int x0, x1, fx;
      split(crop.x + x * crop.step + crop.step / 2 - (1 << 15), w, x0, x1, fx);
      const int upper = grayAt(page, w, h, bitDepth, x0, y0) * (256 - fx) + grayAt(page, w, h, bitDepth, x1, y0) * fx;
      const int lower = grayAt(page, w, h, bitDepth, x0, y1) * (256 - fx) + grayAt(page, w, h, bitDepth, x1, y1) * fx;
      // Back to the four grays; the rounding error goes to the neighbours (Floyd-Steinberg, in sixteenths).
      int value = (upper * (256 - fy) + lower * fy) >> 16;
      if (lighter) value = lift(value);
      value += (carry + err[x + 1]) / 16;
      const int level = value < 43 ? 0 : value < 128 ? 1 : value < 213 ? 2 : 3;
      const int off = value - level * 85;
      row[x / 2] |= level << (x % 2 ? 0 : 4);
      carry = off * 7;
      next[x] += off * 3;
      next[x + 1] += off * 5;
      next[x + 2] += off;
    }
    if (out.write(row, stride) != stride) return false;
    int16_t* done = err;
    err = next;
    next = done;
  }
  return true;
}

}  // namespace mangapage
