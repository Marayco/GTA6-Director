#include "plugin/mod_shop.h"

#include <windows.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <kinhook/core/memory.hpp>

#include "plugin/game_image.h"
#include "plugin/log.h"

namespace gta6d::mod_shop {
namespace {

// The routines, as offsets into the image of build 1.0.2.1 (Kerosene's src/vehmods.cpp), with their first bytes as
// read in the game on 2026-12-17:
//   Vehicle    (const guid16*): the CVehicle of an entity reference; its ECS handle at +0x9C
//   SlotList   (u32 ecs, List* out): the slots the vehicle has
//   SlotParts  (u32 ecs, u32 slot, List* out): the parts the game offers in a slot
//   ListFree   (void* data): frees a list's data
constexpr uint32_t kVehicleRva = 0x00D35050, kSlotListRva = 0x03816DB0, kSlotPartsRva = 0x03817190,
                   kListFreeRva = 0x04D9C130;
constexpr uint32_t kEcsOff = 0x9C;
const uint8_t kVehicleSig[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x76, 0x22, 0x70, 0xFF, 0x48, 0x85, 0xC0};
const uint8_t kSlotListSig[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57,
                                0x55, 0x53, 0x48, 0x83, 0xEC, 0x38, 0x48, 0x89, 0xD6};
const uint8_t kSlotPartsSig[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57,
                                 0x55, 0x53, 0x48, 0x83, 0xEC, 0x48, 0x4C, 0x89, 0xC6, 0x89, 0xD7};
const uint8_t kListFreeSig[] = {0xE9, 0x1B, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC};
// The record of a vehicle's kit and parts, of the build read; null for one without:
//   Mods       (u32 ecs)
//   UnlockSlot (u64 mods, u32 slot_hash)
constexpr uint32_t kModsRva = 0x04E68150, kModsKitOff = 0x2E0, kModsPresetOff = 0x2E4;
const uint8_t kModsSig[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00};
constexpr uint32_t kUnlockSlotRva = 0x00468C20;
const uint8_t kUnlockSlotSig[16] = {0x56, 0x57, 0x48, 0x8B, 0x05, 0x8F, 0xA9, 0xF8,
                                    0x08, 0x48, 0x85, 0xC0, 0x41, 0x0F, 0x94, 0xC0};
constexpr uint64_t kPaintColour = 0xCC9674C536710C5Cull;   // (item, int* r, int* g, int* b) -> bool
constexpr int kMostInList = 1024;

struct GameList {
  uint32_t capacity, count;
  uint64_t data, spare[2];
};
using VehicleFn = uint64_t(__fastcall*)(const void*);
using SlotListFn = void(__fastcall*)(uint32_t, GameList*);
using SlotPartsFn = void(__fastcall*)(uint32_t, uint32_t, GameList*);
using ListFreeFn = void(__fastcall*)(uint64_t);
using ModsFn = uint64_t(__fastcall*)(uint32_t);
using UnlockSlotFn = void(__fastcall*)(uint64_t, uint32_t);

std::mutex g_mutex;
std::atomic<int> g_state{0};   // 0 unchecked, 1 ready, -1 not this build
std::string g_why;
uintptr_t g_base = 0;
const char* const kFaulted = "a call into the game faulted: off until the plugin is loaded again";
std::atomic<bool> g_faulted{false};

// The colours asked, by item: -1 no colour, else 0xRRGGBB. The script thread's only.
std::unordered_map<uint32_t, int32_t> g_colours;

bool Same(uint32_t rva, const uint8_t* bytes, size_t count) {
  uint8_t now[32] = {};
  return count <= sizeof now && kinhook::memory::ReadSafe(g_base + rva, now, count) && std::memcmp(now, bytes, count) == 0;
}

bool Check(std::string* why) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_faulted.load()) {
    log::Off(health::part::kModShop, kFaulted);
    if (why) *why = "the mod shop's lists are off after a fault: load the plugin again";
    return false;
  }
  if (g_state == 0) {
    g_state = -1;
    g_base = game_image::Get().base;
    if (!g_base) {
      g_why = "the game's image was not found";
    } else if (!Same(kVehicleRva, kVehicleSig, sizeof kVehicleSig) || !Same(kSlotListRva, kSlotListSig, sizeof kSlotListSig) ||
               !Same(kSlotPartsRva, kSlotPartsSig, sizeof kSlotPartsSig) ||
               !Same(kListFreeRva, kListFreeSig, sizeof kListFreeSig)) {
      g_why = "the game's mod shop routines are not where build 1.0.2.1 has them";
    } else {
      g_state = 1;
    }
  }
  if (g_state < 0) log::Off(health::part::kModShop, g_why);
  if (g_state < 0 && why) *why = g_why;
  return g_state > 0;
}

// ---- Calls into the game: one function each, with no C++ object to unwind around the handler ----

uint64_t GuardedVehicle(uint64_t a, uint64_t b) {
  alignas(16) uint64_t reference[2] = {a, b};
  __try {
    return reinterpret_cast<VehicleFn>(g_base + kVehicleRva)(reference);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_faulted.store(true);
    return 0;
  }
}

// 1 with its kit and its preset, 0 for no such vehicle or one without, -1 for a fault.
int GuardedMods(uint64_t a, uint64_t b, uint32_t* kit, uint32_t* preset) {
  alignas(16) uint64_t reference[2] = {a, b};
  __try {
    const uint64_t record = reinterpret_cast<VehicleFn>(g_base + kVehicleRva)(reference);
    const uint32_t ecs = record ? *reinterpret_cast<const uint32_t*>(record + kEcsOff) : 0;
    const uint64_t mods = ecs ? reinterpret_cast<ModsFn>(g_base + kModsRva)(ecs) : 0;
    if (!mods) return 0;
    *kit = *reinterpret_cast<const uint32_t*>(mods + kModsKitOff);
    *preset = *reinterpret_cast<const uint32_t*>(mods + kModsPresetOff);
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

// 1 when unlocked, 0 for no such vehicle or one without a mods record, -1 for a fault.
int GuardedUnlockSlots(uint64_t a, uint64_t b, const uint32_t* slots, size_t count) {
  __try {
    const uint64_t veh = GuardedVehicle(a, b);
    const uint32_t ecs = veh ? *reinterpret_cast<const uint32_t*>(veh + kEcsOff) : 0;
    const uint64_t mods = ecs ? reinterpret_cast<ModsFn>(g_base + kModsRva)(ecs) : 0;
    if (!mods) return 0;
    const auto unlock = reinterpret_cast<UnlockSlotFn>(g_base + kUnlockSlotRva);
    for (size_t i = 0; i < count; ++i) unlock(mods, slots[i]);
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

// The count copied (at most `most`), or -1 for a fault.
int GuardedList(uint32_t ecs, uint32_t slot, bool slots, uint32_t* out, int most) {
  GameList list = {};
  __try {
    if (slots) {
      reinterpret_cast<SlotListFn>(g_base + kSlotListRva)(ecs, &list);
    } else {
      reinterpret_cast<SlotPartsFn>(g_base + kSlotPartsRva)(ecs, slot, &list);
    }
    int n = 0;
    if (list.count && list.data >= 0x10000ull && (list.data >> 47) == 0) {
      n = static_cast<int>(list.count < static_cast<uint32_t>(most) ? list.count : static_cast<uint32_t>(most));
      for (int i = 0; i < n; ++i) out[i] = reinterpret_cast<const uint32_t*>(list.data)[i];
    }
    if (list.data) reinterpret_cast<ListFreeFn>(g_base + kListFreeRva)(list.data);
    return n;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_faulted.store(true);
    return -1;
  }
}

bool List(uint32_t ecs, uint32_t slot, bool slots, std::vector<uint32_t>* out) {
  out->clear();
  std::vector<uint32_t> buffer(kMostInList);
  const int n = GuardedList(ecs, slot, slots, buffer.data(), kMostInList);
  if (n < 0) {
    log::Line("mod shop: the game's list of %s faulted: switched off until the plugin is loaded again",
              slots ? "slots" : "parts");
    return false;
  }
  out->assign(buffer.begin(), buffer.begin() + n);
  return true;
}

std::string_view PackedNames() {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&PackedNames), &own)) {
    return {};
  }
  const HRSRC found = FindResourceW(own, L"PARTS", MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return {};
  return std::string_view(static_cast<const char*>(bytes), SizeofResource(own, found));
}

const PartNames& Names() {
  static const PartNames names = [] {
    PartNames read;
    read.Load(PackedNames());
    log::Line("mod shop: %zu part names", read.size());
    return read;
  }();
  return names;
}

}  // namespace

bool Can(std::string* why) { return Check(why); }

bool EcsOf(const natives::Entity& vehicle, uint32_t* ecs) {
  *ecs = 0;
  if (!Check(nullptr)) return false;
  const uint64_t record = GuardedVehicle(vehicle.a, vehicle.b);
  return record && kinhook::memory::ReadSafe(record + kEcsOff, ecs, sizeof *ecs) && *ecs;
}

bool PresetOf(const natives::Entity& vehicle, uint32_t* kit, uint32_t* preset) {
  // Its own switch: a fault here, while somebody records, does not take the mod shop from the Vehicle page.
  static int state = 0;   // the script thread's only
  if (state < 0 || !Check(nullptr)) return false;
  if (state == 0) {
    state = Same(kModsRva, kModsSig, sizeof kModsSig) ? 1 : -1;
    if (state < 0) log::Line("mod shop: a vehicle's record of its preset is not where build 1.0.2.1 has it");
  }
  if (state < 0) return false;
  const int read = GuardedMods(vehicle.a, vehicle.b, kit, preset);
  if (read < 0) {
    state = -1;
    log::Line("mod shop: a vehicle's record of its preset faulted: not read again until the plugin is loaded again");
  }
  return read > 0;
}

bool UnlockSlots(const natives::Entity& entity, const uint32_t* slots, size_t count) {
  // Its own switch: a fault here disables slot unlocking without taking down the rest of the mod shop.
  static int state = 0;   // the script thread's only
  if (!entity.valid() || !slots || count == 0 || state < 0 || !Check(nullptr)) return false;
  if (state == 0) {
    state = Same(kModsRva, kModsSig, sizeof kModsSig) && Same(kUnlockSlotRva, kUnlockSlotSig, sizeof kUnlockSlotSig) ? 1 : -1;
    if (state < 0) log::Line("mod shop: slot unlocking routines are not where build 1.0.2.1 has them");
  }
  if (state < 0) return false;
  const int done = GuardedUnlockSlots(entity.a, entity.b, slots, count);
  if (done < 0) {
    state = -1;
    log::Line("mod shop: unlocking vehicle slots faulted: switched off until the plugin is loaded again");
  }
  return done > 0;
}

bool Read(const natives::Entity& vehicle, VehicleShop* shop, std::string* why) {
  shop->slots.clear();
  if (!Check(why)) return false;
  const uint64_t record = GuardedVehicle(vehicle.a, vehicle.b);
  uint32_t ecs = 0;
  if (!record || !kinhook::memory::ReadSafe(record + kEcsOff, &ecs, sizeof ecs) || !ecs) {
    if (why) *why = g_faulted.load() ? "the game's vehicle routine faulted" : "the game has no such vehicle";
    return false;
  }
  std::vector<uint32_t> slots;
  if (!List(ecs, 0, true, &slots)) {
    if (why) *why = "the game's list of slots faulted";
    return false;
  }
  const PartNames& names = Names();
  size_t parts = 0;
  // In LookSlots' order, the slots of a look the vehicle has, with what the game offers in each.
  for (const LookSlot& one : LookSlots()) {
    bool has = false;
    for (const uint32_t slot : slots) has = has || slot == one.slot;
    if (!has) continue;
    std::vector<uint32_t> items;
    if (!List(ecs, one.slot, false, &items)) {
      if (why) *why = "the game's list of parts faulted";
      shop->slots.clear();
      return false;
    }
    if (items.empty()) continue;
    ShopSlot slot;
    slot.slot = one.slot;
    for (const uint32_t item : items) {
      if (!item) continue;
      ShopPart part;
      part.item = item;
      if (const std::string* name = names.Find(item)) part.name = *name;
      const auto colour = g_colours.find(item);
      if (colour != g_colours.end() && colour->second >= 0) {
        part.colour = true;
        part.r = static_cast<uint8_t>((colour->second >> 16) & 0xFF);
        part.g = static_cast<uint8_t>((colour->second >> 8) & 0xFF);
        part.b = static_cast<uint8_t>(colour->second & 0xFF);
      }
      slot.parts.push_back(std::move(part));
    }
    if (ColourSlot(slot)) SortByColour(&slot.parts);
    parts += slot.parts.size();
    shop->slots.push_back(std::move(slot));
  }
  log::Line("mod shop: the vehicle has %zu slots, %zu of a look with parts offered, %zu parts", slots.size(),
            shop->slots.size(), parts);
  return true;
}

size_t AskColours(VehicleShop* shop, size_t most) {
  size_t asked = 0, left = 0;
  for (ShopSlot& slot : shop->slots) {
    bool changed = false;
    for (ShopPart& part : slot.parts) {
      auto known = g_colours.find(part.item);
      if (known == g_colours.end()) {
        if (asked >= most) {
          ++left;
          continue;
        }
        ++asked;
        alignas(16) int32_t r = 0, g = 0, b = 0;
        const natives::Result result =
            natives::Call(kPaintColour, natives::Args()
                                            .U(part.item)
                                            .U(reinterpret_cast<uint64_t>(&r))
                                            .U(reinterpret_cast<uint64_t>(&g))
                                            .U(reinterpret_cast<uint64_t>(&b)));
        const auto clamp = [](int32_t v) { return v < 0 ? 0 : v > 255 ? 255 : v; };
        const int32_t colour = result.ok && (result.cells[0] & 0xFF) != 0 ? (clamp(r) << 16) | (clamp(g) << 8) | clamp(b) : -1;
        known = g_colours.emplace(part.item, colour).first;
      }
      if (known->second >= 0 && !part.colour) {
        part.colour = true;
        part.r = static_cast<uint8_t>((known->second >> 16) & 0xFF);
        part.g = static_cast<uint8_t>((known->second >> 8) & 0xFF);
        part.b = static_cast<uint8_t>(known->second & 0xFF);
        changed = true;
      }
    }
    if (changed && ColourSlot(slot)) SortByColour(&slot.parts);
  }
  return left;
}

health::Part Health() {
  const bool faulted = g_faulted.load();
  health::Part part{health::part::kModShop, faulted ? health::Is::Off : health::Checked(g_state)};
  if (faulted) part.why = kFaulted;
  else if (part.is == health::Is::Off) part.why = log::WhyOff(part.name);
  part.routines = {{"vehicle", kVehicleRva, kVehicleSig, sizeof kVehicleSig},
                   {"slot list", kSlotListRva, kSlotListSig, sizeof kSlotListSig},
                   {"slot parts", kSlotPartsRva, kSlotPartsSig, sizeof kSlotPartsSig},
                   {"list free", kListFreeRva, kListFreeSig, sizeof kListFreeSig}};
  return part;
}

}  // namespace gta6d::mod_shop
