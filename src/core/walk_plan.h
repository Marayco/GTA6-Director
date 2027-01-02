#pragma once
#include "core/wheel_sample.h"

// How an actor's walks (core/walk.h) go: how long each lasts, where he is along it at any moment,
// and what to ask of the game while the film plays. Nothing here knows the game.
//
// The game walks him itself while the film plays (plugin/walker.h: its go-to task on foot, sent from
// point to point of the path, with its own walk and run, starts, turns and stops). A walk's length on the
// timeline is planned from the path and the gait as the game's walk was measured to go (GaitTable),
// and while the film's time stands (stopped, scrubbed, a frozen world, a pace the game's walk does
// not keep) he stands where that plan has him (StandAt): the timeline shows a walk where it is.
// While he is glided so, his legs take a cycle of the game's for the gait (WithStrides): posed at the
// playhead, played while the film plays.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/film.h"
#include "core/walk.h"

namespace gta6d {

// The game's path follower takes the gait as its DesiredMoveSpeed (3 Walk, 4 Run).
int GaitMoveSpeed(Gait gait);

// How a gait goes on the ground: he stands `delay` seconds after being sent off, gathers speed
// evenly over `speed_up` seconds, goes on at `speed` metres a second, and comes to a stand evenly
// over `slow_down` seconds.
struct GaitTiming {
  float speed = 1.5f;
  float delay = 0;
  float speed_up = 0;
  float slow_down = 0;
};
struct GaitTable {
  GaitTiming walk;
  GaitTiming run;
  GaitTiming crouch;
  const GaitTiming& operator[](Gait gait) const { return gait == Gait::Run ? run : gait == Gait::Crouch ? crouch : walk; }
};
// The game's own, as measured on the director's peds.
GaitTable MeasuredGaits();

// A walk's pace (core/walk.h Walk::pace) is a share of the gait's own speed, from a slow walk to
// the gait as the game goes it. The game is asked for that speed as a move ratio (core/game_walk.h).
// Half the walk's own speed is the slowest the game walks a ped (0.81 m/s at the lowest move ratio that
// sets it off; core/game_walk.h).
inline constexpr float kSlowestPace = 0.5f;
inline constexpr float kFastestPace = 1.0f;
float ClampedPace(float pace);
// The gait's timing at a pace: its speed scaled; he still sets off, gathers and loses speed in the
// same time.
GaitTiming PacedTiming(const GaitTiming& timing, float pace);

// The path he walks for a walk's points from `from`, each corner (every point but the last) rounded by
// `curve` (0 to 1, Walk::curve): the corner is cut that share of the way along the shorter of its two
// legs' halves and the cut is filled with a curve through it in short pieces, none turning more than a
// few tens of degrees. 0 (or a path of one leg) gives the points as they are. It ends on the last point.
std::vector<WalkPoint> RoundedPath(const WalkPoint& from, const std::vector<WalkPoint>& points, float curve);
// Full 3D path rounding for aircraft flights: rounds horizontal turns, vertical climb/dive bends,
// and 3D helical arcs using 3D leg lengths and 3D corner deflection angles.
std::vector<WalkPoint> RoundedFlightPath(const WalkPoint& from, const std::vector<WalkPoint>& points, float curve);

// Metres along the ground (heights left out: the speeds are measured so) from `from` through the
// points.
double PathLength(const WalkPoint& from, const std::vector<WalkPoint>& points);
// The seconds a walk of `metres` takes: delay + speed_up / 2 + metres / speed + slow_down / 2 for
// one long enough to reach full speed (the plan T(L) = a + L / v + c); a shorter one never does,
// and takes delay + the time to gather and lose the speed it reaches. 0 for no length.
double WalkSeconds(double metres, const GaitTiming& timing);
// How far he has gone `seconds` after being sent off on a walk of `metres`: never back, all of it
// at WalkSeconds and after.
double DistanceAt(double seconds, double metres, const GaitTiming& timing);

// The gait he goes in `seconds` into a walk (Walk::gait_keys: the last key at or before it, else the
// walk's own).
Gait GaitAtSeconds(const Walk& walk, double seconds, int fps);
// Puts a walk's gait keys right: in the order of their frames, none before the first frame after its start,
// one to a frame (the later of two says it).
void SettleGaitKeys(std::vector<GaitKey>* keys);
// WalkSeconds and DistanceAt of a walk with its keys. Without any, they are those of its gait and pace as
// they were; with them, he goes at each gait's speed from its key on, gathering speed over that gait's
// speed_up and losing it over its slow_down (a faster gait is gathered, a slower one lost), and stops
// at the path's end over the last gait's slow_down. Pure: the same walk gives the same answer.
double WalkSecondsOf(const Walk& walk, double metres, const GaitTable& gaits, int fps);
double DistanceAtOf(const Walk& walk, double seconds, double metres, const GaitTable& gaits, int fps);

// A place `metres` along the path and the way he faces there: along the path (a soldier at heading
// h looks along (-sin h, 0, -cos h), core/cast.h), turning round each corner over kCornerTurn
// metres rather than on it. The height follows the points. Before the start, the start; past the
// end, the end, facing the last way. A path of no points: `from`, heading 0.
struct OnPath {
  WalkPoint position{};
  float heading = 0;
};
inline constexpr double kCornerTurn = 0.8;
OnPath AlongPath(const WalkPoint& from, const std::vector<WalkPoint>& points, double metres);
// The points not yet reached `metres` along the path (a point less than a centimetre ahead counts
// as reached): what is sent to the game to go on from there.
std::vector<WalkPoint> PointsAhead(const WalkPoint& from, const std::vector<WalkPoint>& points, double metres);

// A walk as the timeline shows it: from its start for `frames` (at least one), `metres` long.
struct WalkBlock {
  int start = 0;
  int frames = 1;
  double metres = 0;
  double seconds = 0;
  WalkPoint from{};        // where he sets off
  float from_heading = 0;  // and the way he faces then
  WalkPoint to{};          // where he ends (when has_end)
  float to_heading = 0;
  bool has_end = false;
  std::shared_ptr<const std::vector<double>> prefix_metres;   // cumulative ground metres at each take key
};
// An actor out of a vehicle again (core/ride.h: Item::rides_until) goes on from where he got out, not
// from where the walks before the ride left him: from `frame` on (-1: never), the first walk that starts
// there or later sets off from the door, `place` facing `heading` (radians) when `placed` (the host knows
// where the vehicle is then: core/ride.h RideRestart), else from its own first point; a take from its own
// first key (it was recorded where he got out: plays where it was). Until that walk, from `frame` on, he
// stands where it sets off; with none, at `place`. Out again after a later ride (Item::later_rides): the
// same from each frame in `later`, in their order. A performance that left the actor somewhere
// (core/performance_carry.h) is one more of them: they stand there until the next walk begins, and that one,
// a take too, sets off from there (`stays`).
struct WalkExit {
  int frame = -1;
  bool placed = false;
  bool stays = false;
  WalkPoint place{};
  float heading = 0;
};
struct WalkRestart : WalkExit {
  std::vector<WalkExit> later;
};
// The restart an actor's own rides give, without the places (those need the vehicles' tracks).
WalkRestart RestartOf(const Item& item);

// Makes `walk`, a take, one that begins at `place` facing `facing` (Walk::apart), for an actor on `mark` with `heading`
// (radians); and where such a one begins with the actor there.
void SetApart(Walk* walk, const WalkPoint& mark, float heading, const WalkPoint& place, float facing);
void ApartFrom(const Walk& walk, const WalkPoint& mark, float heading, WalkPoint* place, float* facing);

// Each of an actor's walks (in the order of their starts), each setting off where the one before
// left him; the first from his mark, `heading` the way he faces there (radians). A take that is Walk::apart sets off from its
// own place, and after a ride, as every take there, from where it was recorded.
std::vector<WalkBlock> WalkBlocks(const std::vector<Walk>& walks, const WalkPoint& mark, float heading, int fps,
                                  const GaitTable& gaits, const WalkRestart* restart = nullptr);
// When each of the walks begins and how long it lasts, as WalkBlocks has it. Of these blocks only start, frames and
// seconds are to be read: where every walk is a take, neither its way nor its places are worked out.
std::vector<WalkBlock> WalkTimes(const std::vector<Walk>& walks, const WalkPoint& mark, float heading, int fps,
                                 const GaitTable& gaits, const WalkRestart* restart = nullptr);
// Whether the actor goes on with the take `next` right after the take `block`. One who was put elsewhere while they were
// recorded, as at a cutscene's cut, has a take up to there and another from there on, with a hole of the recorder's one tick
// between them, and of the frame each is rounded to: they are there all along. Up to so many frames, or seconds when that is
// longer.
inline constexpr double kHoleFrames = 3.0;
inline constexpr double kHoleSeconds = 0.1;
bool GoesRightOn(const WalkBlock& block, const WalkBlock& next, int fps);
// The walk the time (frames) is in, from its start up to, not including, its end; -1 when none.
int WalkAt(const std::vector<WalkBlock>& blocks, double time);

// Where an actor stands at the film's `time` (frames): on his mark until his first walk, along it
// while it lasts, at its last point facing the way he went until the next, and so on.
struct Stand {
  WalkPoint position{};
  float heading = 0;
  int walk = -1;        // the walk he is on, -1 for none
  double seconds = 0;   // seconds into it
  double metres = 0;    // along it
};
Stand StandAt(const std::vector<Walk>& walks, const WalkPoint& mark, float heading, double time, int fps,
              const GaitTable& gaits, const WalkRestart* restart = nullptr);
// The same with the walks' blocks (WalkBlocks of the same walks, mark, heading and restart) already worked out.
Stand StandAmong(const std::vector<WalkBlock>& blocks, const std::vector<Walk>& walks, const WalkPoint& mark, float heading,
                 double time, int fps, const GaitTable& gaits, const WalkRestart* restart = nullptr);

// --- takes (core/walk.h Walk::take) ---

// What a take is recorded from: where the person's soldier was and the way he faced, at a moment on any
// clock that goes forward.
struct BodySample {
  double seconds = 0;
  WalkPoint place{};
  float heading = 0;
  float pitch = 0;   // a vehicle's, or of a person on a parachute (BodyKey::pitch, roll)
  float roll = 0;
  bool jumping = false;   // a person's: in a jump at that moment (the game's IS_PED_JUMPING)
  bool burnout = false;
  WheelSample wheels{};   // vehicle state sampled before pose compression
  float rotor = -1;       // a helicopter's rotors, 0 to 1 (core/rotor_track.h); -1 for none
  bool climbing = false;  // a person's: climbing or vaulting at that moment (IS_PED_CLIMBING or IS_PED_VAULTING)
  bool engine = true;     // a vehicle's: its engine ran
  bool siren = false;     // a vehicle's: its siren was on (IS_VEHICLE_SIREN_ON)
  bool radio = false;     // a vehicle's: its radio was on
  bool horn = false;      // a vehicle's: its horn sounded
  ChuteState chute = ChuteState::None;   // a person's parachute at that moment (core/chute.h)
};
// A take keeps the keys a straight line between them (the heading turning the short way) would miss by
// more than these, and one at least every kTakeMostSeconds.
inline constexpr float kTakeMetres = 0.01f;
inline constexpr float kTakeRadians = 0.0087f;   // half a degree
inline constexpr float kTakeMostSeconds = 0.5f;
// The keys of a recording, their seconds from its first sample. A sample that does not come after the
// one before is left out; fewer than two samples are no take (empty).
std::vector<BodyKey> KeysOfBody(const std::vector<BodySample>& samples);
// When the person jumped in those samples (Walk::jumps): the seconds, from the same first sample as KeysOfBody's
// keys, of each sample where a jump began. A jump already under way at the first sample is none; nothing when
// they are no take.
std::vector<float> JumpsOfBody(const std::vector<BodySample>& samples);
// The film playing through a take from `before` to `now` (seconds into it): how many of its jumps (Walk::jumps)
// it passed, each to be jumped now. None when it went back, or on by more than kJumpPlayedWithin (the playhead
// was put there, which plays nothing through), or when `before` is below 0 (nothing of it played yet).
inline constexpr double kJumpPlayedWithin = 0.5;
int JumpsPlayed(const std::vector<float>& jumps, double before, double now);
// An actor's take is played by the person from his body (plugin/director.cpp StepIntoTheActor): the
// samples from the first within `reach` of `at` (where his body stood), those before being the person
// on the way there. None that near: all of them.
inline constexpr float kArrivedWithin = 0.5f;
std::vector<BodySample> FromArrival(const std::vector<BodySample>& samples, const WalkPoint& at, float reach);
// Whether a walk is a take.
bool IsTake(const Walk& walk);
// How long a take (its keys, core/walk.h Walk::take; a vehicle's drive keeps one the same way) lasts: its
// last key's seconds.
double TakeSeconds(const std::vector<BodyKey>& take);
// Metres along the ground it has gone `seconds` into the take.
double TakeMetres(const std::vector<BodyKey>& take, double seconds);
// How fast it goes `seconds` into the take, metres a second: its way over the half second around that
// moment (a take's keys are uneven, and a single pair of them says little). 0 outside the take.
double TakeSpeed(const std::vector<BodyKey>& take, double seconds);
// Where a take next stands at or after `seconds` into it, in metres along its way: the person stood (went
// slower than kTakeStands, for kTakeStandSeconds or longer) there, or is standing there at that moment.
// The take's whole length when it only ends; below 0 for no take.
inline constexpr double kTakeStands = 0.4;         // metres a second: a ped's slowest walk is 0.8
inline constexpr double kTakeStandSeconds = 0.4;
double TakeStandAhead(const std::vector<BodyKey>& take, double seconds);
// How much of the way from a take's key `a` to its next one `b` is behind it when `f` of the time between them is: as much.
// What was put elsewhere from the one to the other (WalkedOver) is at the one until the moment of the other, as the recorded
// camera is (core/view_cuts.h), and faces and leans as there.
double ShareOfWay(const BodyKey& a, const BodyKey& b, double f);
// Where it is and the way it faces `seconds` into the take, played from `from` facing `facing` (radians):
// its places moved so that its first is `from` and turned about it by the turn from its first heading to
// `facing`.
OnPath TakeAt(const std::vector<BodyKey>& take, const WalkPoint& from, float facing, double seconds);
// How a vehicle's nose rises and how it leans `seconds` into its take (BodyKey::pitch, roll), between its
// keys the short way.
void TakeTilt(const std::vector<BodyKey>& take, double seconds, float* pitch, float* roll, float* heading = nullptr);
// The places a walk takes him through after where it sets off (`block`, WalkBlocks): a walk's rounded
// points; a take's places, moved and turned as he plays it (from where he stands when it begins, turned
// as he faces then).
std::vector<WalkPoint> PathOfWalk(const Walk& walk, const WalkBlock& block);

// Keeps an actor's walks in the order of their starts and apart: one that would set off before the
// one before it has ended sets off where that ends. A walk that grows pushes those after it along;
// one that shrinks leaves them where they are.
void SettleWalks(std::vector<Walk>* walks, const WalkPoint& mark, float heading, int fps, const GaitTable& gaits,
                 const WalkRestart* restart = nullptr);
// Puts a walk among them by its start, settled. Returns its index afterwards, -1 for no list.
int PlaceWalk(std::vector<Walk>* walks, Walk walk, const WalkPoint& mark, float heading, int fps, const GaitTable& gaits,
              const WalkRestart* restart = nullptr);

// An actor's (core/film.h Item) mark and facing, where his first walk sets off: his position, and
// his heading in radians (the film keeps degrees).
WalkPoint MarkOf(const Item& item);
float MarkHeading(const Item& item);
// Puts the mark at `place`, `degrees` its heading, and leaves the takes that are Walk::apart where they are.
void MoveMarkAlone(Item* item, const WalkPoint& place, float degrees);
// WalkBlocks, WalkTimes and StandAt of an actor's own walks, from his mark, going on after a ride as `restart` has it
// (null: RestartOf the item, no place).
std::vector<WalkBlock> WalkBlocksOf(const Item& item, int fps, const GaitTable& gaits, const WalkRestart* restart = nullptr);
std::vector<WalkBlock> WalkTimesOf(const Item& item, int fps, const GaitTable& gaits, const WalkRestart* restart = nullptr);
Stand StandOf(const Item& item, double time, int fps, const GaitTable& gaits, const WalkRestart* restart = nullptr);
// The frame after the last walk ends (the shot must be at least that long); 0 for none.
int WalksEnd(const std::vector<WalkBlock>& blocks);

// The point of the walks nearest (u, v) in the picture seen through `view` (core/cast.h PictureOf),
// within `reach` of the picture's height; -1 and -1 for none.
struct WalkPick {
  int walk = -1;
  int point = -1;
};
WalkPick WalkPointAt(const std::vector<Walk>& walks, const CameraView& view, float aspect, float u, float v, float reach);

// --- his legs along a walk he is glided along ---

// The cycles of the game's (clip paths, core/anim_names ClipLoops: a C_ clip starts over) his legs
// take along a walk the game does not walk him on: scrubbed, through a frozen or slowed world, or off
// the navmesh. Empty: that gait has none.
struct StanceTransition {
  std::string path;
  bool lowers = true;
};
struct Strides {
  std::string walk;
  std::string run;
  std::string crouch;
  // Each cycle's own length in 60ths, 0 when not known: a gait key carries his step from one cycle into the
  // next by it (WithStrides).
  int walk_length = 0;
  int run_length = 0;
  int crouch_length = 0;
  StanceTransition stance;
  int stance_length = 0;
  std::string fast_walk;
  int fast_walk_length = 0;
  const std::string& operator[](Gait gait) const { return gait == Gait::Run ? run : gait == Gait::Crouch ? crouch : walk; }
  int LengthOf(Gait gait) const { return gait == Gait::Run ? run_length : gait == Gait::Crouch ? crouch_length : walk_length; }
};
// The game's cycles a gait may take, best first: the rifle's, which every kind of the director's
// carries, then the sniper's and the unarmed body's, forward, then a little aside. Which are in memory
// changes as the game streams (2026-12-08, one level: the rifle's run there in one reading, gone in the
// next, the sniper's in both).
struct StrideCycles {
  std::vector<std::string> walk;
  std::vector<std::string> run;
  std::vector<std::string> crouch;   // the crouched sneak (C_3P_<body>_Crouch_Sneak_...)
  std::vector<StanceTransition> stance;
  std::vector<std::string> fast_walk;
};
StrideCycles GameStrideCycles();
// For each gait the first of its cycles `loaded` says can be played; empty where none can. The one
// chosen `before` is kept while it can still be played, though one ahead of it in the list comes in
// later (2026-12-08: the game streams them, and a new cycle mid-walk was a blend mid-step).
Strides ChooseStrides(const StrideCycles& cycles, const std::function<bool(const std::string& path)>& loaded,
                      const Strides& before = Strides());
// Whether an actor's (item) walk (its index) is glided rather than walked by the game.
using GlidedWalk = std::function<bool(int item, int walk)>;
// The shot as the clip follower (core/performance.h) is to see it at the film's `time` (frames): each
// actor's walk that `glided` names gets a clip of its gait's cycle, from the walk's start for its
// length on the timeline, after his own clips, so that one of his own over the walk comes first
// (ClipAt takes the first it finds). Its moment (Clip::moment) is locked to the ground he has covered
// by `time`: the metres he has gone, over the gait's own speed, in 60ths of the cycle (regression,
// 2026-12-08: timed by the film's clock, his feet slid as he gathered and lost speed).
Shot WithStrides(const Shot& shot, int fps, const GaitTable& gaits, const Strides& strides, const GlidedWalk& glided,
                 double time = 0.0);

// --- the game walking him while the film plays ---

// Something the film asks of an actor's soldier about walking.
struct WalkOrder {
  enum class What {
    Go,    // the game walks him: `points` with `gait`, from where he is (he should be at `from`)
    Halt,  // the game stops walking him; he is the keeper's again (stage.h Keep)
  };
  int item = 0;
  uint64_t soldier = 0;
  What what = What::Go;
  int walk = -1;
  Gait gait = Gait::Walk;
  float pace = 1.0f;               // Go: the walk's pace (the order's speed scale)
  std::vector<WalkPoint> points;   // Go: the points still ahead, of the rounded path
  WalkPoint from{};                // Go: where the plan has him at that moment
  float heading = 0;               //     and the way he faces
};

// Follows the actors' walks from tick to tick and says what to ask of their soldiers, each thing
// once. While the game can walk him (`game_walks`: the film plays, the world runs at a pace the
// game's walk keeps), an actor whose time is inside a walk is sent off on it, from its start or
// from where the plan has him when the time comes into it part-way, and again when the time is
// moved by hand; he is the game's until a moment after the walk ends (he may still be arriving:
// kArriving, or less once the host says he stands, Arrived), or until the time leaves it otherwise,
// and is then halted. While the game cannot walk him,
// nothing is asked: he stands where StandAt has him, which is the keeper's to see to.
class WalkFollower {
 public:
  using SoldierOf = std::function<uint64_t(int item)>;
  // Where an actor's walks go on after a ride (WalkRestart); none given: RestartOf the item.
  using RestartFor = std::function<WalkRestart(const Item& item)>;
  std::vector<WalkOrder> Tick(const Shot& shot, double time, int fps, bool game_walks, const SoldierOf& soldier_of,
                              const GaitTable& gaits, const RestartFor& restart_for = {});
  // The film lets its actors go: everyone the game walks is halted.
  std::vector<WalkOrder> Leave();
  // Whether the game walks him now: the keeper leaves him alone meanwhile.
  bool Walking(int item) const;
  // The game gave up the walk it was sent (no path for him there: no navmesh under the actors'
  // marks, measured 2026-12-08). He is the plan's for the rest of it, glided along it by the
  // keeper, and it is not asked of the game again unless the time is moved by hand or the next
  // walk comes.
  void Refuse(int item);
  // The walk the game gave up for him (Refuse), -1 for none: the one he is glided along while the
  // film plays.
  int GaveUp(int item) const;
  // He stands at the end of the walk he was sent on: past its end he is halted at once, not kept for
  // the rest of kArriving (what comes after a walk, a scene, begins when he is there).
  void Arrived(int item);

  // The game's walk comes to a stand at a creep, and round sharp corners it falls behind the plan
  // (2026-12-15: 0.3 m short half a second past the end of a walk of three short legs).
  static constexpr double kArriving = 1.5;   // seconds past a walk's end he is still the game's
  static constexpr double kJump = 0.5;       // seconds the time may move in a tick before it was moved by hand

 private:
  struct Going {
    uint64_t soldier = 0;
    int walk = -1;
    int end = 0;       // the walk's last frame + 1
    bool refused = false;
    bool arrived = false;
  };
  std::map<int, Going> going_;
  double time_ = 0;
  bool ticked_ = false;
};

}  // namespace gta6d
