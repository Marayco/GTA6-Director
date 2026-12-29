#include "plugin/blasts.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <kinhook/core/memory.hpp>

#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/pools.h"

namespace gta6d::blasts {
namespace {

using kinhook::memory::ReadSafe;

constexpr uint32_t kList = 0x7645500, kStore = 0x76462D0;
constexpr uint32_t kOrdinary = 16;
constexpr uint32_t kSizeOfOne = 0x1FA0, kMostRoom = 0x1000;
// Where the game puts one into the list: lea r14, [kList], and on by 16 for a jet. And where it looks for room: mov r10, [kStore].
constexpr uint32_t kPutsOne = 0x2519CD6, kLooksForRoom = 0x2519940;
constexpr uint8_t kPutsOneSo[] = {0x4C, 0x8D, 0x35, 0x23, 0xB8, 0x12, 0x05, 0xC1, 0xE2, 0x04, 0x4C, 0x01, 0xF0, 0x8D, 0x4A, 0x10};
constexpr uint8_t kLooksSo[] = {0x4C, 0x8B, 0x15, 0x89, 0xC9, 0x12, 0x05, 0x41, 0x8B, 0x42, 0x0C, 0x41, 0x3B, 0x42, 0x10};
// The place around which nothing is shown, and how far, 0 for none; and a bit for each free look for what its fire may burn on.
constexpr uint32_t kNoneShownAt = 0x92AC910, kFreeLooks = 0x6B15F80;

struct Store {
  uintptr_t first = 0;
  uint32_t size = 0, room = 0, used = 0;
};
bool Open(Store* store) {
  uintptr_t at = 0;
  if (!ReadSafe(game_image::Get().base + kStore, &at, sizeof at) || !at) return false;
  struct {
    uintptr_t first;
    uint32_t size, room, used;
  } is = {};
  if (!ReadSafe(at, &is, 0x14)) return false;
  store->first = is.first;
  store->size = is.size;
  store->room = is.room;
  store->used = is.used;
  return is.first && is.size == kSizeOfOne && is.room != 0 && is.room <= kMostRoom;
}

template <typename T>
bool Read(uintptr_t at, T* out) { return ReadSafe(at, out, sizeof *out); }

bool ReadOne(uintptr_t entry, RunningBlast* out) {
  uint8_t begun = 0, unseen = 0;
  uintptr_t what = 0;
  if (!Read(entry + 0x1131, &begun) || begun != 1) return false;
  float at[3] = {};
  if (!Read(entry, &out->kind) || !Read(entry + 0x10, &what) || !ReadSafe(entry + 0x60, at, sizeof at) || !Read(entry + 0x10EC, &out->size) ||
      !Read(entry + 0x1122, &unseen) || !Read(entry + 0x1A68, &out->birth)) {
    return false;
  }
  if (out->kind < 0 || out->kind > kLastBlastKind) return false;
  if (!std::isfinite(at[0]) || !std::isfinite(at[1]) || !std::isfinite(at[2])) return false;
  natives::Vec3 place{};
  place.x = at[0];
  place.y = at[1];
  place.z = at[2];
  game::FromGame(place, out->at);
  out->entry = entry;
  out->echo = unseen != 0;
  // What blew up may be gone by now: it counts only when it is as one of the game's is.
  uint8_t kind = 0;
  uint32_t number = 0;
  if (what && Read(what + 0x30, &kind) && Read(what + 0x9C, &number)) {
    constexpr uint32_t kKindFrom = 17, kKindBits = 0x1F;   // of a number (plugin/pools.h)
    const bool fits = (number >> kKindFrom & kKindBits) == kind;
    out->vehicle = fits && kind == static_cast<uint8_t>(pools::Kind::Vehicles);
    out->object = fits && kind == static_cast<uint8_t>(pools::Kind::Objects) ? number : 0;
  }
  return true;
}

}  // namespace

bool Known() {
  static const bool known = [] {
    uint8_t puts[sizeof kPutsOneSo] = {}, looks[sizeof kLooksSo] = {};
    const uintptr_t base = game_image::Get().base;
    const bool same = base && ReadSafe(base + kPutsOne, puts, sizeof puts) && std::memcmp(puts, kPutsOneSo, sizeof puts) == 0 &&
                      ReadSafe(base + kLooksForRoom, looks, sizeof looks) && std::memcmp(looks, kLooksSo, sizeof looks) == 0;
    if (!same) log::Line("blasts: the game's explosions are not where they are known to be: none is recorded, nor told from another as a film plays");
    return same;
  }();
  return known;
}

bool Running(std::vector<RunningBlast>* out) {
  out->clear();
  if (!Known()) return false;
  Store store;
  if (!Open(&store)) {
    static bool said = false;
    if (!said) log::Line("blasts: the game's store of explosions is not as it is known to be: %u bytes each, room for %u", store.size, store.room);
    said = true;
    return false;
  }
  const uintptr_t list = game_image::Get().base + kList;
  uintptr_t entries[kOrdinary] = {};
  if (!ReadSafe(list, entries, sizeof entries)) return false;
  for (uint32_t i = 0; i < kOrdinary; ++i) {
    const uintptr_t entry = entries[i];
    if (entry < store.first || (entry - store.first) % kSizeOfOne != 0 || (entry - store.first) / kSizeOfOne >= store.room) continue;
    RunningBlast one;
    if (!ReadOne(entry, &one)) continue;
    // Another may have taken its place meanwhile.
    uintptr_t still = 0;
    uint32_t birth = 0;
    if (!Read(list + i * sizeof entry, &still) || still != entry || !Read(entry + 0x1A68, &birth) || birth != one.birth) continue;
    out->push_back(one);
  }
  return true;
}

uint32_t NumberOf(const natives::Entity& thing, const BlastList& list, size_t fresh) {
  if (!thing.valid()) return 0;
  const std::vector<BlastList::One>& all = list.all();
  for (size_t i = all.size() - fresh; i < all.size(); ++i) {
    pools::More more;
    if (all[i].blast.object != 0 && pools::Ask(all[i].blast.object, &more) && more.known == thing) return all[i].blast.object;
  }
  return 0;
}

std::string Room() {
  if (!Known()) return "the game's explosions are not known";
  Store store;
  const bool open = Open(&store);
  float none_shown[4] = {};
  uint64_t free_looks = 0;
  const uintptr_t base = game_image::Get().base;
  const bool read = ReadSafe(base + kNoneShownAt, none_shown, sizeof none_shown) && Read(base + kFreeLooks, &free_looks);
  int looks = 0;
  for (; free_looks; free_looks &= free_looks - 1) ++looks;
  char line[200];
  std::snprintf(line, sizeof line, "%u of %u explosions%s, none shown within %.1f m of the game's (%.1f, %.1f, %.1f), %d of 64 looks free%s", store.used, store.room,
                open ? "" : " (not as known)", none_shown[3], none_shown[0], none_shown[1], none_shown[2], looks, read ? "" : " (not read)");
  return line;
}

}  // namespace gta6d::blasts
