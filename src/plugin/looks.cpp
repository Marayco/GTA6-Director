#include "plugin/looks.h"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>

#include <kinhook/core/memory.hpp>

#include "plugin/log.h"
#include "core/look_wait.h"
#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/game_lock.h"
#include "plugin/script_tick.h"
#include "plugin/wardrobe.h"

namespace gta6d::looks {
namespace {

// The routines, as offsets into the image of build 1.0.2.1, with their first bytes (Kerosene's).
//   Resolve    the CPed of an entity reference (the resolver the ped natives use)
//   Model      (u64 key, u32* number out, u8 skip check): the model's record; reads only
//   LookKey    (u8 key[12] out, u32 model number, u32 index): look `index` of the model as an asset
//              key: bytes 0-3 the look's id (0 past the last look), 4-7 the hash the model's looks
//              are filed under (its record's +0x21C)
//   Record     (const key*): the look's record once its files are in, 0 before; +0x3D8 a stamp the
//              dressing checks
//   Dress      (CPed*, const key*, u8 mode, u64 stamp, Delegate* done, Delegate* failed): mode 2
//              puts the whole look on. It answers 0, changing nothing, while the look is not ready.
//   Resident   (const key*): the look's files are in
//   Request    (key* out, const key*, 0, float pos[4], Delegate*, Delegate*): asks for the files;
//              `out` is the key when the game took the ask
constexpr uint32_t kResolveRva = 0x0526E340, kModelRva = 0x000BF810, kLookKeyRva = 0x05B56080, kRecordRva = 0x02778940,
                   kDressRva = 0x019E4E60, kResidentRva = 0x019E4DD0, kRequestRva = 0x007A0E80;
constexpr uint32_t kModelInfoOff = 0x20;   // CPed -> its model's record
constexpr uint32_t kFiledOff = 0x21C;      // record -> the hash its looks are filed under (0: no looks)
constexpr uint32_t kStampOff = 0x3D8;      // look's record -> the stamp the dressing checks
constexpr uint32_t kNoModel = 0x3FFFFF;
constexpr uint8_t kWholeLook = 2;
constexpr int kMostLooks = 4096;   // a lead has hundreds (Lucia 1.0.2.1); the index is 16 bits

const uint8_t kResolveSig[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8};
const uint8_t kModelSig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x85, 0xC9, 0x74, 0x4B, 0x44, 0x8B, 0x15};
const uint8_t kLookKeySig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48,
                               0x89, 0xCE, 0xC7, 0x41, 0x08, 0x00, 0x00, 0x03, 0xFF};
const uint8_t kRecordSig[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x74, 0x24, 0x28, 0x48, 0x89, 0xCA};
const uint8_t kDressSig[] = {0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x90, 0x00, 0x00,
                             0x00, 0x48, 0x8B, 0xB4, 0x24, 0xD8, 0x00, 0x00, 0x00};
const uint8_t kResidentSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0x48, 0x8D, 0x7C, 0x24, 0x20};
const uint8_t kRequestSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x4C, 0x89, 0xC8, 0x4C, 0x8B, 0x8C, 0x24, 0xB8,
                               0x00, 0x00, 0x00, 0x48, 0x89, 0xCF, 0x48, 0x8B, 0x8C, 0x24, 0xB0, 0x00, 0x00, 0x00};

struct Delegate {
  const void* context;
  uint64_t invoke, copy, destroy;
};
static_assert(sizeof(Delegate) == 32, "the game copies a delegate as 32 bytes");

using ResolveFn = uint64_t(__fastcall*)(const void*);
using ModelFn = uint64_t(__fastcall*)(uint64_t, uint32_t*, uint8_t);
using LookKeyFn = uint8_t*(__fastcall*)(uint8_t*, uint32_t, uint32_t);
using RecordFn = uint64_t(__fastcall*)(const uint8_t*);
using DressFn = uint8_t(__fastcall*)(uint64_t, const uint8_t*, uint8_t, uint64_t, const Delegate*, const Delegate*);
using ResidentFn = uint8_t(__fastcall*)(const uint8_t*);
using RequestFn = void*(__fastcall*)(uint8_t*, const uint8_t*, uint32_t, const float*, const Delegate*, const Delegate*);

std::mutex g_mutex;
std::atomic<int> g_state{0};                   // 0 unchecked, 1 ready, -1 not this build
std::string g_why;
uintptr_t g_base = 0;
const char* const kFaulted = "a call into the game faulted: off until the plugin is loaded again";
std::atomic<bool> g_faulted{false};  // a fault in a call switches the looks off

bool Same(uint32_t rva, const uint8_t* bytes, size_t count) {
  uint8_t now[32] = {};
  return count <= sizeof now && kinhook::memory::ReadSafe(g_base + rva, now, count) && std::memcmp(now, bytes, count) == 0;
}

bool Check(std::string* why) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_faulted.load()) {
    log::Off(health::part::kLooks, kFaulted);
    if (why) *why = "the looks are off after a fault: load the plugin again";
    return false;
  }
  if (g_state == 0) {
    g_state = -1;
    const game_image::Image& image = game_image::Get();
    g_base = image.base;
    if (!g_base) {
      g_why = "the game's image was not found";
    } else if (!Same(kResolveRva, kResolveSig, sizeof kResolveSig) || !Same(kModelRva, kModelSig, sizeof kModelSig) ||
               !Same(kLookKeyRva, kLookKeySig, sizeof kLookKeySig) || !Same(kRecordRva, kRecordSig, sizeof kRecordSig) ||
               !Same(kDressRva, kDressSig, sizeof kDressSig) || !Same(kResidentRva, kResidentSig, sizeof kResidentSig) ||
               !Same(kRequestRva, kRequestSig, sizeof kRequestSig)) {
      g_why = "the game's look routines are not where build 1.0.2.1 has them";
    } else {
      g_state = 1;
    }
  }
  if (g_state < 0) log::Off(health::part::kLooks, g_why);
  if (g_state < 0 && why) *why = g_why;
  return g_state > 0;
}

// ---- Calls into the game: one function each, with no C++ object to unwind around the handler ----

uint64_t GuardedResolve(uint64_t a, uint64_t b) {
  alignas(16) uint64_t reference[2] = {a, b};
  __try {
    return reinterpret_cast<ResolveFn>(g_base + kResolveRva)(reference);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_faulted.store(true);
    return 0;
  }
}
// 1 found, 0 not in the game's list of models, -1 a fault.
int GuardedModel(uint64_t key, uint32_t* number, uint64_t* record) {
  __try {
    uint32_t n = kNoModel;
    const uint64_t r = reinterpret_cast<ModelFn>(g_base + kModelRva)(key, &n, 1);
    *number = n & kNoModel;
    *record = r;
    return r && *number != kNoModel ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_faulted.store(true);
    return -1;
  }
}
// A fault here is asked again (Kerosene: it can fault right after a model change), so it switches nothing off.
int GuardedLookKey(uint32_t number, uint32_t index, uint8_t* key16) {
  __try {
    std::memset(key16, 0, 16);
    reinterpret_cast<LookKeyFn>(g_base + kLookKeyRva)(key16, number, index);
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}
int GuardedResident(const uint8_t* key16) {
  const LockSeen looks = game_lock::Look(game_lock::Lock::Looks);
  __try {
    return reinterpret_cast<ResidentFn>(g_base + kResidentRva)(key16) ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    game_lock::GiveBack(looks, game_lock::Lock::Looks);
    g_faulted.store(true);
    return -1;
  }
}
// 1 the game took the ask, 0 it did not, -1 a fault.
int GuardedRequest(const uint8_t* key16) {
  alignas(16) uint8_t out[16] = {};
  alignas(16) float place[4] = {};   // read with an aligned load
  alignas(16) Delegate none[2] = {};
  const LockSeen looks = game_lock::Look(game_lock::Lock::Looks);
  __try {
    reinterpret_cast<RequestFn>(g_base + kRequestRva)(out, key16, 0, place, &none[0], &none[1]);
    return std::memcmp(out, key16, 12) == 0 ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    game_lock::GiveBack(looks, game_lock::Lock::Looks);
    g_faulted.store(true);
    return -1;
  }
}
// 1 taken, 0 not yet, 2 no record yet (its files are not in), -1 a fault.
int GuardedDress(uint64_t ped, const uint8_t* key16) {
  alignas(16) Delegate none[2] = {};
  const LockSeen dressing = game_lock::Look(game_lock::Lock::Dressing);
  const LockSeen looks = game_lock::Look(game_lock::Lock::Looks);
  __try {
    const uint64_t record = reinterpret_cast<RecordFn>(g_base + kRecordRva)(key16);
    uint64_t stamp = 0;
    if (!record || !kinhook::memory::ReadSafe(record + kStampOff, &stamp, sizeof stamp)) return 2;
    return reinterpret_cast<DressFn>(g_base + kDressRva)(ped, key16, kWholeLook, stamp, &none[0], &none[1]) ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    game_lock::GiveBack(looks, game_lock::Lock::Looks);
    game_lock::GiveBack(dressing, game_lock::Lock::Dressing);
    g_faulted.store(true);
    return -1;
  }
}

uint64_t ModelRecordOf(uint64_t ped) {
  uint64_t record = 0;
  if (!ped || !kinhook::memory::ReadSafe(ped + kModelInfoOff, &record, sizeof record)) return 0;
  return record;
}

// A model whose looks are wanted: its number in the game's list, its record and the hash its looks are filed under.
struct Model {
  uint32_t number = 0;
  uint64_t record = 0;
  uint32_t filed = 0;
};

// 1 found, 0 the game does not know the model, -1 a fault.
int ModelBy(uint64_t key, Model* out) {
  *out = Model();
  const int found = GuardedModel(key, &out->number, &out->record);
  if (found <= 0) return found;
  kinhook::memory::ReadSafe(out->record + kFiledOff, &out->filed, sizeof out->filed);
  return 1;
}

std::map<uint64_t, std::vector<uint32_t>> g_known;   // a model's looks by its record, read once

// The ids of a model's looks, in the game's order. False when the game's routine faulted.
bool Ids(const Model& model, std::vector<uint32_t>* out) {
  const auto known = g_known.find(model.record);
  if (known != g_known.end()) {
    *out = known->second;
    return true;
  }
  out->clear();
  alignas(16) uint8_t key[16];
  for (int i = 0; model.filed && i < kMostLooks; ++i) {
    if (GuardedLookKey(model.number, static_cast<uint32_t>(i), key) < 0) {
      out->clear();
      return false;
    }
    uint32_t id = 0, under = 0;
    std::memcpy(&id, key, 4);
    std::memcpy(&under, key + 4, 4);
    if (!id || under != model.filed || (i > 0 && id == out->front())) break;
    out->push_back(id);
  }
  g_known[model.record] = *out;
  log::Line("looks: model %u (filed under %08X) has %zu looks", model.number, model.filed, out->size());
  return true;
}

double Now() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// A look on its way onto a ped.
struct Ask {
  natives::Entity ped;
  int index = 0;
  uint64_t donor = 0;
  uint64_t own_record = 0;        // the ped's own model, to see that it is still the same ped
  uint8_t key[16] = {};           // the look's asset key; handed to the game from an aligned copy
  LookWait wait;
  int last = 2;
};
std::vector<Ask> g_asks;                                         // script thread only
std::map<std::pair<uint64_t, uint64_t>, Worn> g_worn;            // under g_mutex

void Tell(const natives::Entity& ped, const Worn& worn) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_worn[{ped.a, ped.b}] = worn;
}

void End(const Ask& ask, bool failed, const char* note) {
  Worn worn;
  worn.index = ask.index;
  worn.donor = ask.donor;
  worn.failed = failed;
  worn.note = note;
  worn.seconds = Now() - ask.wait.began;
  Tell(ask.ped, worn);
  log::Line("looks: look %d %s after %.2f s, %d asks, %d tries%s%s", ask.index, failed ? "not put on" : "put on", worn.seconds,
      ask.wait.asks, ask.wait.tries + (failed ? 0 : 1), failed ? ": " : "", note);
}

// One frame of one ask. True when it is over.
bool Advance(Ask& ask) {
  const double now = Now();
  alignas(16) uint8_t key[16];
  std::memcpy(key, ask.key, sizeof key);
  const int files_in = GuardedResident(key);
  if (files_in < 0) return End(ask, true, "the game's loader faulted"), true;
  if (ask.wait.AskNow(now, files_in == 1)) {
    const int taken = GuardedRequest(key);
    if (taken < 0) return End(ask, true, "the game's loader faulted"), true;
    ask.wait.Asked(now, taken == 1);
    if (ask.wait.Refused()) return End(ask, true, "the game would not load it"), true;
  }
  if (ask.wait.TryNow(now, files_in == 1)) {
    const uint64_t ped = game::Exists(ask.ped) ? GuardedResolve(ask.ped.a, ask.ped.b) : 0;
    if (g_faulted.load()) return End(ask, true, "reading the ped faulted"), true;
    if (!ped || ModelRecordOf(ped) != ask.own_record) return End(ask, true, "the ped is gone"), true;
    ask.last = GuardedDress(ped, key);
    if (ask.last < 0) return End(ask, true, "the game's dressing faulted"), true;
    if (ask.last == 1) return End(ask, false, ""), true;
    ask.wait.Tried(now);
  }
  if (ask.wait.Over(now)) {
    return End(ask, true, ask.last == 2 ? "its files did not load" : "the game did not take it"), true;
  }
  return false;
}

void Step(float) {
  for (size_t i = 0; i < g_asks.size();) {
    if (Advance(g_asks[i])) {
      g_asks.erase(g_asks.begin() + static_cast<ptrdiff_t>(i));
    } else {
      ++i;
    }
  }
}

}  // namespace

void Init() { script_tick::AddFrame(&Step, "looks"); }

bool Ready(std::string* why) { return Check(why); }

int CountOf(uint64_t model_key, std::string* why) {
  if (!Check(why)) return -1;
  Model model;
  const int found = ModelBy(model_key, &model);
  if (found < 0) {
    if (why) *why = "the game's model lookup faulted";
    return -1;
  }
  if (!found) {
    if (why) *why = "the game does not have that model in memory";
    return -1;
  }
  std::vector<uint32_t> ids;
  if (!Ids(model, &ids)) {
    if (why) *why = "the model's looks could not be read just now";
    return -1;
  }
  return static_cast<int>(ids.size());
}

int Count(const natives::Entity& ped, std::string* why) {
  if (!game::Exists(ped)) {
    if (why) *why = "no ped";
    return -1;
  }
  return CountOf(game::ModelOf(ped), why);
}

bool Wear(const natives::Entity& ped, int index, uint64_t donor, std::string* error) {
  if (!Check(error)) return false;
  if (!game::Exists(ped)) {
    if (error) *error = "no ped";
    return false;
  }
  const uint64_t object = GuardedResolve(ped.a, ped.b);
  if (!object) {
    if (error) *error = g_faulted.load() ? "reading the ped faulted" : "the game has no ped there";
    return false;
  }
  Ask ask;
  ask.ped = ped;
  ask.index = index;
  ask.donor = donor;
  ask.own_record = ModelRecordOf(object);
  Model model;
  const int found = ModelBy(donor ? donor : game::ModelOf(ped), &model);
  if (found <= 0 || (!donor && model.record != ask.own_record)) {
    if (error) *error = found < 0 ? "the game's model lookup faulted" : "the game cannot read that model's looks";
    return false;
  }
  std::vector<uint32_t> ids;
  if (!Ids(model, &ids)) {
    if (error) *error = "the model's looks could not be read just now";
    return false;
  }
  if (index < 0 || index >= static_cast<int>(ids.size())) {
    if (error) *error = ids.empty() ? "the model has no looks of its own" : "the model has looks 0 to " + std::to_string(ids.size() - 1);
    return false;
  }
  uint32_t id = 0;
  alignas(16) uint8_t key[16];
  if (GuardedLookKey(model.number, static_cast<uint32_t>(index), key) > 0) std::memcpy(&id, key, 4);
  std::memcpy(ask.key, key, sizeof key);
  if (id != ids[static_cast<size_t>(index)]) {
    g_known.erase(model.record);
    if (error) *error = "the look could not be read just now";
    return false;
  }
  // A newer ask for the same ped takes the place of one still waiting.
  for (size_t i = 0; i < g_asks.size();) {
    if (g_asks[i].ped.a == ped.a && g_asks[i].ped.b == ped.b) {
      g_asks.erase(g_asks.begin() + static_cast<ptrdiff_t>(i));
    } else {
      ++i;
    }
  }
  ask.wait.Begin(Now());
  Worn worn;
  worn.index = index;
  worn.donor = donor;
  worn.busy = true;
  Tell(ped, worn);
  g_asks.push_back(ask);
  return true;
}

int Shown(const natives::Entity& ped, LookSeen* seen) {
  *seen = LookSeen::Unread;
  if (!Check(nullptr) || !game::Exists(ped)) return -1;
  AssetKey key;
  if (!wardrobe::FirstAsset(ped, &key)) return -1;
  Model model;
  std::vector<uint32_t> ids;
  if (ModelBy(game::ModelOf(ped), &model) <= 0 || !Ids(model, &ids)) return -1;
  return LookWorn(key, ids, model.filed, seen);
}

bool ResidentOf(uint64_t model_key, std::vector<int>* out, std::string* why) {
  out->clear();
  if (!Check(why)) return false;
  Model model;
  const int found = ModelBy(model_key, &model);
  if (found <= 0) {
    if (why) *why = found < 0 ? "the game's model lookup faulted" : "the game cannot read that model's looks";
    return false;
  }
  std::vector<uint32_t> ids;
  if (!Ids(model, &ids)) {
    if (why) *why = "the model's looks could not be read just now";
    return false;
  }
  alignas(16) uint8_t key[16];
  for (size_t i = 0; i < ids.size(); ++i) {
    if (GuardedLookKey(model.number, static_cast<uint32_t>(i), key) <= 0) continue;
    uint32_t id = 0;
    std::memcpy(&id, key, 4);
    if (id != ids[i]) continue;
    const int in = GuardedResident(key);
    if (in < 0) {
      out->clear();
      if (why) *why = "the game's loader faulted";
      return false;
    }
    if (in == 1) out->push_back(static_cast<int>(i));
  }
  return true;
}

Worn Of(const natives::Entity& ped) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto found = g_worn.find({ped.a, ped.b});
  return found == g_worn.end() ? Worn() : found->second;
}

void Forget(const natives::Entity& ped) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_worn.erase({ped.a, ped.b});
}

health::Part Health() {
  const bool faulted = g_faulted.load();
  health::Part part{health::part::kLooks, faulted ? health::Is::Off : health::Checked(g_state)};
  if (faulted) part.why = kFaulted;
  else if (part.is == health::Is::Off) part.why = log::WhyOff(part.name);
  part.routines = {{"resolve", kResolveRva, kResolveSig, sizeof kResolveSig},
                   {"model", kModelRva, kModelSig, sizeof kModelSig},
                   {"look key", kLookKeyRva, kLookKeySig, sizeof kLookKeySig},
                   {"record", kRecordRva, kRecordSig, sizeof kRecordSig},
                   {"dress", kDressRva, kDressSig, sizeof kDressSig},
                   {"resident", kResidentRva, kResidentSig, sizeof kResidentSig},
                   {"request", kRequestRva, kRequestSig, sizeof kRequestSig}};
  return part;
}

}  // namespace gta6d::looks
