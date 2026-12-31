#pragma once

// Explosions as the game has them, and those of a film that nobody in it throws: a petrol pump, a tank, a bomb that somebody
// placed. While a recording runs each new one of the game's is told apart (BlastList): that of what somebody threw is kept with
// the throw (core/throw_watch.h), a vehicle goes up at its own frame (core/vehicle_cue.h), and what is left over is the shot's own
// (WorldBlast), such as a rocket's. As the film plays through its frame each is set off (AllBlasts, WorldBlastClock), unless the
// game sets off one there itself: one pump sets off the next. Nothing here touches the game (plugin/blasts.h does).

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "core/film.h"
#include "core/throw_watch.h"
#include "core/walk_plan.h"

namespace gta6d {

inline constexpr int kLastBlastKind = 67;   // the game's numbers go from 0 to this
inline constexpr int kLightningBlast = 33;  // where lightning strikes. Set by the person it is the whole of it, bolt and blast (2026-12-31)
inline constexpr float kLeastBlastSize = 0.01f, kMostBlastSize = 20.0f;   // as the game takes them

// One of the game's running explosions. What it hangs on takes its place along: it is told from another by where the game keeps
// it, when it began, and its kind.
struct RunningBlast {
  uint64_t entry = 0;
  uint32_t birth = 0;
  int kind = kNoBlast;
  float at[3] = {};
  float size = 1;
  bool echo = false;     // unseen: the game hides one beside another that is as large, and a script may ask for one so
  bool vehicle = false;  // what blew up is a vehicle
  uint32_t object = 0;   // what blew up, when it is one of the game's objects: its number (plugin/pools.h Kept); 0: another or nothing
};
inline bool SameBlast(const RunningBlast& a, const RunningBlast& b) { return a.entry == b.entry && a.birth == b.birth && a.kind == b.kind; }

// Kinds a vehicle goes up with; those that something thrown or fired may go off with, for all is known of the numbers; and those
// that are kept of a recording: not a bullet's (the film fires it again), nor a jet's, an extinguisher's, paint or a bird's.
bool VehiclesBlast(int kind);
bool ThrownBlast(int kind);
bool KeptBlast(const RunningBlast& blast);
const char* WhyNotKept(const RunningBlast& blast);   // for the log, empty for one that is
// Whether an explosion of this kind is always somebody's doing, a rocket's or a grenade's: the game sets none off by itself, as one
// pump does the next, or a bomb the one beside it.
bool SomebodysBlast(int kind);

// Something thrown whose explosion is looked for.
struct OpenThrow {
  const float* at = nullptr;   // where it is, or was last; null: never seen
  uint32_t object = 0;         // its number, 0: not known
  bool gone = false;           // the game has it no more
  bool lies = false;           // it is there and does not move
};

inline constexpr float kThrowsBlastWithin = 6.0f;   // metres from where something thrown was last
inline constexpr float kChainWithin = 4.0f;         // ... from where the film has one that the game sets off itself
inline constexpr float kOursWithin = 2.0f;          // ... from where one was asked for
// A thrown thing may be there for a while after it went off, and its explosion be seen before it is known to be gone (seconds).
inline constexpr double kLiesOn = 0.3, kBlastIsWaitedFor = 0.6;

// The explosions of a recording or of one play of a film, each once, as they are seen among the running ones.
class BlastList {
 public:
  struct One {
    RunningBlast blast;
    double since = 0;    // when it was first seen
    bool ours = false;   // asked for by the film
    bool taken = false;  // something thrown has it, or the film counts it as one of its own
    bool again = false;  // it was among the new ones before, and none that was fit then
  };
  // What runs at the next look began before: it counts for nothing.
  void Anew();
  // Each tick, all that run now; `now` on the world's clock, in seconds: while that stands none begins, and nothing is waited
  // for. Returns how many are new: the last of all(). `fit`: whether one can be kept as it is now. One that is not at first sight is
  // asked for again while it runs, for it may be seen before it has begun, where it is not yet, and is new once more when it is.
  size_t Look(const std::vector<RunningBlast>& running, double now, const std::function<bool(const RunningBlast&)>& fit = nullptr);
  // One of this kind is asked for at a place just now (kAnyVehicles: a vehicle is blown up there): it is the film's own as it comes.
  static constexpr int kAnyVehicles = -2;
  void Asked(int kind, const float at[3]);
  // Which explosion is that of each thrown thing: the one that thing itself blew up with, else the nearest of a kind that fits.
  // One that is nearest to a thing that still flies is not another's meanwhile. Null for none. They are taken then.
  std::vector<const One*> OfThrows(const std::vector<OpenThrow>& throws, double now);
  // Whether the game set off one of this kind by itself near a place since the list was begun anew; it is taken then. An unseen one
  // counts only where it is as near as one that was asked for, and after those that are seen: the game hides the pump's own beside
  // the film's.
  bool Claim(int kind, const float at[3], float within);
  // The same of one that the film is to set now. Never of a kind that is always somebody's (SomebodysBlast): what went off there was
  // fired by somebody in the film, and this one by somebody who is not in it.
  bool WentOffByItself(const WorldBlast& one);

  const std::vector<One>& all() const { return all_; }

 private:
  struct Had {
    RunningBlast blast;
    uint64_t look = 0;
    bool unfit = false;   // and it is asked for again
  };
  struct Ask {
    int kind = 0;
    float at[3] = {};
    uint64_t look = 0;
  };
  static constexpr uint64_t kMissed = 8;      // looks one may be missed in and be the same yet
  static constexpr uint64_t kComesWithin = 8;   // looks in which one that was asked for comes
  static constexpr size_t kMost = 256;
  std::vector<Had> had_;
  std::vector<Ask> asked_;
  std::vector<One> all_;
  uint64_t look_ = 0;   // looks with the world gone on since the one before
  double now_ = -1;
  bool anew_ = true;
};

// One of a recording, `seconds` from its start.
struct RecordedBlast {
  double seconds = 0;
  int kind = kNoBlast;
  float at[3] = {};
  float size = 1;
  bool vehicle = false;   // RunningBlast::vehicle
};
inline constexpr size_t kMostRecordedBlasts = 200;
// What the film sets off anyway: a thrown thing where and when it went off, or a vehicle that goes up.
struct FilmsOwnBlast {
  double frame = 0;
  float at[3] = {};
  int kind = kNoBlast;   // kNoBlast: a vehicle's
};
// Those of what an actor of the film threw, as far as the recording saw it go off (GunShot::landed). A rocket's, that of a launcher's
// grenade and that of a throw the recorder lost are none of them: they stay among the recording's own.
void AddThrown(const Gunplay& gun, int fps, std::vector<FilmsOwnBlast>* films);
// The explosions of a recording that the film has to set off for itself, in the order of their frames, the recording's start at
// frame 0: all but those the film has anyway, each of which stands for one. `by`: the actor whose take it is, 0 for nobody.
std::vector<WorldBlast> BlastsNobodyThrew(const std::vector<RecordedBlast>& blasts, const std::vector<FilmsOwnBlast>& films, int fps, int by);

// Whether the shot has it: one that the take of an actor brought goes with that actor, and one of a ride with the vehicle as well.
// Hidden, they are there yet.
// The smoke of the launcher that fires it goes off so long after each shot, wherever the round lies by then (twelve of a recording of
// 2026-12-30: 4.45 to 4.52 s). A recording that has the shot and no smoke has it where the shot was aimed.
inline constexpr uint32_t kSmokeLauncher = 0x9A605B86;
inline constexpr double kSmokeAfterTheShot = 4.47;   // seconds

// The round of such a shot whose way nobody saw: from the gun at `from` in an arc to `at`, where it lies until its smoke hides it.
Landed LaunchedFlight(const float from[3], const float at[3]);

bool HasBlast(const Shot& shot, const WorldBlast& blast);
// All that goes off as the shot plays: Shot::blasts, as they are there, and after them those of what its people threw, by who threw
// it. The game throws nothing for a film (core/gunplay.h HowToShoot), so none of these comes by itself. None of one who is hidden.
std::vector<WorldBlast> AllBlasts(const Shot& shot, int fps);
void SortBlasts(std::vector<WorldBlast>* blasts);
// Those the person put in the film themselves (World > Explosions and lightning), and a recording's that is nobody's.
inline bool PlacedBlast(const WorldBlast& one) { return one.by == 0 && one.ride == 0; }
// One of them put in the shot, or in place of `was`, an index of its blasts. Where it is then; -1: the shot has kMostPlacedBlasts,
// or it is nowhere.
inline constexpr int kMostPlacedBlasts = 200;
int PlaceBlast(std::vector<WorldBlast>* blasts, WorldBlast one, int was = -1);
// The walks of the actor `by` were `was` and are `now`: what blew up in a take goes along with it, or away, as what was fired in
// it does (core/take_gun.h CarryGun). What is of a ride stays, here and in those below: the vehicle drives on as it did.
void CarryBlasts(std::vector<WorldBlast>* blasts, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps);
// The same as a part of the film's undo step `gesture`, before the walks are changed; nothing when none of them moves.
void CarryBlasts(Document* doc, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, const char* label, const char* gesture);
// A take was put on the track of `actor`, which was `before`, by PlaceTake with the same `take`: `taken`, its explosions, come
// with it, their frames counted from its first, in place of those there.
void PlaceBlasts(std::vector<WorldBlast>* blasts, const Item& before, const Walk& take, const std::vector<WorldBlast>& taken, int fps,
                 const GaitTable& gaits, const WalkRestart* restart = nullptr);
// So many of `frames` all an actor does may be moved by: what blew up in its takes stops at the film's start too.
int RoomToShift(const std::vector<WorldBlast>& blasts, int by, int frames);
// All an actor does moved by so many frames (ShiftWithGun).
void ShiftBlasts(std::vector<WorldBlast>* blasts, int by, int frames);
void ShiftBlasts(Document* doc, int by, int frames, const char* label, const char* gesture);
// The drives of `vehicle` were `was` and are `now`: what blew up in a ride there goes along with its recorded drive, or away with it.
void CarryRideBlasts(std::vector<WorldBlast>* blasts, int vehicle, const std::vector<Drive>& was, const std::vector<Drive>& now);
void CarryRideBlasts(Document* doc, int vehicle, const std::vector<Drive>& was, const std::vector<Drive>& now, const char* label, const char* gesture);
void TrimBlasts(std::vector<WorldBlast>* blasts, int first, int end);

// Smoke and gas stand in the air long after they went off: a film that is played from the middle of a cloud has it. Which of
// `blasts` do so at `frame` (scene frames), as indices, the oldest first. A cloud was still whole 15.9 s after it went off (seen in
// the game 2026-12-30); how long it lasts beyond that nobody measured.
inline constexpr double kCloudLasts = 16.0;    // seconds
inline constexpr float kSameCloud = 2.0f;      // metres: one that runs so near is that one, and no second is made of it
bool LeavesACloud(int kind);
std::vector<size_t> CloudsStanding(const std::vector<WorldBlast>& blasts, double frame, int fps, const std::vector<BlastList::One>& running);

// The other way round: the film was put to `frame`, and of the clouds that run now these, as indices of `running`, are of explosions of
// the film that are yet to come there, or that were over long before. One that is none of the film's is let alone.
std::vector<size_t> CloudsAhead(const std::vector<WorldBlast>& blasts, double frame, int fps, const std::vector<RunningBlast>& running);

// Which explosions go off as the film goes on, each once as it plays through its frame, however large the steps are and however often
// the same moment is told. None does because the playhead was put behind it. One the film stands on goes off once it plays on from
// there, unless it went off as the film came to that frame.
class WorldBlastClock {
 public:
  // The film stands at `now`, or was put there. The same moment again changes nothing.
  void Stands(double now);
  // Paused, it went on to `now` by the step its world still made: what it passed goes off once it plays on.
  void RanOn(double now);
  struct Step {
    double now = 0;
    double within = 30;      // frames: farther on than this, or a frame or more back, it was put there
    double ends = -1;        // the frame it stops on with this step, below 0: it does not
    double begins_again = -1;   // it went round, and on from this frame, below 0: it did not. What was left of the round before goes
                                // off no more: the world is as it was before that by now
  };
  // The film plays and has come to `now`: what goes off, as indices of `blasts`, in the order of the frames.
  std::vector<size_t> Runs(const std::vector<WorldBlast>& blasts, const Step& step);
  void Forget();
  // Whether the film was put elsewhere, or went round, since this was last asked.
  bool WentElsewhere();

 private:
  void PutAt(double now);
  void Pass(const std::vector<WorldBlast>& blasts, double until, std::vector<size_t>* out);

  double at_ = -1;
  int from_ = 0;               // what has a frame from this one on, and is not in `off_`, is yet to go off
  std::vector<WorldBlast> off_;   // what went off at that frame or later
  bool elsewhere_ = true;
};

}  // namespace gta6d
