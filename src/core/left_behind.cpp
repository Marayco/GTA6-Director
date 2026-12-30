#include "core/left_behind.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>

#include "core/protocol.h"

namespace gta6d {

std::string LeftBehindName(uint32_t pid) { return "left-behind-" + std::to_string(pid) + ".txt"; }

std::string LeftText(const std::vector<LeftEntity>& left) {
  std::string out;
  char line[96];
  for (const LeftEntity& one : left) {
    const char* what = one.siren ? "siren" : one.shield ? (one.tyres ? "tyres-and-shield" : "shield") : one.tyres ? "tyres" : one.object ? "object" : one.vehicle ? "vehicle" : "person";
    std::snprintf(line, sizeof(line), "%s 0x%llX 0x%llX 0x%llX\n", what,
                  static_cast<unsigned long long>(one.a), static_cast<unsigned long long>(one.b),
                  static_cast<unsigned long long>(one.model));
    out += line;
  }
  return out;
}

namespace {

// The next line of `text` in words, taken off it; none for one that cannot be read.
std::vector<std::string> NextLine(std::string_view* text) {
  const size_t end = text->find('\n');
  std::string_view line = text->substr(0, end);
  *text = end == std::string_view::npos ? std::string_view() : text->substr(end + 1);
  if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
  std::vector<std::string> words;
  std::string error;
  if (!protocol::Tokenize(line, &words, &error)) words.clear();
  return words;
}

}  // namespace

std::vector<LeftEntity> ReadLeftText(std::string_view text) {
  std::vector<LeftEntity> out;
  while (!text.empty()) {
    const std::vector<std::string> words = NextLine(&text);
    if (words.size() != 4) continue;
    LeftEntity one;
    if (words[0] == "vehicle") one.vehicle = true;
    else if (words[0] == "object") one.object = true;
    else if (words[0] == "siren") one.siren = true;
    else if (words[0] == "tyres") one.tyres = true;
    else if (words[0] == "shield") one.shield = true;
    else if (words[0] == "tyres-and-shield") one.tyres = one.shield = true;
    else if (words[0] != "person") continue;
    if (!protocol::ParseU64(words[1], &one.a) || !protocol::ParseU64(words[2], &one.b) || !protocol::ParseU64(words[3], &one.model)) continue;
    if ((one.a == 0 && one.b == 0) || one.model == 0) continue;
    out.push_back(one);
  }
  return out;
}

std::string LeftGameText(const LeftGame& left) {
  std::string out;
  char line[120];
  for (const LeftCamera& camera : left.cameras) {
    std::snprintf(line, sizeof(line), "camera %d %.3f %.3f %.3f\n", camera.handle, camera.at[0], camera.at[1], camera.at[2]);
    out += line;
  }
  if (left.speed) out += "speed\n";
  if (left.clock) out += "clock\n";
  if (left.hour >= 0) out += "hour " + std::to_string(left.hour) + "\n";
  if (left.studio) {
    out += "studio";
    for (const int light : left.studio_lights) out += " " + std::to_string(light);
    out += "\n";
  }
  if (left.weather) out += "weather " + std::to_string(left.weather_before) + "\n";
  if (left.weather && left.weather_kept) out += "weather-kept " + std::to_string(left.weather_kept) + " " + std::to_string(left.weather_pages) + "\n";
  if (left.sky) {
    std::snprintf(line, sizeof(line), "sky %u %u %.6g\n", left.sky_from, left.sky_to, left.sky_blend);
    out += line;
  }
  if (left.wet) out += "wet\n";
  for (const LeftHidden& one : left.city) {
    std::snprintf(line, sizeof(line), "city 0x%llX 0x%llX 0x%llX %u\n", static_cast<unsigned long long>(one.a), static_cast<unsigned long long>(one.b),
                  static_cast<unsigned long long>(one.model), one.how);
    out += line;
  }
  if (left.hidden) out += "hidden\n";
  if (left.unhurt_a != 0 || left.unhurt_b != 0) {
    std::snprintf(line, sizeof(line), "unhurt 0x%llX 0x%llX\n", static_cast<unsigned long long>(left.unhurt_a), static_cast<unsigned long long>(left.unhurt_b));
    out += line;
  }
  if (left.wanted_cap >= 0) out += "police " + std::to_string(left.wanted_cap) + "\n";
  if (left.stars > 0) {
    std::snprintf(line, sizeof(line), "stars %d %.3f %.3f %.3f\n", left.stars, left.stars_at[0], left.stars_at[1], left.stars_at[2]);
    out += line;
  }
  if (left.ignored) out += "ignored\n";
  for (const LeftScreen& one : left.screens) {
    std::snprintf(line, sizeof(line), "screen 0x%llX %d %.6g\n", static_cast<unsigned long long>(one.model), one.shader, one.original);
    out += line;
  }
  for (const LeftThing& one : left.things) {
    char thing[256];
    std::snprintf(thing, sizeof(thing), "thing 0x%X 0x%llX 0x%llX %.4f %.4f %.4f %.6f %.6f %.6f %.6f %u\n", one.number, static_cast<unsigned long long>(one.id),
                  static_cast<unsigned long long>(one.model), one.at[0], one.at[1], one.at[2], one.turn[0], one.turn[1], one.turn[2], one.turn[3], one.how);
    out += thing;
  }
  for (const LeftDoor& one : left.doors) {
    std::snprintf(line, sizeof(line), "door 0x%llX %.6g %u %u\n", static_cast<unsigned long long>(one.id), one.open, one.how, one.script);
    out += line;
  }
  for (const LeftInside& one : left.insides) out += "inside " + std::to_string(one.script) + " " + std::to_string(one.number) + "\n";
  for (const LeftHome& one : left.homes) {
    char home[160];
    std::snprintf(home, sizeof(home), "home 0x%llX 0x%llX 0x%llX %d %u %d", static_cast<unsigned long long>(one.a), static_cast<unsigned long long>(one.b),
                  static_cast<unsigned long long>(one.model), one.script, one.how, one.seat + 1);
    out += home;
    for (const auto* three : {&one.at, &one.turn, &one.velocity, &one.since}) {
      for (const float value : *three) {
        std::snprintf(line, sizeof(line), " %.8g", value);
        out += line;
      }
    }
    std::snprintf(line, sizeof(line), " %.8g\n", one.over);
    out += line;
  }
  for (const LeftLamps& one : left.lamps) {
    std::snprintf(line, sizeof(line), "lamps 0x%X 0x%X %d %d\n", one.place, one.kind, one.was, one.told);
    out += line;
  }
  for (const LeftFurniture& one : left.furniture) {
    std::snprintf(line, sizeof(line), "furniture %d 0x%X %d %u\n", one.inside, one.set, one.was, one.how);
    out += line;
  }
  for (const LeftMapGroup& one : left.map_groups) {
    std::snprintf(line, sizeof(line), "mapgroup 0x%llX %d %d\n", static_cast<unsigned long long>(one.key), one.was, one.told);
    out += line;
  }
  return out;
}

LeftGame ReadLeftGame(std::string_view text) {
  LeftGame out;
  while (!text.empty()) {
    const std::vector<std::string> words = NextLine(&text);
    uint64_t number = 0;
    if (!words.empty() && words[0] == "studio") {
      out.studio = true;
      for (size_t i = 1; i < words.size(); ++i) {
        if (!protocol::ParseU64(words[i], &number) || number > 0xFFFF) continue;
        const int light = static_cast<int>(number);
        if (std::find(out.studio_lights.begin(), out.studio_lights.end(), light) == out.studio_lights.end()) out.studio_lights.push_back(light);
      }
      continue;
    }
    if (!words.empty() && words[0] == "city") {
      LeftHidden one;
      if (words.size() != 5 || !protocol::ParseU64(words[1], &one.a) || !protocol::ParseU64(words[2], &one.b) ||
          !protocol::ParseU64(words[3], &one.model) || !protocol::ParseU64(words[4], &number) || number > 511) continue;
      one.how = static_cast<uint32_t>(number);
      if ((one.a != 0 || one.b != 0) && one.model != 0) out.city.push_back(one);
      continue;
    }
    if (!words.empty() && words[0] == "inside") {
      LeftInside one;
      uint64_t script = 0;
      if (words.size() != 3 || !protocol::ParseU64(words[1], &script) || script > INT64_MAX || !protocol::ParseU64(words[2], &number) ||
          number == 0 || number > INT32_MAX) continue;
      one.script = static_cast<int64_t>(script);
      one.number = static_cast<int>(number);
      const auto same = [&](const LeftInside& other) { return other.script == one.script && other.number == one.number; };
      if (std::none_of(out.insides.begin(), out.insides.end(), same)) out.insides.push_back(one);
      continue;
    }
    if (!words.empty() && words[0] == "home") {
      LeftHome one;
      uint64_t script = 0, seat = 0;
      if (words.size() != 20 || !protocol::ParseU64(words[1], &one.a) || !protocol::ParseU64(words[2], &one.b) ||
          !protocol::ParseU64(words[3], &one.model) || !protocol::ParseU64(words[4], &script) || script > INT32_MAX ||
          !protocol::ParseU64(words[5], &number) || number > 7 || !protocol::ParseU64(words[6], &seat) || seat > 32) continue;
      one.script = static_cast<int32_t>(script);
      one.how = static_cast<uint32_t>(number);
      one.seat = static_cast<int>(seat) - 1;
      bool read = true;
      float* const values[] = {one.at, one.turn, one.velocity, one.since};
      for (size_t i = 0; i < 13; ++i) {
        char* end = nullptr;
        const float value = std::strtof(words[7 + i].c_str(), &end);
        read = read && end != words[7 + i].c_str() && *end == '\0' && std::fabs(value) < 1e6f;
        (i < 12 ? values[i / 3][i % 3] : one.over) = value;
      }
      const auto same = [&](const LeftHome& other) { return other.a == one.a && other.b == one.b; };
      if (read && (one.a != 0 || one.b != 0) && one.model != 0 && std::none_of(out.homes.begin(), out.homes.end(), same)) out.homes.push_back(one);
      continue;
    }
    if (!words.empty() && words[0] == "mapgroup") {
      uint64_t was = 0, told = 0;
      if (words.size() != 4 || !protocol::ParseU64(words[1], &number) || number == 0 || !protocol::ParseU64(words[2], &was) ||
          !protocol::ParseU64(words[3], &told) || was > 1 || told > 1) continue;
      const LeftMapGroup one{number, was != 0, told != 0};
      const auto same = [&](const LeftMapGroup& other) { return other.key == one.key; };
      if (std::none_of(out.map_groups.begin(), out.map_groups.end(), same)) out.map_groups.push_back(one);
      continue;
    }
    if (!words.empty() && (words[0] == "lamps" || words[0] == "furniture")) {
      const bool lamps = words[0] == "lamps";
      uint64_t second = 0, was = 0, last = 0;
      if (words.size() != 5 || !protocol::ParseU64(words[1], &number) || !protocol::ParseU64(words[2], &second) || !protocol::ParseU64(words[3], &was) ||
          !protocol::ParseU64(words[4], &last) || number == 0 || number > (lamps ? 0xFFFFFFFF : INT32_MAX) || second == 0 || second > 0xFFFFFFFF ||
          was > 1 || last > (lamps ? 1u : 0xFFu)) continue;
      const uint32_t which = static_cast<uint32_t>(second);
      if (lamps) {
        const LeftLamps one{static_cast<uint32_t>(number), which, was != 0, last != 0};
        const auto same = [&](const LeftLamps& other) { return other.place == one.place && other.kind == one.kind; };
        if (std::none_of(out.lamps.begin(), out.lamps.end(), same)) out.lamps.push_back(one);
      } else {
        const LeftFurniture one{static_cast<int>(number), which, was != 0, static_cast<uint8_t>(last)};
        const auto same = [&](const LeftFurniture& other) { return other.inside == one.inside && other.set == one.set; };
        if (std::none_of(out.furniture.begin(), out.furniture.end(), same)) out.furniture.push_back(one);
      }
      continue;
    }
    if (!words.empty() && words[0] == "screen") {
      LeftScreen one;
      if (words.size() != 4 || !protocol::ParseU64(words[1], &one.model) || one.model == 0 || !protocol::ParseU64(words[2], &number) ||
          number > 0xFFFF) continue;
      one.shader = static_cast<int>(number);
      char* end = nullptr;
      one.original = std::strtof(words[3].c_str(), &end);
      if (end == words[3].c_str() || *end != '\0' || !std::isfinite(one.original)) continue;
      const auto same = [&](const LeftScreen& other) { return other.model == one.model && other.shader == one.shader; };
      if (std::none_of(out.screens.begin(), out.screens.end(), same)) out.screens.push_back(one);
      continue;
    }
    if (!words.empty() && words[0] == "thing") {
      LeftThing one;
      if (words.size() != 12 || !protocol::ParseU64(words[1], &number) || number == 0 || number > 0xFFFFFFFF || !protocol::ParseU64(words[2], &one.id) ||
          one.id == 0 || !protocol::ParseU64(words[3], &one.model) || one.model == 0) continue;
      one.number = static_cast<uint32_t>(number);
      if (!protocol::ParseU64(words[11], &number) || number > 15) continue;
      one.how = static_cast<uint32_t>(number);
      bool read = true;
      float size = 0;
      for (size_t i = 0; i < 7; ++i) {
        char* end = nullptr;
        const float value = std::strtof(words[4 + i].c_str(), &end);
        read = read && end != words[4 + i].c_str() && *end == '\0' && std::fabs(value) < 1e6f;
        (i < 3 ? one.at[i] : one.turn[i - 3]) = value;
        if (i >= 3) size += value * value;
      }
      if (!read || !(std::fabs(size - 1) < 0.01f)) continue;   // a turn is of length 1
      const auto same = [&](const LeftThing& other) { return other.number == one.number && other.id == one.id; };
      if (std::none_of(out.things.begin(), out.things.end(), same)) out.things.push_back(one);
      continue;
    }
    if (!words.empty() && words[0] == "door") {
      LeftDoor one;
      uint64_t script = 0;
      if (words.size() != 5 || !protocol::ParseU64(words[1], &one.id) || one.id == 0 || !protocol::ParseU64(words[3], &number) || number > 31 ||
          !protocol::ParseU64(words[4], &script) || script > 0xFFFFFFFF) continue;
      one.how = static_cast<uint32_t>(number);
      one.script = static_cast<uint32_t>(script);
      char* end = nullptr;
      one.open = std::strtof(words[2].c_str(), &end);
      if (end == words[2].c_str() || *end != '\0' || !(std::fabs(one.open) <= 1)) continue;
      if (std::none_of(out.doors.begin(), out.doors.end(), [&](const LeftDoor& other) { return other.id == one.id; })) out.doors.push_back(one);
      continue;
    }
    if (!words.empty() && words[0] == "unhurt") {
      uint64_t a = 0, b = 0;
      if (words.size() != 3 || !protocol::ParseU64(words[1], &a) || !protocol::ParseU64(words[2], &b)) continue;
      if (out.unhurt_a == 0 && out.unhurt_b == 0) {
        out.unhurt_a = a;
        out.unhurt_b = b;
      }
      continue;
    }
    if (!words.empty() && (words[0] == "sky" || words[0] == "weather-kept")) {
      const bool sky = words[0] == "sky";
      uint64_t second = 0;
      if (words.size() != (sky ? 4u : 3u) || !protocol::ParseU64(words[1], &number) || !protocol::ParseU64(words[2], &second) || number == 0 ||
          second == 0 || number > 0xFFFFFFFF || second > 0xFFFFFFFF) continue;
      if (!sky && out.weather_kept == 0) {
        out.weather_kept = static_cast<uint32_t>(number);
        out.weather_pages = static_cast<uint32_t>(second);
      }
      if (!sky || out.sky) continue;
      char* end = nullptr;
      const float blend = std::strtof(words[3].c_str(), &end);
      if (end == words[3].c_str() || *end != '\0' || !(blend >= 0 && blend <= 1)) continue;
      out.sky = true;
      out.sky_from = static_cast<uint32_t>(number);
      out.sky_to = static_cast<uint32_t>(second);
      out.sky_blend = blend;
      continue;
    }
    if (words.size() == 1) {
      if (words[0] == "speed") out.speed = true;
      if (words[0] == "clock") out.clock = true;
      if (words[0] == "wet") out.wet = true;
      if (words[0] == "hidden") out.hidden = true;
      if (words[0] == "ignored") out.ignored = true;
      continue;
    }
    if (words.size() < 2 || !protocol::ParseU64(words[1], &number)) continue;
    if (words[0] == "weather" && words.size() == 2 && number <= 0xFFFFFFFF && !out.weather) {
      out.weather = true;
      out.weather_before = static_cast<uint32_t>(number);
    }
    if (words[0] == "hour" && words.size() == 2 && number < 24 * 3600 && out.hour < 0) out.hour = static_cast<int>(number);
    if (words[0] == "police" && words.size() == 2 && number <= 6 && out.wanted_cap < 0) out.wanted_cap = static_cast<int>(number);
    if (words.size() != 5 || number > 0x7FFFFFFF) continue;
    LeftCamera camera;
    camera.handle = static_cast<int>(number);
    bool read = true;
    for (int i = 0; i < 3; ++i) {
      char* end = nullptr;
      camera.at[i] = std::strtof(words[2 + i].c_str(), &end);
      read = read && end != words[2 + i].c_str() && *end == '\0' && std::isfinite(camera.at[i]);
    }
    if (!read) continue;
    if (words[0] == "camera") out.cameras.push_back(camera);
    if (words[0] == "stars" && number >= 1 && number <= 6 && out.stars == 0) {
      out.stars = static_cast<int>(number);
      std::copy(std::begin(camera.at), std::end(camera.at), std::begin(out.stars_at));
    }
  }
  return out;
}

}  // namespace gta6d
