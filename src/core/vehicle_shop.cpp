#include "core/vehicle_shop.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace gta6d {

const ShopSlot* VehicleShop::Find(uint32_t slot) const {
  for (const ShopSlot& one : slots) {
    if (one.slot == slot) return &one;
  }
  return nullptr;
}

void PartNames::Load(std::string_view text) {
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string_view::npos) end = text.size();
    std::string_view line = text.substr(at, end - at);
    at = end + 1;
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.size() < 4 || line[0] != 'P' || line[1] != '|') continue;
    const size_t bar = line.find('|', 2);
    if (bar == std::string_view::npos || bar == 2) continue;
    const std::string hex(line.substr(2, bar - 2));
    char* stop = nullptr;
    const unsigned long item = std::strtoul(hex.c_str(), &stop, 16);
    if (!stop || *stop != '\0' || item == 0) continue;
    std::string name = CleanPartName(line.substr(bar + 1));
    if (!name.empty()) names_[static_cast<uint32_t>(item)] = std::move(name);
  }
}

const std::string* PartNames::Find(uint32_t item) const {
  const auto found = names_.find(item);
  return found == names_.end() ? nullptr : &found->second;
}

std::string CleanPartName(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  size_t at = 0;
  while (at < raw.size()) {
    if (raw[at] == '~') {
      // A tag of the game's text: ~case_lower~, ~case_end~, ~s~... Its words go, what it wraps stays.
      const size_t close = raw.find('~', at + 1);
      if (close == std::string_view::npos) break;
      at = close + 1;
      continue;
    }
    out.push_back(raw[at++]);
  }
  // Spaces the tags left twice, and at the ends.
  std::string tidy;
  for (const char c : out) {
    if (c == ' ' && (tidy.empty() || tidy.back() == ' ')) continue;
    tidy.push_back(c);
  }
  while (!tidy.empty() && tidy.back() == ' ') tidy.pop_back();
  return tidy;
}

namespace {

struct Hsl {
  float h = 0, s = 0, l = 0, d = 0;
};

Hsl ToHsl(uint8_t r8, uint8_t g8, uint8_t b8) {
  const float r = r8 / 255.0f, g = g8 / 255.0f, b = b8 / 255.0f;
  const float most = std::max(r, std::max(g, b)), least = std::min(r, std::min(g, b));
  Hsl out;
  out.l = (most + least) * 0.5f;
  out.d = most - least;
  out.s = out.d < 1e-4f ? 0.0f : out.d / (1.0f - std::fabs(2.0f * out.l - 1.0f));
  if (out.d < 1e-4f) return out;
  float h = 0;
  if (most == r) {
    h = std::fmod((g - b) / out.d, 6.0f);
  } else if (most == g) {
    h = (b - r) / out.d + 2.0f;
  } else {
    h = (r - g) / out.d + 4.0f;
  }
  h *= 60.0f;
  if (h < 0) h += 360.0f;
  out.h = h;
  return out;
}

bool Grey(const Hsl& c) { return c.s < 0.12f || c.d < 0.06f; }

std::string Lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

// "Paint 57", "Factory Paint Color 128", "Interior Respray 283": a name that only numbers an item in a list.
bool NumberedName(const std::string& name) {
  if (name.empty()) return true;
  size_t end = name.size();
  size_t digits = 0;
  while (end > 0 && std::isdigit(static_cast<unsigned char>(name[end - 1]))) {
    --end;
    ++digits;
  }
  return digits > 0 && end > 0 && name[end - 1] == ' ';
}

}  // namespace

std::string ColourWords(uint8_t r, uint8_t g, uint8_t b) {
  const Hsl c = ToHsl(r, g, b);
  if (Grey(c)) {
    if (c.l < 0.08f) return "Black";
    if (c.l > 0.92f) return "White";
    if (c.l < 0.3f) return "Dark Grey";
    if (c.l > 0.62f) return "Silver";
    return "Grey";
  }
  static const struct {
    float to;
    const char* name;
  } kHues[] = {{12, "Red"},      {40, "Orange"}, {52, "Gold"},    {68, "Yellow"},  {90, "Lime"},
               {150, "Green"},   {175, "Teal"},  {195, "Cyan"},   {215, "Sky Blue"}, {245, "Blue"},
               {270, "Indigo"},  {290, "Purple"}, {320, "Magenta"}, {345, "Pink"},  {361, "Red"}};
  std::string name = "Red";
  for (const auto& hue : kHues) {
    if (c.h < hue.to) {
      name = hue.name;
      break;
    }
  }
  if (name == "Orange" && c.l < 0.35f) {
    name = "Brown";
  } else if (name == "Red" && c.l > 0.7f) {
    name = "Pink";
  } else if (c.l < 0.35f) {
    name = "Dark " + name;
  } else if (c.l > 0.75f) {
    name = "Pale " + name;
  } else if (c.l > 0.6f) {
    name = "Light " + name;
  }
  if (c.s < 0.3f && c.l >= 0.35f && c.l <= 0.75f) name = "Muted " + name;
  return name;
}

std::string ColourHex(uint8_t r, uint8_t g, uint8_t b) {
  char text[8];
  std::snprintf(text, sizeof(text), "#%02X%02X%02X", r, g, b);
  return text;
}

std::string PartLabel(const ShopPart& part, uint32_t slot, size_t index) {
  if (part.item == 0) return "None";
  if (part.colour) {
    if (!NumberedName(part.name)) return part.name;
    return ColourWords(part.r, part.g, part.b) + " " + ColourHex(part.r, part.g, part.b);
  }
  if (!part.name.empty()) return part.name;
  const char* slot_name = LookSlotName(slot);
  return std::string(slot_name ? slot_name : "Part") + " " + std::to_string(index + 1);
}

std::string PartLabelIn(const ShopSlot* slot, uint32_t item) {
  if (item == 0) return "None";
  if (slot) {
    for (size_t i = 0; i < slot->parts.size(); ++i) {
      if (slot->parts[i].item == item) return PartLabel(slot->parts[i], slot->slot, i);
    }
  }
  // One the vehicle came with that the shop does not offer (the game's pick when it made it).
  return "Its own";
}

uint32_t PartIn(const std::vector<VehiclePart>& look, uint32_t slot) {
  for (const VehiclePart& part : look) {
    if (part.slot == slot) return part.item;
  }
  return 0;
}

std::vector<VehiclePart> WithPart(const std::vector<VehiclePart>& look, uint32_t slot, uint32_t item) {
  std::vector<VehiclePart> out;
  bool put = false;
  // In LookSlots' order; a part in a slot that is none of them keeps its place at the end.
  for (const LookSlot& one : LookSlots()) {
    if (one.slot == slot) {
      if (item) out.push_back({slot, item});
      put = true;
      continue;
    }
    const uint32_t has = PartIn(look, one.slot);
    if (has) out.push_back({one.slot, has});
  }
  for (const VehiclePart& part : look) {
    if (!FindLookSlot(part.slot) && part.slot != slot) out.push_back(part);
  }
  if (!put && item) out.push_back({slot, item});
  return out;
}

bool ColourSlot(const ShopSlot& slot) {
  if (slot.parts.empty()) return false;
  for (const ShopPart& part : slot.parts) {
    if (!part.colour) return false;
  }
  return true;
}

void SortByColour(std::vector<ShopPart>* parts) {
  // Greys first by lightness, then 24 bands of 15 degrees of hue from red, each dark to light; then what is no colour.
  const auto key = [](const ShopPart& part, int* band, float* light) {
    if (!part.colour) {
      *band = 1000;
      *light = 0;
      return;
    }
    const Hsl c = ToHsl(part.r, part.g, part.b);
    *light = c.l;
    *band = Grey(c) ? -1 : static_cast<int>(std::fmod(c.h + 7.5f, 360.0f) / 15.0f);
  };
  std::stable_sort(parts->begin(), parts->end(), [&](const ShopPart& a, const ShopPart& b) {
    int band_a = 0, band_b = 0;
    float light_a = 0, light_b = 0;
    key(a, &band_a, &light_a);
    key(b, &band_b, &light_b);
    if (band_a != band_b) return band_a < band_b;
    return light_a < light_b;
  });
}

const ShopPart* NearestColour(const std::vector<ShopPart>& parts, uint8_t r, uint8_t g, uint8_t b) {
  const ShopPart* best = nullptr;
  double best_distance = 0;
  for (const ShopPart& part : parts) {
    if (!part.colour) continue;
    // The "redmean" distance: weights after how the eye tells colours apart.
    const double mean = (static_cast<double>(part.r) + r) * 0.5;
    const double dr = static_cast<double>(part.r) - r, dg = static_cast<double>(part.g) - g,
                 db = static_cast<double>(part.b) - b;
    const double distance = (2.0 + mean / 256.0) * dr * dr + 4.0 * dg * dg + (2.0 + (255.0 - mean) / 256.0) * db * db;
    if (!best || distance < best_distance) {
      best = &part;
      best_distance = distance;
    }
  }
  return best;
}

bool PartMatches(const ShopPart& part, uint32_t slot, size_t index, std::string_view query) {
  std::string haystack = Lower(PartLabel(part, slot, index));
  if (part.colour) haystack += " " + Lower(ColourWords(part.r, part.g, part.b));
  if (!part.name.empty()) haystack += " " + Lower(part.name);
  const std::string words = Lower(query);
  size_t at = 0;
  while (at < words.size()) {
    while (at < words.size() && words[at] == ' ') ++at;
    size_t end = words.find(' ', at);
    if (end == std::string::npos) end = words.size();
    if (end > at && haystack.find(words.substr(at, end - at)) == std::string::npos) return false;
    at = end;
  }
  return true;
}

}  // namespace gta6d
