#include "plugin/spawn.h"

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "core/asks_at_once.h"
#include "core/made_ask.h"
#include "kinhook/core/memory.hpp"
#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/script_tick.h"
#include "plugin/studio_lights.h"

namespace gta6d::spawn {
namespace {

constexpr uint32_t kBuild = 1794606036u;           // Xbox Series 1.0.2.1
constexpr uintptr_t kPinRva = 0x381A110;           // (holder[4], task): holds the task
constexpr uintptr_t kUnpinRva = 0x205D410;         // (holder, 0): lets it go; only once it is done
constexpr uint64_t kPedTask = 0x50C400F33D4A0D55ull;
constexpr uint64_t kCreatePed = 0x84FAC91ED5FE7B56ull;   // VI_CREATE_PED_ASYNC
constexpr uint64_t kVehicleTask = 0xB160382E3F59FF92ull;
constexpr uint64_t kCreateVehicle = 0xE964952958DEF7B3ull;   // VI_CREATE_VEHICLE_ASYNC
constexpr uint64_t kGiveItem = 0xF6B90B9A3B4F8493ull;        // VI_GIVE_ITEM_TO_PED_ASYNC
// Objects: the game's object task and VI_CREATE_OBJECT_ASYNC, as Kerosene's src/spawn.cpp (object) calls them.
constexpr uint64_t kObjectTask = 0x5A67CA801EB43EC7ull;
constexpr uint64_t kCreateObject = 0xB5D931480F975EE7ull;
// How long the game is given to make one. A model that is not in memory yet is read from the disc first, and
// the game's frames slow to fifteen a second while the person uses the desktop: at 600 frames two cars were
// given up that the game then made anyway, and they stood in the scene as nobody's (2026-12-15).
constexpr int kMaxFrames = 2400;

int g_slot = -1;
std::mutex g_mutex;      // the facts and the ticket are read from other threads
Facts g_facts;

struct Pending {
  uint32_t number = 0;
  uint64_t holder[4] = {};
  uint32_t handle = 0;
  const char* what = "ped";
  bool makes = true;   // the task ends with an entity (a give ends with nothing but its state)
  uint64_t type = 0;   // the task's type: what kind of thing it makes
  uint64_t model = 0;
  bool late = false;   // its asker has been told that it was given up
  Ticket ticket;
  int unread = 0;      // frames since it ended without its ticket taken
  uint64_t given_at = 0;   // GetTickCount64 when it was asked for
};
// The asks under way and the ended ones whose tickets were not taken yet. Several at once (one vehicle far from the
// camera took 1,005 frames, 33 s, and every person of the film waited behind it).
// Those that take long hold up nobody (core/asks_at_once.h).
// Changed on the script thread under g_mutex; Look reads it from others.
std::vector<Pending> g_running;
// Given up after kMaxFrames, their tasks still held: what the game makes of them later is nobody's, and goes again. They
// hold no place among the few at once.
constexpr size_t kMostLate = 32;
std::vector<Pending> g_late;
std::atomic<bool> g_leaving{false};
uint32_t g_numbers = 0;

// Never by VirtualQuery here: it goes over the whole of a region to say how long it is, and the game's heaps are gigabytes
// long. Watching three peds being made took 34 ms of every tick with it, which halved the frame rate and with it how fast
// they came.
bool Readable(uint64_t address, size_t size) { return address >= 0x10000 && kinhook::memory::IsReadableAddress(address, size); }
uint64_t Read64(uint64_t address) {
  uint64_t value = 0;
  return address >= 0x10000 && kinhook::memory::ReadSafe(address, &value, sizeof(value)) ? value : 0;
}
uint32_t Read32(uint64_t address) {
  uint32_t value = 0;
  return address >= 0x10000 && kinhook::memory::ReadSafe(address, &value, sizeof(value)) ? value : 0;
}

// The game's block for this thread, through one of the thread's TLS slots.
uint64_t BlockAt(int slot) { return Read64(__readgsqword(0x58) + static_cast<uint64_t>(slot) * 8); }

uint64_t CallProgram(uint64_t function, uint64_t context) {
  __try {
    return reinterpret_cast<uint64_t (*)(uint64_t)>(function)(context);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return 0;
  }
}

// The script program a task would be made in, through this slot; 0 when the slot is not the game's.
uint64_t ProgramVia(int slot) {
  const uint64_t block = BlockAt(slot);
  const uint64_t context = block ? Read64(block + 0x1478) : 0;
  const uint64_t table = context ? Read64(context) : 0;
  const uint64_t function = table && game_image::Contains(static_cast<uintptr_t>(table)) ? Read64(table + 0x20) : 0;
  if (!function || !game_image::Contains(static_cast<uintptr_t>(function))) return 0;
  const uint64_t program = CallProgram(function, context);
  const uint32_t count = program ? Read32(program + 0x144) : 0;
  return count > 0 && count <= 64 && Readable(Read64(program + 0x148), 24) ? program : 0;
}

uint64_t CurrentProgram() {
  if (g_slot >= 0) {
    if (const uint64_t program = ProgramVia(g_slot)) return program;
  }
  for (int slot = 0; slot < 128; ++slot) {
    if (const uint64_t program = ProgramVia(slot)) {
      if (slot != g_slot) log::Line("spawn: the game's thread block is TLS slot %d", slot);
      g_slot = slot;
      return program;
    }
  }
  return 0;
}

constexpr uint64_t kTypeRecord = 136;   // bytes of a task type's record; its hash is at +0x10

// The first of `count` type records from `records` with this hash; -1 for none, or where they cannot be read.
int64_t FindType(uint64_t records, uint32_t count, uint64_t type) {
  __try {
    for (uint32_t t = 0; t < count; ++t) {
      if (*reinterpret_cast<const volatile uint64_t*>(records + t * kTypeRecord + 0x10) == type) return t;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  return -1;
}

// One range of a program's task types.
struct TypeRange {
  uint64_t records = 0;
  uint32_t base = 0, end = 0;
  bool operator==(const TypeRange& other) const { return records == other.records && base == other.base && end == other.end; }
};
bool RangeAt(uint64_t table, uint32_t i, TypeRange* out) {
  uint8_t entry[24];
  if (table < 0x10000 || !kinhook::memory::ReadSafe(table + i * 24ull, entry, sizeof(entry))) return false;
  uint64_t owner = 0;
  std::memcpy(&owner, entry, 8);
  std::memcpy(&out->base, entry + 0x10, 4);
  std::memcpy(&out->end, entry + 0x14, 4);
  out->records = owner ? Read64(owner + 0x30) : 0;
  return true;
}

// Where a program's type was found last. Tens of thousands of records are gone over for one; found once, that one is
// looked at again, and all of them only when it is not there any more. On the script thread only.
struct KnownType {
  uint64_t program = 0, type = 0;
  uint32_t range = 0, token = 0;
  TypeRange at;
};
std::vector<KnownType> g_known_types;

// The number of the task type with this hash in the program's own ranges of types.
uint32_t TokenFor(uint64_t program, uint64_t type) {
  const uint64_t table = Read64(program + 0x148);
  const uint32_t count = Read32(program + 0x144);
  const auto known = std::find_if(g_known_types.begin(), g_known_types.end(),
                                  [&](const KnownType& one) { return one.program == program && one.type == type; });
  if (known != g_known_types.end()) {
    TypeRange now;
    if (known->range < count && RangeAt(table, known->range, &now) && now == known->at &&
        Read64(now.records + (known->token - now.base) * kTypeRecord + 0x10) == type) {
      return known->token;
    }
    g_known_types.erase(known);
  }
  for (uint32_t i = 0; i < count && i < 64; ++i) {
    TypeRange range;
    if (!RangeAt(table, i, &range)) break;
    if (!range.records || range.end <= range.base || range.end - range.base > 200000) continue;
    const int64_t found = FindType(range.records, range.end - range.base, type);
    if (found < 0) continue;
    const uint32_t token = range.base + static_cast<uint32_t>(found);
    if (g_known_types.size() >= 32) g_known_types.erase(g_known_types.begin());
    g_known_types.push_back({program, type, i, token, range});
    return token;
  }
  return 0;
}

// Where a held object is now (the game's collector moves them).
uint64_t Resolve(uint32_t handle) {
  const uint64_t block = BlockAt(g_slot);
  const uint64_t heap = block ? Read64(block + 0x1470) : 0;
  if (!heap) return 0;
  const uint64_t slots = Read64(heap + 0x1610);
  const uint32_t stride = Read32(heap + 0x161C);
  if (!slots || !stride) return 0;
  return Read64(slots + static_cast<uint64_t>((handle >> 4) & 0xFFFFFF) * stride) & 0x00FFFFFFFFFFFFFFull;
}

uint32_t Guarded2(uintptr_t function, void* a, void* b) {
  __try {
    reinterpret_cast<void (*)(void*, void*)>(function)(a, b);
    return 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return GetExceptionCode();
  }
}

// With g_mutex held.
void Finish(Pending& pending, Stage stage, const std::string& error) {
  pending.ticket.stage = stage;
  pending.ticket.error = error;
  if (pending.late) return;   // counted when it was given up
  if (stage == Stage::kDone) {
    if (++g_facts.made == 1) log::Off(health::part::kMaking, "");
    if (pending.makes) ++g_facts.entities;
  } else {
    ++g_facts.failed;
    if (!g_facts.made) log::Off(health::part::kMaking, error);
  }
}

}  // namespace

namespace {

// One ask: the task type's token is found, the create native called with the cells as the game's own
// scripts fill them (the token last), and the task it hands back held until Step sees it done.
uint32_t Ask(const char* what, uint64_t type, uint64_t native, uint64_t* cells, int count, bool makes, std::string* error) {
  const game_image::Image& image = game_image::Get();
  if (!image.base || image.timestamp != kBuild) {
    *error = std::string("a ") + what + " can only be asked for on Xbox Series 1.0.2.1";
    return 0;
  }
  if (g_leaving.load()) {
    *error = "the director is leaving the game";
    return 0;
  }
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (AsksFull(g_running, GetTickCount64(), kEveryAsk)) {
      *error = "the game is making as much as it is given at once";
      return 0;
    }
  }
  const uint64_t program = CurrentProgram();
  if (!program) {
    *error = "no script program found on any TLS slot of the script thread";
    return 0;
  }
  const uint32_t token = TokenFor(program, type);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_facts.tls_slot = g_slot;
    g_facts.program = program;
    (type == kPedTask ? g_facts.ped_token : g_facts.vehicle_token) = token;
    g_facts.token_program = program;
    ++g_facts.asked;
  }
  if (!token) {
    *error = std::string("this script program has no ") + what + " task type";
    return 0;
  }
  cells[count - 1] = token;
  natives::Args args;
  for (int i = 0; i < count; ++i) args.U(cells[i]);
  const natives::Result result = natives::Call(native, args);
  if (!result.ok) {
    *error = std::string("the native for a ") + what + " is not in this build, or faulted";
    return 0;
  }
  const uint64_t task = result.cells[0];
  if (!Readable(task, 0x40)) {
    *error = std::string("the native for a ") + what + " returned no task";
    return 0;
  }
  Pending pending;
  const uint32_t fault = Guarded2(image.base + kPinRva, pending.holder, reinterpret_cast<void*>(task));
  if (fault) {
    *error = "holding the task faulted";
    log::Line("spawn: the pin faulted with 0x%08X", fault);
    return 0;
  }
  pending.handle = static_cast<uint32_t>(pending.holder[0]);
  if (!pending.handle) {
    *error = "could not hold the task (the pin gave no handle)";
    return 0;
  }
  pending.number = ++g_numbers;
  pending.what = what;
  pending.makes = makes;
  pending.type = type;
  pending.model = makes ? cells[0] : 0;
  pending.ticket.stage = Stage::kRunning;
  pending.given_at = GetTickCount64();
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_running.push_back(pending);
  }
  log::Line("spawn: asked for a %s, 0x%016llX, token %u, task 0x%llX, handle 0x%X", what,
            static_cast<unsigned long long>(makes ? cells[0] : cells[4]), token, static_cast<unsigned long long>(task), pending.handle);
  return pending.number;
}

}  // namespace

uint32_t AskPed(uint64_t model, const natives::Vec3& place, float heading, std::string* error) {
  // The game's own calls: model, position, heading, true, false, true, (unread), a per-call value
  // (0 works), -15793149, true, two cells (0 work), the type's token.
  uint64_t cells[14] = {model, 0, 0, 0, 1, 0, 1, 0, 0, static_cast<uint32_t>(-15793149), 1, 0, 0, 0};
  std::memcpy(&cells[1], &place, 16);
  std::memcpy(&cells[3], &heading, 4);
  return Ask("ped", kPedTask, kCreatePed, cells, 14, true, error);
}

uint32_t AskVehicle(uint64_t model, const natives::Vec3& place, float heading, std::string* error) {
  // A 96-byte block, then a cancel token (0) and the type's token (ViceHook's spawn.cpp, as Kerosene
  // calls it): the model at +0x00, -1 at +0x1C, the position at +0x20, the heading at +0x30, the
  // flags 0x10100 at +0x38, -1.0f at +0x54. Kerosene found that a kit's hash at +0x08 leaves the task
  // running for ever: a version is a preset put on the new vehicle (plugin/cars.cpp).
  uint64_t cells[14] = {model, 0, 0, 0xFFFFFFFF00000000ull, 0, 0, 0, 0x10100, 0, 0, 0xBF80000000000000ull, 0, 0, 0};
  std::memcpy(&cells[4], &place, 12);
  std::memcpy(&cells[6], &heading, 4);
  return Ask("vehicle", kVehicleTask, kCreateVehicle, cells, 14, true, error);
}

uint32_t AskObject(uint64_t model, const natives::Vec3& place, std::string* error) {
  // The game's own calls (Kerosene's src/spawn.cpp object): model, position, false, true, (unread), false, false, 0,
  // the cancel token, the type's token.
  uint64_t cells[11] = {model, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0};
  std::memcpy(&cells[1], &place, 16);
  return Ask("object", kObjectTask, kCreateObject, cells, 11, true, error);
}

uint32_t AskItem(const natives::Entity& ped, uint32_t item, uint32_t count, Fit fit, std::string* error) {
  // The ped, then the 48-byte block the game's scripts fill (Kerosene's src/spawn.cpp giveItemRaw and
  // research/weapons/NOTES.md): an empty guid, the item, the count with -1 above it, the reason
  // "default" in the high half, how it lands; then a cancel token (0) and a task type's token (the
  // vehicle task's is what Kerosene passes: it is only what the task reports as).
  uint64_t landing = 0;
  switch (fit) {
    case Fit::kKeep: landing = 0; break;
    case Fit::kSwapRemove: landing = 1ull | (2ull << 32); break;
    case Fit::kStore: landing = 2; break;
  }
  uint64_t cells[10] = {ped.a, ped.b, 0, 0, item, static_cast<uint64_t>(count) | (0xFFFFFFFFull << 32),
                        0xE4DF46D5ull << 32, landing, 0, 0};
  return Ask("item", kVehicleTask, kGiveItem, cells, 10, false, error);
}

// No more asks are taken until one has ended and its ticket was taken with `take`.
bool Busy() {
  if (studio_lights::HoldsTheRest()) return true;
  std::lock_guard<std::mutex> lock(g_mutex);
  return AsksFull(g_running, GetTickCount64(), kEveryAsk);
}

bool BusyForWorn() {
  if (studio_lights::HoldsTheRest()) return true;
  std::lock_guard<std::mutex> lock(g_mutex);
  return AsksFull(g_running, GetTickCount64(), kWornAsked);
}

namespace {

// What nobody wants, out of the game. On the script thread, without the lock.
void TakeOut(const Pending& pending) {
  natives::Entity entity = pending.ticket.entity;
  if (!game::Exists(entity)) return;
  if (pending.type == kPedTask) game::DeletePed(&entity);
  else if (pending.type == kObjectTask) game::DeleteObject(&entity);
  // One the person has got into meanwhile is theirs: the game would make it again.
  else if (!(game::VehicleOf(game::Player()) == entity)) game::DeleteVehicle(&entity);
}

// A vehicle nobody wants, in the frame it came (core/made_ask.h). On the script thread, without the lock.
void PutAway(const Pending& pending) {
  const natives::Entity& entity = pending.ticket.entity;
  if (!game::Exists(entity)) return;
  game::Freeze(entity, true);
  game::Collides(entity, false);
  game::Show(entity, false);
}

// One ask's frame, on the script thread with g_mutex held.
void StepOne(Pending& pending) {
  if (pending.ticket.stage != Stage::kRunning) {
    ++pending.unread;
    return;
  }
  ++pending.ticket.frames;
  const uint64_t at = Resolve(pending.handle);
  uint64_t q[8] = {};
  if (at >= 0x10000 && kinhook::memory::ReadSafe(at, q, sizeof(q))) {
    const uint32_t state = static_cast<uint32_t>((q[2] >> 16) & 0xFF);
    if (state >= 5 && !pending.makes) {
      Guarded2(game_image::Get().base + kUnpinRva, pending.holder, nullptr);
      log::Line("spawn: the item's task ended in state %u after %d frames", state, pending.ticket.frames);
      if (state == 5) Finish(pending, Stage::kDone, "");
      else Finish(pending, Stage::kFailed, "the game did not give it (the task ended in state " + std::to_string(state) + ")");
      return;
    }
    if (state == 5) {
      const uint64_t refused = q[4];
      const natives::Entity entity{q[5], q[6]};
      // Only now: letting go of a task that still runs corrupted the heap in ViceHook's tests.
      Guarded2(game_image::Get().base + kUnpinRva, pending.holder, nullptr);
      if (refused) {
        log::Line("spawn: the game refused the %s (0x%llX) after %d frames", pending.what,
                  static_cast<unsigned long long>(refused), pending.ticket.frames);
        Finish(pending, Stage::kFailed, "the game refused it (is the model's name right?)");
      } else if (!entity.valid()) {
        Finish(pending, Stage::kFailed, "the task finished with nothing made");
      } else {
        pending.ticket.entity = entity;
        log::Line("spawn: the %s is there after %d frames (%llX:%llX)", pending.what, pending.ticket.frames,
                  static_cast<unsigned long long>(entity.a), static_cast<unsigned long long>(entity.b));
        Finish(pending, Stage::kDone, "");
      }
      return;
    }
  }
  if (!pending.late && pending.ticket.frames >= kMaxFrames) {
    log::Line("spawn: the task still runs after %d frames: left held", kMaxFrames);
    ++g_facts.left_pinned;
    if (g_late.size() < kMostLate) {
      g_late.push_back(pending);
      g_late.back().late = true;
      pending.ticket.late = pending.number;
    }
    Finish(pending, Stage::kFailed, "the game did not finish making it");
  }
}

}  // namespace

void Step() {
  std::vector<Pending> out, came;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    // The late ones first: one given up in this frame joins them for the next.
    for (Pending& pending : g_late) StepOne(pending);
    for (Pending& pending : g_running) StepOne(pending);
    // An ended ask whose asker went away (its ticket never taken) holds no place for long, and what it made goes.
    const auto look = [&out, &came](std::vector<Pending>& asks, bool nobody) {
      for (size_t i = 0; i < asks.size();) {
        const Pending& one = asks[i];
        if (one.type == kVehicleTask && ToPutAway(one.ticket.entity.valid(), one.unread, nobody)) came.push_back(one);
        const AskEnd end = EndOfAsk(one.ticket.stage == Stage::kRunning, one.ticket.entity.valid(), one.unread, nobody);
        if (end == AskEnd::kRuns || end == AskEnd::kWaits) {
          ++i;
          continue;
        }
        log::Line("spawn: ask %u for a %s ended %d frames ago and nobody took it: %s", one.number, one.what, one.unread,
                  end == AskEnd::kTakenOut ? "taken out of the game" : "let go");
        if (end == AskEnd::kTakenOut) out.push_back(one);
        asks.erase(asks.begin() + static_cast<ptrdiff_t>(i));
      }
    };
    look(g_running, g_leaving.load());
    look(g_late, true);
  }
  for (const Pending& one : came) PutAway(one);
  for (const Pending& one : out) TakeOut(one);
}

void TakeNoMore() { g_leaving.store(true); }

void LeaveNow(std::vector<LeftEntity>* left, uint32_t most_ms) {
  TakeNoMore();
  constexpr double kScriptsStandMs = 1000;   // no tick for this long: nothing ends or goes while that lasts
  const ULONGLONG until = GetTickCount64() + most_ms;
  while (InFlight() > 0 && GetTickCount64() < until) {
    const script_tick::State tick = script_tick::Get();
    if (!tick.hooked || tick.age_ms < 0 || tick.age_ms > kScriptsStandMs) break;
    Sleep(20);
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  size_t made = 0, unmade = 0;
  for (const std::vector<Pending>* asks : {&g_running, &g_late}) {
    for (const Pending& one : *asks) {
      if (one.ticket.stage == Stage::kRunning) ++unmade;
      if (!one.ticket.entity.valid()) continue;
      LeftEntity entity;
      entity.vehicle = one.type == kVehicleTask;
      entity.object = one.type == kObjectTask;
      entity.a = one.ticket.entity.a;
      entity.b = one.ticket.entity.b;
      entity.model = one.model;
      left->push_back(entity);
      ++made;
    }
  }
  if (made + unmade > 0) {
    log::Line("spawn: %zu made and not taken out (for the next plugin), %zu the game is still making", made, unmade);
  }
}

size_t InFlight() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_running.size();
}

std::vector<natives::Entity> Unclaimed() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<natives::Entity> out;
  for (const std::vector<Pending>* asks : {&g_running, &g_late}) {
    for (const Pending& pending : *asks) {
      if (pending.ticket.stage == Stage::kDone && pending.ticket.entity.valid()) out.push_back(pending.ticket.entity);
    }
  }
  return out;
}

bool StillAtIt(uint32_t late) {
  std::lock_guard<std::mutex> lock(g_mutex);
  return std::any_of(g_late.begin(), g_late.end(), [late](const Pending& one) { return one.number == late; });
}

Ticket Look(uint32_t ticket, bool take) {
  std::lock_guard<std::mutex> lock(g_mutex);
  // On the way out there is nobody to take anything: what comes is Step's to take out.
  if (!ticket || g_leaving.load()) return Ticket{};
  for (size_t i = 0; i < g_running.size(); ++i) {
    if (g_running[i].number != ticket) continue;
    Ticket out = g_running[i].ticket;
    if (take && out.stage != Stage::kRunning) g_running.erase(g_running.begin() + static_cast<ptrdiff_t>(i));
    return out;
  }
  return Ticket{};
}

Facts Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_facts;
}

health::Part Health() {
  const Facts facts = Get();
  health::Part part{health::part::kMaking, facts.made ? health::Is::Works : facts.failed ? health::Is::Off : health::Is::NotTried};
  if (game_image::Get().timestamp != kBuild) {
    part.is = health::Is::Off;
    part.why = "it is only known on the game's build 1.0.2.1";
  } else if (facts.asked) {
    part.why = std::to_string(facts.asked) + " asked for, " + std::to_string(facts.made) + " made, " + std::to_string(facts.failed) + " failed";
    if (part.is == health::Is::Off) part.why += ": " + log::WhyOff(part.name);
    if (facts.left_pinned) part.why += ", " + std::to_string(facts.left_pinned) + " never answered";
  }
  part.routines = {{"hold task", static_cast<uint32_t>(kPinRva)}, {"let task go", static_cast<uint32_t>(kUnpinRva)}};
  return part;
}

}  // namespace gta6d::spawn
