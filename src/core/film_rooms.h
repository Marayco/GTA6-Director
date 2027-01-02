#pragma once

// The lamps and the furniture of the insides a film is in, as they stood while it was recorded (core/place_state.h). A script, or a
// piece of the game's own data, puts the lamps of a building out and has another set of furniture stand in it: a bank after a robbery
// lies dark, and with its lamps go its monitors, for one number says how bright they all shine. That holds for the rest of the
// session, so the scene before the robbery is dark in the film as well. Here it is worked out what the game is to be told so that
// both are as recorded at each moment of the film, and as they were before once the film is gone. Only what is in a recording is ever
// told. Nothing here touches the game (plugin/film_rooms.h does).
//
// The game's tables, of Xbox Series 1.0.2.1, beside what core/lamp_state.h has of them. A place with lamps: +0x00 the number of the
// one it is in, all bits set for none. A lamp: +0x00 the number of its kind. A kind, 0x20 bytes: +0x10 its name's hash. Told that a
// kind of lamps in a place is on or off, the game does so in every place inside that one too.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "core/body_channels.h"
#include "core/film.h"
#include "core/place_state.h"

namespace gta6d {

// Off until it was seen in the game: then the log says what would be told, and nothing is. `insides as-recorded on` puts it on for a
// trial, which is to show a recorded bank lit with its lamps put out by hand, and dark again to the last lamp when the film is closed.
inline constexpr bool kRoomsAsRecorded = true;
inline constexpr bool kMapGroupsAsRecorded = true;
inline constexpr size_t kMostGroupsSwitched = 256;

inline constexpr size_t kLampKindBytes = 0x20;
inline constexpr uint32_t kMostLampKinds = 10000;

struct LampsTold {
  uint32_t place = 0, kind = 0;   // the hashes of their names
  bool on = true;
};

// Those of the game's lamps the recordings speak of, and those that go along when one of them is told.
class LampTree {
 public:
  // The next places, all of the kinds, then what is wanted, and then the next lamps, as the game has them. False for some that cannot be.
  bool Places(const uint8_t* bytes, size_t count);
  bool Kinds(const uint8_t* bytes, size_t count);
  void Want(const std::vector<uint64_t>& keys);   // LampKey
  bool Lamps(const uint8_t* bytes, size_t count);

  // Whether they are on; none for lamps the game has not, or of which some are on and some are off.
  std::optional<bool> On(uint64_t key) const;
  // What to tell the game, in this order, so that these are as they are to be and all others as they are. Taken for told.
  std::vector<LampsTold> To(const std::map<uint64_t, bool>& to);
  // How they are now, by one lamp of each: `read` gives a lamp's marks. True when some are another than they were taken for.
  using Read = std::function<std::optional<uint8_t>(uint32_t lamp)>;
  bool See(const Read& read);
  bool SeeNext(const Read& read);   // one of them, the next each time
  // Whether some were switched while they were gone through: what is taken for some on and some off may be none then.
  bool SwitchedMeanwhile(const Read& read) const;
  bool some_on_some_off() const;
  size_t size() const { return nodes_.size(); }

 private:
  struct Place {
    uint32_t name, in;
  };
  struct Node {
    uint32_t place, kind;   // their numbers
    uint32_t lamp;          // one of them
    size_t depth;
    bool on, mixed;
  };
  static constexpr size_t kDeepest = 32;
  size_t DepthOf(uint32_t place) const;
  bool Inside(uint32_t place, uint32_t in) const;
  uint64_t KeyOf(const Node& node) const { return LampKey(places_[node.place].name, kinds_[node.kind]); }
  bool SeeOne(Node* node, const Read& read);

  std::vector<Place> places_;
  std::vector<uint32_t> kinds_;                             // the hashes
  std::vector<std::vector<uint32_t>> wanted_;               // of each place: the numbers of the kinds that count
  std::vector<Node> nodes_;
  std::map<std::pair<uint32_t, uint32_t>, size_t> at_;      // by place and kind
  uint32_t lamps_ = 0;                                      // how many were gone through
  size_t next_ = 0;
};

// The lamps the film has switched, and how they were before that.
class FilmLamps {
 public:
  struct Held {
    bool was = true, told = true;
  };
  // At a moment of the film: what its recordings had, what they do not have any more goes back. One the game itself switched since it
  // was told goes back to that. One of which some are on and some off by now is not told and stays held. What to tell the game.
  std::vector<LampsTold> Film(const std::map<uint64_t, bool>& wanted, LampTree* tree);
  std::vector<LampsTold> Back(LampTree* tree) { return Film({}, tree); }
  // From the plugin before this one.
  void Left(uint64_t key, const Held& held) { held_.emplace(key, held); }
  const std::map<uint64_t, Held>& held() const { return held_; }
  // The game has made its lamps anew.
  void Forget() { held_.clear(); }

 private:
  std::map<uint64_t, Held> held_;
};

// A set of furniture that is on in an inside, and one the game is to be told of.
struct FurnitureOn {
  uint32_t set = 0;
  uint8_t how = 0;     // as whoever put it on told the game
  bool plain = true;   // it can be put on again as it is
};
struct FurnitureTold {
  int inside = 0;      // the game's number of it
  uint32_t set = 0;
  bool on = true;
  uint8_t how = 0;
};

// The furniture the film has switched. An inside that goes takes what was told of it along: it comes back with another number.
class FilmFurniture {
 public:
  static constexpr int kTries = 3;   // the game refuses some
  struct Held {
    bool was = false;
    uint8_t how = 0;     // of one that was on
    bool told = true;
    int tries = 0;
    bool goes = false;   // it is to be as it was
  };
  // An inside with its sets as they are now, and those that were on in it as recorded. What to tell the game. Until the game has
  // built an inside, its own sets are not among them: nothing is told of it then.
  std::vector<FurnitureTold> Film(int inside, bool built, const std::vector<FurnitureOn>& now, const std::vector<uint32_t>& recorded);
  // What is as it was before the film is not held any more, the rest is to be told, and asked for again: the game may keep one.
  std::vector<FurnitureTold> Back(int inside, const std::vector<FurnitureOn>& now);
  void Gone(int inside);
  void Left(int inside, uint32_t set, bool was, uint8_t how) { held_.emplace(std::make_pair(inside, set), Held{was, how, !was, 0, true}); }
  std::vector<int> insides(bool going = false) const;   // all, or those with one that is to be as it was
  const std::map<std::pair<int, uint32_t>, Held>& held() const { return held_; }

 private:
  std::map<std::pair<int, uint32_t>, Held> held_;   // by inside and set
};

// A map group (IPL) the film is to switch on or off.
struct MapGroupTold {
  uint64_t key = 0;
  bool on = false;
};

// The map groups the film has switched, and how they stood before that.
class FilmMapGroups {
 public:
  static constexpr int kTries = 3;
  struct Held {
    bool was = false;
    bool told = false;
    int tries = 0;
  };
  // At a moment of the film: `wanted_on` are the sorted keys ON as recorded, `now` is the game's table.
  // When `has_recording` is false, restores everything held back to `was`.
  std::vector<MapGroupTold> Film(bool has_recording, const std::vector<uint64_t>& wanted_on, const std::vector<MapGroup>& now);
  std::vector<MapGroupTold> Back(const std::vector<MapGroup>& now);
  void Left(uint64_t key, bool was, bool told) { held_.emplace(key, Held{was, told, 0}); }
  const std::map<uint64_t, Held>& held() const { return held_; }
  void Forget() { held_.clear(); }

 private:
  std::map<uint64_t, Held> held_;
};

// A timecycle modifier command the film is to tell the game.
struct TimecycleTold {
  enum class Action { None, Set, Clear };
  Action action = Action::None;
  uint32_t hash = 0;
  float strength = 1.0f;
};

// The primary script timecycle modifier the film has switched, and how it stood before that.
class FilmTimecycle {
 public:
  static constexpr int kTries = 3;
  // At a moment of the film: wanted state (`wanted_hash == 0` means cleared) against the game's current state.
  // When `has_recording` is false, restores pre-film state if held.
  TimecycleTold Film(bool has_recording, uint32_t wanted_hash, float wanted_strength, uint32_t now_hash, float now_strength);
  TimecycleTold Back(uint32_t now_hash, float now_strength);
  void Left(uint32_t was_hash, float was_strength, uint32_t told_hash, float told_strength);
  bool held() const { return held_; }
  uint32_t was_hash() const { return was_hash_; }
  float was_strength() const { return was_strength_; }
  uint32_t told_hash() const { return told_hash_; }
  float told_strength() const { return told_strength_; }
  void Forget() { *this = FilmTimecycle(); }

 private:
  bool held_ = false;
  uint32_t was_hash_ = 0;
  float was_strength_ = 1.0f;
  uint32_t told_hash_ = 0;
  float told_strength_ = 1.0f;
  int tries_ = 0;
};

// A lamp preset command the film is to tell the game.
struct LampPresetTold {
  uint32_t target = 0;
  uint32_t preset = 0;
  bool clear = false;
};

// The lamp presets the film has switched, and how each target stood before that (`was == 0` = TOD/none).
class FilmLampPresets {
 public:
  static constexpr int kTries = 3;
  struct Held {
    uint32_t was = 0;
    uint32_t told = 0;
    int tries = 0;
  };
  std::vector<LampPresetTold> Film(const std::map<uint32_t, uint32_t>& wanted, const std::map<uint32_t, uint32_t>& now);
  std::vector<LampPresetTold> Back(const std::map<uint32_t, uint32_t>& now) { return Film({}, now); }
  void Left(uint32_t target, uint32_t was, uint32_t told) { held_.emplace(target, Held{was, told, 0}); }
  const std::map<uint32_t, Held>& held() const { return held_; }
  void Forget() { held_.clear(); }

 private:
  std::map<uint32_t, Held> held_;
};

// How the recordings have it at a frame of the scene, and from which frame on and before which one that holds. The recording that was
// made there counts, the one begun last of several; between two the one before.
struct RoomsWanted {
  std::map<uint64_t, bool> lamps;     // LampKey, on
  std::vector<InsideSeen> insides;    // each once, those whose furniture was read
  bool has_map_groups = false;
  std::vector<uint64_t> map_groups_on;        // sorted keys ON at this frame
  std::vector<uint64_t> map_groups_changed;   // sorted keys the recording saw switched at any time: the mission's own, told first
  std::vector<uint64_t> map_groups_preload;   // sorted keys hidden (state=2) now or about to switch ON within kMapGroupPreloadAhead
  bool has_timecycle = false;
  uint32_t timecycle_hash = 0;           // 0 = none/cleared
  float timecycle_strength = 1.0f;
  std::map<uint32_t, uint32_t> lamp_presets;   // target hash -> preset hash (0 = TOD/clear)
  int from = 0, until = 0;
  bool Holds(int frame) const { return frame >= from && frame < until; }
};
RoomsWanted RoomsAt(const std::vector<WorldPlace>& places, int frame, int fps);
// Of what the game is to be told, first what is to go (it stands in the way of a scene), then what is to come, and of each first what
// the recording itself saw switched. Few are told at once.
void TellFirst(std::vector<MapGroupTold>* calls, const std::vector<uint64_t>& changed);
// `wanted_on` for the scene alone: a group that `now` has otherwise and that is not the scene's (`of_scene`) stays as the game has it.
// A story further on or back differs by a hundred of them all over the state, each a street that would have to be loaded.
std::vector<uint64_t> OfTheScene(const std::vector<uint64_t>& wanted_on, const std::vector<MapGroup>& now, const std::function<bool(uint64_t)>& of_scene);
// The box of a piece of the map: its middle and half its size, by the game's axes.
struct PieceBox {
  float middle[3] = {}, half[3] = {};
};
inline constexpr double kMapGroupPreloadAhead = 15.0;   // seconds before a recorded swap to preload the incoming group hidden

// Whether one of them comes within so many metres of the place.
bool AnyWithin(const std::vector<PieceBox>& boxes, const float place[3], float metres);
// Whether one comes within `metres`, or is a tall skyline landmark (vertical half-extent >= `tall_half_z`) within `tall_metres`.
bool AnyWithinHorizon(const std::vector<PieceBox>& boxes, const float place[3], float metres, float tall_half_z, float tall_metres);

// A transient destruction map-group swap (e.g. intact -> animated destruction group in state 1 for 0.5..10 s -> rubble in state 0).
struct DestructionSwap {
  uint64_t group = 0;      // the transient destruction map-group key
  int start_frame = 0;     // scene frame when `group` turns ON (state 1)
  int end_frame = 0;       // scene frame when `group` turns OFF (state 3) as rubble turns ON
  double duration = 0.0;   // seconds from start_frame to end_frame
};
std::vector<DestructionSwap> DestructionSwapsIn(const std::vector<WorldPlace>& places, int fps);

// Deterministic, scrub-safe collapse pose for a multi-bone fracture CObject skeleton (star hierarchy rooted at bone 0)
// at normalized progress `u` in [0, 1] across a DestructionSwap.
void CollapseFracturePose(const RestBone* rest, const int16_t* parents, size_t count, float u, uint64_t seed, float box_height,
                          std::vector<BodyBone>* out);

// All lamps the recordings speak of, in order, each once.
std::vector<uint64_t> LampsIn(const std::vector<WorldPlace>& places);

}  // namespace gta6d
