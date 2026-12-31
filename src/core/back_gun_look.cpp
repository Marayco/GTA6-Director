#include "core/back_gun_look.h"

#include <cmath>
#include <cstring>

#include "core/object_number.h"

namespace gta6d {
namespace {

constexpr uint64_t kPartsOfEach = 0xABBEECC, kPartPlaces = 0xABBEED8, kParts = 0xABBEEE8, kObjects = 0xABBE2E8;
constexpr uint64_t kFastened = 0xABBF3B0 + 4 * 0x238, kFastenedNear = 0x99AA8D0, kHiding = 0x62E7A30;
constexpr uint32_t kWeapons = 0x19, kGoesAlong = 0x0E;
constexpr uint32_t kPlaceBits = 0x1FFFF, kKindBits = 0x3E0000, kAPerson = 3u << 17;
constexpr uint32_t kMostParts = 4096, kMostSize = 0x100000;

template <typename T>
bool Get(const ReadGame& read, uint64_t at, T* out) {
  return at != 0 && read(at, out, sizeof *out);
}

// One of a kind: where the first is and the size of one are at `kind`.
bool OneOf(const ReadGame& read, uint64_t kind, uint16_t place, uint64_t* at) {
  uint64_t is[2] = {};
  if (!Get(read, kind, &is) || is[0] == 0 || is[1] == 0 || is[1] > kMostSize) return false;
  *at = is[0] + place * is[1];
  return true;
}

// `at` 0: they have no such part.
bool PartOf(uint64_t base, uint64_t person, uint32_t part, const ReadGame& read, uint64_t* at) {
  *at = 0;
  uint32_t number = 0, each = 0;
  uint64_t places = 0, kinds = 0;
  uint16_t place = 0;
  if (base == 0 || person == 0 || !Get(read, person + 0x9C, &number) || (number & kKindBits) != kAPerson) return false;
  if (!Get(read, base + kPartsOfEach, &each) || each <= part || each > kMostParts) return false;
  if (!Get(read, base + kPartPlaces, &places) || places == 0 || !Get(read, base + kParts, &kinds) || kinds == 0) return false;
  if (!Get(read, places + 2ull * (static_cast<uint64_t>(number & kPlaceBits) * each + part), &place)) return false;
  return place == 0xFFFF || OneOf(read, kinds + part * 16ull, place, at);
}

// The object a holder has by this handle; 0 when it is gone. It has its own number and not the handle (core/object_number.h):
// compared as they are, no gun on a back was ever found.
bool ObjectOf(uint64_t base, uint32_t handle, const ReadGame& read, uint64_t* at) {
  *at = 0;
  const uint32_t place = handle & kPlaceBits;
  uint64_t store = 0, first = 0, states = 0;
  uint32_t size = 0, room = 0, mask = 0, state = 0, is = 0;
  if (place == kPlaceBits) return true;
  if (!Get(read, base + kObjects, &store) || !Get(read, store, &first) || !Get(read, store + 0x08, &size) || !Get(read, store + 0x0C, &room) ||
      !Get(read, store + 0x28, &states) || !Get(read, store + 0x30, &mask)) {
    return false;
  }
  if (first == 0 || states == 0 || size == 0 || size > kMostSize || mask == 0 || place >= room) return false;
  if (!Get(read, states + 4ull * place, &state)) return false;
  if ((state & mask) != mask) return true;
  const uint64_t object = first + static_cast<uint64_t>(place) * size;
  if (!Get(read, object + 0x9C, &is)) return false;
  if (is == ObjectNumberOfHandle(handle)) *at = object;
  return true;
}

// How the object with a handle is fastened; `at` 0 when it is not.
bool FasteningOf(uint64_t base, uint32_t handle, const ReadGame& read, uint64_t* at) {
  *at = 0;
  const uint64_t table = base + kFastened;
  uint32_t each = 0;
  uint8_t near_it = 0, lane = 0;
  uint64_t places = 0, kinds = 0;
  uint16_t place = 0;
  if (!Get(read, table + 0x14, &each) || each > kMostParts) return false;
  if (each == 0) return true;
  if (!Get(read, base + kFastenedNear, &near_it) || !Get(read, table + (near_it != 0 ? 1 : 0x1FFFF) + 0x38, &lane)) return false;
  if (lane == 0xFF) return true;
  if (lane >= each || !Get(read, table + 0x20, &places) || places == 0 || !Get(read, table + 0x30, &kinds) || kinds == 0) return false;
  if (!Get(read, places + 2ull * (static_cast<uint64_t>(handle & kPlaceBits) * each + lane), &place)) return false;
  return place == 0xFFFF || OneOf(read, kinds + lane * 16ull, place, at);
}

bool ShownByItsCode(uint64_t base, uint64_t object, const ReadGame& read, bool* shown) {
  constexpr int kMostInARow = 64;
  *shown = true;
  uint64_t next = 0;
  if (!Get(read, object + 0x10, &next)) return false;
  for (int i = 0; next != 0; ++i) {
    uint64_t link[2] = {}, kind = 0;
    if (i >= kMostInARow || !Get(read, next, &link) || !Get(read, link[0], &kind)) return false;
    if (kind == base + kHiding) {
      uint32_t bits = 0;
      if (!Get(read, link[0] + 0x08, &bits)) return false;
      *shown = (bits >> 4 & 1u) != 0;
      return true;
    }
    next = link[1];
  }
  return true;
}

}  // namespace

bool GunsThatHang(uint64_t base, uint64_t person, const ReadGame& read, std::vector<GunHangs>* out) {
  constexpr uint64_t kPlaceNine = 0x88 + 4 * 0x28, kEach = 0x28;
  out->clear();
  uint64_t weapons = 0;
  if (!PartOf(base, person, kWeapons, read, &weapons)) return false;
  for (int i = 0; weapons != 0 && i < 2; ++i) {
    uint64_t weapon = 0, object = 0, how = 0;
    uint32_t handle = 0;
    if (!Get(read, weapons + kPlaceNine + i * kEach, &weapon)) return false;
    if (weapon == 0) continue;
    if (!Get(read, weapon + 0x18, &handle) || !ObjectOf(base, handle, read, &object)) return false;
    if (object == 0) continue;
    if (!FasteningOf(base, handle, read, &how)) return false;
    if (how == 0) continue;
    uint8_t is[0xC4] = {};
    if (!read(how, is, sizeof is)) return false;
    uint64_t on = 0;
    std::memcpy(&on, is + 0x10, sizeof on);
    if (on != person) continue;   // on its way
    GunHangs gun;
    gun.place = 9 + i;
    std::memcpy(gun.offset, is + 0x50, sizeof gun.offset);
    std::memcpy(gun.turn, is + 0x60, sizeof gun.turn);
    std::memcpy(&gun.bone, is + 0xC0, sizeof gun.bone);
    float length = 0;
    for (const float one : gun.turn) length += one * one;
    if (!(std::fabs(length - 1.0f) < 0.05f)) return false;   // no turn has these
    if (!ShownByItsCode(base, object, read, &gun.shown)) return false;
    out->push_back(gun);
  }
  return true;
}

bool GoesWithThePerson(uint64_t base, uint64_t person, const ReadGame& read) {
  uint64_t at = 0;
  return PartOf(base, person, kGoesAlong, read, &at) && at != 0;
}

}  // namespace gta6d
