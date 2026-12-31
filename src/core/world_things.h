#pragma once

// Things of the map that move in a film: a chair somebody kicked, a bin or a cone a car hit. The map has a number of its own for each.
// A recording keeps where those around its people and cars went, and how those stood that a lead came near. The film has each where
// it was at that moment, frozen and not solid while it moves by the film, and gives it back as the person's game had it. One that a
// scene hid or took away, as the chairs of the map where it puts its own, is hidden there for as long. Nothing here touches the game.
//
// What the plugin's side does with it, all of it on the game's script thread:
//  - It reads things as WorldThingLook: places by the director's axes, turns by PoseOfAxes. Every look over all there are (the scenery
//    keeper's, four times a second) goes first of all into the one ThingTable the plugin has, and while it records into
//    WorldThingLog::LookOver; that needs the id, the model, the place and the bits of the store alone.
//  - Recording: before the first look HeldWorldThings::Step runs with nothing wanted and `at_once`, and so on until it is idle. In
//    each tick the things of WorldThingLog::ToRead are read in one lock, with all that only a look at one alone tells
//    (WorldThingLook::part and what follows), and go into Look. In the end Kept, its seconds counted as the doors' are, is
//    Recording::things, and LeftOutText a line of the log.
//  - Playing: in each tick, before the keeper, FilmThings::At for the moment the doors go by, with the document's own numbers; an empty
//    list for a film that is closed, or with the camera off. While something is wanted or HeldWorldThings is not idle, when all were just
//    looked over, and when WantsLook says so, which is asked with the camera off too, for one that went as the film held it may come
//    back frozen: a look over all where WantsLook says so, the things of ToRead read in one lock, then Step, whose steps are done one
//    after the other. A tick in which they cannot be read is ThingsTick::unread, or all that are held would count as gone. After a
//    fault, when nothing is read any more, GiveBackUnseen is called in the place of both until it is idle, and its steps go to the
//    references the plugin has.
//  - `may` is asked before the first touch of each and takes the reference: false for our own props and for what a script of the game's
//    has. A step about one without a reference (left by the plugin before, or gone and there again) takes it then. It is let go when
//    the thing is not one of those that Holds names any more.
//  - The keeper is shown the things through ShowAsBefore, and passes over those that are Has. One that broke in the film is not: the
//    keeper makes it whole and puts it where it was, as ever, and then the film takes it again. ThingsTick::home is its FilmTakes,
//    and ThingsTick::had its FilmHad. With that a take that is added, thrown away or undone needs no word about its things: one that
//    only the take kicked away goes back to where it was before the take.
//  - Where the plugin (director.cpp) changes walks, takes and drives by itself, beside what it does for the doors there and in the same
//    step: AddActorTakeLocked, ThingsOfTake of the things counted from the take's first second, and PlaceThings, before PlaceTake;
//    AddWalk and ClearWalks, CarryThings, before the walks are changed; AddDrive and ClearDrives, CarryRideThings, before the drives
//    are, for one that is drawn can push a recorded one along. What the recorder brings, the pages and trim.cpp do it already.
//  - Leaving: Step with nothing wanted and `at_once`, for some ticks until it is idle, for giving back takes two steps; what is left
//    then is Leave for the file (core/left_behind.h), and TakeOver in the next plugin.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/film.h"
#include "core/left_behind.h"
#include "core/walk_plan.h"

namespace gta6d {

struct SceneryThing;   // core/scenery_watch.h

// --- where a thing is ---

ThingPose PoseOfAxes(const float at[3], const float axes[9]);   // its own right, forward and up along the game's axes, of any length
void AxesOfTurn(const float turn[4], float axes[9]);
// Rise, lean and heading (radians) as the game's natives have them, also of a thing that lies flat on its back.
void NativeTurnOf(const float turn[4], float out[3]);
float ThingsApart(const ThingPose& a, const ThingPose& b);      // metres
float ThingsTurned(const ThingPose& a, const ThingPose& b);     // degrees

// One as the game has it at one look.
struct WorldThingLook {
  uint32_t number = 0;       // names it as long as it is there (plugin/pools.h Kept)
  uint64_t id = 0;           // the map's own number for it
  uint64_t model = 0;
  ThingPose pose;
  bool of_the_map = false;
  bool broken = false;       // a part came off it
  bool shown = true;
  bool body = true;          // it is more than seen: things run into it
  bool fixed = false;        // it is held in place: frozen, or made so
  bool solid = true;         // things run into it, once it has a body
  // Known only of one that is looked at alone:
  bool part = false;         // it came off another
  bool fastened = false;     // to somebody or something
  bool jointed = false;      // it hangs in joints: a door, a lamp post
  bool ours = false;         // a prop of the film's or an actor's
  bool somebodys = false;    // a script of the game's has it, which our own reference is not: a recording follows what its scene does
};
// Whether a film touches it as it is now.
bool MayBeLed(const WorldThingLook& thing);

// --- which it is ---

// How a film finds its things again: by the map's number for each, with the model and the place it was at first as a check, or by the
// model and that place alone. This line decides it for all.
enum class ThingsNamedBy { Number, Place };
inline constexpr ThingsNamedBy kThingsNamedBy = ThingsNamedBy::Number;
inline constexpr float kThingAtHome = 0.05f, kThingTurnedHome = 3.0f;   // metres and degrees off its first place

struct ThingName {
  uint64_t id = 0, model = 0;
  ThingPose home;
};

// The things of the map there are, and where each was when it was first seen.
class ThingTable {
 public:
  void Look(double seconds, const std::vector<WorldThingLook>& all);
  double looked() const { return looked_; }   // below 0: never
  uint64_t looks() const { return look_; }
  std::vector<uint64_t> ModelsSince(uint64_t look) const;   // of those that came after that look, in their order
  bool Has(uint32_t number, uint64_t id) const;    // at the last look
  const ThingPose* HomeOf(uint64_t id) const;      // null for one that was never seen
  struct Found {
    uint32_t number = 0;
    uint64_t id = 0;
  };
  // For each name the things it means. By the number all that have it, and none where another of that model has its first place where
  // the film's had it and the one with the number has not: then the numbers are not those of the recording any more. By the place the
  // one that had it there; none where two did.
  std::vector<std::vector<Found>> Find(const std::vector<ThingName>& names, ThingsNamedBy by = kThingsNamedBy) const;

 private:
  static constexpr uint32_t kPlace = (1u << 17) - 1;
  static constexpr size_t kMostHomes = 1u << 17;
  struct Spot {
    uint32_t number = 0;
    uint64_t id = 0, model = 0, look = 0, came = 0;   // the last look that had it, and the one it came with
    ThingPose home;
  };
  std::vector<Spot> spots_;        // by their place in the game's store
  std::vector<uint32_t> there_;    // the places of those of the last look
  std::unordered_map<uint64_t, ThingPose> homes_;
  uint64_t look_ = 0;
  double looked_ = -1;
};

// --- recording ---

inline constexpr float kThingsNearPeople = 5.0f, kThingsNearCars = 12.0f;   // metres
inline constexpr float kThingMoved = 0.03f, kThingTurned = 3.0f;            // metres and degrees off the place it is known at
inline constexpr float kThingRests = 0.005f, kThingRestsTurned = 0.5f;      // it lies still within this ...
inline constexpr double kThingRestsFor = 1.0;                               // ... for so many seconds, and its move is over
inline constexpr float kThingsNearBlasts = 15.0f;    // metres: what an explosion did there counts as what somebody did beside it ...
inline constexpr double kBlastIsNearFor = 5.0;       // ... for so many seconds
inline constexpr double kThingGoneFor = 0.2;         // seconds unseen, in two looks at least, and it is gone

// Somebody of a recording on foot, a vehicle of it, or an explosion of the last seconds.
struct ThingPasser {
  float at[3] = {};
  bool vehicle = false;
  float speed = 0;       // of a vehicle, metres a second: one that stands moves nothing
  bool lead = false;     // the person's character or the other lead, on foot
  bool blast = false;    // nobody: something blew up there (kBlastIsNearFor)
};

// One of a recording, seconds from its start.
struct RecordedThing {
  struct Sample {
    double seconds = 0;
    ThingPose pose;
    bool gone = false;   // as WorldThingKey has it
  };
  uint64_t id = 0, model = 0;
  ThingPose home;
  bool stood = false, ends = false;   // as WorldThing has them
  std::vector<Sample> samples;        // from the last look at which it was still; what lies on the way between two is left out
};

// Leaves out of a movement what lies on the straight way between two others, by half of what a thing lies still within. Where the
// thing goes or is there again both sides of that stay.
class ThingThinner {
 public:
  void Push(const RecordedThing::Sample& sample, std::vector<RecordedThing::Sample>* keys);
  void End(std::vector<RecordedThing::Sample>* keys);

 private:
  RecordedThing::Sample from_, last_;
  bool begun_ = false, open_ = false;
  double low_[7] = {}, high_[7] = {};   // the slopes from `from_` that pass all since near enough
};

// What a recorder sees of them.
class WorldThingLog {
 public:
  static constexpr size_t kMostWatched = 128;      // the nearest first
  static constexpr size_t kMostBlown = 16;         // ... and beside them so many that only an explosion was near, as with those that move
  static constexpr size_t kMostMoving = 200, kMostStanding = 200;   // of a recording, the first ones
  static constexpr size_t kMostKeys = 1200, kMostKeysInAll = 20000;   // of one, and of a recording: from there on they stand
  // Four times a second all there are: what moved where nobody looked closely, and which are to be watched from here on.
  void LookOver(double seconds, const std::vector<WorldThingLook>& all, const std::vector<ThingPasser>& who);
  // The numbers of those to be read in each tick: the watched ones, and every one that moves.
  std::vector<uint32_t> ToRead() const;
  void Look(double seconds, const std::vector<WorldThingLook>& read, const std::vector<ThingPasser>& who);
  // Those that moved, and then those that a lead came near. `table`: where each was before the recording.
  std::vector<RecordedThing> Kept(const ThingTable* table = nullptr) const;
  // What the limits left out: of those near at one time the most that could not be watched, how many that moved or that a lead came
  // near are not among Kept, and of how many the movement ends too soon.
  struct LeftOut {
    size_t watched = 0, moving = 0, standing = 0, keys = 0;
    bool any() const { return watched + moving + standing + keys > 0; }
  };
  LeftOut left_out() const { return left_out_; }
  void Clear() { *this = WorldThingLog{}; }

 private:
  static constexpr uint32_t kPlace = (1u << 17) - 1;
  static constexpr double kUnseenFor = 1.0;     // seconds without a look: it moved at the end of them
  static constexpr double kMovesIn = 0.25;      // ... in so long
  static constexpr double kBreaksWithin = 0.5;  // seconds: what broke it had set it off
  static constexpr size_t kMostUnsure = 120;    // keys of one that rattles and never gets anywhere
  static constexpr float kPlaceReaches = 10.0f;  // metres: of one that is no more among all there are, what else has to be there yet
  struct Track {
    uint64_t id = 0, model = 0;
    uint32_t number = 0;
    ThingPose home, known, rest;   // where it was first, where the film will have it, where it lies
    std::vector<RecordedThing::Sample> keys, part;   // of the moves that count, and of the one under way
    ThingThinner thinner;
    RecordedThing::Sample last, quiet, stand;   // the last look, the one since which it lies still, and how it stood near a lead
    bool under_way = false, counts = false, moved = false, stood = false;
    bool ends = false, over = false;   // over: it is followed no more
    bool gone = false;                 // it is hidden, or not there
  };
  struct Spot {
    uint32_t number = 0;
    uint64_t id = 0, model = 0;
    ThingPose rest;
    double seconds = 0;
    double shown = -1, hidden = -1;   // when it was last seen, and since when it is not; below 0: never, and it is
    int track = -1;
    bool out = false;        // not one that is followed
    bool twin = false;       // another has its id
    bool left_out = false;   // counted among those there was no room for
    bool paused = false;     // fastened to somebody or something: what it does meanwhile is theirs
    bool blown = false;      // only an explosion was near it
  };
  // One that somebody was near and that is not among all there are any more.
  struct Missed {
    uint64_t id = 0, model = 0;
    uint32_t number = 0;
    ThingPose rest;
    double seen = 0;
    bool blown = false;
  };
  Spot* SpotOf(double seconds, const WorldThingLook& look);
  Track* TrackOf(Spot* spot, const WorldThingLook& look);
  Track* NewTrack(uint64_t id, uint64_t model, uint32_t number, const ThingPose& rest);
  void Follow(double seconds, const WorldThingLook& look);
  void Goes(Spot* spot, Track* track, const RecordedThing::Sample& now);
  void Rests(Track* track);
  void Forget(Track* track);
  void Over(double seconds, const WorldThingLook& look);
  void Stands(double seconds, const WorldThingLook& look, const std::vector<ThingPasser>& who);
  void Pauses(double seconds, const WorldThingLook& look);
  bool Shown(double seconds, const WorldThingLook& look);
  void Hides(double seconds, const WorldThingLook& look, const std::vector<ThingPasser>& who);
  std::vector<Missed> Watched() const;
  void Misses(const std::vector<Missed>& had, const std::vector<WorldThingLook>& all, const std::vector<ThingPasser>& who);
  void Vanishes(Track* track, double seen, double seconds, bool blown);
  void Returns(Track* track, double seconds, const ThingPose& pose);

  std::vector<Spot> spots_;    // by their place in the game's store
  std::vector<Track> tracks_;
  std::unordered_map<uint64_t, int> by_id_;   // of those with a track
  std::vector<uint32_t> watched_;
  std::vector<Missed> missed_;   // at the last look over all
  size_t moving_ = 0, standing_ = 0, keys_ = 0;
  LeftOut left_out_;
};
// A line for the log of what the limits left out; empty when that is nothing.
std::string LeftOutText(const WorldThingLog::LeftOut& out);

// --- in the film ---

// The things of a recording in the film, frame 0 at the recording's start: whole frames, from the last at which it stands as in the
// beginning to the first at which it stands as in the end. One that does not move in them has a single one, and stood.
std::vector<WorldThing> ThingsOfTake(const std::vector<RecordedThing>& things, int fps, int by);
// Those of an actor who has `rides`: what one did in a ride apart from what it did before and after it (WorldThing::ride), each part
// with a key at the seam.
std::vector<WorldThing> ThingsByRide(const std::vector<WorldThing>& things, const std::vector<Ride>& rides);

// Whether the shot has it: what the take of an actor brought goes with that actor, but what was done in a vehicle with that, whoever
// drives it by now. Hidden, they are there yet.
bool HasThing(const Shot& shot, const WorldThing& thing);

struct ThingWanted {
  ThingName name;
  ThingPose pose;
  bool led = false;     // held there; else it stands there by itself, solid and loose
  bool moves = false;   // it is on its way there or came there just now, or it is held for its first move, which is to come
  bool gone = false;    // it was hidden there, or taken away: held, and not shown
};
inline constexpr double kThingHeldBefore = 0.5;   // seconds before its first move it is held
// How the film has its things at a frame, each once. Of several takes with the same thing one in which it moves counts before one in
// which it stood; of those the one that is under way there, else the last before, else the first to come. It is led from half a second
// before the first move of any on, but not where it has broken since.
std::vector<ThingWanted> ThingsWanted(const Shot& shot, double frame, int fps, ThingsNamedBy by = kThingsNamedBy);
// The same from tick to tick: which takes have which thing is looked up once for each state of the film, and one that stands is not
// asked again before that ends. Each thing has the same place in the list for as long as the film is the same.
class FilmThings {
 public:
  struct State {
    uint64_t serial = 0, revision = 0;   // Document's
    int shot = 0;                        // its shot_index
  };
  const std::vector<ThingWanted>& At(const Shot& shot, const State& state, double frame, int fps, ThingsNamedBy by = kThingsNamedBy);

 private:
  struct Thing {
    size_t end = 0;           // one past its last in takes_
    double held_from = 0, moves_from = 0;
    double from = 0, until = 0;   // between these frames it is as it is in wanted_
  };
  void Find(const Shot& shot, double frame, size_t first, Thing* thing, ThingWanted* wanted) const;

  State state_;
  int fps_ = 0;
  ThingsNamedBy by_ = kThingsNamedBy;
  bool begun_ = false;
  double frame_ = 0;
  size_t had_ = 0;                // things of the shot
  std::vector<uint32_t> takes_;   // which of the shot's, those of one thing beside each other
  std::vector<Thing> things_;
  std::vector<ThingWanted> wanted_;
};

// The walks of the actor `by` were `was` and are `now` (core/take_marks.h). What belongs to a ride stays, here and in the two below:
// the vehicle drives on as it did.
void CarryThings(std::vector<WorldThing>* things, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps);
// A take was put on the track of `actor`, which was `before`, by PlaceTake: `taken`, its things, come with it, their frames counted
// from its first.
void PlaceThings(std::vector<WorldThing>* things, const Item& before, const Walk& take, const std::vector<WorldThing>& taken, int fps, const GaitTable& gaits,
                 const WalkRestart* restart = nullptr);
void ShiftThings(std::vector<WorldThing>* things, int by, int frames);
// The drives of `vehicle` were `was` and are `now`: what it hit goes along with its recorded drive, or away with it.
void CarryRideThings(std::vector<WorldThing>* things, int vehicle, const std::vector<Drive>& was, const std::vector<Drive>& now);
// Those as a part of the film's undo step `gesture`, before the walks or the drives are changed; nothing when there is nothing to
// change.
void CarryThings(Document* doc, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, const char* label, const char* gesture);
void ShiftThings(Document* doc, int by, int frames, const char* label, const char* gesture);
void CarryRideThings(Document* doc, int vehicle, const std::vector<Drive>& was, const std::vector<Drive>& now, const char* label, const char* gesture);
// The shot is cut to begin at `first` and to end before `end`: at each frame that is left a thing is as it was.
void TrimThings(Shot* shot, int first, int end);

// --- played, and given back ---

// One call to the game about one thing.
struct ThingStep {
  enum class What {
    NotSolid,   // nothing runs into it any more
    Freeze,
    Put,        // its place, then its turn
    Solid,
    Unfreeze,
    Stop,       // speed and spin 0
    Hide,
    Show,
  };
  What what = What::Put;
  uint32_t number = 0;
  ThingPose pose;   // of Put
};

struct ThingsTick {
  double seconds = 0;       // of a clock that never stands
  double frame = 0;         // of the scene
  bool runs = false;        // the film's frames go on by themselves: it plays, or a video is made of it
  bool world_runs = true;   // the game's world goes on
  bool at_once = false;     // the plugin leaves, or a recording begins: nobody is waited for
  bool unread = false;      // the things could not be read in this tick: nothing is told, and none is gone for that
  float camera[3] = {};
  int references = 0;       // the game has left of them
  // The person's character, or the vehicle they are in: `reach` metres from its middle to its farthest side.
  struct Person {
    float at[3] = {};
    float reach = 0;
  };
  std::vector<Person> people;
  std::function<bool(uint32_t number)> may;   // none: every one may be touched
  // What the keeper of the scenery says at the first touch of one (SceneryKeeper::FilmTakes): where it has it at home, and whether it
  // was to put it back there. None: nobody keeps them.
  std::function<bool(uint32_t number, ThingPose* home, bool* due)> home;
  // What it is told of one that was gone and is there again (SceneryKeeper::FilmHad), or it would keep it where the film had left it.
  std::function<void(uint32_t number, const ThingPose& home)> had;
};

// The things the film has in the game: how each was before its first touch, and what the game is told of it. A film of many takes may
// have thousands: those that move there and those around the camera have their turn in each tick, the others now and then.
class HeldWorldThings {
 public:
  static constexpr int kMostPutInATick = 64;        // of those that are led, the nearest to the camera first
  static constexpr int kMostTouchedInATick = 16;    // for the first time
  static constexpr int kReferencesLeft = 600;       // a thing is touched for the first time only while the game has more of them
  static constexpr int kMostTries = 4;              // so often one is put right while the film stands
  static constexpr int kUnfrozenAgain = 3, kUnfrozenLast = 10;   // ticks after it was let go
  static constexpr double kAsksEvery = 0.2, kAsksFor = 10;       // seconds, while somebody stands where one goes back to
  static constexpr float kInTheWay = 1.0f;          // metres
  static constexpr double kLooksEvery = 0.25;       // seconds, for one that is not there
  static constexpr double kLooksForGone = 2.0;      // ... that the film had, and that nothing wants now
  static constexpr float kClose = 60.0f;            // metres from the camera
  static constexpr size_t kMovingInATick = 128, kCloseInATick = 128, kFarInATick = 32;   // of more than the last two together

  // The numbers of those that have to be read for the Step of this tick, by the table's last look.
  std::vector<uint32_t> ToRead(const std::vector<ThingWanted>& wanted, const ThingTable& table, const float camera[3]);
  // What the game is told in this tick, one after the other. `wanted`: as ToRead was given it. `read`: the things of ToRead as they are
  // now, without those that are gone.
  std::vector<ThingStep> Step(const std::vector<ThingWanted>& wanted, const std::vector<WorldThingLook>& read, const ThingsTick& tick);
  // What it is told when nothing can be read any more: each thing as it was, in both steps, whoever stands there.
  std::vector<ThingStep> GiveBackUnseen(const ThingsTick& tick);
  // Whether all things there are should be looked over now: one that is wanted is not among them, or one the film had is gone.
  bool WantsLook(const ThingTable& table, double seconds) const;
  bool idle() const;   // none is held or still to be given back; one that is gone is not waited for

  // Whether the film has this one, from its first touch until it is given back for good; and whether the scenery keeper leaves it to
  // the film, which it does not with one that broke. And for the keeper all things of a look with those the film has shown where they
  // were before. `to_game` turns a place of the director's axes into the game's.
  bool Holds(uint32_t number) const;
  bool Has(uint32_t number) const;
  void ShowAsBefore(std::vector<SceneryThing>* things, const std::function<void(const float at[3], float game[3])>& to_game) const;

  // Those that are not given back yet, for the next plugin, and among them those that went before they could be; and what one before
  // this left. One that is another by now is passed over.
  std::vector<LeftThing> Leave() const;
  void TakeOver(const std::vector<LeftThing>& left);

  size_t led() const;   // for the log

 private:
  struct One {
    uint64_t id = 0, model = 0;
    WorldThingLook before;       // at its first touch, but where it was when the film first had it there
    bool touched = false;        // it was put or held since
    bool asked = false;          // ... and may be
    bool held = false;           // frozen and not solid, by us
    bool hid = false;            // ... and not shown either
    bool going = false;          // given back, but for the second step
    bool left = false;           // by a plugin before this one
    bool broken = false;         // when it was last read
    bool busy = false;           // among those that are read in every tick
    int slot = -1;               // which of the things wanted it is; below 0: none any more
    int since = -1;              // ticks the world ran since it was let go; below 0: that is done
    bool again = false;          // it was unfrozen the second time
    uint64_t told = 0;           // the tick in which it was last told to be held
    uint64_t run = 0;            // of the film, that these are of:
    ThingPose stands;            // where it is to stand ...
    int tries = 0;               // ... and was put so often since the film last moved
    bool right = false;          // ... and was found or put there in this run
    ThingPose put;               // where the film had it last
    double asks_until = -1, asks_next = 0, refused_until = 0;
  };
  struct Slot {
    ThingName name;
    std::vector<ThingTable::Found> things;
    bool fresh = true;           // never looked for
    bool again = false;          // to be looked for in the next look over all
  };
  struct Work;
  void Arrange(const std::vector<ThingWanted>& wanted);
  void LookUp(const ThingTable& table);
  void Choose(const std::vector<ThingWanted>& wanted, const float camera[3]);
  void Claim(size_t slot);
  void Unclaim(size_t slot, const ThingTable::Found& thing);
  void Busy(uint32_t number, One* one);
  void Keep(int slot, const WorldThingLook& now, const ThingWanted& wanted, Work* work);
  void Lead(uint32_t number, One* one, const WorldThingLook& now, const ThingWanted& wanted, Work* work);
  void Stand(uint32_t number, One* one, const WorldThingLook& now, const ThingPose& pose, Work* work);
  void LetGo(uint32_t number, One* one, const ThingPose* pose, Work* work);
  bool Touch(uint32_t number, One* one, const WorldThingLook& now, Work* work);
  void ComesBack(const WorldThingLook& now, const One& gone, const ThingsTick& tick);
  void GiveBack(uint32_t number, One* one, const WorldThingLook& now, Work* work);
  void Settle(uint32_t number, One* one, const WorldThingLook& now, Work* work);
  void Lost(uint32_t number, const One& one);

  std::unordered_map<uint32_t, One> held_;    // by their number
  std::unordered_map<uint64_t, One> gone_;    // by their id: touched, and not there any more
  std::vector<uint32_t> busy_;                // the numbers of those that are let go or given back
  std::vector<Slot> slots_;                   // one for each that is wanted, in the same order
  std::vector<std::pair<float, uint32_t>> turn_;   // the slots that have their turn in this tick, with how far from the camera they are
  std::vector<float> away_;                   // for Choose
  uint32_t close_next_ = 0, far_next_ = 0;    // the slots whose turn is next
  std::vector<ThingTable::Found> back_;       // of those that are gone the ones that are there again and that nothing wants
  uint64_t looks_ = 0;                        // the table's, when the slots were last looked up
  bool fresh_ = false, missing_ = false, began_ = false;
  uint64_t tick_ = 0, run_ = 0;               // it grows with every tick, and as the film is put to another frame
  double frame_ = 0;                          // of the last tick
};

}  // namespace gta6d
