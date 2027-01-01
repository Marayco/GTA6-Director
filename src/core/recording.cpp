#include "core/recording.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <set>

#include "core/away.h"
#include "core/climbs.h"
#include "core/companions.h"
#include "core/dress_times.h"
#include "core/drive_plan.h"
#include "core/far_steps.h"
#include "core/film_io.h"
#include "core/first_look.h"
#include "core/lead_bodies.h"
#include "core/picture_place.h"
#include "core/place_state.h"
#include "core/ran_into.h"
#include "core/ride.h"
#include "core/scene_clock.h"
#include "core/take_marks.h"
#include "core/stood_on.h"
#include "core/vehicle_engine.h"
#include "core/vehicle_kinds.h"
#include "core/vehicle_place.h"

namespace gta6d {
namespace {

constexpr char kLabel[] = "Record";
constexpr char kGesture[] = "record";
constexpr float kDegrees = 57.29578f;

const Item* ItemOf(const Shot& shot, int id, ItemKind kind) {
  for (const Item& item : shot.items) {
    if (item.id == id && item.kind == kind) return &item;
  }
  return nullptr;
}

}  // namespace

bool IsRecordedDrive(const Recording& recording) { return recording.car.size() >= 2; }

int RecordingFrames(double seconds, int fps) {
  if (!(seconds > 0)) return 2;
  return std::max(2, static_cast<int>(std::ceil(seconds * std::max(1, fps) - 1e-6)));
}

std::string NextRecordingName(const Shot& shot) {
  constexpr char kPrefix[] = "Recording ";
  constexpr size_t kPrefixLength = sizeof(kPrefix) - 1;
  long highest = 0;
  const auto count = [&](const std::string& name) {
    if (name.size() <= kPrefixLength || name.size() > kPrefixLength + 6 || name.compare(0, kPrefixLength, kPrefix) != 0) return;
    long n = 0;
    for (size_t i = kPrefixLength; i < name.size(); ++i) {
      if (name[i] < '0' || name[i] > '9') return;
      n = n * 10 + (name[i] - '0');
    }
    highest = std::max(highest, n);
  };
  for (const Item& item : shot.items) {
    for (const Walk& walk : item.walks) count(walk.name);
    for (const Drive& drive : item.drives) count(drive.name);
  }
  return kPrefix + std::to_string(highest + 1);
}

int LengthAfterRecording(const Shot& shot, int item, int frames, int fps, const GaitTable& gaits, const PlanFor& plan_for) {
  int length = std::max(2, frames);
  for (const Item& other : shot.items) {
    if (other.id == item) continue;
    if (!other.walks.empty()) {
      const std::shared_ptr<const ActorPlan> plan = plan_for ? plan_for(other) : nullptr;
      length = std::max(length, WalksEnd(WalkBlocksOf(other, fps, gaits, plan ? &plan->restart : nullptr)));
    }
    if (!other.drives.empty()) length = std::max(length, DrivesEnd(DriveBlocks(other, fps)));
  }
  return static_cast<int>(shot.CameraAt(length));   // all of that is the scene's time, which stands in a freeze of the film
}

// Seconds into a recording under which what it holds counts as there from its start.
const double kFromTheStart = 0.25;
// A vehicle that goes up as it leaves the scene does so this long before: its last frame alone is passed by in a film that plays.
const double kSeenToGoUp = 0.1;
// How long after the first look at somebody, or a vehicle, the speed they had at it is read, seconds: the game moves who is far off in hops.
const double kSpeedOver = 0.1;
// Faster than so they were put elsewhere by the game, metres a second, and what they did before it nobody knows.
const double kNothingSoFast = 240.0;
// The recorder looks around in turn, so someone there all along may be found a little into the recording:
// a person found in its first second stood where it was found from the start (the people of a street
// popped in 0.67 s into its film, 2026-12-16). Not a vehicle: one going at speed would stand, then leap.
const double kFoundLate = 1.0;

namespace {

// Whether another vehicle of the person's was seen for long enough to come into the film.
bool HasADrive(const RecordedCar& car) { return car.samples.size() >= 2; }

// Whether what was first seen at `seconds` counts as there from the recording's start, `zero` on the same clock, but was not seen at it.
bool SeenALittleLate(double seconds, double zero) { return seconds - zero > kSameTick && seconds - zero < kFromTheStart; }

// The samples of what counts as there from the recording's start (`zero` on their clock), though the recorder came round to it a
// moment later: with one more at the start, where it came from at the speed it had when it was first seen, or where it `stood`. So a
// take begins with the film and still has everything at its moment. Begun at the start with the first look, all of it came by
// that moment too early to the film's end, two or three metres of a car's way; and a car that waits at its first place would leap.
std::vector<BodySample> SeenFromTheStart(std::vector<BodySample> samples, double zero, bool stood = false) {
  if (samples.size() < 2 || !SeenALittleLate(samples.front().seconds, zero)) return samples;
  BodySample before = samples.front();
  before.seconds = zero;
  const BodySample& seen = samples.front();
  const auto later = std::find_if(samples.begin() + 1, samples.end(), [&](const BodySample& one) { return one.seconds - seen.seconds >= kSpeedOver; });
  const BodySample& next = later == samples.end() ? samples.back() : *later;
  const double took = next.seconds - seen.seconds;
  double way = 0;
  for (size_t i = 0; i < 3; ++i) way = std::hypot(way, static_cast<double>(next.place[i]) - seen.place[i]);
  if (!stood && took > 0 && took <= kOtherMostGap && way < kNothingSoFast * took) {
    const double back = (seen.seconds - zero) / took;
    for (size_t i = 0; i < 3; ++i) before.place[i] = static_cast<float>(seen.place[i] - (static_cast<double>(next.place[i]) - seen.place[i]) * back);
    constexpr double kTurn = 6.283185307179586;
    before.heading = static_cast<float>(seen.heading - std::remainder(static_cast<double>(next.heading) - seen.heading, kTurn) * back);
  }
  samples.insert(samples.begin(), before);
  return samples;
}

// The movement of the person's character from `seconds` on (the clock of Recording::body); none when it has none.
BodyUse MovementFrom(const Recording& recording, double seconds) {
  BodyUse use;
  if (recording.movement.empty() || recording.movement_track < 0) return use;
  use.file = recording.movement;
  use.track = recording.movement_track;
  use.from = static_cast<float>(std::max(0.0, seconds - recording.movement_from));
  return use;
}

// What the person walked of these samples, as a take's keys: none for under kWalkedToTheVehicle (standing
// beside a vehicle and getting in or out is no walk), unless it is `seen` how they moved.
std::vector<BodyKey> WalkedKeys(const std::vector<BodySample>& samples, bool seen) {
  std::vector<BodyKey> keys = KeysOfBody(samples);
  if (seen) return keys;
  float gone = 0;
  for (size_t i = 1; i < keys.size(); ++i) {
    gone += std::hypot(keys[i].place[0] - keys[i - 1].place[0], keys[i].place[2] - keys[i - 1].place[2]);
  }
  if (gone < kWalkedToTheVehicle) keys.clear();
  return keys;
}

// The vehicle drives as in `samples`, from the frame `start`, its doors as in `doors`; no take when they are too few.
Drive DriveOf(const std::vector<BodySample>& samples, const std::vector<DoorSample>& doors, int start, const std::string& name) {
  Drive drive;
  drive.start = start;
  drive.name = name;
  drive.take = KeysOfBody(samples);
  if (drive.take.empty()) return drive;
  const float ends = drive.take.back().seconds;
  // Capture edges before key reduction discards stationary samples.
  bool active = false;
  for (const auto& sample : samples) {
    const float at = static_cast<float>(sample.seconds - samples.front().seconds);
    if (sample.wheels.valid && at >= 0 && at <= ends && (drive.wheels.empty() || at > drive.wheels.back().time)) {
      drive.wheels.push_back(sample.wheels);
      drive.wheels.back().time = at;
    }
    if (at <= ends) AddRotorKey(&drive.rotors, at, sample.rotor);
    if (sample.burnout == active) continue;
    if (at < 0 || at >= ends || (!drive.burnouts.empty() && at <= drive.burnouts.back())) continue;
    drive.burnouts.push_back(at);
    active = sample.burnout;
  }
  if (active) drive.burnouts.push_back(ends);
  drive.doors = KeysOfDoors(doors, samples.front().seconds);
  bool off = false;
  for (const auto& sample : samples) {
    if (sample.engine != off) continue;
    const float at = static_cast<float>(sample.seconds - samples.front().seconds);
    if (at < 0 || at >= ends || (!drive.engine_off.empty() && at <= drive.engine_off.back())) continue;
    drive.engine_off.push_back(at);
    off = !sample.engine;
  }
  if (off) drive.engine_off.push_back(ends);
  // It goes on where nobody saw the vehicle, but for one that ends with the last sample that had it when the next is over
  // `most_gap` later.
  const auto collect_spans = [&](auto pred, std::vector<float>* out, double most_gap = 1e9) {
    bool on = false;
    const BodySample* last = nullptr;
    for (const auto& sample : samples) {
      if (on && last && sample.seconds - last->seconds > most_gap) {
        const float at = static_cast<float>(last->seconds - samples.front().seconds);
        if (at > out->back()) out->push_back(at);
        else out->pop_back();
        on = false;
      }
      last = &sample;
      if (pred(sample) == on) continue;
      const float at = static_cast<float>(sample.seconds - samples.front().seconds);
      if (at < 0 || at >= ends || (!out->empty() && at <= out->back())) continue;
      out->push_back(at);
      on = pred(sample);
    }
    if (on) out->push_back(ends);
  };
  collect_spans([](const BodySample& s) { return s.siren; }, &drive.siren_on);
  collect_spans([](const BodySample& s) { return s.radio; }, &drive.radio_on);
  collect_spans([](const BodySample& s) { return s.horn; }, &drive.horn_on, kOtherMostGap);
  return drive;
}

// ... and its tyres as in `damage`, on the clock of its samples, the first of which is at `zero`.
Drive WithDamage(Drive drive, const RecordedDamage& damage, double zero) {
  if (!drive.take.empty()) drive.tyres = CutTyres(KeysOfTyres(damage.tyres, zero), 0, drive.take.back().seconds);
  if (!drive.take.empty()) drive.windows = CutWindows(KeysOfWindows(damage.windows, zero), 0, drive.take.back().seconds);
  const DamageNote begins = NotedAt({zero, damage.condition, damage.found}, damage.later, zero);
  drive.condition = begins.condition;
  drive.found = begins.found;
  if (!drive.take.empty()) drive.later_damage = CutNotes(damage.later, zero, drive.take.back().seconds);
  return drive;
}

// The frame a vehicle blows up at, whose drive begins at the frame `start` with its sample at `from`: `blown` is on the clock of
// that. In the drive's first frame it is still whole. -1: it did not blow up, or before that.
int BlastFrame(double blown, double from, int start, int fps) {
  if (blown < 0 || blown < from) return -1;
  return start + std::max(1, static_cast<int>(std::lround((blown - from) * fps)));
}

// Drive::blown of a drive whose vehicle blows up at the frame `blast`, -1: it does not.
float BlownAt(const Drive& drive, int blast, int fps) {
  return blast < 0 ? -1.0f : static_cast<float>(blast - drive.start) / static_cast<float>(std::max(1, fps));
}

// Everything of a drive or a walk this many seconds later, and until then where it begins.
void StoodBefore(std::vector<BodyKey>* keys, double seconds) {
  for (BodyKey& key : *keys) key.seconds += static_cast<float>(seconds);
  BodyKey stood = keys->front();
  stood.seconds = 0;
  keys->insert(keys->begin(), stood);
}

// The rotors of one that stood until somebody got in, `from` seconds into its drive: standing before, then as they were
// read, or at full speed.
void RotorsStoodBefore(Drive* drive, double from, int fps) {
  std::vector<RotorKey> keys;
  const float begins = static_cast<float>(from);
  const bool read = !drive->rotors.empty();
  AddRotorKey(&keys, 0, 0);
  AddRotorKey(&keys, static_cast<float>(from - 1.0 / std::max(1, fps)), 0);
  AddRotorKey(&keys, begins, read ? drive->rotors.front().speed : 1.0f);
  for (const RotorKey& key : drive->rotors) AddRotorKey(&keys, key.time + begins, key.speed);
  if (!read) AddRotorKey(&keys, drive->take.back().seconds, 1.0f);
  drive->rotors = std::move(keys);
}

// Takes everyone `goes` says so of off the vehicle's `seat`, each keeping their other rides, in the step under way; adds
// them to `cleared`.
void ClearTheSeat(Document* doc, int vehicle, int seat, const std::function<bool(const Item&)>& goes, std::vector<int>* cleared) {
  std::vector<int> off;
  for (const Item& item : doc->shot().items) {
    if (item.kind != ItemKind::Actor || !goes(item)) continue;
    const std::vector<Ride> rides = RidesOf(item);
    if (std::any_of(rides.begin(), rides.end(), [&](const Ride& ride) { return ride.vehicle == vehicle && ride.seat == seat; })) off.push_back(item.id);
  }
  for (const int id : off) {
    Item* edit = doc->EditItem(id, kLabel, kGesture);
    if (!edit) continue;
    const std::vector<Ride> before = RidesOf(*edit);
    std::vector<Ride> rides = before;
    rides.erase(std::remove_if(rides.begin(), rides.end(), [&](const Ride& ride) { return ride.vehicle == vehicle && ride.seat == seat; }),
                rides.end());
    edit->rides = edit->seat = edit->rides_from = 0;
    edit->rides_until = -1;
    edit->later_rides = rides;
    SettleRides(edit);
    KeepWalksInPlace(edit, before);   // the vehicle may have the new recording's drive by now
    cleared->push_back(id);
  }
}

// Whether a recording put them into the film: who came with one, and who plays the person in one.
bool OfARecording(const Item& item) { return item.passing || item.stands_in; }

// Of those taken off their seats: one of an earlier recording's who is neither on foot nor in a vehicle any more goes out of
// the film, unless the person dressed them or gave them something to do.
void LeaveOut(Document* doc, const std::vector<int>& cleared) {
  for (const int id : cleared) {
    const Item* item = ItemOf(doc->shot(), id, ItemKind::Actor);
    if (item && OfARecording(*item) && !item->custom && item->walks.empty() && item->clips.empty() && item->pose.empty() && RidesOf(*item).empty()) doc->RemoveItem(id, kLabel, kGesture);
  }
}

// And the bodies of a lead that are left of the recording this one is in place of (core/lead_bodies.h).
void LeaveOldLeadsOut(Document* doc, const std::vector<int>& company, int person, const std::vector<int>& made, std::vector<int>* cleared) {
  for (const int id : LeadsLeftOver(doc->shot(), company, person, made)) {
    doc->RemoveItem(id, kLabel, kGesture);
    cleared->push_back(id);
  }
}

// The recordings an item plays in this shot, by the names of its takes: a vehicle's drives; an actor's walks, and the
// drives of the vehicles it rides in.
std::vector<std::string> RecordingsOf(const Shot& shot, int id) {
  std::vector<std::string> names;
  const auto drives_of = [&](const Item& vehicle) {
    for (const Drive& drive : vehicle.drives) {
      if (!drive.take.empty() && !drive.name.empty()) names.push_back(drive.name);
    }
  };
  for (const Item& item : shot.items) {
    if (item.id != id) continue;
    if (item.kind == ItemKind::Vehicle) drives_of(item);
    if (item.kind != ItemKind::Actor) continue;
    for (const Walk& walk : item.walks) {
      if (!walk.take.empty() && !walk.name.empty()) names.push_back(walk.name);
    }
    for (const Ride& ride : RidesOf(item)) {
      if (const Item* vehicle = ItemOf(shot, ride.vehicle, ItemKind::Vehicle)) drives_of(*vehicle);
    }
  }
  return names;
}

// Those of the people of earlier recordings whose recording ends with this one, as it is made again with the actor and
// the vehicles `again`: who played the person and who went with them then can be the same ones now. A vehicle that only came by
// in a recording is not what it was of; and one somebody still walks who has none of `again` is not over.
std::vector<int> CompanyOf(const Shot& shot, const std::vector<int>& again) {
  const auto one_of_them = [&again](int id) { return std::find(again.begin(), again.end(), id) != again.end(); };
  std::vector<std::string> over;
  for (const int id : again) {
    const Item* vehicle = ItemOf(shot, id, ItemKind::Vehicle);
    if (vehicle && vehicle->passing) continue;
    const std::vector<std::string> names = RecordingsOf(shot, id);
    over.insert(over.end(), names.begin(), names.end());
  }
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Actor || item.passing || one_of_them(item.id)) continue;
    const std::vector<Ride> rides = RidesOf(item);
    if (std::any_of(rides.begin(), rides.end(), [&](const Ride& ride) { return one_of_them(ride.vehicle); })) continue;
    for (const Walk& walk : item.walks) {
      if (!walk.take.empty()) over.erase(std::remove(over.begin(), over.end(), walk.name), over.end());
    }
  }
  std::vector<int> company;
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Actor || !OfARecording(item) || item.custom || one_of_them(item.id)) continue;
    const std::vector<std::string> names = RecordingsOf(shot, item.id);
    if (std::any_of(names.begin(), names.end(), [&](const std::string& name) { return std::find(over.begin(), over.end(), name) != over.end(); })) {
      company.push_back(item.id);
    }
  }
  return company;
}

// The one of `company` who has this model and played the person; else one who went with them. 0: none.
int WhoWasIt(const Shot& shot, const std::vector<int>& company, const std::string& kit) {
  int found = 0;
  for (const int id : company) {
    const Item* they = ItemOf(shot, id, ItemKind::Actor);
    if (they && they->kit == kit && (found == 0 || they->stands_in)) found = id;
  }
  return found;
}

// What is left of a ride where another actor has that seat already: up to the frame the other one is on it from, or from
// the one it is free again at. False when nothing is.
bool FreeOf(const Shot& shot, int actor, Ride* ride) {
  for (const Item& other : shot.items) {
    if (other.kind != ItemKind::Actor || other.id == actor) continue;
    for (const Ride& has : RidesOf(other)) {
      if (!SameSeatAtOnce(has, *ride)) continue;
      if (ride->from < has.from) {
        ride->until = has.from;
      } else if (has.until >= 0 && (ride->until < 0 || has.until < ride->until)) {
        ride->from = has.until;
      } else {
        return false;
      }
    }
  }
  return true;
}

// Puts the vehicle `item` (0: a new one of `kit`, named `title`) where `drive`, a take, began, with that as its only
// drive, in the step under way. It blows up at the frame `blast` (-1: it does not), and no more when an earlier recording had it
// do so. `away`: when the game had it not, of a new one: the film's own is there all along. Its item, or 0 when there is too little of it.
int PutRecordedVehicle(Document* doc, int item, const std::string& kit, const std::string& title, const std::string& version,
                       const std::vector<VehiclePart>& parts, Drive drive, int blast, std::vector<Away> away = {}) {
  if (drive.take.size() < 2) return 0;
  drive.blown = BlownAt(drive, blast, doc->film().fps);
  if (!ItemOf(doc->shot(), item, ItemKind::Vehicle)) {
    item = doc->AddItem(ItemKind::Vehicle, title.empty() ? std::string("Vehicle") : title, kGesture, false);
    if (Item* made = doc->EditItem(item, kLabel, kGesture)) {
      made->kit = kit;
      made->detail = version;
    }
  } else {
    away.clear();
  }
  if (Item* vehicle = doc->EditItem(item, kLabel, kGesture)) {
    // It stands where the drive began: a take is played from where its vehicle stands.
    for (int i = 0; i < 3; ++i) vehicle->position[i] = drive.take.front().place[static_cast<size_t>(i)];
    vehicle->heading = drive.take.front().heading * kDegrees;
    vehicle->hidden = false;
    vehicle->passing = false;   // though it came into the film as one that only passed by
    vehicle->away = std::move(away);
    vehicle->engine = true;
    if (vehicle->parts.empty()) vehicle->parts = parts;   // the film's own keeps its look: it knows more of it than the game says
    vehicle->burnout_start = -1;
    // One set by hand on a vehicle without a recording stays, unless the recording has its own.
    const bool recorded = std::any_of(vehicle->drives.begin(), vehicle->drives.end(), [](const Drive& had) { return !had.take.empty(); });
    if (recorded || blast >= 0) vehicle->cues.clear();
    if (blast >= 0) vehicle->cues.push_back({blast, VehicleCueKind::Explode});
    vehicle->drives.clear();
    vehicle->drives.push_back(std::move(drive));
  }
  return item;
}

// The look somebody was seen in, for an actor nobody chose one for: it goes before that of an earlier recording, and before one
// the film found for want of it. A C Actor keeps its person.
void WearSeenLook(Item* actor, int outfit) {
  if (!actor->custom && !LookChosen(*actor) && outfit > 0) GiveLook(actor, outfit);
}
// And that of the person's character: the one the World page had put them in goes before every other.
void WearOwnLook(Item* actor, const Recording& recording) {
  if (!actor->custom && recording.outfit > 0) GiveLook(actor, recording.outfit);
  else WearSeenLook(actor, recording.seen_outfit);
}

// The clothes of a recording, over the look the actor has. A C Actor keeps its own; with nothing read, so does anybody.
void WearRecorded(Item* actor, const std::vector<DressPiece>& dress, const std::vector<DressPart>& parts) {
  if (actor->custom || dress.empty()) return;
  actor->dress = dress;
  actor->dress_parts = parts;
  actor->undress.clear();   // of the look under them, which is not known yet: the host finds what sticks out
}

// The way the person went, on the recorder's clock. A vehicle has some from before they got in and after they got out too: those are not
// theirs.
std::vector<BodySample> Went(const Recording& recording) {
  std::vector<BodySample> way = recording.body;
  const auto ride = [&](int car, const std::vector<BodySample>& samples) {
    std::vector<double> sat;
    for (const RecordedSeat& seat : recording.seats) {
      if (seat.car == car) sat.push_back(seat.seconds);
    }
    std::sort(sat.begin(), sat.end());
    for (const BodySample& sample : samples) {
      const auto tick = std::lower_bound(sat.begin(), sat.end(), sample.seconds - kSameTick);
      if ((recording.seats.empty() && !recording.seats_known) || (tick != sat.end() && *tick <= sample.seconds + kSameTick)) way.push_back(sample);
    }
  };
  ride(-1, recording.car);
  for (size_t i = 0; i < recording.other_cars.size(); ++i) ride(static_cast<int>(i), recording.other_cars[i].samples);
  return way;
}
double BeganAt(const std::vector<BodySample>& went) {
  double began = went.empty() ? 0 : went.front().seconds;
  for (const BodySample& sample : went) began = std::min(began, sample.seconds);
  return began;
}
// The same, its seconds from the recording's start as those of the views and of the others are.
std::vector<BodySample> WayOf(const Recording& recording) {
  std::vector<BodySample> way = Went(recording);
  const double began = BeganAt(way);
  for (BodySample& sample : way) sample.seconds -= began;
  return way;
}

// The vehicles around that one of the person's ran into, or that of somebody who goes with them (core/ran_into.h). `own`: WhoComesIn.
std::vector<RanInto> HitsOf(const Recording& recording, const std::vector<int>& own) {
  std::vector<RanInto> hits;
  const auto look = [&](const std::vector<BodySample>& way, const std::string& kit, int key) {
    const std::vector<Knock> knocks = KnocksOf(way);
    if (knocks.empty()) return;
    const float half = VehicleSizeOf(kit).length / 2;
    for (const OtherTrack& track : recording.others) {
      if (!track.vehicle || track.key < 0 || track.key == key || std::find(own.begin(), own.end(), track.key) != own.end()) continue;
      if (std::any_of(hits.begin(), hits.end(), [&](const RanInto& hit) { return hit.key == track.key; })) continue;
      // What it did around those moments alone: a long recording has hundreds of them.
      std::vector<BodySample> then;
      size_t knock = 0;
      for (const OtherSample& sample : track.samples) {
        while (knock < knocks.size() && sample.body.seconds > knocks[knock].until + 2 * kShovedWithin) ++knock;
        if (knock == knocks.size()) break;
        if (sample.body.seconds < knocks[knock].from - 2 * kShovedWithin) continue;
        if (then.empty() || sample.body.seconds > then.back().seconds) then.push_back(sample.body);
      }
      const double at = HitAt(way, knocks, then, half + VehicleSizeOf(track.kit).length / 2 + kTouching);
      if (at >= 0) hits.push_back({track.key, at});
    }
  };
  const double began = BeganAt(Went(recording));
  const auto look_own = [&](std::vector<BodySample> way, const std::string& kit, int key) {
    for (BodySample& sample : way) sample.seconds -= began;
    look(way, kit, key);
  };
  look_own(recording.car, recording.car_kit, recording.car_key);
  for (const RecordedCar& car : recording.other_cars) look_own(car.samples, car.kit, car.key);
  std::set<int> theirs;   // what those who go with them were in
  for (const OtherTrack& track : recording.others) {
    if (track.vehicle || !track.with) continue;
    for (const OtherSample& sample : track.samples) {
      if (sample.seated && sample.car >= 0) theirs.insert(sample.car);
    }
  }
  for (const OtherTrack& track : recording.others) {
    if (!track.vehicle || !(track.with || theirs.count(track.key) != 0) || std::find(own.begin(), own.end(), track.key) != own.end()) continue;
    std::vector<BodySample> way;
    for (const OtherSample& sample : track.samples) {
      if (way.empty() || sample.body.seconds > way.back().seconds) way.push_back(sample.body);
    }
    look(way, track.kit, track.key);
  }
  return hits;
}

// Whom the film takes of a recording's `others`: asked here alone, for AddOthers, who makes them, and for PeopleForTheFilm, who
// says so before. `own`: the keys of the person's vehicles the film has. `again`: as PeopleForTheFilm has it.
std::vector<KeptOther> WhoComesIn(const Recording& recording, const Shot& shot, const std::vector<int>& own, const std::vector<int>& again,
                                  KeptCount* count = nullptr) {
  const int passing = static_cast<int>(std::count_if(shot.items.begin(), shot.items.end(), [&](const Item& item) {
    return item.passing && std::find(again.begin(), again.end(), item.id) == again.end();
  }));
  return KeptOthers(recording.others, WhereItWasSeen(WayOf(recording), recording.views), recording.gun, own,
                    RoomBeside(passing, recording.budget), count, HitsOf(recording, own));
}

// The people and the traffic around the person (Recording::others) as items of the shot, in the step under
// way: each in the scene only while it was there (Item::passing), its takes named for the recording.
// `person`: the actor who plays the person; `company`: who went with them in the recording this one is made in place of
// (CompanyOf). `cars`: the vehicles the person was in, the key of each (OtherSample::car) and its item. `made` gets the
// items, `by_key` each with its OtherTrack::key, `cleared` those taken off their seats (ClearTheSeat), and `count` how many
// were kept and why the rest were not. `wipes`: WipesOf the recording.
void AddOthers(Document* doc, const Recording& recording, const std::string& name, int fps, int person, const std::vector<int>& company,
               const std::vector<std::pair<int, int>>& cars, std::vector<int>* cleared, std::vector<int>* made,
               std::vector<std::pair<int, int>>* by_key, KeptCount* count, const std::vector<Wipe>& wipes) {
  if (recording.others.empty()) return;
  std::vector<int> own;
  for (const auto& [key, item] : cars) {
    if (key >= 0 && item != 0) own.push_back(key);
  }
  std::vector<std::pair<int, int>> vehicles = cars;
  std::vector<KeptOther> kept_others = WhoComesIn(recording, doc->shot(), own, {}, count);
  const std::vector<BodySample> way = WayOf(recording);
  // The person, or the picture where that was elsewhere (WhoComesIn asks by the same).
  const std::vector<BodySample> path = WhereItWasSeen(way, recording.views);
  StandOn(&kept_others, way, recording.seconds, wipes);   // where they were, not the picture
  // Whoever is in this recording is counted with it.
  std::vector<int> of_this = company;
  of_this.push_back(person);
  PeopleStandOn(&kept_others, recording.others, way, path, recording.seconds, UpInTheFilm(doc->shot(), of_this, recording.seconds, fps), wipes);
  std::vector<int> items(kept_others.size(), 0);   // of each of them
  const auto frame_at = [&](double seconds) { return static_cast<int>(std::lround(seconds * fps)); };
  const auto starts = [&](double from) { return from < kFromTheStart ? 0 : frame_at(from); };
  const auto is_at_the_wheel = [&](int vehicle) {
    return std::any_of(kept_others.begin(), kept_others.end(), [&](const KeptOther& kept) {
      return std::any_of(kept.way.parts.begin(), kept.way.parts.end(),
                         [&](const PersonPart& part) { return part.car >= 0 && part.car == vehicle && part.seat == 0; });
    });
  };

  for (size_t n = 0; n < kept_others.size(); ++n) {
    const KeptOther& kept = kept_others[n];
    const OtherTrack& track = *kept.track;
    // How it was when it was first seen is known of its first sample alone: a later piece of its way begins where it begins.
    const bool stood = track.vehicle && track.stood && kept.part.front().seconds <= track.samples.front().body.seconds + kSameTick;
    const std::vector<BodySample> part = SeenFromTheStart(track.vehicle ? kept.part : kept.way.parts.front().samples, 0, stood);
    const BodySample& first = part.front();
    Drive drive;
    int blast = -1;
    if (track.vehicle) {
      const double from = first.seconds, seen = kept.part.front().seconds, until = kept.part.back().seconds;
      const bool at_the_end = track.blown > until - kSeenToGoUp && track.blown <= until + kFromTheStart;
      const double blown = at_the_end ? std::max(seen, until - kSeenToGoUp) : track.blown;
      blast = blown < seen ? -1 : BlastFrame(blown, from, starts(from), fps);
      drive = WithDamage(DriveOf(part, track.doors, starts(from), name), track.damage, from);
      if (stood && from >= kFromTheStart && !drive.take.empty()) {
        for (TyreKey& key : drive.tyres) key.time += static_cast<float>(from);
        for (WindowKey& key : drive.windows) key.time += static_cast<float>(from);
        for (DamageNote& note : drive.later_damage) note.seconds += from;
        StoodBefore(&drive.take, from);
        for (WheelSample& wheels : drive.wheels) wheels.time += static_cast<float>(from);
        if (TurnsRotors(track.kit)) RotorsStoodBefore(&drive, from, fps);
        for (float& at : drive.burnouts) at += static_cast<float>(from);
        for (DoorKey& key : drive.doors) key.time += static_cast<float>(from);
        const bool off_before = !drive.engine_off.empty() && drive.engine_off.front() <= 0;
        for (float& at : drive.engine_off) at += static_cast<float>(from);
        if (off_before) drive.engine_off.front() = 0;
        for (float& at : drive.siren_on) at += static_cast<float>(from);
        for (float& at : drive.radio_on) at += static_cast<float>(from);
        for (float& at : drive.horn_on) at += static_cast<float>(from);
        drive.start = 0;
      }
      // One of the film's own that the other lead drove: it is that one, with this drive.
      if (ItemOf(doc->shot(), track.item, ItemKind::Vehicle)) {
        const int same = PutRecordedVehicle(doc, track.item, track.kit, track.name, track.detail, track.parts, drive, blast);
        if (same && track.key >= 0) {
          by_key->push_back({track.key, same});
          vehicles.push_back({track.key, same});
        }
        continue;
      }
    }
    // Who goes with the person again is the one they were.
    int id = 0;
    for (const int had : company) {
      const Item* they = ItemOf(doc->shot(), had, ItemKind::Actor);
      if (id == 0 && !track.vehicle && track.with && had != person && they && they->kit == track.kit &&
          std::find(made->begin(), made->end(), had) == made->end()) {
        id = had;
      }
    }
    const bool again = id != 0;
    if (!again) {
      id = doc->AddItem(track.vehicle ? ItemKind::Vehicle : ItemKind::Actor,
                        track.name.empty() ? std::string(track.vehicle ? "Vehicle" : "Actor") : track.name, kGesture, false);
    }
    Item* item = doc->EditItem(id, kLabel, kGesture);
    if (!item) continue;
    if (again) {
      item->hidden = false;
      item->stands_in = false;
      item->walks.clear();
      item->rides = item->seat = item->rides_from = 0;
      item->rides_until = -1;
      item->later_rides.clear();
      item->away.clear();
      item->seat_body = {};
      item->seat_body_at = 0;
      item->perch = 0;
      item->perch_spot.clear();
      item->gun = {};
      item->dies_at = -1;
      item->killed_by = 0;
    }
    items[n] = id;
    item->kit = track.kit;
    item->detail = track.detail;
    for (int i = 0; i < 3; ++i) item->position[i] = first.place[static_cast<size_t>(i)];
    item->heading = first.heading * kDegrees;
    item->passing = true;
    made->push_back(id);
    if (track.key >= 0) by_key->push_back({track.key, id});
    if (!track.vehicle) {
      item->marked = true;
      item->faced = true;
      WearSeenLook(item, track.outfit);
      WearRecorded(item, track.dress, track.dress_parts);
      WearChanges(item, track.dress_sets, track.dress_at, fps, kFromTheStart, recording.seconds);
      continue;
    }
    if (track.key >= 0) vehicles.push_back({track.key, id});
    item->engine = true;
    item->parts = track.parts;
    // One that somebody who goes with the person is in is there all along, as the person's own is, but while the game had it not. And
    // one of another try that somebody got into did not stand there in the try before.
    if (kept.with) item->passing = false;
    if (kept.with) item->away = WhenItWasNot(track.there, kept.part, wipes, recording.seconds, fps);
    else if (const int since = starts(NewSince(wipes, kept.part.front().seconds)); drive.start < since) item->away = {{0, since}};
    // A passer-by that has left the scene by then never blows up in it.
    if (item->passing && track.blown > kept.part.back().seconds + kFromTheStart) blast = -1;
    if (blast >= 0) item->cues.push_back({blast, VehicleCueKind::Explode});
    drive.blown = BlownAt(drive, blast, fps);
    if (!drive.take.empty()) item->drives.push_back(std::move(drive));
    if (track.driver_kit.empty() || is_at_the_wheel(track.key)) continue;
    // Nobody was seen on its driver's seat, only what model they are: they ride it all along, there while it is.
    const int driver = doc->AddItem(ItemKind::Actor, track.driver_name.empty() ? std::string("Driver") : track.driver_name, kGesture, false);
    if (Item* edit = doc->EditItem(driver, kLabel, kGesture)) {
      edit->kit = track.driver_kit;
      edit->detail = track.driver_detail;
      WearSeenLook(edit, track.driver_outfit);
      for (int i = 0; i < 3; ++i) edit->position[i] = first.place[static_cast<size_t>(i)];
      edit->heading = first.heading * kDegrees;
      edit->marked = true;
      edit->faced = true;
      edit->passing = true;
      edit->rides = id;
      edit->seat = 0;
      edit->rides_from = 0;
      edit->rides_until = -1;
      edit->dies_at = blast;
      made->push_back(driver);
    }
  }

  // Then the people's walks and rides: the vehicles are all there now.
  const auto item_of = [&](int key) {
    for (const auto& [its, item] : vehicles) {
      if (its == key) return item;
    }
    return 0;
  };
  // Their seats are theirs: whoever an earlier recording left there is off them, and whoever has the wheel of a vehicle this
  // recording drove. One seated by hand on another seat rode along.
  const auto of_this_one = [&](int id) { return id == person || std::find(made->begin(), made->end(), id) != made->end(); };
  for (size_t n = 0; n < kept_others.size(); ++n) {
    if (kept_others[n].track->vehicle || items[n] == 0) continue;
    for (const PersonPart& part : kept_others[n].way.parts) {
      const int vehicle = part.car >= 0 ? item_of(part.car) : 0;
      if (vehicle == 0) continue;
      ClearTheSeat(doc, vehicle, part.seat, [&](const Item& other) { return !of_this_one(other.id) && (OfARecording(other) || part.seat == 0); }, cleared);
    }
  }
  // Every time one of them was on a seat. The game makes some of its people again, who are somebody else to the recorder: one
  // has the seat up to the next. Read on it while another had it before and after that, they were not.
  struct Sat {
    size_t who = 0;
    int car = -1;
    int seat = 0;
    double from = 0, until = 0;
    bool found = false;   // never seen before it
    bool stays = false;   // nor after it, and the game did not take them out of it
  };
  std::vector<Sat> read, sat;
  for (size_t n = 0; n < kept_others.size(); ++n) {
    if (items[n] == 0) continue;
    const PersonWay& theirs = kept_others[n].way;
    for (const PersonPart& part : theirs.parts) {
      if (part.car < 0) continue;
      const bool found = part.from() - kept_others[n].track->samples.front().body.seconds < kTakenWithin;
      const bool stays = &part == &theirs.parts.back() && theirs.taken < 0;
      read.push_back({n, part.car, part.seat, part.from(), part.samples.back().seconds, found, stays});
    }
  }
  std::copy_if(read.begin(), read.end(), std::back_inserter(sat), [&](const Sat& one) {
    return std::none_of(read.begin(), read.end(), [&](const Sat& other) {
      if (other.who == one.who || other.car != one.car || other.seat != one.seat) return false;
      if (other.from > one.from || other.until < one.until) return false;
      return other.from < one.from || other.until > one.until || other.who < one.who;
    });
  });
  const Item* plays_them = ItemOf(doc->shot(), person, ItemKind::Actor);
  const std::vector<Ride> persons = plays_them ? RidesOf(*plays_them) : std::vector<Ride>();
  std::vector<int> nowhere;
  for (size_t n = 0; n < kept_others.size(); ++n) {
    const KeptOther& kept = kept_others[n];
    const OtherTrack& track = *kept.track;
    if (track.vehicle || items[n] == 0) continue;
    const std::vector<PersonPart>& parts = kept.way.parts;
    // Whether they were seen anywhere but in `car` between two moments, both left out.
    const auto elsewhere = [&](int car, double after, double before) {
      return std::any_of(track.samples.begin(), track.samples.end(), [&](const OtherSample& sample) {
        return sample.body.seconds > after && sample.body.seconds < before && (!sample.seated || (sample.car >= 0 && sample.car != car));
      });
    };
    const bool moves = !recording.movement.empty() && track.movement >= 0;
    const auto movement_at = [&](double seconds) {
      BodyUse use;
      use.file = recording.movement;
      use.track = track.movement;
      use.from = static_cast<float>(std::max(0.0, seconds + track.movement_from));
      return use;
    };
    // Of one who goes with the person, but for the other lead: when others of those were in a vehicle (core/companions.h). One made
    // again on the same seat is no other.
    const bool companion = track.with && track.died < 0 && track.kit != kLuciaModel && track.kit != kJasonModel;
    const auto aboard = [&](const PersonPart& part, int vehicle) {
      std::vector<Aboard> others;
      for (const Ride& one : persons) {
        if (one.vehicle != vehicle) continue;
        others.push_back({static_cast<double>(one.from) / fps, one.until < 0 ? recording.seconds : static_cast<double>(one.until) / fps});
      }
      for (const Sat& one : sat) {
        const KeptOther& other = kept_others[one.who];
        if (one.car != part.car || one.who == n || !other.with || (one.seat == part.seat && other.track->kit == track.kit)) continue;
        others.push_back({one.from, one.until});
      }
      return others;
    };
    // Whether nobody saw them for a while before a part. Whom the game put elsewhere from one tick to the next was not gone.
    const auto gone_before = [&](size_t i) {
      return parts[i].after_gone && parts[i].from() - parts[i - 1].samples.back().seconds > kOtherMostGap;
    };
    std::vector<Walk> walks;
    std::vector<Ride> rides;
    int starts_at = 0;   // the frame the first of it all begins
    for (size_t i = 0; i < parts.size(); ++i) {
      const PersonPart& part = parts[i];
      const bool last = i + 1 == parts.size();
      const bool goes_on = !last && !parts[i + 1].after_gone;
      const bool gone_after = !last && gone_before(i + 1);
      double from = part.from();
      // The film's first pictures have the first of it that is in the film; what comes after that begins at its own moment.
      const auto begins = [&](double at) { return walks.empty() && rides.empty() ? starts(at) : frame_at(at); };
      if (part.car >= 0) {
        const double left = part.samples.back().seconds;
        const bool taken = last && kept.way.taken >= 0;
        const int out = taken ? starts(kept.way.taken) : 0;
        Ride ride;
        ride.vehicle = item_of(part.car);
        ride.seat = part.seat;
        if (i == 0) starts_at = starts(from);
        const int sits_from = begins(from);
        // Last seen on it, they stay until they are seen again, or until somebody else has it.
        const bool unseen = last || (!goes_on && !elsewhere(part.car, left + kSameTick, parts[i + 1].from() - kSameTick));
        ride.until = last ? -1 : frame_at(!gone_after || unseen ? parts[i + 1].from() : left);
        const auto up_to = [&](int frame) {
          if (ride.until < 0 || frame < ride.until) ride.until = frame;
        };
        if (last && track.until >= 0) up_to(starts(track.until));
        bool theirs = false, had = track.since >= 0;   // whether they were on it, and whether somebody else was before, or another body of theirs
        bool beside = false;   // whether the person, or who goes with them, was in it already when the game took them out of it
        int again = -1;        // the frame of one found on it later: them, made again
        for (const Sat& one : sat) {
          if (one.car != part.car) continue;
          const bool on_it = one.seat == part.seat;
          if (one.who == n) {
            theirs = theirs || (on_it && one.from == from);
            continue;
          }
          had = had || (on_it && one.from < from);
          if (unseen && on_it && one.from > from) {
            up_to(starts(one.from));
            if (one.found && (again < 0 || starts(one.from) < again)) again = starts(one.from);
          }
          // Whom the game took out of it is not beside the person who has it later, or who goes with them, nor beside one who
          // walked up to its wheel.
          const bool with = kept_others[one.who].with;
          if (!taken || (!with && (one.found || one.seat != 0))) continue;
          if (one.from > left) up_to(starts(one.from));
          else beside = beside || (with && (one.stays || one.until > kept.way.taken + kTakenWithin));
        }
        for (const Ride& one : persons) {
          if (one.vehicle != ride.vehicle) continue;
          had = had || (one.seat == ride.seat && one.from < starts(from));
          if (!taken) continue;
          if (one.from >= out) up_to(one.from);
          else beside = beside || one.until < 0 || one.until > out;
        }
        // In it all the same while it drove on out of sight, up to the one made again; in one that stood empty from then on, or
        // with the person in it, they are not.
        const bool made_again = again >= 0 && again == ride.until;
        if (taken && beside && !(made_again && again - out <= kOtherMostGap * fps)) up_to(out);
        const Item* in = taken && !beside && !made_again ? ItemOf(doc->shot(), ride.vehicle, ItemKind::Vehicle) : nullptr;
        if (in && (ride.until < 0 || ride.until > out)) ride.until = DroveUntil(*in, out, ride.until, fps);
        if (!theirs) continue;
        const std::vector<Aboard> others = companion ? aboard(part, ride.vehicle) : std::vector<Aboard>();
        // Out of a vehicle that goes on without them, but for one who has the seat again at once: a cut made them anew.
        if (last && !taken && GoesOnWithout(left, others) && (again < 0 || again - starts(left) > kFoundLate * fps)) up_to(starts(left));
        // Found on the seat, they came with the vehicle, unless somebody had it before them or they were elsewhere then.
        ride.from = i == 0 && !had && !elsewhere(part.car, -1, from - kOtherMostGap) ? 0 : sits_from;
        const Item* its = companion && ride.from == 0 ? ItemOf(doc->shot(), ride.vehicle, ItemKind::Vehicle) : nullptr;
        if (its && !its->drives.empty()) {
          const bool gets_in = std::any_of(persons.begin(), persons.end(), [&](const Ride& one) {
            return one.vehicle == ride.vehicle && std::fabs(static_cast<double>(one.from) / fps - from) <= kFoundLate;
          });
          const bool waited = from >= kFoundLate && WaitedInIt(part.samples, gets_in, way, kFoundLate);
          ride.from = starts(OnTheSeatFrom(from, static_cast<double>(its->drives.front().start) / fps, others, kFoundLate, waited));
        }
        if (ride.vehicle == 0 || (ride.until >= 0 && ride.until <= ride.from) || !FreeOf(doc->shot(), items[n], &ride)) continue;
        if (!rides.empty() && (rides.back().until < 0 || rides.back().until > ride.from)) continue;
        rides.push_back(ride);
        continue;
      }
      // A body that moves as recorded holds its first pose for that moment (core/body_play.h kBodyHolds).
      std::vector<BodySample> samples = begins(from) == 0 ? SeenFromTheStart(part.samples, 0) : part.samples;
      from = samples.front().seconds;
      const bool stood = i == 0 && from >= kFromTheStart && from < kFoundLate && track.since < 0;
      // Up to the next of it, or, seen until the recording was over, to its end; who was gone before the next, to where
      // they went. Put elsewhere from one tick to the next they were not gone: up to the very frame the next begins at, and no
      // further, or they would be at the old place for one more.
      double until = last ? (recording.seconds - samples.back().seconds <= kFromTheStart ? recording.seconds : 0.0) : goes_on ? parts[i + 1].from() : 0.0;
      // So is a body of a lead up to the next one of them.
      const double then = !last ? parts[i + 1].from() : until > 0 ? -1.0 : track.until;
      if (!goes_on && then >= 0 && then - samples.back().seconds <= kOtherMostGap) {
        constexpr double kJustBefore = 0.001;   // seconds
        const int next = frame_at(then);
        until = stood ? static_cast<double>(next) / fps - kJustBefore : from + static_cast<double>(next - begins(from)) / fps - kJustBefore;
        while (samples.size() > 2 && samples.back().seconds > until) samples.pop_back();
      }
      if (until > samples.back().seconds + kSameTick) {
        BodySample stands = samples.back();
        stands.seconds = until;
        stands.jumping = stands.climbing = false;
        samples.push_back(stands);
      }
      const bool with_body = moves && !kept.way.lost;
      std::vector<BodyKey> keys = KeysOfBody(with_body ? samples : WithoutFarSteps(samples));
      if (keys.size() < 2) continue;
      std::vector<float> jumps = JumpsOfBody(samples);
      std::vector<ChuteKey> chute = ChuteOfBody(samples);
      std::vector<WalkClimb> climbs = track.with ? ClimbsOfBody(samples) : std::vector<WalkClimb>();
      if (stood) {
        StoodBefore(&keys, from);
        for (float& at : jumps) at += static_cast<float>(from);
        for (ChuteKey& key : chute) key.at += static_cast<float>(from);
        for (WalkClimb& climb : climbs) {
          climb.from += static_cast<float>(from);
          climb.until += static_cast<float>(from);
        }
        from = 0;
      }
      Walk walk;
      walk.start = begins(from);
      if (i == 0) starts_at = walk.start;
      walk.name = name;
      walk.take = std::move(keys);
      walk.jumps = std::move(jumps);
      walk.chute = std::move(chute);
      walk.climbs = std::move(climbs);
      if (with_body) {
        walk.body = movement_at(from);
        if (part.seen_from >= 0) walk.body.held_until = movement_at(part.seen_from).from;
        if (part.seen_until >= 0) walk.body.held_from = movement_at(part.seen_until).from;
      }
      // Only the first of it begins at the mark: the others where they were seen then.
      if (i > 0) {
        const Item& they = *ItemOf(doc->shot(), items[n], ItemKind::Actor);
        SetApart(&walk, MarkOf(they), MarkHeading(they), walk.take.front().place, walk.take.front().heading);
      }
      walks.push_back(std::move(walk));
    }
    Item* item = doc->EditItem(items[n], kLabel, kGesture);
    if (!item) continue;
    item->walks = std::move(walks);
    if (!rides.empty()) {
      item->later_rides = rides;
      if (moves) {
        item->seat_body = movement_at(static_cast<double>(rides.front().from) / fps);
        item->seat_body_at = rides.front().from;
      }
      SettleRides(item);
    }
    // Nor is one body of a lead there in the very frame the next one comes, where a walk would have them still.
    if (track.until >= 0 && parts.back().car < 0) NobodySaw(item, starts(track.until), kMostFilmFrames);
    // The walks of who was on foot alone say when they were there. Who rode, or lies there dead, is there between their takes too, but
    // while nobody saw them.
    for (size_t i = 1; i < parts.size() && (!rides.empty() || track.died >= 0); ++i) {
      if (gone_before(i)) NobodySaw(item, starts(parts[i - 1].samples.back().seconds), starts(parts[i].from()));
    }
    // Nor does one who died lie there once the game has cleared the scene of them, or has taken them alone.
    const double lay_until = track.died >= 0 ? LayUntil(track, wipes, recording.seconds) : -1;
    if (lay_until >= 0) NobodySaw(item, starts(lay_until), kMostFilmFrames);
    // One who died in the recording dies at the frame they fell, and lies there or stays on their seat.
    if (track.died >= 0) item->dies_at = std::max(starts_at, static_cast<int>(std::lround(FellAt(track.samples, track.gun, track.died) * fps)));
    if (IsNowhere(*item)) nowhere.push_back(items[n]);
  }
  // Somebody else had their seat all the time they were there.
  LeaveOut(doc, nowhere);
  for (const int id : nowhere) {
    if (ItemOf(doc->shot(), id, ItemKind::Actor)) continue;
    const auto theirs = [&](const std::pair<int, int>& one) { return one.second == id; };
    made->erase(std::remove(made->begin(), made->end(), id), made->end());
    by_key->erase(std::remove_if(by_key->begin(), by_key->end(), theirs), by_key->end());
    if (!count) continue;
    --count->people;
    ++count->twice_people;
  }
  for (size_t i = 0; count && i < count->story.size(); ++i) {
    LeftOut& one = count->story[i];
    const bool has = one.key < 0 || std::any_of(by_key->begin(), by_key->end(), [&](const std::pair<int, int>& its) { return its.first == one.key; });
    if (one.why == LeftOutFor::kInTheFilm && !has) one.why = LeftOutFor::kSeat;
  }
}

}  // namespace

std::vector<size_t> PeopleForTheFilm(const Recording& recording, const Shot& shot, const std::vector<int>& again) {
  std::vector<int> own;   // the vehicles AddRecordedDrive is going to make
  if (IsRecordedDrive(recording)) {
    own.push_back(recording.car_key);
    for (const RecordedCar& car : recording.other_cars) {
      if (HasADrive(car)) own.push_back(car.key);
    }
    own.erase(std::remove_if(own.begin(), own.end(), [](int key) { return key < 0; }), own.end());
  }
  std::vector<size_t> out;
  for (const KeptOther& kept : WhoComesIn(recording, shot, own, again)) {
    if (!kept.track->vehicle) out.push_back(static_cast<size_t>(kept.track - recording.others.data()));
  }
  return out;
}

std::vector<RecordedRide> RecordedRides(const Recording& recording) {
  std::vector<RecordedSeat> ticks = recording.seats;
  if (ticks.empty() && !recording.seats_known) {
    for (const BodySample& sample : recording.car) ticks.push_back({sample.seconds, -1, 0});
    for (size_t c = 0; c < recording.other_cars.size(); ++c) {
      for (const BodySample& sample : recording.other_cars[c].samples) ticks.push_back({sample.seconds, static_cast<int>(c), 0});
    }
  }
  std::stable_sort(ticks.begin(), ticks.end(), [](const RecordedSeat& a, const RecordedSeat& b) { return a.seconds < b.seconds; });
  std::vector<double> foot;
  for (const BodySample& sample : recording.body) foot.push_back(sample.seconds);
  std::sort(foot.begin(), foot.end());
  // Whether the person's character was seen between two moments, both left out.
  const auto seen_between = [&](double a, double b) {
    const auto at = std::upper_bound(foot.begin(), foot.end(), a);
    return at != foot.end() && *at < b;
  };
  // A seat that is not known is the one before it, or, as they get in, the first known one; seen on foot between two ticks,
  // they got in anew. With none known they were only at a door: no ride.
  std::vector<RecordedSeat> sat;
  for (size_t i = 0; i < ticks.size();) {
    size_t end = i;
    int known = -1;
    for (; end < ticks.size() && ticks[end].car == ticks[i].car; ++end) {
      if (end > i && seen_between(ticks[end - 1].seconds, ticks[end].seconds)) break;
      if (known < 0) known = ticks[end].seat;
    }
    for (; i < end; ++i) {
      if (ticks[i].seat >= 0) known = ticks[i].seat;
      if (known >= 0) sat.push_back({ticks[i].seconds, ticks[i].car, known});
    }
  }
  std::vector<RecordedRide> rides;
  std::vector<int> counts;
  for (const RecordedSeat& tick : sat) {
    // One tick on another seat between two on this one is none.
    const auto same = [&](const RecordedRide& ride) { return ride.car == tick.car && ride.seat == tick.seat; };
    if (rides.size() >= 2 && counts.back() == 1 && !same(rides.back()) && same(rides[rides.size() - 2])) {
      rides.pop_back();
      counts.pop_back();
    }
    const bool goes_on = !rides.empty() && same(rides.back()) &&
                         !(tick.seconds - rides.back().last > kOutOfItAtLeast && seen_between(rides.back().last, tick.seconds));
    if (goes_on) {
      rides.back().last = tick.seconds;
      ++counts.back();
      continue;
    }
    rides.push_back({tick.car, tick.seconds, tick.seconds, tick.seat});
    counts.push_back(1);
  }
  std::vector<RecordedRide> out;
  for (size_t i = 0; i < rides.size(); ++i) {
    if (counts[i] >= 2 && rides[i].last > rides[i].first) out.push_back(rides[i]);
  }
  return out;
}

// A gun of the recording on the actor `actor` that plays whom the person played then, in the step under way: what it
// held, aimed and fired (core/gunplay.h), its targets the items made of the people (`by_key`); and those
// of them who died, it shot dead when it has the shot (ShotDead). The film adds a shot for a killer who has none, and an aim
// is no shot.
static void AddGun(Document* doc, const std::vector<GunSample>& samples, int actor, int fps, const std::vector<int>& by_key) {
  Gunplay gun = GunplayOf(samples, fps, by_key);
  if (Item* edit = doc->EditItem(actor, kLabel, kGesture)) edit->gun = gun;
  for (const int id : by_key) {
    const Item* item = id == 0 ? nullptr : ItemOf(doc->shot(), id, ItemKind::Actor);
    if (!item || item->dies_at < 0 || !ShotDead(gun, id, item->dies_at, fps)) continue;
    // Of two who shot at them, the one whose shot it was.
    if (item->killed_by != 0 && !ShotAt(gun, id, item->dies_at)) continue;
    if (Item* edit = doc->EditItem(id, kLabel, kGesture)) edit->killed_by = actor;
  }
}

// The guns of all the person played: of the one they began with, which the actor `actor` is, and of the others.
static void AddGuns(Document* doc, const Recording& recording, int actor, int fps, const Recorded& made) {
  std::vector<int> by_key;
  const auto is = [&](int key, int item) {
    if (key < 0) return;
    if (by_key.size() <= static_cast<size_t>(key)) by_key.resize(static_cast<size_t>(key) + 1, 0);
    by_key[static_cast<size_t>(key)] = item;
  };
  // The film aims at people: at a vehicle it is the place the aim met.
  for (const auto& [key, item] : made.by_key) {
    if (ItemOf(doc->shot(), item, ItemKind::Actor)) is(key, item);
  }
  is(recording.body_key, actor);
  if (actor) AddGun(doc, recording.gun, actor, fps, by_key);
  for (const OtherTrack& track : recording.others) {
    const int item = track.gun.empty() ? 0 : made.Of(track.key);
    if (item) AddGun(doc, track.gun, item, fps, by_key);
  }
}

// Where the ways of a vehicle have it at a moment on their clock.
static const BodySample* SeenLast(const std::vector<BodySample>& way, double seconds) {
  const BodySample* last = nullptr;
  for (const BodySample& sample : way) {
    if (!last || sample.seconds <= seconds) last = &sample;
  }
  return last;
}

// Whether what was brought in a ride in the vehicle `ride`, 0 for on foot, is gone with the drive this recording takes the place of:
// whoever sat in it may have walks left, and what is of those stays.
static bool RideIsOver(int ride, const Recorded& made) {
  return ride != 0 && (ride == made.item || std::find(made.cars.begin(), made.cars.end(), ride) != made.cars.end() ||
                       std::any_of(made.by_key.begin(), made.by_key.end(), [&](const std::pair<int, int>& one) { return one.second == ride; }));
}
// Whether what an earlier take of `by` brought is gone with it: of `actor`, who plays the person, of who else is in this recording,
// and of those it put out of their seats (`cleared`) who have nothing else to do.
static bool TakeIsOver(const Shot& shot, int by, int actor, const Recorded& made, const std::vector<int>& cleared) {
  if (by == 0) return false;
  if (by == actor || std::find(made.others.begin(), made.others.end(), by) != made.others.end()) return true;
  const Item* item = std::find(cleared.begin(), cleared.end(), by) != cleared.end() ? ItemOf(shot, by, ItemKind::Actor) : nullptr;
  return item && item->walks.empty() && RidesOf(*item).empty();
}

// The things of the map that moved in the recording, in place of those of the walks that are over and of the drives that are: what was
// hit in a vehicle stays with its drive, also when whoever drove it has another take by now.
static void AddThings(Document* doc, const Recording& recording, int actor, int fps, const Recorded& made, const std::vector<int>& cleared) {
  std::vector<int> driven = made.cars;
  driven.push_back(made.item);
  for (const auto& [key, item] : made.by_key) driven.push_back(item);
  std::vector<WorldThing> things = doc->shot().things;
  const size_t before = things.size();
  const auto is_over = [&](const WorldThing& one) {
    return one.ride != 0 ? std::find(driven.begin(), driven.end(), one.ride) != driven.end() : TakeIsOver(doc->shot(), one.by, actor, made, cleared);
  };
  things.erase(std::remove_if(things.begin(), things.end(), is_over), things.end());
  const Item* who = ItemOf(doc->shot(), actor, ItemKind::Actor);
  std::vector<WorldThing> brought = ThingsByRide(ThingsOfTake(recording.things, fps, actor), who ? RidesOf(*who) : std::vector<Ride>());
  if (brought.empty() && things.size() == before) return;
  std::move(brought.begin(), brought.end(), std::back_inserter(things));
  doc->EditShot(kLabel, kGesture)->things = std::move(things);
}

static void AddThingWays(Document* doc, const Recording& recording) {
  if (recording.thing_ways.empty()) return;
  doc->EditShot(kLabel, kGesture)->thing_ways = recording.thing_ways;
}

// The explosions of the recording that nothing in the film leaves by itself, in place of those of the takes that are over. What
// somebody threw who is not in the film, or a vehicle that is not, is among them. Those of a drive that is over go too.
static void AddBlasts(Document* doc, const Recording& recording, int actor, int fps, const Recorded& made, const std::vector<int>& cleared) {
  std::vector<FilmsOwnBlast> films;
  const auto gun_of = [&](int id) {
    if (const Item* item = id ? ItemOf(doc->shot(), id, ItemKind::Actor) : nullptr) AddThrown(item->gun, fps, &films);
  };
  const auto goes_up = [&](int id, const BodySample* at) {
    const Item* item = id ? ItemOf(doc->shot(), id, ItemKind::Vehicle) : nullptr;
    if (!item || !at) return;
    for (const VehicleCue& cue : item->cues) {
      if (cue.kind != VehicleCueKind::Explode) continue;
      FilmsOwnBlast& one = films.emplace_back();
      one.frame = cue.frame;
      for (size_t i = 0; i < 3; ++i) one.at[i] = at->place[i];
    }
  };
  gun_of(actor);
  if (recording.car_blown >= 0) goes_up(made.item, SeenLast(recording.car, recording.car_blown));
  for (size_t i = 0; i < recording.other_cars.size() && i < made.cars.size(); ++i) {
    const RecordedCar& car = recording.other_cars[i];
    if (car.blown >= 0) goes_up(made.cars[i], SeenLast(car.samples, car.blown));
  }
  for (const OtherTrack& track : recording.others) {
    const int id = made.Of(track.key);
    if (id == 0) continue;
    if (!track.vehicle) {
      gun_of(id);
    } else if (track.blown >= 0) {
      std::vector<BodySample> way;
      for (const OtherSample& sample : track.samples) way.push_back(sample.body);
      goes_up(id, SeenLast(way, track.blown));
    }
  }
  std::vector<WorldBlast> blasts = BlastsNobodyThrew(recording.blasts, films, fps, actor);
  if (const Item* who = ItemOf(doc->shot(), actor, ItemKind::Actor)) {
    const std::vector<Ride> rides = RidesOf(*who);
    for (WorldBlast& one : blasts) one.ride = RideOf(one.frame, rides);
  }
  std::vector<WorldBlast> had = doc->shot().blasts;
  const size_t before = had.size();
  const auto is_over = [&](const WorldBlast& one) { return TakeIsOver(doc->shot(), one.by, actor, made, cleared) || RideIsOver(one.ride, made); };
  had.erase(std::remove_if(had.begin(), had.end(), is_over), had.end());
  if (blasts.empty() && had.size() == before) return;
  had.insert(had.end(), blasts.begin(), blasts.end());
  SortBlasts(&had);
  doc->EditShot(kLabel, kGesture)->blasts = std::move(had);
}

// The world's doors of the recording, in place of those of the takes and the drives that are over.
static void AddDoors(Document* doc, const Recording& recording, int actor, int fps, const Recorded& made, const std::vector<int>& cleared) {
  std::vector<WorldDoor> doors = doc->shot().doors;
  const size_t before = doors.size();
  const auto is_over = [&](const WorldDoor& one) { return TakeIsOver(doc->shot(), one.by, actor, made, cleared) || RideIsOver(one.ride, made); };
  doors.erase(std::remove_if(doors.begin(), doors.end(), is_over), doors.end());
  const Item* who = ItemOf(doc->shot(), actor, ItemKind::Actor);
  std::vector<WorldDoor> brought = DoorsByRide(DoorsOfTake(recording.doors, fps, actor), who ? RidesOf(*who) : std::vector<Ride>());
  if (brought.empty() && doors.size() == before) return;
  std::move(brought.begin(), brought.end(), std::back_inserter(doors));
  doc->EditShot(kLabel, kGesture)->doors = std::move(doors);
}

// The hour and the weather of the recording, in place of those of the takes that are over. One that has nobody any more, whose lead was
// taken out of the film, gives way to it where it lies over it.
static void AddSky(Document* doc, const Recording& recording, int actor, int fps, const Recorded& made, const std::vector<int>& cleared) {
  std::vector<WorldSky> skies = doc->shot().skies;
  const size_t before = skies.size();
  const WorldSky sky = SkyOfTake(recording.sky, fps, actor);
  const auto over = [&](const WorldSky& one) {
    if (TakeIsOver(doc->shot(), one.by, actor, made, cleared)) return true;
    if (SkyBy(doc->shot(), one) != 0) return false;
    return SkiesMeet(one, sky) || std::find(cleared.begin(), cleared.end(), one.by) != cleared.end();   // that one went just now (LeaveOut)
  };
  skies.erase(std::remove_if(skies.begin(), skies.end(), over), skies.end());
  if (recording.sky.empty() && skies.size() == before) return;
  if (!recording.sky.empty()) skies.push_back(sky);
  doc->EditShot(kLabel, kGesture)->skies = std::move(skies);
}

static void AddWind(Document* doc, const Recording& recording, int actor, int fps, const Recorded& made, const std::vector<int>& cleared) {
  std::vector<WorldWind> winds = doc->shot().winds;
  const size_t before = winds.size();
  const WorldWind wind = WindOfTake(recording.wind, fps, actor);
  const auto over = [&](const WorldWind& one) {
    if (TakeIsOver(doc->shot(), one.by, actor, made, cleared)) return true;
    if (WindBy(doc->shot(), one) != 0) return false;
    return WindsMeet(one, wind) || std::find(cleared.begin(), cleared.end(), one.by) != cleared.end();
  };
  winds.erase(std::remove_if(winds.begin(), winds.end(), over), winds.end());
  if (recording.wind.empty() && winds.size() == before) return;
  if (!recording.wind.empty() && !wind.keys.empty()) winds.push_back(wind);
  doc->EditShot(kLabel, kGesture)->winds = std::move(winds);
}

static void AddVegetation(Document* doc, const Recording& recording, int actor, int fps, const Recorded& made,
                          const std::vector<int>& cleared) {
  std::vector<WorldVegetation> vegs = doc->shot().vegetation;
  const size_t before = vegs.size();
  std::vector<WorldVegetation> added = VegetationOfTake(recording.vegetation, fps, actor);
  const auto over = [&](const WorldVegetation& one) {
    if (TakeIsOver(doc->shot(), one.by, actor, made, cleared)) return true;
    if (VegetationBy(doc->shot(), one) != 0) return false;
    return std::any_of(added.begin(), added.end(), [&](const WorldVegetation& n) { return VegetationSamePlant(one, n); }) ||
           std::find(cleared.begin(), cleared.end(), one.by) != cleared.end();
  };
  vegs.erase(std::remove_if(vegs.begin(), vegs.end(), over), vegs.end());
  if (added.empty() && vegs.size() == before) return;
  for (WorldVegetation& v : added) vegs.push_back(std::move(v));
  doc->EditShot(kLabel, kGesture)->vegetation = std::move(vegs);
}

static void AddWheelFxAndStains(Document* doc, const Recording& recording, int actor, int fps, const Recorded& made,
                                const std::vector<int>& cleared) {
  const int default_car = (made.driver != 0 && made.item != 0) ? made.item : 0;
  {
    std::vector<WorldWheelFx> list = doc->shot().wheel_fx;
    const size_t before = list.size();
    std::vector<WorldWheelFx> added = WheelFxOfTake(recording.wheel_fx, fps, actor, default_car);
    list.erase(std::remove_if(list.begin(), list.end(), [&](const WorldWheelFx& one) {
                 return TakeIsOver(doc->shot(), one.by, actor, made, cleared) ||
                        std::find(cleared.begin(), cleared.end(), one.by) != cleared.end();
               }),
               list.end());
    if (!added.empty() || list.size() != before) {
      for (WorldWheelFx& e : added) list.push_back(std::move(e));
      doc->EditShot(kLabel, kGesture)->wheel_fx = std::move(list);
    }
  }
  {
    std::vector<WorldPedStains> list = doc->shot().ped_stains;
    const size_t before = list.size();
    std::vector<WorldPedStains> added = PedStainsOfTake(recording.ped_stains, fps, actor, actor);
    list.erase(std::remove_if(list.begin(), list.end(), [&](const WorldPedStains& one) {
                 return TakeIsOver(doc->shot(), one.by, actor, made, cleared) ||
                        std::find(cleared.begin(), cleared.end(), one.by) != cleared.end();
               }),
               list.end());
    if (!added.empty() || list.size() != before) {
      for (WorldPedStains& e : added) list.push_back(std::move(e));
      doc->EditShot(kLabel, kGesture)->ped_stains = std::move(list);
    }
  }
  {
    std::vector<WorldVehicleDirt> list = doc->shot().vehicle_dirt;
    const size_t before = list.size();
    std::vector<WorldVehicleDirt> added = VehicleDirtOfTake(recording.vehicle_dirt, fps, actor, default_car);
    list.erase(std::remove_if(list.begin(), list.end(), [&](const WorldVehicleDirt& one) {
                 return TakeIsOver(doc->shot(), one.by, actor, made, cleared) ||
                        std::find(cleared.begin(), cleared.end(), one.by) != cleared.end();
               }),
               list.end());
    if (!added.empty() || list.size() != before) {
      for (WorldVehicleDirt& e : added) list.push_back(std::move(e));
      doc->EditShot(kLabel, kGesture)->vehicle_dirt = std::move(list);
    }
  }
}

// Which map pieces and insides were switched on meanwhile, the same way.
static void AddPlace(Document* doc, const Recording& recording, int actor, int fps, const Recorded& made, const std::vector<int>& cleared) {
  std::vector<WorldPlace> places = doc->shot().places;
  const WorldPlace its{actor, false, 0, recording.place};
  const auto over = [&](const WorldPlace& one) {
    if (TakeIsOver(doc->shot(), one.by, actor, made, cleared)) return true;
    return !ItemOf(doc->shot(), one.by, ItemKind::Actor) && (PlacesMeet(one, its, fps) || std::find(cleared.begin(), cleared.end(), one.by) != cleared.end());
  };
  if (PutPlace(&places, its, over)) doc->EditShot(kLabel, kGesture)->places = std::move(places);
}

// The player view of a recording (Recording::views): a camera named "Player view" (with a number after the
// first), its line the recording's name, playing the moments on the film's clock from frame 0. Part of the
// recording's undo step. 0 when there are too few.
static int AddPlayerView(Document* doc, const Recording& recording, const std::string& name, int fps) {
  std::vector<PlayedView> played;
  played.reserve(recording.views.size());
  for (const PlayedView& seen : recording.views) {
    PlayedView at = seen;
    at.frame = doc->shot().CameraAt(seen.frame * fps);   // the view of a moment while the film shows that moment
    if (!std::isfinite(at.frame) || at.frame < 0 || (!played.empty() && at.frame <= played.back().frame)) continue;
    played.push_back(at);
  }
  if (played.size() < 2) return 0;
  int views = 0;
  for (const Item& other : doc->shot().items) views += IsPlayerView(other) ? 1 : 0;
  const std::string title = views == 0 ? std::string("Player view") : "Player view " + std::to_string(views + 1);
  const int camera = doc->AddItem(ItemKind::Camera, title, kGesture, false);
  if (Item* made = doc->EditItem(camera, kLabel, kGesture)) {
    made->detail = name;
    made->played = std::move(played);
  }
  return camera;
}

Recorded AddRecordedDrive(Document* doc, int item, const std::string& kit, const std::string& title, const std::string& version,
                          const Recording& recording, const GaitTable& gaits, const RecordedDriver* driver, const PlanFor& plan_for) {
  Recorded out;
  if (KeysOfBody(recording.car).size() < 2) return out;
  const int fps = std::max(1, doc->film().fps);
  doc->Stop();
  doc->EditShot(kLabel, kGesture);   // the step is named for the recording, not for the item it adds
  // The recording's clock where it began, on the samples' clock: the vehicle's first sample was `car_from`
  // into it. A frame of the film is counted from there; what came in the first moments is from the start.
  const double began = recording.car.front().seconds - std::max(0.0, recording.car_from);
  const auto frame_of = [&](double seconds) {
    const double in = seconds - began;
    return in < kFromTheStart ? 0 : static_cast<int>(std::lround(in * fps));
  };
  // A drive begun with the recording starts the film: the first sample comes a tick or two after the
  // clock, and those frames would stand as a gap before the bar.
  out.name = NextRecordingName(doc->shot());
  out.start = frame_of(recording.car.front().seconds);
  std::vector<int> replaced = {item, driver ? driver->item : 0};
  for (const RecordedCar& car : recording.other_cars) replaced.push_back(car.item);
  const std::vector<int> company = CompanyOf(doc->shot(), replaced);
  // Not seen for a while, a vehicle stands where it was last: it does not glide there.
  const auto drive_of = [&](const std::vector<BodySample>& samples, const std::vector<DoorSample>& doors, const RecordedDamage& damage) {
    const std::vector<BodySample> way = SeenFromTheStart(WalkedOver(samples, true), began);
    return WithDamage(DriveOf(way, doors, frame_of(way.front().seconds), out.name), damage, way.front().seconds);
  };
  const auto blast_of = [&](double blown, const std::vector<BodySample>& samples) {
    const double seen = samples.front().seconds, from = SeenALittleLate(seen, began) ? began : seen;
    return blown < seen ? -1 : BlastFrame(blown, from, frame_of(from), fps);
  };
  out.wipes = WipesOf(recording.others, WayOf(recording), recording.seconds);
  const auto away_of = [&](const VehicleThere& there, std::vector<BodySample> samples) {
    for (BodySample& sample : samples) sample.seconds -= began;
    return WhenItWasNot(Since(there, began), samples, out.wipes, recording.seconds, fps);
  };
  item = PutRecordedVehicle(doc, item, kit, title, version, recording.car_parts, drive_of(recording.car, recording.car_doors, recording.car_damage),
                            blast_of(recording.car_blown, recording.car), away_of(recording.car_there, recording.car));
  out.frames = std::max(RecordingFrames(recording.seconds, fps), DrivesEnd(DriveBlocks(*ItemOf(doc->shot(), item, ItemKind::Vehicle), fps)));
  std::vector<int> cleared;
  // The other vehicles they were in, each with its own drive.
  for (const RecordedCar& car : recording.other_cars) {
    const int made =
        HasADrive(car)
            ? PutRecordedVehicle(doc, car.item == item ? 0 : car.item, car.kit, car.title, car.version, car.parts, drive_of(car.samples, car.doors, car.damage),
                                 blast_of(car.blown, car.samples), away_of(car.there, car.samples))
            : 0;
    out.cars.push_back(made);
    if (const Item* vehicle = made ? ItemOf(doc->shot(), made, ItemKind::Vehicle) : nullptr) {
      out.frames = std::max(out.frames, DrivesEnd(DriveBlocks(*vehicle, fps)));
    }
  }
  if (driver) {
    int actor = driver->item;
    const Item* had = ItemOf(doc->shot(), actor, ItemKind::Actor);
    if (!had || (!driver->picked && had->kit != driver->kit)) actor = driver->picked ? 0 : WhoWasIt(doc->shot(), company, driver->kit);
    if (actor == 0) {
      actor = doc->AddItem(ItemKind::Actor, driver->name.empty() ? std::string("You") : driver->name, kGesture, false);
      if (Item* made = doc->EditItem(actor, kLabel, kGesture)) {
        made->kit = driver->kit;
        made->detail = driver->detail;
      }
    }
    // Each time they were in a vehicle, and what they did on foot before, between and after.
    std::vector<RecordedRide> spans = RecordedRides(recording);
    std::vector<Ride> rides;
    std::vector<std::vector<BodySample>> between(spans.size() + 1);   // on foot before each, and after the last
    for (const BodySample& sample : recording.body) {
      size_t part = 0;
      bool riding = false;
      for (const RecordedRide& span : spans) {
        if (sample.seconds >= span.first && sample.seconds <= span.last) riding = true;
        if (sample.seconds > span.last) ++part;
      }
      if (!riding) between[part].push_back(sample);
    }
    std::vector<std::vector<BodySample>> on_foot = {between.front()};   // before each of `rides`, and after the last
    for (size_t i = 0; i < spans.size(); ++i) {
      const std::vector<BodySample>& after = between[i + 1];
      Ride ride;
      ride.vehicle = spans[i].car < 0 ? item : out.cars[static_cast<size_t>(spans[i].car)];
      ride.seat = spans[i].seat;
      ride.from = frame_of(spans[i].first);
      // Out at the first moment they were seen on foot after it, or on the next seat; never out of the last at the end.
      if (!after.empty()) ride.until = frame_of(after.front().seconds);
      if (ride.until <= ride.from) ride.until = -1;
      if (!rides.empty() && rides.back().until < 0 && on_foot.back().empty() && ride.from > rides.back().from) rides.back().until = ride.from;
      if (ride.vehicle == 0) {   // a vehicle the director has not: they wait where they got in
        on_foot.back().insert(on_foot.back().end(), after.begin(), after.end());
        continue;
      }
      // Two within one frame of the film, or in its first moments: the seat they had after it.
      if (!rides.empty() && rides.back().until < 0 && on_foot.back().empty() && ride.from == rides.back().from) {
        rides.pop_back();
        on_foot.pop_back();
      }
      // Out of it in the frame they were in it from, as when the recording began while they got out: on foot is what they were.
      if (!after.empty() && frame_of(after.front().seconds) <= ride.from) {
        on_foot.back().insert(on_foot.back().end(), after.begin(), after.end());
        continue;
      }
      if (!rides.empty() && (rides.back().until < 0 || ride.from < rides.back().until)) break;
      rides.push_back(ride);
      on_foot.push_back(after);
    }
    for (std::vector<BodySample>& part : on_foot) part = WalkedOver(part);
    on_foot.front() = SeenFromTheStart(std::move(on_foot.front()), began);
    for (const Ride& ride : rides) ClearTheSeat(doc, ride.vehicle, ride.seat, [&](const Item& other) { return other.id != actor; }, &cleared);
    for (const Ride& ride : rides) ThereWithThePerson(&doc->EditItem(ride.vehicle, kLabel, kGesture)->away, ride);
    const std::vector<BodySample>& before = on_foot.front();
    if (Item* edit = doc->EditItem(actor, kLabel, kGesture)) {
      // He stands where the person began on foot; with nothing of that, where the vehicle does.
      const BodySample first = SeenFromTheStart(recording.car, began).front();
      for (int i = 0; i < 3; ++i) edit->position[i] = before.empty() ? first.place[static_cast<size_t>(i)] : before.front().place[static_cast<size_t>(i)];
      edit->heading = (before.empty() ? first.heading : before.front().heading) * kDegrees;
      edit->marked = true;
      edit->faced = true;
      edit->hidden = false;
      edit->passing = false;
      edit->away.clear();
      edit->stands_in = !driver->picked && !edit->custom;
      ForgetDress(edit);
      // A C Actor's look is its person, chosen in the store: a recording never changes it.
      // Nor the look of the actor a take was recorded for: it is that actor driving, not the character.
      if (!edit->custom && !driver->picked) {
        WearOwnLook(edit, recording);
        WearRecorded(edit, recording.dress, recording.dress_parts);
        WearChanges(edit, recording.dress_sets, recording.dress_at, fps, kFromTheStart, recording.seconds);
      }
      edit->walks.clear();
      // On foot before the first ride: from when they were first seen on foot; after each, from the frame he is out at.
      for (size_t i = 0; i <= rides.size(); ++i) {
        if (i > 0 && rides[i - 1].until < 0) break;
        const std::vector<BodySample>& part = on_foot[i];
        const BodyUse movement = part.empty() ? BodyUse{} : MovementFrom(recording, part.front().seconds);
        std::vector<BodyKey> walked = WalkedKeys(part, movement.has());
        if (walked.empty()) continue;
        Walk walk = TakeOf(part);
        walk.start = i == 0 ? frame_of(part.front().seconds) : rides[i - 1].until;
        walk.name = out.name;   // one recording: the walks and the drives have its name
        walk.take = std::move(walked);
        walk.body = movement;
        edit->walks.push_back(std::move(walk));
      }
      edit->rides = edit->seat = edit->rides_from = 0;
      edit->rides_until = -1;
      edit->later_rides = rides;
      edit->dies_at = -1;   // nor does it die of an earlier recording
      edit->killed_by = 0;
      edit->seat_body = MovementFrom(recording, began + (rides.empty() ? 0.0 : static_cast<double>(rides.front().from) / fps));
      edit->seat_body_at = rides.empty() ? 0 : rides.front().from;
      SettleRides(edit);
      // It plays the recording: off a vehicle's hood or roof (core/car_perch.h), never perched and riding.
      edit->perch = 0;
      edit->perch_spot.clear();
    }
    out.driver = actor;
  }
  std::vector<std::pair<int, int>> cars = {{recording.car_key, item}};
  for (size_t c = 0; c < recording.other_cars.size(); ++c) cars.push_back({recording.other_cars[c].key, out.cars[c]});
  AddOthers(doc, recording, out.name, fps, out.driver, company, cars, &cleared, &out.others, &out.by_key, &out.kept, out.wipes);
  KeepSeatPlaces(doc, recording, cars, out.by_key, kLabel, kGesture);
  LeaveOut(doc, cleared);
  LeaveOldLeadsOut(doc, company, out.driver, out.others, &cleared);
  AddGuns(doc, recording, out.driver, fps, out);
  out.item = item;
  AddBlasts(doc, recording, out.driver, fps, out, cleared);
  AddThings(doc, recording, out.driver, fps, out, cleared);
  AddThingWays(doc, recording);
  AddDoors(doc, recording, out.driver, fps, out, cleared);
  AddSky(doc, recording, out.driver, fps, out, cleared);
  AddWind(doc, recording, out.driver, fps, out, cleared);
  AddVegetation(doc, recording, out.driver, fps, out, cleared);
  AddWheelFxAndStains(doc, recording, out.driver, fps, out, cleared);
  AddPlace(doc, recording, out.driver, fps, out, cleared);
  out.player_view = AddPlayerView(doc, recording, out.name, fps);
  MendTheScenesClock(doc->EditShot(kLabel, kGesture), fps);
  MendDoubles(doc->EditShot(kLabel, kGesture), fps);
  const int least = driver && driver->picked ? doc->shot().length : 0;
  doc->EditShot(kLabel, kGesture)->length = std::max(least, LengthAfterRecording(doc->shot(), item, out.frames, fps, gaits, plan_for));
  doc->EndGesture();
  doc->SetPlayhead(0);
  out.item = item;
  return out;
}

Walk TakeOf(const std::vector<BodySample>& samples) {
  Walk walk;
  walk.take = KeysOfBody(samples);
  walk.jumps = JumpsOfBody(samples);
  walk.climbs = ClimbsOfBody(samples);
  walk.chute = ChuteOfBody(samples);
  return walk;
}

Recorded AddRecordedWalk(Document* doc, int item, const std::string& kit, const std::string& name, const std::string& detail,
                         const Recording& recording, const GaitTable& gaits, const PlanFor& plan_for) {
  Recorded out;
  const std::vector<BodyKey> keys = KeysOfBody(recording.body);
  if (keys.size() < 2) return out;
  const int fps = std::max(1, doc->film().fps);
  doc->Stop();
  doc->EditShot(kLabel, kGesture);
  std::vector<int> replaced = {item};
  for (const OtherTrack& track : recording.others) replaced.push_back(track.item);
  const std::vector<int> company = CompanyOf(doc->shot(), replaced);
  if (!ItemOf(doc->shot(), item, ItemKind::Actor)) item = WhoWasIt(doc->shot(), company, kit);
  if (item == 0) {
    item = doc->AddItem(ItemKind::Actor, name.empty() ? std::string("You") : name, kGesture, false);
    if (Item* made = doc->EditItem(item, kLabel, kGesture)) {
      made->kit = kit;
      made->detail = detail;
    }
  }
  Walk walk = TakeOf(recording.body);
  walk.start = 0;
  walk.name = NextRecordingName(doc->shot());
  walk.take = KeysOfBody(WalkedOver(recording.body));
  walk.body = MovementFrom(recording, recording.body.front().seconds);
  out.name = walk.name;
  if (Item* actor = doc->EditItem(item, kLabel, kGesture)) {
    for (int i = 0; i < 3; ++i) actor->position[i] = keys.front().place[static_cast<size_t>(i)];
    actor->marked = true;
    actor->heading = keys.front().heading * kDegrees;
    actor->faced = true;
    actor->hidden = false;
    actor->passing = false;
    actor->away.clear();
    actor->stands_in = !actor->custom;
    WearOwnLook(actor, recording);
    WearRecorded(actor, recording.dress, recording.dress_parts);
    WearChanges(actor, recording.dress_sets, recording.dress_at, fps, kFromTheStart, recording.seconds);
    actor->walks.clear();
    actor->walks.push_back(std::move(walk));
    actor->rides = actor->seat = actor->rides_from = 0;   // on foot all along: out of what an earlier recording drove
    actor->rides_until = -1;
    actor->later_rides.clear();
    actor->dies_at = -1;   // and alive, whatever became of it there
    actor->killed_by = 0;
    actor->seat_body = {};
    actor->seat_body_at = 0;
    actor->perch = 0;   // and off a vehicle's hood or roof: it walks the recording (core/car_perch.h)
    actor->perch_spot.clear();
  }
  std::vector<int> cleared;
  out.frames = std::max(RecordingFrames(recording.seconds, fps), WalksEnd(WalkBlocksOf(*ItemOf(doc->shot(), item, ItemKind::Actor), fps, gaits)));
  out.wipes = WipesOf(recording.others, WayOf(recording), recording.seconds);
  AddOthers(doc, recording, out.name, fps, item, company, {}, &cleared, &out.others, &out.by_key, &out.kept, out.wipes);
  KeepSeatPlaces(doc, recording, {}, out.by_key, kLabel, kGesture);
  LeaveOut(doc, cleared);
  LeaveOldLeadsOut(doc, company, item, out.others, &cleared);
  AddGuns(doc, recording, item, fps, out);
  AddBlasts(doc, recording, item, fps, out, cleared);
  AddThings(doc, recording, item, fps, out, cleared);
  AddThingWays(doc, recording);
  AddDoors(doc, recording, item, fps, out, cleared);
  AddSky(doc, recording, item, fps, out, cleared);
  AddWind(doc, recording, item, fps, out, cleared);
  AddVegetation(doc, recording, item, fps, out, cleared);
  AddWheelFxAndStains(doc, recording, item, fps, out, cleared);
  AddPlace(doc, recording, item, fps, out, cleared);
  out.player_view = AddPlayerView(doc, recording, out.name, fps);
  MendTheScenesClock(doc->EditShot(kLabel, kGesture), fps);
  MendDoubles(doc->EditShot(kLabel, kGesture), fps);
  doc->EditShot(kLabel, kGesture)->length = LengthAfterRecording(doc->shot(), item, out.frames, fps, gaits, plan_for);
  doc->EndGesture();
  doc->SetPlayhead(0);
  out.item = item;
  return out;
}

}  // namespace gta6d
