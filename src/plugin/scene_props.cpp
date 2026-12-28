#include "plugin/scene_props.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <set>

#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"

namespace gta6d::scene_props {
namespace {

constexpr uint64_t kSetEntityAsMissionEntity = 0xF7D1A79123E63D77ull;   // (entity, true, true), as for a person or a vehicle
constexpr uint64_t kGetModelDimensions = 0x2FAB58182347222Aull;         // (model, low*, high*): plugin/vehicles.cpp
constexpr float kRadians = 0.0174532925f;

// Two at a time: the film's people and vehicles are asked for through the same few places.
constexpr size_t kAtOnce = 2;
// One the game would not make is asked for again after this long, a few times: it may have been short of memory. After
// that only once its model or its place is another.
constexpr ULONGLONG kAskAgainAfter = 5000;
constexpr int kMostAsks = 3;
// Whether the game still has each is looked at this often.
constexpr ULONGLONG kLookEvery = 500;
constexpr size_t kMostBoxes = 4096;

struct Made {
  Want want;
  uint32_t ticket = 0;       // the ask while the game makes it
  natives::Entity object;
  bool put = false;          // stands where `want` says, as far as it was told
  bool solid = true;         // as the game was told
  int asks = 0;              // failed in a row
  int lost = 0;              // times the game took it away
  ULONGLONG failed_at = 0;
  ULONGLONG looked_at = 0;
  std::string why;
};

struct Box {
  bool known = false;   // asked for already
  bool usable = false;
  PropBox box;
};

std::mutex g_mutex;   // the editor and the commands read from other threads
std::map<int, Made> g_made;
std::map<uint64_t, Box> g_boxes;
std::vector<uint32_t> g_orphans;   // asks no longer wanted: what they make goes at once
int g_in_hand = 0;                 // the item the editor carries or moves

std::string_view PackedList() {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&PackedList), &own)) {
    return {};
  }
  const HRSRC found = FindResourceW(own, L"PROPS", MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return {};
  return std::string_view(static_cast<const char*>(bytes), SizeofResource(own, found));
}

// The game's box of a model, asked for once. On the script thread, with the lock held.
const Box& Measured(uint64_t model) {
  Box& box = g_boxes[model];
  if (box.known) return box;
  box.known = true;
  alignas(16) float low[8] = {}, high[8] = {};
  const natives::Result result = natives::Call(
      kGetModelDimensions,
      natives::Args().U(model).U(reinterpret_cast<uint64_t>(low)).U(reinterpret_cast<uint64_t>(high)));
  for (int i = 0; i < 3; ++i) {
    box.box.low[i] = low[i];
    box.box.high[i] = high[i];
  }
  box.usable = result.ok && UsableBox(box.box);
  return box;
}

void Delete(Made& made) {
  if (made.object.valid() && game::Exists(made.object)) game::DeleteObject(&made.object);
  made.object = natives::Entity{};
  if (made.ticket) g_orphans.push_back(made.ticket);
  made.ticket = 0;
  made.put = false;
}

bool SamePlace(const Want& a, const Want& b) {
  for (int i = 0; i < 3; ++i) {
    if (a.position[i] != b.position[i]) return false;
  }
  return a.heading == b.heading && a.tilt[0] == b.tilt[0] && a.tilt[1] == b.tilt[1];
}

// Its foot where the film has it, turned and tilted, held there.
void Put(Made& made) {
  const Want& want = made.want;
  const Box& box = Measured(want.model);
  float origin[3] = {want.position[0], want.position[1], want.position[2]};
  if (box.usable) origin[1] += FootBelowOrigin(box.box, want.tilt);
  const float turn[3] = {want.tilt[0] * kRadians, want.tilt[1] * kRadians, want.heading * kRadians};
  game::PutOrigin(made.object, origin, turn[2]);
  game::SetTurn(made.object, turn);
  game::Freeze(made.object, true);
  made.put = true;
}

void Ask(Made& made, ULONGLONG now) {
  if (made.want.model == 0) {
    made.why = "it has no model";
    return;
  }
  if (made.asks >= kMostAsks || (made.failed_at && now - made.failed_at < kAskAgainAfter)) return;
  if (spawn::Busy() || spawn::InFlight() >= kAtOnce) return;
  std::string error;
  made.ticket = spawn::AskObject(made.want.model, game::ToGame(made.want.position), &error);
  if (made.ticket) return;
  made.failed_at = now;
  ++made.asks;
  made.why = error;
  log::Line("scene props: %s not asked for: %s", made.want.name.c_str(), error.c_str());
}

void TakeTicket(Made& made, ULONGLONG now) {
  const spawn::Ticket ticket = spawn::Look(made.ticket, false);
  if (ticket.stage == spawn::Stage::kRunning) return;
  spawn::Look(made.ticket, true);
  made.ticket = 0;
  if (ticket.stage != spawn::Stage::kDone || !ticket.entity.valid()) {
    made.failed_at = now;
    ++made.asks;
    made.why = ticket.error.empty() ? "the game did not make it" : ticket.error;
    log::Line("scene props: %s not made: %s", made.want.name.c_str(), made.why.c_str());
    return;
  }
  made.object = ticket.entity;
  made.why.clear();
  made.asks = 0;
  made.failed_at = 0;
  made.looked_at = now;
  made.put = false;
  // The film's, or the game may clear it away with the street's things.
  natives::Call(kSetEntityAsMissionEntity, natives::Args().E(made.object).B(true).B(true));
  made.solid = made.want.solid;
  game::Collides(made.object, made.solid);
  // Asked for before its model was loaded, the size may not have been there to give: Put asks again.
  if (Box& box = g_boxes[made.want.model]; !box.usable) box.known = false;
}

void StepOne(Made& made, ULONGLONG now) {
  if (made.object.valid() && now - made.looked_at >= kLookEvery) {
    made.looked_at = now;
    if (!game::Exists(made.object)) {
      made.object = natives::Entity{};
      made.put = false;
      made.failed_at = now;
      ++made.lost;
      log::Line("scene props: the game took %s away (%d)", made.want.name.c_str(), made.lost);
    }
  }
  if (made.ticket) TakeTicket(made, now);
  if (!made.object.valid()) {
    if (!made.ticket) Ask(made, now);
    return;
  }
  if (made.solid != made.want.solid) {
    made.solid = made.want.solid;
    game::Collides(made.object, made.solid);
  }
  if (!made.put) Put(made);
}

std::string Text(const std::string& text) {
  std::string out;
  for (const char c : text) {
    if (c == '"' || c == '\\') out += '\\';
    if (static_cast<unsigned char>(c) >= 32) out += c;
  }
  return out;
}

}  // namespace

void Keep(const std::vector<Want>& wants) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (auto& [model, box] : g_boxes) {
    if (!box.known) Measured(model);
  }
  const ULONGLONG now = GetTickCount64();
  std::set<int> wanted;
  for (const Want& want : wants) {
    wanted.insert(want.item);
    Made& made = g_made[want.item];
    if (made.want.model != want.model) {
      Delete(made);
      made = Made{};
    } else if (!SamePlace(made.want, want)) {
      made.put = false;
      made.asks = 0;
    }
    made.want = want;
    StepOne(made, now);
  }
  for (auto it = g_made.begin(); it != g_made.end();) {
    if (wanted.count(it->first)) {
      ++it;
      continue;
    }
    Delete(it->second);
    it = g_made.erase(it);
  }
  for (size_t i = 0; i < g_orphans.size();) {
    const spawn::Ticket ticket = spawn::Look(g_orphans[i], false);
    if (ticket.stage == spawn::Stage::kRunning) {
      ++i;
      continue;
    }
    spawn::Look(g_orphans[i], true);
    natives::Entity made = ticket.entity;
    if (made.valid() && game::Exists(made)) game::DeleteObject(&made);
    g_orphans.erase(g_orphans.begin() + static_cast<ptrdiff_t>(i));
  }
}

Status Of(int item) {
  std::lock_guard<std::mutex> lock(g_mutex);
  Status status;
  const auto found = g_made.find(item);
  if (found == g_made.end()) return status;
  const Made& made = found->second;
  status.there = made.object.valid();
  status.why = status.there ? std::string() : made.why;
  status.making = !status.there && made.want.model != 0 && made.asks < kMostAsks;
  return status;
}

bool AnyToCome() {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const auto& [item, made] : g_made) {
    if (!made.object.valid() && made.want.model != 0 && made.asks < kMostAsks) return true;
  }
  return false;
}

void AskAgain(int item) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto found = g_made.find(item);
  if (found == g_made.end()) return;
  found->second.asks = 0;
  found->second.failed_at = 0;
}

void SetInHand(int item) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_in_hand = item;
}

bool InHand(const natives::Entity& object) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto found = g_in_hand ? g_made.find(g_in_hand) : g_made.end();
  return found != g_made.end() && object.valid() && found->second.object.a == object.a && found->second.object.b == object.b;
}

int ItemOf(const natives::Entity& object) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const auto& [item, made] : g_made) {
    if (object.valid() && made.object.a == object.a && made.object.b == object.b) return item;
  }
  return 0;
}

PropListPtr Offered() {
  static const PropListPtr list = std::make_shared<const PropList>(ReadPropList(PackedList()));
  return list;
}

bool BoxOf(uint64_t model, PropBox* box) {
  if (model == 0) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_boxes.size() >= kMostBoxes && !g_boxes.count(model)) return false;
  const Box& known = g_boxes[model];
  if (!known.usable) return false;
  *box = known.box;
  return true;
}

std::string State(bool places) {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::string out = "{\"ok\":true,\"props\":[";
  bool first = true;
  for (const auto& [item, made] : g_made) {
    const auto box = g_boxes.find(made.want.model);
    const bool sized = box != g_boxes.end() && box->second.usable;
    char line[1024];
    std::snprintf(line, sizeof line,
                  "%s{\"item\":%d,\"name\":\"%s\",\"model\":\"0x%016llX\",\"there\":%s,\"asking\":%s,\"failed\":%d,\"lost\":%d,"
                  "\"why\":\"%s\",\"solid\":%s,\"foot\":[%.3f,%.3f,%.3f],\"heading\":%.2f,\"tilt\":[%.2f,%.2f],\"size\":[%.3f,%.3f,%.3f],"
                  "\"foot_below_origin\":%.3f",
                  first ? "" : ",", item, Text(made.want.name).c_str(), static_cast<unsigned long long>(made.want.model),
                  made.object.valid() ? "true" : "false", made.ticket ? "true" : "false", made.asks, made.lost,
                  Text(made.why).c_str(), made.solid ? "true" : "false", made.want.position[0], made.want.position[1],
                  made.want.position[2], made.want.heading, made.want.tilt[0], made.want.tilt[1],
                  sized ? box->second.box.high[0] - box->second.box.low[0] : 0.0f,
                  sized ? box->second.box.high[1] - box->second.box.low[1] : 0.0f,
                  sized ? box->second.box.high[2] - box->second.box.low[2] : 0.0f,
                  sized ? FootBelowOrigin(box->second.box, made.want.tilt) : 0.0f);
    out += line;
    float origin[3] = {}, turn[3] = {};
    if (places && made.object.valid() && game::Origin(made.object, origin) && game::Turn(made.object, turn)) {
      std::snprintf(line, sizeof line, ",\"origin\":[%.3f,%.3f,%.3f],\"turn\":[%.2f,%.2f,%.2f]", origin[0], origin[1],
                    origin[2], turn[0] / kRadians, turn[1] / kRadians, turn[2] / kRadians);
      out += line;
    }
    out += "}";
    first = false;
  }
  return out + "],\"orphans\":" + std::to_string(g_orphans.size()) + "}";
}

void RemoveAllNow(std::vector<LeftEntity>* left) {
  std::string error;
  const bool ran = script_tick::Run(
      [] {
        std::lock_guard<std::mutex> lock(g_mutex);
        size_t count = 0;
        for (auto& one : g_made) {
          count += one.second.object.valid() ? 1 : 0;
          Delete(one.second);
        }
        g_made.clear();
        if (count) log::Line("scene props: %zu taken out of the game", count);
      },
      script_tick::kLeavingWaitMs, &error);
  if (ran) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  size_t count = 0;
  for (const auto& one : g_made) {
    if (!one.second.object.valid()) continue;
    LeftEntity entity;
    entity.object = true;
    entity.a = one.second.object.a;
    entity.b = one.second.object.b;
    entity.model = one.second.want.model;
    left->push_back(entity);
    ++count;
  }
  if (count) log::Line("scene props: %zu stay in the game (for the next plugin to take out): %s", count, error.c_str());
}

}  // namespace gta6d::scene_props
