#include "plugin/place_state.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <kinhook/core/memory.hpp>

#include "core/day_time.h"
#include "core/film_rooms.h"
#include "core/leads.h"
#include "core/protocol.h"
#include "core/table_looks.h"
#include "plugin/director.h"
#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/insides.h"
#include "plugin/log.h"
#include "plugin/pools.h"
#include "plugin/script_tick.h"

namespace gta6d::place_state {
namespace {

using kinhook::memory::ReadSafe;
using Clock = std::chrono::steady_clock;

constexpr double kTickMs = 0.05;       // of a look in each tick, but for its last part
constexpr double kLookEvery = 0.25;    // seconds of a recording: the groups, the picture's inside and the leads' take turns
constexpr double kLampsEvery = 1.0;    // ... and the lamps of the inside somebody is in, from one look's begin to the next's
constexpr uint32_t kPieceBits = 0x3FFFFF, kMostPieces = 0x4000;
constexpr size_t kSlice = 0xF000;      // bytes read at once: within 16 pages, which ReadSafe looks up in one call
constexpr uint64_t kModifierIndex = 0x6C1D4C2C58FAC6BD;   // GET_TIMECYCLE_MODIFIER_INDEX

double MsSince(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

struct Code {
  uint32_t rva;
  uint8_t is[16];
  uint8_t len = 12;
};
// One of the game's tables: whether it may be read.
class Table {
 public:
  template <size_t kCount>
  Table(const char* what, const Code (&code)[kCount]) : what_(what), code_(code), count_(kCount) {}
  bool Known() {
    if (!looked_) {
      const uintptr_t base = game_image::Get().base;
      if (!base) return false;
      looked_ = true;
      for (size_t i = 0; i < count_; ++i) {
        uint8_t is[sizeof code_->is] = {};
        const size_t n = code_[i].len;
        fits_ = fits_ && n <= sizeof is && ReadSafe(base + code_[i].rva, is, n) && std::memcmp(is, code_[i].is, n) == 0;
      }
      if (!fits_) log::Line("insides: %s: not read, the game's code is another there", what_);
    }
    return fits_ && looks_.another();
  }
  // A part of a look at it can be, or cannot, which is the look's end. Gives that back.
  bool Part(bool can_be) {
    const bool had = looks_.another();
    looks_.Part(can_be);
    if (had && !looks_.another()) log::Line("insides: %s: not read any more, what is there cannot be", what_);
    return can_be;
  }
  // The look went to the end of it.
  void Through() { looks_.Through(); }

 private:
  const char* what_;
  const Code* code_;
  size_t count_;
  bool looked_ = false, fits_ = true;
  TableLooks looks_;
};

// The groups: mov edx, [kGroupBlocks]; mov rdx, [kGroupTable]; imul r11, r8, 0x210; a key against [r11+rdi], 0x20 apart; the state,
// mov al, [r10+rdx+0x28]; and where its pieces are gone through, mov esi, [r14+r15+0x1C]; ... mov r13, [r14+r15+0x20].
constexpr uint32_t kGroupBlocks = 0x9DF7928, kGroupTable = 0x9DF7930;
constexpr Code kGroupCode[] = {{0x13D6392, {0x8B, 0x15, 0x90, 0x15, 0xA2, 0x08, 0x85, 0xD2, 0x0F, 0x84, 0x97, 0x00}},
                               {0x23D7417, {0x48, 0x8B, 0x15, 0x12, 0x05, 0xA2, 0x07, 0x41, 0x89, 0xC8, 0x41, 0xFF}},
                               {0x23D7439, {0x4D, 0x69, 0xD8, 0x10, 0x02, 0x00, 0x00, 0xC4, 0xA1, 0x79, 0x6F, 0x0C}},
                               {0x23D74A9, {0x48, 0x01, 0xC2, 0x41, 0x8A, 0x44, 0x12, 0x28, 0x5F, 0x5E, 0xC3, 0xCC}},
                               {0x23D643C, {0x43, 0x8B, 0x74, 0x3E, 0x1C, 0x48, 0x85, 0xF6, 0x0F, 0x84, 0xF0, 0x00}},
                               {0x23D644A, {0x4F, 0x8B, 0x6C, 0x3E, 0x20, 0x48, 0xC1, 0xE6, 0x02, 0x45, 0x31, 0xF6}}};
Table g_groups("the groups of map pieces", kGroupCode);

// The table of the groups as it is now, whole. False where it is not to be had: the game may just be making another.
bool CopyGroups(std::vector<uint8_t>* out, uint32_t* blocks) {
  if (!g_groups.Known()) return false;
  const uintptr_t base = game_image::Get().base;
  uint32_t again = 0;
  uintptr_t at = 0, still = 0;
  const auto look = [&](uint32_t* count, uintptr_t* where) {
    return ReadSafe(base + kGroupBlocks, count, sizeof *count) && ReadSafe(base + kGroupTable, where, sizeof *where);
  };
  if (!look(blocks, &at) || at == 0) return false;   // none yet
  if (!g_groups.Part(CanBeGroupBlocks(*blocks))) return false;
  out->resize(*blocks * kGroupBlockBytes);
  const bool read = ReadSafe(at, out->data(), out->size());
  if (!look(&again, &still) || again != *blocks || still != at) return false;
  return g_groups.Part(read);
}
// The groups in a copy of it: the end of the look.
bool ReadGroups(const std::vector<uint8_t>& table, uint32_t blocks, std::vector<MapGroup>* groups) {
  if (!g_groups.Part(MapGroupsOf(table.data(), blocks, groups))) return false;
  g_groups.Through();
  return true;
}

// The lamps: mov rsi, [kPlacesAt]; mov eax, [kPlaces]. The place's byte: mov rax, [kPlacesAt]; 0x30 each; mov [rax+rcx+0x2C], dl.
// Whether one is on: cmp [kLamps], ecx; mov rdx, [kLampsAt]; 0x18 each; mov al, [rdx+rcx*8+0x14]; test al, 1. A thing's: mov ecx,
// [rsi+0xBC], and that routine. And the stores, as plugin/pools.cpp has them.
constexpr uint32_t kPlaces = 0x752898C, kPlacesAt = 0x7528990, kLamps = 0x75289AC, kLampsAt = 0x75289B0, kObjects = 0xABBE7C0 + 4 * 8;
constexpr uint32_t kKinds = 0x752899C, kKindsAt = 0x75289A0;   // core/film_rooms.h
constexpr Code kLampCode[] = {{0x23C4019, {0x48, 0x8B, 0x35, 0x70, 0x49, 0x16, 0x05, 0x8B, 0x05, 0x66, 0x49, 0x16}},
                              {0x18E30FB, {0x48, 0x8B, 0x05, 0x8E, 0x58, 0xC4, 0x05, 0x89, 0xC9, 0x89, 0xD3, 0x48}},
                              {0x18E310E, {0x88, 0x54, 0x08, 0x2C, 0x48, 0x8D, 0x34, 0x08, 0x8B, 0x7C, 0x08, 0x0C}},
                              {0x004BD6D, {0x39, 0x0D, 0x39, 0xCC, 0x4D, 0x07, 0x76, 0x5A, 0x48, 0x8B, 0x15, 0x34}},
                              {0x004BD80, {0x57, 0xC0, 0x48, 0x8D, 0x0C, 0x40, 0x8A, 0x44, 0xCA, 0x14, 0xA8, 0x01}},
                              {0x52D02C1, {0x8B, 0x8E, 0xBC, 0x00, 0x00, 0x00, 0xE8, 0x94, 0xBA, 0xD7, 0xFA, 0xC5}},
                              {0x4BEAE36, {0x48, 0x8D, 0x2D, 0x83, 0x39, 0xFD, 0x05, 0xBA, 0x11, 0x0A, 0x00, 0x00}}};
Table g_lamps("the lamps", kLampCode);

// Primary script timecycle modifier: GET_TIMECYCLE_MODIFIER_INDEX (0x3C2DC50 -> 0xAB4BB04), SET_TIMECYCLE_MODIFIER_STRENGTH
// (0x3C23670 -> 0xAB4BB08), FindModifierPtrByHash (0x00494D20), FindTimeCycleModifierIndex (0x00682040).
constexpr uint32_t kTimecycleBase = 0xAB468C0;
constexpr uint32_t kTimecycleIdx = 0xAB4BB04, kTimecycleStrength = 0xAB4BB08;
constexpr uint32_t kTimecyclePtrsOff = 0x70, kTimecycleCountOff = 0x78;
constexpr uint32_t kTimecycleSortedOff = 0x88, kTimecycleSortedCountOff = 0x90;
constexpr size_t kTimecycleSortedEntryBytes = 0x10;
constexpr uint16_t kMostTimecycleModifiers = 8192;
constexpr Code kTimecycleCode[] = {
    {0x3C2DC50, {0x8B, 0x05, 0xAE, 0xDE, 0xF1, 0x06, 0xC3}, 7},
    {0x3C23670, {0xC5, 0xFA, 0x11, 0x05, 0x90, 0x84, 0xF2, 0x06, 0xC3}, 9},
    {0x00494D20, {0x56, 0x85, 0xD2, 0x0F, 0x84, 0x81, 0x00, 0x00, 0x00, 0x48, 0x63, 0x41, 0x68}, 13},
    {0x00682040, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0xE8, 0xD3, 0x2C, 0xE1, 0xFF}, 13}};
Table g_timecycle("the timecycle modifiers", kTimecycleCode);

// Lamp presets: verifies kKinds / kKindsAt (stride 0x20) and kLamps / kLampsAt (stride 0x18, flags +0x14).
constexpr Code kLampPresetCode[] = {
    {0x21BE678, {0x8B, 0x05, 0x1E, 0xA3, 0x36, 0x05, 0x48, 0x85, 0xC0, 0x74, 0x3F, 0x4C}},
    {0x21BE683, {0x4C, 0x8B, 0x0D, 0x16, 0xA3, 0x36, 0x05, 0x31, 0xF6, 0x49, 0x83, 0xC1}},
    {0x21BE690, {0x41, 0x39, 0x11, 0x74, 0x0E, 0x48, 0xFF, 0xC6, 0x49, 0x83, 0xC1, 0x20}},
    {0x004BD6D, {0x39, 0x0D, 0x39, 0xCC, 0x4D, 0x07, 0x76, 0x5A, 0x48, 0x8B, 0x15, 0x34}},
    {0x004BD80, {0x57, 0xC0, 0x48, 0x8D, 0x0C, 0x40, 0x8A, 0x44, 0xCA, 0x14, 0xA8, 0x01}}};
Table g_lamp_presets("the lamp presets", kLampPresetCode);

struct TimecycleCache {
  uintptr_t sorted_at = 0;
  uint16_t sorted_count = 0;
  std::unordered_map<uintptr_t, uint32_t> ptr_to_hash;
};
TimecycleCache g_tc_cache;

// Cached lamp-kind pointers and bulk-read subkind preset hash tables (script thread only).
struct CachedSubkind {
  bool valid = false;
  uint32_t hash = 0;
  std::vector<uint32_t> arr16_hashes;
  std::vector<uint32_t> arr32_hashes;
};
struct LampPresetCache {
  uintptr_t kinds_at = 0;
  uint32_t kinds_count = 0;
  uintptr_t lamps_at = 0;
  uint32_t lamps_count = 0;
  std::vector<uintptr_t> kind_subkinds;
  std::unordered_map<uint64_t, CachedSubkind> subkinds;
};
LampPresetCache g_lamp_preset_cache;

struct Store {
  uintptr_t first;
  uint32_t size, room, used;
  uint32_t other[5];
  uintptr_t states;
  uint32_t mask;
};
static_assert(offsetof(Store, used) == 0x10 && offsetof(Store, states) == 0x28 && offsetof(Store, mask) == 0x30);
constexpr uint32_t kObjectKind = 4, kKindFrom = 17, kNumberBits = (1u << 22) - 1, kMostThings = 0x8000;
constexpr float kCell = 32.0f;   // metres

template <typename T>
T At(const uint8_t* from) {
  T value;
  std::memcpy(&value, from, sizeof value);
  return value;
}
uint8_t g_slice[kSlice];   // the script thread's

// --- a recording ------------------------------------------------------------------------------------------------------------------------

std::mutex g_mutex;   // over the three
bool g_on = false;
PlaceLog g_log;
struct Cost {
  size_t looks = 0;
  double all = 0, longest = 0;   // milliseconds
  double lamps = 0;              // ... of the lamps' looks, the longest tick
} g_cost;
std::atomic<bool> g_new{false};   // the first tick of it is still to come

// --- a look for the log -----------------------------------------------------------------------------------------------------------------

struct Asked {
  const char* when = "";
  bool film = false;
  std::vector<WorldPlace> places;
  Look look;
  std::optional<GroupsCompared> compared;   // with the first `with` of the places
  size_t with = 0;
};
constexpr size_t kMostAsked = 8;
std::deque<Asked> g_asked;   // under g_mutex, but for the first, which is the script thread's once it was begun
std::atomic<bool> g_has_asked{false};

// The film's recordings against the groups as they are now, as many as a tick has time for. True once there is none left.
bool Compared(Asked* asked) {
  if (!asked->film || asked->look.groups.empty()) return true;
  if (!asked->compared) {
    asked->compared.emplace(asked->look.groups);
    return false;
  }
  if (asked->with == asked->places.size()) return true;
  const Clock::time_point start = Clock::now();
  do {
    asked->compared->Add(*asked->places[asked->with++].kept);
  } while (asked->with < asked->places.size() && MsSince(start) <= kTickMs);
  return false;
}

void SayAsked(const Asked& asked) {
  const Look& look = asked.look;
  char groups[96] = "the groups of map pieces are not read";
  if (!look.groups.empty()) std::snprintf(groups, sizeof groups, "%zu groups of map pieces are on and %zu off", look.on(), look.off());
  log::Line("insides: %s: %s; %s (%.3f ms a tick at the longest)", asked.when, groups,
            LampsText(look.lamps ? &*look.lamps : nullptr, look.modifier, look.hour).c_str(), look.longest_ms);
  if (!asked.film || look.groups.empty()) return;
  const bool says = std::any_of(asked.places.begin(), asked.places.end(), [](const WorldPlace& place) { return !place.kept->on.empty(); });
  log::Line("insides: %s: %s", asked.when,
            says ? GroupsApartText(asked.compared->Apart(), look.holders).c_str() : "it does not say which of the groups were on as it was recorded");
}

// Under g_mutex.
void Ask(const char* when, bool film, std::vector<WorldPlace> places) {
  if (g_asked.size() >= kMostAsked) return;
  std::vector<uint32_t> pieces = PiecesIn(places);
  g_asked.push_back({when, film, std::move(places), Look(std::move(pieces)), std::nullopt, 0});
  g_has_asked.store(true, std::memory_order_release);
}

void Step(float) {
  if (!g_has_asked.load(std::memory_order_acquire)) return;
  Asked* asked = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_asked.empty()) {
      g_has_asked.store(false, std::memory_order_release);
      return;
    }
    asked = &g_asked.front();   // stays where it is while others come behind it
  }
  if (!asked->look.done()) {   // what it saw is put together and said in a tick of its own
    asked->look.Step(kTickMs);
    return;
  }
  if (!Compared(asked)) return;
  SayAsked(*asked);
  std::lock_guard<std::mutex> lock(g_mutex);
  g_asked.pop_front();
  g_has_asked.store(!g_asked.empty(), std::memory_order_release);
}

}  // namespace

// --- a look -----------------------------------------------------------------------------------------------------------------------------

size_t Look::on() const {
  return static_cast<size_t>(std::count_if(groups.begin(), groups.end(), [](const MapGroup& group) { return group.on(); }));
}
size_t Look::off() const {
  return static_cast<size_t>(std::count_if(groups.begin(), groups.end(), [](const MapGroup& group) { return group.key != 0 && !group.on(); }));
}

bool Look::Step(double ms) {
  const Clock::time_point start = Clock::now();
  double spent = 0, longest = 0;
  while (part_ != Part::Done && spent + longest <= ms) {
    switch (part_) {
      case Part::Table: ReadTheTable(); break;
      case Part::Pieces: ReadPieces(); break;
      case Part::Moment: ReadTheMoment(); break;
      case Part::Places: ReadLampPlaces(); break;
      case Part::Things: ReadThings(); break;
      case Part::Lamps: ReadLamps(); break;
      case Part::Done: break;
    }
    const double now = MsSince(start);
    longest = std::max(longest, now - spent);
    spent = now;
  }
  longest_ms = std::max(longest_ms, spent);
  return part_ == Part::Done;
}

void Look::Next() {
  part_ = static_cast<Part>(static_cast<int>(part_) + 1);
  at_ = 0;
}

Look::Look(const InsideSeen& inside) : part_(Part::Moment), camera_(game::ToGame(inside.middle)), within_(inside.reach), inside_(true) {}

void Look::ReadTheTable() {
  uint32_t blocks = 0;
  if (!CopyGroups(&table_, &blocks) || !ReadGroups(table_, blocks, &groups)) groups.clear();
  Next();
}

// The pieces of the groups, one of them that has any at a time.
void Look::ReadPieces() {
  if (pieces_.empty()) at_ = groups.size();
  GroupPieces its;
  while (at_ < groups.size() && its.count == 0) its = PiecesOfGroup(table_.data(), at_++);
  if (its.count != 0) {
    static std::vector<uint32_t> numbers;
    numbers.resize(std::min(its.count, kMostPieces));
    const auto wanted = [&](uint32_t number) { return std::binary_search(pieces_.begin(), pieces_.end(), number & kPieceBits); };
    if (ReadSafe(its.at, numbers.data(), numbers.size() * sizeof(uint32_t)) && std::any_of(numbers.begin(), numbers.end(), wanted)) {
      holders.push_back(groups[at_ - 1].key);
    }
  }
  if (at_ < groups.size()) return;
  std::sort(holders.begin(), holders.end());
  Next();
}

// The modifier, the hour, where the picture is taken from, and where the game has its lamps now.
void Look::ReadTheMoment() {
  if (!inside_) {
    if (const natives::Result index = natives::Call(kModifierIndex); index.ok) modifier = index.Int();
    hour = game::Sky().hour;
    if (game::View view; game::RenderedView(&view)) camera_ = game::ToGame(view.position);
  }
  Next();
  const uintptr_t base = game_image::Get().base;
  const auto read = [&](uint32_t from, auto* to) { return ReadSafe(base + from, to, sizeof *to); };
  if (!g_lamps.Known() || !read(kPlaces, &places_) || !read(kPlacesAt, &places_at_) || !read(kLamps, &lamps_) || !read(kLampsAt, &lamps_at_) ||
      places_at_ == 0 || lamps_at_ == 0 || !g_lamps.Part(CanBeLamps(places_, lamps_))) {
    return LeaveTheLamps();
  }
  lamps.emplace();
  if (inside_) Next();   // the places are read one by one
}
void Look::LeaveTheLamps() {
  lamps.reset();
  part_ = Part::Done;
}
// The next `bytes` of one of the two tables, as long as it is where it was.
bool Look::ReadLampTable(uintptr_t from, size_t bytes) {
  const uintptr_t base = game_image::Get().base;
  uintptr_t places = 0, all = 0;
  const bool read = ReadSafe(from, g_slice, bytes);
  return ReadSafe(base + kPlacesAt, &places, sizeof places) && ReadSafe(base + kLampsAt, &all, sizeof all) && places == places_at_ &&
         all == lamps_at_ && g_lamps.Part(read);
}

void Look::ReadLampPlaces() {
  const size_t count = std::min(kSlice / kLampPlaceBytes, places_ - at_);
  if (!ReadLampTable(places_at_ + at_ * kLampPlaceBytes, count * kLampPlaceBytes) ||
      !g_lamps.Part(AddLampPlaces(g_slice, count, &*lamps))) {
    return LeaveTheLamps();
  }
  at_ += count;
  if (at_ >= places_) Next();
}

// The lamps of the objects near the camera. The walls' own are the same as those of the objects in their rooms.
void Look::ReadThings() {
  if (at_ == 0) {
    uintptr_t at = 0;
    Store store{};
    if (!camera_ || !ReadSafe(game_image::Get().base + kObjects, &at, sizeof at) || !at || !ReadSafe(at, &store, sizeof store)) return Next();
    if (!store.first || !store.states || store.size < 0xF0 || store.size > kSlice || store.room == 0 || store.room > kMostThings || store.mask == 0) return Next();
    thing_states_.resize(store.room);
    if (!ReadSafe(store.states, thing_states_.data(), store.room * sizeof(uint32_t))) return Next();
    things_at_ = store.first;
    things_ = store.room;
    thing_size_ = store.size;
    thing_mask_ = store.mask;
    lamps->around.emplace();
  }
  const size_t count = std::min<size_t>(kSlice / thing_size_, things_ - at_);
  if (!ReadSafe(things_at_ + at_ * thing_size_, g_slice, count * thing_size_)) {
    lamps->around.reset();
    return Next();
  }
  for (size_t i = 0; i < count; ++i) {
    const uint8_t* one = g_slice + i * thing_size_;
    const uint32_t index = static_cast<uint32_t>(at_ + i), lamp = At<uint32_t>(one + 0xBC);
    if ((thing_states_[index] & thing_mask_) != thing_mask_ || lamp == 0 || one[0x30] != kObjectKind) continue;
    if ((At<uint32_t>(one + 0x9C) & kNumberBits) != (kObjectKind << kKindFrom | index)) continue;
    const float x = kCell * At<int16_t>(one + 0x7C) + At<float>(one + 0x70) - camera_->x, y = kCell * At<int16_t>(one + 0x7E) + At<float>(one + 0x74) - camera_->y;
    const float z = At<float>(one + 0x78) - camera_->z;
    if (x * x + y * y + z * z <= within_ * within_) lamps->around->push_back(lamp);
  }
  at_ += count;
  if (at_ < things_) return;
  std::sort(lamps->around->begin(), lamps->around->end());
  lamps->around->erase(std::unique(lamps->around->begin(), lamps->around->end()), lamps->around->end());
  Next();
}

// Those near by themselves, as many as lie in one slice of the table at a time: most of the game's are elsewhere.
void Look::ReadTheInsides() {
  constexpr size_t kNamesAtOnce = 16, kMostNear = 1000;
  constexpr uint32_t kNoPlace = 0xFFFFFFFF;
  const size_t near = lamps->around ? std::min(lamps->around->size(), kMostNear) : 0;
  uint32_t kinds = 0, name = 0, kind = 0;
  uintptr_t kinds_at = 0;
  const uintptr_t base = game_image::Get().base;
  if (near == 0 || !ReadSafe(base + kKinds, &kinds, sizeof kinds) || !ReadSafe(base + kKindsAt, &kinds_at, sizeof kinds_at)) return LeaveTheLamps();
  const uint32_t from = (*lamps->around)[at_];
  const size_t count = from < lamps_ ? std::min<size_t>(kSlice / kLampBytes, lamps_ - from) : 0;
  if (count != 0 && !ReadLampTable(lamps_at_ + from * kLampBytes, count * kLampBytes)) return LeaveTheLamps();
  for (size_t names = 0; at_ < near; ++at_) {
    const uint32_t number = (*lamps->around)[at_];
    if (number >= lamps_) continue;
    if (number - from >= count) break;   // in another tick
    const uint8_t* one = g_slice + (number - from) * kLampBytes;
    const uint32_t its_kind = At<uint32_t>(one), place = At<uint32_t>(one + 0x08);
    if (place == kNoPlace) continue;
    auto key = keys_.find({place, its_kind});
    if (key == keys_.end()) {
      if (names++ == kNamesAtOnce) break;
      if (!g_lamps.Part(place < places_ && its_kind < kinds && ReadSafe(places_at_ + place * kLampPlaceBytes + 0x28, &name, sizeof name) &&
                        ReadSafe(kinds_at + its_kind * kLampKindBytes + 0x10, &kind, sizeof kind))) {
        return LeaveTheLamps();
      }
      key = keys_.emplace(std::make_pair(place, its_kind), LampKey(name, kind)).first;
    }
    const uint8_t state = (one[0x14] & 1) != 0 ? uint8_t{0} : kGroupOff;
    const auto [had, first] = seen_.emplace(key->second, state);
    if (!first && had->second != state) mixed_.insert(had->first);
  }
  if (at_ < near) return;
  for (const auto& [key, state] : seen_) {
    if (mixed_.count(key) == 0) of_inside.push_back({key, state});
  }
  g_lamps.Through();
  Next();
}

void Look::ReadLamps() {
  if (inside_) return ReadTheInsides();
  const size_t count = std::min(kSlice / kLampBytes, lamps_ - at_);
  if (!ReadLampTable(lamps_at_ + at_ * kLampBytes, count * kLampBytes) ||
      !g_lamps.Part(AddLamps(g_slice, count, &*lamps))) {
    return LeaveTheLamps();
  }
  at_ += count;
  if (at_ < lamps_) return;
  g_lamps.Through();
  Next();
}

// ---------------------------------------------------------------------------------------------------------------------------------------

void Init() { script_tick::AddFrame(&Step, "insides"); }

void Begin() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_log.Clear();
  g_cost = {};
  g_new = true;
  g_on = true;
  Ask("the recording begins", false, {});
}

std::shared_ptr<const PlaceRecord> Snapshot(double now) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_on) return nullptr;
  auto kept = std::make_shared<PlaceRecord>(g_log.Kept(now));
  if (kept->on.empty() && kept->changes.empty() && kept->insides.empty() && kept->lamps.empty() &&
      kept->timecycles.empty() && kept->lamp_presets.empty()) {
    return nullptr;
  }
  return kept;
}

std::shared_ptr<const PlaceRecord> End(double now) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!std::exchange(g_on, false)) return nullptr;
  Ask("the recording is over", false, {});
  auto kept = std::make_shared<PlaceRecord>(g_log.Kept(now));
  log::Line("record: %zu groups of map pieces were on as it began, %zu changes since, %zu insides of the picture and the leads, %zu times lamps in them were seen on or off, %zu timecycles, %zu lamp presets; %zu looks, %.3f ms on average, %.3f ms at the longest, the lamps' %.3f ms%s",
            kept->on.size(), kept->changes.size(), kept->insides.size(), kept->lamps.size(), kept->timecycles.size(), kept->lamp_presets.size(),
            g_cost.looks, g_cost.all / std::max<size_t>(1, g_cost.looks), g_cost.longest, g_cost.lamps,
            g_log.saw_groups() ? "" : "; the groups were not read");
  if (g_log.left_out() > 0) log::Line("record: %zu more changes of them are not in it: it has room for %zu", g_log.left_out(), PlaceLog::kMostChanges);
  g_log.Clear();
  if (kept->on.empty() && kept->changes.empty() && kept->insides.empty() && kept->lamps.empty() &&
      kept->timecycles.empty() && kept->lamp_presets.empty()) return nullptr;
  return kept;
}

void WhileRecording(double now, const float* picture, const std::vector<body_capture::Seen>& people) {
  static double looked = 0;
  static int turn = 0;
  static std::vector<uint8_t> table, before;
  static std::unordered_set<uint64_t> prev_shown_groups;
  struct WatchedSwap {
    float dir_base[3] = {};
    double until = 0.0;
  };
  static std::vector<WatchedSwap> watched_swaps;
  static double swap_prop_at = -1.0;
  static InsideSeen in[2];             // the inside of the picture, and of whoever was looked at last
  static std::optional<Look> lamps;    // those of one of the two, under way
  static double lamps_from = 0;
  static double presets_from = 0;
  const bool begins = g_new.exchange(false);
  if (begins) {
    in[0] = in[1] = {};
    lamps.reset();
    lamps_from = now - kLampsEvery;
    prev_shown_groups.clear();
    watched_swaps.clear();
    swap_prop_at = -1.0;
  } else {
    if (!watched_swaps.empty() && (swap_prop_at < 0.0 || now - swap_prop_at >= 0.05)) {
      swap_prop_at = now;
      watched_swaps.erase(std::remove_if(watched_swaps.begin(), watched_swaps.end(),
                                         [&](const WatchedSwap& w) { return now > w.until; }),
                          watched_swaps.end());
      std::vector<pools::Near> near;
      for (const WatchedSwap& w : watched_swaps) {
        if (!pools::Around(pools::Kind::Objects, w.dir_base, 12.0f, &near, nullptr, 32)) continue;
        for (const pools::Near& one : near) {
          if (!one.shown || one.model == 0) continue;
          natives::Entity ent = one.entity;
          if (!ent.valid() && !pools::ReferenceOfNumber(one.number, true, &ent)) continue;
          float dir_at[3] = {};
          if (!game::Where(ent, dir_at, nullptr)) continue;
          body_capture::FollowProp(ent, one.model, dir_at);
        }
      }
    }
    if (lamps) {
      // A slice of it in each tick, but for those in which the rest is looked at.
      if ((now < looked || now - looked < kLookEvery) && lamps->Step(0)) {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_on) g_log.Lamps(now, lamps->of_inside);   // they are read last of all: as it began they may have been otherwise
        g_cost.lamps = std::max(g_cost.lamps, lamps->longest_ms);
        lamps.reset();
      }
    } else if (const InsideSeen& its = in[0].name != 0 ? in[0] : in[1]; its.name != 0 && now - lamps_from >= kLampsEvery) {
      lamps.emplace(its);
      lamps_from = now;
    }
  }
  if (begins) {
    turn = 0;
    before.clear();
    presets_from = now;
  } else if (now >= looked && now - looked < kLookEvery) {
    return;
  }
  looked = now;
  const Clock::time_point start = Clock::now();
  const auto cost = [&] {   // under g_mutex
    const double ms = MsSince(start);
    ++g_cost.looks;
    g_cost.all += ms;
    g_cost.longest = std::max(g_cost.longest, ms);
  };
  {
    uint32_t tc_hash = 0;
    float tc_strength = 1.0f;
    if (ReadTimecycleNow(&tc_hash, &tc_strength)) {
      std::lock_guard<std::mutex> lock(g_mutex);
      if (g_on) g_log.Timecycle(now, tc_hash, tc_strength);
    }
  }
  const int its = turn++ % 4;
  if (begins || (its != 0 && (now < presets_from || now - presets_from >= kLampsEvery))) {
    presets_from = now;
    std::map<uint32_t, uint32_t> presets;
    if (ReadLampPresetsNow(&presets)) {
      std::vector<std::pair<uint32_t, uint32_t>> active(presets.begin(), presets.end());
      std::lock_guard<std::mutex> lock(g_mutex);
      if (g_on) g_log.LampPresets(now, active);
    }
  }
  if (its == 0) {
    uint32_t blocks = 0;
    std::vector<MapGroup> groups;
    const bool read = CopyGroups(&table, &blocks);
    if (read && table == before) g_groups.Through();   // it could be then
    else if (read && ReadGroups(table, blocks, &groups)) std::swap(table, before);
    if (!groups.empty()) {
      // Detect newly shown map groups (e.g. destruction IPLs spawned mid-cutscene) and watch their
      // rigged CObjects for 10 s so new recordings capture engine-native fracture/collapse skeletons.
      if (!prev_shown_groups.empty()) {
        std::vector<uint64_t> newly_shown;
        for (const MapGroup& g : groups) {
          if (g.shown() && prev_shown_groups.count(g.key) == 0) newly_shown.push_back(g.key);
        }
        if (!newly_shown.empty() && newly_shown.size() <= 16) {
          if (const auto* boxes = BoxesOf(newly_shown)) {
            for (const uint64_t key : newly_shown) {
              const auto it = boxes->find(key);
              if (it == boxes->end() || it->second.empty() || watched_swaps.size() >= 8) continue;
              const PieceBox& b = it->second.front();
              WatchedSwap ws;
              game::FromGame(natives::Vec3{b.middle[0], b.middle[1], b.middle[2] - b.half[2] + 1.0f}, ws.dir_base);
              ws.until = now + 10.0;
              watched_swaps.push_back(ws);
            }
          }
        }
      }
      prev_shown_groups.clear();
      for (const MapGroup& g : groups) {
        if (g.shown()) prev_shown_groups.insert(g.key);
      }
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    if (!groups.empty()) g_log.Groups(now, std::move(groups));
    cost();
    return;
  }
  if (!insides::Readable()) return;
  const auto look = [&](const float place[3], const std::string& who) {
    InsideSeen inside;
    insides::See(insides::At(place).number, &inside);
    std::copy_n(place, 3, inside.asked_at);
    in[who == "camera" ? 0 : 1] = inside;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    g_log.Inside(now, who, inside);
    cost();
  };
  if (its == 1) {
    if (picture) look(picture, "camera");
    return;
  }
  // The person's character, and the lead who is with them.
  const auto who = std::find_if(people.begin(), people.end(), [&](const body_capture::Seen& one) { return its == 2 ? one.own : one.close && !one.own; });
  if (who == people.end()) return;
  const std::string name = LeadName(who->model);
  look(who->place, name.empty() ? "person" : name);
}

// What the log says of the inside at a place, and how the game has the one at another now.
static const char* HereText(const InsideNow& now) { return insides::Readable() ? InsideHereText(HowItIsHere(now)) : "the insides are not read"; }
static std::string AgainstTheFilm(const std::vector<WorldPlace>& recorded, const float place[3], const InsideSeen& here) {
  if (!insides::Readable()) return {};
  return AsRecordedText(recorded, place, here, [](const float at[3]) {
    InsideSeen there;
    insides::See(insides::At(at).number, &there);
    return there;
  });
}

void SayTheInside(const InsideNow& now, const float place[3], const std::vector<WorldPlace>& recorded) {
  InsideSeen seen;
  const bool any = insides::See(now.number, &seen);
  log::Line("insides: the camera rests at %.1f, %.1f, %.1f: %s%s%s%s", place[0], place[1], place[2], HereText(now),
            any ? (": " + insides::Said(now.number, place)).c_str() : "", !any ? "" : seen.furniture_read ? (" with " + FurnitureText(seen.sets)).c_str() : ", its furniture not known",
            AgainstTheFilm(recorded, place, seen).c_str());
}

std::string StateReply(std::string* error) {
  constexpr double kNoLongerMs = 4500, kStateMs = 0.09;   // the diagnostic waits 6 s for an answer
  constexpr float kPeopleWithin = 50.0f;
  constexpr size_t kPeopleATick = 4;
  const Clock::time_point start = Clock::now();
  std::optional<Look> look;
  float camera[3] = {};
  InsideNow here, viewed;
  InsideSeen seen;
  insides::Marks marks;
  std::vector<std::array<float, 3>> people;
  std::vector<WorldPlace> recorded;
  size_t asked = 0, same = 0;
  const auto first = [&] {
    game::View view;
    if (game::RenderedView(&view)) std::copy_n(view.position, 3, camera);
    here = insides::At(camera);
    viewed = insides::OfTheView();
    insides::See(here.number, &seen);
    insides::MarksOf(here.number, &marks);
    director::PeopleAround(camera, kPeopleWithin, &people, &recorded);
    look.emplace(seen.piece >= 0 ? std::vector<uint32_t>{static_cast<uint32_t>(seen.piece)} : std::vector<uint32_t>{});
  };
  if (!script_tick::Run(first, 3000, error)) return {};
  bool done = false;
  const auto next = [&] {
    if (!look->Step(kStateMs)) return;
    for (size_t i = 0; i < kPeopleATick && asked < people.size(); ++i, ++asked) {
      same += here.number != 0 && insides::At(people[asked].data()).name == here.name;
    }
    done = asked >= people.size();
  };
  std::string stands;   // what is there by then is told all the same
  while (!done && MsSince(start) < kNoLongerMs && script_tick::Run(next, 1000, &stands)) {}

  using protocol::Reply;
  const auto number = [](double value) {
    char text[48];
    std::snprintf(text, sizeof text, "%.3f", value);
    return std::string(text);
  };
  const auto list = [](const std::vector<std::string>& texts) {
    std::string all = "[";
    for (const std::string& text : texts) all += (all.size() > 1 ? ",\"" : "\"") + protocol::Escape(text) + "\"";
    return all + "]";
  };
  std::vector<std::string> sets, holding;
  for (const uint32_t set : seen.sets) sets.push_back(FurnitureText({set}).substr(sizeof "furniture"));
  for (const MapGroup& group : look->groups) {
    if (group.key == 0 || !std::binary_search(look->holders.begin(), look->holders.end(), group.key)) continue;
    char text[40];
    std::snprintf(text, sizeof text, "%llx state %d", static_cast<unsigned long long>(group.key), group.state);
    holding.push_back(text);
  }
  const auto name = [](uint64_t hash) {
    char text[24];
    std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(hash));
    return std::string(text);
  };
  InsideSeen in_view;
  std::string as_recorded;
  const auto last = [&] {
    insides::See(viewed.number, &in_view);
    as_recorded = AgainstTheFilm(recorded, camera, seen);
  };
  done = script_tick::Run(last, 1000, &stands) && done;   // without its answer there is no word on the recordings
  Reply reply;
  reply.Bool("ok", true).Bool("read", insides::Readable()).Str("here", HereText(here));
  reply.Raw("camera", "[" + number(camera[0]) + "," + number(camera[1]) + "," + number(camera[2]) + "]");
  if (here.number != 0) {
    reply.Raw("inside", Reply().U64("number", static_cast<uint32_t>(here.number)).Str("name", name(seen.name)).U64("state", static_cast<uint64_t>(seen.state))
                            .Addr("marks", marks.marks).Raw("piece", std::to_string(seen.piece)).Bool("piece_in", true).Bool("piece_off", marks.piece_off)
                            .Bool("hidden", marks.hidden).Bool("pinned", marks.pinned).Raw("furniture", seen.furniture_read ? list(sets) : "null").Done());
  }
  if (insides::Readable()) reply.Raw("in_view", Reply().U64("number", static_cast<uint32_t>(viewed.number)).Str("name", name(in_view.name)).Done());
  Reply of_people;
  of_people.U64("within_50_m", people.size());
  if (insides::Readable()) of_people.U64("asked", asked).U64("same_inside", same);
  reply.Raw("people", of_people.Done());
  // What there was no time to go through to its end is not told: it would read as if there were no more of it.
  const std::string with_its_piece = look->done() ? list(holding) : "null";
  reply.Raw("groups", Reply().Bool("read", !look->groups.empty()).U64("on", look->on()).U64("off", look->off()).Raw("with_its_piece", with_its_piece).Done());
  Reply lamps;
  const bool counted = look->done() && look->lamps;
  lamps.Bool("read", counted);
  if (counted) {
    const LampsSeen& all = *look->lamps;
    lamps.U64("all", all.lamps).U64("off", all.off).U64("places", all.places).U64("places_off", all.places_off);
    if (all.around) lamps.U64("within_60_m", all.around->size()).U64("within_60_m_off", all.around_off);
  }
  reply.Raw("lamps", lamps.Done()).Raw("timecycle_modifier", look->modifier ? std::to_string(*look->modifier) : "null");
  reply.Str("hour", look->hour >= 0 ? HourText(look->hour) : "not read").Str("as_recorded", as_recorded);
  if (look->done() && !look->groups.empty() && std::any_of(recorded.begin(), recorded.end(), [](const WorldPlace& place) { return !place.kept->on.empty(); })) {
    reply.Str("groups_as_recorded", GroupsApartText(GroupsApartFrom(recorded, look->groups), look->holders));
  }
  return reply.Bool("complete", done).Raw("longest_ms", number(look->longest_ms)).Done();
}

void FilmIsOpen(std::vector<WorldPlace> places) {
  size_t unread = 0;
  for (const WorldPlace& place : places) unread += place.kept->unread;
  if (unread > 0) log::Line("insides: the film is open: %zu insides somebody was in could not be read out of its file and are not in it any more; all else of the place is", unread);
  std::lock_guard<std::mutex> lock(g_mutex);
  Ask("the film is open", true, std::move(places));
}

bool ReadGroupsNow(std::vector<MapGroup>* out) {
  static std::vector<uint8_t> table;
  uint32_t blocks = 0;
  out->clear();
  return CopyGroups(&table, &blocks) && ReadGroups(table, blocks, out);
}

const std::unordered_map<uint64_t, std::vector<PieceBox>>* BoxesOf(const std::vector<uint64_t>& keys) {
  static std::unordered_map<uint64_t, std::vector<PieceBox>> known;
  constexpr uint32_t kPiecesStore = 0xA024230, kBoxesIn = 0x108, kXIn = 0x118, kMostInStore = 1000000;
  constexpr size_t kMostKept = 4096;   // boxes of one group
  if (std::all_of(keys.begin(), keys.end(), [&](uint64_t key) { return known.count(key) != 0; })) return &known;
  const uintptr_t base = game_image::Get().base;
  static std::vector<uint8_t> table;
  uint32_t blocks = 0;
  std::vector<MapGroup> groups;
  if (!base || !CopyGroups(&table, &blocks) || !ReadGroups(table, blocks, &groups)) return nullptr;
  struct Column {
    uintptr_t at = 0;
    uint32_t used = 0, room = 0;
  };
  Column columns[4];
  for (int i = 0; i < 4; ++i) {
    const uint32_t from = i == 0 ? kBoxesIn : kXIn + 0x10 * static_cast<uint32_t>(i - 1);
    if (!ReadSafe(base + kPiecesStore + from, &columns[i], sizeof columns[i]) || !columns[i].at || columns[i].room == 0 ||
        columns[i].room > kMostInStore || columns[i].room != columns[0].room) {
      return nullptr;
    }
  }
  const uint32_t room = columns[0].room;
  const auto all = [&](uintptr_t at, void* to, size_t bytes) {
    for (size_t done = 0; done < bytes; done += kSlice) {
      if (!ReadSafe(at + done, static_cast<uint8_t*>(to) + done, std::min(kSlice, bytes - done))) return false;
    }
    return true;
  };
  std::vector<int16_t> sizes(size_t{room} * 6);
  std::vector<float> places[3];
  if (!all(columns[0].at, sizes.data(), sizes.size() * sizeof(int16_t))) return nullptr;
  for (int i = 0; i < 3; ++i) {
    places[i].resize(room);
    if (!all(columns[i + 1].at, places[i].data(), room * sizeof(float))) return nullptr;
  }
  std::vector<uint32_t> numbers;
  for (size_t at = 0; at < groups.size(); ++at) {
    const uint64_t key = groups[at].key;
    if (key == 0 || known.count(key) || std::find(keys.begin(), keys.end(), key) == keys.end()) continue;
    std::vector<PieceBox>& boxes = known[key];
    const GroupPieces its = PiecesOfGroup(table.data(), at);
    numbers.assign(std::min(its.count, kMostPieces), 0);
    if (numbers.empty() || !ReadSafe(its.at, numbers.data(), numbers.size() * sizeof(uint32_t))) continue;
    for (const uint32_t raw : numbers) {
      const uint32_t number = raw & kPieceBits;
      if (number >= room || boxes.size() == kMostKept) continue;
      const int16_t* size = &sizes[size_t{number} * 6];
      if (std::all_of(size, size + 6, [](int16_t v) { return v == 0; })) continue;
      PieceBox box;
      for (int i = 0; i < 3; ++i) {
        box.middle[i] = places[i][number] + size[i * 2];
        box.half[i] = std::fabs(static_cast<float>(size[i * 2 + 1]));
      }
      if (std::isfinite(box.middle[0]) && std::isfinite(box.middle[1]) && std::isfinite(box.middle[2])) boxes.push_back(box);
    }
  }
  for (const uint64_t key : keys) known[key];   // those the table has not
  return &known;
}

bool ReadTimecycleNow(uint32_t* hash, float* strength) {
  if (!hash || !strength) return false;
  if (!g_timecycle.Known()) return false;
  const uintptr_t base = game_image::Get().base;
  if (!base) return false;
  int32_t idx = -1;
  float str = 1.0f;
  if (!ReadSafe(base + kTimecycleIdx, &idx, sizeof idx) || !ReadSafe(base + kTimecycleStrength, &str, sizeof str)) {
    g_timecycle.Part(false);
    return false;
  }
  if (idx < 0) {
    g_timecycle.Through();
    *hash = 0;
    *strength = 1.0f;
    return true;
  }
  uintptr_t ptrs = 0;
  uint16_t count = 0;
  if (!ReadSafe(base + kTimecycleBase + kTimecyclePtrsOff, &ptrs, sizeof ptrs) ||
      !ReadSafe(base + kTimecycleBase + kTimecycleCountOff, &count, sizeof count) ||
      ptrs < 0x10000 || count == 0 || count > kMostTimecycleModifiers || static_cast<uint32_t>(idx) >= count) {
    g_timecycle.Part(false);
    return false;
  }
  uintptr_t target_ptr = 0;
  if (!ReadSafe(ptrs + static_cast<size_t>(idx) * sizeof(uintptr_t), &target_ptr, sizeof target_ptr) || target_ptr < 0x10000) {
    g_timecycle.Part(false);
    return false;
  }
  uintptr_t sorted_at = 0;
  uint16_t sorted_count = 0;
  if (!ReadSafe(base + kTimecycleBase + kTimecycleSortedOff, &sorted_at, sizeof sorted_at) ||
      !ReadSafe(base + kTimecycleBase + kTimecycleSortedCountOff, &sorted_count, sizeof sorted_count) ||
      sorted_at < 0x10000 || sorted_count == 0 || sorted_count > kMostTimecycleModifiers) {
    g_timecycle.Part(false);
    return false;
  }
  if (g_tc_cache.sorted_at != sorted_at || g_tc_cache.sorted_count != sorted_count) {
    std::unordered_map<uintptr_t, uint32_t> built;
    built.reserve(sorted_count);
    constexpr size_t kBatch = 256;
    uint8_t buf[kBatch * kTimecycleSortedEntryBytes];
    for (size_t at = 0; at < sorted_count; at += kBatch) {
      const size_t n = std::min<size_t>(kBatch, sorted_count - at);
      if (!ReadSafe(sorted_at + at * kTimecycleSortedEntryBytes, buf, n * kTimecycleSortedEntryBytes)) {
        g_timecycle.Part(false);
        return false;
      }
      for (size_t i = 0; i < n; ++i) {
        const uint8_t* entry = buf + i * kTimecycleSortedEntryBytes;
        const uint32_t h = At<uint32_t>(entry + 0x00);
        const uintptr_t p = At<uintptr_t>(entry + 0x08);
        if (h != 0 && p >= 0x10000) built.emplace(p, h);
      }
    }
    g_tc_cache.sorted_at = sorted_at;
    g_tc_cache.sorted_count = sorted_count;
    g_tc_cache.ptr_to_hash = std::move(built);
  }
  const auto found = g_tc_cache.ptr_to_hash.find(target_ptr);
  if (found == g_tc_cache.ptr_to_hash.end()) return false;
  g_timecycle.Through();
  *hash = found->second;
  *strength = std::isfinite(str) ? str : 1.0f;
  return true;
}

bool ReadLampPresetsNow(std::map<uint32_t, uint32_t>* out) {
  if (!out) return false;
  out->clear();
  if (!g_lamp_presets.Known()) return false;
  const uintptr_t base = game_image::Get().base;
  if (!base) return false;
  uint32_t places_count = 0, kinds_count = 0, lamps_count = 0;
  uintptr_t kinds_at = 0, lamps_at = 0;
  if (!ReadSafe(base + kPlaces, &places_count, sizeof places_count) ||
      !ReadSafe(base + kKinds, &kinds_count, sizeof kinds_count) ||
      !ReadSafe(base + kKindsAt, &kinds_at, sizeof kinds_at) ||
      !ReadSafe(base + kLamps, &lamps_count, sizeof lamps_count) ||
      !ReadSafe(base + kLampsAt, &lamps_at, sizeof lamps_at) ||
      kinds_at < 0x10000 || lamps_at < 0x10000 || !CanBeLamps(places_count, lamps_count) ||
      kinds_count == 0 || kinds_count > kMostLampKinds) {
    g_lamp_presets.Part(false);
    return false;
  }

  if (g_lamp_preset_cache.kinds_at != kinds_at || g_lamp_preset_cache.kinds_count != kinds_count ||
      g_lamp_preset_cache.lamps_at != lamps_at || g_lamp_preset_cache.lamps_count != lamps_count) {
    std::vector<uintptr_t> built_kinds(kinds_count, 0);
    constexpr size_t kKindsPerSlice = kSlice / kLampKindBytes;
    for (size_t k = 0; k < kinds_count; k += kKindsPerSlice) {
      const size_t n = std::min<size_t>(kKindsPerSlice, kinds_count - k);
      if (!ReadSafe(kinds_at + k * kLampKindBytes, g_slice, n * kLampKindBytes)) {
        uintptr_t cur_kinds = 0;
        if (!ReadSafe(base + kKindsAt, &cur_kinds, sizeof cur_kinds) || cur_kinds != kinds_at) return false;
        g_lamp_presets.Part(false);
        return false;
      }
      for (size_t i = 0; i < n; ++i) {
        built_kinds[k + i] = At<uintptr_t>(g_slice + i * kLampKindBytes + 0x08);
      }
    }
    g_lamp_preset_cache.kinds_at = kinds_at;
    g_lamp_preset_cache.kinds_count = kinds_count;
    g_lamp_preset_cache.lamps_at = lamps_at;
    g_lamp_preset_cache.lamps_count = lamps_count;
    g_lamp_preset_cache.kind_subkinds = std::move(built_kinds);
    g_lamp_preset_cache.subkinds.clear();
  }
  const std::vector<uintptr_t>& kind_subkinds = g_lamp_preset_cache.kind_subkinds;

  static std::unordered_set<uint64_t> seen_queries;
  static std::unordered_set<uint32_t> named_targets;
  static std::vector<uint8_t> arr_scratch;
  seen_queries.clear();
  named_targets.clear();

  constexpr size_t kLampsPerSlice = kSlice / kLampBytes;
  for (size_t at = 1; at < lamps_count; at += kLampsPerSlice) {
    const size_t n = std::min<size_t>(kLampsPerSlice, lamps_count - at);
    if (!ReadSafe(lamps_at + at * kLampBytes, g_slice, n * kLampBytes)) {
      out->clear();
      uintptr_t cur_lamps = 0;
      if (!ReadSafe(base + kLampsAt, &cur_lamps, sizeof cur_lamps) || cur_lamps != lamps_at) return false;
      g_lamp_presets.Part(false);
      return false;
    }
    for (size_t i = 0; i < n; ++i) {
      const uint8_t* raw = g_slice + i * kLampBytes;
      const uint8_t mode = static_cast<uint8_t>(raw[0x14] & kLampFlagPresetMask);
      if (mode != kLampFlagArr16Preset && mode != kLampFlagArr32Preset) continue;
      const LampEntry lamp = ReadLampEntry(raw);
      if (lamp.kind >= kinds_count || lamp.subkind >= kMostLampSubkinds || lamp.preset_index >= kMostLampPresets) continue;
      const uintptr_t subkinds_ptr = kind_subkinds[lamp.kind];
      if (subkinds_ptr < 0x10000) continue;
      const uint64_t qkey = (static_cast<uint64_t>(lamp.kind) << 32) |
                            (static_cast<uint64_t>(lamp.subkind) << 16) |
                            (static_cast<uint64_t>(lamp.preset_index) << 1) |
                            (mode == kLampFlagArr32Preset ? 1ull : 0ull);
      if (!seen_queries.insert(qkey).second) continue;

      const uint64_t sub_key = (static_cast<uint64_t>(lamp.kind) << 32) | static_cast<uint64_t>(lamp.subkind);
      auto sub_it = g_lamp_preset_cache.subkinds.find(sub_key);
      if (sub_it == g_lamp_preset_cache.subkinds.end()) {
        CachedSubkind cached;
        uint8_t sub_raw[kLampSubkindBytes] = {};
        const uintptr_t sub_addr = subkinds_ptr + (static_cast<uintptr_t>(lamp.subkind) << 6);
        LampSubkindInfo parsed;
        if (ReadSafe(sub_addr, sub_raw, sizeof sub_raw) && ReadLampSubkind(sub_raw, &parsed) && parsed.hash != 0) {
          cached.valid = true;
          cached.hash = parsed.hash;
          if (parsed.arr16_at >= 0x10000 && parsed.arr16_count > 0 && parsed.arr16_count <= kMostLampPresets) {
            const size_t bytes = static_cast<size_t>(parsed.arr16_count) * kLampArr16Bytes;
            arr_scratch.resize(bytes);
            if (ReadSafe(static_cast<uintptr_t>(parsed.arr16_at), arr_scratch.data(), bytes)) {
              cached.arr16_hashes.resize(parsed.arr16_count);
              for (uint32_t j = 0; j < parsed.arr16_count; ++j) {
                cached.arr16_hashes[j] = At<uint32_t>(arr_scratch.data() + static_cast<size_t>(j) * kLampArr16Bytes);
              }
            }
          }
          if (parsed.arr32_at >= 0x10000 && parsed.arr32_count > 0 && parsed.arr32_count <= kMostLampPresets) {
            const size_t bytes = static_cast<size_t>(parsed.arr32_count) * kLampArr32Bytes;
            arr_scratch.resize(bytes);
            if (ReadSafe(static_cast<uintptr_t>(parsed.arr32_at), arr_scratch.data(), bytes)) {
              cached.arr32_hashes.resize(parsed.arr32_count);
              for (uint32_t j = 0; j < parsed.arr32_count; ++j) {
                cached.arr32_hashes[j] = At<uint32_t>(arr_scratch.data() + static_cast<size_t>(j) * kLampArr32Bytes);
              }
            }
          }
        }
        sub_it = g_lamp_preset_cache.subkinds.emplace(sub_key, std::move(cached)).first;
      }
      const CachedSubkind& sub = sub_it->second;
      if (!sub.valid || sub.hash == 0) continue;
      uint32_t preset_hash = 0;
      if (mode == kLampFlagArr16Preset) {
        if (lamp.preset_index < sub.arr16_hashes.size()) preset_hash = sub.arr16_hashes[lamp.preset_index];
      } else {
        if (lamp.preset_index < sub.arr32_hashes.size()) preset_hash = sub.arr32_hashes[lamp.preset_index];
      }
      if (preset_hash == 0) continue;
      if (mode == kLampFlagArr16Preset) {
        (*out)[sub.hash] = preset_hash;
        named_targets.insert(sub.hash);
      } else if (named_targets.count(sub.hash) == 0) {
        out->emplace(sub.hash, preset_hash);
      }
    }
  }

  uintptr_t cur_kinds = 0, cur_lamps = 0;
  if (!ReadSafe(base + kKindsAt, &cur_kinds, sizeof cur_kinds) ||
      !ReadSafe(base + kLampsAt, &cur_lamps, sizeof cur_lamps) ||
      cur_kinds != kinds_at || cur_lamps != lamps_at) {
    out->clear();
    return false;
  }
  g_lamp_presets.Through();
  return true;
}

}  // namespace gta6d::place_state
