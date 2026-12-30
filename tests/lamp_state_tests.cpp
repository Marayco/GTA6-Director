// How many of the game's lamps are switched off: its two tables as they are counted, and the line of the log.

#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "core/lamp_state.h"

using namespace gta6d;

namespace {

void Put(std::vector<uint8_t>* bytes, size_t at, uint32_t value) { std::memcpy(bytes->data() + at, &value, sizeof value); }

// Places with their names and whether they are on; what the game leaves unwritten is not nought.
struct Place {
  uint32_t name = 0;
  uint8_t on = 1;
};
std::vector<uint8_t> PlacesOf(const std::vector<Place>& places) {
  std::vector<uint8_t> bytes(places.size() * kLampPlaceBytes, 0xCD);
  for (size_t i = 0; i < places.size(); ++i) {
    Put(&bytes, i * kLampPlaceBytes + 0x1C, 4);
    Put(&bytes, i * kLampPlaceBytes + 0x28, places[i].name);
    bytes[i * kLampPlaceBytes + 0x2C] = places[i].on;
  }
  return bytes;
}
struct Lamp {
  uint32_t place = 0xFFFFFFFF;
  uint32_t marks = 1;
};
std::vector<uint8_t> LampsOf(const std::vector<Lamp>& lamps) {
  std::vector<uint8_t> bytes(lamps.size() * kLampBytes, 0xCD);
  for (size_t i = 0; i < lamps.size(); ++i) {
    Put(&bytes, i * kLampBytes + 0x08, lamps[i].place);
    Put(&bytes, i * kLampBytes + 0x14, lamps[i].marks);
  }
  return bytes;
}

// Counted in parts it is as counted at once: the number of a lamp goes on over the parts.
void Counted() {
  const std::vector<uint8_t> places = PlacesOf({{0xA1, 1}, {0xB2, 0}, {0xC3, 1}});
  // The first is none; of the others 2 and 5 are off, 4 is on by force, and what is over the first byte of the marks says nothing.
  const std::vector<uint8_t> lamps = LampsOf({{0, 0}, {0, 1}, {1, 0xABCDEF00}, {2, 0x1234AB01}, {1, 3}, {0xFFFFFFFF, 2}, {0, 1}});
  for (const size_t part : {size_t{1}, size_t{3}, size_t{7}}) {
    LampsSeen seen;
    seen.around = std::vector<uint32_t>{2, 3, 4};
    for (size_t i = 0; i < 3; ++i) CHECK(AddLampPlaces(places.data() + i * kLampPlaceBytes, 1, &seen));
    for (size_t i = 0; i < 7; i += part) CHECK(AddLamps(lamps.data() + i * kLampBytes, std::min<size_t>(part, 7 - i), &seen));
    CHECK(seen.places == 3 && seen.places_off == 1 && seen.names_off == std::vector<uint32_t>{0xB2});
    CHECK(seen.lamps == 7 && seen.off == 2 && seen.around_off == 1 && seen.around_held == 1);
    CHECK(LampsText(&seen, 45, 21.09) ==
          "lamps: 2 of 7 are switched off, and 1 of 3 places with lamps (0x000000b2); within 60 m of the camera 1 of 3, 1 held at one look; timecycle modifier 45; 21:05");
  }
}

// A table that cannot be is not counted.
void Impossible() {
  CHECK(CanBeLamps(3597, 117570) && !CanBeLamps(0, 117570) && !CanBeLamps(3597, 0) && !CanBeLamps(0x7FF61234, 117570) && !CanBeLamps(3597, 0xFFFFFFFF));
  LampsSeen seen;
  CHECK(!AddLampPlaces(PlacesOf({{1, 1}, {2, 0xCD}}).data(), 2, &seen));
  std::vector<uint8_t> many = PlacesOf({{1, 1}});
  Put(&many, 0x1C, 0x40000000);
  CHECK(!AddLampPlaces(many.data(), 1, &seen));
  seen = {};
  CHECK(AddLampPlaces(PlacesOf({{1, 1}, {2, 1}}).data(), 2, &seen));
  std::vector<Lamp> lamps(100, Lamp{1, 1});
  for (size_t i = 0; i < 10; ++i) lamps[i * 7 + 1].place = 2;   // let go of
  CHECK(AddLamps(LampsOf(lamps).data(), lamps.size(), &seen));
  for (size_t i = 0; i < 50; ++i) lamps[i].place = 0x3F800000;
  CHECK(!AddLamps(LampsOf(lamps).data(), lamps.size(), &seen));
}

void Said() {
  CHECK(LampsText(nullptr, std::nullopt, -1) == "lamps: not read; timecycle modifier not read; the hour not read");
  LampsSeen seen;
  CHECK(AddLampPlaces(PlacesOf(std::vector<Place>(20, Place{0xD4, 0})).data(), 20, &seen));
  const std::string text = LampsText(&seen, -1, 3.5);
  CHECK(seen.places_off == 20 && seen.names_off.size() == LampsSeen::kMostNames);
  CHECK(text.find("20 of 20 places with lamps (0x000000d4 ") != std::string::npos && text.find("0x000000d4 ...); no timecycle modifier; 03:30") != std::string::npos);
  CHECK(text.find("within") == std::string::npos);   // nobody looked round the camera
}

void LampEntryAndSubkind() {
  std::vector<uint8_t> entry(kLampBytes, 0xCD);
  Put(&entry, 0x00, 12);
  Put(&entry, 0x04, 3);
  Put(&entry, 0x08, 42);
  Put(&entry, 0x0C, 2);
  Put(&entry, 0x10, 0xCAE8EE65u);
  entry[0x14] = kLampFlagOn | kLampFlagArr16Preset;
  const LampEntry a = ReadLampEntry(entry.data());
  CHECK(a.kind == 12 && a.subkind == 3 && a.place == 42 && a.preset_index == 2 && a.tag == 0xCAE8EE65u);
  CHECK(a.on() && a.preset_mode() == kLampFlagArr16Preset && a.has_preset());

  entry[0x14] = kLampFlagOn;
  const LampEntry tod = ReadLampEntry(entry.data());
  CHECK(tod.on() && tod.preset_mode() == 0 && !tod.has_preset());

  entry[0x14] = kLampFlagArr32Preset | kLampFlagForcedIntensity;
  const LampEntry arr32 = ReadLampEntry(entry.data());
  CHECK(!arr32.on() && arr32.preset_mode() == kLampFlagArr32Preset && arr32.has_preset());

  const LampEntry null_entry = ReadLampEntry(nullptr);
  CHECK(null_entry.place == 0xFFFFFFFF && !null_entry.on() && !null_entry.has_preset());

  std::vector<uint8_t> sub(kLampSubkindBytes, 0xCD);
  const uint64_t arr16_ptr = 0x00000123456789ABull, arr32_ptr = 0x0000023456789ABCull;
  Put(&sub, 0x04, 4);
  std::memcpy(sub.data() + 0x08, &arr16_ptr, sizeof arr16_ptr);
  Put(&sub, 0x14, 7);
  std::memcpy(sub.data() + 0x18, &arr32_ptr, sizeof arr32_ptr);
  Put(&sub, 0x30, 0xDEADBEEFu);
  Put(&sub, 0x34, 2);
  sub[0x38] = 1;
  LampSubkindInfo info;
  CHECK(ReadLampSubkind(sub.data(), &info));
  CHECK(info.arr16_count == 4 && info.arr16_at == arr16_ptr && info.arr32_count == 7 && info.arr32_at == arr32_ptr);
  CHECK(info.hash == 0xDEADBEEFu && info.active_slot == 2 && info.override_active);

  CHECK(!ReadLampSubkind(nullptr, &info) && !ReadLampSubkind(sub.data(), nullptr));
  Put(&sub, 0x04, kMostLampPresets + 1);
  CHECK(!ReadLampSubkind(sub.data(), &info));
  Put(&sub, 0x04, 4);
  Put(&sub, 0x14, kMostLampPresets + 1);
  CHECK(!ReadLampSubkind(sub.data(), &info));
}

}  // namespace

int main() {
  Counted();
  Impossible();
  Said();
  LampEntryAndSubkind();
  return test::Finish("lamp_state_tests");
}
