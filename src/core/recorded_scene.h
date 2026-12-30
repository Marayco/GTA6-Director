#pragma once

// The people and the traffic around the person while they recorded (record mode). On the recording's limits: the
// traffic and the people of a recording were not in it. The
// recorder follows the vehicles with somebody in them and the people near the person, on foot or on a seat
// (plugin/record.h); when the recording becomes the film, those kept here become the film's own, each in the scene only
// while its take plays (Item::passing): a vehicle with its drive, and a person an actor with its walks and its rides
// (WayOf). So the film plays the street as it was, as the Rockstar
// Editor's replays do, while the city's own traffic is held back (World > Game people).

#include <map>
#include <string>
#include <vector>

#include "core/film.h"
#include "core/gunplay.h"
#include "core/vehicle_there.h"
#include "core/walk_plan.h"
#include "core/wipes.h"

namespace gta6d {

// One tick of one of them: as Recording::car has a vehicle (the ground under its origin, its heading,
// pitch and roll) or Recording::body a person (the feet and the heading), the seconds counted from the
// recording's start. `seated`: a person in a vehicle at the time: in which (OtherTrack::key of a vehicle,
// Recording::car_key or RecordedCar::key; -1 not known) and on which of its seats (core/ride.h; -1 not known).
struct OtherSample {
  BodySample body;
  bool seated = false;
  int car = -1;
  int seat = -1;
  bool down = false;   // a person: thrown off their feet, and not up again yet
  bool off = false;    // seated, but off the seat: on the way in or out (core/seat_watch.h)
};

struct OtherTrack {
  bool vehicle = false;
  std::string kit;        // a vehicle's kind (its path, core/vehicle_kinds.h); a person's model
  std::string name;       // the item's name: a vehicle's title, an actor's name
  std::string detail;     // its line: a vehicle's version, a person's model as shown
  bool animal = false;    // a person's: a dog, a bird. They have places of their own in the film (KeptRoom::animals)
  // Goes with the person: one of the two leads (core/leads.h), somebody in a vehicle with the person, or a vehicle that
  // somebody the person played was in. Always kept, a person from the start to the end.
  bool with = false;
  // A person's: the person aimed at them or shot at them, or was fought by them. Always kept, from when they were first
  // seen to when they were last seen.
  bool fought = false;
  // How much they belong to the game's story (core/story.h), a vehicle's by who was seen at its wheel. One of its characters is always
  // kept as well, in each piece of kStoryLeastSeconds.
  int story = 0;
  // A vehicle's: it stood where it was first seen all the time before (somebody got into a parked one).
  bool stood = false;
  bool came = false;     // a vehicle's: it came into being near the person while it was recorded, and was nowhere before
  bool police = false;   // a vehicle's: police sat in it, or stood by it when nobody did
  bool wreck = false;    // a vehicle's: it had burnt out or sunk when it came into view, or while nobody saw it
  VehicleThere there;    // one's that somebody who goes with the person was in: when the game had it
  // A vehicle's: the one at its wheel all along, when none of the people was seen there. An empty kit: none known.
  std::string driver_kit;
  std::string driver_name;
  std::string driver_detail;
  int driver_outfit = 0;              // and the look they were in, as `outfit`
  RecordedDamage damage;              // a vehicle's (core/vehicle_damage.h), on the samples' clock
  double blown = -1;                  // a vehicle's: the second it blew up, on the samples' clock; below 0: it did not
  std::vector<VehiclePart> parts;     // a vehicle's look as it was seen (core/vehicle_parts.h); none: unknown
  // A person's or an animal's: the look of their model they were in (core/look_worn.h), as an actor's outfit is counted
  // (Item::outfit); 0: not read, and the film chooses one (core/first_look.h).
  int outfit = 0;
  std::vector<DressPiece> dress;      // a person's clothes and hair as they were seen (core/dress.h); none: unknown
  std::vector<DressPart> dress_parts; // ... and what is known of those the wardrobe does not list (Item::dress_parts)
  std::vector<DressSet> dress_sets;   // what they changed into (Item::dress_sets), ...
  std::vector<DressTime> dress_at;    // ... and when: a `frame` here is the seconds into the recording
  std::vector<OtherSample> samples;   // in the order of their seconds
  std::vector<DoorSample> doors;      // a vehicle's (core/door_track.h), on the samples' clock
  // Which it is to a recording's gun (core/gunplay.h GunSample::target) and to its people's seats (OtherSample::car);
  // -1: none.
  int key = -1;
  // A vehicle's: which of the film's it is already (one of the film's that the other lead drove); 0: none.
  int item = 0;
  // A person's: what they did with a weapon (core/gunplay.h), played for a while or not (core/followed_gun.h).
  std::vector<GunSample> gun;
  // A person's: the seconds it was first seen dead or dying; below 0: it lived. In the film it dies then, or when it fell
  // (FellAt), and its walk ends there (Item::dies_at).
  double died = -1;
  // A person's: it lay there already when it was first seen.
  bool lay = false;
  // A person's: the game had them no more when they were last seen. Else the recorder let them go, for one much nearer.
  bool taken = false;
  // A person's: the second from which they are there no more, seated or not (core/lead_bodies.h); below 0: nothing says so.
  double until = -1;
  double since = -1;   // ... and the one before which another body of the lead was there, not they; below 0: nothing says so
  // A person's: the second since when the recorder knew of them there, where it first followed them, and had no place for them;
  // below 0: it followed them at once.
  double known = -1;
  // A person's movement, when it was captured (core/recording.h Recording::movement): its track, -1 for none, and what
  // makes a sample's seconds that track's.
  int movement = -1;
  double movement_from = 0;
  bool movement_let_go = false;     // it was captured, and the film has no room for it (core/film_tracks.h)
  bool movement_given_up = false;   // it was captured, and given up while the recording ran (core/body_follow.h TrackToGiveUp)
};

// Whom each vehicle was seen with on the driver's seat, by its key (OtherSample::car): the name of the first of the people
// in the order of `tracks`; a vehicle nobody was seen to drive is not in it. A long recording has hundreds of vehicles and up
// to a million samples: once through them for all vehicles, not once for each.
std::map<int, std::string> FirstAtTheWheel(const std::vector<OtherTrack>& tracks);

// What a track has to be for the film to keep it, and how many.
inline constexpr double kOtherLeastSeconds = 1.0;     // followed at least this long, in one piece
inline constexpr double kStoryLeastSeconds = 0.2;     // ... a character of the story, whom a cut may show for a moment
inline constexpr double kOtherMostGap = 0.75;         // seconds between two samples of one piece
inline constexpr float kPersonFastest = 10.0f;        // m/s: faster than anybody runs
inline constexpr float kVehicleFastest = 70.0f;
// Somebody hit by a car, falling or carried along is faster than kPersonFastest, 10 to 35 m/s as measured. So up to this
// far between two samples, metres, they are taken for moved up to kVehicleFastest; more is the game putting them elsewhere.
inline constexpr float kThrownAtMost = 4.0f;
// All of them are in the game at once, from when the film opens: out of the scene each is hidden, not gone. They cannot be made for their
// time alone: one in ten took the game longer than 15 s on a PC short of memory. So these are what one recording adds to the game's
// vehicles and people, 190 together, while the city's own are held back: a street had 305 vehicles within 250 m, nearly all of them
// parked, another 268 people within 150 m. How many led ones it bears is not known from that. Those the person fought, those who died and
// the characters of the story are kept over that, with the vehicles they are in, up to kMostInAFilm.
// If films of heavy traffic play more than 5 % slower or open too slowly, kMostKeptVehicles and kMostVehiclesAtOnce are the numbers to
// lower: the riders and kMostInAFilm go with them. Films had 20 before, however long the recording: of 52 that came within 100 m in a
// minute 19 were there. The number is for all of a recording: a minute or two of heavy traffic are whole with it, a drive of ten past
// hundreds is still thinner than it was.
inline constexpr int kMostKeptVehicles = 60;
// ... and of the street's no more than this at one time, as the recorder saw them, those of the police and of who fights counted: as many
// as it follows at once (plugin/record.h kMostVehicles). With 32 three were missing that came within 100 m, though there were places.
// One is there for all of its time or not at all.
inline constexpr int kMostVehiclesAtOnce = 40;
// One that came this near, metres, is never left out for that number: those that wait in a row farther off are there for longer, and none
// that drove past in front of them was in the film.
inline constexpr float kCameClose = 40.0f;
// On foot all along. With 16 a minute of a full street had no place for who was beside the person at its end. 28 is the number to
// go back to if films of a full street play more than 5 % slower with 40.
inline constexpr int kMostKeptPeople = 40;
inline constexpr int kMostKeptRiders = kMostKeptVehicles * 3 / 2;   // who are in a vehicle at some time, drivers nobody saw among them
inline constexpr int kMostKeptAnimals = 4;            // over those: they take no place of the people's
// ... and what a recording adds to a film that has another's already, at the least: its traffic has what the film has free, up to as much
// as a first one's (RoomBeside).
inline constexpr int kMostFurtherVehicles = 16;
inline constexpr int kMostFurtherPeople = 24;
inline constexpr int kMostFurtherRiders = kMostFurtherVehicles * 3 / 2;
inline constexpr int kMostFurtherAnimals = 2;
// All three together no more than leaves as many as this for the recording after it: so many are the vehicles, the riders and ten on foot.
// With 24 on foot beside a whole street of the first and of the second, the third had nobody. Who is on foot has what the traffic leaves,
// so in a mission, which has little of it, there are 24 all the same.
inline constexpr int kLeastFurtherStreet = kMostFurtherVehicles + 10 + kMostFurtherRiders;
// The most of them a film ever has, people and vehicles of all its recordings together, however many fought: a whole street, two further
// ones and eight more.
inline constexpr int kMostInAFilm = kMostKeptVehicles + kMostKeptPeople + kMostKeptRiders + 2 * kLeastFurtherStreet + 8;
// With so many of them in it, a further recording brings only those who go with the person and those who are kept over the places: the
// last eight are for the characters of the story and for who fights in it.
inline constexpr int kMostPassingInAFilm = kMostInAFilm - 8;
// A recording has all of its places in a film that has no more than 14 of another's. Never less than what one recording may
// bring: with a number of its own below that, no recording had more than a further one, the first neither.
inline constexpr int kSeenInTheCity = kMostKeptVehicles + kMostKeptPeople + kMostKeptRiders + 14;
struct KeptRoom {
  int vehicles = kMostKeptVehicles;
  int people = kMostKeptPeople;
  int riders = kMostKeptRiders;
  int most = kMostInAFilm;   // all together, those who fought and died among them; only who goes with the person is kept over it
  int animals = kMostKeptAnimals;
  int street = kMostInAFilm;   // of `most`, those who are not kept in any case: the vehicles, then the riders, then who is on foot
  int at_once = kMostVehiclesAtOnce;
};
// User-configurable recording entity caps (Settings > Editor > Scene size).
// Clamped safely below the game's 1,850 script-reference budget.
enum class RecordingSize { Light, Standard, High, Custom };
struct RecordingBudget {
  static constexpr int kVehiclesLeast = 10, kVehiclesMost = 150;
  static constexpr int kPeopleLeast = 10, kPeopleMost = 150;
  static constexpr int kBodiesLeast = 6, kBodiesMost = 40;
  static constexpr int kMostLeast = 60, kMostMost = 500;

  RecordingSize preset = RecordingSize::Standard;
  int vehicles = kMostKeptVehicles;
  int people = kMostKeptPeople;
  int bodies = 18;
  int most = kMostInAFilm;

  bool operator==(const RecordingBudget& o) const {
    return preset == o.preset && vehicles == o.vehicles && people == o.people && bodies == o.bodies && most == o.most;
  }
  bool operator!=(const RecordingBudget& o) const { return !(*this == o); }
};
RecordingBudget PresetBudget(RecordingSize preset);
RecordingBudget ClampBudget(RecordingBudget budget);
RecordingSize MatchBudgetPreset(const RecordingBudget& budget);
// For a film that has `passing` of them from other recordings.
KeptRoom RoomBeside(int passing);
KeptRoom RoomBeside(int passing, const RecordingBudget& budget);
// One of the people who did not come into the film and was this near the person or the picture, metres, at some moment: for
// the log, as nothing else says who is missing where the film was made.
inline constexpr float kToldWithin = 15.0f;
enum class LeftOutFor { kTooShort, kLayDead, kVehicle, kMost, kMostFighters, kMostAnimals, kSeat, kInTheFilm };
struct LeftOut {
  std::string kit;
  int key = -1;                   // OtherTrack::key
  LeftOutFor why = LeftOutFor::kMost;
  float away = 0;                 // metres, when they were nearest
  double at = 0;                  // the recording's second then
  WalkPoint place{};              // and where they were
  double from = 0, until = 0;     // first and last seen
};
std::string LeftOutText(const LeftOut& one);
// Why those that do not come into the film do not.
struct KeptCount {
  int vehicles = 0, people = 0;               // kept
  int short_vehicles = 0, short_people = 0;   // seen for too short a time in one piece
  int more_vehicles = 0, more_people = 0;     // over the room there is
  int hit_vehicles = 0, more_hit = 0;         // of vehicles and more_vehicles: run into (RanInto)
  int more_fighters = 0;                      // of more_people: who fought or died, over KeptRoom::most
  int lost_people = 0;                        // in a vehicle that did not come into it
  int animals = 0, short_animals = 0, more_animals = 0;   // the same of the animals, who are in none of the numbers above
  std::vector<LeftOut> left_out;              // of the people and animals those within kToldWithin, the nearest first
  // Everybody of the story or of a mission (core/story.h) instead, however far off, those who are in the film among them (kInTheFilm):
  // the characters first, each in the order they came. Of a film nobody else can look at, the log has to say who was missing.
  std::vector<LeftOut> story;
  int twice_people = 0;                       // somebody else had their seat all the time they were there (core/recording.cpp AddOthers)
};
// Two moments of a recording this close are the same tick, seconds.
inline constexpr double kSameTick = 0.002;
// How long somebody must have been on foot between two ticks on the same seat for it to be two rides, seconds:
// a tick the game did not say which vehicle they were in, or a stall of the game's, is no getting out.
inline constexpr double kOutOfItAtLeast = 1.0;

// The part of a track the film can play: for a person only the ticks on foot; then the longest piece
// with no gap and no jump. Empty when no piece is kOtherLeastSeconds long. A vehicle that stood (OtherTrack::stood) and is where it
// was after a gap, or within kThrownAtMost of there, stood there all the while: that is no gap.
// `with`: the piece this second is in, when that is long enough; below 0: the longest.
std::vector<BodySample> PlayablePart(const OtherTrack& track, double with = -1);

// A person's way through a recording: on foot, on a seat of a vehicle, on foot again. One after the other, each up to the
// next, but for one PersonPart::after_gone.
struct PersonPart {
  int car = -1;                      // the vehicle's key; below 0: on foot
  int seat = 0;
  std::vector<BodySample> samples;   // its ticks
  bool after_gone = false;           // they were not there between the part before it and this one
  // On foot, one that goes on where they stood while nobody saw them (core/stood_on.h): the second of the first look at them,
  // before which it was drawn out, and the one of the last look, after which it was. Below 0: it was not.
  double seen_from = -1, seen_until = -1;
  double from() const { return samples.front().seconds; }
};
struct PersonWay {
  std::vector<PersonPart> parts;
  double taken = -1;   // the second the game took them out of the vehicle the last of them is in, and away (kTakenWithin); below 0: no
  bool lost = false;   // for a while in a vehicle the film has not: they stand on foot where they got in meanwhile
  double seconds() const { return parts.empty() ? 0.0 : parts.back().samples.back().seconds - parts.front().from(); }
};
// On foot for less than this after a vehicle, and never seen again or only in that one again, they never got out, seconds: the
// game takes its people out of a vehicle nobody looks at, some 30 m from the person, and away in the next tick.
inline constexpr double kTakenWithin = 0.1;
// `cars`: the vehicles the film has. One of the street is there for each stretch of kOtherLeastSeconds without a gap, a
// jump or a ride in a vehicle the film has not. Not seen between two ticks in one vehicle, they were in it. One who goes with the
// person (OtherTrack::with) is there for all of it: over a gap they walk on when they could have (WalkedOver), else they are put
// where they are seen again. So is one the person fought (OtherTrack::fought), and one who died, but while they are in a vehicle
// the film has not.
PersonWay WayOf(const OtherTrack& track, const std::vector<int>& cars);
// The second since when somebody has been down (OtherSample::down), up to the last of `samples` and for kDownAtLeast; below
// 0 when they are not, or when they lived on after that fall. The game does not call everybody dead who lies there until the
// end.
inline constexpr double kDownAtLeast = 1.0;
double DownSince(const std::vector<OtherSample>& samples, const std::vector<GunSample>& gun);
// The second somebody who was `dead` at that second fell: since when they were down then without a break; `dead` itself when
// they were not down before, or lived on after that fall.
double FellAt(const std::vector<OtherSample>& samples, const std::vector<GunSample>& gun, double dead);
// Who fires (`gun`) or goes on their way after a fall did not die of it: a shot later than kStillFires after it, or further
// than kGoesOn from where they lay kFallTakes after it.
inline constexpr double kStillFires = 0.5;   // seconds
inline constexpr double kFallTakes = 2.0;    // seconds
inline constexpr float kGoesOn = 1.0f;       // metres
// The samples with somebody (or a `vehicle`) who was not seen for a while standing where they were until they are seen
// again, when that is too far off to have walked there. One who was gone for longer than kLongGone walked no faster than
// kWalksOnAt; a vehicle gone that long is always put there. Somebody who was put elsewhere from one sample to the next
// (core/leaps.h) stands there up to the second one too.
inline constexpr double kLongGone = 3.0;           // seconds
inline constexpr float kWalksOnAt = 2.5f;          // m/s
inline constexpr float kHasNotMoved = 0.5f;        // metres
inline constexpr double kPutThereWithin = 0.02;    // seconds: under two frames of a film of 60 a second
inline constexpr double kLeaptWithin = 0.002;      // seconds
std::vector<BodySample> WalkedOver(const std::vector<BodySample>& samples, bool vehicle = false);
// A vehicle's engine as it was read while nobody recorded was in it: from `seconds` on it ran, or did not.
struct EngineRead {
  double seconds = 0;
  bool on = true;
};
// The samples of a vehicle with those. It stands where it was last while its engine stops or starts in a gap; one that
// stops within kEngineStopsWithin after the last sample was stopped by who left it: the last samples have it off.
inline constexpr double kEngineStopsWithin = 5.0;   // seconds
std::vector<BodySample> WithEngine(const std::vector<BodySample>& samples, const std::vector<EngineRead>& reads);

// The tracks the film keeps, a vehicle with only its playable part, a person with its way (one who died, up to its
// fall): those who go with the person, the characters of the story, those the person fought, aimed at or shot (`gun`), those who
// died, and the vehicles all these are in, up to KeptRoom::most (the story's first, then who died, shot or was shot at before those
// only aimed at, the nearest first), and
// of the others as many as there is `room` for: the vehicles (no more than KeptRoom::at_once there in any second, but for
// kCameClose), one that was shot at, or run into (`hits`), and those of the police first and one that
// never came near (core/followed_places.h kCameNear) after all that did, the people
// in those, whoever has a wheel first, though none who was fought takes a driver's place, and the people on foot, whose
// places nobody takes who is kept in any case, in both those of a mission before the street's (core/story.h PlacesOfAMission): those
// that were longest and nearest around the person (`path`: where they were,
// on foot and in their vehicle; it begins with the recording), but for some places on foot, which are for those who were there for a
// short time (core/brief_visits.h), one who is there while few others are before one more of a crowd,
// so that no part of a long recording is left empty; but beside the person (kCrowdIsNear) a crowd is what the picture has, and
// one more of it goes before somebody alone far off. Then the animals, one that was shot or died first. In the order of those
// three, each by how near they came. Who was dead when they were first seen is not kept.
// `own_cars`: the keys of the vehicles the person was in, which the film has anyway.
struct KeptOther {
  const OtherTrack* track = nullptr;
  std::vector<BodySample> part;   // a vehicle's
  PersonWay way;                  // a person's
  bool with = false;              // goes with the person (OtherTrack::with), or a vehicle one of those is in
  float nearest = 0;   // metres from the person at the closest, where they were at the time
};
// Up to so far from the person those who are there already take only kCrowdCounts from what one more is worth, metres; from
// kCrowdIsFar on all of it.
inline constexpr float kCrowdIsNear = 15.0f, kCrowdIsFar = 30.0f;
inline constexpr float kCrowdCounts = 0.25f;
struct RanInto {   // by one of the vehicles the person was in, or that of somebody who goes with them (core/ran_into.h)
  int key = -1;       // OtherTrack::key
  double at = -1;     // the recording's second
};
std::vector<KeptOther> KeptOthers(const std::vector<OtherTrack>& tracks, const std::vector<BodySample>& path,
                                  const std::vector<GunSample>& gun = {}, const std::vector<int>& own_cars = {}, const KeptRoom& room = {},
                                  KeptCount* count = nullptr, const std::vector<RanInto>& hits = {});

// The vehicles of `kept` that stood are there for longer than somebody saw them, in a recording of `seconds`: one that never
// moved from the start on, and one that stood when it was last seen to the end, as the game takes its own away some 300 m
// from the person. Not one that comes with the person or is the film's own, which are there all along, nor one that blew up, was
// a wreck or fell; none from the start that came into being later (OtherTrack::came); and not while the person (`path`) or another of `kept` comes through its place, as it is solid; nor past where the
// game cleared the scene of it (`wipes`, core/wipes.h).
inline constexpr double kStoodAtLast = 1.0;      // seconds: within kHasNotMoved for so long
inline constexpr float kThroughACar = 2.5f;      // metres from the middle of one to the way of another
inline constexpr float kThroughOnFoot = 1.2f;    // ... and to that of somebody on foot
void StandOn(std::vector<KeptOther>* kept, const std::vector<BodySample>& path, double seconds, const std::vector<Wipe>& wipes = {});

// Whether `item` is in the scene at `frame` of `shot`: always, but one Item::passing only while one of its
// walks or drives plays (from its start to its end), or, one who dies (Item::dies_at), from its first walk's
// start to the film's end (it lies where it fell); an actor riding a vehicle, from the frame it rides it
// on, while that vehicle is; and one who walks and rides, all the while between the two, but while they were gone (Item::away), nor
// between two walks at two places with kOtherMostGap and no ride between them. No vehicle is in it while it was not in the game
// (core/away.h NotThere), nor whoever sits in it. And one of whom a performance plays that the person gave them, while it plays.
bool InScene(const Shot& shot, const Item& item, double frame, int fps, const GaitTable& gaits);

// One of the street's people who neither walks nor rides nor performs, and so is never in the scene: before 0.3.0 one the game had made
// again, whose seat the one before had to the end. No ped is made of them.
bool IsNowhere(const Item& item);
// The frame up to which somebody the game took out of `vehicle` at the frame `from` is in it all the same (kTakenWithin: it
// drove on with nobody at the wheel): as long as its takes move it before `until`, when it is somebody else's. With nobody
// after them (`until` below 0) to the end, -1, though it stands for a while. `from` when it stood from then on, as empty as it
// was in the recording.
int DroveUntil(const Item& vehicle, int from, int until, int fps);
// A film of before 0.3.0: whoever was last on a seat that nobody else had, never on foot after it, of a vehicle that went on,
// stays on it for as long as DroveUntil says, but not beside an actor who is no passer-by and was in it by then. And who sat
// in a parked vehicle until somebody of the same model walked up and got in was that one, made again on the way: they are
// nowhere. For films of before alone: somebody may have put an actor out of a seat by hand since.
void MendRides(Shot* shot, int fps);

// How soon one is needed in the scene at `frame`, the smallest first: those in it now, then the ones that come into it, the
// soonest first, then those that were in it before.
double NeededIn(const Shot& shot, const Item& item, double frame, int fps, const GaitTable& gaits);

// Whether `item` is present at any moment in the inclusive scene-frame workspace [first, last].
// Always true when no workspace is set (`first < 0 || last <= first`) or for permanent items with no away spans.
bool InWorkspace(const Shot& shot, const Item& item, double first, double last, int fps, const GaitTable& gaits);

// Whether the actor `item` is one of the street's people of a recording: one Item::passing that is neither one of the two
// leads nor ever sits in a vehicle that is not Item::passing itself, the person's own or one of those who go with them.
bool OfTheStreet(const Shot& shot, const Item& item);

// Whether the actor `item` was recorded in vehicles' seats alone and has no movement of its body there (Item::seat_body):
// it has no take of its own that could tell. `take`: the recording's name, as the vehicle's drive has it; empty when no
// vehicle it rides drives one.
bool OnlySatInARecording(const Shot& shot, const Item& item, std::string* take);

}  // namespace gta6d
