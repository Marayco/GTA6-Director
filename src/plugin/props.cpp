#include "plugin/props.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <set>
#include <vector>

#include "core/made_ask.h"
#include "core/worn_things.h"
#include "plugin/bones.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/pools.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"
#include "plugin/weapon_things.h"

namespace gta6d::props {
namespace {

constexpr uint64_t kAttachEntityToEntity = 0x54F86920946442C7ull;   // Kerosene's spooner.cpp applyAttach
constexpr uint64_t kIsEntityAttached = 0x40A63F48119529C5ull;
constexpr uint64_t kDetachEntity = 0x4071352C9B321629ull;   // (entity, false, false): Kerosene's spooner.cpp
// What plugin/actors.cpp tells a ped it makes: the film's, deaf to the street, standing still.
constexpr uint64_t kSetEntityAsMissionEntity = 0xF7D1A79123E63D77ull;
constexpr uint64_t kSetBlockingOfNonTemporaryEvents = 0x9268240B607556B2ull;
constexpr uint64_t kTaskStandStill = 0x126CE6A66E641EC1ull;
constexpr uint64_t kSetObjectTintIndex = 0xACDB2FCC68E25FFAull;      // (object, int tint)
// A prop the game would not make is asked again only after this long.
constexpr ULONGLONG kAskAgainAfter = 5000;

struct Made {
  Want want;
  uint32_t ticket = 0;          // the ask while the game makes it
  natives::Entity object;
  natives::Entity on;           // the ped it is fastened to
  int bone = -1;                // that ped's bone index for want.bone (0: the ped itself)
  float fastened[6] = {};       // the offset and rotation it was fastened with
  bool grounded = false;        // a floor piece: the ground under its place was looked for
  float ground = 0;             // the height it lies at
  // A floor piece: what the game's frame for the ped's bone 0 (its skeleton's root, a few degrees and centimetres off
  // the ped's own place and heading, and moving with its pose) asks besides: found by where the piece lies.
  float correction[4] = {};     // across, along, up (the ped's axes), turn
  bool seen = true;             // drawn: a new one is
  int settled = 0;              // ticks since it was last fastened: the game moves it in its own time
  ULONGLONG failed_at = 0;
  int failed = 0;               // asks that ended without it, in a row
  uint64_t weapon_model = 0;    // Want::weapon: the model it turned out to be
  int loose = 0;                // ticks it was made and could not be fastened
  natives::Entity looked_on;    // Want::on_body: the owner's ped that was last looked at for one of the game's own,
  bool theirs = false;          // ... and whether it has one
  std::string why;
};

// An owner's stand-in, for what lies on the ground (Want).
struct Stand {
  StandIn asked;
  uint32_t ticket = 0;
  natives::Entity ped;
  bool put = false;             // standing where `asked` says
  ULONGLONG failed_at = 0;
};

std::mutex g_mutex;   // State and RemoveAllNow read from other threads
std::map<int, std::map<std::string, Made>> g_made;
std::map<int, Stand> g_stands;
std::set<int> g_kept;              // owners kept this tick
std::vector<uint32_t> g_orphans;        // asks whose prop is no longer wanted: what they make goes at once
std::vector<uint32_t> g_orphan_peds;    // the same for stand-ins
struct NotMade {
  int times = 0;
  ULONGLONG at = 0;   // the last time
};
std::map<uint64_t, NotMade> g_not_made;     // models of things in a hand the game did not make, for all owners
constexpr ULONGLONG kThingRests = 30000;    // before one it did not make so often is asked for again: the place may have been loading
constexpr int kHandAsks = 3;            // for things in hands, at the same time; what is worn leaves the hands one of them
GoneLately g_gone;                      // what Delete took out

void Delete(Made& made) {
  if (made.want.weapon) weapon_things::TakeOut(&made.object);
  if (made.object.valid() && game::Exists(made.object)) {
    g_gone.Add({made.object.a, made.object.b}, made.want.model, {made.on.a, made.on.b});
    game::DeleteObject(&made.object);
  }
  made.object = natives::Entity{};
  if (made.ticket) g_orphans.push_back(made.ticket);
  made.ticket = 0;
  made.on = natives::Entity{};
  made.bone = -1;
  made.seen = true;
  for (float& one : made.correction) one = 0;
}

// Whether it is drawn when its owner is, or is not, `seen`. Never show bone-attached props before they are
// actually fastened to a valid bone, so failed/pending bone lookups cannot leave objects floating at spawn points.
bool Drawn(const Made& made, bool seen) { return seen && made.want.seen && (made.want.bone.empty() || made.on.valid()); }

bool Same(const natives::Entity& x, const natives::Entity& y) { return x.a == y.a && x.b == y.b; }

// With the lock held.
bool OwnsLocked(const natives::Entity& object) {
  if (!object.valid()) return false;
  for (const auto& owner : g_made) {
    for (const auto& one : owner.second) {
      if (Same(one.second.object, object)) return true;
    }
  }
  return false;
}

// The offset and turn from the ped's origin at which a floor piece lies where it goes (the game's axes: x right,
// y forward, z up, about the ped's heading). False while the ped is not readable.
bool FromThePed(Made& made, const natives::Entity& ped, float fit[6]) {
  const Want& want = made.want;
  if (!made.grounded) {
    // On the ground under its place (the mark's height is where the feet were asked for, not the asphalt's).
    made.ground = want.place[1];
    const float from[3] = {want.place[0], want.place[1] + 1.0f, want.place[2]};
    const float to[3] = {want.place[0], want.place[1] - 1.5f, want.place[2]};
    float hit[3];
    made.grounded = natives::RoomToMake();   // else no line may be begun now: looked for again
    if (made.grounded && game::Probe(from, to, hit, natives::Entity{}, 1)) made.ground = hit[1] + 0.005f;
  }
  float origin[3];
  float heading = 0;
  if (!game::Where(ped, origin, &heading)) return false;
  const float lies[3] = {want.place[0], made.ground, want.place[2]};
  const natives::Vec3 piece = game::ToGame(lies), from = game::ToGame(origin);
  const float dx = piece.x - from.x, dy = piece.y - from.y, dz = piece.z - from.z;
  const float c = std::cos(heading), s = std::sin(heading);
  fit[0] = dx * c + dy * s;
  fit[1] = -dx * s + dy * c;
  fit[2] = dz;
  fit[3] = 0;
  fit[4] = 0;
  fit[5] = want.heading - heading;
  // Where it lies now against where it should: what is off goes into the correction (in the ped's axes), when off by
  // more than can be seen. Read in the game, 2026-12-18: up to 11 cm aside, 15 cm up and 4 degrees without it.
  float at[3];
  float turned = 0;
  if (made.object.valid() && made.on.valid() && made.settled >= 3 && game::Where(made.object, at, &turned)) {
    const natives::Vec3 now = game::ToGame(at);
    const float ex = piece.x - now.x, ey = piece.y - now.y, ez = piece.z - now.z;
    float eh = std::remainder(want.heading - turned, 6.28318531f);
    if (std::fabs(ex) + std::fabs(ey) + std::fabs(ez) > 0.012f || std::fabs(eh) > 0.012f) {
      made.correction[0] += ex * c + ey * s;
      made.correction[1] += -ex * s + ey * c;
      made.correction[2] += ez;
      made.correction[3] += eh;
    }
  }
  for (int i = 0; i < 3; ++i) fit[i] += made.correction[i];
  fit[5] += made.correction[3];
  return true;
}

// Whether the game has fastened the same thing to a ped itself: a person of the film may come with their bag. It goes through all
// of the game's objects, so not in every tick. False where that cannot be read.
bool HasItsOwn(const natives::Entity& ped, uint64_t model) {
  constexpr float kWithinReach = 2.0f;   // metres, as plugin/held_objects.cpp looks
  float place[3];
  std::vector<pools::Near> near_it;
  if (!pools::Fastenings() || !game::Origin(ped, place)) return false;
  if (!pools::Around(pools::Kind::Objects, place, kWithinReach, &near_it, nullptr, 256)) return false;
  return std::any_of(near_it.begin(), near_it.end(), [&](const pools::Near& one) {
    return one.model == model && one.on == ped && !OwnsLocked(one.entity) &&
           !g_gone.Has({one.entity.a, one.entity.b}, model, {ped.a, ped.b});
  });
}

// Whether a thing on the body is to be made for this ped, or to stay: not beside one of the game's own. Looked at before it is
// asked for, once for each ped, and `again`. What is not to be made is waited for by nobody.
bool ToBeMade(Made& made, const natives::Entity& ped, bool again) {
  if (again || !Same(made.looked_on, ped)) {
    made.looked_on = ped;
    made.theirs = HasItsOwn(ped, made.want.model);
    if (made.theirs) log::Line("props: %s not made: the game has given them the same itself", made.want.key.c_str());
  }
  if (!made.theirs) return true;
  Delete(made);
  made.failed = (std::max)(made.failed, kThingAsks);
  return false;
}

// The ask, once the game has answered it: its prop taken (or why not). False while it still runs. Every tick, whether
// the prop can be fastened yet or not: an answer nobody takes holds one of spawn's few places.
bool TakeTicket(Made& made) {
  if (made.object.valid() && !game::Exists(made.object)) {
    made.object = natives::Entity{};
    made.on = natives::Entity{};
    made.seen = true;
  }
  if (!made.ticket) return true;
  const spawn::Ticket ticket = spawn::Look(made.ticket, false);
  if (ticket.stage == spawn::Stage::kRunning) return false;
  spawn::Look(made.ticket, true);
  made.ticket = 0;
  if (ticket.stage != spawn::Stage::kDone || !ticket.entity.valid()) {
    made.failed_at = GetTickCount64();
    ++made.failed;
    if (made.want.weapon) {
      made.failed = kThingAsks;
    } else if (!made.want.bone.empty()) {
      NotMade& not_made = g_not_made[made.want.model];
      ++not_made.times;
      not_made.at = made.failed_at;
    }
    made.why = ticket.error.empty() ? "the game did not make it" : ticket.error;
    log::Line("props: %s not made: %s", made.want.key.c_str(), made.why.c_str());
    return true;
  }
  made.object = ticket.entity;
  made.failed = made.loose = 0;
  g_not_made.erase(made.want.model);
  made.why.clear();
  if (made.want.weapon) {
    weapon_things::AsItComes(made.object);
    made.weapon_model = game::ModelOf(made.object);
    if (made.want.tint > 0 && made.want.tint < 64) {
      natives::Call(kSetObjectTintIndex, natives::Args().E(made.object).I(made.want.tint));
    }
    made.seen = false;
  } else if (!made.want.bone.empty()) {
    game::Show(made.object, false);
    made.seen = false;
  }
  game::Collides(made.object, false);
  return true;
}

void StepOne(Made& made, const natives::Entity& ped) {
  const Want& want = made.want;
  const ULONGLONG now = GetTickCount64();
  if (!TakeTicket(made)) return;
  if (!made.object.valid()) {
    if (made.failed_at && (want.weapon || now - made.failed_at < kAskAgainAfter)) return;
    // What the game did not make for one it does not make for the others in a recorded street either.
    if (const auto times = g_not_made.find(want.model); !want.bone.empty() && times != g_not_made.end() && times->second.times >= kThingAsks) {
      made.failed = (std::max)(made.failed, kThingAsks);
      if (now - times->second.at < kThingRests) return;
    }
    // The film's people and vehicles are asked for through the same few places. What lies on the ground waits until most are
    // free, as what hangs on a body does, but not for those the game is slow to make; what is in a hand takes any: behind a
    // recording's crowd it came ten seconds after the person it belongs to.
    if (want.on_body ? spawn::BusyForWorn() : spawn::Busy() || (want.bone.empty() && spawn::InFlight() >= 2)) return;
    if (!want.bone.empty()) {
      int asked = 0;
      for (const auto& [owner, things] : g_made) {
        for (const auto& [key, one] : things) asked += one.ticket && !one.want.bone.empty() ? 1 : 0;
      }
      if (asked >= (want.on_body ? kHandAsks - 1 : kHandAsks)) return;
    }
    if (want.on_body && !ToBeMade(made, ped, false)) return;
    // Made at the ped, so the game streams it in where it is seen.
    float at[3];
    float heading = 0;
    if (!game::Where(ped, at, &heading)) return;
    std::string error;
    made.ticket = want.weapon ? spawn::AskWeaponThing(want.weapon, 0, game::ToGame(at), &error, want.setup, want.parts)
                              : spawn::AskObject(want.model, game::ToGame(at), &error);
    if (!made.ticket) {
      made.failed_at = now;
      ++made.failed;
      if (want.weapon) made.failed = kThingAsks;
      made.why = error;
      log::Line("props: %s not asked for: %s", want.key.c_str(), error.c_str());
    }
    return;
  }
  float fit[6] = {want.offset[0], want.offset[1], want.offset[2], want.rotation[0], want.rotation[1], want.rotation[2]};
  const bool in_hand = !want.bone.empty();
  ++made.settled;
  if (!Same(made.on, ped)) {
    for (float& one : made.correction) one = 0;   // another ped: its frame is found again
  }
  if (!in_hand && !FromThePed(made, ped, fit)) return;
  // Again when the ped is another, the fit another (a floor piece's as the ped moves or turns), or the game let it go.
  bool fresh = !Same(made.on, ped) || made.bone < 0;
  for (int i = 0; i < 6 && !fresh; ++i) fresh = std::fabs(fit[i] - made.fastened[i]) > (i < 3 ? 0.005f : 0.003f);
  const bool attached = natives::Call(kIsEntityAttached, natives::Args().E(made.object)).Bool();
  if (!fresh && attached) return;
  // Fastened again with another fit, it keeps the first unless let go first (seen in the game: the cash went along).
  if (attached) natives::Call(kDetachEntity, natives::Args().E(made.object).B(false).B(false));
  if (want.on_body && !Same(made.on, ped) && made.loose == 0 && !ToBeMade(made, ped, true)) return;   // theirs may have come meanwhile
  if (!Same(made.on, ped) || made.bone < 0) {
    if (want.bone == kThePedItself) {
      made.bone = 0;
      log::Line("props: %s fastened to the ped", want.key.c_str());
    } else if (in_hand) {
      std::string why;
      made.bone = bones::IndexOf(ped, want.bone, &why);
      if (made.bone < 0) {
        if (made.why != why) log::Line("props: %s: no bone %s: %s", want.key.c_str(), want.bone.c_str(), why.c_str());
        made.why = why;
        ++made.loose;
        return;
      }
      log::Line("props: %s fastened to bone %s (%d)", want.key.c_str(), want.bone.c_str(), made.bone);
    } else {
      made.bone = 0;
    }
  }
  natives::Vec3 offset;
  offset.x = fit[0];
  offset.y = fit[1];
  offset.z = fit[2];
  natives::Vec3 turn;
  turn.x = fit[3];
  turn.y = fit[4];
  turn.z = fit[5];
  natives::Call(kAttachEntityToEntity, natives::Args()
                                           .E(made.object)
                                           .E(ped)
                                           .I(made.bone)
                                           .V(offset)
                                           .V(turn)
                                           .B(false)
                                           .B(false)
                                           .B(false)
                                           .B(false)
                                           .I(2));
  made.on = ped;
  made.settled = made.loose = 0;
  for (int i = 0; i < 6; ++i) made.fastened[i] = fit[i];
}

void DropStandLocked(Stand& stand) {
  if (stand.ped.valid() && game::Exists(stand.ped)) game::DeletePed(&stand.ped);
  stand.ped = natives::Entity{};
  if (stand.ticket) g_orphan_peds.push_back(stand.ticket);
  stand.ticket = 0;
  stand.put = false;
}

void DropStand(int owner) {
  const auto found = g_stands.find(owner);
  if (found == g_stands.end()) return;
  DropStandLocked(found->second);
  g_stands.erase(found);
}

// The owner's stand-in, made and put where it is asked to stand; none until it is there.
natives::Entity KeepStand(int owner, const StandIn& asked) {
  Stand& stand = g_stands[owner];
  const ULONGLONG now = GetTickCount64();
  if (stand.ped.valid() && (!game::Exists(stand.ped) || stand.asked.model != asked.model)) DropStandLocked(stand);
  bool moved = std::fabs(stand.asked.heading - asked.heading) > 1e-4f;
  for (int i = 0; i < 3; ++i) moved = moved || std::fabs(stand.asked.place[i] - asked.place[i]) > 1e-4f;
  if (moved) stand.put = false;
  stand.asked = asked;
  if (stand.ticket) {
    const spawn::Ticket ticket = spawn::Look(stand.ticket, false);
    if (ticket.stage == spawn::Stage::kRunning) return natives::Entity{};
    spawn::Look(stand.ticket, true);
    stand.ticket = 0;
    if (ticket.stage != spawn::Stage::kDone || !ticket.entity.valid()) {
      stand.failed_at = now;
      log::Line("props: owner %d's stand-in not made: %s", owner, ticket.error.c_str());
      return natives::Entity{};
    }
    stand.ped = ticket.entity;
    natives::Call(kSetEntityAsMissionEntity, natives::Args().E(stand.ped).B(true).B(true));
    natives::Call(kSetBlockingOfNonTemporaryEvents, natives::Args().E(stand.ped).B(true));
    natives::Call(kTaskStandStill, natives::Args().E(stand.ped).I(-1));
    game::Ghost(stand.ped, true);
    log::Line("props: owner %d has a stand-in", owner);
  }
  if (!stand.ped.valid()) {
    if (stand.failed_at && now - stand.failed_at < kAskAgainAfter) return natives::Entity{};
    if (spawn::Busy() || spawn::InFlight() >= 2) return natives::Entity{};
    std::string error;
    stand.ticket = spawn::AskPed(asked.model, game::ToGame(asked.place), asked.heading, &error);
    if (!stand.ticket) {
      stand.failed_at = now;
      log::Line("props: owner %d's stand-in not asked for: %s", owner, error.c_str());
    }
    return natives::Entity{};
  }
  if (!stand.put) {
    game::Freeze(stand.ped, false);
    game::Put(stand.ped, asked.place, asked.heading);
    game::Freeze(stand.ped, true);
    stand.put = true;
  }
  return stand.ped;
}

}  // namespace

void Keep(int owner, const natives::Entity& ped, const std::vector<Want>& wants, const StandIn& stand_in, bool seen) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_kept.insert(owner);
  std::map<std::string, Made>& mine = g_made[owner];
  bool lies = false;
  for (const Want& want : wants) lies = lies || want.bone.empty();
  const natives::Entity floor = lies ? KeepStand(owner, stand_in) : natives::Entity{};
  if (!lies) DropStand(owner);
  std::set<std::string> wanted;
  for (const Want& want : wants) {
    wanted.insert(want.key);
    Made& made = mine[want.key];
    if (made.want.model != want.model || made.want.bone != want.bone || made.want.weapon != want.weapon ||
        made.want.setup != want.setup) {
      Delete(made);
      made.failed_at = 0;
      made.failed = made.loose = 0;
      made.why.clear();
    }
    bool moved = false;
    for (int i = 0; i < 3; ++i) moved = moved || std::fabs(made.want.place[i] - want.place[i]) > 1e-4f;
    if (moved) made.grounded = false;   // the ground under its new place is looked for again
    made.want = want;
    const uint32_t faults = want.weapon ? natives::Faults() : 0;
    const natives::Entity& to = want.bone.empty() ? floor : ped;
    if (to.valid() && game::Exists(to)) StepOne(made, to);
    else TakeTicket(made);
    const bool shown = Drawn(made, seen);
    if (made.object.valid() && !want.bone.empty() && made.seen != shown) {
      game::Show(made.object, shown);
      made.seen = shown;
    }
    if (want.weapon && natives::Faults() != faults) spawn::WeaponThingsOff("the game faulted over one on somebody");
  }
  for (auto it = mine.begin(); it != mine.end();) {
    if (wanted.count(it->first)) {
      ++it;
      continue;
    }
    Delete(it->second);
    it = mine.erase(it);
  }
}

natives::Entity Anchor(int key, const StandIn& at) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_kept.insert(key);
  return KeepStand(key, at);
}

bool AnyToCome() {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const auto& [owner, mine] : g_made) {
    for (const auto& [key, made] : mine) {
      if (made.want.awaited && ThingToCome(made.object.valid(), made.failed, made.loose)) return true;
    }
  }
  return false;
}

void Show(int owner, bool seen) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto mine = g_made.find(owner);
  if (mine == g_made.end()) return;
  for (auto& [key, made] : mine->second) {
    const bool shown = Drawn(made, seen);
    if (!made.object.valid() || made.want.bone.empty() || made.seen == shown || !game::Exists(made.object)) continue;
    game::Show(made.object, shown);
    made.seen = shown;
  }
}

void EndTick() {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (auto it = g_made.begin(); it != g_made.end();) {
    if (g_kept.count(it->first)) {
      ++it;
      continue;
    }
    for (auto& one : it->second) Delete(one.second);
    it = g_made.erase(it);
  }
  for (auto it = g_stands.begin(); it != g_stands.end();) {
    if (g_kept.count(it->first)) {
      ++it;
      continue;
    }
    DropStandLocked(it->second);
    it = g_stands.erase(it);
  }
  if (g_made.empty()) g_not_made.clear();   // the next film's are tried anew
  g_gone.Tick();
  g_kept.clear();
  // What an ask no longer wanted made, out again.
  for (const bool peds : {false, true}) {
    std::vector<uint32_t>& orphans = peds ? g_orphan_peds : g_orphans;
    for (size_t i = 0; i < orphans.size();) {
      const spawn::Ticket ticket = spawn::Look(orphans[i], false);
      if (ticket.stage == spawn::Stage::kRunning) {
        ++i;
        continue;
      }
      spawn::Look(orphans[i], true);
      natives::Entity made = ticket.entity;
      if (made.valid() && game::Exists(made)) {
        if (peds) game::DeletePed(&made);
        else game::DeleteObject(&made);
      }
      orphans.erase(orphans.begin() + static_cast<ptrdiff_t>(i));
    }
  }
}

std::vector<natives::Entity> StandIns() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<natives::Entity> out;
  for (const auto& stand : g_stands) {
    if (stand.second.ped.valid()) out.push_back(stand.second.ped);
  }
  return out;
}

std::string State(bool with_places) {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::string out = "{\"ok\":true,\"owners\":[";
  bool first_owner = true;
  for (const auto& owner : g_made) {
    if (!first_owner) out += ",";
    first_owner = false;
    out += "{\"owner\":" + std::to_string(owner.first) + ",\"props\":[";
    bool first = true;
    for (const auto& one : owner.second) {
      const Made& made = one.second;
      // Where it is and, for a floor piece, where it should be (the director's space), when read on the script thread.
      float at[3] = {};
      float heading = 0;
      const bool seen = with_places && made.object.valid() && game::Where(made.object, at, &heading);
      // One in a hand: how it is turned (the game's degrees) and where the hand's own bone is.
      float turn[3] = {}, palm[3] = {};
      if (seen) game::Turn(made.object, turn);
      const std::string hand = made.want.bone == "ph_l_hand" ? "skel_l_hand" : made.want.bone == "ph_r_hand" ? "skel_r_hand" : "";
      if (seen && !hand.empty()) bones::Place(made.on, hand, palm);
      char line[896];
      std::snprintf(line, sizeof line,
                    "%s{\"key\":\"%s\",\"model\":\"0x%016llX\",\"bone\":\"%s\",\"bone_index\":%d,\"made\":%s,\"asking\":%s,"
                    "\"fastened\":%s,\"why\":\"%s\",\"at\":[%.3f,%.3f,%.3f,%.3f],\"wanted\":[%.3f,%.3f,%.3f,%.3f],"
                    "\"turn\":[%.3f,%.3f,%.3f],\"place\":[%.5f,%.5f,%.5f],\"palm\":[%.5f,%.5f,%.5f]}",
                    first ? "" : ",", one.first.c_str(), static_cast<unsigned long long>(made.want.model), made.want.bone.c_str(),
                    made.bone, made.object.valid() ? "true" : "false", made.ticket ? "true" : "false",
                    made.on.valid() ? "true" : "false", made.why.c_str(), seen ? at[0] : 0.0f, seen ? at[1] : 0.0f,
                    seen ? at[2] : 0.0f, seen ? heading : 0.0f, made.want.place[0], made.ground, made.want.place[2],
                    made.want.heading, turn[0], turn[1], turn[2], at[0], at[1], at[2], palm[0], palm[1], palm[2]);
      out += line;
      first = false;
    }
    out += "]}";
  }
  out += "],\"orphans\":" + std::to_string(g_orphans.size()) + "}";
  return out;
}

bool Owns(const natives::Entity& object) {
  if (weapon_things::Owns(object)) return true;
  std::lock_guard<std::mutex> lock(g_mutex);
  return OwnsLocked(object);
}

void ActiveObjects(std::vector<ActiveObject>* out) {
  out->clear();
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const auto& [owner, mine] : g_made) {
    for (const auto& [key, made] : mine) {
      (void)key;
      if (!made.object.valid() || !made.seen || made.want.weapon != 0 || made.want.model == 0) continue;
      out->push_back({made.object, made.want.model, owner});
    }
  }
}

void RemoveAllNow(std::vector<LeftEntity>* left) {
  std::string error;
  const bool ran = script_tick::Run(
      [] {
        std::lock_guard<std::mutex> lock(g_mutex);
        size_t count = 0;
        for (auto& owner : g_made) {
          for (auto& one : owner.second) {
            if (one.second.object.valid()) ++count;
            Delete(one.second);
          }
        }
        g_made.clear();
        for (auto& stand : g_stands) {
          if (stand.second.ped.valid()) ++count;
          DropStandLocked(stand.second);
        }
        g_stands.clear();
        if (count) log::Line("props: %zu props and stand-ins taken out of the game", count);
      },
      script_tick::kLeavingWaitMs, &error);
  if (ran) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const auto& owner : g_made) {
    for (const auto& one : owner.second) {
      if (!one.second.object.valid()) continue;
      LeftEntity entity;
      entity.object = true;
      entity.a = one.second.object.a;
      entity.b = one.second.object.b;
      entity.model = one.second.want.weapon ? one.second.weapon_model : one.second.want.model;
      left->push_back(entity);
    }
  }
  for (const auto& stand : g_stands) {
    if (!stand.second.ped.valid()) continue;
    LeftEntity entity;
    entity.a = stand.second.ped.a;
    entity.b = stand.second.ped.b;
    entity.model = stand.second.asked.model;
    left->push_back(entity);
  }
  log::Line("props: the props stay in the game (for the next plugin to take out): %s", error.c_str());
}

}  // namespace gta6d::props
