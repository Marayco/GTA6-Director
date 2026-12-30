#include "core/film_io.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <set>
#include <utility>
#include <vector>

#include "core/body_file.h"
#include "core/camera_rig.h"
#include "core/car_paint.h"
#include "core/cube_lut.h"
#include "core/dress_times.h"
#include "core/face_track.h"
#include "core/first_look.h"
#include "core/gun_place.h"
#include "core/gun_strap.h"
#include "core/place_state.h"
#include "core/pose_track.h"
#include "core/hand_props.h"
#include "core/json.h"
#include "core/leads.h"
#include "core/light_preset.h"
#include "core/light_track.h"
#include "core/model_key.h"
#include "core/own_light.h"
#include "core/prop_list.h"
#include "core/recorded_sky.h"
#include "core/recorded_scene.h"
#include "core/ride.h"
#include "core/scene_props.h"
#include "core/studio_light.h"
#include "core/thing_ways.h"
#include "core/vehicle_kinds.h"
#include "core/vehicle_shop.h"
#include "core/vehicle_there.h"
#include "core/walk_plan.h"
#include "core/weather_kinds.h"
#include "core/world_blasts.h"
#include "core/world_doors.h"
#include "core/world_things.h"

namespace gta6d {
namespace {

using json::Value;

constexpr const char* kFormat = "gta6-director-film";
constexpr int kVersion = 1;       // raised only when an older director could not read the file at all
// Raised with each field added to the file, so that a director from before it knows there is more in a film than it
// shows, and never saves over it.
constexpr int kFeatures = 9;
// A film with less than this is from a director up to 0.2.9, which drew the drives of the police's helicopter as a car's
// (core/drive.h Drive::as_a_car).
constexpr int kKnowsWhatFlies = 9;
constexpr int kDriversStay = 9;   // before: MendRides (core/recorded_scene.h)
constexpr int kSaysWhoChose = 9;   // before: a film did not say which looks it had given its people by itself ("outfit_given")
uint64_t g_run = 0;               // NameTheRun
constexpr int kDefaultFps = 60;   // the game's rate, as GameFilm has it
constexpr int kMostFps = 240;
constexpr size_t kMostDressSets = 8;
constexpr float kFarthestOffset = 1000.0f;   // metres, of a light from the one it goes with

const std::vector<Value> kNoValues;

const char* KindName(ItemKind kind) {
  if (kind == ItemKind::Vehicle) return "vehicle";
  if (kind == ItemKind::Camera) return "camera";
  if (kind == ItemKind::World) return "world";
  if (kind == ItemKind::Light) return "light";
  if (kind == ItemKind::Prop) return "prop";
  return "actor";
}

bool KindFromName(const std::string& name, ItemKind* kind) {
  for (const ItemKind known :
       {ItemKind::Actor, ItemKind::Vehicle, ItemKind::Camera, ItemKind::World, ItemKind::Light, ItemKind::Prop}) {
    if (name == KindName(known)) {
      *kind = known;
      return true;
    }
  }
  return false;
}

// Writing.

Value Numbers(const float* values, size_t count) {
  Value list = Value::Array();
  for (size_t i = 0; i < count; ++i) list.Push(Value::Number(values[i]));
  return list;
}

// A key's handles (core/key_bend.h): [slope in, reach in, slope out, reach out]. Nothing for a key without any.
Value BendValue(const KeyBend& bend) {
  const float numbers[4] = {bend.in_slope, bend.in_reach, bend.out_slope, bend.out_reach};
  return Numbers(numbers, 4);
}
// Handles by the names of the values they are on.
constexpr const char* kViewBends[kViewValueCount] = {"x", "y", "z", "yaw", "pitch", "roll", "fov"};
constexpr const char* kPoseBends[6] = {"turn-x", "turn-y", "turn-z", "move-x", "move-y", "move-z"};
void SetBends(Value* out, const KeyBend* bends, const char* const* names, int count) {
  Value list = Value::Object();
  bool any = false;
  for (int i = 0; i < count; ++i) {
    if (!bends[i].bent()) continue;
    list.Set(names[i], BendValue(bends[i]));
    any = true;
  }
  if (any) out->Set("bends", std::move(list));
}

Value ViewValue(const CameraView& view) {
  Value out = Value::Object();
  out.Set("position", Numbers(view.position, 3));
  out.Set("yaw", Value::Number(view.yaw));
  out.Set("pitch", Value::Number(view.pitch));
  out.Set("roll", Value::Number(view.roll));
  out.Set("fov", Value::Number(view.fov));
  out.Set("ease", Value::String(KeyEaseName(view.ease)));
  SetBends(&out, view.bends, kViewBends, kViewValueCount);
  // Where its camera's actor stood when it was set (core/camera_rig.h): [x, y, z, heading]. A view
  // without one is written as views were before.
  if (view.anchored) {
    const float anchor[4] = {view.anchor[0], view.anchor[1], view.anchor[2], view.anchor_heading};
    out.Set("anchor", Numbers(anchor, 4));
  }
  return out;
}

// A take's keys, [seconds, x, y, z, heading] each; one's that rose or leaned anywhere (a vehicle, a parachute),
// [seconds, x, y, z, heading, pitch, roll] each.
Value BodyKeysValue(const std::vector<BodyKey>& take) {
  const bool tilted = std::any_of(take.begin(), take.end(), [](const BodyKey& key) { return key.pitch != 0 || key.roll != 0; });
  Value keys = Value::Array();
  for (const BodyKey& key : take) {
    const float numbers[7] = {key.seconds, key.place[0], key.place[1], key.place[2], key.heading, key.pitch, key.roll};
    keys.Push(Numbers(numbers, tilted ? 7 : 5));
  }
  return keys;
}

// A take's real movement (core/body_use.h): {"file": its name, "track", "from": seconds, "walk_again": true, "meets": seconds,
// "died": seconds}.
Value BodyUseValue(const BodyUse& use) {
  Value entry = Value::Object();
  entry.Set("file", Value::String(use.file));
  if (use.track > 0) entry.Set("track", Value::Number(use.track));
  if (use.from != 0.0f) entry.Set("from", Value::Number(use.from));
  if (!use.on) entry.Set("walk_again", Value::Bool(true));
  if (use.meets >= 0) entry.Set("meets", Value::Number(use.meets));
  if (use.died >= 0) entry.Set("died", Value::Number(use.died));
  if (use.held_until >= 0) entry.Set("held_until", Value::Number(use.held_until));
  if (use.held_from >= 0) entry.Set("held_from", Value::Number(use.held_from));
  return entry;
}

// An actor's walks: [{"start": frame, "gait": "walk" | "run" | "crouch", "points": [[x, y, z], ...]}, ...], with
// "curve" (0 to 1) and "pace" (a share of the gait's speed) where they are not a straight walk at the
// gait's own pace.
Value WalksValue(const std::vector<Walk>& walks) {
  Value list = Value::Array();
  for (const Walk& walk : walks) {
    Value entry = Value::Object();
    entry.Set("start", Value::Number(walk.start));
    // A take: its name and its keys, [seconds, x, y, z, heading] each.
    if (!walk.take.empty()) {
      entry.Set("name", Value::String(walk.name));
      entry.Set("take", BodyKeysValue(walk.take));
      // Its jumps, seconds into it: only a take with some writes them.
      if (!walk.jumps.empty()) entry.Set("jumps", Numbers(walk.jumps.data(), walk.jumps.size()));
      // Its climbs (core/climbs.h): only a take with some writes them.
      if (!walk.climbs.empty()) {
        Value climbs = Value::Array();
        for (const WalkClimb& climb : walk.climbs) {
          Value one = Value::Object();
          one.Set("from", Value::Number(climb.from));
          one.Set("until", Value::Number(climb.until));
          one.Set("dict", Value::String(climb.dict));
          one.Set("clip", Value::String(climb.clip));
          climbs.Push(std::move(one));
        }
        entry.Set("climbs", std::move(climbs));
      }
      // Its parachute (core/chute.h): only a take with one writes it.
      if (!walk.chute.empty()) {
        Value chute = Value::Array();
        for (const ChuteKey& key : walk.chute) {
          Value one = Value::Object();
          one.Set("at", Value::Number(key.at));
          one.Set("is", Value::String(ChuteName(key.is)));
          chute.Push(std::move(one));
        }
        entry.Set("chute", std::move(chute));
      }
      // Its real movement: only a take recorded with one writes it.
      if (walk.body.has()) entry.Set("movement", BodyUseValue(walk.body));
      // One that does not go on from the walk before it: where it begins, [x, y, z, heading] from the mark.
      if (walk.apart) {
        const float from[4] = {walk.apart_place[0], walk.apart_place[1], walk.apart_place[2], walk.apart_heading};
        entry.Set("apart", Numbers(from, 4));
      }
      if (walk.under > 0) entry.Set("under", Value::Number(walk.under));
      list.Push(std::move(entry));
      continue;
    }
    entry.Set("gait", Value::String(GaitName(walk.gait)));
    if (!walk.gait_keys.empty()) {
      Value keys = Value::Array();
      for (const GaitKey& key : walk.gait_keys) {
        Value one = Value::Object();
        one.Set("at", Value::Number(key.at));
        one.Set("gait", Value::String(GaitName(key.gait)));
        keys.Push(std::move(one));
      }
      entry.Set("gait_keys", std::move(keys));
    }
    if (walk.curve != 0.0f) entry.Set("curve", Value::Number(walk.curve));
    if (walk.pace != 1.0f) entry.Set("pace", Value::Number(walk.pace));
    Value points = Value::Array();
    for (const WalkPoint& point : walk.points) points.Push(Numbers(point.data(), point.size()));
    entry.Set("points", std::move(points));
    list.Push(std::move(entry));
  }
  return list;
}

// A vehicle's drives: [{"start": frame, "points": [[x, y, z], ...], "curve": 0 to 1, "speed": m/s (0: its
// kind's own), "rolling_start": bool, "rolling_end": bool}, ...]; one recorded by hand as its name and
// keys only, as a walk's take is.
// `blows_up`: the vehicle has explosions, and its takes say which of them is their own (Drive::blown).
Value DrivesValue(const std::vector<Drive>& drives, bool blows_up) {
  Value list = Value::Array();
  for (const Drive& drive : drives) {
    Value entry = Value::Object();
    entry.Set("start", Value::Number(drive.start));
    if (!drive.take.empty()) {
      entry.Set("name", Value::String(drive.name));
      entry.Set("take", BodyKeysValue(drive.take));
      if (!drive.wheels.empty()) {
        Value wheels = Value::Array();
        for (const auto& w : drive.wheels) {
          wheels.Push(Value::Number(w.time));
          for (float v : w.omega) wheels.Push(Value::Number(v));
        }
        entry.Set("wheel_rad_s", std::move(wheels));
      }
      if (!drive.rotors.empty()) {
        Value rotors = Value::Array();
        for (const RotorKey& key : drive.rotors) {
          rotors.Push(Value::Number(key.time));
          rotors.Push(Value::Number(key.speed));
        }
        entry.Set("rotors", std::move(rotors));
      }
      if (!drive.burnouts.empty()) entry.Set("burnouts", Numbers(drive.burnouts.data(), drive.burnouts.size()));
      if (!drive.doors.empty()) {
        // The time, then how far each of the six is open, percent (core/door_track.h).
        Value doors = Value::Array();
        for (const DoorKey& key : drive.doors) {
          doors.Push(Value::Number(key.time));
          for (const uint8_t open : key.doors.open) doors.Push(Value::Number(open));
        }
        entry.Set("doors", std::move(doors));
      }
      if (!drive.engine_off.empty()) entry.Set("engine_off", Numbers(drive.engine_off.data(), drive.engine_off.size()));
      if (!drive.siren_on.empty()) entry.Set("siren_on", Numbers(drive.siren_on.data(), drive.siren_on.size()));
      if (!drive.radio_on.empty()) entry.Set("radio_on", Numbers(drive.radio_on.data(), drive.radio_on.size()));
      if (!drive.horn_on.empty()) entry.Set("horn_on", Numbers(drive.horn_on.data(), drive.horn_on.size()));
      if (!drive.tyres.empty()) {
        // The time, then the flat ones and those on the rim, a bit a wheel (core/vehicle_damage.h).
        Value tyres = Value::Array();
        for (const TyreKey& key : drive.tyres) {
          tyres.Push(Value::Number(key.time));
          tyres.Push(Value::Number(key.tyres.flat));
          tyres.Push(Value::Number(key.tyres.gone));
        }
        entry.Set("tyres", std::move(tyres));
      }
      if (!drive.windows.empty()) {
        // The time, then those that are broken from then on, a bit a window.
        Value windows = Value::Array();
        for (const WindowKey& key : drive.windows) {
          windows.Push(Value::Number(key.time));
          windows.Push(Value::Number(key.broken));
        }
        entry.Set("windows", std::move(windows));
      }
      if (!drive.later_damage.empty()) {
        // The time, the game's note as "condition" below, then what "found" has.
        Value later = Value::Array();
        for (const DamageNote& note : drive.later_damage) {
          later.Push(Value::Number(note.seconds));
          later.Push(Value::Number(note.condition));
          later.Push(Value::Number(note.found.damage));
          later.Push(Value::Number(note.found.dents));
          later.Push(Value::Number(note.found.glass ? 1 : 0));
        }
        entry.Set("run", Value::Number(static_cast<double>(g_run)));
        entry.Set("later_damage", std::move(later));
      }
      if (drive.condition != 0) {
        entry.Set("condition", Value::Number(drive.condition));
        entry.Set("run", Value::Number(static_cast<double>(g_run)));
        const float found[3] = {drive.found.damage, drive.found.dents, drive.found.glass ? 1.0f : 0.0f};
        entry.Set("found", Numbers(found, 3));
      }
      if (blows_up || drive.blown >= 0) entry.Set("blown", Value::Number(std::max(-1.0f, drive.blown)));
      list.Push(std::move(entry));
      continue;
    }
    Value points = Value::Array();
    for (const WalkPoint& point : drive.points) points.Push(Numbers(point.data(), point.size()));
    entry.Set("points", std::move(points));
    entry.Set("curve", Value::Number(drive.curve));
    entry.Set("speed", Value::Number(drive.speed));
    entry.Set("rolling_start", Value::Bool(drive.rolling_start));
    entry.Set("rolling_end", Value::Bool(drive.rolling_end));
    if (drive.as_a_car) entry.Set("as_a_car", Value::Bool(true));
    list.Push(std::move(entry));
  }
  return list;
}

// A vehicle's cues: [{"frame": n, "kind": "explode"}, ...].
Value CuesValue(const std::vector<VehicleCue>& cues) {
  Value list = Value::Array();
  for (const VehicleCue& cue : cues) {
    Value entry = Value::Object();
    entry.Set("frame", Value::Number(cue.frame));
    entry.Set("kind", Value::String(VehicleCueName(cue.kind)));
    list.Push(std::move(entry));
  }
  return list;
}

// An actor's face over the film: [{"frame": n, "face": "Faces/...", "in": 60ths}, ...].
Value FacesValue(const std::vector<FaceKey>& faces) {
  Value list = Value::Array();
  for (const FaceKey& key : faces) {
    Value entry = Value::Object();
    entry.Set("frame", Value::Number(key.frame));
    entry.Set("face", Value::String(key.face));
    if (key.in) entry.Set("in", Value::Number(key.in));
    if (key.pace != 1) entry.Set("pace", Value::Number(key.pace));
    if (key.amount != 1) entry.Set("amount", Value::Number(key.amount));
    list.Push(std::move(entry));
  }
  return list;
}

// An actor's joints as they were turned by hand: [{"joint": "l-forearm", "keys": [{"frame": n, "turn": [x, y, z], ...}]}, ...].
Value PoseValue(const std::vector<PoseTrack>& pose) {
  const auto three = [](const float v[3]) {
    Value list = Value::Array();
    for (int i = 0; i < 3; ++i) list.Push(Value::Number(v[i]));
    return list;
  };
  Value list = Value::Array();
  for (const PoseTrack& track : pose) {
    Value keys = Value::Array();
    for (const PoseKey& key : track.keys) {
      Value one = Value::Object();
      one.Set("frame", Value::Number(key.frame));
      one.Set("turn", three(key.turn));
      if (key.move[0] != 0 || key.move[1] != 0 || key.move[2] != 0) one.Set("move", three(key.move));
      if (key.ease != KeyEase::Smooth) one.Set("ease", Value::String(KeyEaseName(key.ease)));
      SetBends(&one, key.bends, kPoseBends, 6);
      keys.Push(std::move(one));
    }
    Value entry = Value::Object();
    entry.Set("joint", Value::String(track.joint));
    entry.Set("keys", std::move(keys));
    list.Push(std::move(entry));
  }
  return list;
}

Value PartsValue(const std::vector<VehiclePart>& parts) {
  Value list = Value::Array();
  for (const VehiclePart& part : parts) {
    Value pair = Value::Array();
    pair.Push(Value::Number(static_cast<double>(part.slot)));
    pair.Push(Value::Number(static_cast<double>(part.item)));
    list.Push(std::move(pair));
  }
  return list;
}

Value SeatPlacesValue(const std::vector<SeatPlace>& places) {
  Value list = Value::Array();
  for (const SeatPlace& place : places) {
    const float numbers[5] = {static_cast<float>(place.seat), place.at.across, place.at.along, place.at.up, place.at.turn};
    list.Push(Numbers(numbers, 5));
  }
  return list;
}

// A C Actor's clothes (core/dress.h): [item, pack] a piece, in the order they are put on.
Value DressValue(const std::vector<DressPiece>& dress) {
  Value list = Value::Array();
  for (const DressPiece& piece : dress) {
    Value pair = Value::Array();
    pair.Push(Value::Number(static_cast<double>(piece.item)));
    pair.Push(Value::Number(static_cast<double>(piece.pack)));
    list.Push(std::move(pair));
  }
  return list;
}

// And of its pieces the wardrobe does not list the parts they are worn in (Item::dress_parts): [item, category].
Value DressPartsValue(const std::vector<DressPiece>& dress, const std::vector<DressPart>& parts) {
  Value list = Value::Array();
  for (const DressPart& part : parts) {
    if (std::none_of(dress.begin(), dress.end(), [&](const DressPiece& piece) { return piece.item == part.item; })) continue;
    Value pair = Value::Array();
    pair.Push(Value::Number(static_cast<double>(part.item)));
    pair.Push(Value::Number(static_cast<double>(part.category)));
    list.Push(std::move(pair));
  }
  return list;
}

// What an actor, or one of its further sets of clothes, wears over its look and has taken off of it.
template <typename Worn>
void SetDress(Value* out, const Worn& worn) {
  if (!worn.dress.empty()) out->Set("dress", DressValue(worn.dress));
  if (!worn.undress.empty()) {
    Value undress = Value::Array();
    for (const uint32_t one : worn.undress) undress.Push(Value::Number(static_cast<double>(one)));
    out->Set("undress", std::move(undress));
  }
  if (Value parts = DressPartsValue(worn.dress, worn.dress_parts); !parts.items().empty()) out->Set("dress_parts", std::move(parts));
}

// The clothes an actor of a recording changes into, and when (Item::dress_at): [frame, set], 0 the actor's own.
void SetDressTimes(Value* out, const Item& item) {
  const std::vector<DressTime> times = DressTimesOf(item);
  if (item.custom || times.empty()) return;
  Value sets = Value::Array();
  for (const DressSet& set : item.dress_sets) {
    Value one = Value::Object();
    if (set.outfit > 0) one.Set("outfit", Value::Number(set.outfit));
    if (set.outfit > 0 && set.outfit == set.outfit_given) one.Set("outfit_given", Value::Bool(true));
    SetDress(&one, set);
    sets.Push(std::move(one));
  }
  Value at = Value::Array();
  for (const DressTime& time : times) {
    Value pair = Value::Array();
    pair.Push(Value::Number(std::round(time.frame * 1000) / 1000));
    pair.Push(Value::Number(time.set));
    at.Push(std::move(pair));
  }
  out->Set("dress_sets", std::move(sets));
  out->Set("dress_at", std::move(at));
}

// A recording's gun on an actor (Item::gun, core/gunplay.h): which weapon it had, [frame, weapon], and beside that where on it,
// [frame, place], unless it is in the right hand all along ("places", core/gun_place.h; from the frame of a weapon that has none
// there it is in the right hand): a version that does not know it reads the weapons all the same; its aims, [from, until,
// target, x, y, z]; its shots, [frame, target, x, y, z], and what those were made with that was out of the hand by then
// ("thrown"), [frame, weapon], or in a vehicle's seat; where and when what was thrown went off ("landed"), [frame, x, y, z,
// seconds after, which explosion]; the weapons they did not have on them before ("picked_up"); those with a suppressor
// ("setups", core/gun_setups.h), [weapon, the game's setup]. Only what it has is written.
Value GunValue(const Gunplay& gun) {
  Value out = Value::Object();
  if (!gun.held.empty()) {
    Value held = Value::Array();
    Value places = Value::Array();
    const GunHeld* before = nullptr;
    for (const GunHeld& one : gun.held) {
      const auto push = [&](Value* list, double what) {
        Value pair = Value::Array();
        pair.Push(Value::Number(one.frame));
        pair.Push(Value::Number(what));
        list->Push(std::move(pair));
      };
      const bool another = !before || before->weapon != one.weapon;
      if (another) push(&held, static_cast<double>(one.weapon));
      if (one.place != (another ? kAtTheRightHand : before->place)) push(&places, one.place);
      before = &one;
    }
    out.Set("held", std::move(held));
    if (!places.items().empty()) out.Set("places", std::move(places));
    Value picked_up = Value::Array();
    for (const uint32_t weapon : gun.picked_up) picked_up.Push(Value::Number(static_cast<double>(weapon)));
    if (!picked_up.items().empty()) out.Set("picked_up", std::move(picked_up));
  }
  if (!gun.setups.empty()) {
    Value setups = Value::Array();
    for (const GunSetup& has : gun.setups) {
      Value pair = Value::Array();
      pair.Push(Value::Number(static_cast<double>(has.weapon)));
      pair.Push(Value::Number(static_cast<double>(has.setup)));
      if (has.tint > 0) pair.Push(Value::Number(has.tint));
      setups.Push(std::move(pair));
    }
    out.Set("setups", std::move(setups));
  }
  if (!gun.aims.empty()) {
    Value aims = Value::Array();
    for (const GunAim& aim : gun.aims) {
      Value one = Value::Array();
      one.Push(Value::Number(aim.from));
      one.Push(Value::Number(aim.until));
      one.Push(Value::Number(aim.target));
      for (const float at : aim.at) one.Push(Value::Number(at));
      aims.Push(std::move(one));
    }
    out.Set("aims", std::move(aims));
  }
  if (!gun.shots.empty()) {
    Value shots = Value::Array();
    for (const GunShot& shot : gun.shots) {
      Value one = Value::Array();
      one.Push(Value::Number(shot.frame));
      one.Push(Value::Number(shot.target));
      for (const float at : shot.at) one.Push(Value::Number(at));
      shots.Push(std::move(one));
    }
    out.Set("shots", std::move(shots));
    // Beside the shots: a version that does not know it reads those all the same.
    Value thrown = Value::Array();
    for (const GunShot& shot : gun.shots) {
      if (shot.weapon == 0) continue;
      Value one = Value::Array();
      one.Push(Value::Number(shot.frame));
      one.Push(Value::Number(static_cast<double>(shot.weapon)));
      thrown.Push(std::move(one));
    }
    if (!thrown.items().empty()) out.Set("thrown", std::move(thrown));
    Value landed = Value::Array();
    for (const GunShot& shot : gun.shots) {
      if (!shot.landed.known()) continue;
      Value one = Value::Array();
      one.Push(Value::Number(shot.frame));
      for (const float at : shot.landed.at) one.Push(Value::Number(at));
      one.Push(Value::Number(shot.landed.after));
      one.Push(Value::Number(shot.landed.blast));
      landed.Push(std::move(one));
    }
    if (!landed.items().empty()) out.Set("landed", std::move(landed));
    Value flights = Value::Array();
    for (const GunShot& shot : gun.shots) {
      if (shot.landed.flight.empty()) continue;
      Value one = Value::Array();
      one.Push(Value::Number(shot.frame));
      Value keys = Value::Array();
      for (const FlightKey& key : shot.landed.flight) {
        keys.Push(Value::Number(key.after));
        for (const float v : key.at) keys.Push(Value::Number(v));
        for (const float v : key.turn) keys.Push(Value::Number(v));
      }
      one.Push(std::move(keys));
      flights.Push(std::move(one));
    }
    if (!flights.items().empty()) out.Set("flights", std::move(flights));
  }
  if (!gun.reloads.empty()) {
    Value reloads = Value::Array();
    for (const int frame : gun.reloads) reloads.Push(Value::Number(frame));
    out.Set("reloads", std::move(reloads));
  }
  return out;
}

// A player view's moments (Item::played), each [frame, x, y, z, yaw, pitch, roll, fov].
Value PlayedValue(const std::vector<PlayedView>& played) {
  Value list = Value::Array();
  for (const PlayedView& seen : played) {
    Value one = Value::Array();
    one.Push(Value::Number(seen.frame));
    for (const float at : seen.position) one.Push(Value::Number(at));
    one.Push(Value::Number(seen.yaw));
    one.Push(Value::Number(seen.pitch));
    one.Push(Value::Number(seen.roll));
    one.Push(Value::Number(seen.fov));
    list.Push(std::move(one));
  }
  return list;
}

Value LookKeysValue(const std::vector<LookKey>& keys);

Value ItemValue(const Item& item) {
  Value out = Value::Object();
  out.Set("id", Value::Number(item.id));
  out.Set("kind", Value::String(KindName(item.kind)));
  out.Set("name", Value::String(item.name));
  out.Set("detail", Value::String(item.detail));
  out.Set("tape", Value::Number(item.tape));
  out.Set("hidden", Value::Bool(item.hidden));
  out.Set("locked", Value::Bool(item.locked));
  if (item.passing) out.Set("passing", Value::Bool(true));
  // Only one who was gone for a while between two takes writes when: [[from, until], ...], and after those two whether a ride
  // ended there (1), began there (2), or both (3). A vehicle writes when the game had it not.
  if ((item.passing || item.kind == ItemKind::Vehicle) && !item.away.empty()) {
    Value away = Value::Array();
    for (const Away& gone : item.away) {
      Value one = Value::Array();
      one.Push(Value::Number(gone.from));
      one.Push(Value::Number(gone.until));
      if (gone.after_ride || gone.before_ride) one.Push(Value::Number((gone.after_ride ? 1 : 0) + (gone.before_ride ? 2 : 0)));
      away.Push(std::move(one));
    }
    out.Set("away", std::move(away));
  }
  if (item.stands_in) out.Set("stands_in", Value::Bool(true));
  Value keys = Value::Array();
  for (const int key : item.keys) keys.Push(Value::Number(key));
  out.Set("keys", std::move(keys));
  Value views = Value::Array();
  for (const CameraView& view : item.views) views.Push(ViewValue(view));
  out.Set("views", std::move(views));
  // A camera that works with an actor (core/camera_rig.h): how, and whom. One of its own with none is
  // written as cameras were before.
  if (item.kind == ItemKind::Camera) {
    if (item.camera_bone) out.Set("camera_bone", Value::Number(item.camera_bone));
    if (item.rig != CameraRig::Own) out.Set("rig", Value::String(CameraRigName(item.rig)));
    if (item.subject != 0) out.Set("subject", Value::Number(item.subject));
  }
  // A light: which kind of the level's lights it is, and its switch at each key (1 on, 0 off).
  if (item.kind == ItemKind::Light) {
    out.Set("light", Value::String(LightKindName(item.light)));
    Value switches = Value::Array();
    for (size_t i = 0; i < item.keys.size(); ++i) {
      switches.Push(Value::Number(i < item.switches.size() && item.switches[i] == 0 ? 0 : 1));
    }
    out.Set("switches", std::move(switches));
    // One of the film's own (core/own_light.h): what it is like, as nothing in the level says.
    if (item.light == LightKind::Own) {
      char colour[16];
      std::snprintf(colour, sizeof(colour), "#%06X", static_cast<unsigned>(item.light_colour & 0xFFFFFFu));
      out.Set("colour", Value::String(colour));
      out.Set("bright", Value::Number(item.light_bright));
      out.Set("reach", Value::Number(item.light_reach));
      if (item.light_hue >= 0) {
        out.Set("hue", Value::Number(item.light_hue));
        out.Set("saturation", Value::Number(item.light_saturation));
      }
      if (item.light_camera) out.Set("camera_light", Value::Bool(true));
      if (item.light_follow != 0) {
        out.Set("follows", Value::Number(item.light_follow));
        if (!item.light_turns) out.Set("turns_with", Value::Bool(false));
        Value offset = Value::Array();
        for (const float part : item.light_offset) offset.Push(Value::Number(part));
        out.Set("offset", std::move(offset));
      }
      const LightPresetInfo* preset = LightPresetOf(item.light_preset);
      if (preset) out.Set("preset", Value::String(preset->word));
      // One with a direction, or one that can become one: what a point light does not have.
      if (item.light_shape != LightShape::Point || preset) {
        if (item.light_shape != LightShape::Point) out.Set("shape", Value::String(item.light_shape == LightShape::Spot ? "spot" : "softbox"));
        if (item.light_target != 0) out.Set("shines_at", Value::Number(item.light_target));
        out.Set("yaw", Value::Number(item.light_yaw));
        out.Set("pitch", Value::Number(item.light_pitch));
        out.Set("cone", Value::Number(item.light_cone));
        out.Set("edge", Value::Number(item.light_edge));
        out.Set("width", Value::Number(item.light_width));
        out.Set("height", Value::Number(item.light_height));
        if (item.light_roll != 0) out.Set("rotate", Value::Number(item.light_roll));
        if (item.light_mode != LightMode::Everything) {
          out.Set("mode", Value::String(item.light_mode == LightMode::Characters ? "characters" : "surroundings"));
        }
        if (!item.light_shadows) out.Set("shadows", Value::Bool(false));
      }
      // Its keys, where it has any: how bright, how far and what colour over the film.
      if (!item.light_bright_keys.empty()) out.Set("bright_keys", LookKeysValue(item.light_bright_keys));
      if (!item.light_reach_keys.empty()) out.Set("reach_keys", LookKeysValue(item.light_reach_keys));
      if (!item.light_colour_keys.empty()) {
        Value list = Value::Array();
        for (const LookKey& key : item.light_colour_keys) {
          Value one = Value::Object();
          one.Set("frame", Value::Number(key.frame));
          std::snprintf(colour, sizeof(colour), "#%06X", static_cast<unsigned>(ClampLightValue(LightValue::Colour, key.value)));
          one.Set("colour", Value::String(colour));
          if (key.ease != KeyEase::Smooth) one.Set("ease", Value::String(KeyEaseName(key.ease)));
          list.Push(std::move(one));
        }
        out.Set("colour_keys", std::move(list));
      }
    }
  }
  Value clips = Value::Array();
  for (const Clip& clip : item.clips) {
    Value entry = Value::Object();
    entry.Set("start", Value::Number(clip.start));
    entry.Set("length", Value::Number(clip.length));
    entry.Set("label", Value::String(clip.label));
    // How it is performed, only what is not as the game plays it: a plain clip is written as clips
    // were before they had any of it.
    if (ClipSpeed(clip.speed) != 1.0f) entry.Set("speed", Value::Number(ClipSpeed(clip.speed)));
    if (clip.reverse) entry.Set("reverse", Value::Bool(true));
    if (clip.in > 0) entry.Set("in", Value::Number(clip.in));
    if (clip.hold) entry.Set("hold", Value::Bool(true));
    if (clip.to_end) entry.Set("to_end", Value::Bool(true));
    if (clip.ease_in) entry.Set("ease_in", Value::Bool(true));
    if (clip.ease_out) entry.Set("ease_out", Value::Bool(true));
    if (clip.upper_body) entry.Set("upper_body", Value::Bool(true));
    clips.Push(std::move(entry));
  }
  out.Set("clips", std::move(clips));
  out.Set("position", Numbers(item.position, 3));
  out.Set("marked", Value::Bool(item.marked));
  out.Set("heading", Value::Number(item.heading));
  out.Set("faced", Value::Bool(item.faced));
  // A prop (core/scene_props.h), only what is not as one is put down first.
  if (item.kind == ItemKind::Prop) {
    if (item.tilt[0] != 0 || item.tilt[1] != 0) out.Set("tilt", Numbers(item.tilt, 2));
    if (!item.solid) out.Set("solid", Value::Bool(false));
    if (!item.screen_movie.empty()) out.Set("screen_movie", Value::String(item.screen_movie));
    const float brightness = ClampScreenBrightness(item.screen_brightness);
    if (std::fabs(brightness - 1.0f) > 1e-3f) out.Set("screen_brightness", Value::Number(brightness));
  }
  if (item.kind == ItemKind::Actor) {
    if (item.aim_target > 0) out.Set("aim_target", Value::Number(item.aim_target));
    if (item.aim_has_point) out.Set("aim_point", Numbers(item.aim_point, 3));
    if (item.outfit > 0) out.Set("outfit", Value::Number(item.outfit));
    if (item.outfit > 0 && item.outfit == item.outfit_given) out.Set("outfit_given", Value::Bool(true));
    // A C Actor, and what it wears over its person and has taken off of it (core/dress.h): only an actor that has
    // any writes them, so a film without one is written as before.
    if (item.custom) out.Set("custom", Value::Bool(true));
    SetDress(&out, item);
    SetDressTimes(&out, item);
    if (item.rides > 0) {
      out.Set("rides", Value::Number(item.rides));
      if (item.seat > 0) out.Set("seat", Value::Number(item.seat));
      if (item.rides_from > 0) out.Set("rides_from", Value::Number(item.rides_from));
      if (item.rides_until > item.rides_from) out.Set("rides_until", Value::Number(item.rides_until));
      // Only an actor that rides again writes when.
      if (!item.later_rides.empty()) {
        Value later = Value::Array();
        for (const Ride& ride : item.later_rides) {
          Value one = Value::Object();
          one.Set("rides", Value::Number(ride.vehicle));
          if (ride.seat > 0) one.Set("seat", Value::Number(ride.seat));
          one.Set("from", Value::Number(ride.from));
          if (ride.until > ride.from) one.Set("until", Value::Number(ride.until));
          later.Push(std::move(one));
        }
        out.Set("later_rides", std::move(later));
      }
      // The real movement of a recording in the seat: only an actor with one writes it, and the frame it begins at.
      if (item.seat_body.has()) {
        Value movement = BodyUseValue(item.seat_body);
        if (item.seat_body_at > 0) movement.Set("at", Value::Number(item.seat_body_at));
        out.Set("seat_movement", std::move(movement));
      }
    }
    // Only an actor on a vehicle writes which and where.
    if (item.perch > 0 && !item.perch_spot.empty()) {
      out.Set("perch", Value::Number(item.perch));
      out.Set("perch_spot", Value::String(item.perch_spot));
    }
    if (!item.under.empty()) out.Set("under", Value::String(item.under));
    // Only an actor with something in a hand, or cash around it, writes it.
    if (!item.faces.empty()) out.Set("faces", FacesValue(item.faces));
    if (!item.pose.empty()) out.Set("pose", PoseValue(item.pose));
    if (!item.hold_right.empty()) out.Set("hold_right", Value::String(item.hold_right));
    if (!item.hold_left.empty()) out.Set("hold_left", Value::String(item.hold_left));
    if (item.floor_cash > 0) out.Set("floor_cash", Value::Number(item.floor_cash));
    // Only an actor with a weapon of the director's choosing writes it.
    if (!item.weapon.empty()) out.Set("weapon", Value::String(item.weapon));
    // And only one that plays a recording's gun, or is shot dead in one.
    if (!item.gun.empty()) out.Set("gun", GunValue(item.gun));
    if (item.dies_at >= 0) {
      out.Set("dies_at", Value::Number(item.dies_at));
      if (item.killed_by > 0) out.Set("killed_by", Value::Number(item.killed_by));
    }
  }
  out.Set("kit", Value::String(item.kit));
  // Only an item that has walks writes them: a film without any is written as before walks were.
  if (!item.walks.empty()) out.Set("walks", WalksValue(item.walks));
  // The same for drives: a film without any is written as before drives were.
  if (!item.drives.empty()) out.Set("drives", DrivesValue(item.drives, !item.cues.empty()));
  if (item.burnout_start >= 0) {
    out.Set("burnout_start", Value::Number(item.burnout_start));
    out.Set("burnout_seconds", Value::Number(item.burnout_seconds));
  }
  if (item.tune.grip != 100) out.Set("grip", Value::Number(item.tune.grip));
  if (item.tune.flames) out.Set("flames", Value::Number(item.tune.flames));
  if (item.tune.size != 100) out.Set("flame_size", Value::Number(item.tune.size));
  if (item.tune.interval != 320) out.Set("flame_interval", Value::Number(item.tune.interval));
  if (item.tune.colour) out.Set("flame_colour", Value::Number(item.tune.colour));
  if (item.tune.smoke_tail != 25) out.Set("smoke_tail_ds", Value::Number(item.tune.smoke_tail));
  if (item.tune.smoke_light) out.Set("smoke_light", Value::Number(item.tune.smoke_light));
  if (item.tune.smoke_boost) out.Set("smoke_boost", Value::Number(item.tune.smoke_boost));
  if (item.tire_smoke != 100) out.Set("tire_smoke", Value::Number(item.tire_smoke));
  if (item.smoke_linger != 1.8f) out.Set("smoke_linger", Value::Number(item.smoke_linger));
  if (!item.cues.empty()) out.Set("cues", CuesValue(item.cues));
  // A vehicle's look, [slot, item] a part: only once it is known (a film from before is written as before).
  if (!item.parts.empty()) out.Set("parts", PartsValue(item.parts));
  // Where people sat in it, [seat, across, along, up, turn] a seat: only one a recording saw them in.
  if (!item.seat_places.empty()) out.Set("seat_places", SeatPlacesValue(item.seat_places));
  // Written only switched off: a film of on engines is written as before engines were.
  if (item.spin_out >= 0) out.Set("spin_out", Value::Number(item.spin_out));
  if (!item.engine) out.Set("engine", Value::Bool(false));
  if (!item.vehicle_switches.Default()) {
    Value switches = Value::Object();
    switches.Set("doors_open", Value::Number(item.vehicle_switches.doors_open));
    if (item.vehicle_switches.doors_shut) switches.Set("doors_shut", Value::Number(item.vehicle_switches.doors_shut));
    switches.Set("headlights", Value::Number(static_cast<int>(item.vehicle_switches.headlights)));
    switches.Set("cabin_light", Value::Bool(item.vehicle_switches.cabin_light));
    switches.Set("siren", Value::Bool(item.vehicle_switches.siren));
    switches.Set("roof_down", Value::Bool(item.vehicle_switches.roof_down));
    out.Set("vehicle_switches", std::move(switches));
  }
  out.Set("animation", Value::String(item.animation));
  out.Set("speed", Value::Number(item.speed));
  out.Set("focal_mm", Value::Number(item.focal_mm));
  out.Set("aperture", Value::Number(item.aperture));
  out.Set("focus_m", Value::Number(item.focus_m));
  out.Set("shake", Value::Number(item.shake));
  if (item.shake_pace != 1.0f) out.Set("shake_pace", Value::Number(item.shake_pace));
  if (item.smooth > 0.0f) out.Set("smooth", Value::Number(item.smooth));
  if (item.rattle > 0.0f) out.Set("rattle", Value::Number(item.rattle));
  if (item.phone_flash > 0.0f) out.Set("phone_flash", Value::Number(item.phone_flash));
  if (item.af_breathe) out.Set("af_breathe", Value::Bool(true));
  if (item.phone_walk) out.Set("phone_walk", Value::Bool(true));
  if (item.phone_overlay) out.Set("phone_overlay", Value::Bool(true));
  if (item.phone_portrait) out.Set("phone_portrait", Value::Bool(true));
  if (item.phone_seed > 0) out.Set("phone_seed", Value::Number(item.phone_seed));
  if (item.phone_pace != 1.0f) out.Set("phone_pace", Value::Number(item.phone_pace));
  // Only a player view has it: a film of cameras with keys is written as before.
  if (!item.played.empty()) {
    out.Set("played", PlayedValue(item.played));
    out.Set("played_as_drawn", Value::Bool(true));
  }
  out.Set("time_of_day", Value::Number(item.time_of_day));
  out.Set("fog", Value::Number(item.fog));
  out.Set("time_scale", Value::Number(item.time_scale));
  out.Set("hud", Value::Bool(item.hud));
  return out;
}

Value LookKeysValue(const std::vector<LookKey>& keys) {
  Value list = Value::Array();
  for (const LookKey& k : keys) {
    Value one = Value::Object();
    one.Set("frame", Value::Number(k.frame));
    one.Set("value", Value::Number(k.value));
    if (k.ease != KeyEase::Smooth) one.Set("ease", Value::String(KeyEaseName(k.ease)));
    if (k.bend.bent()) one.Set("bend", BendValue(k.bend));
    list.Push(std::move(one));
  }
  return list;
}

Value SpeedKeysValue(const std::vector<SpeedKey>& keys) {
  Value list = Value::Array();
  for (const SpeedKey& k : keys) {
    Value one = Value::Object();
    one.Set("frame", Value::Number(k.frame));
    one.Set("speed", Value::Number(k.speed));
    if (k.ease != KeyEase::Smooth) one.Set("ease", Value::String(KeyEaseName(k.ease)));
    if (k.bend.bent()) one.Set("bend", BendValue(k.bend));
    list.Push(std::move(one));
  }
  return list;
}

// A pose's place to the millimetre and its turn to four places, which is finer than it was recorded and keeps the text short.
void PushPose(const ThingPose& pose, Value* list) {
  for (const float at : pose.at) list->Push(Value::Number(std::round(at * 1e3) / 1e3));
  for (const float part : pose.turn) list->Push(Value::Number(std::round(part * 1e4) / 1e4));
}
// A thing of the map: {"id", "model": 16 digits each, "at": its first [x, y, z] and [x, y, z, w] of its turn, "stood", "ends", "by",
// "ride", "keys": [frame and seven numbers as "at" has them, for each key]}.
Value ThingValue(const WorldThing& thing) {
  Value out = Value::Object();
  out.Set("id", Value::String(DoorIdText(thing.id)));
  out.Set("model", Value::String(DoorIdText(thing.model)));
  Value at = Value::Array();
  PushPose(thing.home, &at);
  out.Set("at", std::move(at));
  if (thing.stood) out.Set("stood", Value::Bool(true));
  if (thing.ends) out.Set("ends", Value::Bool(true));
  if (thing.by != 0) out.Set("by", Value::Number(thing.by));
  if (thing.ride != 0) out.Set("ride", Value::Number(thing.ride));
  Value keys = Value::Array();
  for (const WorldThingKey& key : thing.keys) {
    keys.Push(Value::Number(key.frame));
    PushPose(key.pose, &keys);
  }
  out.Set("keys", std::move(keys));
  return out;
}

// A loose mission/script prop or elevator cab path (core/thing_ways.h):
// {"frame", "model": 16 hex digits, "kind", "tag" (when non-zero), "stays" (when true),
//  "keys": [t, x, y, z, qx, qy, qz, qw, shown, ...]}.
Value ThingWayValue(const ThingWay& way) {
  Value out = Value::Object();
  out.Set("frame", Value::Number(way.frame));
  out.Set("model", Value::String(DoorIdText(way.model)));
  if (way.kind != 0) out.Set("kind", Value::Number(static_cast<double>(way.kind)));
  if (way.tag != 0) out.Set("tag", Value::Number(static_cast<double>(way.tag)));
  if (way.stays) out.Set("stays", Value::Bool(true));
  Value keys = Value::Array();
  for (const ThingWayKey& key : way.keys) {
    keys.Push(Value::Number(std::round(static_cast<double>(key.t) * 1e4) / 1e4));
    for (const float at : key.at) keys.Push(Value::Number(std::round(static_cast<double>(at) * 1e3) / 1e3));
    for (const float q : key.turn) keys.Push(Value::Number(std::round(static_cast<double>(q) * 1e4) / 1e4));
    keys.Push(Value::Number(key.shown ? 1 : 0));
  }
  out.Set("keys", std::move(keys));
  return out;
}

Value ShotValue(const Shot& shot) {
  Value out = Value::Object();
  out.Set("id", Value::Number(shot.id));
  out.Set("name", Value::String(shot.name));
  out.Set("length", Value::Number(shot.length));
  out.Set("note", Value::String(shot.note));
  if (shot.capture_whole) out.Set("capture_whole", Value::Bool(true));
  if (shot.capture_out > shot.capture_in && shot.capture_in >= 0) {
    out.Set("capture_in", Value::Number(shot.capture_in));
    out.Set("capture_out", Value::Number(shot.capture_out));
  }
  if (!shot.markers.empty()) {
    Value markers = Value::Array();
    for (const auto& [frame, name] : shot.markers) {
      Value mark = Value::Object();
      mark.Set("frame", Value::Number(frame));
      mark.Set("name", Value::String(name));
      markers.Push(std::move(mark));
    }
    out.Set("markers", std::move(markers));
  }
  Value blasts = Value::Array();
  for (const WorldBlast& blast : shot.blasts) {
    if (!HasBlast(shot, blast)) continue;   // of an actor or a vehicle that was deleted
    Value one = Value::Array();
    one.Push(Value::Number(blast.frame));
    one.Push(Value::Number(blast.kind));
    for (const float at : blast.at) one.Push(Value::Number(at));
    one.Push(Value::Number(blast.size));
    one.Push(Value::Number(blast.by));
    if (blast.ride != 0) one.Push(Value::Number(blast.ride));
    blasts.Push(std::move(one));
  }
  if (!blasts.items().empty()) out.Set("world_blasts", std::move(blasts));
  Value things = Value::Array();
  for (const WorldThing& thing : shot.things) {
    if (!thing.keys.empty() && HasThing(shot, thing)) things.Push(ThingValue(thing));
  }
  if (!things.items().empty()) out.Set("world_things", std::move(things));
  Value ways = Value::Array();
  for (const ThingWay& way : shot.thing_ways) {
    if (way.model != 0 && !way.keys.empty()) ways.Push(ThingWayValue(way));
  }
  if (!ways.items().empty()) out.Set("thing_ways", std::move(ways));
  Value doors = Value::Array();
  for (const WorldDoor& door : shot.doors) {
    if (door.keys.empty() || !HasDoor(shot, door)) continue;
    Value one = Value::Object();
    one.Set("id", Value::String(DoorIdText(door.id)));
    one.Set("type", Value::Number(door.type));
    one.Set("at", Numbers(door.at, 3));
    if (door.stood) one.Set("stood", Value::Bool(true));
    if (door.by != 0) one.Set("by", Value::Number(door.by));
    if (door.ride != 0) one.Set("ride", Value::Number(door.ride));
    Value keys = Value::Array();
    for (const WorldDoorKey& key : door.keys) {
      keys.Push(Value::Number(key.frame));
      keys.Push(Value::Number(key.open));
    }
    one.Set("keys", std::move(keys));
    doors.Push(std::move(one));
  }
  if (!doors.items().empty()) out.Set("world_doors", std::move(doors));
  Value skies = Value::Array();
  for (const WorldSky& sky : shot.skies) {
    if ((sky.hours.empty() && sky.weather.empty()) || !HasSky(shot, sky)) continue;
    Value one = Value::Object();
    if (const int by = SkyBy(shot, sky)) one.Set("by", Value::Number(by));   // an item added later may get the number of one who is gone
    if (sky.take) one.Set("take", Value::Bool(true));
    Value hours = Value::Array(), weather = Value::Array();
    for (const SkyHour& key : sky.hours) {
      hours.Push(Value::Number(key.frame));
      hours.Push(Value::Number(key.hour));
    }
    for (const SkyWeather& key : sky.weather) {
      for (const double number : {static_cast<double>(key.frame), static_cast<double>(key.from), static_cast<double>(key.to),
                                  static_cast<double>(key.blend), static_cast<double>(key.rain)}) {
        weather.Push(Value::Number(number));
      }
    }
    if (!sky.hours.empty()) one.Set("hours", std::move(hours));
    if (!sky.weather.empty()) one.Set("weather", std::move(weather));
    skies.Push(std::move(one));
  }
  if (!skies.items().empty()) out.Set("world_skies", std::move(skies));
  Value places = Value::Array();
  for (const WorldPlace& place : PlacesOf(shot)) places.Push(PlaceValue(shot, place));
  if (!places.items().empty()) out.Set("world_places", std::move(places));
  if (!shot.freezes.empty()) {
    Value holds = Value::Array();
    for (const auto& [start, end] : shot.freezes) {
      Value span = Value::Object();
      span.Set("first", Value::Number(start));
      span.Set("end", Value::Number(end));
      holds.Push(std::move(span));
    }
    out.Set("freezes", std::move(holds));
  }
  Value entries = Value::Array();
  for (const Item& item : shot.items) entries.Push(ItemValue(item));
  out.Set("items", std::move(entries));
  bool has_look = false;
  for (int i = 0; i < kLookChannelCount; ++i) has_look = has_look || !LookKeysOf(shot, static_cast<LookChannel>(i)).empty();
  if (has_look) {
    Value look = Value::Object();
    for (int i = 0; i < kLookChannelCount; ++i) {
      const LookChannel channel = static_cast<LookChannel>(i);
      const std::vector<LookKey>& keys = LookKeysOf(shot, channel);
      if (!keys.empty()) look.Set(LookChannelName(channel), LookKeysValue(keys));
    }
    out.Set("look_keys", std::move(look));
  }
  if (!shot.speed_keys.empty()) out.Set("speed_keys", SpeedKeysValue(shot.speed_keys));
  if (!shot.overlays.empty()) {
    Value overlays = Value::Array();
    for (const Overlay& overlay : shot.overlays) {
      Value one = OverlayToJson(overlay);
      if (!overlay.amount_keys.empty()) one.Set("amount_keys", LookKeysValue(overlay.amount_keys));
      overlays.Push(std::move(one));
    }
    out.Set("overlays", std::move(overlays));
  }
  if (shot.dof_focus_actor != 0) out.Set("dof_focus_actor", Value::Number(shot.dof_focus_actor));
  if (shot.focus_seconds != 0.32f) out.Set("focus_seconds", Value::Number(shot.focus_seconds));
  if (shot.focus_offset != 0) out.Set("focus_offset", Value::Number(shot.focus_offset));
  if (shot.focus_u != 0.5f) out.Set("focus_u", Value::Number(shot.focus_u));
  if (shot.focus_v != 0.5f) out.Set("focus_v", Value::Number(shot.focus_v));
  if (shot.dof_enabled) out.Set("dof_enabled", Value::Bool(true));
  if (!shot.dof_focus_keys.empty() || !shot.optical_pull) out.Set("optical_pull", Value::Bool(shot.optical_pull));
  if (shot.dof_bypass) out.Set("dof_bypass", Value::Bool(true));
  if (shot.focus_metres != 5.0f) out.Set("focus_metres", Value::Number(shot.focus_metres));
  if (shot.blur_amount != 0.5f) out.Set("blur_amount", Value::Number(shot.blur_amount));
  if (shot.bokeh_radius > 0) out.Set("bokeh_radius", Value::Number(shot.bokeh_radius));
  if (shot.bokeh_highlights != 0.35f) out.Set("bokeh_highlights", Value::Number(shot.bokeh_highlights));
  if (shot.bokeh_blades) out.Set("bokeh_blades", Value::Number(shot.bokeh_blades));
  return out;
}

// Reading.

// A number for a float field: `fallback` when it is not a number, or not one a float can hold.
// Null is how the writer gives a number that was not finite.
float ToFloat(const Value* value, float fallback) {
  if (!value || !value->is_number()) return fallback;
  const double number = value->as_number();
  constexpr float kMost = std::numeric_limits<float>::max();
  if (std::fabs(number) <= static_cast<double>(kMost)) return static_cast<float>(number);
  // The largest float, written with nine digits, reads back a hair past it. Up to where a float
  // would round to infinity, the number is that float; beyond, it is no float at all.
  const double rounds_to_infinity = std::ldexp(1.0, 128) - std::ldexp(1.0, 103);
  if (std::fabs(number) < rounds_to_infinity) return number < 0 ? -kMost : kMost;
  return fallback;
}

float FloatField(const Value& object, std::string_view key, float fallback) {
  return ToFloat(object.Find(key), fallback);
}

int IntField(const Value& object, std::string_view key, int fallback) {
  const Value* value = object.Find(key);
  return value ? value->as_int(fallback) : fallback;
}

// A frame, or a stretch of frames: none is past the longest a film may be.
int FrameField(const Value& object, std::string_view key, int fallback) {
  return std::clamp(IntField(object, key, fallback), -kMostFilmFrames, kMostFilmFrames);
}

bool BoolField(const Value& object, std::string_view key, bool fallback) {
  const Value* value = object.Find(key);
  return value ? value->as_bool(fallback) : fallback;
}

std::string TextField(const Value& object, std::string_view key) {
  const Value* value = object.Find(key);
  return value ? value->as_string() : std::string();
}

// The items of a field that is an array; none when it is missing or something else.
const std::vector<Value>& ListField(const Value& object, std::string_view key) {
  const Value* value = object.Find(key);
  return value ? value->items() : kNoValues;
}

// [x, y, z]: a part that is missing, or not a number a float can hold, is 0.
void ReadXyz(const Value& object, std::string_view key, float* xyz) {
  const std::vector<Value>& parts = ListField(object, key);
  for (size_t i = 0; i < 3; ++i) xyz[i] = i < parts.size() ? ToFloat(&parts[i], 0.0f) : 0.0f;
}

KeyBend ReadBend(const Value& object, std::string_view key) {
  const std::vector<Value>& numbers = ListField(object, key);
  KeyBend bend;
  if (numbers.size() != 4) return bend;
  bend.in_slope = ToFloat(&numbers[0], 0.0f);
  bend.in_reach = ToFloat(&numbers[1], 0.0f);
  bend.out_slope = ToFloat(&numbers[2], 0.0f);
  bend.out_reach = ToFloat(&numbers[3], 0.0f);
  return CleanBend(bend);
}

// The keys of a value; `clamp` keeps each between the value's ends.
template <typename Clamp>
void ReadLookKeys(const Value& object, std::string_view key, const Clamp& clamp, std::vector<LookKey>* keys) {
  for (const Value& entry : ListField(object, key)) {
    if (!entry.is_object()) continue;
    const int frame = std::max(0, IntField(entry, "frame", 0));
    if (frame >= kMostFilmFrames) continue;
    KeyEase ease = KeyEase::Smooth;
    if (const Value* e = entry.Find("ease"); e && e->is_string()) KeyEaseFromName(e->as_string(), &ease);
    SetLookKey(keys, frame, clamp(FloatField(entry, "value", 0.0f)), ease);
    for (LookKey& read : *keys) {
      if (read.frame == frame) read.bend = ReadBend(entry, "bend");
    }
  }
}

void ReadBends(const Value& object, KeyBend* bends, const char* const* names, int count) {
  const Value* list = object.Find("bends");
  if (!list || !list->is_object()) return;
  for (int i = 0; i < count; ++i) bends[i] = ReadBend(*list, names[i]);
}

CameraView ReadView(const Value& object) {
  const CameraView defaults{};
  CameraView view;
  ReadXyz(object, "position", view.position);
  view.yaw = FloatField(object, "yaw", defaults.yaw);
  view.pitch = FloatField(object, "pitch", defaults.pitch);
  view.roll = FloatField(object, "roll", defaults.roll);
  view.fov = FloatField(object, "fov", defaults.fov);
  // An ease this version does not know, or none at all (a film from before keys had one), is
  // flown as keys always were.
  const Value* ease = object.Find("ease");
  if (ease && ease->is_string()) KeyEaseFromName(ease->as_string(), &view.ease);
  ReadBends(object, view.bends, kViewBends, kViewValueCount);
  // Where its actor stood: four numbers, or none.
  const std::vector<Value>& anchor = ListField(object, "anchor");
  if (anchor.size() == 4 && std::all_of(anchor.begin(), anchor.end(), [](const Value& v) { return v.is_number(); })) {
    view.anchored = true;
    for (int i = 0; i < 3; ++i) view.anchor[i] = ToFloat(&anchor[static_cast<size_t>(i)], 0.0f);
    view.anchor_heading = ToFloat(&anchor[3], 0.0f);
  }
  return view;
}

Clip ReadClip(const Value& object) {
  const Clip defaults{};
  Clip clip;
  clip.start = FrameField(object, "start", defaults.start);
  clip.length = FrameField(object, "length", defaults.length);
  clip.label = TextField(object, "label");
  clip.speed = ClipSpeed(FloatField(object, "speed", defaults.speed));
  clip.reverse = BoolField(object, "reverse", defaults.reverse);
  clip.in = std::max(0, FrameField(object, "in", defaults.in));
  clip.hold = BoolField(object, "hold", defaults.hold);
  clip.to_end = BoolField(object, "to_end", defaults.to_end);
  clip.ease_in = BoolField(object, "ease_in", defaults.ease_in);
  clip.ease_out = BoolField(object, "ease_out", defaults.ease_out);
  clip.upper_body = BoolField(object, "upper_body", defaults.upper_body);
  return clip;
}

// The points of a walk or a drive: what is not a list is left out; a point short of three numbers is
// made up with 0.
std::vector<WalkPoint> ReadPoints(const Value& entry) {
  std::vector<WalkPoint> points;
  for (const Value& point : ListField(entry, "points")) {
    if (!point.is_array()) continue;
    const std::vector<Value>& parts = point.items();
    WalkPoint xyz{};
    for (size_t i = 0; i < xyz.size(); ++i) xyz[i] = i < parts.size() ? ToFloat(&parts[i], 0.0f) : 0.0f;
    points.push_back(xyz);
  }
  return points;
}

// A take of a walk or a drive: keys of five numbers (seven with a vehicle's tilt), each after the one before. False when it has fewer
// than two: then it is no take, and no walk or drive at all.
bool ReadTake(const Value& entry, std::vector<BodyKey>* take, std::string* name) {
  for (const Value& key : ListField(entry, "take")) {
    if (!key.is_array() || (key.items().size() != 5 && key.items().size() != 7)) continue;
    const std::vector<Value>& parts = key.items();
    if (!std::all_of(parts.begin(), parts.end(), [](const Value& v) { return v.is_number(); })) continue;
    BodyKey body;
    body.seconds = ToFloat(&parts[0], 0.0f);
    for (int i = 0; i < 3; ++i) body.place[i] = ToFloat(&parts[1 + i], 0.0f);
    body.heading = ToFloat(&parts[4], 0.0f);
    if (parts.size() == 7) {
      body.pitch = ToFloat(&parts[5], 0.0f);
      body.roll = ToFloat(&parts[6], 0.0f);
    }
    if (body.seconds > static_cast<float>(kMostFilmSeconds)) continue;
    if (!take->empty() && !(body.seconds > take->back().seconds)) continue;
    take->push_back(body);
  }
  if (take->size() < 2) return false;
  if (const Value* text = entry.Find("name"); text && text->is_string()) *name = text->as_string();
  return true;
}

// None for one whose file has no name a movement file can have.
BodyUse ReadBodyUse(const Value* entry) {
  BodyUse use;
  if (!entry || !entry->is_object()) return use;
  const Value* file = entry->Find("file");
  if (!file || !file->is_string() || !IsBodyId(file->as_string())) return use;
  use.file = file->as_string();
  use.track = std::clamp(IntField(*entry, "track", 0), 0, static_cast<int>(kBodyMostTracks) - 1);
  use.from = std::clamp(ToFloat(entry->Find("from"), 0.0f), 0.0f, 1000000.0f);
  use.on = !BoolField(*entry, "walk_again", false);
  if (const Value* meets = entry->Find("meets")) use.meets = std::clamp(ToFloat(meets, -1.0f), -1.0f, 1000000.0f);
  if (const Value* died = entry->Find("died")) use.died = std::clamp(ToFloat(died, -1.0f), -1.0f, 1000000.0f);
  if (const Value* held = entry->Find("held_until")) use.held_until = std::clamp(ToFloat(held, -1.0f), -1.0f, 1000000.0f);
  if (const Value* held = entry->Find("held_from")) use.held_from = std::clamp(ToFloat(held, -1.0f), -1.0f, 1000000.0f);
  return use;
}

// An actor's walks, by their starts (none before frame 0), each walking unless it says it runs. What
// is not a walk is left out, and of a walk's points what is not a list; a point short of three numbers
// is made up with 0. Walks that overlap are kept as they are: the editor settles them (walk_plan.h).
void ReadWalks(const Value& object, Item* item) {
  for (const Value& entry : ListField(object, "walks")) {
    if (!entry.is_object()) continue;
    Walk walk;
    walk.start = std::max(0, FrameField(entry, "start", 0));
    if (const Value* gait = entry.Find("gait"); gait && gait->is_string()) GaitFromName(gait->as_string(), &walk.gait);
    for (const Value& key : ListField(entry, "gait_keys")) {
      if (!key.is_object()) continue;
      GaitKey one;
      one.at = std::max(1, FrameField(key, "at", 1));
      const Value* name = key.Find("gait");
      if (!name || !name->is_string() || !GaitFromName(name->as_string(), &one.gait)) continue;
      walk.gait_keys.push_back(one);
    }
    SettleGaitKeys(&walk.gait_keys);
    walk.curve = std::clamp(ToFloat(entry.Find("curve"), 0.0f), 0.0f, 1.0f);
    walk.pace = std::clamp(ToFloat(entry.Find("pace"), 1.0f), 0.4f, 1.0f);   // walk_plan.h kSlowestPace, kFastestPace
    walk.points = ReadPoints(entry);
    if (entry.Find("take") && !ReadTake(entry, &walk.take, &walk.name)) continue;
    // A take's jumps: within the take, in order, none twice; anything else is left out.
    if (!walk.take.empty()) {
      for (const Value& at : ListField(entry, "jumps")) {
        const float seconds = ToFloat(&at, -1.0f);
        if (!at.is_number() || !(seconds >= 0.0f) || seconds > walk.take.back().seconds) continue;
        if (!walk.jumps.empty() && !(seconds > walk.jumps.back())) continue;
        walk.jumps.push_back(seconds);
      }
      // Its climbs: within the take, in order and apart, each with a clip; anything else is left out.
      for (const Value& one : ListField(entry, "climbs")) {
        if (!one.is_object()) continue;
        WalkClimb climb;
        climb.from = ToFloat(one.Find("from"), -1.0f);
        climb.until = ToFloat(one.Find("until"), -1.0f);
        const Value* dict = one.Find("dict");
        const Value* clip = one.Find("clip");
        if (!dict || !dict->is_string() || !clip || !clip->is_string() || dict->as_string().empty() || clip->as_string().empty()) continue;
        climb.dict = dict->as_string();
        climb.clip = clip->as_string();
        if (!(climb.from >= 0.0f) || !(climb.until > climb.from) || climb.until > walk.take.back().seconds) continue;
        if (!walk.climbs.empty() && climb.from < walk.climbs.back().until) continue;
        walk.climbs.push_back(std::move(climb));
      }
      // Its parachute: within the take, in order, each a state this knows; anything else is left out.
      for (const Value& one : ListField(entry, "chute")) {
        if (!one.is_object()) continue;
        ChuteKey key;
        key.at = ToFloat(one.Find("at"), -1.0f);
        const Value* is = one.Find("is");
        if (!is || !is->is_string() || !ChuteFromName(is->as_string(), &key.is)) continue;
        if (!(key.at >= 0.0f) || key.at > walk.take.back().seconds || (!walk.chute.empty() && !(key.at > walk.chute.back().at))) continue;
        walk.chute.push_back(key);
      }
      walk.body = ReadBodyUse(entry.Find("movement"));
      if (const std::vector<Value>& from = ListField(entry, "apart");
          from.size() == 4 && std::all_of(from.begin(), from.end(), [](const Value& v) { return v.is_number(); })) {
        walk.apart = true;
        for (size_t i = 0; i < 3; ++i) walk.apart_place[i] = ToFloat(&from[i], 0.0f);
        walk.apart_heading = ToFloat(&from[3], 0.0f);
      }
      walk.under = std::clamp(ToFloat(entry.Find("under"), 0.0f), 0.0f, 10.0f);
    }
    item->walks.push_back(std::move(walk));
  }
  std::stable_sort(item->walks.begin(), item->walks.end(), [](const Walk& a, const Walk& b) { return a.start < b.start; });
}

// The fastest a drive may say it goes, in metres a second: past the fastest kind's (a jet's 300), so that
// a file never asks the impossible of a kind that may come later (core/drive_plan.h DriveSpeed holds each
// kind to its own range).
constexpr float kMostDriveSpeed = 400.0f;
constexpr float kMostDoorSeconds = 1e6f;

// Drive::blown of a film from before it was written.
constexpr float kNobodySaid = -2.0f;

// A vehicle's drives, as an actor's walks are read: by their starts (none before frame 0), what is not a
// drive left out, the curve inside 0..1 (a new drive's when it is no number), the speed inside 0..
// kMostDriveSpeed (0, its kind's own, when it is no number). Drives that overlap are kept as they are:
// the editor settles them (core/drive_plan.h SettleDrives).
void ReadDrives(const Value& object, Item* item) {
  for (const Value& entry : ListField(object, "drives")) {
    if (!entry.is_object()) continue;
    Drive drive;
    drive.start = std::max(0, FrameField(entry, "start", 0));
    drive.points = ReadPoints(entry);
    drive.curve = std::clamp(ToFloat(entry.Find("curve"), kDriveCurve), 0.0f, 1.0f);
    drive.speed = std::clamp(ToFloat(entry.Find("speed"), 0.0f), 0.0f, kMostDriveSpeed);
    drive.rolling_start = BoolField(entry, "rolling_start", false);
    drive.rolling_end = BoolField(entry, "rolling_end", false);
    drive.as_a_car = BoolField(entry, "as_a_car", false);
    if (entry.Find("take") && !ReadTake(entry, &drive.take, &drive.name)) continue;
    if (!drive.take.empty()) {
      const auto& rates = ListField(entry, "wheel_rad_s");
      for (size_t j = 0; j + 4 < rates.size(); j += 5) {
        WheelSample w;
        w.time = ToFloat(&rates[j], -1);
        if (!(w.time >= 0 && w.time <= drive.take.back().seconds) ||
            (!drive.wheels.empty() && w.time <= drive.wheels.back().time)) continue;
        w.valid = true;
        for (size_t k = 0; k < 4; ++k) {
          w.omega[k] = ToFloat(&rates[j+1+k], 9999);
          if (!(std::abs(w.omega[k]) < 800.f)) w.valid = false;
        }
        if (w.valid) drive.wheels.push_back(w);
      }
      const auto& turns = ListField(entry, "rotors");
      for (size_t j = 1; j < turns.size(); j += 2) {
        const RotorKey key{ToFloat(&turns[j - 1], -1), ToFloat(&turns[j], -1)};
        if (key.time >= 0 && key.time <= drive.take.back().seconds && key.speed >= 0 && key.speed <= 1 &&
            (drive.rotors.empty() || key.time > drive.rotors.back().time)) drive.rotors.push_back(key);
      }
      const auto& times = ListField(entry, "burnouts");
      for (size_t i = 1; i < times.size(); i += 2) {
        const float start = ToFloat(&times[i - 1], -1), end = ToFloat(&times[i], -1);
        if (start >= 0 && end > start && end <= drive.take.back().seconds &&
            (drive.burnouts.empty() || start > drive.burnouts.back())) {
          drive.burnouts.push_back(start);
          drive.burnouts.push_back(end);
        }
      }
      const auto& doors = ListField(entry, "doors");
      for (size_t j = 0; j + kVehicleDoors < doors.size(); j += 1 + kVehicleDoors) {
        DoorKey key;
        key.time = ToFloat(&doors[j], kMostDoorSeconds);
        if (!(std::abs(key.time) < kMostDoorSeconds) || (!drive.doors.empty() && !(key.time > drive.doors.back().time))) continue;
        for (size_t door = 0; door < key.doors.open.size(); ++door) {
          key.doors.open[door] = static_cast<uint8_t>(std::lround(std::clamp(ToFloat(&doors[j + 1 + door], 0), 0.0f, 100.0f)));
        }
        drive.doors.push_back(key);
      }
      const auto& off = ListField(entry, "engine_off");
      for (size_t i = 1; i < off.size(); i += 2) {
        const float start = ToFloat(&off[i - 1], -1), end = std::min(ToFloat(&off[i], -1), drive.take.back().seconds);
        if (start >= 0 && end > start &&
            (drive.engine_off.empty() || start > drive.engine_off.back())) {
          drive.engine_off.push_back(start);
          drive.engine_off.push_back(end);
        }
      }
      const auto read_spans = [&](const char* field, std::vector<float>* out) {
        const auto& list = ListField(entry, field);
        for (size_t i = 1; i < list.size(); i += 2) {
          const float start = ToFloat(&list[i - 1], -1), end = std::min(ToFloat(&list[i], -1), drive.take.back().seconds);
          if (start >= 0 && end > start && (out->empty() || start > out->back())) {
            out->push_back(start);
            out->push_back(end);
          }
        }
      };
      read_spans("siren_on", &drive.siren_on);
      read_spans("radio_on", &drive.radio_on);
      read_spans("horn_on", &drive.horn_on);
      const auto& tyres = ListField(entry, "tyres");
      for (size_t j = 0; j + 2 < tyres.size(); j += 3) {
        TyreKey key;
        key.time = ToFloat(&tyres[j], -1);
        if (!(key.time >= 0 && key.time <= drive.take.back().seconds) || (!drive.tyres.empty() && !(key.time > drive.tyres.back().time))) continue;
        const auto bits = [&](size_t at) { return static_cast<int>(std::clamp(ToFloat(&tyres[at], 0), 0.0f, 255.0f)); };
        key.tyres = Sound(bits(j + 1), bits(j + 2));
        drive.tyres.push_back(key);
      }
      const auto& windows = ListField(entry, "windows");
      for (size_t j = 0; j + 1 < windows.size(); j += 2) {
        const float time = ToFloat(&windows[j], -1);
        if (!(time >= 0 && time <= drive.take.back().seconds) || (!drive.windows.empty() && !(time > drive.windows.back().time))) continue;
        AddWindowKey(time, static_cast<uint16_t>(static_cast<int>(std::clamp(ToFloat(&windows[j + 1], 0), 0.0f, 65535.0f)) & kEveryWindow), &drive.windows);
      }
      // Of another run of the game the number is another vehicle's by now, or nobody's.
      const Value* run = entry.Find("run");
      const bool of_this_run = run && run->as_number(-1) == static_cast<double>(g_run);
      if (of_this_run) drive.condition = IntField(entry, "condition", 0);
      const auto read_found = [](const std::vector<Value>& from, size_t at) {
        DamageLook found;
        found.damage = std::clamp(ToFloat(&from[at], 0), 0.0f, 1.0f);
        found.dents = std::clamp(ToFloat(&from[at + 1], 0), 0.0f, 1.0f);
        found.glass = ToFloat(&from[at + 2], 0) != 0;
        return found;
      };
      const auto& found = ListField(entry, "found");
      if (drive.condition != 0 && found.size() == 3) drive.found = read_found(found, 0);
      const auto& later = ListField(entry, "later_damage");
      for (size_t j = 0; of_this_run && j + 4 < later.size(); j += 5) {
        const DamageNote note = {later[j].as_number(-1), later[j + 1].as_int(0), read_found(later, j + 2)};
        if (!(note.seconds > 0 && note.seconds <= drive.take.back().seconds) || note.condition == 0) continue;
        if (drive.later_damage.empty() || note.seconds > drive.later_damage.back().seconds) drive.later_damage.push_back(note);
      }
      drive.blown = ToFloat(entry.Find("blown"), kNobodySaid);
      if (!(drive.blown <= drive.take.back().seconds)) drive.blown = -1;
    }
    item->drives.push_back(std::move(drive));
  }
  std::stable_sort(item->drives.begin(), item->drives.end(), [](const Drive& a, const Drive& b) { return a.start < b.start; });
}

// Whether an explosion of a vehicle is the recording's own (Drive::blown), in a film from before that was written. In a recording
// the engine is off from the blast to the end, and the vehicle is thrown all the same: one that was blown up by the person goes
// on driving in its rows, or stands. One in the drive's first frame is seen, as it was until then: whether the film was cut at it or
// after it the file does not say (a vehicle can lie on its roof before it goes up).
void KnowTheBlasts(Shot* shot, int fps) {
  constexpr float kLate = 0.25f;     // seconds the engine is seen to run yet
  constexpr float kThrown = 0.05f;   // metres, in the second after
  for (Item& item : shot->items) {
    const int blast = FirstExplodeFrame(item.cues);
    for (Drive& drive : item.drives) {
      if (drive.blown > kNobodySaid || drive.take.empty()) continue;
      drive.blown = -1;
      const float at = static_cast<float>(blast - drive.start) / static_cast<float>(std::max(1, fps));
      const float ends = drive.take.back().seconds;
      if (blast < 0 || !(at >= 0 && at < ends)) continue;
      const std::vector<float>& off = drive.engine_off;
      if (off.size() < 2 || off[off.size() - 2] > at + kLate || off.back() < ends - 0.01f) continue;
      WalkPoint before = drive.take.front().place;
      for (const BodyKey& key : drive.take) {
        if (key.seconds > at + 1.0f) break;
        if (key.seconds <= at) before = key.place;
        else if (std::hypot(key.place[0] - before[0], key.place[1] - before[1], key.place[2] - before[2]) > kThrown) drive.blown = std::max(kGoesUpAtOnce, at);
      }
    }
  }
}

// A vehicle's cues, as drives are read: a kind this build does not know is left out, the rest settled.
void ReadCues(const Value& object, Item* item) {
  for (const Value& entry : ListField(object, "cues")) {
    if (!entry.is_object()) continue;
    VehicleCue cue;
    cue.frame = std::max(0, FrameField(entry, "frame", 0));
    if (!VehicleCueFromName(TextField(entry, "kind").c_str(), &cue.kind)) continue;
    item->cues.push_back(cue);
  }
  SettleVehicleCues(&item->cues);
}

// An actor's faces. One this build does not have is kept as it is written: it is a newer film's.
void ReadFaces(const Value& object, Item* item) {
  for (const Value& entry : ListField(object, "faces")) {
    if (!entry.is_object()) continue;
    FaceKey key;
    key.frame = std::max(0, FrameField(entry, "frame", 0));
    key.face = TextField(entry, "face");
    key.in = std::max(0, IntField(entry, "in", 0));
    key.pace = FloatField(entry, "pace", 1.0f);
    key.amount = FloatField(entry, "amount", 1.0f);
    item->faces.push_back(std::move(key));
  }
  SettleFaces(&item->faces);
}

// An actor's joints as they were turned by hand. One this build does not know is kept: it is a newer film's.
void ReadPose(const Value& object, Item* item) {
  const auto three = [](const Value& entry, const char* name, float out[3]) {
    const Value* list = entry.Find(name);
    if (!list || !list->is_array() || list->items().size() != 3) return;
    for (int i = 0; i < 3; ++i) {
      out[i] = ToFloat(&list->items()[static_cast<size_t>(i)], out[i]);
    }
  };
  for (const Value& entry : ListField(object, "pose")) {
    if (!entry.is_object()) continue;
    PoseTrack track;
    track.joint = TextField(entry, "joint");
    for (const Value& one : ListField(entry, "keys")) {
      if (!one.is_object()) continue;
      PoseKey key;
      key.frame = std::max(0, FrameField(one, "frame", 0));
      three(one, "turn", key.turn);
      three(one, "move", key.move);
      if (const Value* ease = one.Find("ease"); ease && ease->is_string()) KeyEaseFromName(ease->as_string(), &key.ease);
      ReadBends(one, key.bends, kPoseBends, 6);
      track.keys.push_back(key);
    }
    item->pose.push_back(std::move(track));
  }
  SettlePose(&item->pose);
}

// The seven numbers of a pose as PushPose wrote them. False when that is no place in the world, or no turn.
bool PoseOf(const std::vector<Value>& list, size_t from, ThingPose* pose) {
  if (from + 7 > list.size()) return false;
  double size = 0;
  for (size_t i = 0; i < 7; ++i) {
    const double number = list[from + i].is_number() ? list[from + i].as_number() : 1e30;
    if (!(std::fabs(number) < (i < 3 ? 1e6 : 1.01))) return false;
    (i < 3 ? pose->at[i] : pose->turn[i - 3]) = static_cast<float>(number);
    if (i >= 3) size += number * number;
  }
  return std::fabs(size - 1) < 0.01;
}
// A thing of the map (ThingValue). False for a damaged one: it is left out whole.
bool ReadThing(const Value& entry, WorldThing* thing) {
  constexpr size_t kOfOne = 8;
  if (!entry.is_object() || !DoorIdOf(TextField(entry, "id"), &thing->id) || !DoorIdOf(TextField(entry, "model"), &thing->model)) return false;
  const std::vector<Value>& at = ListField(entry, "at");
  const std::vector<Value>& keys = ListField(entry, "keys");
  if (at.size() != kOfOne - 1 || !PoseOf(at, 0, &thing->home) || keys.empty() || keys.size() % kOfOne != 0) return false;
  thing->stood = BoolField(entry, "stood", false);
  thing->ends = BoolField(entry, "ends", false);
  thing->by = std::max(0, IntField(entry, "by", 0));
  thing->ride = std::max(0, IntField(entry, "ride", 0));
  thing->keys.reserve(keys.size() / kOfOne);
  for (size_t i = 0; i < keys.size(); i += kOfOne) {
    const double frame = keys[i].as_number(-1);
    WorldThingKey key;
    if (!(frame >= 0 && frame <= kMostFilmFrames) || frame != std::floor(frame) || !PoseOf(keys, i + 1, &key.pose)) return false;
    key.frame = static_cast<int>(frame);
    if (!thing->keys.empty() && key.frame <= thing->keys.back().frame) return false;
    thing->keys.push_back(key);
  }
  return true;
}

// A loose mission/script prop or elevator cab path (ThingWayValue). False for a damaged one: left out whole.
bool ReadThingWay(const Value& entry, ThingWay* way) {
  constexpr size_t kOfOne = 9;
  if (!entry.is_object() || !DoorIdOf(TextField(entry, "model"), &way->model) || way->model == 0) return false;
  const double frame = entry.Find("frame") ? entry.Find("frame")->as_number(std::numeric_limits<double>::quiet_NaN()) : 0.0;
  if (!std::isfinite(frame) || frame != std::floor(frame) || frame < -kMostFilmFrames || frame > kMostFilmFrames) return false;
  way->frame = static_cast<int>(frame);
  const double kind = entry.Find("kind") ? entry.Find("kind")->as_number(-1) : 0.0;
  if (!std::isfinite(kind) || kind != std::floor(kind) || kind < 0.0 || kind > 1.0) return false;
  way->kind = static_cast<uint32_t>(kind);
  const double tag = entry.Find("tag") ? entry.Find("tag")->as_number(-1) : 0.0;
  if (!std::isfinite(tag) || tag != std::floor(tag) || tag < 0.0 || tag > 4294967295.0) return false;
  way->tag = static_cast<uint32_t>(tag);
  way->stays = BoolField(entry, "stays", false);
  const std::vector<Value>& keys = ListField(entry, "keys");
  if (keys.empty() || keys.size() % kOfOne != 0 || keys.size() / kOfOne > kThingWayMaxKeys) return false;
  way->keys.clear();
  way->keys.reserve(keys.size() / kOfOne);
  for (size_t i = 0; i < keys.size(); i += kOfOne) {
    const double t = keys[i].as_number(-1.0);
    if (!std::isfinite(t) || t < 0.0 || t > 1e6) return false;
    ThingWayKey key;
    key.t = static_cast<float>(t);
    if (!way->keys.empty() && key.t < way->keys.back().t) return false;
    for (size_t j = 0; j < 3; ++j) {
      const double v = keys[i + 1 + j].as_number(std::numeric_limits<double>::quiet_NaN());
      if (!std::isfinite(v) || std::fabs(v) >= 1e6) return false;
      key.at[j] = static_cast<float>(v);
    }
    double q2 = 0.0;
    for (size_t j = 0; j < 4; ++j) {
      const double q = keys[i + 4 + j].as_number(std::numeric_limits<double>::quiet_NaN());
      if (!std::isfinite(q)) return false;
      key.turn[j] = static_cast<float>(q);
      q2 += q * q;
    }
    if (std::fabs(q2 - 1.0) >= 0.05) return false;
    const double inv = 1.0 / std::sqrt(q2);
    for (float& q : key.turn) q = static_cast<float>(q * inv);
    const double shown = keys[i + 8].as_number(-1.0);
    if (shown != 0.0 && shown != 1.0) return false;
    key.shown = shown != 0.0;
    way->keys.push_back(key);
  }
  return true;
}

// A vehicle's look: a pair that is not two whole numbers from 1 to 2^32-1 goes; of two parts in one slot, the
// later in the file wins, in the place of the first.
bool HashOf(const Value& value, uint32_t* hash) {
  if (!value.is_number()) return false;
  const double number = value.as_number();
  if (!(number >= 1.0 && number <= 4294967295.0) || number != std::floor(number)) return false;
  *hash = static_cast<uint32_t>(number);
  return true;
}

// `count` finite numbers, or false.
bool NumbersOf(const Value& entry, size_t count, double* numbers) {
  if (!entry.is_array() || entry.items().size() != count) return false;
  for (size_t i = 0; i < count; ++i) {
    const Value& number = entry.items()[i];
    if (!number.is_number() || !std::isfinite(number.as_number())) return false;
    numbers[i] = number.as_number();
  }
  return true;
}

// Whole frames from 0 in order, two on one at most: what it was, and what it is from there on.
template <typename Key>
bool NextFrame(double frame, const std::vector<Key>& keys) {
  if (!(frame >= 0 && frame <= kMostFilmFrames) || frame != std::floor(frame)) return false;
  const size_t had = keys.size();
  if (had == 0 || frame > keys[had - 1].frame) return true;
  return frame == keys[had - 1].frame && (had == 1 || frame > keys[had - 2].frame);
}

// The hours and the weather of a recording (core/recorded_sky.h). A list of them that cannot be is left out whole. False when
// neither is left.
bool ReadSky(const Value& object, WorldSky* sky) {
  constexpr double kMostHours = 24.0 * 100;   // counted on past midnight
  sky->by = std::max(0, IntField(object, "by", 0));
  sky->take = BoolField(object, "take", false);
  const std::vector<Value>& hours = ListField(object, "hours");
  bool sound = hours.size() % 2 == 0;
  for (size_t i = 0; sound && i < hours.size(); i += 2) {
    const double frame = hours[i].as_number(-1), hour = hours[i + 1].as_number(-1);
    sound = NextFrame(frame, sky->hours) && hour >= 0 && hour <= kMostHours;
    if (sound) sky->hours.push_back({static_cast<int>(frame), static_cast<float>(hour)});
  }
  if (!sound) sky->hours.clear();
  constexpr size_t kOfOne = 5;
  const std::vector<Value>& weather = ListField(object, "weather");
  sound = weather.size() % kOfOne == 0;
  for (size_t i = 0; sound && i < weather.size(); i += kOfOne) {
    const double frame = weather[i].as_number(-1), blend = weather[i + 3].as_number(-1), rain = weather[i + 4].as_number(-9);
    SkyWeather key;
    sound = NextFrame(frame, sky->weather) && HashOf(weather[i + 1], &key.from) && HashOf(weather[i + 2], &key.to) && blend >= 0 && blend <= 1 &&
            rain >= -1 && rain <= 1;
    if (!sound) break;
    key.frame = static_cast<int>(frame);
    key.blend = static_cast<float>(blend);
    key.rain = static_cast<float>(rain);
    sky->weather.push_back(key);
  }
  if (!sound) sky->weather.clear();
  return !sky->hours.empty() || !sky->weather.empty();
}

// A recording's gun: whole frames from 0, in order (a held weapon after the one before, an aim after the one
// before ends, a shot not before the one before), weapons as hashes (0 nothing), targets items or 0; anything
// else is left out.
void ReadGun(const Value& object, Item* item) {
  const Value* gun = object.Find("gun");
  if (!gun || !gun->is_object()) return;
  const auto whole = [](double n, double least) { return n >= least && n <= 2147483647.0 && n == std::floor(n); };
  const auto frame = [&whole](double n, double least) { return whole(n, least) && n <= kMostFilmFrames; };
  const auto hash = [](double n) { return n >= 0 && n <= 4294967295.0 && n == std::floor(n); };
  for (const Value& entry : ListField(*gun, "held")) {
    double n[2] = {};
    if (!NumbersOf(entry, 2, n) || !frame(n[0], 0) || !hash(n[1])) continue;
    if (!item->gun.held.empty() && n[0] <= item->gun.held.back().frame) continue;
    item->gun.held.push_back({static_cast<int>(n[0]), static_cast<uint32_t>(n[1])});
  }
  std::vector<GunHeld> held;
  auto rest = item->gun.held.cbegin();
  for (const Value& entry : ListField(*gun, "places")) {
    double n[2] = {};
    if (!NumbersOf(entry, 2, n) || !frame(n[0], 0) || !IsAPlace(n[1])) continue;
    GunHeld at{static_cast<int>(n[0]), 0, static_cast<int>(n[1])};
    for (; rest != item->gun.held.cend() && rest->frame <= at.frame; ++rest) held.push_back(*rest);
    if (held.empty() || held.back().weapon == 0 || held.back().frame > at.frame) continue;
    at.weapon = held.back().weapon;
    if (held.back().frame == at.frame) held.pop_back();
    if (held.empty() || held.back().weapon != at.weapon || held.back().place != at.place) held.push_back(at);
  }
  held.insert(held.end(), rest, item->gun.held.cend());
  item->gun.held = std::move(held);
  for (const Value& entry : ListField(*gun, "picked_up")) {
    if (!entry.is_number() || !hash(entry.as_number()) || entry.as_number() == 0) continue;
    const uint32_t weapon = static_cast<uint32_t>(entry.as_number());
    std::vector<uint32_t>& all = item->gun.picked_up;
    if (std::find(all.begin(), all.end(), weapon) == all.end()) all.push_back(weapon);
  }
  for (const Value& entry : ListField(*gun, "setups")) {
    double n[3] = {};
    if (NumbersOf(entry, 3, n) && hash(n[0]) && hash(n[1]) && whole(n[2], 0)) {
      HasSetup(&item->gun, static_cast<uint32_t>(n[0]), static_cast<uint32_t>(n[1]));
      HasTint(&item->gun, static_cast<uint32_t>(n[0]), static_cast<int>(n[2]));
    } else if (NumbersOf(entry, 2, n) && hash(n[0]) && hash(n[1])) {
      HasSetup(&item->gun, static_cast<uint32_t>(n[0]), static_cast<uint32_t>(n[1]));
    }
  }
  for (const Value& entry : ListField(*gun, "aims")) {
    double n[6] = {};
    if (!NumbersOf(entry, 6, n) || !frame(n[0], 0) || !frame(n[1], n[0]) || !whole(n[2], 0)) continue;
    if (!item->gun.aims.empty() && n[0] <= item->gun.aims.back().until) continue;
    GunAim aim;
    aim.from = static_cast<int>(n[0]);
    aim.until = static_cast<int>(n[1]);
    aim.target = static_cast<int>(n[2]);
    for (int i = 0; i < 3; ++i) aim.at[i] = static_cast<float>(n[3 + i]);
    item->gun.aims.push_back(aim);
  }
  for (const Value& entry : ListField(*gun, "shots")) {
    double n[5] = {};
    if (!NumbersOf(entry, 5, n) || !frame(n[0], 0) || !whole(n[1], 0)) continue;
    if (!item->gun.shots.empty() && n[0] < item->gun.shots.back().frame) continue;
    GunShot shot;
    shot.frame = static_cast<int>(n[0]);
    shot.target = static_cast<int>(n[1]);
    for (int i = 0; i < 3; ++i) shot.at[i] = static_cast<float>(n[2 + i]);
    item->gun.shots.push_back(shot);
  }
  for (const Value& entry : ListField(*gun, "thrown")) {
    double n[2] = {};
    if (!NumbersOf(entry, 2, n) || !hash(n[1])) continue;
    for (GunShot& shot : item->gun.shots) {
      if (shot.frame == n[0]) shot.weapon = static_cast<uint32_t>(n[1]);
    }
  }
  for (const Value& entry : ListField(*gun, "landed")) {
    double n[6] = {};
    if (!NumbersOf(entry, 6, n) || !(n[4] > 0 && n[4] <= kMostFilmSeconds) || !whole(n[5], -1)) continue;
    for (GunShot& shot : item->gun.shots) {
      if (shot.frame != n[0]) continue;
      for (int i = 0; i < 3; ++i) shot.landed.at[i] = static_cast<float>(n[1 + i]);
      shot.landed.after = static_cast<float>(n[4]);
      shot.landed.blast = static_cast<int>(n[5]);
    }
  }
  for (const Value& entry : ListField(*gun, "flights")) {
    if (!entry.is_array() || entry.items().size() != 2 || !entry.items()[0].is_number() || !entry.items()[1].is_array()) continue;
    const double shot_frame = entry.items()[0].as_number();
    const auto& raw = entry.items()[1].items();
    if (raw.empty() || (raw.size() % 7) != 0 || raw.size() / 7 > 240) continue;
    std::vector<FlightKey> keys;
    keys.reserve(raw.size() / 7);
    bool good = true;
    for (size_t k = 0; k < raw.size(); k += 7) {
      double v[7] = {};
      for (size_t j = 0; j < 7; ++j) {
        if (!raw[k + j].is_number() || !std::isfinite(raw[k + j].as_number())) {
          good = false;
          break;
        }
        v[j] = raw[k + j].as_number();
      }
      if (!good || v[0] < 0.0 || v[0] > kMostFilmSeconds || (!keys.empty() && v[0] < keys.back().after)) {
        good = false;
        break;
      }
      FlightKey fk;
      fk.after = static_cast<float>(v[0]);
      for (int i = 0; i < 3; ++i) {
        fk.at[i] = static_cast<float>(v[1 + i]);
        fk.turn[i] = static_cast<float>(v[4 + i]);
      }
      keys.push_back(fk);
    }
    if (!good || keys.empty()) continue;
    for (GunShot& shot : item->gun.shots) {
      if (shot.frame == shot_frame) shot.landed.flight = keys;
    }
  }
  for (const Value& entry : ListField(*gun, "reloads")) {
    if (!entry.is_number() || !frame(entry.as_number(), 0)) continue;
    const int f = static_cast<int>(entry.as_number());
    if (!item->gun.reloads.empty() && f <= item->gun.reloads.back()) continue;
    item->gun.reloads.push_back(f);
  }
}

// A recording made before 2026-12-22 has each moment of the player view a tick late: a script is told the view of the picture
// before it, and the recorder had noted it with the car's and the person's place in its own tick. Played back, the camera
// trembled against a car at 40 km/h by 3 cm from picture to picture; with these stamps by 0.6 (two of the person's recordings).
void StampAsDrawn(std::vector<PlayedView>* played) {
  if (played->size() < 3) return;
  std::vector<double> gaps;
  for (size_t i = 1; i < played->size(); ++i) gaps.push_back((*played)[i].frame - (*played)[i - 1].frame);
  std::nth_element(gaps.begin(), gaps.begin() + gaps.size() / 2, gaps.end());
  const double tick = gaps[gaps.size() / 2];
  double before = played->front().frame;
  for (size_t i = 1; i < played->size(); ++i) {
    double& frame = (*played)[i].frame;
    const double late = frame;
    frame = late - before <= 1.5 * tick ? before : late - tick;   // the tick before may have been missed
    before = late;
  }
  // The first is of a picture before the recording began; the one after it has its moment, unless that came much later.
  if ((*played)[1].frame <= played->front().frame) played->erase(played->begin());
}

// A player view's moments: eight finite numbers each, in the order of their frames (one not after the one before
// it is left out), a lens between 1 and 179 degrees.
void ReadPlayed(const Value& object, Item* item) {
  for (const Value& entry : ListField(object, "played")) {
    if (!entry.is_array() || entry.items().size() != 8) continue;
    double numbers[8] = {};
    bool good = true;
    for (size_t i = 0; i < 8 && good; ++i) {
      const Value& number = entry.items()[i];
      good = number.is_number() && std::isfinite(static_cast<float>(number.as_number()));
      if (good) numbers[i] = number.as_number();
    }
    if (!good || numbers[0] < 0 || numbers[0] > kMostFilmFrames || !(numbers[7] >= 1 && numbers[7] <= 179)) continue;
    if (!item->played.empty() && numbers[0] <= item->played.back().frame) continue;
    PlayedView seen;
    seen.frame = numbers[0];
    for (int i = 0; i < 3; ++i) seen.position[i] = static_cast<float>(numbers[1 + i]);
    seen.yaw = static_cast<float>(numbers[4]);
    seen.pitch = static_cast<float>(numbers[5]);
    seen.roll = static_cast<float>(numbers[6]);
    seen.fov = static_cast<float>(numbers[7]);
    item->played.push_back(seen);
  }
  // A phone's view is the director's own, noted as it was told.
  if (!BoolField(object, "played_as_drawn", false) && !item->phone_walk && !item->phone_overlay) StampAsDrawn(&item->played);
}

// A C Actor's clothes: a piece that is not two whole numbers from 1 to 2^32-1 goes; of two pieces of one item (the
// game wears an item once), the later in the file is kept, and put on last, as the store would have left the list.
// A piece of its person's look taken off is one such number, each once.
template <typename Worn>
void ReadDress(const Value& object, Worn* item) {
  for (const Value& entry : ListField(object, "dress")) {
    if (!entry.is_array() || entry.items().size() != 2) continue;
    DressPiece piece;
    if (!HashOf(entry.items()[0], &piece.item) || !HashOf(entry.items()[1], &piece.pack)) continue;
    item->dress.erase(std::remove_if(item->dress.begin(), item->dress.end(),
                                     [&](const DressPiece& other) { return other.item == piece.item; }),
                      item->dress.end());
    item->dress.push_back(piece);
  }
  for (const Value& entry : ListField(object, "undress")) {
    uint32_t one = 0;
    if (!HashOf(entry, &one)) continue;
    if (std::find(item->undress.begin(), item->undress.end(), one) == item->undress.end()) item->undress.push_back(one);
  }
  for (const Value& entry : ListField(object, "dress_parts")) {
    DressPart part;
    if (!entry.is_array() || entry.items().size() != 2 || !HashOf(entry.items()[0], &part.item) || !HashOf(entry.items()[1], &part.category)) continue;
    item->dress_parts.push_back(part);
  }
  // A recording took the strap of a gun on their back for one of their clothes.
  LeaveOutGunStraps(&item->dress);
  LeaveOutGunStraps(&item->dress_parts);
}

// The clothes an actor of a recording changes into: a set that is none keeps its place, for the numbers of those after it, and a change
// that is not two numbers, to such a set or to none there is, at no frame of a film, or not after the one before it goes.
void ReadDressTimes(const Value& object, Item* item) {
  std::vector<bool> there = {true};   // the actor's own
  for (const Value& entry : ListField(object, "dress_sets")) {
    if (item->dress_sets.size() == kMostDressSets) break;
    DressSet& set = item->dress_sets.emplace_back();
    there.push_back(entry.is_object());
    if (!entry.is_object()) continue;
    set.outfit = std::max(0, IntField(entry, "outfit", 0));
    set.outfit_given = BoolField(entry, "outfit_given", false) ? set.outfit : 0;
    ReadDress(entry, &set);
  }
  for (const Value& entry : ListField(object, "dress_at")) {
    if (!entry.is_array() || entry.items().size() != 2 || !entry.items()[0].is_number() || !entry.items()[1].is_number()) continue;
    const double frame = entry.items()[0].as_number(), set = entry.items()[1].as_number();
    if (!(frame >= 0 && frame < kMostFilmFrames) || !(set >= 0 && set < static_cast<double>(there.size())) || set != std::floor(set)) continue;
    if (!there[static_cast<size_t>(set)] || (!item->dress_at.empty() && frame <= item->dress_at.back().frame)) continue;
    item->dress_at.push_back({frame, static_cast<int>(set)});
  }
}

void ReadParts(const Value& object, Item* item) {
  for (const Value& entry : ListField(object, "parts")) {
    if (!entry.is_array() || entry.items().size() != 2) continue;
    VehiclePart part;
    if (!HashOf(entry.items()[0], &part.slot) || !HashOf(entry.items()[1], &part.item)) continue;
    auto same = std::find_if(item->parts.begin(), item->parts.end(),
                             [&](const VehiclePart& other) { return other.slot == part.slot; });
    if (same != item->parts.end()) {
      *same = part;
    } else {
      item->parts.push_back(part);
    }
  }
  // Films up to 2026-12-25 kept a chosen factory paint beside the paints it took the place of (WithChosenPart), and the
  // factory paint was the one on show.
  if (PartIn(item->parts, kFactoryPaintSlot) && PartIn(item->parts, kFirstPaintSlot)) {
    item->parts.erase(std::remove_if(item->parts.begin(), item->parts.end(), [](const VehiclePart& part) { return SetByCoat(part.slot); }),
                      item->parts.end());
  }
}

void ReadSeatPlaces(const Value& object, Item* item) {
  for (const Value& entry : ListField(object, "seat_places")) {
    const std::vector<Value>& numbers = entry.items();
    if (!entry.is_array() || numbers.size() < 5) continue;
    SeatPlace place;
    place.seat = numbers[0].as_int(0);
    float* const at[4] = {&place.at.across, &place.at.along, &place.at.up, &place.at.turn};
    bool good = place.seat > 0 && place.seat < kMostSeats;
    for (size_t i = 0; i < 4; ++i) {
      *at[i] = static_cast<float>(numbers[i + 1].as_number(NAN));
      good = good && std::fabs(*at[i]) < 100.0f;   // not so for what is no number
    }
    const bool had = std::any_of(item->seat_places.begin(), item->seat_places.end(), [&](const SeatPlace& one) { return one.seat == place.seat; });
    if (good && !had) item->seat_places.push_back(place);
  }
}

// An item's keys: in order of frame, one a frame, none before frame 0. A camera's keys keep the
// views they came with, the n-th view of the file with the n-th key; a key without a view gets a
// default one, and a view without a key goes. A light's keys keep their switches the same way; a
// key without one is on. Of two keys on one frame, the later in the file wins.
void ReadKeys(const Value& object, Item* item) {
  struct Key {
    int frame;
    CameraView view;
    uint8_t switched;
  };
  const bool camera = item->kind == ItemKind::Camera;
  const bool light = item->kind == ItemKind::Light;
  const std::vector<Value>& frames = ListField(object, "keys");
  const std::vector<Value>& views = ListField(object, "views");
  const std::vector<Value>& switches = ListField(object, "switches");
  std::vector<Key> found;
  for (size_t i = 0; i < frames.size(); ++i) {
    // A key that is not a frame a shot can have goes, and its view with it: before the first, or past the
    // longest a shot may be.
    const int frame = frames[i].as_int(-1);
    if (frame < 0 || frame >= kMostFilmFrames) continue;
    Key key{frame, CameraView{}, 1};
    if (camera && i < views.size()) key.view = ReadView(views[i]);
    if (light && i < switches.size()) {
      const Value& value = switches[i];
      key.switched = value.is_bool() ? (value.as_bool() ? 1 : 0) : (value.as_number(1) == 0 ? 0 : 1);
    }
    found.push_back(key);
  }
  std::stable_sort(found.begin(), found.end(), [](const Key& a, const Key& b) { return a.frame < b.frame; });
  item->keys.clear();
  item->views.clear();
  item->switches.clear();
  for (const Key& key : found) {
    if (!item->keys.empty() && item->keys.back() == key.frame) {
      if (camera) item->views.back() = key.view;
      if (light) item->switches.back() = key.switched;
      continue;
    }
    item->keys.push_back(key.frame);
    if (camera) item->views.push_back(key.view);
    if (light) item->switches.push_back(key.switched);
  }
}

// Everything of an item but its kind, which the caller has read already: the keys depend on it.
void ReadItem(const Value& object, Item* item) {
  const Item defaults{};
  item->id = IntField(object, "id", defaults.id);
  item->name = TextField(object, "name");
  item->detail = TextField(object, "detail");
  item->tape = IntField(object, "tape", defaults.tape);
  item->hidden = BoolField(object, "hidden", defaults.hidden);
  item->locked = BoolField(object, "locked", defaults.locked);
  item->passing = (item->kind == ItemKind::Actor || item->kind == ItemKind::Vehicle) && BoolField(object, "passing", false);
  item->stands_in = item->kind == ItemKind::Actor && BoolField(object, "stands_in", false);
  if (item->kind == ItemKind::Vehicle || (item->passing && item->kind == ItemKind::Actor)) {
    for (const Value& one : ListField(object, "away")) {
      const std::vector<Value>& frames = one.items();
      if (frames.size() < 2) continue;
      const int rode = frames.size() > 2 ? std::clamp(frames[2].as_int(0), 0, 3) : 0;
      Away gone;
      gone.from = std::clamp(frames[0].as_int(0), 0, kMostFilmFrames);
      gone.until = std::clamp(frames[1].as_int(0), 0, kMostFilmFrames);
      gone.after_ride = (rode & 1) != 0;
      gone.before_ride = (rode & 2) != 0;
      if (gone.until > gone.from) item->away.push_back(gone);
    }
  }
  // An unknown kind of light is read as a lamp: the film still opens.
  if (item->kind == ItemKind::Light) {
    item->light = defaults.light;
    if (const Value* light = object.Find("light"); light && light->is_string()) {
      LightKindFromName(light->as_string(), &item->light);
    }
    if (item->light == LightKind::Own) {
      // A preset this version does not know leaves the light the shape it says. What a file leaves out is the preset's.
      const std::string shape = TextField(object, "shape");
      if (LightPreset preset; LightPresetFromWord(TextField(object, "preset"), &preset)) {
        TakePreset(item, preset);
      } else if (shape == "spot" || shape == "softbox") {
        item->light_shape = shape == "spot" ? LightShape::Spot : LightShape::Soft;
      }
      if (const Value* colour = object.Find("colour"); colour && colour->is_string()) {
        LightColourFromText(colour->as_string(), &item->light_colour);
      }
      item->light_hue = std::clamp(FloatField(object, "hue", item->light_hue), -1.0f, 360.0f);
      item->light_saturation = std::clamp(FloatField(object, "saturation", item->light_saturation), 0.0f, 1.0f);
      item->light_camera = BoolField(object, "camera_light", false);
      item->light_bright = std::clamp(FloatField(object, "bright", item->light_bright), 0.0f, 1.0f);
      item->light_reach = std::clamp(FloatField(object, "reach", item->light_reach), kLightReachLeast, kLightReachMost);
      // Whom it goes with and shines at is seen to once every item has its id (Rigs).
      item->light_follow = std::max(0, IntField(object, "follows", 0));
      item->light_turns = BoolField(object, "turns_with", true);
      if (const std::vector<Value>& offset = ListField(object, "offset"); offset.size() == 3) {
        for (size_t i = 0; i < 3; ++i) item->light_offset[i] = std::clamp(ToFloat(&offset[i], 0.0f), -kFarthestOffset, kFarthestOffset);
      }
      if (item->light_shape != LightShape::Point || item->light_preset != LightPreset::None) {
        item->light_target = std::max(0, IntField(object, "shines_at", 0));
        item->light_yaw = static_cast<float>(std::remainder(static_cast<double>(FloatField(object, "yaw", defaults.light_yaw)), 360.0));
        item->light_pitch = std::clamp(FloatField(object, "pitch", defaults.light_pitch), -90.0f, 90.0f);
        item->light_cone = std::clamp(FloatField(object, "cone", item->light_cone), kConeLeast, kConeMost);
        item->light_edge = std::clamp(FloatField(object, "edge", item->light_edge), 0.0f, 1.0f);
        item->light_width = std::clamp(FloatField(object, "width", item->light_width), kSheetLeast, kSheetMost);
        item->light_height = std::clamp(FloatField(object, "height", item->light_height), kSheetLeast, kSheetMost);
        item->light_roll = static_cast<float>(std::remainder(static_cast<double>(FloatField(object, "rotate", 0.0f)), 360.0));
        const std::string mode = TextField(object, "mode");
        item->light_mode = mode == "characters" ? LightMode::Characters : mode == "surroundings" ? LightMode::Surroundings : LightMode::Everything;
        item->light_shadows = BoolField(object, "shadows", true);
      }
      for (int i = 0; i < kLightValueCount; ++i) {
        const LightValue value = static_cast<LightValue>(i);
        for (const Value& entry : ListField(object, std::string(LightValueName(value)) + "_keys")) {
          if (!entry.is_object()) continue;
          float number = FloatField(entry, "value", 0.0f);
          if (value == LightValue::Colour) {
            uint32_t rgb = 0;
            const Value* colour = entry.Find("colour");
            if (!colour || !colour->is_string() || !LightColourFromText(colour->as_string(), &rgb)) continue;
            number = static_cast<float>(rgb);
          }
          KeyEase ease = KeyEase::Smooth;
          if (const Value* e = entry.Find("ease"); e && e->is_string()) KeyEaseFromName(e->as_string(), &ease);
          const int frame = std::max(0, IntField(entry, "frame", 0));
          if (frame >= kMostFilmFrames) continue;
          std::vector<LookKey>& keys = LightKeysOf(*item, value);
          SetLookKey(&keys, frame, ClampLightValue(value, number), ease);
          for (LookKey& key : keys) {
            if (key.frame == frame && value != LightValue::Colour) key.bend = ReadBend(entry, "bend");
          }
        }
      }
    }
  }
  ReadKeys(object, item);
  // A way of working with an actor this version does not know is a camera of its own (its actor is
  // kept for the person to choose another way); whom is seen to once every item has its id (Rigs).
  if (item->kind == ItemKind::Camera) {
    const int bone = IntField(object, "camera_bone", 0);
    item->camera_bone = bone >= 1 && bone <= 5 ? bone : 0;
    if (const Value* rig = object.Find("rig"); rig && rig->is_string()) CameraRigFromName(rig->as_string(), &item->rig);
    item->subject = std::max(0, IntField(object, "subject", defaults.subject));
  }
  for (const Value& clip : ListField(object, "clips")) {
    if (clip.is_object()) item->clips.push_back(ReadClip(clip));
  }
  ReadXyz(object, "position", item->position);
  item->marked = BoolField(object, "marked", defaults.marked);
  item->heading = FloatField(object, "heading", defaults.heading);
  item->faced = BoolField(object, "faced", defaults.faced);
  if (item->kind == ItemKind::Prop) {
    const std::vector<Value>& tilt = ListField(object, "tilt");
    for (size_t i = 0; i < 2 && i < tilt.size(); ++i) item->tilt[i] = ClampTilt(ToFloat(&tilt[i], 0.0f));
    item->solid = BoolField(object, "solid", true);
    const std::string movie = TextField(object, "screen_movie");
    if (!movie.empty()) ScreenMovieFromText(movie, &item->screen_movie);
    item->screen_brightness = ClampScreenBrightness(FloatField(object, "screen_brightness", 1.0f));
  }
  if (item->kind == ItemKind::Actor) {
    item->aim_target = std::max(0, IntField(object, "aim_target", 0));
    item->outfit = std::max(0, IntField(object, "outfit", 0));
    item->outfit_given = BoolField(object, "outfit_given", false) ? item->outfit : 0;
    item->custom = BoolField(object, "custom", false);
    ReadDress(object, item);
    ReadDressTimes(object, item);
    item->rides = std::max(0, IntField(object, "rides", 0));
    item->seat = item->rides ? std::min(kMostSeats - 1, std::max(0, IntField(object, "seat", 0))) : 0;
    item->rides_from = item->rides ? std::max(0, FrameField(object, "rides_from", 0)) : 0;
    // Out again only after he got in: an end at or before it is none.
    item->rides_until = item->rides ? FrameField(object, "rides_until", -1) : -1;
    if (item->rides_until <= item->rides_from) item->rides_until = -1;
    for (const Value& ride : ListField(object, "later_rides")) {
      if (!ride.is_object()) continue;
      Ride one;
      one.vehicle = std::max(0, IntField(ride, "rides", 0));
      one.seat = std::max(0, IntField(ride, "seat", 0));
      one.from = std::max(0, FrameField(ride, "from", 0));
      one.until = FrameField(ride, "until", -1);
      if (one.until <= one.from) one.until = -1;
      item->later_rides.push_back(one);
    }
    if (const Value* movement = object.Find("seat_movement"); movement && movement->is_object()) {
      item->seat_body = ReadBodyUse(movement);
      item->seat_body_at = item->seat_body.has() ? std::max(0, FrameField(*movement, "at", 0)) : 0;
    }
    SettleRides(item);
    // On a vehicle only with a spot, and never while riding one.
    item->perch = item->rides ? 0 : std::max(0, IntField(object, "perch", 0));
    item->perch_spot = item->perch ? TextField(object, "perch_spot") : std::string();
    if (item->perch_spot.empty()) item->perch = 0;
    item->under = TextField(object, "under");
    ReadFaces(object, item);
    ReadPose(object, item);
    // A prop the editor does not know (a newer film's) is left out.
    item->hold_right = TextField(object, "hold_right");
    item->hold_left = TextField(object, "hold_left");
    if (!FindHandProp(item->hold_right)) item->hold_right.clear();
    if (!FindHandProp(item->hold_left)) item->hold_left.clear();
    item->floor_cash = std::clamp(IntField(object, "floor_cash", 0), 0, kMostFloorCash);
    const std::vector<Value>& aim_pt = ListField(object, "aim_point");
    if (aim_pt.size() == 3 && std::all_of(aim_pt.begin(), aim_pt.end(), [](const Value& v) { return v.is_number(); })) {
      item->aim_has_point = true;
      for (int i = 0; i < 3; ++i) item->aim_point[i] = ToFloat(&aim_pt[static_cast<size_t>(i)], 0.0f);
    }
    item->weapon = TextField(object, "weapon");
    ReadGun(object, item);
    item->dies_at = std::max(-1, FrameField(object, "dies_at", -1));
    item->killed_by = item->dies_at >= 0 ? std::max(0, IntField(object, "killed_by", 0)) : 0;
  }
  item->kit = TextField(object, "kit");
  // What can be no model's name makes no prop: the item stays, without an object.
  if (item->kind == ItemKind::Prop && !PropModelFromText(item->kit, &item->kit, nullptr)) item->kit.clear();
  ReadWalks(object, item);
  // Only a vehicle drives: drives on any other item are left out.
  if (item->kind == ItemKind::Vehicle) {
    ReadDrives(object, item);
    item->burnout_start = std::max(-1, FrameField(object, "burnout_start", -1));
    item->burnout_seconds = std::clamp(FloatField(object, "burnout_seconds", 4.5f), 0.1f, 60.0f);
    item->tune.grip = std::clamp(IntField(object, "grip", 100), 45, 150);
    item->tune.flames = std::clamp(IntField(object, "flames", 0), 0, 2);
    item->tune.size = std::clamp(IntField(object, "flame_size", 100), 25, 200);
    item->tune.interval = std::clamp(IntField(object, "flame_interval", 320), 100, 1200);
    item->tune.colour = std::clamp(IntField(object, "flame_colour", 0), 0, 4);
    item->tune.smoke_tail = std::clamp(IntField(object, "smoke_tail_ds", 25), 0, CarTune::kMaxSmokeTail);
    item->tune.smoke_light = std::clamp(IntField(object, "smoke_light", 0), 0, 6);
    item->tune.smoke_boost = std::clamp(IntField(object, "smoke_boost", 0), 0, 100);
    item->tire_smoke = std::clamp(IntField(object, "tire_smoke", 100), 0, 300);
    item->smoke_linger = std::clamp(FloatField(object, "smoke_linger", 1.8f), 0.5f, 4.0f);
    ReadCues(object, item);
    ReadParts(object, item);
    ReadSeatPlaces(object, item);
    item->spin_out = std::max(-1, FrameField(object, "spin_out", -1));
    item->engine = BoolField(object, "engine", true);
    if (const Value* switches = object.Find("vehicle_switches"); switches && switches->is_object()) {
      item->vehicle_switches.doors_open = static_cast<uint8_t>(std::clamp(IntField(*switches, "doors_open", 0), 0, (1 << kVehicleDoors) - 1));
      item->vehicle_switches.doors_shut = static_cast<uint8_t>(std::clamp(IntField(*switches, "doors_shut", 0), 0, (1 << kVehicleDoors) - 1) &
                                                               ~item->vehicle_switches.doors_open);
      item->vehicle_switches.headlights = static_cast<Headlights>(std::clamp(IntField(*switches, "headlights", 0), 0, 2));
      item->vehicle_switches.cabin_light = BoolField(*switches, "cabin_light", false);
      item->vehicle_switches.siren = BoolField(*switches, "siren", false);
      item->vehicle_switches.roof_down = BoolField(*switches, "roof_down", false);
    }
  }
  item->animation = TextField(object, "animation");
  item->speed = FloatField(object, "speed", defaults.speed);
  item->focal_mm = FloatField(object, "focal_mm", defaults.focal_mm);
  item->aperture = FloatField(object, "aperture", defaults.aperture);
  item->focus_m = FloatField(object, "focus_m", defaults.focus_m);
  item->shake = FloatField(object, "shake", defaults.shake);
  item->shake_pace = FloatField(object, "shake_pace", defaults.shake_pace);
  if (item->kind == ItemKind::Camera) {
    item->smooth = std::clamp(FloatField(object, "smooth", 0.0f), 0.0f, 1.0f);
    item->rattle = std::clamp(FloatField(object, "rattle", 0.0f), 0.0f, 1.0f);
    item->phone_flash = std::clamp(FloatField(object, "phone_flash", 0.0f), 0.0f, 1.0f);
    item->af_breathe = BoolField(object, "af_breathe", false);
    item->phone_walk = BoolField(object, "phone_walk", false);
    item->phone_overlay = BoolField(object, "phone_overlay", false);
    item->phone_portrait = BoolField(object, "phone_portrait", false);
    item->phone_seed = std::max(0, IntField(object, "phone_seed", 0));
    item->phone_pace = std::clamp(FloatField(object, "phone_pace", 1.0f), 0.5f, 1.6f);
  }
  if (item->kind == ItemKind::Camera) ReadPlayed(object, item);
  item->time_of_day = FloatField(object, "time_of_day", defaults.time_of_day);
  item->fog = FloatField(object, "fog", defaults.fog);
  item->time_scale = FloatField(object, "time_scale", defaults.time_scale);
  item->hud = BoolField(object, "hud", defaults.hud);
}

// The world the film is set up in: only what was set of it is in the file, and anything it does not say, or that no
// world has, is not set.
FilmWorld ReadWorld(const Value& object) {
  FilmWorld world;
  const float hour = FloatField(object, "hour", -1.0f);
  if (hour >= 0.0f && hour <= 24.0f) world.hour = std::min(hour, 23.999f);
  if (object.Find("clock_runs")) world.clock_runs = BoolField(object, "clock_runs", true) ? 1 : 0;
  const std::string weather = TextField(object, "weather");
  if (weather == kOwnWeather || WeatherKindOf(weather) >= 0) world.weather = weather;
  const float wetness = FloatField(object, "wetness", -1.0f);
  if (wetness >= 0.0f) world.wetness = std::min(wetness, 1.0f);
  if (object.Find("people")) world.people = BoolField(object, "people", true) ? 1 : 0;
  if (object.Find("parked")) world.parked = BoolField(object, "parked", true) ? 1 : 0;
  return world;
}

Value WorldValue(const FilmWorld& world) {
  Value out = Value::Object();
  if (world.hour >= 0) out.Set("hour", Value::Number(world.hour));
  if (world.clock_runs >= 0) out.Set("clock_runs", Value::Bool(world.clock_runs != 0));
  if (!world.weather.empty()) out.Set("weather", Value::String(world.weather));
  if (world.wetness >= 0) out.Set("wetness", Value::Number(world.wetness));
  if (world.people >= 0) out.Set("people", Value::Bool(world.people != 0));
  if (world.parked >= 0) out.Set("parked", Value::Bool(world.parked != 0));
  return out;
}

// The Look page's values, by name. A name no page has is kept: a later director's own.
FilmLook ReadLook(const Value& object) {
  FilmLook look;
  look.kept = true;
  if (const std::string lut = TextField(object, "lut_file"); IsLutName(lut)) look.lut = lut;
  for (const auto& [name, value] : object.members()) {
    if (!value.is_number() || name.empty() || look.set.size() >= 64) continue;
    if (const float set = static_cast<float>(value.as_number()); std::isfinite(set)) look.set[name] = set;
  }
  return look;
}

Value LookPageValue(const FilmLook& look) {
  Value out = Value::Object();
  for (const auto& [name, value] : look.set) out.Set(name, Value::Number(value));
  if (!look.lut.empty()) out.Set("lut_file", Value::String(look.lut));
  return out;
}

// Ids are how the editor tells shots and items apart, so each must be positive and the film's
// only one. The first to have an id keeps it; the others, in the order they come, get new ones
// above the largest in the file, or, once those would run past the largest int, the lowest free.
void GiveIds(Film* film) {
  std::set<int> in_file;
  for (const Shot& shot : film->shots) {
    if (shot.id > 0) in_file.insert(shot.id);
    for (const Item& item : shot.items) {
      if (item.id > 0) in_file.insert(item.id);
    }
  }
  long long next = in_file.empty() ? 1 : static_cast<long long>(*in_file.rbegin()) + 1;
  int lowest = 1;
  std::set<int> given;
  const auto give = [&](int* id) {
    if (*id > 0 && given.insert(*id).second) return;
    if (next <= std::numeric_limits<int>::max()) {
      *id = static_cast<int>(next++);
    } else {
      while (in_file.count(lowest) != 0 || given.count(lowest) != 0) ++lowest;
      *id = lowest;
    }
    given.insert(*id);
  };
  for (Shot& shot : film->shots) {
    give(&shot.id);
    for (Item& item : shot.items) give(&item.id);
  }
}

// A camera works with an actor or a vehicle of its own shot (core/camera_rig.h RigSubject): one with neither is a camera
// of its own. A light goes with one and shines at one the same way.
// Likewise an actor's aim_target must reference another item of its own shot.
void Rigs(Film* film) {
  for (Shot& shot : film->shots) {
    // An item added later may get the number of one that was removed: what still names that one names nobody.
    NobodyNamedWhoIsGone(&shot);
    for (Item& item : shot.items) {
      if (item.kind == ItemKind::Camera && item.subject != 0) {
        const bool there = std::any_of(shot.items.begin(), shot.items.end(), [&](const Item& other) {
          return other.id == item.subject && (other.kind == ItemKind::Actor || other.kind == ItemKind::Vehicle);
        });
        if (!there) {
          item.subject = 0;
          item.rig = CameraRig::Own;
        }
      } else if (item.kind == ItemKind::Light) {
        for (int* whom : {&item.light_follow, &item.light_target}) {
          const bool there = std::any_of(shot.items.begin(), shot.items.end(), [&](const Item& other) {
            return other.id == *whom && (other.kind == ItemKind::Actor || other.kind == ItemKind::Vehicle);
          });
          if (!there) *whom = 0;
        }
        if (item.light_follow != 0) item.light_camera = false;
      } else if (item.kind == ItemKind::Actor && item.aim_target != 0) {
        const bool valid = item.aim_target != item.id &&
                           std::any_of(shot.items.begin(), shot.items.end(), [&](const Item& other) {
                             return other.id == item.aim_target &&
                                    (other.kind == ItemKind::Actor || other.kind == ItemKind::Vehicle ||
                                     other.kind == ItemKind::Camera);
                           });
        if (!valid) item.aim_target = 0;
      }
      // An actor rides in a vehicle of his own shot. One in a vehicle that was removed goes alone: a film saved before that
      // took everyone out of it (TakeEveryoneOff) has his rides in others after it.
      const auto in_the_shot = [&](const Ride& ride) {
        return std::any_of(shot.items.begin(), shot.items.end(), [&](const Item& other) { return other.id == ride.vehicle && other.kind == ItemKind::Vehicle; });
      };
      const std::vector<Ride> rides_saved = item.kind == ItemKind::Actor ? RidesOf(item) : std::vector<Ride>{};
      const bool first_there = !rides_saved.empty() && in_the_shot(rides_saved.front());
      if (item.kind == ItemKind::Actor && item.rides != 0) {
        std::vector<Ride> rides = rides_saved;
        const auto others = std::stable_partition(rides.begin(), rides.end(), in_the_shot);
        if (others != rides.end()) {
          rides.erase(others, rides.end());
          item.rides = item.seat = item.rides_from = 0;
          item.rides_until = -1;
          item.later_rides = std::move(rides);
          SettleRides(&item);
        }
      }
      // No two on one seat at one time: the later one walks. A ride left out takes those after it along (SettleRides).
      if (item.kind == ItemKind::Actor && item.rides != 0) {
        const auto keeps = [&](const Ride& wants) {
          const bool taken = std::any_of(shot.items.begin(), shot.items.end(), [&](const Item& other) {
            if (&other >= &item || other.kind != ItemKind::Actor) return false;
            const std::vector<Ride> rides = RidesOf(other);
            return std::any_of(rides.begin(), rides.end(), [&](const Ride& ride) { return SameSeatAtOnce(ride, wants); });
          });
          return !taken;
        };
        if (!keeps(Ride{item.rides, item.seat, item.rides_from, item.rides_until})) {
          item.rides = item.seat = item.rides_from = 0;
          item.rides_until = -1;
          item.later_rides.clear();
        }
        for (size_t i = 0; i < item.later_rides.size(); ++i) {
          if (!keeps(item.later_rides[i])) {
            item.later_rides.resize(i);
            break;
          }
        }
      }
      // With the vehicle of the first ride gone no ride counted in the film as it was saved (RideRestart), and a walk with a place of
      // its own went along with the mark.
      if (!rides_saved.empty()) KeepWalksInPlace(&item, rides_saved, nullptr, first_there);
      // An actor is on a vehicle of its own shot, and no two on one spot: the later one stands on its mark.
      if (item.kind == ItemKind::Actor && item.perch != 0) {
        const bool vehicle = std::any_of(shot.items.begin(), shot.items.end(), [&](const Item& other) {
          return other.id == item.perch && other.kind == ItemKind::Vehicle;
        });
        const bool taken = std::any_of(shot.items.begin(), shot.items.end(), [&](const Item& other) {
          return &other < &item && other.kind == ItemKind::Actor && other.perch == item.perch && other.perch_spot == item.perch_spot;
        });
        if (!vehicle || taken || item.rides != 0) {
          item.perch = 0;
          item.perch_spot.clear();
        }
      }
    }
  }
}

// A value as a message names it: text in quotes, a list or an object by what it is, anything else
// as JSON writes it.
std::string Describe(const Value& value) {
  if (value.is_string()) return "\"" + value.as_string() + "\"";
  if (value.is_array()) return "a list";
  if (value.is_object()) return "an object";
  std::string text = json::Write(value);
  if (!text.empty() && text.back() == '\n') text.pop_back();
  return text;
}

std::string NumberText(double number) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.9g", number);
  return text;
}

bool Refuse(std::string* error, const std::string& reason) {
  if (error) *error = reason;
  return false;
}

}  // namespace

void NameTheRun(uint64_t run) { g_run = run; }

std::string FilmToText(const Film& film, const std::string* recovery_file, bool file_newer) {
  Value root = Value::Object();
  root.Set("format", Value::String(kFormat));
  root.Set("version", Value::Number(kVersion));
  root.Set("features", Value::Number(kFeatures));
  root.Set("title", Value::String(film.title));
  if (recovery_file) root.Set("recovery_file", Value::String(*recovery_file));
  if (recovery_file && file_newer) root.Set("recovery_file_newer", Value::Bool(true));
  root.Set("fps", Value::Number(film.fps));
  if (!film.world.empty()) root.Set("world", WorldValue(film.world));
  if (film.look.kept || !film.look.lut.empty()) root.Set("look", LookPageValue(film.look));
  Value shots = Value::Array();
  for (const Shot& shot : film.shots) shots.Push(ShotValue(shot));
  root.Set("shots", std::move(shots));
  return json::Write(root);
}

bool FilmFromText(std::string_view text, Film* film, std::string* error, std::string* recovery_file, bool* newer) {
  if (newer) *newer = false;
  Value root;
  std::string reason;
  if (!json::Parse(text, &root, &reason)) return Refuse(error, "not a GTA6 Director film (" + reason + ")");
  const Value* format = root.Find("format");
  if (!format || format->as_string() != kFormat) return Refuse(error, "not a GTA6 Director film");
  if (const Value* version = root.Find("version"); version && version->as_number(kVersion) > kVersion) {
    if (newer) *newer = true;
    return Refuse(error, "made by a newer GTA6 Director (format version " + NumberText(version->as_number()) + ")");
  }
  // One from before the file said so, as this one does.
  const Value* written_with = root.Find("features");
  const double knows = written_with ? written_with->as_number(0) : 0;
  if (newer) *newer = knows > kFeatures;
  const bool untold = knows < kSaysWhoChose;
  const std::vector<Value>& shot_values = ListField(root, "shots");
  if (shot_values.empty()) return Refuse(error, "the film has no shots");

  Film result;
  result.title = TextField(root, "title");
  if (recovery_file) {
    // Older recovery records predate file tracking. A new, explicitly
    // unsaved film must never acquire a file simply by sharing its title.
    *recovery_file = root.Find("recovery_file") ? TextField(root, "recovery_file") : result.title + ".gta6film";
  }
  result.fps = std::clamp(IntField(root, "fps", kDefaultFps), 1, kMostFps);
  if (const Value* world = root.Find("world"); world && world->is_object()) result.world = ReadWorld(*world);
  if (const Value* look = root.Find("look"); look && look->is_object()) result.look = ReadLook(*look);
  for (size_t s = 0; s < shot_values.size(); ++s) {
    const Value& shot_value = shot_values[s];
    const std::string where = "shot " + std::to_string(s + 1);
    if (!shot_value.is_object()) return Refuse(error, where + " is not an object");
    Shot shot;
    shot.id = IntField(shot_value, "id", 0);
    shot.name = TextField(shot_value, "name");
    shot.length = std::max(1, FrameField(shot_value, "length", Shot().length));
    shot.note = TextField(shot_value, "note");
    const std::vector<Value>& item_values = ListField(shot_value, "items");
    for (size_t i = 0; i < item_values.size(); ++i) {
      const Value& item_value = item_values[i];
      const std::string number = std::to_string(i + 1);
      if (!item_value.is_object()) return Refuse(error, "item " + number + " of " + where + " is not an object");
      Item item;
      if (const Value* kind = item_value.Find("kind"); kind && !KindFromName(kind->as_string(), &item.kind)) {
        return Refuse(error, "unknown item kind " + Describe(*kind) + " (" + where + ", item " + number + ")");
      }
      ReadItem(item_value, &item);
      if (knows < kKnowsWhatFlies && ListedAmongCars(item.kit)) {
        for (Drive& drive : item.drives) drive.as_a_car = drive.take.empty();
      }
      SettleDress(&item, shot.length);
      // Nearly all the looks of a recording's people were the film's own choice then.
      if (untold && (item.passing || item.stands_in) && !item.custom) item.outfit_given = item.outfit;
      // And a lead's was any of theirs, a story's outfit among them, that showed under the clothes they were recorded in: those
      // go on over their first, and what comes off of it for them is found anew.
      if (untold && !item.custom && !item.dress.empty() && IsLeadModel(ModelKey(item.kit))) {
        GiveLook(&item, 1);
        item.undress.clear();
      }
      // Every key is a frame of its shot: one at or past the end makes the shot longer.
      if (!item.keys.empty() && item.keys.back() >= shot.length) shot.length = item.keys.back() + 1;
      for (const std::vector<LookKey>* keys : {&item.light_bright_keys, &item.light_reach_keys, &item.light_colour_keys}) {
        if (!keys->empty() && keys->back().frame >= shot.length) shot.length = keys->back().frame + 1;
      }
      shot.items.push_back(std::move(item));
    }
    shot.capture_whole = BoolField(shot_value, "capture_whole", false);
    const int from = IntField(shot_value, "capture_in", -1);
    const int to = IntField(shot_value, "capture_out", -1);
    if (!shot.capture_whole && from >= 0 && to > from && from < shot.length - 1) {
      shot.capture_in = from;
      shot.capture_out = std::min(to, shot.length - 1);
    }
    for (const auto& mark : ListField(shot_value, "markers")) {
      const int frame = IntField(mark, "frame", -1);
      if (frame >= 0 && frame < shot.length) shot.markers[frame] = TextField(mark, "name");
    }
    for (const Value& entry : ListField(shot_value, "world_blasts")) {
      double n[8] = {};
      if (!NumbersOf(entry, 7, n) && !NumbersOf(entry, 8, n)) continue;   // the last where it is of a ride
      const auto whole = [](double value, double least, double most) { return value >= least && value <= most && value == std::floor(value); };
      if (!whole(n[0], 0, kMostFilmFrames) || !whole(n[1], 0, kLastBlastKind) || !(n[5] >= kLeastBlastSize * 0.99 && n[5] <= kMostBlastSize) || !whole(n[6], 0, 1e9) || !whole(n[7], 0, 1e9)) continue;
      WorldBlast blast;
      blast.frame = static_cast<int>(n[0]);
      blast.kind = static_cast<int>(n[1]);
      for (int i = 0; i < 3; ++i) blast.at[i] = static_cast<float>(n[2 + i]);
      blast.size = static_cast<float>(n[5]);
      blast.by = static_cast<int>(n[6]);
      blast.ride = static_cast<int>(n[7]);
      const bool somewhere = std::all_of(n + 2, n + 5, [](double at) { return std::fabs(at) < 1e6; });
      if (somewhere && HasBlast(shot, blast)) shot.blasts.push_back(blast);
    }
    SortBlasts(&shot.blasts);
    for (const Value& entry : ListField(shot_value, "world_things")) {
      if (WorldThing thing; ReadThing(entry, &thing) && HasThing(shot, thing)) shot.things.push_back(std::move(thing));
    }
    for (const Value& entry : ListField(shot_value, "thing_ways")) {
      if (ThingWay way; ReadThingWay(entry, &way)) shot.thing_ways.push_back(std::move(way));
    }
    for (const Value& entry : ListField(shot_value, "world_doors")) {
      WorldDoor door;
      double at[3] = {};
      const Value* place = entry.is_object() ? entry.Find("at") : nullptr;
      if (!place || !NumbersOf(*place, 3, at) || !DoorIdOf(TextField(entry, "id"), &door.id)) continue;
      if (!std::all_of(at, at + 3, [](double one) { return std::fabs(one) < 1e6; })) continue;
      for (int i = 0; i < 3; ++i) door.at[i] = static_cast<float>(at[i]);
      door.type = std::clamp(IntField(entry, "type", 0), 0, 255);
      door.stood = BoolField(entry, "stood", false);
      door.by = std::max(0, IntField(entry, "by", 0));
      door.ride = std::max(0, IntField(entry, "ride", 0));   // a film of before does not tell a ride's apart
      const std::vector<Value>& keys = ListField(entry, "keys");
      bool sound = !keys.empty() && keys.size() % 2 == 0;
      for (size_t i = 0; sound && i < keys.size(); i += 2) {
        const double frame = keys[i].as_number(-1), open = keys[i + 1].as_number(9);
        sound = frame >= 0 && frame <= kMostFilmFrames && frame == std::floor(frame) && open >= -1 && open <= 1 &&
                (door.keys.empty() || frame > door.keys.back().frame);
        if (sound) door.keys.push_back({static_cast<int>(frame), static_cast<float>(open)});
      }
      if (sound && HasDoor(shot, door)) shot.doors.push_back(std::move(door));
    }
    for (const Value& entry : ListField(shot_value, "world_skies")) {
      WorldSky sky;
      if (!entry.is_object() || !ReadSky(entry, &sky) || !HasSky(shot, sky)) continue;
      sky.by = SkyBy(shot, sky);
      shot.skies.push_back(std::move(sky));
    }
    for (const Value& entry : ListField(shot_value, "world_places")) {
      if (WorldPlace place; ReadPlace(entry, shot, &place)) shot.places.push_back(std::move(place));
    }
    for (const auto& span : ListField(shot_value, "freezes"))
      shot.HoldSpan(IntField(span, "first", 0), IntField(span, "end", 0));
    // Optional keyframeable Look & Speed-Ramp curves (backward-compatible).
    if (const Value* look = shot_value.Find("look_keys"); look && look->is_object()) {
      for (int i = 0; i < kLookChannelCount; ++i) {
        const LookChannel channel = static_cast<LookChannel>(i);
        std::vector<LookKey>& keys = LookKeysOf(shot, channel);
        ReadLookKeys(*look, LookChannelName(channel), [&](float value) { return ClampLookValue(channel, value); }, &keys);
        if (!keys.empty() && keys.back().frame >= shot.length) shot.length = keys.back().frame + 1;
      }
    }
    for (const Value& entry : ListField(shot_value, "speed_keys")) {
      if (!entry.is_object()) continue;
      const int f = std::max(0, IntField(entry, "frame", 0));
      if (f >= kMostFilmFrames) continue;
      const float spd = ClampRampSpeed(FloatField(entry, "speed", 1.0f));
      KeyEase ease = KeyEase::Smooth;
      if (const Value* e = entry.Find("ease"); e && e->is_string()) KeyEaseFromName(e->as_string(), &ease);
      SetSpeedKey(&shot.speed_keys, f, spd, ease);
      for (SpeedKey& key : shot.speed_keys) {
        if (key.frame == f) key.bend = ReadBend(entry, "bend");
      }
      if (f >= shot.length) shot.length = f + 1;
    }
    for (const Value& entry : ListField(shot_value, "overlays")) {
      Overlay overlay;
      if (shot.overlays.size() >= kMostOverlays || !OverlayFromJson(entry, &overlay)) continue;
      ReadLookKeys(entry, "amount_keys", [](float value) { return std::clamp(value, 0.0f, 100.0f); }, &overlay.amount_keys);
      const int id = overlay.id;
      const bool own = id > 0 && !OverlayOf(shot, id);
      AddOverlay(&shot, std::move(overlay));
      if (own) shot.overlays.back().id = id;
    }
    shot.dof_focus_actor = std::max(-1, IntField(shot_value, "dof_focus_actor", 0));
    shot.focus_seconds = std::clamp(FloatField(shot_value, "focus_seconds", 0.32f), 0.0f, 3.0f);
    shot.focus_offset = std::clamp(FloatField(shot_value, "focus_offset", 0), -5.0f, 5.0f);
    shot.focus_u = std::clamp(FloatField(shot_value, "focus_u", 0.5f), 0.0f, 1.0f);
    shot.focus_v = std::clamp(FloatField(shot_value, "focus_v", 0.5f), 0.0f, 1.0f);
    shot.dof_enabled = BoolField(shot_value, "dof_enabled", false);
    // Before optical pulls, a keyed rack was interpolated in metres.
    shot.optical_pull = BoolField(shot_value, "optical_pull", shot.dof_focus_keys.empty());
    shot.dof_bypass = BoolField(shot_value, "dof_bypass", false);
    shot.focus_metres = std::clamp(FloatField(shot_value, "focus_metres", 5), 0.1f, 500.0f);
    shot.blur_amount = std::clamp(FloatField(shot_value, "blur_amount", 0.5f), 0.0f, 2.0f);
    shot.bokeh_radius = std::clamp(FloatField(shot_value, "bokeh_radius", 0), 0.f, 24.f);
    shot.bokeh_highlights = std::clamp(FloatField(shot_value, "bokeh_highlights", 0.35f), 0.f, 1.f);
    const int blades = IntField(shot_value, "bokeh_blades", 0);
    shot.bokeh_blades = blades >= 3 && blades <= 9 ? blades : 0;
    KnowTheBlasts(&shot, result.fps);
    result.shots.push_back(std::move(shot));
  }
  GiveIds(&result);
  Rigs(&result);
  if (knows < kDriversStay) {
    for (Shot& shot : result.shots) {
      MendRides(&shot, result.fps);
      MendTwins(&shot, result.fps);
    }
  }
  if (film) *film = std::move(result);
  return true;
}

namespace {

// Past the string that begins at `at`; npos when it does not end.
size_t PastString(std::string_view text, size_t at) {
  for (++at; at < text.size(); ++at) {
    if (text[at] == '\\') {
      ++at;
    } else if (text[at] == '"') {
      return at + 1;
    }
  }
  return std::string_view::npos;
}

// Past the value that begins at `at`.
size_t PastValue(std::string_view text, size_t at) {
  for (int depth = 0; at < text.size();) {
    const char c = text[at];
    if (c == '"') {
      at = PastString(text, at);
      if (at == std::string_view::npos || depth == 0) return at;
      continue;
    }
    if (c == '{' || c == '[') {
      ++depth;
    } else if (c == '}' || c == ']') {
      if (depth == 0) return at;
      if (--depth == 0) return at + 1;
    } else if (depth == 0 && (c == ',' || c == ' ' || c == '\t' || c == '\r' || c == '\n')) {
      return at;
    }
    ++at;
  }
  return std::string_view::npos;
}

// The value of a member of the object `text` begins with, as it is written there; empty when it has none of that name.
std::string_view MemberIn(std::string_view text, std::string_view name) {
  const auto after_space = [&](size_t at) { return std::min(text.size(), text.find_first_not_of(" \t\r\n", at)); };
  size_t at = after_space(0);
  if (at >= text.size() || text[at] != '{') return {};
  for (;;) {
    at = after_space(at + 1);   // past the brace, or the comma
    if (at >= text.size() || text[at] != '"') return {};
    const size_t end = PastString(text, at);
    if (end == std::string_view::npos) return {};
    const std::string_view key = text.substr(at + 1, end - at - 2);
    at = after_space(end);
    if (at >= text.size() || text[at] != ':') return {};
    at = after_space(at + 1);
    const size_t past = PastValue(text, at);
    if (past == std::string_view::npos) return {};
    if (key == name) return text.substr(at, past - at);
    at = after_space(past);
    if (at >= text.size() || text[at] != ',') return {};
  }
}

// The values of the array `text` begins with, each as it is written there.
template <typename Each>
void EachIn(std::string_view text, Each&& each) {
  const auto after_space = [&](size_t at) { return std::min(text.size(), text.find_first_not_of(" \t\r\n", at)); };
  size_t at = after_space(0);
  if (at >= text.size() || text[at] != '[') return;
  for (;;) {
    at = after_space(at + 1);   // past the bracket, or the comma
    if (at >= text.size() || text[at] == ']') return;
    const size_t past = PastValue(text, at);
    if (past == std::string_view::npos || past == at) return;
    each(text.substr(at, past - at));
    at = after_space(past);
    if (at >= text.size() || text[at] != ',') return;
  }
}

std::string StringOf(std::string_view written) {
  Value value;
  return !written.empty() && json::Parse(written, &value, nullptr) ? value.as_string() : std::string();
}

}  // namespace

bool ReadFilmNames(std::string_view text, std::string* title, std::string* lut) {
  if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
  if (StringOf(MemberIn(text, "format")) != kFormat) return false;
  *title = StringOf(MemberIn(text, "title"));
  *lut = StringOf(MemberIn(MemberIn(text, "look"), "lut_file"));
  return true;
}

std::string ReadRecoveryFile(std::string_view text) { return StringOf(MemberIn(text, "recovery_file")); }
bool ReadRecoveryFileNewer(std::string_view text) { return MemberIn(text, "recovery_file_newer") == "true"; }

bool WithFilmNames(std::string_view text, const std::string& title, const std::string& lut, std::string* out) {
  const std::string_view all = text;
  if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
  if (StringOf(MemberIn(text, "format")) != kFormat) return false;
  std::string_view at[2] = {MemberIn(text, "title"), MemberIn(MemberIn(text, "look"), "lut_file")};
  const std::string* to[2] = {&title, &lut};
  if (at[0].data() > at[1].data()) {   // the first in the file first
    std::swap(at[0], at[1]);
    std::swap(to[0], to[1]);
  }
  std::string named;
  named.reserve(all.size() + title.size() + lut.size() + 16);
  const char* from = all.data();
  for (int i = 0; i < 2; ++i) {
    if (at[i].empty() || to[i]->empty()) continue;
    std::string written = json::Write(Value::String(*to[i]));
    while (!written.empty() && written.back() == '\n') written.pop_back();
    named.append(from, at[i].data());
    named += written;
    from = at[i].data() + at[i].size();
  }
  named.append(from, all.data() + all.size());
  *out = std::move(named);
  return true;
}

bool WithScreenVideos(std::string_view text, const std::function<std::string(const std::string& written)>& named, std::string* out) {
  const std::string_view all = text;
  if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
  if (StringOf(MemberIn(text, "format")) != kFormat) return false;
  std::string made;
  const char* from = all.data();
  EachIn(MemberIn(text, "shots"), [&](std::string_view shot) {
    EachIn(MemberIn(shot, "items"), [&](std::string_view item) {
      const std::string_view at = MemberIn(item, "screen_movie");
      const std::string before = StringOf(at);
      if (before.empty()) return;
      const std::string now = named(before);
      if (now == before) return;
      made.append(from, at.data());
      made += json::WriteLine(Value::String(now));
      from = at.data() + at.size();
    });
  });
  made.append(from, all.data() + all.size());
  *out = std::move(made);
  return true;
}

}  // namespace gta6d
