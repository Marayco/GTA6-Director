#include "core/lamp_state.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "core/day_time.h"

namespace gta6d {
namespace {

constexpr uint32_t kMostPlaces = 100000, kMostLamps = 2000000, kNoPlace = 0xFFFFFFFF;

uint32_t Number(const uint8_t* from) {
  uint32_t value;
  std::memcpy(&value, from, sizeof value);
  return value;
}

uint64_t Number64(const uint8_t* from) {
  uint64_t value;
  std::memcpy(&value, from, sizeof value);
  return value;
}

}  // namespace

LampEntry ReadLampEntry(const uint8_t* bytes) {
  LampEntry out;
  if (!bytes) return out;
  out.kind = Number(bytes + 0x00);
  out.subkind = Number(bytes + 0x04);
  out.place = Number(bytes + 0x08);
  out.preset_index = Number(bytes + 0x0C);
  out.tag = Number(bytes + 0x10);
  out.flags = bytes[0x14];
  return out;
}

bool ReadLampSubkind(const uint8_t* bytes, LampSubkindInfo* out) {
  if (!bytes || !out) return false;
  const uint32_t arr16_count = Number(bytes + 0x04);
  const uint32_t arr32_count = Number(bytes + 0x14);
  if (arr16_count > kMostLampPresets || arr32_count > kMostLampPresets) return false;
  out->arr16_count = arr16_count;
  out->arr16_at = Number64(bytes + 0x08);
  out->arr32_count = arr32_count;
  out->arr32_at = Number64(bytes + 0x18);
  out->hash = Number(bytes + 0x30);
  out->active_slot = Number(bytes + 0x34);
  out->override_active = bytes[0x38] != 0;
  return true;
}

bool CanBeLamps(uint32_t places, uint32_t lamps) { return places != 0 && places <= kMostPlaces && lamps != 0 && lamps <= kMostLamps; }

bool AddLampPlaces(const uint8_t* bytes, size_t count, LampsSeen* seen) {
  for (const uint8_t* one = bytes; one != bytes + count * kLampPlaceBytes; one += kLampPlaceBytes) {
    if (one[0x2C] > 1 || Number(one + 0x1C) > kMostLamps) return false;
    ++seen->places;
    if (one[0x2C]) continue;
    ++seen->places_off;
    if (seen->names_off.size() < LampsSeen::kMostNames) seen->names_off.push_back(Number(one + 0x28));
  }
  return true;
}

bool AddLamps(const uint8_t* bytes, size_t count, LampsSeen* seen) {
  size_t odd = 0;   // a few may be left over from what the game let go of
  for (const uint8_t* one = bytes; one != bytes + count * kLampBytes; one += kLampBytes) {
    const uint32_t number = static_cast<uint32_t>(seen->lamps++), place = Number(one + 0x08);
    if (number == 0) continue;
    if (place != kNoPlace && place >= seen->places) ++odd;
    const bool off = (one[0x14] & 1) == 0, held = (one[0x14] & 2) != 0;
    if (off) ++seen->off;
    if ((!off && !held) || !seen->around || !std::binary_search(seen->around->begin(), seen->around->end(), number)) continue;
    seen->around_off += off;
    seen->around_held += held;
  }
  return odd * 10 <= count;
}

std::string LampsText(const LampsSeen* seen, std::optional<int> modifier, double hour) {
  std::string text = "lamps: not read";
  char part[160];
  if (seen) {
    std::snprintf(part, sizeof part, "lamps: %zu of %zu are switched off, and %zu of %zu places with lamps", seen->off, seen->lamps, seen->places_off, seen->places);
    text = part;
    for (size_t i = 0; i < seen->names_off.size(); ++i) {
      std::snprintf(part, sizeof part, "%s0x%08x", i == 0 ? " (" : " ", seen->names_off[i]);
      text += part;
    }
    if (!seen->names_off.empty()) text += seen->names_off.size() < seen->places_off ? " ...)" : ")";
    if (seen->around) {
      std::snprintf(part, sizeof part, "; within %.0f m of the camera %zu of %zu", kLampsWithin, seen->around_off, seen->around->size());
      text += part;
      if (seen->around_held > 0) text += ", " + std::to_string(seen->around_held) + " held at one look";
    }
  }
  text += !modifier ? "; timecycle modifier not read" : *modifier < 0 ? "; no timecycle modifier" : "; timecycle modifier " + std::to_string(*modifier);
  return text + (hour >= 0 ? "; " + HourText(hour) : "; the hour not read");
}

}  // namespace gta6d
