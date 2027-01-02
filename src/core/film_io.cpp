#include "core/film_io.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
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
#include "core/recorded_wind.h"
#include "core/vegetation_track.h"
#include "core/wheel_fx.h"
#include "core/recorded_scene.h"
#include "core/ride.h"
#include "core/scene_props.h"
#include "core/studio_light.h"
#include "core/scene_clock.h"
#include "core/thing_ways.h"
#include "core/transform_track.h"
#include "core/vehicle_kinds.h"
#include "core/vehicle_shop.h"
#include "core/vehicle_there.h"
#include "core/walk_plan.h"
#include "core/weather_kinds.h"
#include "core/world_blasts.h"
#include "core/world_effects.h"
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

// Direct streaming JSON writer matching core/json.cpp Write() formatting byte-for-byte
// without building an intermediate json::Value DOM.
constexpr double kExactWhole = 9007199254740992.0;
constexpr char kHexDigits[16] = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};

size_t FormatDouble(double number, char out[32]) {
  if (!std::isfinite(number)) {
    std::memcpy(out, "null", 4);
    return 4;
  }
  if (number == 0) {
    if (std::signbit(number)) {
      out[0] = '-';
      out[1] = '0';
      return 2;
    }
    out[0] = '0';
    return 1;
  }
  std::to_chars_result res{};
  if (std::floor(number) == number && std::fabs(number) <= kExactWhole) {
    res = std::to_chars(out, out + 32, static_cast<long long>(number));
  } else {
    res = std::to_chars(out, out + 32, number, std::chars_format::general, 9);
  }
  return static_cast<size_t>(res.ptr - out);
}

class JsonStreamWriter {
 public:
  explicit JsonStreamWriter(size_t reserve_bytes = 4096) { out_.reserve(reserve_bytes); }

  void BeginObject() {
    out_.push_back('{');
    has_items_[depth_++] = false;
  }
  void Key(std::string_view key) {
    if (has_items_[depth_ - 1]) out_.append(",\n");
    else out_.push_back('\n');
    has_items_[depth_ - 1] = true;
    Indent(depth_);
    WriteString(key);
    out_.append(": ");
  }
  void EndObject() {
    const bool had = has_items_[--depth_];
    if (had) {
      out_.push_back('\n');
      Indent(depth_);
    }
    out_.push_back('}');
  }

  void BeginArray() {
    out_.push_back('[');
    has_items_[depth_++] = false;
  }
  void NextItem() {
    if (has_items_[depth_ - 1]) out_.append(",\n");
    else out_.push_back('\n');
    has_items_[depth_ - 1] = true;
    Indent(depth_);
  }
  void EndArray() {
    const bool had = has_items_[--depth_];
    if (had) {
      out_.push_back('\n');
      Indent(depth_);
    }
    out_.push_back(']');
  }

  void BeginInlineArray() {
    out_.push_back('[');
    inline_first_ = true;
  }
  void InlineDouble(double n) {
    InlineSep();
    WriteDouble(n);
  }
  void InlineFloat(float f) {
    InlineSep();
    WriteDouble(static_cast<double>(f));
  }
  void InlineInt(int n) {
    InlineSep();
    WriteInt(n);
  }
  void InlineUint32(uint32_t n) {
    InlineSep();
    WriteUint32(n);
  }
  void EndInlineArray() { out_.push_back(']'); }

  void WriteNull() { out_.append("null"); }
  void WriteBool(bool b) { out_.append(b ? "true" : "false"); }
  void WriteInt(int n) {
    char buf[16];
    const auto res = std::to_chars(buf, buf + sizeof(buf), n);
    out_.append(buf, static_cast<size_t>(res.ptr - buf));
  }
  void WriteUint32(uint32_t n) {
    char buf[16];
    const auto res = std::to_chars(buf, buf + sizeof(buf), n);
    out_.append(buf, static_cast<size_t>(res.ptr - buf));
  }
  void WriteDouble(double n) {
    char buf[32];
    const size_t len = FormatDouble(n, buf);
    out_.append(buf, len);
  }
  void WriteFloat(float f) { WriteDouble(static_cast<double>(f)); }
  void WriteString(std::string_view text) {
    out_.push_back('"');
    size_t plain = 0;
    for (size_t i = 0; i < text.size(); ++i) {
      const unsigned char u = static_cast<unsigned char>(text[i]);
      if (u >= 0x20 && text[i] != '"' && text[i] != '\\') continue;
      if (i > plain) out_.append(text.data() + plain, i - plain);
      switch (text[i]) {
        case '"': out_.append("\\\""); break;
        case '\\': out_.append("\\\\"); break;
        case '\n': out_.append("\\n"); break;
        case '\r': out_.append("\\r"); break;
        case '\t': out_.append("\\t"); break;
        case '\b': out_.append("\\b"); break;
        case '\f': out_.append("\\f"); break;
        default: {
          char escape[6] = {'\\', 'u', '0', '0', kHexDigits[(u >> 4) & 0xF], kHexDigits[u & 0xF]};
          out_.append(escape, 6);
          break;
        }
      }
      plain = i + 1;
    }
    if (plain < text.size()) out_.append(text.data() + plain, text.size() - plain);
    out_.push_back('"');
  }
  void WriteFloatArray(const float* values, size_t count) {
    BeginInlineArray();
    for (size_t i = 0; i < count; ++i) InlineFloat(values[i]);
    EndInlineArray();
  }

  void KeyString(std::string_view k, std::string_view v) {
    Key(k);
    WriteString(v);
  }
  void KeyInt(std::string_view k, int v) {
    Key(k);
    WriteInt(v);
  }
  void KeyUint32(std::string_view k, uint32_t v) {
    Key(k);
    WriteUint32(v);
  }
  void KeyFloat(std::string_view k, float v) {
    Key(k);
    WriteFloat(v);
  }
  void KeyDouble(std::string_view k, double v) {
    Key(k);
    WriteDouble(v);
  }
  void KeyBool(std::string_view k, bool v) {
    Key(k);
    WriteBool(v);
  }
  void KeyFloatArray(std::string_view k, const float* values, size_t count) {
    Key(k);
    WriteFloatArray(values, count);
  }

  void WriteJsonValue(const Value& value) {
    switch (value.type()) {
      case Value::Type::Null:
        WriteNull();
        return;
      case Value::Type::Bool:
        WriteBool(value.as_bool());
        return;
      case Value::Type::Number:
        WriteDouble(value.as_number());
        return;
      case Value::Type::String:
        WriteString(value.as_string());
        return;
      case Value::Type::Array: {
        const std::vector<Value>& entries = value.items();
        bool all_numbers = true;
        for (const Value& item : entries) {
          if (!item.is_number()) {
            all_numbers = false;
            break;
          }
        }
        if (all_numbers) {
          BeginInlineArray();
          for (const Value& item : entries) InlineDouble(item.as_number());
          EndInlineArray();
          return;
        }
        BeginArray();
        for (const Value& item : entries) {
          NextItem();
          WriteJsonValue(item);
        }
        EndArray();
        return;
      }
      case Value::Type::Object: {
        const std::vector<std::pair<std::string, Value>>& fields = value.members();
        BeginObject();
        for (const auto& [k, v] : fields) {
          Key(k);
          WriteJsonValue(v);
        }
        EndObject();
        return;
      }
    }
  }

  std::string Finish() {
    out_.push_back('\n');
    return std::move(out_);
  }

 private:
  void Indent(int depth) { out_.append(static_cast<size_t>(depth) * 2, ' '); }
  void InlineSep() {
    if (!inline_first_) out_.append(", ");
    inline_first_ = false;
  }

  std::string out_;
  bool has_items_[64] = {};
  int depth_ = 0;
  bool inline_first_ = true;
};

// Writing.

// A key's handles (core/key_bend.h): [slope in, reach in, slope out, reach out]. Nothing for a key without any.
void WriteBend(JsonStreamWriter& w, const KeyBend& bend) {
  const float numbers[4] = {bend.in_slope, bend.in_reach, bend.out_slope, bend.out_reach};
  w.WriteFloatArray(numbers, 4);
}
// Handles by the names of the values they are on.
constexpr const char* kViewBends[kViewValueCount] = {"x", "y", "z", "yaw", "pitch", "roll", "fov"};
constexpr const char* kPoseBends[6] = {"turn-x", "turn-y", "turn-z", "move-x", "move-y", "move-z"};
void WriteBends(JsonStreamWriter& w, const KeyBend* bends, const char* const* names, int count) {
  bool any = false;
  for (int i = 0; i < count; ++i) {
    if (bends[i].bent()) {
      any = true;
      break;
    }
  }
  if (!any) return;
  w.Key("bends");
  w.BeginObject();
  for (int i = 0; i < count; ++i) {
    if (!bends[i].bent()) continue;
    w.Key(names[i]);
    WriteBend(w, bends[i]);
  }
  w.EndObject();
}

void WriteView(JsonStreamWriter& w, const CameraView& view) {
  w.BeginObject();
  w.KeyFloatArray("position", view.position, 3);
  w.KeyFloat("yaw", view.yaw);
  w.KeyFloat("pitch", view.pitch);
  w.KeyFloat("roll", view.roll);
  w.KeyFloat("fov", view.fov);
  w.KeyString("ease", KeyEaseName(view.ease));
  WriteBends(w, view.bends, kViewBends, kViewValueCount);
  // Where its camera's actor stood when it was set (core/camera_rig.h): [x, y, z, heading]. A view
  // without one is written as views were before.
  if (view.anchored) {
    const float anchor[4] = {view.anchor[0], view.anchor[1], view.anchor[2], view.anchor_heading};
    w.KeyFloatArray("anchor", anchor, 4);
  }
  w.EndObject();
}

// A take's keys, [seconds, x, y, z, heading] each; one's that rose or leaned anywhere (a vehicle, a parachute),
// [seconds, x, y, z, heading, pitch, roll] each.
void WriteBodyKeys(JsonStreamWriter& w, const std::vector<BodyKey>& take) {
  const bool tilted = std::any_of(take.begin(), take.end(), [](const BodyKey& key) { return key.pitch != 0 || key.roll != 0; });
  w.BeginArray();
  for (const BodyKey& key : take) {
    w.NextItem();
    const float numbers[7] = {key.seconds, key.place[0], key.place[1], key.place[2], key.heading, key.pitch, key.roll};
    w.WriteFloatArray(numbers, tilted ? 7 : 5);
  }
  w.EndArray();
}

// A take's real movement (core/body_use.h): {"file": its name, "track", "from": seconds, "walk_again": true, "meets": seconds,
// "died": seconds}.
void WriteBodyUseFields(JsonStreamWriter& w, const BodyUse& use) {
  w.KeyString("file", use.file);
  if (use.track > 0) w.KeyInt("track", use.track);
  if (use.from != 0.0f) w.KeyFloat("from", use.from);
  if (!use.on) w.KeyBool("walk_again", true);
  if (use.meets >= 0) w.KeyFloat("meets", use.meets);
  if (use.died >= 0) w.KeyFloat("died", use.died);
  if (use.held_until >= 0) w.KeyFloat("held_until", use.held_until);
  if (use.held_from >= 0) w.KeyFloat("held_from", use.held_from);
}

void WriteBodyUse(JsonStreamWriter& w, const BodyUse& use) {
  w.BeginObject();
  WriteBodyUseFields(w, use);
  w.EndObject();
}

// An actor's walks: [{"start": frame, "gait": "walk" | "run" | "crouch", "points": [[x, y, z], ...]}, ...], with
// "curve" (0 to 1) and "pace" (a share of the gait's speed) where they are not a straight walk at the
// gait's own pace.
void WriteWalks(JsonStreamWriter& w, const std::vector<Walk>& walks) {
  w.BeginArray();
  for (const Walk& walk : walks) {
    w.NextItem();
    w.BeginObject();
    w.KeyInt("start", walk.start);
    // A take: its name and its keys, [seconds, x, y, z, heading] each.
    if (!walk.take.empty()) {
      w.KeyString("name", walk.name);
      w.Key("take");
      WriteBodyKeys(w, walk.take);
      // Its jumps, seconds into it: only a take with some writes them.
      if (!walk.jumps.empty()) w.KeyFloatArray("jumps", walk.jumps.data(), walk.jumps.size());
      // Its climbs (core/climbs.h): only a take with some writes them.
      if (!walk.climbs.empty()) {
        w.Key("climbs");
        w.BeginArray();
        for (const WalkClimb& climb : walk.climbs) {
          w.NextItem();
          w.BeginObject();
          w.KeyFloat("from", climb.from);
          w.KeyFloat("until", climb.until);
          w.KeyString("dict", climb.dict);
          w.KeyString("clip", climb.clip);
          w.EndObject();
        }
        w.EndArray();
      }
      // Its parachute (core/chute.h): only a take with one writes it.
      if (!walk.chute.empty()) {
        w.Key("chute");
        w.BeginArray();
        for (const ChuteKey& key : walk.chute) {
          w.NextItem();
          w.BeginObject();
          w.KeyFloat("at", key.at);
          w.KeyString("is", ChuteName(key.is));
          w.EndObject();
        }
        w.EndArray();
      }
      // Its real movement: only a take recorded with one writes it.
      if (walk.body.has()) {
        w.Key("movement");
        WriteBodyUse(w, walk.body);
      }
      // One that does not go on from the walk before it: where it begins, [x, y, z, heading] from the mark.
      if (walk.apart) {
        const float from[4] = {walk.apart_place[0], walk.apart_place[1], walk.apart_place[2], walk.apart_heading};
        w.KeyFloatArray("apart", from, 4);
      }
      if (walk.under > 0) w.KeyFloat("under", walk.under);
      w.EndObject();
      continue;
    }
    w.KeyString("gait", GaitName(walk.gait));
    if (!walk.gait_keys.empty()) {
      w.Key("gait_keys");
      w.BeginArray();
      for (const GaitKey& key : walk.gait_keys) {
        w.NextItem();
        w.BeginObject();
        w.KeyInt("at", key.at);
        w.KeyString("gait", GaitName(key.gait));
        w.EndObject();
      }
      w.EndArray();
    }
    if (walk.curve != 0.0f) w.KeyFloat("curve", walk.curve);
    if (walk.pace != 1.0f) w.KeyFloat("pace", walk.pace);
    w.Key("points");
    w.BeginArray();
    for (const WalkPoint& point : walk.points) {
      w.NextItem();
      w.WriteFloatArray(point.data(), point.size());
    }
    w.EndArray();
    w.EndObject();
  }
  w.EndArray();
}

// A vehicle's drives: [{"start": frame, "points": [[x, y, z], ...], "curve": 0 to 1, "speed": m/s (0: its
// kind's own), "rolling_start": bool, "rolling_end": bool}, ...]; one recorded by hand as its name and
// keys only, as a walk's take is.
// `blows_up`: the vehicle has explosions, and its takes say which of them is their own (Drive::blown).
void WriteDrives(JsonStreamWriter& w, const std::vector<Drive>& drives, bool blows_up) {
  w.BeginArray();
  for (const Drive& drive : drives) {
    w.NextItem();
    w.BeginObject();
    w.KeyInt("start", drive.start);
    if (!drive.take.empty()) {
      w.KeyString("name", drive.name);
      w.Key("take");
      WriteBodyKeys(w, drive.take);
      if (!drive.wheels.empty()) {
        w.Key("wheel_rad_s");
        w.BeginInlineArray();
        for (const auto& wheel : drive.wheels) {
          w.InlineFloat(wheel.time);
          for (float v : wheel.omega) w.InlineFloat(v);
        }
        w.EndInlineArray();
      }
      if (!drive.rotors.empty()) {
        w.Key("rotors");
        w.BeginInlineArray();
        for (const RotorKey& key : drive.rotors) {
          w.InlineFloat(key.time);
          w.InlineFloat(key.speed);
        }
        w.EndInlineArray();
      }
      if (!drive.burnouts.empty()) w.KeyFloatArray("burnouts", drive.burnouts.data(), drive.burnouts.size());
      if (!drive.doors.empty()) {
        // The time, then how far each of the six is open, percent (core/door_track.h).
        w.Key("doors");
        w.BeginInlineArray();
        for (const DoorKey& key : drive.doors) {
          w.InlineFloat(key.time);
          for (const uint8_t open : key.doors.open) w.InlineInt(open);
        }
        w.EndInlineArray();
      }
      if (!drive.engine_off.empty()) w.KeyFloatArray("engine_off", drive.engine_off.data(), drive.engine_off.size());
      if (!drive.siren_on.empty()) w.KeyFloatArray("siren_on", drive.siren_on.data(), drive.siren_on.size());
      if (!drive.radio_on.empty()) w.KeyFloatArray("radio_on", drive.radio_on.data(), drive.radio_on.size());
      if (!drive.horn_on.empty()) w.KeyFloatArray("horn_on", drive.horn_on.data(), drive.horn_on.size());
      if (!drive.tyres.empty()) {
        // The time, then the flat ones and those on the rim, a bit a wheel (core/vehicle_damage.h).
        w.Key("tyres");
        w.BeginInlineArray();
        for (const TyreKey& key : drive.tyres) {
          w.InlineFloat(key.time);
          w.InlineInt(key.tyres.flat);
          w.InlineInt(key.tyres.gone);
        }
        w.EndInlineArray();
      }
      if (!drive.windows.empty()) {
        // The time, then those that are broken from then on, a bit a window.
        w.Key("windows");
        w.BeginInlineArray();
        for (const WindowKey& key : drive.windows) {
          w.InlineFloat(key.time);
          w.InlineInt(key.broken);
        }
        w.EndInlineArray();
      }
      if (!drive.later_damage.empty()) {
        // The time, the game's note as "condition" below, then what "found" has.
        w.KeyDouble("run", static_cast<double>(g_run));
        w.Key("later_damage");
        w.BeginInlineArray();
        for (const DamageNote& note : drive.later_damage) {
          w.InlineDouble(note.seconds);
          w.InlineInt(note.condition);
          w.InlineFloat(note.found.damage);
          w.InlineFloat(note.found.dents);
          w.InlineInt(note.found.glass ? 1 : 0);
        }
        w.EndInlineArray();
      }
      if (drive.condition != 0) {
        w.KeyInt("condition", drive.condition);
        if (drive.later_damage.empty()) w.KeyDouble("run", static_cast<double>(g_run));
        const float found[3] = {drive.found.damage, drive.found.dents, drive.found.glass ? 1.0f : 0.0f};
        w.KeyFloatArray("found", found, 3);
      }
      if (blows_up || drive.blown >= 0) w.KeyFloat("blown", std::max(-1.0f, drive.blown));
      w.EndObject();
      continue;
    }
    w.Key("points");
    w.BeginArray();
    for (const WalkPoint& point : drive.points) {
      w.NextItem();
      w.WriteFloatArray(point.data(), point.size());
    }
    w.EndArray();
    w.KeyFloat("curve", drive.curve);
    w.KeyFloat("speed", drive.speed);
    w.KeyBool("rolling_start", drive.rolling_start);
    w.KeyBool("rolling_end", drive.rolling_end);
    if (drive.as_a_car) w.KeyBool("as_a_car", true);
    w.EndObject();
  }
  w.EndArray();
}

// A vehicle's cues: [{"frame": n, "kind": "explode"}, ...].
void WriteCues(JsonStreamWriter& w, const std::vector<VehicleCue>& cues) {
  w.BeginArray();
  for (const VehicleCue& cue : cues) {
    w.NextItem();
    w.BeginObject();
    w.KeyInt("frame", cue.frame);
    w.KeyString("kind", VehicleCueName(cue.kind));
    w.EndObject();
  }
  w.EndArray();
}

// An actor's face over the film: [{"frame": n, "face": "Faces/...", "in": 60ths}, ...].
void WriteFaces(JsonStreamWriter& w, const std::vector<FaceKey>& faces) {
  w.BeginArray();
  for (const FaceKey& key : faces) {
    w.NextItem();
    w.BeginObject();
    w.KeyInt("frame", key.frame);
    w.KeyString("face", key.face);
    if (key.in) w.KeyInt("in", key.in);
    if (key.pace != 1) w.KeyFloat("pace", key.pace);
    if (key.amount != 1) w.KeyFloat("amount", key.amount);
    w.EndObject();
  }
  w.EndArray();
}

// An actor's joints as they were turned by hand: [{"joint": "l-forearm", "keys": [{"frame": n, "turn": [x, y, z], ...}]}, ...].
void WritePose(JsonStreamWriter& w, const std::vector<PoseTrack>& pose) {
  w.BeginArray();
  for (const PoseTrack& track : pose) {
    w.NextItem();
    w.BeginObject();
    w.KeyString("joint", track.joint);
    w.Key("keys");
    w.BeginArray();
    for (const PoseKey& key : track.keys) {
      w.NextItem();
      w.BeginObject();
      w.KeyInt("frame", key.frame);
      w.KeyFloatArray("turn", key.turn, 3);
      if (key.move[0] != 0 || key.move[1] != 0 || key.move[2] != 0) w.KeyFloatArray("move", key.move, 3);
      if (key.ease != KeyEase::Smooth) w.KeyString("ease", KeyEaseName(key.ease));
      WriteBends(w, key.bends, kPoseBends, 6);
      w.EndObject();
    }
    w.EndArray();
    w.EndObject();
  }
  w.EndArray();
}

void WriteParts(JsonStreamWriter& w, const std::vector<VehiclePart>& parts) {
  w.BeginArray();
  for (const VehiclePart& part : parts) {
    w.NextItem();
    w.BeginInlineArray();
    w.InlineUint32(part.slot);
    w.InlineUint32(part.item);
    w.EndInlineArray();
  }
  w.EndArray();
}

void WriteSeatPlaces(JsonStreamWriter& w, const std::vector<SeatPlace>& places) {
  w.BeginArray();
  for (const SeatPlace& place : places) {
    w.NextItem();
    const float numbers[5] = {static_cast<float>(place.seat), place.at.across, place.at.along, place.at.up, place.at.turn};
    w.WriteFloatArray(numbers, 5);
  }
  w.EndArray();
}

// A C Actor's clothes (core/dress.h): [item, pack] a piece, in the order they are put on.
void WriteDressList(JsonStreamWriter& w, const std::vector<DressPiece>& dress) {
  w.BeginArray();
  for (const DressPiece& piece : dress) {
    w.NextItem();
    w.BeginInlineArray();
    w.InlineUint32(piece.item);
    w.InlineUint32(piece.pack);
    w.EndInlineArray();
  }
  w.EndArray();
}

// What an actor, or one of its further sets of clothes, wears over its look and has taken off of it.
template <typename Worn>
void WriteDress(JsonStreamWriter& w, const Worn& worn) {
  if (!worn.dress.empty()) {
    w.Key("dress");
    WriteDressList(w, worn.dress);
  }
  if (!worn.undress.empty()) {
    w.Key("undress");
    w.BeginInlineArray();
    for (const uint32_t one : worn.undress) w.InlineUint32(one);
    w.EndInlineArray();
  }
  bool has_parts = false;
  for (const DressPart& part : worn.dress_parts) {
    if (std::any_of(worn.dress.begin(), worn.dress.end(), [&](const DressPiece& piece) { return piece.item == part.item; })) {
      has_parts = true;
      break;
    }
  }
  if (has_parts) {
    w.Key("dress_parts");
    w.BeginArray();
    for (const DressPart& part : worn.dress_parts) {
      if (std::none_of(worn.dress.begin(), worn.dress.end(), [&](const DressPiece& piece) { return piece.item == part.item; })) continue;
      w.NextItem();
      w.BeginInlineArray();
      w.InlineUint32(part.item);
      w.InlineUint32(part.category);
      w.EndInlineArray();
    }
    w.EndArray();
  }
}

// The clothes an actor of a recording changes into, and when (Item::dress_at): [frame, set], 0 the actor's own.
void WriteDressTimes(JsonStreamWriter& w, const Item& item) {
  if (item.custom || item.dress_at.empty()) return;
  const std::vector<DressTime> times = DressTimesOf(item);
  if (times.empty()) return;
  w.Key("dress_sets");
  w.BeginArray();
  for (const DressSet& set : item.dress_sets) {
    w.NextItem();
    w.BeginObject();
    if (set.outfit > 0) w.KeyInt("outfit", set.outfit);
    if (set.outfit > 0 && set.outfit == set.outfit_given) w.KeyBool("outfit_given", true);
    WriteDress(w, set);
    w.EndObject();
  }
  w.EndArray();
  w.Key("dress_at");
  w.BeginArray();
  for (const DressTime& time : times) {
    w.NextItem();
    w.BeginInlineArray();
    w.InlineDouble(std::round(time.frame * 1000) / 1000);
    w.InlineInt(time.set);
    w.EndInlineArray();
  }
  w.EndArray();
}

// A recording's gun on an actor (Item::gun, core/gunplay.h). Only what it has is written.
void WriteGun(JsonStreamWriter& w, const Gunplay& gun) {
  w.BeginObject();
  if (!gun.held.empty()) {
    bool has_places = false;
    {
      const GunHeld* before = nullptr;
      for (const GunHeld& one : gun.held) {
        const bool another = !before || before->weapon != one.weapon;
        if (one.place != (another ? kAtTheRightHand : before->place)) {
          has_places = true;
          break;
        }
        before = &one;
      }
    }
    w.Key("held");
    w.BeginArray();
    {
      const GunHeld* before = nullptr;
      for (const GunHeld& one : gun.held) {
        if (!before || before->weapon != one.weapon) {
          w.NextItem();
          w.BeginInlineArray();
          w.InlineInt(one.frame);
          w.InlineUint32(one.weapon);
          w.EndInlineArray();
        }
        before = &one;
      }
    }
    w.EndArray();
    if (has_places) {
      w.Key("places");
      w.BeginArray();
      const GunHeld* before = nullptr;
      for (const GunHeld& one : gun.held) {
        const bool another = !before || before->weapon != one.weapon;
        if (one.place != (another ? kAtTheRightHand : before->place)) {
          w.NextItem();
          w.BeginInlineArray();
          w.InlineInt(one.frame);
          w.InlineInt(one.place);
          w.EndInlineArray();
        }
        before = &one;
      }
      w.EndArray();
    }
    if (!gun.picked_up.empty()) {
      w.Key("picked_up");
      w.BeginInlineArray();
      for (const uint32_t weapon : gun.picked_up) w.InlineUint32(weapon);
      w.EndInlineArray();
    }
  }
  if (!gun.setups.empty()) {
    bool any_setup_or_tint = false;
    bool any_parts = false;
    for (const GunSetup& has : gun.setups) {
      if (has.setup != 0 || has.tint > 0) any_setup_or_tint = true;
      if (!has.parts.empty()) any_parts = true;
    }
    if (any_setup_or_tint) {
      w.Key("setups");
      w.BeginArray();
      for (const GunSetup& has : gun.setups) {
        if (has.setup == 0 && has.tint <= 0) continue;
        w.NextItem();
        w.BeginInlineArray();
        w.InlineUint32(has.weapon);
        w.InlineUint32(has.setup);
        if (has.tint > 0) w.InlineInt(has.tint);
        w.EndInlineArray();
      }
      w.EndArray();
    }
    if (any_parts) {
      w.Key("weapon_parts");
      w.BeginArray();
      for (const GunSetup& has : gun.setups) {
        if (has.parts.empty()) continue;
        w.NextItem();
        w.BeginInlineArray();
        w.InlineUint32(has.weapon);
        for (const uint32_t part : has.parts) w.InlineUint32(part);
        w.EndInlineArray();
      }
      w.EndArray();
    }
  }
  if (!gun.aims.empty()) {
    w.Key("aims");
    w.BeginArray();
    for (const GunAim& aim : gun.aims) {
      w.NextItem();
      w.BeginInlineArray();
      w.InlineInt(aim.from);
      w.InlineInt(aim.until);
      w.InlineInt(aim.target);
      for (const float at : aim.at) w.InlineFloat(at);
      w.EndInlineArray();
    }
    w.EndArray();
  }
  if (!gun.shots.empty()) {
    bool has_thrown = false, has_landed = false, has_flights = false;
    w.Key("shots");
    w.BeginArray();
    for (const GunShot& shot : gun.shots) {
      if (shot.weapon != 0) has_thrown = true;
      if (shot.landed.known()) has_landed = true;
      if (!shot.landed.flight.empty()) has_flights = true;
      w.NextItem();
      w.BeginInlineArray();
      w.InlineInt(shot.frame);
      w.InlineInt(shot.target);
      for (const float at : shot.at) w.InlineFloat(at);
      w.EndInlineArray();
    }
    w.EndArray();
    if (has_thrown) {
      w.Key("thrown");
      w.BeginArray();
      for (const GunShot& shot : gun.shots) {
        if (shot.weapon == 0) continue;
        w.NextItem();
        w.BeginInlineArray();
        w.InlineInt(shot.frame);
        w.InlineUint32(shot.weapon);
        w.EndInlineArray();
      }
      w.EndArray();
    }
    if (has_landed) {
      w.Key("landed");
      w.BeginArray();
      for (const GunShot& shot : gun.shots) {
        if (!shot.landed.known()) continue;
        w.NextItem();
        w.BeginInlineArray();
        w.InlineInt(shot.frame);
        for (const float at : shot.landed.at) w.InlineFloat(at);
        w.InlineFloat(shot.landed.after);
        w.InlineInt(shot.landed.blast);
        w.EndInlineArray();
      }
      w.EndArray();
    }
    if (has_flights) {
      w.Key("flights");
      w.BeginArray();
      for (const GunShot& shot : gun.shots) {
        if (shot.landed.flight.empty()) continue;
        w.NextItem();
        w.BeginArray();
        w.NextItem();
        w.WriteInt(shot.frame);
        w.NextItem();
        w.BeginInlineArray();
        for (const FlightKey& key : shot.landed.flight) {
          w.InlineFloat(key.after);
          for (const float v : key.at) w.InlineFloat(v);
          for (const float v : key.turn) w.InlineFloat(v);
        }
        w.EndInlineArray();
        w.EndArray();
      }
      w.EndArray();
    }
  }
  if (!gun.reloads.empty()) {
    w.Key("reloads");
    w.BeginInlineArray();
    for (const int frame : gun.reloads) w.InlineInt(frame);
    w.EndInlineArray();
  }
  w.EndObject();
}

// A player view's moments (Item::played), each [frame, x, y, z, yaw, pitch, roll, fov].
void WritePlayed(JsonStreamWriter& w, const std::vector<PlayedView>& played) {
  w.BeginArray();
  for (const PlayedView& seen : played) {
    w.NextItem();
    w.BeginInlineArray();
    w.InlineDouble(seen.frame);
    for (const float at : seen.position) w.InlineFloat(at);
    w.InlineFloat(seen.yaw);
    w.InlineFloat(seen.pitch);
    w.InlineFloat(seen.roll);
    w.InlineFloat(seen.fov);
    w.EndInlineArray();
  }
  w.EndArray();
}

void WriteLookKeys(JsonStreamWriter& w, const std::vector<LookKey>& keys) {
  w.BeginArray();
  for (const LookKey& k : keys) {
    w.NextItem();
    w.BeginObject();
    w.KeyInt("frame", k.frame);
    w.KeyFloat("value", k.value);
    if (k.ease != KeyEase::Smooth) w.KeyString("ease", KeyEaseName(k.ease));
    if (k.bend.bent()) {
      w.Key("bend");
      WriteBend(w, k.bend);
    }
    w.EndObject();
  }
  w.EndArray();
}

void WriteSpeedKeys(JsonStreamWriter& w, const std::vector<SpeedKey>& keys) {
  w.BeginArray();
  for (const SpeedKey& k : keys) {
    w.NextItem();
    w.BeginObject();
    w.KeyInt("frame", k.frame);
    w.KeyFloat("speed", k.speed);
    if (k.ease != KeyEase::Smooth) w.KeyString("ease", KeyEaseName(k.ease));
    if (k.bend.bent()) {
      w.Key("bend");
      WriteBend(w, k.bend);
    }
    w.EndObject();
  }
  w.EndArray();
}

void WriteItem(JsonStreamWriter& w, const Item& item) {
  w.BeginObject();
  w.KeyInt("id", item.id);
  w.KeyString("kind", KindName(item.kind));
  w.KeyString("name", item.name);
  w.KeyString("detail", item.detail);
  w.KeyInt("tape", item.tape);
  w.KeyBool("hidden", item.hidden);
  w.KeyBool("locked", item.locked);
  if (item.passing) w.KeyBool("passing", true);
  // Only one who was gone for a while between two takes writes when: [[from, until], ...], and after those two whether a ride
  // ended there (1), began there (2), or both (3). A vehicle writes when the game had it not.
  if ((item.passing || item.kind == ItemKind::Vehicle) && !item.away.empty()) {
    w.Key("away");
    w.BeginArray();
    for (const Away& gone : item.away) {
      w.NextItem();
      w.BeginInlineArray();
      w.InlineInt(gone.from);
      w.InlineInt(gone.until);
      if (gone.after_ride || gone.before_ride) w.InlineInt((gone.after_ride ? 1 : 0) + (gone.before_ride ? 2 : 0));
      w.EndInlineArray();
    }
    w.EndArray();
  }
  if (item.stands_in) w.KeyBool("stands_in", true);
  w.Key("keys");
  w.BeginInlineArray();
  for (const int key : item.keys) w.InlineInt(key);
  w.EndInlineArray();
  w.Key("views");
  w.BeginArray();
  for (const CameraView& view : item.views) {
    w.NextItem();
    WriteView(w, view);
  }
  w.EndArray();
  // A camera that works with an actor (core/camera_rig.h): how, and whom. One of its own with none is
  // written as cameras were before.
  if (item.kind == ItemKind::Camera) {
    if (item.camera_bone) w.KeyInt("camera_bone", item.camera_bone);
    if (item.rig != CameraRig::Own) w.KeyString("rig", CameraRigName(item.rig));
    if (item.subject != 0) w.KeyInt("subject", item.subject);
    if (item.has_rig_view) {
      w.Key("rig_view");
      WriteView(w, item.rig_view);
      if (item.rig_frame != 0.0) w.KeyDouble("rig_frame", item.rig_frame);
    }
    if (item.orbit_speed != 25.0f) w.KeyFloat("orbit_speed", item.orbit_speed);
  }
  // A light: which kind of the level's lights it is, and its switch at each key (1 on, 0 off).
  if (item.kind == ItemKind::Light) {
    w.KeyString("light", LightKindName(item.light));
    w.Key("switches");
    w.BeginInlineArray();
    for (size_t i = 0; i < item.keys.size(); ++i) {
      w.InlineInt(i < item.switches.size() && item.switches[i] == 0 ? 0 : 1);
    }
    w.EndInlineArray();
    // One of the film's own (core/own_light.h): what it is like, as nothing in the level says.
    if (item.light == LightKind::Own) {
      char colour[16];
      std::snprintf(colour, sizeof(colour), "#%06X", static_cast<unsigned>(item.light_colour & 0xFFFFFFu));
      w.KeyString("colour", colour);
      w.KeyFloat("bright", item.light_bright);
      w.KeyFloat("reach", item.light_reach);
      if (item.light_hue >= 0) {
        w.KeyFloat("hue", item.light_hue);
        w.KeyFloat("saturation", item.light_saturation);
      }
      if (item.light_camera) w.KeyBool("camera_light", true);
      if (item.light_follow != 0) {
        w.KeyInt("follows", item.light_follow);
        if (!item.light_turns) w.KeyBool("turns_with", false);
        w.KeyFloatArray("offset", item.light_offset, 3);
      }
      const LightPresetInfo* preset = LightPresetOf(item.light_preset);
      if (preset) w.KeyString("preset", preset->word);
      // One with a direction, or one that can become one: what a point light does not have.
      if (item.light_shape != LightShape::Point || preset) {
        if (item.light_shape != LightShape::Point) w.KeyString("shape", item.light_shape == LightShape::Spot ? "spot" : "softbox");
        if (item.light_target != 0) w.KeyInt("shines_at", item.light_target);
        w.KeyFloat("yaw", item.light_yaw);
        w.KeyFloat("pitch", item.light_pitch);
        w.KeyFloat("cone", item.light_cone);
        w.KeyFloat("edge", item.light_edge);
        w.KeyFloat("width", item.light_width);
        w.KeyFloat("height", item.light_height);
        if (item.light_roll != 0) w.KeyFloat("rotate", item.light_roll);
        if (item.light_mode != LightMode::Everything) {
          w.KeyString("mode", item.light_mode == LightMode::Characters ? "characters" : "surroundings");
        }
        if (!item.light_shadows) w.KeyBool("shadows", false);
      }
      // Its keys, where it has any: how bright, how far and what colour over the film.
      if (!item.light_bright_keys.empty()) {
        w.Key("bright_keys");
        WriteLookKeys(w, item.light_bright_keys);
      }
      if (!item.light_reach_keys.empty()) {
        w.Key("reach_keys");
        WriteLookKeys(w, item.light_reach_keys);
      }
      if (!item.light_colour_keys.empty()) {
        w.Key("colour_keys");
        w.BeginArray();
        for (const LookKey& key : item.light_colour_keys) {
          w.NextItem();
          w.BeginObject();
          w.KeyInt("frame", key.frame);
          std::snprintf(colour, sizeof(colour), "#%06X", static_cast<unsigned>(ClampLightValue(LightValue::Colour, key.value)));
          w.KeyString("colour", colour);
          if (key.ease != KeyEase::Smooth) w.KeyString("ease", KeyEaseName(key.ease));
          w.EndObject();
        }
        w.EndArray();
      }
    }
  }
  w.Key("clips");
  w.BeginArray();
  for (const Clip& clip : item.clips) {
    w.NextItem();
    w.BeginObject();
    w.KeyInt("start", clip.start);
    w.KeyInt("length", clip.length);
    w.KeyString("label", clip.label);
    // How it is performed, only what is not as the game plays it: a plain clip is written as clips
    // were before they had any of it.
    if (ClipSpeed(clip.speed) != 1.0f) w.KeyFloat("speed", ClipSpeed(clip.speed));
    if (clip.reverse) w.KeyBool("reverse", true);
    if (clip.in > 0) w.KeyInt("in", clip.in);
    if (clip.hold) w.KeyBool("hold", true);
    if (clip.to_end) w.KeyBool("to_end", true);
    if (clip.ease_in) w.KeyBool("ease_in", true);
    if (clip.ease_out) w.KeyBool("ease_out", true);
    if (clip.upper_body) w.KeyBool("upper_body", true);
    w.EndObject();
  }
  w.EndArray();
  w.KeyFloatArray("position", item.position, 3);
  w.KeyBool("marked", item.marked);
  w.KeyFloat("heading", item.heading);
  w.KeyBool("faced", item.faced);
  // A prop (core/scene_props.h), only what is not as one is put down first.
  if (item.kind == ItemKind::Prop) {
    if (item.tilt[0] != 0 || item.tilt[1] != 0) w.KeyFloatArray("tilt", item.tilt, 2);
    if (!item.solid) w.KeyBool("solid", false);
    if (!item.screen_movie.empty()) w.KeyString("screen_movie", item.screen_movie);
    const float brightness = ClampScreenBrightness(item.screen_brightness);
    if (std::fabs(brightness - 1.0f) > 1e-3f) w.KeyFloat("screen_brightness", brightness);
  } else if (item.kind == ItemKind::Vehicle && (item.tilt[0] != 0 || item.tilt[1] != 0)) {
    w.KeyFloatArray("tilt", item.tilt, 2);
  }
  if ((item.kind == ItemKind::Vehicle || item.kind == ItemKind::Prop) && !item.transform_keys.empty()) {
    w.Key("transform_keys");
    w.BeginArray();
    for (const TransformKey& key : item.transform_keys) {
      w.NextItem();
      w.BeginArray();
      w.NextItem(); w.WriteInt(key.frame);
      for (int k = 0; k < 3; ++k) { w.NextItem(); w.WriteFloat(key.position[k]); }
      w.NextItem(); w.WriteFloat(key.heading);
      w.NextItem(); w.WriteFloat(key.pitch);
      w.NextItem(); w.WriteFloat(key.roll);
      if (key.ease != KeyEase::Smooth || key.mask != kTransformAxisAll) {
        w.NextItem(); w.WriteString(KeyEaseName(key.ease));
        if (key.mask != kTransformAxisAll) {
          w.NextItem(); w.WriteInt(key.mask);
        }
      }
      w.EndArray();
    }
    w.EndArray();
  }
  if (item.kind == ItemKind::Actor) {
    if (item.aim_target > 0) w.KeyInt("aim_target", item.aim_target);
    if (item.aim_has_point) w.KeyFloatArray("aim_point", item.aim_point, 3);
    if (item.outfit > 0) w.KeyInt("outfit", item.outfit);
    if (item.outfit > 0 && item.outfit == item.outfit_given) w.KeyBool("outfit_given", true);
    // A C Actor, and what it wears over its person and has taken off of it (core/dress.h): only an actor that has
    // any writes them, so a film without one is written as before.
    if (item.custom) w.KeyBool("custom", true);
    WriteDress(w, item);
    WriteDressTimes(w, item);
    if (item.rides > 0) {
      w.KeyInt("rides", item.rides);
      if (item.seat > 0) w.KeyInt("seat", item.seat);
      if (item.rides_from > 0) w.KeyInt("rides_from", item.rides_from);
      if (item.rides_until > item.rides_from) w.KeyInt("rides_until", item.rides_until);
      // Only an actor that rides again writes when.
      if (!item.later_rides.empty()) {
        w.Key("later_rides");
        w.BeginArray();
        for (const Ride& ride : item.later_rides) {
          w.NextItem();
          w.BeginObject();
          w.KeyInt("rides", ride.vehicle);
          if (ride.seat > 0) w.KeyInt("seat", ride.seat);
          w.KeyInt("from", ride.from);
          if (ride.until > ride.from) w.KeyInt("until", ride.until);
          w.EndObject();
        }
        w.EndArray();
      }
      // The real movement of a recording in the seat: only an actor with one writes it, and the frame it begins at.
      if (item.seat_body.has()) {
        w.Key("seat_movement");
        w.BeginObject();
        WriteBodyUseFields(w, item.seat_body);
        if (item.seat_body_at > 0) w.KeyInt("at", item.seat_body_at);
        w.EndObject();
      }
    }
    // Only an actor on a vehicle writes which and where.
    if (item.perch > 0 && !item.perch_spot.empty()) {
      w.KeyInt("perch", item.perch);
      w.KeyString("perch_spot", item.perch_spot);
    }
    if (!item.under.empty()) w.KeyString("under", item.under);
    // Only an actor with something in a hand, or cash around it, writes it.
    if (!item.faces.empty()) {
      w.Key("faces");
      WriteFaces(w, item.faces);
    }
    if (!item.pose.empty()) {
      w.Key("pose");
      WritePose(w, item.pose);
    }
    if (!item.hold_right.empty()) w.KeyString("hold_right", item.hold_right);
    if (!item.hold_left.empty()) w.KeyString("hold_left", item.hold_left);
    if (item.floor_cash > 0) w.KeyInt("floor_cash", item.floor_cash);
    // Only an actor with a weapon of the director's choosing writes it.
    if (!item.weapon.empty()) w.KeyString("weapon", item.weapon);
    // And only one that plays a recording's gun, or is shot dead in one.
    if (!item.gun.empty()) {
      w.Key("gun");
      WriteGun(w, item.gun);
    }
    if (item.dies_at >= 0) {
      w.KeyInt("dies_at", item.dies_at);
      if (item.killed_by > 0) w.KeyInt("killed_by", item.killed_by);
    }
  }
  w.KeyString("kit", item.kit);
  // Only an item that has walks writes them: a film without any is written as before walks were.
  if (!item.walks.empty()) {
    w.Key("walks");
    WriteWalks(w, item.walks);
  }
  // The same for drives: a film without any is written as before drives were.
  if (!item.drives.empty()) {
    w.Key("drives");
    WriteDrives(w, item.drives, !item.cues.empty());
  }
  if (item.burnout_start >= 0) {
    w.KeyInt("burnout_start", item.burnout_start);
    w.KeyFloat("burnout_seconds", item.burnout_seconds);
  }
  if (item.tune.grip != 100) w.KeyInt("grip", item.tune.grip);
  if (item.tune.flames) w.KeyInt("flames", item.tune.flames);
  if (item.tune.size != 100) w.KeyInt("flame_size", item.tune.size);
  if (item.tune.interval != 320) w.KeyInt("flame_interval", item.tune.interval);
  if (item.tune.colour) w.KeyInt("flame_colour", item.tune.colour);
  if (item.tune.smoke_tail != 25) w.KeyInt("smoke_tail_ds", item.tune.smoke_tail);
  if (item.tune.smoke_light) w.KeyInt("smoke_light", item.tune.smoke_light);
  if (item.tune.smoke_boost != CarTune::kStockSmoke) w.KeyInt("smoke_boost", item.tune.smoke_boost);
  if (item.tire_smoke != 100) w.KeyInt("tire_smoke", item.tire_smoke);
  if (item.smoke_linger != 1.8f) w.KeyFloat("smoke_linger", item.smoke_linger);
  if (!item.cues.empty()) {
    w.Key("cues");
    WriteCues(w, item.cues);
  }
  // A vehicle's look, [slot, item] a part: only once it is known (a film from before is written as before).
  if (!item.parts.empty()) {
    w.Key("parts");
    WriteParts(w, item.parts);
  }
  // Where people sat in it, [seat, across, along, up, turn] a seat: only one a recording saw them in.
  if (!item.seat_places.empty()) {
    w.Key("seat_places");
    WriteSeatPlaces(w, item.seat_places);
  }
  // Written only switched off: a film of on engines is written as before engines were.
  if (item.spin_out >= 0) w.KeyInt("spin_out", item.spin_out);
  if (!item.engine) w.KeyBool("engine", false);
  if (!item.vehicle_switches.Default()) {
    w.Key("vehicle_switches");
    w.BeginObject();
    w.KeyInt("doors_open", item.vehicle_switches.doors_open);
    if (item.vehicle_switches.doors_shut) w.KeyInt("doors_shut", item.vehicle_switches.doors_shut);
    w.KeyInt("headlights", static_cast<int>(item.vehicle_switches.headlights));
    if (item.vehicle_switches.indicators != Indicators::Off) {
      w.KeyInt("indicators", static_cast<int>(item.vehicle_switches.indicators));
    }
    w.KeyBool("cabin_light", item.vehicle_switches.cabin_light);
    w.KeyBool("siren", item.vehicle_switches.siren);
    w.KeyBool("roof_down", item.vehicle_switches.roof_down);
    if (item.vehicle_switches.searchlight) w.KeyBool("searchlight", true);
    if (item.vehicle_switches.drift) w.KeyBool("drift", true);
    w.EndObject();
  }
  w.KeyString("animation", item.animation);
  w.KeyFloat("speed", item.speed);
  w.KeyFloat("focal_mm", item.focal_mm);
  w.KeyFloat("aperture", item.aperture);
  w.KeyFloat("focus_m", item.focus_m);
  w.KeyFloat("shake", item.shake);
  if (item.shake_pace != 1.0f) w.KeyFloat("shake_pace", item.shake_pace);
  if (item.smooth > 0.0f) w.KeyFloat("smooth", item.smooth);
  if (item.rattle > 0.0f) w.KeyFloat("rattle", item.rattle);
  if (item.phone_flash > 0.0f) w.KeyFloat("phone_flash", item.phone_flash);
  if (item.af_breathe) w.KeyBool("af_breathe", true);
  if (item.phone_walk) w.KeyBool("phone_walk", true);
  if (item.phone_overlay) w.KeyBool("phone_overlay", true);
  if (item.phone_portrait) w.KeyBool("phone_portrait", true);
  if (item.phone_seed > 0) w.KeyInt("phone_seed", item.phone_seed);
  if (item.phone_pace != 1.0f) w.KeyFloat("phone_pace", item.phone_pace);
  // Only a player view has it: a film of cameras with keys is written as before.
  if (!item.played.empty()) {
    w.Key("played");
    WritePlayed(w, item.played);
    w.KeyBool("played_as_drawn", true);
  }
  w.KeyFloat("time_of_day", item.time_of_day);
  w.KeyFloat("fog", item.fog);
  w.KeyFloat("time_scale", item.time_scale);
  w.KeyBool("hud", item.hud);
  w.EndObject();
}

// A pose's place to the millimetre and its turn to four places, which is finer than it was recorded and keeps the text short.
void WritePoseInline(JsonStreamWriter& w, const ThingPose& pose) {
  for (const float at : pose.at) w.InlineDouble(std::round(static_cast<double>(at) * 1e3) / 1e3);
  for (const float part : pose.turn) w.InlineDouble(std::round(static_cast<double>(part) * 1e4) / 1e4);
}
// A thing of the map: {"id", "model": 16 digits each, "at": its first [x, y, z] and [x, y, z, w] of its turn, "stood", "ends", "by",
// "ride", "keys": [frame and seven numbers as "at" has them, for each key], "gone": [which of the keys, from 0, have it hidden or taken
// away]}. The last is only there where it was so: a version before it reads the rest, and shows the thing all the time.
void WriteThing(JsonStreamWriter& w, const WorldThing& thing) {
  w.BeginObject();
  w.KeyString("id", DoorIdText(thing.id));
  w.KeyString("model", DoorIdText(thing.model));
  w.Key("at");
  w.BeginInlineArray();
  WritePoseInline(w, thing.home);
  w.EndInlineArray();
  if (thing.stood) w.KeyBool("stood", true);
  if (thing.ends) w.KeyBool("ends", true);
  if (thing.by != 0) w.KeyInt("by", thing.by);
  if (thing.ride != 0) w.KeyInt("ride", thing.ride);
  w.Key("keys");
  w.BeginInlineArray();
  for (const WorldThingKey& key : thing.keys) {
    w.InlineInt(key.frame);
    WritePoseInline(w, key.pose);
  }
  w.EndInlineArray();
  if (std::any_of(thing.keys.begin(), thing.keys.end(), [](const WorldThingKey& key) { return key.gone; })) {
    w.Key("gone");
    w.BeginInlineArray();
    for (size_t i = 0; i < thing.keys.size(); ++i) {
      if (thing.keys[i].gone) w.InlineInt(static_cast<int>(i));
    }
    w.EndInlineArray();
  }
  w.EndObject();
}

// A loose mission/script prop or elevator cab path (core/thing_ways.h).
void WriteThingWay(JsonStreamWriter& w, const ThingWay& way) {
  w.BeginObject();
  w.KeyInt("frame", way.frame);
  w.KeyString("model", DoorIdText(way.model));
  if (way.kind != 0) w.KeyUint32("kind", way.kind);
  if (way.tag != 0) w.KeyUint32("tag", way.tag);
  if (way.stays) w.KeyBool("stays", true);
  w.Key("keys");
  w.BeginInlineArray();
  for (const ThingWayKey& key : way.keys) {
    w.InlineDouble(std::round(static_cast<double>(key.t) * 1e4) / 1e4);
    for (const float at : key.at) w.InlineDouble(std::round(static_cast<double>(at) * 1e3) / 1e3);
    for (const float q : key.turn) w.InlineDouble(std::round(static_cast<double>(q) * 1e4) / 1e4);
    w.InlineInt(key.shown ? 1 : 0);
  }
  w.EndInlineArray();
  w.EndObject();
}

void WriteShot(JsonStreamWriter& w, const Shot& shot) {
  w.BeginObject();
  w.KeyInt("id", shot.id);
  w.KeyString("name", shot.name);
  w.KeyInt("length", shot.length);
  w.KeyString("note", shot.note);
  if (shot.capture_whole) w.KeyBool("capture_whole", true);
  if (shot.capture_out > shot.capture_in && shot.capture_in >= 0) {
    w.KeyInt("capture_in", shot.capture_in);
    w.KeyInt("capture_out", shot.capture_out);
  }
  if (!shot.markers.empty()) {
    w.Key("markers");
    w.BeginArray();
    for (const auto& [frame, name] : shot.markers) {
      w.NextItem();
      w.BeginObject();
      w.KeyInt("frame", frame);
      w.KeyString("name", name);
      w.EndObject();
    }
    w.EndArray();
  }
  if (std::any_of(shot.blasts.begin(), shot.blasts.end(), [&](const WorldBlast& blast) { return HasBlast(shot, blast); })) {
    w.Key("world_blasts");
    w.BeginArray();
    for (const WorldBlast& blast : shot.blasts) {
      if (!HasBlast(shot, blast)) continue;   // of an actor or a vehicle that was deleted
      w.NextItem();
      w.BeginInlineArray();
      w.InlineInt(blast.frame);
      w.InlineInt(blast.kind);
      for (const float at : blast.at) w.InlineFloat(at);
      w.InlineFloat(blast.size);
      w.InlineInt(blast.by);
      if (blast.ride != 0) w.InlineInt(blast.ride);
      w.EndInlineArray();
    }
    w.EndArray();
  }
  if (!shot.effects.empty()) {
    w.Key("world_effects");
    w.BeginArray();
    for (const WorldEffect& fx : shot.effects) {
      w.NextItem();
      w.BeginObject();
      w.KeyInt("id", fx.id);
      w.KeyInt("frame", fx.frame);
      if (fx.duration > 0) w.KeyInt("duration", fx.duration);
      w.KeyString("preset", fx.preset);
      w.KeyFloatArray("at", fx.at, 3);
      if (fx.rotation[0] != 0.0f || fx.rotation[1] != 0.0f || fx.rotation[2] != 0.0f) {
        w.KeyFloatArray("rotation", fx.rotation, 3);
      }
      if (std::fabs(fx.scale - 1.0f) > 1e-4f) w.KeyFloat("scale", fx.scale);
      if (fx.tint) {
        w.KeyBool("tint", true);
        w.Key("color");
        w.BeginInlineArray();
        w.InlineInt(fx.color[0]);
        w.InlineInt(fx.color[1]);
        w.InlineInt(fx.color[2]);
        w.EndInlineArray();
      }
      if (std::fabs(fx.intensity - 1.0f) > 1e-4f) w.KeyFloat("intensity", fx.intensity);
      if (fx.attach_item > 0) {
        w.KeyInt("attach_item", fx.attach_item);
        if (fx.attach_bone != EffectAttachBone::Root) w.KeyInt("attach_bone", static_cast<int>(fx.attach_bone));
      }
      if (!fx.audible) w.KeyBool("audible", false);
      if (std::fabs(fx.shake - 0.5f) > 1e-4f) w.KeyFloat("shake", fx.shake);
      w.EndObject();
    }
    w.EndArray();
  }
  if (std::any_of(shot.things.begin(), shot.things.end(), [&](const WorldThing& thing) { return !thing.keys.empty() && HasThing(shot, thing); })) {
    w.Key("world_things");
    w.BeginArray();
    for (const WorldThing& thing : shot.things) {
      if (!thing.keys.empty() && HasThing(shot, thing)) {
        w.NextItem();
        WriteThing(w, thing);
      }
    }
    w.EndArray();
  }
  if (std::any_of(shot.thing_ways.begin(), shot.thing_ways.end(), [](const ThingWay& way) { return way.model != 0 && !way.keys.empty(); })) {
    w.Key("thing_ways");
    w.BeginArray();
    for (const ThingWay& way : shot.thing_ways) {
      if (way.model != 0 && !way.keys.empty()) {
        w.NextItem();
        WriteThingWay(w, way);
      }
    }
    w.EndArray();
  }
  if (!shot.scene_clock.empty()) {   // [the second it was stamped with, by how much later it was], ...
    w.Key("scene_clock");
    w.BeginInlineArray();
    for (const ClockTick& tick : shot.scene_clock) {
      w.InlineDouble(tick.stamped);
      w.InlineDouble(tick.moves);
    }
    w.EndInlineArray();
  }
  if (std::any_of(shot.doors.begin(), shot.doors.end(), [&](const WorldDoor& door) { return !door.keys.empty() && HasDoor(shot, door); })) {
    w.Key("world_doors");
    w.BeginArray();
    for (const WorldDoor& door : shot.doors) {
      if (door.keys.empty() || !HasDoor(shot, door)) continue;
      w.NextItem();
      w.BeginObject();
      w.KeyString("id", DoorIdText(door.id));
      w.KeyInt("type", door.type);
      w.KeyFloatArray("at", door.at, 3);
      if (door.stood) w.KeyBool("stood", true);
      if (door.broke) w.KeyBool("broke", true);
      if (door.by != 0) w.KeyInt("by", door.by);
      if (door.ride != 0) w.KeyInt("ride", door.ride);
      w.Key("keys");
      w.BeginInlineArray();
      for (const WorldDoorKey& key : door.keys) {
        w.InlineInt(key.frame);
        w.InlineFloat(key.open);
      }
      w.EndInlineArray();
      w.EndObject();
    }
    w.EndArray();
  }
  if (std::any_of(shot.skies.begin(), shot.skies.end(), [&](const WorldSky& sky) { return (!sky.hours.empty() || !sky.weather.empty()) && HasSky(shot, sky); })) {
    w.Key("world_skies");
    w.BeginArray();
    for (const WorldSky& sky : shot.skies) {
      if ((sky.hours.empty() && sky.weather.empty()) || !HasSky(shot, sky)) continue;
      w.NextItem();
      w.BeginObject();
      if (const int by = SkyBy(shot, sky)) w.KeyInt("by", by);   // an item added later may get the number of one who is gone
      if (sky.take) w.KeyBool("take", true);
      if (!sky.hours.empty()) {
        w.Key("hours");
        w.BeginInlineArray();
        for (const SkyHour& key : sky.hours) {
          w.InlineInt(key.frame);
          w.InlineFloat(key.hour);
        }
        w.EndInlineArray();
      }
      if (!sky.weather.empty()) {
        w.Key("weather");
        w.BeginInlineArray();
        for (const SkyWeather& key : sky.weather) {
          w.InlineInt(key.frame);
          w.InlineUint32(key.from);
          w.InlineUint32(key.to);
          w.InlineFloat(key.blend);
          w.InlineFloat(key.rain);
        }
        w.EndInlineArray();
      }
      w.EndObject();
    }
    w.EndArray();
  }
  if (std::any_of(shot.winds.begin(), shot.winds.end(), [&](const WorldWind& wind) { return HasWind(shot, wind); })) {
    w.Key("world_winds");
    w.BeginArray();
    for (const WorldWind& wind : shot.winds) {
      if (!HasWind(shot, wind)) continue;
      w.NextItem();
      w.BeginObject();
      if (const int by = WindBy(shot, wind)) w.KeyInt("by", by);
      if (wind.take) w.KeyBool("take", true);
      w.Key("keys");
      w.BeginInlineArray();
      for (const WindKey& k : wind.keys) {
        w.InlineInt(k.frame);
        w.InlineFloat(k.time);
        w.InlineFloat(k.speed);
        w.InlineFloat(k.strength);
        for (int i = 0; i < 3; ++i) w.InlineFloat(k.base_dir[i]);
        for (int i = 0; i < 3; ++i) w.InlineFloat(k.base_vel[i]);
        for (int i = 0; i < 3; ++i) w.InlineFloat(k.gust_vel[i]);
        for (int i = 0; i < 3; ++i) w.InlineFloat(k.smooth_vel[i]);
        for (int i = 0; i < 3; ++i) w.InlineFloat(k.field_pos[i]);
        for (int i = 0; i < 4; ++i) w.InlineFloat(k.gust_wave[i]);
      }
      w.EndInlineArray();
      w.EndObject();
    }
    w.EndArray();
  }
  if (std::any_of(shot.vegetation.begin(), shot.vegetation.end(),
                  [&](const WorldVegetation& veg) { return HasVegetation(shot, veg); })) {
    w.Key("world_vegetation");
    w.BeginArray();
    for (const WorldVegetation& veg : shot.vegetation) {
      if (!HasVegetation(shot, veg)) continue;
      w.NextItem();
      w.BeginObject();
      if (veg.id != 0) w.KeyString("id", VegHex64(veg.id));
      w.KeyString("model", VegHex64(veg.model));
      w.KeyFloatArray("at", veg.at, 3);
      if (veg.joints != 0) w.KeyInt("joints", veg.joints);
      if (const int by = VegetationBy(shot, veg)) w.KeyInt("by", by);
      if (veg.take) w.KeyBool("take", true);
      if (!veg.damage.empty()) {
        w.Key("damage");
        w.BeginArray();
        for (const VegDamageEvent& ev : veg.damage) {
          w.NextItem();
          w.BeginObject();
          w.KeyInt("frame", ev.frame);
          if (ev.broken) w.KeyBool("broken", true);
          if (ev.broken_mask != 0) w.KeyString("mask", VegHex64(ev.broken_mask));
          w.EndObject();
        }
        w.EndArray();
      }
      if (!veg.keys.empty()) {
        w.Key("keys");
        w.BeginArray();
        for (const VegBranchKey& k : veg.keys) {
          w.NextItem();
          w.BeginObject();
          w.KeyInt("frame", k.frame);
          if (!k.branches.empty()) {
            w.Key("b");
            w.BeginInlineArray();
            for (const VegBranchDelta& d : k.branches) {
              w.InlineInt(d.bone);
              w.InlineInt(d.broken ? 1 : 0);
              for (int j = 0; j < 4; ++j) w.InlineFloat(d.turn[j]);
              for (int j = 0; j < 3; ++j) w.InlineFloat(d.shift[j]);
            }
            w.EndInlineArray();
          }
          w.EndObject();
        }
        w.EndArray();
      }
      w.EndObject();
    }
    w.EndArray();
  }
  if (std::any_of(shot.wheel_fx.begin(), shot.wheel_fx.end(), [&](const WorldWheelFx& fx) { return HasWheelFx(shot, fx); })) {
    w.Key("world_wheel_fx");
    w.BeginArray();
    for (const WorldWheelFx& fx : shot.wheel_fx) {
      if (!HasWheelFx(shot, fx)) continue;
      w.NextItem();
      w.BeginObject();
      if (fx.item != 0) w.KeyInt("item", fx.item);
      if (fx.by != 0) w.KeyInt("by", fx.by);
      if (fx.take) w.KeyBool("take", true);
      w.Key("events");
      w.BeginInlineArray();
      for (const WheelFxEvent& e : fx.events) {
        w.InlineInt(e.frame);
        w.InlineInt(e.wheel);
        w.InlineInt(static_cast<int>(e.surface));
        w.InlineFloat(e.at[0]);
        w.InlineFloat(e.at[1]);
        w.InlineFloat(e.at[2]);
        w.InlineFloat(e.heading);
        w.InlineFloat(e.slip);
        w.InlineFloat(e.scale);
        w.InlineFloat(e.skid_width);
        w.InlineFloat(e.skid_alpha);
        w.InlineInt(e.color[0]);
        w.InlineInt(e.color[1]);
        w.InlineInt(e.color[2]);
        w.InlineInt((e.burnout ? 1 : 0) | (e.wet ? 2 : 0));
      }
      w.EndInlineArray();
      w.EndObject();
    }
    w.EndArray();
  }
  if (std::any_of(shot.ped_stains.begin(), shot.ped_stains.end(),
                  [&](const WorldPedStains& st) { return HasPedStains(shot, st); })) {
    w.Key("world_ped_stains");
    w.BeginArray();
    for (const WorldPedStains& st : shot.ped_stains) {
      if (!HasPedStains(shot, st)) continue;
      w.NextItem();
      w.BeginObject();
      if (st.item != 0) w.KeyInt("item", st.item);
      if (st.by != 0) w.KeyInt("by", st.by);
      if (st.take) w.KeyBool("take", true);
      w.Key("keys");
      w.BeginInlineArray();
      for (const PedStainKey& k : st.keys) {
        w.InlineInt(k.frame);
        w.InlineFloat(k.wetness);
        w.InlineFloat(k.wet_height);
        w.InlineFloat(k.sweat);
        w.InlineFloat(k.blood);
        w.InlineFloat(k.dirt);
        w.InlineInt(static_cast<int>(k.zone_mask));
      }
      w.EndInlineArray();
      w.EndObject();
    }
    w.EndArray();
  }
  if (std::any_of(shot.vehicle_dirt.begin(), shot.vehicle_dirt.end(),
                  [&](const WorldVehicleDirt& vd) { return HasVehicleDirt(shot, vd); })) {
    w.Key("world_vehicle_dirt");
    w.BeginArray();
    for (const WorldVehicleDirt& vd : shot.vehicle_dirt) {
      if (!HasVehicleDirt(shot, vd)) continue;
      w.NextItem();
      w.BeginObject();
      if (vd.item != 0) w.KeyInt("item", vd.item);
      if (vd.by != 0) w.KeyInt("by", vd.by);
      if (vd.take) w.KeyBool("take", true);
      w.Key("keys");
      w.BeginInlineArray();
      for (const VehicleDirtKey& k : vd.keys) {
        w.InlineInt(k.frame);
        w.InlineFloat(k.dirt);
        w.InlineFloat(k.mud);
        w.InlineFloat(k.blood);
      }
      w.EndInlineArray();
      w.EndObject();
    }
    w.EndArray();
  }
  if (std::any_of(shot.places.begin(), shot.places.end(), [&](const WorldPlace& place) { return HasPlace(shot, place); })) {
    w.Key("world_places");
    w.BeginArray();
    for (const WorldPlace& place : shot.places) {
      if (!HasPlace(shot, place)) continue;
      w.NextItem();
      w.WriteJsonValue(PlaceValue(shot, place));
    }
    w.EndArray();
  }
  if (!shot.freezes.empty()) {
    w.Key("freezes");
    w.BeginArray();
    for (const auto& [start, end] : shot.freezes) {
      w.NextItem();
      w.BeginObject();
      w.KeyInt("first", start);
      w.KeyInt("end", end);
      w.EndObject();
    }
    w.EndArray();
  }
  w.Key("items");
  w.BeginArray();
  for (const Item& item : shot.items) {
    w.NextItem();
    WriteItem(w, item);
  }
  w.EndArray();
  bool has_look = false;
  for (int i = 0; i < kLookChannelCount; ++i) has_look = has_look || !LookKeysOf(shot, static_cast<LookChannel>(i)).empty();
  if (has_look) {
    w.Key("look_keys");
    w.BeginObject();
    for (int i = 0; i < kLookChannelCount; ++i) {
      const LookChannel channel = static_cast<LookChannel>(i);
      const std::vector<LookKey>& keys = LookKeysOf(shot, channel);
      if (!keys.empty()) {
        w.Key(LookChannelName(channel));
        WriteLookKeys(w, keys);
      }
    }
    w.EndObject();
  }
  if (!shot.speed_keys.empty()) {
    w.Key("speed_keys");
    WriteSpeedKeys(w, shot.speed_keys);
  }
  if (!shot.overlays.empty()) {
    w.Key("overlays");
    w.BeginArray();
    for (const Overlay& overlay : shot.overlays) {
      w.NextItem();
      const Value one = OverlayToJson(overlay);
      if (overlay.amount_keys.empty()) {
        w.WriteJsonValue(one);
      } else {
        w.BeginObject();
        for (const auto& [k, v] : one.members()) {
          w.Key(k);
          w.WriteJsonValue(v);
        }
        w.Key("amount_keys");
        WriteLookKeys(w, overlay.amount_keys);
        w.EndObject();
      }
    }
    w.EndArray();
  }
  if (shot.dof_focus_actor != 0) w.KeyInt("dof_focus_actor", shot.dof_focus_actor);
  if (shot.focus_seconds != 0.32f) w.KeyFloat("focus_seconds", shot.focus_seconds);
  if (shot.focus_offset != 0) w.KeyFloat("focus_offset", shot.focus_offset);
  if (shot.focus_u != 0.5f) w.KeyFloat("focus_u", shot.focus_u);
  if (shot.focus_v != 0.5f) w.KeyFloat("focus_v", shot.focus_v);
  if (shot.dof_enabled) w.KeyBool("dof_enabled", true);
  if (!shot.dof_focus_keys.empty() || !shot.optical_pull) w.KeyBool("optical_pull", shot.optical_pull);
  if (shot.dof_bypass) w.KeyBool("dof_bypass", true);
  if (shot.focus_metres != 5.0f) w.KeyFloat("focus_metres", shot.focus_metres);
  if (shot.blur_amount != 0.5f) w.KeyFloat("blur_amount", shot.blur_amount);
  if (shot.bokeh_radius > 0) w.KeyFloat("bokeh_radius", shot.bokeh_radius);
  if (shot.bokeh_highlights != 0.35f) w.KeyFloat("bokeh_highlights", shot.bokeh_highlights);
  if (shot.bokeh_blades) w.KeyInt("bokeh_blades", shot.bokeh_blades);
  w.EndObject();
}

void WriteWorld(JsonStreamWriter& w, const FilmWorld& world) {
  w.BeginObject();
  if (world.hour >= 0) w.KeyFloat("hour", world.hour);
  if (world.clock_runs >= 0) w.KeyBool("clock_runs", world.clock_runs != 0);
  if (!world.weather.empty()) w.KeyString("weather", world.weather);
  if (world.wetness >= 0) w.KeyFloat("wetness", world.wetness);
  if (world.people >= 0) w.KeyBool("people", world.people != 0);
  if (world.parked >= 0) w.KeyBool("parked", world.parked != 0);
  w.EndObject();
}

void WriteLookPage(JsonStreamWriter& w, const FilmLook& look) {
  w.BeginObject();
  bool wrote_lut = false;
  for (const auto& [name, value] : look.set) {
    if (!look.lut.empty() && name == "lut_file") {
      w.KeyString("lut_file", look.lut);
      wrote_lut = true;
    } else {
      w.KeyFloat(name, value);
    }
  }
  if (!look.lut.empty() && !wrote_lut) w.KeyString("lut_file", look.lut);
  w.EndObject();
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
  const std::vector<Value>& list = ListField(object, key);
  keys->reserve(keys->size() + list.size());
  for (const Value& entry : list) {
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
  const std::vector<Value>& list = ListField(entry, "points");
  points.reserve(list.size());
  for (const Value& point : list) {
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
  const std::vector<Value>& list = ListField(entry, "take");
  take->reserve(take->size() + list.size());
  for (const Value& key : list) {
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
  const std::vector<Value>& walks_list = ListField(object, "walks");
  item->walks.reserve(item->walks.size() + walks_list.size());
  for (const Value& entry : walks_list) {
    if (!entry.is_object()) continue;
    Walk walk;
    walk.start = std::max(0, FrameField(entry, "start", 0));
    if (const Value* gait = entry.Find("gait"); gait && gait->is_string()) GaitFromName(gait->as_string(), &walk.gait);
    const std::vector<Value>& gk_list = ListField(entry, "gait_keys");
    walk.gait_keys.reserve(gk_list.size());
    for (const Value& key : gk_list) {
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
      const std::vector<Value>& jumps_list = ListField(entry, "jumps");
      walk.jumps.reserve(jumps_list.size());
      for (const Value& at : jumps_list) {
        const float seconds = ToFloat(&at, -1.0f);
        if (!at.is_number() || !(seconds >= 0.0f) || seconds > walk.take.back().seconds) continue;
        if (!walk.jumps.empty() && !(seconds > walk.jumps.back())) continue;
        walk.jumps.push_back(seconds);
      }
      // Its climbs: within the take, in order and apart, each with a clip; anything else is left out.
      const std::vector<Value>& climbs_list = ListField(entry, "climbs");
      walk.climbs.reserve(climbs_list.size());
      for (const Value& one : climbs_list) {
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
      const std::vector<Value>& chute_list = ListField(entry, "chute");
      walk.chute.reserve(chute_list.size());
      for (const Value& one : chute_list) {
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
  const std::vector<Value>& drives_list = ListField(object, "drives");
  item->drives.reserve(item->drives.size() + drives_list.size());
  for (const Value& entry : drives_list) {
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
      drive.wheels.reserve(rates.size() / 5);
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
      drive.rotors.reserve(turns.size() / 2);
      for (size_t j = 1; j < turns.size(); j += 2) {
        const RotorKey key{ToFloat(&turns[j - 1], -1), ToFloat(&turns[j], -1)};
        if (key.time >= 0 && key.time <= drive.take.back().seconds && key.speed >= 0 && key.speed <= 1 &&
            (drive.rotors.empty() || key.time > drive.rotors.back().time)) drive.rotors.push_back(key);
      }
      const auto& times = ListField(entry, "burnouts");
      drive.burnouts.reserve(times.size());
      for (size_t i = 1; i < times.size(); i += 2) {
        const float start = ToFloat(&times[i - 1], -1), end = ToFloat(&times[i], -1);
        if (start >= 0 && end > start && end <= drive.take.back().seconds &&
            (drive.burnouts.empty() || start > drive.burnouts.back())) {
          drive.burnouts.push_back(start);
          drive.burnouts.push_back(end);
        }
      }
      const auto& doors = ListField(entry, "doors");
      drive.doors.reserve(doors.size() / (1 + kVehicleDoors));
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
      drive.engine_off.reserve(off.size());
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
        out->reserve(out->size() + list.size());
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
      drive.tyres.reserve(tyres.size() / 3);
      for (size_t j = 0; j + 2 < tyres.size(); j += 3) {
        TyreKey key;
        key.time = ToFloat(&tyres[j], -1);
        if (!(key.time >= 0 && key.time <= drive.take.back().seconds) || (!drive.tyres.empty() && !(key.time > drive.tyres.back().time))) continue;
        const auto bits = [&](size_t at) { return static_cast<int>(std::clamp(ToFloat(&tyres[at], 0), 0.0f, 255.0f)); };
        key.tyres = Sound(bits(j + 1), bits(j + 2));
        drive.tyres.push_back(key);
      }
      const auto& windows = ListField(entry, "windows");
      drive.windows.reserve(windows.size() / 2);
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
      if (of_this_run) drive.later_damage.reserve(later.size() / 5);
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
  const std::vector<Value>& list = ListField(object, "cues");
  item->cues.reserve(item->cues.size() + list.size());
  for (const Value& entry : list) {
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
  const std::vector<Value>& list = ListField(object, "faces");
  item->faces.reserve(item->faces.size() + list.size());
  for (const Value& entry : list) {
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
  const std::vector<Value>& pose_list = ListField(object, "pose");
  item->pose.reserve(item->pose.size() + pose_list.size());
  for (const Value& entry : pose_list) {
    if (!entry.is_object()) continue;
    PoseTrack track;
    track.joint = TextField(entry, "joint");
    const std::vector<Value>& keys_list = ListField(entry, "keys");
    track.keys.reserve(keys_list.size());
    for (const Value& one : keys_list) {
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
  for (const Value& which : ListField(entry, "gone")) {
    const double key = which.as_number(-1);
    if (key >= 0 && key < static_cast<double>(thing->keys.size()) && key == std::floor(key)) thing->keys[static_cast<size_t>(key)].gone = true;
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
  if (sound) sky->hours.reserve(hours.size() / 2);
  for (size_t i = 0; sound && i < hours.size(); i += 2) {
    const double frame = hours[i].as_number(-1), hour = hours[i + 1].as_number(-1);
    sound = NextFrame(frame, sky->hours) && hour >= 0 && hour <= kMostHours;
    if (sound) sky->hours.push_back({static_cast<int>(frame), static_cast<float>(hour)});
  }
  if (!sound) sky->hours.clear();
  constexpr size_t kOfOne = 5;
  const std::vector<Value>& weather = ListField(object, "weather");
  sound = weather.size() % kOfOne == 0;
  if (sound) sky->weather.reserve(weather.size() / kOfOne);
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

bool ReadWind(const Value& object, WorldWind* wind) {
  wind->by = std::max(0, IntField(object, "by", 0));
  wind->take = BoolField(object, "take", false);
  constexpr size_t kStride = 23;  // frame + time + speed + strength + 5*3 vecs + 4 gust_wave
  const std::vector<Value>& keys = ListField(object, "keys");
  bool sound = !keys.empty() && keys.size() % kStride == 0;
  if (sound) wind->keys.reserve(keys.size() / kStride);
  for (size_t i = 0; sound && i < keys.size(); i += kStride) {
    const double frame = keys[i].as_number(-1);
    if (!NextFrame(frame, wind->keys)) {
      sound = false;
      break;
    }
    WindKey k;
    k.frame = static_cast<int>(frame);
    auto rd = [&](size_t off, float* dst) {
      const double v = keys[i + off].as_number(NAN);
      if (!std::isfinite(v)) return false;
      *dst = static_cast<float>(v);
      return true;
    };
    sound = rd(1, &k.time) && rd(2, &k.speed) && rd(3, &k.strength);
    for (int j = 0; sound && j < 3; ++j) sound = rd(4 + j, &k.base_dir[j]);
    for (int j = 0; sound && j < 3; ++j) sound = rd(7 + j, &k.base_vel[j]);
    for (int j = 0; sound && j < 3; ++j) sound = rd(10 + j, &k.gust_vel[j]);
    for (int j = 0; sound && j < 3; ++j) sound = rd(13 + j, &k.smooth_vel[j]);
    for (int j = 0; sound && j < 3; ++j) sound = rd(16 + j, &k.field_pos[j]);
    for (int j = 0; sound && j < 4; ++j) sound = rd(19 + j, &k.gust_wave[j]);
    if (sound) wind->keys.push_back(k);
  }
  if (!sound) wind->keys.clear();
  return !wind->keys.empty();
}

bool ReadVegetation(const Value& object, WorldVegetation* veg) {
  if (!veg) return false;
  *veg = WorldVegetation{};
  const std::string id_text = TextField(object, "id");
  if (!id_text.empty() && !ParseVegHex64(id_text, &veg->id)) return false;
  if (!ParseVegHex64(TextField(object, "model"), &veg->model) || veg->model == 0) return false;
  double at[3] = {};
  const Value* place = object.Find("at");
  if (!place || !NumbersOf(*place, 3, at)) return false;
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(at[i]) || std::fabs(at[i]) >= 1e6) return false;
    veg->at[i] = static_cast<float>(at[i]);
  }
  veg->joints = static_cast<uint16_t>(std::clamp(IntField(object, "joints", 0), 0, static_cast<int>(kMaxVegJoints)));
  veg->by = std::max(0, IntField(object, "by", 0));
  veg->take = BoolField(object, "take", false);

  for (const Value& ev_val : ListField(object, "damage")) {
    if (!ev_val.is_object()) continue;
    const int frame = IntField(ev_val, "frame", -1);
    if (frame < 0 || frame > kMostFilmFrames) continue;
    if (!veg->damage.empty() && frame <= veg->damage.back().frame) continue;
    VegDamageEvent ev;
    ev.frame = frame;
    ev.broken = BoolField(ev_val, "broken", false);
    const std::string mask_text = TextField(ev_val, "mask");
    if (!mask_text.empty() && !ParseVegHex64(mask_text, &ev.broken_mask)) continue;
    veg->damage.push_back(ev);
  }

  for (const Value& key_val : ListField(object, "keys")) {
    if (!key_val.is_object()) continue;
    const int frame = IntField(key_val, "frame", -1);
    if (frame < 0 || frame > kMostFilmFrames) continue;
    if (!veg->keys.empty() && frame <= veg->keys.back().frame) continue;
    VegBranchKey key;
    key.frame = frame;
    const std::vector<Value>& b = ListField(key_val, "b");
    constexpr size_t kStride = 9;  // bone + broken + turn[4] + shift[3]
    if (b.size() % kStride != 0) continue;
    bool sound = true;
    key.branches.reserve(b.size() / kStride);
    for (size_t i = 0; i < b.size(); i += kStride) {
      const double bone_d = b[i].as_number(-1);
      const double brk_d = b[i + 1].as_number(-1);
      if (bone_d < 0 || bone_d >= static_cast<double>(kMaxVegJoints) || bone_d != std::floor(bone_d) ||
          (brk_d != 0.0 && brk_d != 1.0)) {
        sound = false;
        break;
      }
      VegBranchDelta d;
      d.bone = static_cast<uint16_t>(bone_d);
      d.broken = brk_d != 0.0;
      for (int j = 0; j < 4; ++j) {
        const double v = b[i + 2 + j].as_number(NAN);
        if (!std::isfinite(v)) sound = false;
        d.turn[j] = static_cast<float>(v);
      }
      for (int j = 0; j < 3; ++j) {
        const double v = b[i + 6 + j].as_number(NAN);
        if (!std::isfinite(v)) sound = false;
        d.shift[j] = static_cast<float>(v);
      }
      if (!sound) break;
      key.branches.push_back(d);
    }
    if (sound) {
      std::sort(key.branches.begin(), key.branches.end(),
                [](const VegBranchDelta& x, const VegBranchDelta& y) { return x.bone < y.bone; });
      veg->keys.push_back(std::move(key));
    }
  }
  return !veg->damage.empty() || !veg->keys.empty();
}

bool ReadWheelFx(const Value& object, WorldWheelFx* fx) {
  if (!fx) return false;
  *fx = WorldWheelFx{};
  fx->item = std::max(0, IntField(object, "item", 0));
  fx->by = std::max(0, IntField(object, "by", 0));
  fx->take = BoolField(object, "take", false);
  constexpr size_t kStride = 15;
  const std::vector<Value>& evs = ListField(object, "events");
  if (evs.empty() || evs.size() % kStride != 0) return false;
  fx->events.reserve(evs.size() / kStride);
  for (size_t i = 0; i < evs.size(); i += kStride) {
    const double frame = evs[i].as_number(-1);
    const double wheel = evs[i + 1].as_number(-1);
    const double surf = evs[i + 2].as_number(-1);
    if (frame < 0 || frame > kMostFilmFrames || wheel < 0 || wheel > 3 || surf < 0 || surf > 4) return false;
    WheelFxEvent e;
    e.frame = static_cast<int>(frame);
    e.wheel = static_cast<uint8_t>(wheel);
    e.surface = static_cast<WheelSurface>(static_cast<int>(surf));
    auto rf = [&](size_t off, float* dst) {
      const double v = evs[i + off].as_number(NAN);
      if (!std::isfinite(v)) return false;
      *dst = static_cast<float>(v);
      return true;
    };
    if (!rf(3, &e.at[0]) || !rf(4, &e.at[1]) || !rf(5, &e.at[2]) || !rf(6, &e.heading) || !rf(7, &e.slip) ||
        !rf(8, &e.scale) || !rf(9, &e.skid_width) || !rf(10, &e.skid_alpha)) {
      return false;
    }
    e.color[0] = static_cast<uint8_t>(std::clamp(evs[i + 11].as_number(235), 0.0, 255.0));
    e.color[1] = static_cast<uint8_t>(std::clamp(evs[i + 12].as_number(235), 0.0, 255.0));
    e.color[2] = static_cast<uint8_t>(std::clamp(evs[i + 13].as_number(235), 0.0, 255.0));
    const int flags = static_cast<int>(evs[i + 14].as_number(0));
    e.burnout = (flags & 1) != 0;
    e.wet = (flags & 2) != 0;
    fx->events.push_back(e);
  }
  return !fx->events.empty();
}

bool ReadPedStains(const Value& object, WorldPedStains* st) {
  if (!st) return false;
  *st = WorldPedStains{};
  st->item = std::max(0, IntField(object, "item", 0));
  st->by = std::max(0, IntField(object, "by", 0));
  st->take = BoolField(object, "take", false);
  constexpr size_t kStride = 7;
  const std::vector<Value>& keys = ListField(object, "keys");
  if (keys.empty() || keys.size() % kStride != 0) return false;
  st->keys.reserve(keys.size() / kStride);
  for (size_t i = 0; i < keys.size(); i += kStride) {
    const double frame = keys[i].as_number(-1);
    if (!NextFrame(frame, st->keys)) return false;
    PedStainKey k;
    k.frame = static_cast<int>(frame);
    auto rf = [&](size_t off, float* dst) {
      const double v = keys[i + off].as_number(NAN);
      if (!std::isfinite(v)) return false;
      *dst = static_cast<float>(v);
      return true;
    };
    if (!rf(1, &k.wetness) || !rf(2, &k.wet_height) || !rf(3, &k.sweat) || !rf(4, &k.blood) || !rf(5, &k.dirt)) return false;
    k.zone_mask = static_cast<uint32_t>(std::max(0.0, keys[i + 6].as_number(0)));
    st->keys.push_back(k);
  }
  return !st->keys.empty();
}

bool ReadVehicleDirt(const Value& object, WorldVehicleDirt* vd) {
  if (!vd) return false;
  *vd = WorldVehicleDirt{};
  vd->item = std::max(0, IntField(object, "item", 0));
  vd->by = std::max(0, IntField(object, "by", 0));
  vd->take = BoolField(object, "take", false);
  constexpr size_t kStride = 4;
  const std::vector<Value>& keys = ListField(object, "keys");
  if (keys.empty() || keys.size() % kStride != 0) return false;
  vd->keys.reserve(keys.size() / kStride);
  for (size_t i = 0; i < keys.size(); i += kStride) {
    const double frame = keys[i].as_number(-1);
    if (!NextFrame(frame, vd->keys)) return false;
    VehicleDirtKey k;
    k.frame = static_cast<int>(frame);
    const double d = keys[i + 1].as_number(NAN), m = keys[i + 2].as_number(NAN), b = keys[i + 3].as_number(NAN);
    if (!std::isfinite(d) || !std::isfinite(m) || !std::isfinite(b)) return false;
    k.dirt = static_cast<float>(d);
    k.mud = static_cast<float>(m);
    k.blood = static_cast<float>(b);
    vd->keys.push_back(k);
  }
  return !vd->keys.empty();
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
  const std::vector<Value>& held_list = ListField(*gun, "held");
  item->gun.held.reserve(held_list.size());
  for (const Value& entry : held_list) {
    double n[2] = {};
    if (!NumbersOf(entry, 2, n) || !frame(n[0], 0) || !hash(n[1])) continue;
    if (!item->gun.held.empty() && n[0] <= item->gun.held.back().frame) continue;
    item->gun.held.push_back({static_cast<int>(n[0]), static_cast<uint32_t>(n[1])});
  }
  const std::vector<Value>& places_list = ListField(*gun, "places");
  std::vector<GunHeld> held;
  held.reserve(item->gun.held.size() + places_list.size());
  auto rest = item->gun.held.cbegin();
  for (const Value& entry : places_list) {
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
  const std::vector<Value>& picked_list = ListField(*gun, "picked_up");
  item->gun.picked_up.reserve(picked_list.size());
  for (const Value& entry : picked_list) {
    if (!entry.is_number() || !hash(entry.as_number()) || entry.as_number() == 0) continue;
    const uint32_t weapon = static_cast<uint32_t>(entry.as_number());
    std::vector<uint32_t>& all = item->gun.picked_up;
    if (std::find(all.begin(), all.end(), weapon) == all.end()) all.push_back(weapon);
  }
  const std::vector<Value>& setups_list = ListField(*gun, "setups");
  item->gun.setups.reserve(setups_list.size());
  for (const Value& entry : setups_list) {
    double n[3] = {};
    if (NumbersOf(entry, 3, n) && hash(n[0]) && hash(n[1]) && whole(n[2], 0)) {
      HasSetup(&item->gun, static_cast<uint32_t>(n[0]), static_cast<uint32_t>(n[1]));
      HasTint(&item->gun, static_cast<uint32_t>(n[0]), static_cast<int>(n[2]));
    } else if (NumbersOf(entry, 2, n) && hash(n[0]) && hash(n[1])) {
      HasSetup(&item->gun, static_cast<uint32_t>(n[0]), static_cast<uint32_t>(n[1]));
    }
  }
  const std::vector<Value>& parts_list = ListField(*gun, "weapon_parts");
  for (const Value& entry : parts_list) {
    if (!entry.is_array() || entry.items().size() < 2) continue;
    const auto& arr = entry.items();
    if (!arr[0].is_number() || !hash(arr[0].as_number())) continue;
    const uint32_t weapon = static_cast<uint32_t>(arr[0].as_number());
    std::vector<uint32_t> parts;
    parts.reserve(arr.size() - 1);
    for (size_t i = 1; i < arr.size() && parts.size() < 40; ++i) {
      if (arr[i].is_number() && hash(arr[i].as_number())) {
        const uint32_t p = static_cast<uint32_t>(arr[i].as_number());
        if (p != 0) parts.push_back(p);
      }
    }
    HasParts(&item->gun, weapon, parts);
  }
  const std::vector<Value>& aims_list = ListField(*gun, "aims");
  item->gun.aims.reserve(aims_list.size());
  for (const Value& entry : aims_list) {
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
  const std::vector<Value>& shots_list = ListField(*gun, "shots");
  item->gun.shots.reserve(shots_list.size());
  for (const Value& entry : shots_list) {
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
  const std::vector<Value>& reloads_list = ListField(*gun, "reloads");
  item->gun.reloads.reserve(reloads_list.size());
  for (const Value& entry : reloads_list) {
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
  gaps.reserve(played->size() - 1);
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
  const std::vector<Value>& list = ListField(object, "played");
  if (list.empty()) return;
  std::vector<PlayedView>& out = item->played.mutable_vec();
  out.reserve(out.size() + list.size());
  for (const Value& entry : list) {
    if (!entry.is_array() || entry.items().size() != 8) continue;
    double numbers[8] = {};
    bool good = true;
    for (size_t i = 0; i < 8 && good; ++i) {
      const Value& number = entry.items()[i];
      good = number.is_number() && std::isfinite(static_cast<float>(number.as_number()));
      if (good) numbers[i] = number.as_number();
    }
    if (!good || numbers[0] < 0 || numbers[0] > kMostFilmFrames || !(numbers[7] >= 1 && numbers[7] <= 179)) continue;
    if (!out.empty() && numbers[0] <= out.back().frame) continue;
    PlayedView seen;
    seen.frame = numbers[0];
    for (int i = 0; i < 3; ++i) seen.position[i] = static_cast<float>(numbers[1 + i]);
    seen.yaw = static_cast<float>(numbers[4]);
    seen.pitch = static_cast<float>(numbers[5]);
    seen.roll = static_cast<float>(numbers[6]);
    seen.fov = static_cast<float>(numbers[7]);
    out.push_back(seen);
  }
  // A phone's view is the director's own, noted as it was told.
  if (!BoolField(object, "played_as_drawn", false) && !item->phone_walk && !item->phone_overlay) StampAsDrawn(&out);
}

// A C Actor's clothes: a piece that is not two whole numbers from 1 to 2^32-1 goes; of two pieces of one item (the
// game wears an item once), the later in the file is kept, and put on last, as the store would have left the list.
// A piece of its person's look taken off is one such number, each once.
template <typename Worn>
void ReadDress(const Value& object, Worn* item) {
  const std::vector<Value>& dress_list = ListField(object, "dress");
  item->dress.reserve(item->dress.size() + dress_list.size());
  for (const Value& entry : dress_list) {
    if (!entry.is_array() || entry.items().size() != 2) continue;
    DressPiece piece;
    if (!HashOf(entry.items()[0], &piece.item) || !HashOf(entry.items()[1], &piece.pack)) continue;
    item->dress.erase(std::remove_if(item->dress.begin(), item->dress.end(),
                                     [&](const DressPiece& other) { return other.item == piece.item; }),
                      item->dress.end());
    item->dress.push_back(piece);
  }
  const std::vector<Value>& undress_list = ListField(object, "undress");
  item->undress.reserve(item->undress.size() + undress_list.size());
  for (const Value& entry : undress_list) {
    uint32_t one = 0;
    if (!HashOf(entry, &one)) continue;
    if (std::find(item->undress.begin(), item->undress.end(), one) == item->undress.end()) item->undress.push_back(one);
  }
  const std::vector<Value>& parts_list = ListField(object, "dress_parts");
  item->dress_parts.reserve(item->dress_parts.size() + parts_list.size());
  for (const Value& entry : parts_list) {
    DressPart part;
    if (!entry.is_array() || entry.items().size() != 2 || !HashOf(entry.items()[0], &part.item) || !HashOf(entry.items()[1], &part.category)) continue;
    item->dress_parts.push_back(part);
  }
  // A recording took the strap of a gun or of a bag on their back for one of their clothes.
  LeaveOutStraps(&item->dress);
  LeaveOutStraps(&item->dress_parts);
}

// The clothes an actor of a recording changes into: a set that is none keeps its place, for the numbers of those after it, and a change
// that is not two numbers, to such a set or to none there is, at no frame of a film, or not after the one before it goes.
void ReadDressTimes(const Value& object, Item* item) {
  const std::vector<Value>& sets_list = ListField(object, "dress_sets");
  const size_t set_count = std::min(sets_list.size(), kMostDressSets);
  item->dress_sets.reserve(set_count);
  std::vector<bool> there;
  there.reserve(1 + set_count);
  there.push_back(true);   // the actor's own
  for (const Value& entry : sets_list) {
    if (item->dress_sets.size() == kMostDressSets) break;
    DressSet& set = item->dress_sets.emplace_back();
    there.push_back(entry.is_object());
    if (!entry.is_object()) continue;
    set.outfit = std::max(0, IntField(entry, "outfit", 0));
    set.outfit_given = BoolField(entry, "outfit_given", false) ? set.outfit : 0;
    ReadDress(entry, &set);
  }
  const std::vector<Value>& at_list = ListField(object, "dress_at");
  item->dress_at.reserve(at_list.size());
  for (const Value& entry : at_list) {
    if (!entry.is_array() || entry.items().size() != 2 || !entry.items()[0].is_number() || !entry.items()[1].is_number()) continue;
    const double frame = entry.items()[0].as_number(), set = entry.items()[1].as_number();
    if (!(frame >= 0 && frame < kMostFilmFrames) || !(set >= 0 && set < static_cast<double>(there.size())) || set != std::floor(set)) continue;
    if (!there[static_cast<size_t>(set)] || (!item->dress_at.empty() && frame <= item->dress_at.back().frame)) continue;
    item->dress_at.push_back({frame, static_cast<int>(set)});
  }
}

void ReadParts(const Value& object, Item* item) {
  const std::vector<Value>& list = ListField(object, "parts");
  item->parts.reserve(item->parts.size() + list.size());
  for (const Value& entry : list) {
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
  const std::vector<Value>& list = ListField(object, "seat_places");
  item->seat_places.reserve(item->seat_places.size() + list.size());
  for (const Value& entry : list) {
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
  found.reserve(frames.size());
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
  item->keys.reserve(found.size());
  if (camera) item->views.reserve(found.size());
  if (light) item->switches.reserve(found.size());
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
    const std::vector<Value>& away_list = ListField(object, "away");
    item->away.reserve(away_list.size());
    for (const Value& one : away_list) {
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
    if (const Value* rv = object.Find("rig_view"); rv && rv->is_object()) {
      item->has_rig_view = true;
      item->rig_view = ReadView(*rv);
    }
    if (const Value* rf = object.Find("rig_frame"); rf) item->rig_frame = rf->as_number(defaults.rig_frame);
    item->orbit_speed = std::clamp(FloatField(object, "orbit_speed", defaults.orbit_speed), -360.0f, 360.0f);
  }
  const std::vector<Value>& clips_list = ListField(object, "clips");
  item->clips.reserve(clips_list.size());
  for (const Value& clip : clips_list) {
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
  } else if (item->kind == ItemKind::Vehicle) {
    const std::vector<Value>& tilt = ListField(object, "tilt");
    for (size_t i = 0; i < 2 && i < tilt.size(); ++i) item->tilt[i] = ToFloat(&tilt[i], 0.0f);
  }
  if (item->kind == ItemKind::Vehicle || item->kind == ItemKind::Prop) {
    const std::vector<Value>& tkeys = ListField(object, "transform_keys");
    item->transform_keys.reserve(tkeys.size());
    for (const Value& entry : tkeys) {
      if (!entry.is_array() || entry.items().size() < 7) continue;
      const auto& vals = entry.items();
      TransformKey key;
      key.frame = std::max(0, static_cast<int>(std::lround(vals[0].as_number(0.0))));
      if (key.frame >= kMostFilmFrames) continue;
      for (int k = 0; k < 3; ++k) key.position[k] = ToFloat(&vals[static_cast<size_t>(1 + k)], 0.0f);
      key.heading = ToFloat(&vals[4], 0.0f);
      key.pitch = ToFloat(&vals[5], 0.0f);
      key.roll = ToFloat(&vals[6], 0.0f);
      if (vals.size() >= 8 && vals[7].is_string()) KeyEaseFromName(vals[7].as_string(), &key.ease);
      if (vals.size() >= 9 && vals[8].is_number()) {
        key.mask = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(vals[8].as_number(63.0))), 1, 63));
      }
      item->transform_keys.push_back(key);
    }
    SettleTransformKeys(&item->transform_keys);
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
    const std::vector<Value>& later_list = ListField(object, "later_rides");
    item->later_rides.reserve(later_list.size());
    for (const Value& ride : later_list) {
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
    item->tune.smoke_boost = std::clamp(IntField(object, "smoke_boost", CarTune::kStockSmoke), 0, 100);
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
      item->vehicle_switches.indicators = static_cast<Indicators>(std::clamp(IntField(*switches, "indicators", 0), 0, 3));
      item->vehicle_switches.cabin_light = BoolField(*switches, "cabin_light", false);
      item->vehicle_switches.siren = BoolField(*switches, "siren", false);
      item->vehicle_switches.roof_down = BoolField(*switches, "roof_down", false);
      item->vehicle_switches.searchlight = BoolField(*switches, "searchlight", false);
      item->vehicle_switches.drift = BoolField(*switches, "drift", false);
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

// --- Zero-allocation structural equality matching FilmToText(a) == FilmToText(b) ---

bool SameNum(float a, float b) {
  if (a == b && std::signbit(a) == std::signbit(b)) return true;
  return !std::isfinite(a) && !std::isfinite(b);
}

bool SameNum(double a, double b) {
  if (a == b && std::signbit(a) == std::signbit(b)) return true;
  if (!std::isfinite(a) && !std::isfinite(b)) return true;
  if (!std::isfinite(a) || !std::isfinite(b)) return false;
  char ba[32], bb[32];
  const size_t la = FormatDouble(a, ba), lb = FormatDouble(b, bb);
  return la == lb && std::memcmp(ba, bb, la) == 0;
}

bool SameFloatArr(const float* a, const float* b, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    if (!SameNum(a[i], b[i])) return false;
  }
  return true;
}

bool SameBend(const KeyBend& a, const KeyBend& b) {
  const bool ba = a.bent(), bb = b.bent();
  if (ba != bb) return false;
  if (!ba) return true;
  return SameNum(a.in_slope, b.in_slope) && SameNum(a.in_reach, b.in_reach) &&
         SameNum(a.out_slope, b.out_slope) && SameNum(a.out_reach, b.out_reach);
}

bool SameBends(const KeyBend* a, const KeyBend* b, int count) {
  for (int i = 0; i < count; ++i) {
    if (!SameBend(a[i], b[i])) return false;
  }
  return true;
}

bool SameViewEq(const CameraView& a, const CameraView& b) {
  if (!SameFloatArr(a.position, b.position, 3) || !SameNum(a.yaw, b.yaw) || !SameNum(a.pitch, b.pitch) ||
      !SameNum(a.roll, b.roll) || !SameNum(a.fov, b.fov) || a.ease != b.ease ||
      !SameBends(a.bends, b.bends, kViewValueCount) || a.anchored != b.anchored) {
    return false;
  }
  return !a.anchored || (SameFloatArr(a.anchor, b.anchor, 3) && SameNum(a.anchor_heading, b.anchor_heading));
}

bool SameBodyKeys(const std::vector<BodyKey>& a, const std::vector<BodyKey>& b) {
  if (a.size() != b.size()) return false;
  const bool ta = std::any_of(a.begin(), a.end(), [](const BodyKey& k) { return k.pitch != 0 || k.roll != 0; });
  const bool tb = std::any_of(b.begin(), b.end(), [](const BodyKey& k) { return k.pitch != 0 || k.roll != 0; });
  if (ta != tb) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (!SameNum(a[i].seconds, b[i].seconds) || !SameFloatArr(a[i].place.data(), b[i].place.data(), 3) ||
        !SameNum(a[i].heading, b[i].heading)) {
      return false;
    }
    if (ta && (!SameNum(a[i].pitch, b[i].pitch) || !SameNum(a[i].roll, b[i].roll))) return false;
  }
  return true;
}

bool SameBodyUse(const BodyUse& a, const BodyUse& b) {
  if (a.has() != b.has()) return false;
  if (!a.has()) return true;
  if (a.file != b.file) return false;
  if ((a.track > 0) != (b.track > 0) || (a.track > 0 && a.track != b.track)) return false;
  if ((a.from != 0.0f) != (b.from != 0.0f) || (a.from != 0.0f && !SameNum(a.from, b.from))) return false;
  if (a.on != b.on) return false;
  if ((a.meets >= 0) != (b.meets >= 0) || (a.meets >= 0 && !SameNum(a.meets, b.meets))) return false;
  if ((a.died >= 0) != (b.died >= 0) || (a.died >= 0 && !SameNum(a.died, b.died))) return false;
  if ((a.held_until >= 0) != (b.held_until >= 0) || (a.held_until >= 0 && !SameNum(a.held_until, b.held_until))) return false;
  if ((a.held_from >= 0) != (b.held_from >= 0) || (a.held_from >= 0 && !SameNum(a.held_from, b.held_from))) return false;
  return true;
}

bool SameWalk(const Walk& a, const Walk& b) {
  if (a.start != b.start || a.take.empty() != b.take.empty()) return false;
  if (!a.take.empty()) {
    if (a.name != b.name || !SameBodyKeys(a.take, b.take)) return false;
    if (a.jumps.size() != b.jumps.size() || !SameFloatArr(a.jumps.data(), b.jumps.data(), a.jumps.size())) return false;
    if (a.climbs.size() != b.climbs.size()) return false;
    for (size_t i = 0; i < a.climbs.size(); ++i) {
      if (!SameNum(a.climbs[i].from, b.climbs[i].from) || !SameNum(a.climbs[i].until, b.climbs[i].until) ||
          a.climbs[i].dict != b.climbs[i].dict || a.climbs[i].clip != b.climbs[i].clip) {
        return false;
      }
    }
    if (a.chute.size() != b.chute.size()) return false;
    for (size_t i = 0; i < a.chute.size(); ++i) {
      if (!SameNum(a.chute[i].at, b.chute[i].at) || a.chute[i].is != b.chute[i].is) return false;
    }
    if (!SameBodyUse(a.body, b.body) || a.apart != b.apart) return false;
    if (a.apart && (!SameFloatArr(a.apart_place.data(), b.apart_place.data(), 3) || !SameNum(a.apart_heading, b.apart_heading))) return false;
    if ((a.under > 0) != (b.under > 0) || (a.under > 0 && !SameNum(a.under, b.under))) return false;
    return true;
  }
  if (a.gait != b.gait || !(a.gait_keys == b.gait_keys)) return false;
  if ((a.curve != 0.0f) != (b.curve != 0.0f) || (a.curve != 0.0f && !SameNum(a.curve, b.curve))) return false;
  if ((a.pace != 1.0f) != (b.pace != 1.0f) || (a.pace != 1.0f && !SameNum(a.pace, b.pace))) return false;
  if (a.points.size() != b.points.size()) return false;
  for (size_t i = 0; i < a.points.size(); ++i) {
    if (!SameFloatArr(a.points[i].data(), b.points[i].data(), 3)) return false;
  }
  return true;
}

bool SameDrive(const Drive& a, const Drive& b, bool blows_up) {
  if (a.start != b.start || a.take.empty() != b.take.empty()) return false;
  if (!a.take.empty()) {
    if (a.name != b.name || !SameBodyKeys(a.take, b.take)) return false;
    if (a.wheels.size() != b.wheels.size()) return false;
    for (size_t i = 0; i < a.wheels.size(); ++i) {
      if (!SameNum(a.wheels[i].time, b.wheels[i].time) || !SameFloatArr(a.wheels[i].omega, b.wheels[i].omega, kSampledWheels)) return false;
    }
    if (a.rotors.size() != b.rotors.size()) return false;
    for (size_t i = 0; i < a.rotors.size(); ++i) {
      if (!SameNum(a.rotors[i].time, b.rotors[i].time) || !SameNum(a.rotors[i].speed, b.rotors[i].speed)) return false;
    }
    if (a.burnouts.size() != b.burnouts.size() || !SameFloatArr(a.burnouts.data(), b.burnouts.data(), a.burnouts.size())) return false;
    if (a.doors.size() != b.doors.size()) return false;
    for (size_t i = 0; i < a.doors.size(); ++i) {
      if (!SameNum(a.doors[i].time, b.doors[i].time) || !(a.doors[i].doors == b.doors[i].doors)) return false;
    }
    if (a.engine_off.size() != b.engine_off.size() || !SameFloatArr(a.engine_off.data(), b.engine_off.data(), a.engine_off.size())) return false;
    if (a.siren_on.size() != b.siren_on.size() || !SameFloatArr(a.siren_on.data(), b.siren_on.data(), a.siren_on.size())) return false;
    if (a.radio_on.size() != b.radio_on.size() || !SameFloatArr(a.radio_on.data(), b.radio_on.data(), a.radio_on.size())) return false;
    if (a.horn_on.size() != b.horn_on.size() || !SameFloatArr(a.horn_on.data(), b.horn_on.data(), a.horn_on.size())) return false;
    if (a.tyres.size() != b.tyres.size()) return false;
    for (size_t i = 0; i < a.tyres.size(); ++i) {
      if (!SameNum(a.tyres[i].time, b.tyres[i].time) || !(a.tyres[i].tyres == b.tyres[i].tyres)) return false;
    }
    if (a.windows.size() != b.windows.size()) return false;
    for (size_t i = 0; i < a.windows.size(); ++i) {
      if (!SameNum(a.windows[i].time, b.windows[i].time) || a.windows[i].broken != b.windows[i].broken) return false;
    }
    if (a.later_damage.size() != b.later_damage.size()) return false;
    for (size_t i = 0; i < a.later_damage.size(); ++i) {
      const DamageNote &na = a.later_damage[i], &nb = b.later_damage[i];
      if (!SameNum(na.seconds, nb.seconds) || na.condition != nb.condition || !SameNum(na.found.damage, nb.found.damage) ||
          !SameNum(na.found.dents, nb.found.dents) || na.found.glass != nb.found.glass) {
        return false;
      }
    }
    if (a.condition != b.condition) return false;
    if (a.condition != 0 && (!SameNum(a.found.damage, b.found.damage) || !SameNum(a.found.dents, b.found.dents) || a.found.glass != b.found.glass)) {
      return false;
    }
    const bool wa = blows_up || a.blown >= 0, wb = blows_up || b.blown >= 0;
    if (wa != wb) return false;
    if (wa && !SameNum(std::max(-1.0f, a.blown), std::max(-1.0f, b.blown))) return false;
    return true;
  }
  if (a.points.size() != b.points.size()) return false;
  for (size_t i = 0; i < a.points.size(); ++i) {
    if (!SameFloatArr(a.points[i].data(), b.points[i].data(), 3)) return false;
  }
  return SameNum(a.curve, b.curve) && SameNum(a.speed, b.speed) && a.rolling_start == b.rolling_start &&
         a.rolling_end == b.rolling_end && a.as_a_car == b.as_a_car;
}

bool SameLookKeys(const std::vector<LookKey>& a, const std::vector<LookKey>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i].frame != b[i].frame || !SameNum(a[i].value, b[i].value) || a[i].ease != b[i].ease || !SameBend(a[i].bend, b[i].bend)) {
      return false;
    }
  }
  return true;
}

bool SameSpeedKeys(const std::vector<SpeedKey>& a, const std::vector<SpeedKey>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i].frame != b[i].frame || !SameNum(a[i].speed, b[i].speed) || a[i].ease != b[i].ease || !SameBend(a[i].bend, b[i].bend)) {
      return false;
    }
  }
  return true;
}

template <typename Worn>
bool SameWorn(const Worn& a, const Worn& b) {
  if (!(a.dress == b.dress) || a.undress != b.undress) return false;
  const auto has_part = [](const Worn& w, const DressPart& p) {
    return std::any_of(w.dress.begin(), w.dress.end(), [&](const DressPiece& piece) { return piece.item == p.item; });
  };
  size_t ia = 0, ib = 0;
  for (;;) {
    while (ia < a.dress_parts.size() && !has_part(a, a.dress_parts[ia])) ++ia;
    while (ib < b.dress_parts.size() && !has_part(b, b.dress_parts[ib])) ++ib;
    if (ia == a.dress_parts.size() && ib == b.dress_parts.size()) return true;
    if (ia == a.dress_parts.size() || ib == b.dress_parts.size()) return false;
    if (!(a.dress_parts[ia] == b.dress_parts[ib])) return false;
    ++ia;
    ++ib;
  }
}

bool SameGun(const Gunplay& a, const Gunplay& b) {
  if (a.empty() != b.empty()) return false;
  if (a.empty()) return true;
  if (a.held.empty() != b.held.empty()) return false;
  if (!a.held.empty()) {
    // Compare serialized "held" transitions.
    auto next_held = [](const std::vector<GunHeld>& h, size_t& idx, const GunHeld*& prev) -> const GunHeld* {
      while (idx < h.size()) {
        const GunHeld& cur = h[idx++];
        const bool another = !prev || prev->weapon != cur.weapon;
        prev = &cur;
        if (another) return &cur;
      }
      return nullptr;
    };
    size_t ia = 0, ib = 0;
    const GunHeld *pa = nullptr, *pb = nullptr;
    for (;;) {
      const GunHeld* ha = next_held(a.held, ia, pa);
      const GunHeld* hb = next_held(b.held, ib, pb);
      if (!ha && !hb) break;
      if (!ha || !hb || ha->frame != hb->frame || ha->weapon != hb->weapon) return false;
    }
    // Compare serialized "places" transitions.
    auto next_place = [](const std::vector<GunHeld>& h, size_t& idx, const GunHeld*& prev) -> const GunHeld* {
      while (idx < h.size()) {
        const GunHeld& cur = h[idx++];
        const bool another = !prev || prev->weapon != cur.weapon;
        const bool emits = cur.place != (another ? kAtTheRightHand : prev->place);
        prev = &cur;
        if (emits) return &cur;
      }
      return nullptr;
    };
    ia = ib = 0;
    pa = pb = nullptr;
    for (;;) {
      const GunHeld* ha = next_place(a.held, ia, pa);
      const GunHeld* hb = next_place(b.held, ib, pb);
      if (!ha && !hb) break;
      if (!ha || !hb || ha->frame != hb->frame || ha->place != hb->place) return false;
    }
    if (a.picked_up != b.picked_up) return false;
  }
  if (a.setups.size() != b.setups.size()) return false;
  for (size_t i = 0; i < a.setups.size(); ++i) {
    const int ta = a.setups[i].tint > 0 ? a.setups[i].tint : 0;
    const int tb = b.setups[i].tint > 0 ? b.setups[i].tint : 0;
    if (a.setups[i].weapon != b.setups[i].weapon || a.setups[i].setup != b.setups[i].setup || ta != tb ||
        a.setups[i].parts != b.setups[i].parts) {
      return false;
    }
  }
  if (a.aims.size() != b.aims.size()) return false;
  for (size_t i = 0; i < a.aims.size(); ++i) {
    if (a.aims[i].from != b.aims[i].from || a.aims[i].until != b.aims[i].until || a.aims[i].target != b.aims[i].target ||
        !SameFloatArr(a.aims[i].at, b.aims[i].at, 3)) {
      return false;
    }
  }
  if (a.shots.size() != b.shots.size()) return false;
  for (size_t i = 0; i < a.shots.size(); ++i) {
    const GunShot &sa = a.shots[i], &sb = b.shots[i];
    if (sa.frame != sb.frame || sa.target != sb.target || !SameFloatArr(sa.at, sb.at, 3) || sa.weapon != sb.weapon) return false;
    if (sa.landed.known() != sb.landed.known()) return false;
    if (sa.landed.known() && (!SameFloatArr(sa.landed.at, sb.landed.at, 3) || !SameNum(sa.landed.after, sb.landed.after) ||
                              sa.landed.blast != sb.landed.blast)) {
      return false;
    }
    if (sa.landed.flight.size() != sb.landed.flight.size()) return false;
    for (size_t k = 0; k < sa.landed.flight.size(); ++k) {
      const FlightKey &fa = sa.landed.flight[k], &fb = sb.landed.flight[k];
      if (!SameNum(fa.after, fb.after) || !SameFloatArr(fa.at, fb.at, 3) || !SameFloatArr(fa.turn, fb.turn, 3)) return false;
    }
  }
  return a.reloads == b.reloads;
}

bool SameItem(const Item& a, const Item& b) {
  if (a.id != b.id || a.kind != b.kind || a.name != b.name || a.detail != b.detail || a.tape != b.tape ||
      a.hidden != b.hidden || a.locked != b.locked || a.passing != b.passing || a.stands_in != b.stands_in) {
    return false;
  }
  if (a.passing || a.kind == ItemKind::Vehicle) {
    if (a.away.size() != b.away.size()) return false;
    for (size_t i = 0; i < a.away.size(); ++i) {
      if (a.away[i].from != b.away[i].from || a.away[i].until != b.away[i].until ||
          a.away[i].after_ride != b.away[i].after_ride || a.away[i].before_ride != b.away[i].before_ride) {
        return false;
      }
    }
  }
  if (a.keys != b.keys || a.views.size() != b.views.size()) return false;
  for (size_t i = 0; i < a.views.size(); ++i) {
    if (!SameViewEq(a.views[i], b.views[i])) return false;
  }
  if (a.kind == ItemKind::Camera) {
    if (a.camera_bone != b.camera_bone || a.rig != b.rig || a.subject != b.subject) return false;
  }
  if (a.kind == ItemKind::Light) {
    if (a.light != b.light) return false;
    for (size_t i = 0; i < a.keys.size(); ++i) {
      const int sa = i < a.switches.size() && a.switches[i] == 0 ? 0 : 1;
      const int sb = i < b.switches.size() && b.switches[i] == 0 ? 0 : 1;
      if (sa != sb) return false;
    }
    if (a.light == LightKind::Own) {
      if ((a.light_colour & 0xFFFFFFu) != (b.light_colour & 0xFFFFFFu) || !SameNum(a.light_bright, b.light_bright) ||
          !SameNum(a.light_reach, b.light_reach)) {
        return false;
      }
      if ((a.light_hue >= 0) != (b.light_hue >= 0)) return false;
      if (a.light_hue >= 0 && (!SameNum(a.light_hue, b.light_hue) || !SameNum(a.light_saturation, b.light_saturation))) return false;
      if (a.light_camera != b.light_camera || a.light_follow != b.light_follow) return false;
      if (a.light_follow != 0 && (a.light_turns != b.light_turns || !SameFloatArr(a.light_offset, b.light_offset, 3))) return false;
      const LightPresetInfo *pa = LightPresetOf(a.light_preset), *pb = LightPresetOf(b.light_preset);
      if ((pa != nullptr) != (pb != nullptr)) return false;
      if (pa && std::strcmp(pa->word, pb->word) != 0) return false;
      const bool da = a.light_shape != LightShape::Point || pa != nullptr;
      const bool db = b.light_shape != LightShape::Point || pb != nullptr;
      if (da != db) return false;
      if (da) {
        if (a.light_shape != b.light_shape || a.light_target != b.light_target || !SameNum(a.light_yaw, b.light_yaw) ||
            !SameNum(a.light_pitch, b.light_pitch) || !SameNum(a.light_cone, b.light_cone) || !SameNum(a.light_edge, b.light_edge) ||
            !SameNum(a.light_width, b.light_width) || !SameNum(a.light_height, b.light_height) ||
            ((a.light_roll != 0) != (b.light_roll != 0)) || (a.light_roll != 0 && !SameNum(a.light_roll, b.light_roll)) ||
            a.light_mode != b.light_mode || a.light_shadows != b.light_shadows) {
          return false;
        }
      }
      if (!SameLookKeys(a.light_bright_keys, b.light_bright_keys) || !SameLookKeys(a.light_reach_keys, b.light_reach_keys)) return false;
      if (a.light_colour_keys.size() != b.light_colour_keys.size()) return false;
      for (size_t i = 0; i < a.light_colour_keys.size(); ++i) {
        const LookKey &ka = a.light_colour_keys[i], &kb = b.light_colour_keys[i];
        if (ka.frame != kb.frame || ka.ease != kb.ease ||
            static_cast<unsigned>(ClampLightValue(LightValue::Colour, ka.value)) !=
                static_cast<unsigned>(ClampLightValue(LightValue::Colour, kb.value))) {
          return false;
        }
      }
    }
  }
  if (a.clips.size() != b.clips.size()) return false;
  for (size_t i = 0; i < a.clips.size(); ++i) {
    const Clip &ca = a.clips[i], &cb = b.clips[i];
    if (ca.start != cb.start || ca.length != cb.length || ca.label != cb.label || !SameNum(ClipSpeed(ca.speed), ClipSpeed(cb.speed)) ||
        ca.reverse != cb.reverse || (ca.in > 0 ? ca.in : 0) != (cb.in > 0 ? cb.in : 0) || ca.hold != cb.hold ||
        ca.to_end != cb.to_end || ca.ease_in != cb.ease_in || ca.ease_out != cb.ease_out || ca.upper_body != cb.upper_body) {
      return false;
    }
  }
  if (!SameFloatArr(a.position, b.position, 3) || a.marked != b.marked || !SameNum(a.heading, b.heading) || a.faced != b.faced) return false;
  if (a.kind == ItemKind::Prop) {
    const bool ta = a.tilt[0] != 0 || a.tilt[1] != 0, tb = b.tilt[0] != 0 || b.tilt[1] != 0;
    if (ta != tb || (ta && !SameFloatArr(a.tilt, b.tilt, 2))) return false;
    if (a.solid != b.solid || a.screen_movie != b.screen_movie) return false;
    const float ba = ClampScreenBrightness(a.screen_brightness), bb = ClampScreenBrightness(b.screen_brightness);
    const bool wa = std::fabs(ba - 1.0f) > 1e-3f, wb = std::fabs(bb - 1.0f) > 1e-3f;
    if (wa != wb || (wa && !SameNum(ba, bb))) return false;
  }
  if (a.kind == ItemKind::Actor) {
    if ((a.aim_target > 0 ? a.aim_target : 0) != (b.aim_target > 0 ? b.aim_target : 0)) return false;
    if (a.aim_has_point != b.aim_has_point || (a.aim_has_point && !SameFloatArr(a.aim_point, b.aim_point, 3))) return false;
    const int oa = a.outfit > 0 ? a.outfit : 0, ob = b.outfit > 0 ? b.outfit : 0;
    if (oa != ob || (oa > 0 && (a.outfit == a.outfit_given) != (b.outfit == b.outfit_given))) return false;
    if (a.custom != b.custom || !SameWorn(a, b)) return false;
    if (!a.custom && (!a.dress_at.empty() || !b.dress_at.empty())) {
      const std::vector<DressTime> ta = DressTimesOf(a), tb = DressTimesOf(b);
      if (ta.empty() != tb.empty()) return false;
      if (!ta.empty()) {
        if (a.dress_sets.size() != b.dress_sets.size() || ta.size() != tb.size()) return false;
        for (size_t i = 0; i < a.dress_sets.size(); ++i) {
          const DressSet &sa = a.dress_sets[i], &sb = b.dress_sets[i];
          const int soa = sa.outfit > 0 ? sa.outfit : 0, sob = sb.outfit > 0 ? sb.outfit : 0;
          if (soa != sob || (soa > 0 && (sa.outfit == sa.outfit_given) != (sb.outfit == sb.outfit_given)) || !SameWorn(sa, sb)) return false;
        }
        for (size_t i = 0; i < ta.size(); ++i) {
          if (ta[i].set != tb[i].set || !SameNum(std::round(ta[i].frame * 1000) / 1000, std::round(tb[i].frame * 1000) / 1000)) return false;
        }
      }
    }
    const bool ra = a.rides > 0, rb = b.rides > 0;
    if (ra != rb) return false;
    if (ra) {
      if (a.rides != b.rides || (a.seat > 0 ? a.seat : 0) != (b.seat > 0 ? b.seat : 0) ||
          (a.rides_from > 0 ? a.rides_from : 0) != (b.rides_from > 0 ? b.rides_from : 0)) {
        return false;
      }
      const bool ua = a.rides_until > a.rides_from, ub = b.rides_until > b.rides_from;
      if (ua != ub || (ua && a.rides_until != b.rides_until)) return false;
      if (a.later_rides.size() != b.later_rides.size()) return false;
      for (size_t i = 0; i < a.later_rides.size(); ++i) {
        const Ride &la = a.later_rides[i], &lb = b.later_rides[i];
        const bool lua = la.until > la.from, lub = lb.until > lb.from;
        if (la.vehicle != lb.vehicle || (la.seat > 0 ? la.seat : 0) != (lb.seat > 0 ? lb.seat : 0) ||
            la.from != lb.from || lua != lub || (lua && la.until != lb.until)) {
          return false;
        }
      }
      if (!SameBodyUse(a.seat_body, b.seat_body)) return false;
      if (a.seat_body.has() && (a.seat_body_at > 0 ? a.seat_body_at : 0) != (b.seat_body_at > 0 ? b.seat_body_at : 0)) return false;
    }
    const bool pa = a.perch > 0 && !a.perch_spot.empty(), pb = b.perch > 0 && !b.perch_spot.empty();
    if (pa != pb || (pa && (a.perch != b.perch || a.perch_spot != b.perch_spot))) return false;
    if (a.under != b.under) return false;
    if (a.faces.size() != b.faces.size()) return false;
    for (size_t i = 0; i < a.faces.size(); ++i) {
      const FaceKey &fa = a.faces[i], &fb = b.faces[i];
      if (fa.frame != fb.frame || fa.face != fb.face || fa.in != fb.in ||
          (fa.pace != 1) != (fb.pace != 1) || (fa.pace != 1 && !SameNum(fa.pace, fb.pace)) ||
          (fa.amount != 1) != (fb.amount != 1) || (fa.amount != 1 && !SameNum(fa.amount, fb.amount))) {
        return false;
      }
    }
    if (a.pose.size() != b.pose.size()) return false;
    for (size_t i = 0; i < a.pose.size(); ++i) {
      if (a.pose[i].joint != b.pose[i].joint || a.pose[i].keys.size() != b.pose[i].keys.size()) return false;
      for (size_t k = 0; k < a.pose[i].keys.size(); ++k) {
        const PoseKey &ka = a.pose[i].keys[k], &kb = b.pose[i].keys[k];
        const bool ma = ka.move[0] != 0 || ka.move[1] != 0 || ka.move[2] != 0;
        const bool mb = kb.move[0] != 0 || kb.move[1] != 0 || kb.move[2] != 0;
        if (ka.frame != kb.frame || !SameFloatArr(ka.turn, kb.turn, 3) || ma != mb ||
            (ma && !SameFloatArr(ka.move, kb.move, 3)) || ka.ease != kb.ease || !SameBends(ka.bends, kb.bends, 6)) {
          return false;
        }
      }
    }
    if (a.hold_right != b.hold_right || a.hold_left != b.hold_left ||
        (a.floor_cash > 0 ? a.floor_cash : 0) != (b.floor_cash > 0 ? b.floor_cash : 0) || a.weapon != b.weapon) {
      return false;
    }
    if (!SameGun(a.gun, b.gun)) return false;
    if ((a.dies_at >= 0) != (b.dies_at >= 0)) return false;
    if (a.dies_at >= 0 && (a.dies_at != b.dies_at || (a.killed_by > 0 ? a.killed_by : 0) != (b.killed_by > 0 ? b.killed_by : 0))) return false;
  }
  if (a.kit != b.kit) return false;
  if (a.walks.size() != b.walks.size()) return false;
  for (size_t i = 0; i < a.walks.size(); ++i) {
    if (!SameWalk(a.walks[i], b.walks[i])) return false;
  }
  if (a.cues.size() != b.cues.size()) return false;
  for (size_t i = 0; i < a.cues.size(); ++i) {
    if (a.cues[i].frame != b.cues[i].frame || a.cues[i].kind != b.cues[i].kind) return false;
  }
  if (a.drives.size() != b.drives.size()) return false;
  for (size_t i = 0; i < a.drives.size(); ++i) {
    if (!SameDrive(a.drives[i], b.drives[i], !a.cues.empty())) return false;
  }
  if ((a.burnout_start >= 0) != (b.burnout_start >= 0)) return false;
  if (a.burnout_start >= 0 && (a.burnout_start != b.burnout_start || !SameNum(a.burnout_seconds, b.burnout_seconds))) return false;
  if (a.tune.grip != b.tune.grip || a.tune.flames != b.tune.flames || a.tune.size != b.tune.size ||
      a.tune.interval != b.tune.interval || a.tune.colour != b.tune.colour || a.tune.smoke_tail != b.tune.smoke_tail ||
      a.tune.smoke_light != b.tune.smoke_light || a.tune.smoke_boost != b.tune.smoke_boost ||
      a.tire_smoke != b.tire_smoke || (a.smoke_linger != 1.8f) != (b.smoke_linger != 1.8f) ||
      (a.smoke_linger != 1.8f && !SameNum(a.smoke_linger, b.smoke_linger))) {
    return false;
  }
  if (!(a.parts == b.parts) || a.seat_places.size() != b.seat_places.size()) return false;
  for (size_t i = 0; i < a.seat_places.size(); ++i) {
    const SeatPlace &sa = a.seat_places[i], &sb = b.seat_places[i];
    if (!SameNum(static_cast<float>(sa.seat), static_cast<float>(sb.seat)) || !SameNum(sa.at.across, sb.at.across) ||
        !SameNum(sa.at.along, sb.at.along) || !SameNum(sa.at.up, sb.at.up) || !SameNum(sa.at.turn, sb.at.turn)) {
      return false;
    }
  }
  if ((a.spin_out >= 0 ? a.spin_out : -1) != (b.spin_out >= 0 ? b.spin_out : -1)) return false;
  if (a.engine != b.engine || a.vehicle_switches != b.vehicle_switches) return false;
  if (a.animation != b.animation || !SameNum(a.speed, b.speed) || !SameNum(a.focal_mm, b.focal_mm) ||
      !SameNum(a.aperture, b.aperture) || !SameNum(a.focus_m, b.focus_m) || !SameNum(a.shake, b.shake)) {
    return false;
  }
  if ((a.shake_pace != 1.0f) != (b.shake_pace != 1.0f) || (a.shake_pace != 1.0f && !SameNum(a.shake_pace, b.shake_pace))) return false;
  if ((a.smooth > 0.0f) != (b.smooth > 0.0f) || (a.smooth > 0.0f && !SameNum(a.smooth, b.smooth))) return false;
  if ((a.rattle > 0.0f) != (b.rattle > 0.0f) || (a.rattle > 0.0f && !SameNum(a.rattle, b.rattle))) return false;
  if ((a.phone_flash > 0.0f) != (b.phone_flash > 0.0f) || (a.phone_flash > 0.0f && !SameNum(a.phone_flash, b.phone_flash))) return false;
  if (a.af_breathe != b.af_breathe || a.phone_walk != b.phone_walk || a.phone_overlay != b.phone_overlay ||
      a.phone_portrait != b.phone_portrait || (a.phone_seed > 0 ? a.phone_seed : 0) != (b.phone_seed > 0 ? b.phone_seed : 0) ||
      (a.phone_pace != 1.0f) != (b.phone_pace != 1.0f) || (a.phone_pace != 1.0f && !SameNum(a.phone_pace, b.phone_pace))) {
    return false;
  }
  if (!a.played.same_storage(b.played)) {
    if (a.played.size() != b.played.size()) return false;
    for (size_t i = 0; i < a.played.size(); ++i) {
      const PlayedView &pa = a.played[i], &pb = b.played[i];
      if (!SameNum(pa.frame, pb.frame) || !SameFloatArr(pa.position, pb.position, 3) || !SameNum(pa.yaw, pb.yaw) ||
          !SameNum(pa.pitch, pb.pitch) || !SameNum(pa.roll, pb.roll) || !SameNum(pa.fov, pb.fov)) {
        return false;
      }
    }
  }
  return SameNum(a.time_of_day, b.time_of_day) && SameNum(a.fog, b.fog) && SameNum(a.time_scale, b.time_scale) && a.hud == b.hud;
}

bool SameThingPose(const ThingPose& a, const ThingPose& b) {
  for (int i = 0; i < 3; ++i) {
    if (!SameNum(std::round(static_cast<double>(a.at[i]) * 1e3) / 1e3, std::round(static_cast<double>(b.at[i]) * 1e3) / 1e3)) return false;
  }
  for (int i = 0; i < 4; ++i) {
    if (!SameNum(std::round(static_cast<double>(a.turn[i]) * 1e4) / 1e4, std::round(static_cast<double>(b.turn[i]) * 1e4) / 1e4)) return false;
  }
  return true;
}

bool SamePlaceRecord(const PlaceRecord& a, const PlaceRecord& b) {
  if (!SameNum(a.seconds, b.seconds)) return false;
  if (a.on.size() != b.on.size()) return false;
  for (size_t i = 0; i < a.on.size(); ++i) {
    if (a.on[i].key != b.on[i].key || a.on[i].state != b.on[i].state) return false;
  }
  const auto same_changes = [](const std::vector<PlaceRecord::Change>& ca, const std::vector<PlaceRecord::Change>& cb) {
    if (ca.size() != cb.size()) return false;
    for (size_t i = 0; i < ca.size(); ++i) {
      if (std::llround(ca[i].seconds * 1000) != std::llround(cb[i].seconds * 1000) ||
          ca[i].now.key != cb[i].now.key || ca[i].now.state != cb[i].now.state) {
        return false;
      }
    }
    return true;
  };
  if (!same_changes(a.changes, b.changes) || !same_changes(a.lamps, b.lamps)) return false;
  if (a.insides.size() != b.insides.size()) return false;
  for (size_t i = 0; i < a.insides.size(); ++i) {
    const PlaceRecord::Inside &ia = a.insides[i], &ib = b.insides[i];
    if (!SameNum(ia.seconds, ib.seconds) || ia.who != ib.who || ia.inside.name != ib.inside.name) return false;
    if (ia.inside.name != 0) {
      if (!SameFloatArr(ia.inside.middle, ib.inside.middle, 3) || !SameFloatArr(ia.inside.asked_at, ib.inside.asked_at, 3) ||
          !SameNum(ia.inside.reach, ib.inside.reach) || ia.inside.piece != ib.inside.piece || ia.inside.state != ib.inside.state ||
          ia.inside.off != ib.inside.off || ia.inside.furniture_read != ib.inside.furniture_read ||
          (ia.inside.furniture_read && ia.inside.sets != ib.inside.sets)) {
        return false;
      }
    }
  }
  if (a.timecycles.size() != b.timecycles.size()) return false;
  for (size_t i = 0; i < a.timecycles.size(); ++i) {
    if (!SameNum(a.timecycles[i].seconds, b.timecycles[i].seconds) || a.timecycles[i].hash != b.timecycles[i].hash ||
        !SameNum(a.timecycles[i].strength, b.timecycles[i].strength)) {
      return false;
    }
  }
  if (a.lamp_presets.size() != b.lamp_presets.size()) return false;
  for (size_t i = 0; i < a.lamp_presets.size(); ++i) {
    if (!SameNum(a.lamp_presets[i].seconds, b.lamp_presets[i].seconds) || a.lamp_presets[i].target != b.lamp_presets[i].target ||
        a.lamp_presets[i].preset != b.lamp_presets[i].preset) {
      return false;
    }
  }
  return true;
}

bool SameOverlay(const Overlay& a, const Overlay& b) {
  if (a.id != b.id || a.look.kind != b.look.kind || a.look.blend != b.look.blend || !SameNum(a.look.speed, b.look.speed)) return false;
  const OverlayKindInfo& info = OverlayInfo(a.look.kind);
  for (int i = 0; i < info.values; ++i) {
    if (!SameNum(a.look.value[i], b.look.value[i])) return false;
  }
  for (int c = 0; c < 2; ++c) {
    if (info.colour_label[c] && !SameFloatArr(a.look.colour[c], b.look.colour[c], 3)) return false;
  }
  if (a.ready != b.ready || (!a.ready.empty() && a.ready_own != b.ready_own)) return false;
  if (a.first != b.first || a.length != b.length || a.to_end != b.to_end) return false;
  if ((a.whole > 0) != (b.whole > 0) || (a.whole > 0 && (a.skip != b.skip || a.whole != b.whole))) return false;
  if ((a.fade_in > 0 ? a.fade_in : 0) != (b.fade_in > 0 ? b.fade_in : 0)) return false;
  if ((a.fade_out > 0 ? a.fade_out : 0) != (b.fade_out > 0 ? b.fade_out : 0)) return false;
  return SameNum(a.amount, b.amount) && a.mirror_x == b.mirror_x && a.mirror_y == b.mirror_y &&
         a.variation == b.variation && SameLookKeys(a.amount_keys, b.amount_keys);
}

bool SameShot(const Shot& a, const Shot& b) {
  if (a.id != b.id || a.name != b.name || a.length != b.length || a.note != b.note || a.capture_whole != b.capture_whole) return false;
  const bool ca = a.capture_out > a.capture_in && a.capture_in >= 0;
  const bool cb = b.capture_out > b.capture_in && b.capture_in >= 0;
  if (ca != cb || (ca && (a.capture_in != b.capture_in || a.capture_out != b.capture_out))) return false;
  if (a.markers != b.markers || a.freezes != b.freezes) return false;
  if (a.items.size() != b.items.size()) return false;
  for (size_t i = 0; i < a.items.size(); ++i) {
    if (!SameItem(a.items[i], b.items[i])) return false;
  }
  // Blasts (filtered by HasBlast).
  {
    size_t ia = 0, ib = 0;
    for (;;) {
      while (ia < a.blasts.size() && !HasBlast(a, a.blasts[ia])) ++ia;
      while (ib < b.blasts.size() && !HasBlast(b, b.blasts[ib])) ++ib;
      if (ia == a.blasts.size() && ib == b.blasts.size()) break;
      if (ia == a.blasts.size() || ib == b.blasts.size()) return false;
      const WorldBlast &ba = a.blasts[ia++], &bb = b.blasts[ib++];
      if (ba.frame != bb.frame || ba.kind != bb.kind || !SameFloatArr(ba.at, bb.at, 3) ||
          !SameNum(ba.size, bb.size) || ba.by != bb.by || ba.ride != bb.ride) {
        return false;
      }
    }
  }
  // Things (filtered by !keys.empty() && HasThing).
  {
    size_t ia = 0, ib = 0;
    for (;;) {
      while (ia < a.things.size() && (a.things[ia].keys.empty() || !HasThing(a, a.things[ia]))) ++ia;
      while (ib < b.things.size() && (b.things[ib].keys.empty() || !HasThing(b, b.things[ib]))) ++ib;
      if (ia == a.things.size() && ib == b.things.size()) break;
      if (ia == a.things.size() || ib == b.things.size()) return false;
      const WorldThing &ta = a.things[ia++], &tb = b.things[ib++];
      if (ta.id != tb.id || ta.model != tb.model || !SameThingPose(ta.home, tb.home) ||
          ta.stood != tb.stood || ta.ends != tb.ends || ta.by != tb.by || ta.ride != tb.ride ||
          ta.keys.size() != tb.keys.size()) {
        return false;
      }
      for (size_t k = 0; k < ta.keys.size(); ++k) {
        if (ta.keys[k].frame != tb.keys[k].frame || ta.keys[k].gone != tb.keys[k].gone || !SameThingPose(ta.keys[k].pose, tb.keys[k].pose)) return false;
      }
    }
  }
  if (a.scene_clock != b.scene_clock) return false;
  // Thing ways (filtered by model != 0 && !keys.empty()).
  {
    size_t ia = 0, ib = 0;
    for (;;) {
      while (ia < a.thing_ways.size() && (a.thing_ways[ia].model == 0 || a.thing_ways[ia].keys.empty())) ++ia;
      while (ib < b.thing_ways.size() && (b.thing_ways[ib].model == 0 || b.thing_ways[ib].keys.empty())) ++ib;
      if (ia == a.thing_ways.size() && ib == b.thing_ways.size()) break;
      if (ia == a.thing_ways.size() || ib == b.thing_ways.size()) return false;
      const ThingWay &wa = a.thing_ways[ia++], &wb = b.thing_ways[ib++];
      if (wa.frame != wb.frame || wa.model != wb.model || wa.kind != wb.kind || wa.tag != wb.tag ||
          wa.stays != wb.stays || wa.keys.size() != wb.keys.size()) {
        return false;
      }
      for (size_t k = 0; k < wa.keys.size(); ++k) {
        const ThingWayKey &ka = wa.keys[k], &kb = wb.keys[k];
        if (ka.shown != kb.shown ||
            !SameNum(std::round(static_cast<double>(ka.t) * 1e4) / 1e4, std::round(static_cast<double>(kb.t) * 1e4) / 1e4)) {
          return false;
        }
        for (int j = 0; j < 3; ++j) {
          if (!SameNum(std::round(static_cast<double>(ka.at[j]) * 1e3) / 1e3,
                       std::round(static_cast<double>(kb.at[j]) * 1e3) / 1e3)) {
            return false;
          }
        }
        for (int j = 0; j < 4; ++j) {
          if (!SameNum(std::round(static_cast<double>(ka.turn[j]) * 1e4) / 1e4,
                       std::round(static_cast<double>(kb.turn[j]) * 1e4) / 1e4)) {
            return false;
          }
        }
      }
    }
  }
  // Doors (filtered by !keys.empty() && HasDoor).
  {
    size_t ia = 0, ib = 0;
    for (;;) {
      while (ia < a.doors.size() && (a.doors[ia].keys.empty() || !HasDoor(a, a.doors[ia]))) ++ia;
      while (ib < b.doors.size() && (b.doors[ib].keys.empty() || !HasDoor(b, b.doors[ib]))) ++ib;
      if (ia == a.doors.size() && ib == b.doors.size()) break;
      if (ia == a.doors.size() || ib == b.doors.size()) return false;
      const WorldDoor &da = a.doors[ia++], &db = b.doors[ib++];
      if (da.id != db.id || da.type != db.type || !SameFloatArr(da.at, db.at, 3) ||
          da.stood != db.stood || da.broke != db.broke || da.by != db.by || da.ride != db.ride || da.keys.size() != db.keys.size()) {
        return false;
      }
      for (size_t k = 0; k < da.keys.size(); ++k) {
        if (da.keys[k].frame != db.keys[k].frame || !SameNum(da.keys[k].open, db.keys[k].open)) return false;
      }
    }
  }
  // Skies (filtered by non-empty && HasSky).
  {
    size_t ia = 0, ib = 0;
    for (;;) {
      while (ia < a.skies.size() && ((a.skies[ia].hours.empty() && a.skies[ia].weather.empty()) || !HasSky(a, a.skies[ia]))) ++ia;
      while (ib < b.skies.size() && ((b.skies[ib].hours.empty() && b.skies[ib].weather.empty()) || !HasSky(b, b.skies[ib]))) ++ib;
      if (ia == a.skies.size() && ib == b.skies.size()) break;
      if (ia == a.skies.size() || ib == b.skies.size()) return false;
      const WorldSky &sa = a.skies[ia++], &sb = b.skies[ib++];
      if (SkyBy(a, sa) != SkyBy(b, sb) || sa.take != sb.take ||
          sa.hours.size() != sb.hours.size() || sa.weather.size() != sb.weather.size()) {
        return false;
      }
      for (size_t k = 0; k < sa.hours.size(); ++k) {
        if (sa.hours[k].frame != sb.hours[k].frame || !SameNum(sa.hours[k].hour, sb.hours[k].hour)) return false;
      }
      for (size_t k = 0; k < sa.weather.size(); ++k) {
        const SkyWeather &wa = sa.weather[k], &wb = sb.weather[k];
        if (wa.frame != wb.frame || wa.from != wb.from || wa.to != wb.to ||
            !SameNum(wa.blend, wb.blend) || !SameNum(wa.rain, wb.rain)) {
          return false;
        }
      }
    }
  }
  // Winds (filtered by HasWind).
  {
    size_t ia = 0, ib = 0;
    for (;;) {
      while (ia < a.winds.size() && !HasWind(a, a.winds[ia])) ++ia;
      while (ib < b.winds.size() && !HasWind(b, b.winds[ib])) ++ib;
      if (ia == a.winds.size() && ib == b.winds.size()) break;
      if (ia == a.winds.size() || ib == b.winds.size()) return false;
      const WorldWind &wa = a.winds[ia++], &wb = b.winds[ib++];
      if (WindBy(a, wa) != WindBy(b, wb) || wa.take != wb.take || wa.keys.size() != wb.keys.size()) return false;
      for (size_t k = 0; k < wa.keys.size(); ++k) {
        const WindKey &ka = wa.keys[k], &kb = wb.keys[k];
        if (ka.frame != kb.frame || !SameNum(ka.time, kb.time) || !SameNum(ka.speed, kb.speed) ||
            !SameNum(ka.strength, kb.strength)) return false;
        for (int j = 0; j < 3; ++j) {
          if (!SameNum(ka.base_dir[j], kb.base_dir[j]) || !SameNum(ka.base_vel[j], kb.base_vel[j]) ||
              !SameNum(ka.gust_vel[j], kb.gust_vel[j]) || !SameNum(ka.smooth_vel[j], kb.smooth_vel[j]) ||
              !SameNum(ka.field_pos[j], kb.field_pos[j])) return false;
        }
        for (int j = 0; j < 4; ++j) {
          if (!SameNum(ka.gust_wave[j], kb.gust_wave[j])) return false;
        }
      }
    }
  }
  // Vegetation (filtered by HasVegetation).
  {
    size_t ia = 0, ib = 0;
    for (;;) {
      while (ia < a.vegetation.size() && !HasVegetation(a, a.vegetation[ia])) ++ia;
      while (ib < b.vegetation.size() && !HasVegetation(b, b.vegetation[ib])) ++ib;
      if (ia == a.vegetation.size() && ib == b.vegetation.size()) break;
      if (ia == a.vegetation.size() || ib == b.vegetation.size()) return false;
      const WorldVegetation &va = a.vegetation[ia++], &vb = b.vegetation[ib++];
      if (va.id != vb.id || va.model != vb.model || va.joints != vb.joints ||
          VegetationBy(a, va) != VegetationBy(b, vb) || va.take != vb.take ||
          va.damage.size() != vb.damage.size() || va.keys.size() != vb.keys.size()) return false;
      for (int j = 0; j < 3; ++j) {
        if (!SameNum(va.at[j], vb.at[j])) return false;
      }
      for (size_t k = 0; k < va.damage.size(); ++k) {
        if (va.damage[k].frame != vb.damage[k].frame || va.damage[k].broken != vb.damage[k].broken ||
            va.damage[k].broken_mask != vb.damage[k].broken_mask) return false;
      }
      for (size_t k = 0; k < va.keys.size(); ++k) {
        if (va.keys[k].frame != vb.keys[k].frame || va.keys[k].branches.size() != vb.keys[k].branches.size()) return false;
        for (size_t j = 0; j < va.keys[k].branches.size(); ++j) {
          const VegBranchDelta &da = va.keys[k].branches[j], &db = vb.keys[k].branches[j];
          if (da.bone != db.bone || da.broken != db.broken) return false;
          for (int c = 0; c < 4; ++c) {
            if (!SameNum(da.turn[c], db.turn[c])) return false;
          }
          for (int c = 0; c < 3; ++c) {
            if (!SameNum(da.shift[c], db.shift[c])) return false;
          }
        }
      }
    }
  }
  // Wheel FX, Ped Stains, Vehicle Dirt.
  {
    size_t ia = 0, ib = 0;
    for (;;) {
      while (ia < a.wheel_fx.size() && !HasWheelFx(a, a.wheel_fx[ia])) ++ia;
      while (ib < b.wheel_fx.size() && !HasWheelFx(b, b.wheel_fx[ib])) ++ib;
      if (ia == a.wheel_fx.size() && ib == b.wheel_fx.size()) break;
      if (ia == a.wheel_fx.size() || ib == b.wheel_fx.size()) return false;
      const WorldWheelFx &fa = a.wheel_fx[ia++], &fb = b.wheel_fx[ib++];
      if (fa.item != fb.item || fa.by != fb.by || fa.take != fb.take || fa.events.size() != fb.events.size()) return false;
      for (size_t k = 0; k < fa.events.size(); ++k) {
        const WheelFxEvent &ea = fa.events[k], &eb = fb.events[k];
        if (ea.frame != eb.frame || ea.wheel != eb.wheel || ea.surface != eb.surface || ea.burnout != eb.burnout ||
            ea.wet != eb.wet || ea.color[0] != eb.color[0] || ea.color[1] != eb.color[1] || ea.color[2] != eb.color[2] ||
            !SameNum(ea.at[0], eb.at[0]) || !SameNum(ea.at[1], eb.at[1]) || !SameNum(ea.at[2], eb.at[2]) ||
            !SameNum(ea.heading, eb.heading) || !SameNum(ea.slip, eb.slip) || !SameNum(ea.scale, eb.scale) ||
            !SameNum(ea.skid_width, eb.skid_width) || !SameNum(ea.skid_alpha, eb.skid_alpha)) return false;
      }
    }
  }
  {
    size_t ia = 0, ib = 0;
    for (;;) {
      while (ia < a.ped_stains.size() && !HasPedStains(a, a.ped_stains[ia])) ++ia;
      while (ib < b.ped_stains.size() && !HasPedStains(b, b.ped_stains[ib])) ++ib;
      if (ia == a.ped_stains.size() && ib == b.ped_stains.size()) break;
      if (ia == a.ped_stains.size() || ib == b.ped_stains.size()) return false;
      const WorldPedStains &sa = a.ped_stains[ia++], &sb = b.ped_stains[ib++];
      if (sa.item != sb.item || sa.by != sb.by || sa.take != sb.take || sa.keys.size() != sb.keys.size()) return false;
      for (size_t k = 0; k < sa.keys.size(); ++k) {
        const PedStainKey &ka = sa.keys[k], &kb = sb.keys[k];
        if (ka.frame != kb.frame || ka.zone_mask != kb.zone_mask || !SameNum(ka.wetness, kb.wetness) ||
            !SameNum(ka.wet_height, kb.wet_height) || !SameNum(ka.sweat, kb.sweat) || !SameNum(ka.blood, kb.blood) ||
            !SameNum(ka.dirt, kb.dirt)) return false;
      }
    }
  }
  {
    size_t ia = 0, ib = 0;
    for (;;) {
      while (ia < a.vehicle_dirt.size() && !HasVehicleDirt(a, a.vehicle_dirt[ia])) ++ia;
      while (ib < b.vehicle_dirt.size() && !HasVehicleDirt(b, b.vehicle_dirt[ib])) ++ib;
      if (ia == a.vehicle_dirt.size() && ib == b.vehicle_dirt.size()) break;
      if (ia == a.vehicle_dirt.size() || ib == b.vehicle_dirt.size()) return false;
      const WorldVehicleDirt &da = a.vehicle_dirt[ia++], &db = b.vehicle_dirt[ib++];
      if (da.item != db.item || da.by != db.by || da.take != db.take || da.keys.size() != db.keys.size()) return false;
      for (size_t k = 0; k < da.keys.size(); ++k) {
        const VehicleDirtKey &ka = da.keys[k], &kb = db.keys[k];
        if (ka.frame != kb.frame || !SameNum(ka.dirt, kb.dirt) || !SameNum(ka.mud, kb.mud) || !SameNum(ka.blood, kb.blood))
          return false;
      }
    }
  }
  // Places (filtered by HasPlace).
  {
    size_t ia = 0, ib = 0;
    for (;;) {
      while (ia < a.places.size() && !HasPlace(a, a.places[ia])) ++ia;
      while (ib < b.places.size() && !HasPlace(b, b.places[ib])) ++ib;
      if (ia == a.places.size() && ib == b.places.size()) break;
      if (ia == a.places.size() || ib == b.places.size()) return false;
      const WorldPlace &pa = a.places[ia++], &pb = b.places[ib++];
      WorldSky sa, sb;
      sa.by = pa.by;
      sb.by = pb.by;
      if (SkyBy(a, sa) != SkyBy(b, sb) || pa.take != pb.take || pa.from != pb.from) return false;
      if (pa.kept != pb.kept && !SamePlaceRecord(*pa.kept, *pb.kept)) return false;
    }
  }
  for (int i = 0; i < kLookChannelCount; ++i) {
    const LookChannel channel = static_cast<LookChannel>(i);
    if (!SameLookKeys(LookKeysOf(a, channel), LookKeysOf(b, channel))) return false;
  }
  if (!SameSpeedKeys(a.speed_keys, b.speed_keys)) return false;
  if (a.overlays.size() != b.overlays.size()) return false;
  for (size_t i = 0; i < a.overlays.size(); ++i) {
    if (!SameOverlay(a.overlays[i], b.overlays[i])) return false;
  }
  if (a.dof_focus_actor != b.dof_focus_actor) return false;
  if ((a.focus_seconds != 0.32f) != (b.focus_seconds != 0.32f) ||
      (a.focus_seconds != 0.32f && !SameNum(a.focus_seconds, b.focus_seconds))) {
    return false;
  }
  if ((a.focus_offset != 0) != (b.focus_offset != 0) || (a.focus_offset != 0 && !SameNum(a.focus_offset, b.focus_offset))) return false;
  if ((a.focus_u != 0.5f) != (b.focus_u != 0.5f) || (a.focus_u != 0.5f && !SameNum(a.focus_u, b.focus_u))) return false;
  if ((a.focus_v != 0.5f) != (b.focus_v != 0.5f) || (a.focus_v != 0.5f && !SameNum(a.focus_v, b.focus_v))) return false;
  if (a.dof_enabled != b.dof_enabled || a.optical_pull != b.optical_pull || a.dof_bypass != b.dof_bypass) return false;
  if ((a.focus_metres != 5.0f) != (b.focus_metres != 5.0f) ||
      (a.focus_metres != 5.0f && !SameNum(a.focus_metres, b.focus_metres))) {
    return false;
  }
  if ((a.blur_amount != 0.5f) != (b.blur_amount != 0.5f) ||
      (a.blur_amount != 0.5f && !SameNum(a.blur_amount, b.blur_amount))) {
    return false;
  }
  if ((a.bokeh_radius > 0) != (b.bokeh_radius > 0) || (a.bokeh_radius > 0 && !SameNum(a.bokeh_radius, b.bokeh_radius))) return false;
  if ((a.bokeh_highlights != 0.35f) != (b.bokeh_highlights != 0.35f) ||
      (a.bokeh_highlights != 0.35f && !SameNum(a.bokeh_highlights, b.bokeh_highlights))) {
    return false;
  }
  return a.bokeh_blades == b.bokeh_blades;
}

bool SameFilmWorld(const FilmWorld& a, const FilmWorld& b) {
  if (a.empty() && b.empty()) return true;
  if ((a.hour >= 0) != (b.hour >= 0) || (a.hour >= 0 && !SameNum(a.hour, b.hour))) return false;
  if ((a.clock_runs >= 0) != (b.clock_runs >= 0) || (a.clock_runs >= 0 && (a.clock_runs != 0) != (b.clock_runs != 0))) return false;
  if (a.weather != b.weather) return false;
  if ((a.wetness >= 0) != (b.wetness >= 0) || (a.wetness >= 0 && !SameNum(a.wetness, b.wetness))) return false;
  if ((a.people >= 0) != (b.people >= 0) || (a.people >= 0 && (a.people != 0) != (b.people != 0))) return false;
  if ((a.parked >= 0) != (b.parked >= 0) || (a.parked >= 0 && (a.parked != 0) != (b.parked != 0))) return false;
  return true;
}

bool SameFilmLook(const FilmLook& a, const FilmLook& b) {
  const bool wa = a.kept || !a.lut.empty(), wb = b.kept || !b.lut.empty();
  if (wa != wb) return false;
  if (!wa) return true;
  if (a.lut != b.lut) return false;
  const bool has_lut = !a.lut.empty();
  auto ia = a.set.begin(), ib = b.set.begin();
  for (;;) {
    if (has_lut && ia != a.set.end() && ia->first == "lut_file") ++ia;
    if (has_lut && ib != b.set.end() && ib->first == "lut_file") ++ib;
    if (ia == a.set.end() && ib == b.set.end()) return true;
    if (ia == a.set.end() || ib == b.set.end()) return false;
    if (ia->first != ib->first || !SameNum(ia->second, ib->second)) return false;
    ++ia;
    ++ib;
  }
}

}  // namespace

void NameTheRun(uint64_t run) { g_run = run; }

std::string FilmToText(const Film& film, const std::string* recovery_file, bool file_newer) {
  const size_t reserve = std::min<size_t>(kMostFilmBytes, std::max<size_t>(2048, FilmBytes(film) * 5 / 2));
  JsonStreamWriter w(reserve);
  w.BeginObject();
  w.KeyString("format", kFormat);
  w.KeyInt("version", kVersion);
  w.KeyInt("features", kFeatures);
  w.KeyString("title", film.title);
  if (recovery_file) w.KeyString("recovery_file", *recovery_file);
  if (recovery_file && file_newer) w.KeyBool("recovery_file_newer", true);
  w.KeyInt("fps", film.fps);
  if (!film.world.empty()) {
    w.Key("world");
    WriteWorld(w, film.world);
  }
  if (film.look.kept || !film.look.lut.empty()) {
    w.Key("look");
    WriteLookPage(w, film.look);
  }
  w.Key("shots");
  w.BeginArray();
  for (const Shot& shot : film.shots) {
    w.NextItem();
    WriteShot(w, shot);
  }
  w.EndArray();
  w.EndObject();
  return w.Finish();
}

bool SameFilm(const Film& a, const Film& b) {
  if (&a == &b) return true;
  if (a.title != b.title || a.fps != b.fps || !SameFilmWorld(a.world, b.world) || !SameFilmLook(a.look, b.look)) return false;
  if (a.shots.size() != b.shots.size()) return false;
  for (size_t i = 0; i < a.shots.size(); ++i) {
    if (!SameShot(a.shots[i], b.shots[i])) return false;
  }
  return true;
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
  result.shots.reserve(shot_values.size());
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
    shot.items.reserve(item_values.size());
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
      JoinSameDress(&item);   // two that a strap alone made two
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
    const std::vector<Value>& blasts_list = ListField(shot_value, "world_blasts");
    shot.blasts.reserve(blasts_list.size());
    for (const Value& entry : blasts_list) {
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
    const std::vector<Value>& effects_list = ListField(shot_value, "world_effects");
    shot.effects.reserve(effects_list.size());
    for (const Value& entry : effects_list) {
      if (!entry.is_object()) continue;
      const std::string preset = TextField(entry, "preset");
      if (preset.empty()) continue;
      double at[3] = {};
      const Value* at_val = entry.Find("at");
      if (!at_val || !NumbersOf(*at_val, 3, at)) continue;
      WorldEffect fx;
      fx.id = std::max(0, IntField(entry, "id", 0));
      fx.frame = std::clamp(IntField(entry, "frame", 0), 0, kMostFilmFrames);
      fx.duration = std::clamp(IntField(entry, "duration", 0), 0, kMaxEffectDurationFrames);
      fx.preset = preset;
      for (int i = 0; i < 3; ++i) fx.at[i] = static_cast<float>(at[i]);
      double rot[3] = {};
      if (const Value* rot_val = entry.Find("rotation"); rot_val && NumbersOf(*rot_val, 3, rot)) {
        for (int i = 0; i < 3; ++i) fx.rotation[i] = static_cast<float>(rot[i]);
      }
      fx.scale = FloatField(entry, "scale", 1.0f);
      fx.tint = BoolField(entry, "tint", false);
      double col[3] = {255.0, 255.0, 255.0};
      if (const Value* col_val = entry.Find("color"); col_val && NumbersOf(*col_val, 3, col)) {
        for (int i = 0; i < 3; ++i) fx.color[i] = static_cast<uint8_t>(std::clamp(std::lround(col[i]), 0l, 255l));
      }
      fx.intensity = FloatField(entry, "intensity", 1.0f);
      fx.attach_item = std::max(0, IntField(entry, "attach_item", 0));
      fx.attach_bone = static_cast<EffectAttachBone>(std::clamp(IntField(entry, "attach_bone", 0), 0, kEffectAttachBoneCount - 1));
      fx.audible = BoolField(entry, "audible", true);
      fx.shake = FloatField(entry, "shake", 0.5f);
      PlaceEffect(&shot.effects, std::move(fx));
    }
    const std::vector<Value>& things_list = ListField(shot_value, "world_things");
    shot.things.reserve(things_list.size());
    for (const Value& entry : things_list) {
      if (WorldThing thing; ReadThing(entry, &thing) && HasThing(shot, thing)) shot.things.push_back(std::move(thing));
    }
    const std::vector<Value>& clock_list = ListField(shot_value, "scene_clock");
    for (size_t i = 0; i + 1 < clock_list.size(); i += 2) {
      const ClockTick tick{clock_list[i].as_number(0), clock_list[i + 1].as_number(0)};
      if (!std::isfinite(tick.is()) || (!shot.scene_clock.empty() && !(tick.stamped > shot.scene_clock.back().stamped && tick.is() > shot.scene_clock.back().is()))) continue;
      shot.scene_clock.push_back(tick);
    }
    const std::vector<Value>& ways_list = ListField(shot_value, "thing_ways");
    shot.thing_ways.reserve(ways_list.size());
    for (const Value& entry : ways_list) {
      if (ThingWay way; ReadThingWay(entry, &way)) shot.thing_ways.push_back(std::move(way));
    }
    const std::vector<Value>& doors_list = ListField(shot_value, "world_doors");
    shot.doors.reserve(doors_list.size());
    for (const Value& entry : doors_list) {
      WorldDoor door;
      double at[3] = {};
      const Value* place = entry.is_object() ? entry.Find("at") : nullptr;
      if (!place || !NumbersOf(*place, 3, at) || !DoorIdOf(TextField(entry, "id"), &door.id)) continue;
      if (!std::all_of(at, at + 3, [](double one) { return std::fabs(one) < 1e6; })) continue;
      for (int i = 0; i < 3; ++i) door.at[i] = static_cast<float>(at[i]);
      door.type = std::clamp(IntField(entry, "type", 0), 0, 255);
      door.stood = BoolField(entry, "stood", false);
      door.broke = BoolField(entry, "broke", false);
      door.by = std::max(0, IntField(entry, "by", 0));
      door.ride = std::max(0, IntField(entry, "ride", 0));   // a film of before does not tell a ride's apart
      const std::vector<Value>& keys = ListField(entry, "keys");
      bool sound = !keys.empty() && keys.size() % 2 == 0;
      if (sound) door.keys.reserve(keys.size() / 2);
      for (size_t i = 0; sound && i < keys.size(); i += 2) {
        const double frame = keys[i].as_number(-1), open = keys[i + 1].as_number(9);
        sound = frame >= 0 && frame <= kMostFilmFrames && frame == std::floor(frame) && open >= -1 && open <= 1 &&
                (door.keys.empty() || frame > door.keys.back().frame);
        if (sound) door.keys.push_back({static_cast<int>(frame), static_cast<float>(open)});
      }
      if (sound && HasDoor(shot, door)) shot.doors.push_back(std::move(door));
    }
    const std::vector<Value>& skies_list = ListField(shot_value, "world_skies");
    shot.skies.reserve(skies_list.size());
    for (const Value& entry : skies_list) {
      WorldSky sky;
      if (!entry.is_object() || !ReadSky(entry, &sky) || !HasSky(shot, sky)) continue;
      sky.by = SkyBy(shot, sky);
      shot.skies.push_back(std::move(sky));
    }
    const std::vector<Value>& winds_list = ListField(shot_value, "world_winds");
    shot.winds.reserve(winds_list.size());
    for (const Value& entry : winds_list) {
      WorldWind wind;
      if (!entry.is_object() || !ReadWind(entry, &wind) || !HasWind(shot, wind)) continue;
      wind.by = WindBy(shot, wind);
      shot.winds.push_back(std::move(wind));
    }
    const std::vector<Value>& veg_list = ListField(shot_value, "world_vegetation");
    shot.vegetation.reserve(veg_list.size());
    for (const Value& entry : veg_list) {
      WorldVegetation veg;
      if (!entry.is_object() || !ReadVegetation(entry, &veg) || !HasVegetation(shot, veg)) continue;
      veg.by = VegetationBy(shot, veg);
      shot.vegetation.push_back(std::move(veg));
    }
    const std::vector<Value>& wfx_list = ListField(shot_value, "world_wheel_fx");
    shot.wheel_fx.reserve(wfx_list.size());
    for (const Value& entry : wfx_list) {
      WorldWheelFx fx;
      if (!entry.is_object() || !ReadWheelFx(entry, &fx) || !HasWheelFx(shot, fx)) continue;
      shot.wheel_fx.push_back(std::move(fx));
    }
    const std::vector<Value>& ps_list = ListField(shot_value, "world_ped_stains");
    shot.ped_stains.reserve(ps_list.size());
    for (const Value& entry : ps_list) {
      WorldPedStains st;
      if (!entry.is_object() || !ReadPedStains(entry, &st) || !HasPedStains(shot, st)) continue;
      shot.ped_stains.push_back(std::move(st));
    }
    const std::vector<Value>& vd_list = ListField(shot_value, "world_vehicle_dirt");
    shot.vehicle_dirt.reserve(vd_list.size());
    for (const Value& entry : vd_list) {
      WorldVehicleDirt vd;
      if (!entry.is_object() || !ReadVehicleDirt(entry, &vd) || !HasVehicleDirt(shot, vd)) continue;
      shot.vehicle_dirt.push_back(std::move(vd));
    }
    const std::vector<Value>& places_list = ListField(shot_value, "world_places");
    shot.places.reserve(places_list.size());
    for (const Value& entry : places_list) {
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
    const std::vector<Value>& speed_list = ListField(shot_value, "speed_keys");
    shot.speed_keys.reserve(speed_list.size());
    for (const Value& entry : speed_list) {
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
    const std::vector<Value>& overlays_list = ListField(shot_value, "overlays");
    shot.overlays.reserve(std::min(overlays_list.size(), kMostOverlays));
    for (const Value& entry : overlays_list) {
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
  for (Shot& shot : result.shots) {
    MendTheScenesClock(&shot, result.fps);
    MendDoubles(&shot, result.fps);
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
// When `stop_at_shots` is true, stop before the top-level "shots" array so header queries never scan shot data.
std::string_view MemberIn(std::string_view text, std::string_view name, bool stop_at_shots = false) {
  const auto after_space = [&](size_t at) { return std::min(text.size(), text.find_first_not_of(" \t\r\n", at)); };
  size_t at = after_space(0);
  if (at >= text.size() || text[at] != '{') return {};
  for (;;) {
    at = after_space(at + 1);   // past the brace, or the comma
    if (at >= text.size() || text[at] != '"') return {};
    const size_t end = PastString(text, at);
    if (end == std::string_view::npos) return {};
    const std::string_view key = text.substr(at + 1, end - at - 2);
    if (stop_at_shots && key == "shots" && name != "shots") return {};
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
  if (StringOf(MemberIn(text, "format", true)) != kFormat) return false;
  *title = StringOf(MemberIn(text, "title", true));
  *lut = StringOf(MemberIn(MemberIn(text, "look", true), "lut_file"));
  return true;
}

std::string ReadRecoveryFile(std::string_view text) { return StringOf(MemberIn(text, "recovery_file", true)); }
bool ReadRecoveryFileNewer(std::string_view text) { return MemberIn(text, "recovery_file_newer", true) == "true"; }

bool WithFilmNames(std::string_view text, const std::string& title, const std::string& lut, std::string* out) {
  const std::string_view all = text;
  if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
  if (StringOf(MemberIn(text, "format", true)) != kFormat) return false;
  std::string_view at[2] = {MemberIn(text, "title", true), MemberIn(MemberIn(text, "look", true), "lut_file")};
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
  if (StringOf(MemberIn(text, "format", true)) != kFormat) return false;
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
