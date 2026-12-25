#include "core/cube_lut.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>

namespace gta6d {
namespace {

bool Space(char c) { return c == ' ' || c == '\t'; }

std::string_view Trimmed(std::string_view text) {
  while (!text.empty() && Space(text.front())) text.remove_prefix(1);
  while (!text.empty() && (Space(text.back()) || text.back() == '\r')) text.remove_suffix(1);
  return text;
}

// The next word of a line, taken off its front; empty at its end.
std::string_view Word(std::string_view* line) {
  while (!line->empty() && Space(line->front())) line->remove_prefix(1);
  size_t end = 0;
  while (end < line->size() && !Space((*line)[end])) ++end;
  const std::string_view word = line->substr(0, end);
  line->remove_prefix(end);
  return word;
}

bool Number(std::string_view word, float* out) {
  if (!word.empty() && word.front() == '+') word.remove_prefix(1);
  float value = 0;
  const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), value);
  if (word.empty() || end != word.data() + word.size() || !std::isfinite(value)) return false;
  // A number too small for a float is none at all, not a broken file.
  if (error == std::errc::result_out_of_range) value = 0.0f;
  else if (error != std::errc()) return false;
  *out = value;
  return true;
}

// `count` numbers and nothing after them.
bool Numbers(std::string_view line, float* out, int count) {
  for (int i = 0; i < count; ++i) {
    if (!Number(Word(&line), out + i)) return false;
  }
  return Trimmed(line).empty();
}

bool Refuse(std::string* error, std::string why) {
  if (error) *error = std::move(why);
  return false;
}

std::string At(int line) { return "line " + std::to_string(line); }

}  // namespace

bool IsLutName(std::string_view name) {
  constexpr std::string_view kEnd = ".cube";
  if (name.size() <= kEnd.size() || name.size() > 200 || name.front() == '.') return false;
  for (size_t i = 0; i < kEnd.size(); ++i) {
    const char c = name[name.size() - kEnd.size() + i];
    if ((c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c) != kEnd[i]) return false;
  }
  return std::none_of(name.begin(), name.end(), [](char c) {
    return static_cast<unsigned char>(c) < 32 || std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos;
  });
}

bool ReadCubeLut(std::string_view text, CubeLut* out, std::string* error) {
  if (text.size() > kMostLutBytes) return Refuse(error, "it is too large to be a LUT");
  if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
  CubeLut lut;
  size_t wanted = 0;
  for (int number = 1; !text.empty(); ++number) {
    const size_t end = text.find('\n');
    const std::string_view line = Trimmed(text.substr(0, end));
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    if (line.empty() || line.front() == '#') continue;
    const char first = line.front();
    if ((first >= '0' && first <= '9') || first == '-' || first == '+' || first == '.') {
      if (wanted == 0) return Refuse(error, "it has colours before its size (LUT_3D_SIZE), " + At(number));
      if (lut.table.size() >= wanted) {
        return Refuse(error, "it has more colours than the " + std::to_string(wanted / 3) + " its size asks for");
      }
      float colour[3];
      if (!Numbers(line, colour, 3)) return Refuse(error, "a colour in it is not three numbers, " + At(number));
      lut.table.insert(lut.table.end(), colour, colour + 3);
      continue;
    }
    std::string_view rest = line;
    const std::string_view word = Word(&rest);
    if (word == "TITLE") {
      rest = Trimmed(rest);
      if (rest.size() >= 2 && rest.front() == '"' && rest.back() == '"') rest = rest.substr(1, rest.size() - 2);
      lut.title = std::string(rest.substr(0, 200));
    } else if (word == "LUT_1D_SIZE") {
      return Refuse(error, "it is a 1D LUT, one curve for each colour, and only 3D ones can be used");
    } else if (word == "LUT_3D_SIZE") {
      float size = 0;
      if (wanted != 0 || !Numbers(rest, &size, 1) || size != std::floor(size)) {
        return Refuse(error, "its size (LUT_3D_SIZE) cannot be read, " + At(number));
      }
      if (size < kLutLeast || size > kLutMost) {
        return Refuse(error, "it has " + std::to_string(static_cast<long long>(size)) + " points a side, and only " +
                                 std::to_string(kLutLeast) + " to " + std::to_string(kLutMost) + " can be used");
      }
      lut.size = static_cast<int>(size);
      wanted = static_cast<size_t>(lut.size) * lut.size * lut.size * 3;
      lut.table.reserve(wanted);
    } else if (word == "DOMAIN_MIN" || word == "DOMAIN_MAX") {
      if (!Numbers(rest, word == "DOMAIN_MIN" ? lut.low : lut.high, 3)) {
        return Refuse(error, "its " + std::string(word) + " is not three numbers, " + At(number));
      }
    } else if (word == "LUT_3D_INPUT_RANGE") {
      float range[2];
      if (!Numbers(rest, range, 2)) return Refuse(error, "its LUT_3D_INPUT_RANGE is not two numbers, " + At(number));
      for (int i = 0; i < 3; ++i) {
        lut.low[i] = range[0];
        lut.high[i] = range[1];
      }
    } else if (wanted == 0 && lut.table.empty() && number == 1) {
      return Refuse(error, "it is not a .cube file");
    }
    // Any other word is another program's own, as the format allows.
  }
  if (wanted == 0) return Refuse(error, "it does not say how many points it has (LUT_3D_SIZE)");
  if (lut.table.size() < wanted) {
    return Refuse(error, "it ends after " + std::to_string(lut.table.size() / 3) + " of its " + std::to_string(wanted / 3) + " colours");
  }
  for (int i = 0; i < 3; ++i) {
    if (!(lut.high[i] - lut.low[i] > 1e-6f)) return Refuse(error, "its DOMAIN_MAX is not above its DOMAIN_MIN");
  }
  static std::atomic<uint64_t> last{0};
  lut.id = ++last;
  *out = std::move(lut);
  return true;
}

LutScale ScaleOf(const CubeLut& lut) {
  LutScale scale;
  for (int i = 0; i < 3; ++i) {
    scale.low[i] = lut.low[i];
    scale.per[i] = static_cast<float>(lut.size - 1) / (lut.high[i] - lut.low[i]);
  }
  return scale;
}

std::vector<float> LutPoints(const CubeLut& lut) {
  const size_t size = static_cast<size_t>(std::max(0, lut.size)), count = size * size * size;
  if (lut.size < kLutLeast || lut.table.size() != count * 3) return {};
  std::vector<float> out(count * 4);
  for (size_t i = 0; i < count; ++i) {
    for (size_t c = 0; c < 3; ++c) out[i * 4 + c] = lut.table[i * 3 + c];
  }
  const LutScale scale = ScaleOf(lut);
  const auto put = [&](size_t r, size_t g, size_t b, float value) { out[(r + size * (g + size * b)) * 4 + 3] = value; };
  put(0, 0, 0, scale.low[0]);
  put(1, 0, 0, scale.low[1]);
  put(0, 1, 0, scale.low[2]);
  put(1, 1, 0, scale.per[0]);
  put(0, 0, 1, scale.per[1]);
  put(1, 0, 1, scale.per[2]);
  return out;
}

// The same steps as lut.hlsli `lutColour`, in the same order.
void ApplyLut(const CubeLut& lut, float strength, float colour[3]) {
  if (lut.size < kLutLeast || lut.table.empty() || !(strength > 0)) return;
  const LutScale scale = ScaleOf(lut);
  const float last = static_cast<float>(lut.size - 1);
  int cell[3];
  float part[3];
  for (int i = 0; i < 3; ++i) {
    const float at = std::clamp((colour[i] - scale.low[i]) * scale.per[i], 0.0f, last);
    cell[i] = std::min(static_cast<int>(at), lut.size - 2);
    part[i] = at - static_cast<float>(cell[i]);
  }
  const auto point = [&](int r, int g, int b) {
    const size_t index = static_cast<size_t>(cell[0] + r) +
                         static_cast<size_t>(lut.size) * (static_cast<size_t>(cell[1] + g) + static_cast<size_t>(lut.size) * static_cast<size_t>(cell[2] + b));
    return &lut.table[index * 3];
  };
  // From the cell's darkest corner to its lightest, along the edges in the order of how far the colour goes along each.
  const float r = part[0], g = part[1], b = part[2];
  int first[3], second[3];
  float most, middle, least;
  const auto step = [](int to[3], int x, int y, int z) { to[0] = x; to[1] = y; to[2] = z; };
  if (r >= g) {
    if (g >= b) {
      step(first, 1, 0, 0), step(second, 1, 1, 0);
      most = r, middle = g, least = b;
    } else if (r >= b) {
      step(first, 1, 0, 0), step(second, 1, 0, 1);
      most = r, middle = b, least = g;
    } else {
      step(first, 0, 0, 1), step(second, 1, 0, 1);
      most = b, middle = r, least = g;
    }
  } else if (b >= g) {
    step(first, 0, 0, 1), step(second, 0, 1, 1);
    most = b, middle = g, least = r;
  } else if (b >= r) {
    step(first, 0, 1, 0), step(second, 0, 1, 1);
    most = g, middle = b, least = r;
  } else {
    step(first, 0, 1, 0), step(second, 1, 1, 0);
    most = g, middle = r, least = b;
  }
  const float* dark = point(0, 0, 0);
  const float* one = point(first[0], first[1], first[2]);
  const float* two = point(second[0], second[1], second[2]);
  const float* light = point(1, 1, 1);
  const float much = std::min(strength, 1.0f);
  for (int i = 0; i < 3; ++i) {
    const float made = dark[i] * (1.0f - most) + one[i] * (most - middle) + two[i] * (middle - least) + light[i] * least;
    colour[i] = std::clamp(colour[i] + (made - colour[i]) * much, 0.0f, 1.0f);
  }
}

}  // namespace gta6d
