#include "plugin/vehicles.h"

#include <windows.h>

#include <cmath>
#include <map>
#include <mutex>

#include "core/model_key.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"

namespace gta6d::vehicles {
namespace {

using natives::Args;
using natives::Call;

constexpr uint64_t kSetEntityAsMissionEntity = 0xF7D1A79123E63D77ull;
constexpr uint64_t kSetEntityInvincible = 0x3BD903475A3C78C9ull;
constexpr uint64_t kSetVehicleOnGroundProperly = 0xFE1F80AD8D9CCCDAull;
constexpr uint64_t kSetVehicleEngineOn = 0x3465D18749B305EBull;
constexpr uint64_t kApplyVehiclePresetByHash = 0x6641A3E95C5A9BCFull;   // (vehicle, preset): Kerosene's vehpresets.cpp
constexpr uint64_t kSetVehicleHandbrake = 0x3B1668EF6E41AE51ull;
constexpr uint64_t kGetModelDimensions = 0x2FAB58182347222Aull;         // (model's key, min*, max*): Kerosene's spooner.cpp
constexpr uint64_t kGetEntityRotation = 0x3CD34B701F635079ull;
constexpr uint64_t kSetEntityRotation = 0x0121BBE16337CEB2ull;

// A vehicle is put this far over its mark and let down: its origin is somewhere between its floor
// and its roof, which no native says. Where it comes to rest is then its `lift`.
constexpr float kDropFrom = 1.0f;
constexpr float kDropAgain = 0.15f;   // over where it rested before, once that is known
// A drop went wrong when the vehicle came to rest further than this from its mark along the ground
// (it slid off something), leaning more than this (it lies on its side: seen 2026-12-15 with one
// made where a parked car stood), or at a height its model cannot rest at. It is then stood on its
// mark exactly, upright, whatever is there.
constexpr float kSlid = 0.3f;
constexpr float kLeaning = 0.35f;     // radians
constexpr float kRestGuess = 0.6f;    // an origin's height over the ground when nothing says it
// Frames it is left to the game's physics before it is held: it has landed on its wheels and stopped
// rocking by then (measured in the game).
constexpr int kSettleFrames = 45;
// A vehicle made less than this many frames ago is not taken out yet: the game goes on setting a new
// one up for a while (the sibling game crashed on vehicles removed within half a second).
constexpr int kMatureFrames = 60;
// A vehicle whose mark changes (it is dragged in the picture: a new mark every frame) is carried to
// each mark held, at the height it rests at, and let down only when the mark has stood still for this
// many frames. Let down at every mark, it was thrown about by its own moves and came to rest a
// third of a metre off the last one (2026-12-15).
constexpr int kDropAfter = 10;

struct Ask {
  std::string model;
  uint32_t preset = 0;
  float mark[3] = {};
  float heading = 0;
  uint64_t tag = 0;
};

struct Kept {
  Vehicle vehicle;
  int made_at = 0;        // the frame it came
  int put_at = -1;        // the frame it was last put over its mark; -1 once it is held
  int drop_at = -1;       // the frame it is to be let down at, while it is carried; -1 otherwise
  bool leave = false;     // to be taken out once it is old enough
};

std::mutex g_mutex;           // everything below
std::vector<Kept> g_fleet;
std::vector<Ask> g_asks;      // the first one is the game's to make next
uint32_t g_ticket = 0;        // the game is making the first ask
Making g_making;
std::map<uint64_t, std::string> g_failures;   // by tag: why its last ask made nothing
std::vector<VehicleKind> g_kinds;             // set once, in Init
uint64_t g_ids = 0;
int g_frame = 0;

// Upright and turned to its heading, with its origin `over` its mark.
void Stand(const Vehicle& vehicle, float over) {
  const float place[3] = {vehicle.mark[0], vehicle.mark[1] + over, vehicle.mark[2]};
  // The game's rotation: about x, about y, and the heading about its up axis, z.
  natives::Vec3 turn;
  turn.z = vehicle.heading;
  Call(kSetEntityRotation, Args().E(vehicle.entity).V(turn).I(2).B(true));
  game::PutOrigin(vehicle.entity, place, vehicle.heading);
}

void Drop(Kept* kept) {
  Vehicle& vehicle = kept->vehicle;
  const float rest = vehicle.lift > 0 ? vehicle.lift : vehicle.floor;
  game::Freeze(vehicle.entity, false);
  Stand(vehicle, rest > 0 ? rest + kDropAgain : kDropFrom);
  Call(kSetVehicleHandbrake, Args().E(vehicle.entity).B(true));
  Call(kSetVehicleOnGroundProperly, Args().E(vehicle.entity).B(false).I(0).B(false));
  vehicle.settled = false;
  kept->put_at = g_frame;
  kept->drop_at = -1;
}

// Carried to its mark: held there at the height it rests at, to be let down when the mark stays.
void Carry(Kept* kept) {
  Vehicle& vehicle = kept->vehicle;
  const float rest = vehicle.lift > 0 ? vehicle.lift : vehicle.floor;
  if (!(rest > 0)) {
    Drop(kept);   // nothing says where its origin rests: only a drop finds out
    return;
  }
  game::Freeze(vehicle.entity, true);
  Stand(vehicle, rest);
  vehicle.settled = false;
  kept->put_at = -1;
  kept->drop_at = g_frame + kDropAfter;
}

// The drop is over: held where it came to rest, or stood on its mark when the drop went wrong.
void Hold(Kept* kept) {
  Vehicle& vehicle = kept->vehicle;
  const natives::Vec3 turn = Call(kGetEntityRotation, Args().E(vehicle.entity).I(2)).Vector();
  const float along = std::hypot(vehicle.position[0] - vehicle.mark[0], vehicle.position[2] - vehicle.mark[2]);
  const float lift = vehicle.position[1] - vehicle.mark[1];
  const bool leaning = !(std::fabs(turn.x) < kLeaning && std::fabs(turn.y) < kLeaning);
  const bool height_wrong = vehicle.floor > 0 ? std::fabs(lift - vehicle.floor) > 0.5f : !(lift > 0.0f && lift < 2.5f);
  if (leaning || along > kSlid || height_wrong) {
    const float rest = vehicle.lift > 0 ? vehicle.lift : vehicle.floor > 0 ? vehicle.floor : kRestGuess;
    log::Line("vehicles: vehicle %llu did not land on its mark (%.2f m off, %.2f m up, leaning %.2f %.2f): stood there",
              static_cast<unsigned long long>(vehicle.id), along, lift, turn.x, turn.y);
    game::Freeze(vehicle.entity, true);
    Stand(vehicle, rest);
    vehicle.landed = false;
  } else {
    vehicle.lift = lift;
    vehicle.landed = true;
    game::Freeze(vehicle.entity, true);
    if (along > 0.02f) {
      // Back over its mark, at the height and with the lean it came to rest with.
      const float place[3] = {vehicle.mark[0], vehicle.position[1], vehicle.mark[2]};
      game::PutOrigin(vehicle.entity, place, vehicle.heading);
    }
  }
  vehicle.settled = true;
  kept->put_at = -1;
}

// The model's box around its origin, in metres; false when the game gives nothing usable.
bool Dimensions(uint64_t model, float* length, float* width, float* floor) {
  alignas(16) float low[8] = {}, high[8] = {};
  const natives::Result result = Call(kGetModelDimensions, Args().U(model).U(reinterpret_cast<uint64_t>(low)).U(reinterpret_cast<uint64_t>(high)));
  // The game's axes: x across, y along, z up.
  const float w = high[0] - low[0], l = high[1] - low[1], h = high[2] - low[2];
  const auto usable = [](float v) { return std::isfinite(v) && v > 0.05f && v < 100.0f; };
  if (!result.ok || !usable(w) || !usable(l) || !usable(h)) return false;
  *length = l;
  *width = w;
  *floor = -low[2];
  return true;
}

void Done(bool failed, const std::string& note, uint64_t tag) {
  g_making.failed = failed;
  g_making.note = note;
  g_making.tag = tag;
  ++g_making.serial;
  if (!failed) return;
  if (tag) g_failures[tag] = note.empty() ? std::string("the game made none") : note;
  log::Line("vehicles: no vehicle: %s", note.c_str());
}

// The list as it came inside the plugin's file (src/ui/assets.rc).
std::string_view PackedList() {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&PackedList), &own)) {
    return {};
  }
  const HRSRC found = FindResourceW(own, L"VEHICLES", MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return {};
  return std::string_view(static_cast<const char*>(bytes), SizeofResource(own, found));
}

void Step(float) {
  std::lock_guard<std::mutex> lock(g_mutex);
  ++g_frame;

  if (g_ticket) {
    const spawn::Ticket ticket = spawn::Look(g_ticket, true);
    if (ticket.stage != spawn::Stage::kRunning) {
      g_ticket = 0;
      const Ask ask = g_asks.empty() ? Ask{} : g_asks.front();
      if (!g_asks.empty()) g_asks.erase(g_asks.begin());
      if (ticket.stage != spawn::Stage::kDone) {
        Done(true, ticket.stage == spawn::Stage::kNone ? "the ask was lost" : ticket.error, ask.tag);
      } else {
        const natives::Entity entity = ticket.entity;
        Call(kSetEntityAsMissionEntity, Args().E(entity).B(true).B(true));
        Call(kSetEntityInvincible, Args().E(entity).B(true));
        Call(kSetVehicleEngineOn, Args().E(entity).B(false).B(true).B(true));
        // A version is a preset, and a preset changes the kit, which only a new vehicle takes
        // (Kerosene's research/vehicles/NOTES.md): put on before anything else.
        if (ask.preset) Call(kApplyVehiclePresetByHash, Args().E(entity).U(ask.preset));
        Kept kept;
        kept.vehicle.id = ++g_ids;
        kept.vehicle.tag = ask.tag;
        kept.vehicle.model = ask.model;
        kept.vehicle.preset = ask.preset;
        kept.vehicle.entity = entity;
        kept.vehicle.heading = ask.heading;
        for (int i = 0; i < 3; ++i) kept.vehicle.mark[i] = kept.vehicle.position[i] = ask.mark[i];
        kept.vehicle.there = true;
        kept.made_at = g_frame;
        float length = 0, width = 0, floor = 0;
        if (Dimensions(ModelKey(ask.model), &length, &width, &floor)) {
          kept.vehicle.length = length;
          kept.vehicle.width = width;
          if (floor > 0.05f && floor < 5.0f) kept.vehicle.floor = floor;
        }
        Drop(&kept);
        g_fleet.push_back(kept);
        Done(false, "", ask.tag);
        log::Line("vehicles: %s is vehicle %llu (made in %d frames; %.2f m long, %.2f m wide, its origin %.2f m over its floor)",
                  ask.model.c_str(), static_cast<unsigned long long>(kept.vehicle.id), ticket.frames, kept.vehicle.length,
                  kept.vehicle.width, kept.vehicle.floor);
      }
    }
  } else if (!g_asks.empty() && !spawn::Busy()) {
    const Ask& ask = g_asks.front();
    // Made a little over its mark: one made in the ground is thrown out of it.
    const float place[3] = {ask.mark[0], ask.mark[1] + kDropFrom, ask.mark[2]};
    std::string error;
    g_ticket = spawn::AskVehicle(ModelKey(ask.model), game::ToGame(place), ask.heading, &error);
    if (!g_ticket) {
      const uint64_t tag = ask.tag;
      g_asks.erase(g_asks.begin());
      Done(true, error, tag);
    }
  }

  for (size_t i = 0; i < g_fleet.size();) {
    Kept& kept = g_fleet[i];
    Vehicle& vehicle = kept.vehicle;
    if (kept.leave && g_frame - kept.made_at >= kMatureFrames) {
      natives::Entity entity = vehicle.entity;
      if (game::Exists(entity)) game::DeleteVehicle(&entity);
      log::Line("vehicles: vehicle %llu is out of the game", static_cast<unsigned long long>(vehicle.id));
      g_fleet.erase(g_fleet.begin() + static_cast<ptrdiff_t>(i));
      continue;
    }
    ++i;
    if (g_frame % 30 == 0) vehicle.there = game::Exists(vehicle.entity);
    if (!vehicle.there) continue;
    float at[3];
    if (game::Where(vehicle.entity, at, nullptr)) {
      for (int k = 0; k < 3; ++k) vehicle.position[k] = at[k];
    }
    if (kept.drop_at >= 0 && g_frame >= kept.drop_at) Drop(&kept);
    if (kept.put_at >= 0 && g_frame - kept.put_at >= kSettleFrames) Hold(&kept);
  }
  g_making.waiting = g_asks.size();
  g_making.can = true;
}

}  // namespace

void Init() {
  g_kinds = ParseVehicleList(PackedList());
  const std::vector<VehicleModelSize> sizes = ParseVehicleSizes(PackedList());
  KnowVehicleSizes(sizes);
  log::Line("vehicles: %zu kinds listed, %zu models with their sizes", g_kinds.size(), sizes.size());
  script_tick::AddFrame(&Step);
}

const std::vector<VehicleKind>& Kinds() { return g_kinds; }

bool Make(const std::string& model, uint32_t preset, const float mark[3], float heading, uint64_t tag, std::string* error) {
  if (model.empty()) {
    *error = "which model?";
    return false;
  }
  if (!script_tick::Get().hooked) {
    *error = "the director is not on the game's script thread";
    return false;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  Ask ask;
  ask.model = model;
  ask.preset = preset;
  for (int i = 0; i < 3; ++i) ask.mark[i] = mark[i];
  ask.heading = heading;
  ask.tag = tag;
  g_failures.erase(tag);
  g_asks.push_back(ask);
  g_making.waiting = g_asks.size();
  return true;
}

Making State() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_making;
}

std::vector<Vehicle> List() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<Vehicle> out;
  for (const Kept& kept : g_fleet) {
    if (!kept.leave) out.push_back(kept.vehicle);
  }
  return out;
}

bool Find(uint64_t id, Vehicle* out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.id == id && !kept.leave) {
      *out = kept.vehicle;
      return true;
    }
  }
  return false;
}

bool Owns(const natives::Entity& entity) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.entity.a == entity.a && kept.vehicle.entity.b == entity.b) return true;
  }
  return false;
}

bool Move(uint64_t id, const float mark[3], float heading) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    for (int i = 0; i < 3; ++i) kept.vehicle.mark[i] = mark[i];
    kept.vehicle.heading = heading;
    kept.vehicle.settled = false;
    const uint64_t which = id;
    script_tick::Post([which] {
      std::lock_guard<std::mutex> inner(g_mutex);
      for (Kept& one : g_fleet) {
        if (one.vehicle.id == which && !one.leave && one.vehicle.there) Carry(&one);
      }
    });
    return true;
  }
  return false;
}

bool SetVisible(uint64_t id, bool visible) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    if (kept.vehicle.visible != visible) {
      kept.vehicle.visible = visible;
      const natives::Entity entity = kept.vehicle.entity;
      script_tick::Post([entity, visible] { game::Show(entity, visible); });
    }
    return true;
  }
  return false;
}

bool Size(const std::string& model, float* length, float* width, float* floor, std::string* error) {
  bool known = false;
  const uint64_t key = ModelKey(model);
  if (!script_tick::Run([&] { known = Dimensions(key, length, width, floor); }, 2000, error)) return false;
  if (!known) *error = "the game has no box for this model";
  return known;
}

bool Failed(uint64_t tag, std::string* note) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto found = g_failures.find(tag);
  if (found == g_failures.end()) return false;
  if (note) *note = found->second;
  return true;
}

bool SetEngine(uint64_t id, bool on) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    if (kept.vehicle.engine != on) {
      kept.vehicle.engine = on;
      const natives::Entity entity = kept.vehicle.entity;
      script_tick::Post([entity, on] { Call(kSetVehicleEngineOn, Args().E(entity).B(on).B(true).B(true)); });
    }
    return true;
  }
  return false;
}

bool Remove(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    kept.leave = true;
    return true;
  }
  return false;
}

bool Forget(uint64_t tag) {
  std::lock_guard<std::mutex> lock(g_mutex);
  // Not the first while the game is making it: that one comes, and is the asker's to remove.
  for (size_t i = g_ticket ? 1 : 0; i < g_asks.size(); ++i) {
    if (g_asks[i].tag != tag) continue;
    g_asks.erase(g_asks.begin() + static_cast<ptrdiff_t>(i));
    return true;
  }
  return false;
}

void RemoveAllNow() {
  std::string error;
  const bool ran = script_tick::Run(
      [] {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (Kept& kept : g_fleet) {
          natives::Entity entity = kept.vehicle.entity;
          if (game::Exists(entity)) game::DeleteVehicle(&entity);
        }
        if (!g_fleet.empty()) log::Line("vehicles: %zu vehicles taken out of the game", g_fleet.size());
        g_fleet.clear();
        g_asks.erase(g_asks.begin() + (g_ticket && !g_asks.empty() ? 1 : 0), g_asks.end());
      },
      3000, &error);
  if (!ran) log::Line("vehicles: the vehicles stay in the game: %s", error.c_str());
}

}  // namespace gta6d::vehicles
