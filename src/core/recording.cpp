#include "core/recording.h"

#include <algorithm>
#include <cmath>

#include "core/climbs.h"
#include "core/drive_plan.h"
#include "core/ride.h"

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
  return length;
}

// Seconds into a recording under which what it holds counts as there from its start.
const double kFromTheStart = 0.25;
// The recorder looks around in turn, so someone there all along may be found a little into the recording:
// a person found in its first second stood where it was found from the start (the people of a street
// popped in 0.67 s into its film, 2026-12-16). Not a vehicle: one going at speed would stand, then leap.
const double kFoundLate = 1.0;

namespace {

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

// The people and the traffic around the person (Recording::others) as items of the shot, in the step under
// way: each in the scene only while its take plays (Item::passing), the take named for the recording.
// `by_key` gets the item made of each person by its OtherTrack::key (0 for none), for the recording's gun.
void AddOthers(Document* doc, const Recording& recording, const std::string& name, int fps, std::vector<int>* made,
               std::vector<int>* by_key) {
  if (recording.others.empty()) return;
  std::vector<BodySample> path = recording.body;
  path.insert(path.end(), recording.car.begin(), recording.car.end());
  for (const KeptOther& kept : KeptOthers(recording.others, path, recording.gun)) {
    const OtherTrack& track = *kept.track;
    std::vector<BodyKey> keys = KeysOfBody(kept.part);
    if (keys.size() < 2) continue;
    std::vector<float> jumps = track.vehicle ? std::vector<float>{} : JumpsOfBody(kept.part);
    double from = kept.part.front().seconds;
    if (!track.vehicle && from >= kFromTheStart && from < kFoundLate) {
      for (BodyKey& key : keys) key.seconds += static_cast<float>(from);
      for (float& at : jumps) at += static_cast<float>(from);
      BodyKey stood = keys.front();
      stood.seconds = 0;
      keys.insert(keys.begin(), stood);
      from = 0;
    }
    const int start = from < kFromTheStart ? 0 : static_cast<int>(std::lround(from * fps));
    const BodyKey first = keys.front();
    const ItemKind kind = track.vehicle ? ItemKind::Vehicle : ItemKind::Actor;
    const int id = doc->AddItem(kind, track.name.empty() ? std::string(track.vehicle ? "Vehicle" : "Actor") : track.name, kGesture, false);
    Item* item = doc->EditItem(id, kLabel, kGesture);
    if (!item) continue;
    item->kit = track.kit;
    item->detail = track.detail;
    for (int i = 0; i < 3; ++i) item->position[i] = first.place[static_cast<size_t>(i)];
    item->heading = first.heading * kDegrees;
    item->passing = true;
    if (track.vehicle) {
      item->engine = true;
      item->parts = track.parts;
      Drive drive;
      drive.start = start;
      drive.name = name;
      drive.take = std::move(keys);
      item->drives.push_back(std::move(drive));
    } else {
      item->marked = true;
      item->faced = true;
      Walk walk;
      walk.start = start;
      walk.name = name;
      walk.take = std::move(keys);
      walk.jumps = std::move(jumps);
      if (!recording.movement.empty() && track.movement >= 0) {
        walk.body.file = recording.movement;
        walk.body.track = track.movement;
        walk.body.from = static_cast<float>(std::max(0.0, from + track.movement_from));
      }
      item->walks.push_back(std::move(walk));
      // One who died in the recording dies at that frame, and lies where it fell.
      if (track.died >= 0) item->dies_at = std::max(start, static_cast<int>(std::lround(track.died * fps)));
      if (track.key >= 0) {
        if (by_key->size() <= static_cast<size_t>(track.key)) by_key->resize(static_cast<size_t>(track.key) + 1, 0);
        (*by_key)[static_cast<size_t>(track.key)] = id;
      }
    }
    made->push_back(id);
    if (!track.vehicle || track.driver_kit.empty()) continue;
    // Its driver rides it all along: there while it is.
    const int driver = doc->AddItem(ItemKind::Actor, track.driver_name.empty() ? std::string("Driver") : track.driver_name, kGesture, false);
    if (Item* edit = doc->EditItem(driver, kLabel, kGesture)) {
      edit->kit = track.driver_kit;
      edit->detail = track.driver_detail;
      for (int i = 0; i < 3; ++i) edit->position[i] = first.place[static_cast<size_t>(i)];
      edit->heading = first.heading * kDegrees;
      edit->marked = true;
      edit->faced = true;
      edit->passing = true;
      edit->rides = id;
      edit->seat = 0;
      edit->rides_from = 0;
      edit->rides_until = -1;
      made->push_back(driver);
    }
  }
}

// Puts the vehicle `item` (0: a new one of `kit`, named `title`) where `samples` began, with them as its
// only drive from the frame `start`, in the step under way. Its item, or 0 when they are too few.
int PutRecordedVehicle(Document* doc, int item, const std::string& kit, const std::string& title, const std::string& version,
                       const std::vector<BodySample>& samples, int start, const std::string& name) {
  const std::vector<BodyKey> keys = KeysOfBody(samples);
  if (keys.size() < 2) return 0;
  if (!ItemOf(doc->shot(), item, ItemKind::Vehicle)) {
    item = doc->AddItem(ItemKind::Vehicle, title.empty() ? std::string("Vehicle") : title, kGesture, false);
    if (Item* made = doc->EditItem(item, kLabel, kGesture)) {
      made->kit = kit;
      made->detail = version;
    }
  }
  Drive drive;
  drive.start = start;
  drive.name = name;
  drive.take = keys;
  // Capture edges before key reduction discards stationary samples.
  bool active = false;
  for (const auto& sample : samples) {

    const float at = static_cast<float>(sample.seconds - samples.front().seconds);
    if (sample.wheels.valid && at >= 0 && at <= keys.back().seconds &&
        (drive.wheels.empty() || at > drive.wheels.back().time)) {
      drive.wheels.push_back(sample.wheels);
      drive.wheels.back().time = at;
    }
    if (sample.burnout == active) continue;
    if (at < 0 || at >= keys.back().seconds || (!drive.burnouts.empty() && at <= drive.burnouts.back())) continue;
    drive.burnouts.push_back(at);
    active = sample.burnout;
  }
  if (active) drive.burnouts.push_back(keys.back().seconds);
  if (Item* vehicle = doc->EditItem(item, kLabel, kGesture)) {
    // It stands where the drive began: a take is played from where its vehicle stands.
    for (int i = 0; i < 3; ++i) vehicle->position[i] = keys.front().place[static_cast<size_t>(i)];
    vehicle->heading = keys.front().heading * kDegrees;
    vehicle->hidden = false;
    vehicle->engine = true;
    vehicle->burnout_start = -1;
    vehicle->drives.clear();
    vehicle->drives.push_back(std::move(drive));
  }
  return item;
}

// Takes everyone but `actor` off the vehicle's `seat`, each keeping his other rides, in the step under way.
void ClearTheSeat(Document* doc, int vehicle, int seat, int actor) {
  while (const int other = RiderOn(doc->shot(), vehicle, seat, actor)) {
    Item* edit = doc->EditItem(other, kLabel, kGesture);
    if (!edit) return;
    std::vector<Ride> rides = RidesOf(*edit);
    rides.erase(std::remove_if(rides.begin(), rides.end(), [&](const Ride& ride) { return ride.vehicle == vehicle && ride.seat == seat; }),
                rides.end());
    edit->rides = edit->seat = edit->rides_from = 0;
    edit->rides_until = -1;
    edit->later_rides = rides;
    SettleRides(edit);
  }
}

}  // namespace

std::vector<RecordedRide> RecordedRides(const Recording& recording) {
  struct Tick {
    double seconds;
    int car;
  };
  std::vector<Tick> ticks;
  for (const BodySample& sample : recording.car) ticks.push_back({sample.seconds, -1});
  for (size_t c = 0; c < recording.other_cars.size(); ++c) {
    for (const BodySample& sample : recording.other_cars[c].samples) ticks.push_back({sample.seconds, static_cast<int>(c)});
  }
  std::stable_sort(ticks.begin(), ticks.end(), [](const Tick& a, const Tick& b) { return a.seconds < b.seconds; });
  std::vector<double> foot;
  for (const BodySample& sample : recording.body) foot.push_back(sample.seconds);
  std::sort(foot.begin(), foot.end());
  // Whether the person's character was seen between two moments, both left out.
  const auto seen_between = [&](double a, double b) {
    const auto at = std::upper_bound(foot.begin(), foot.end(), a);
    return at != foot.end() && *at < b;
  };
  std::vector<RecordedRide> rides;
  std::vector<int> counts;
  for (const Tick& tick : ticks) {
    const bool goes_on = !rides.empty() && rides.back().car == tick.car &&
                         !(tick.seconds - rides.back().last > kOutOfItAtLeast && seen_between(rides.back().last, tick.seconds));
    if (goes_on) {
      rides.back().last = tick.seconds;
      ++counts.back();
      continue;
    }
    rides.push_back({tick.car, tick.seconds, tick.seconds});
    counts.push_back(1);
  }
  std::vector<RecordedRide> out;
  for (size_t i = 0; i < rides.size(); ++i) {
    if (counts[i] >= 2 && rides[i].last > rides[i].first) out.push_back(rides[i]);
  }
  return out;
}

// The recording's gun on the actor `actor` that plays the person's character, in the step under way: what it
// held, aimed and fired (core/gunplay.h), its targets the items made of the street's people (`by_key`); and those
// of them who died, it shot dead when it aimed at or shot them.
static void AddGun(Document* doc, const Recording& recording, int actor, int fps, const std::vector<int>& by_key) {
  Gunplay gun = GunplayOf(recording.gun, fps, by_key);
  if (Item* edit = doc->EditItem(actor, kLabel, kGesture)) edit->gun = gun;
  std::vector<int> victims;
  for (const GunAim& aim : gun.aims) victims.push_back(aim.target);
  for (const GunShot& shot : gun.shots) victims.push_back(shot.target);
  for (const int id : by_key) {
    if (id == 0 || std::find(victims.begin(), victims.end(), id) == victims.end()) continue;
    const Item* item = ItemOf(doc->shot(), id, ItemKind::Actor);
    if (!item || item->dies_at < 0) continue;
    if (Item* edit = doc->EditItem(id, kLabel, kGesture)) edit->killed_by = actor;
  }
}

// The player view of a recording (Recording::views): a camera named "Player view" (with a number after the
// first), its line the recording's name, playing the moments on the film's clock from frame 0. Part of the
// recording's undo step. 0 when there are too few.
static int AddPlayerView(Document* doc, const Recording& recording, const std::string& name, int fps) {
  std::vector<PlayedView> played;
  played.reserve(recording.views.size());
  for (const PlayedView& seen : recording.views) {
    PlayedView at = seen;
    at.frame = seen.frame * fps;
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
  const std::vector<BodyKey> keys = KeysOfBody(recording.car);
  if (keys.size() < 2) return out;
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
  item = PutRecordedVehicle(doc, item, kit, title, version, recording.car, out.start, out.name);
  out.frames = std::max(RecordingFrames(recording.seconds, fps), DrivesEnd(DriveBlocks(*ItemOf(doc->shot(), item, ItemKind::Vehicle), fps)));
  // The other vehicles they were in, each with its own drive.
  for (const RecordedCar& car : recording.other_cars) {
    const int made = car.samples.size() >= 2 ? PutRecordedVehicle(doc, car.item == item ? 0 : car.item, car.kit, car.title, car.version,
                                                                   car.samples, frame_of(car.samples.front().seconds), out.name)
                                             : 0;
    out.cars.push_back(made);
    if (const Item* vehicle = made ? ItemOf(doc->shot(), made, ItemKind::Vehicle) : nullptr) {
      out.frames = std::max(out.frames, DrivesEnd(DriveBlocks(*vehicle, fps)));
    }
  }
  if (driver) {
    int actor = driver->item;
    const Item* had = ItemOf(doc->shot(), actor, ItemKind::Actor);
    if (!had || (!driver->picked && had->kit != driver->kit)) {
      actor = doc->AddItem(ItemKind::Actor, driver->name.empty() ? std::string("You") : driver->name, kGesture, false);
      if (Item* made = doc->EditItem(actor, kLabel, kGesture)) {
        made->kit = driver->kit;
        made->detail = driver->detail;
      }
    }
    // Each time they were in a vehicle, and what they did on foot before, between and after.
    std::vector<RecordedRide> spans = RecordedRides(recording);
    std::vector<Ride> rides;
    std::vector<std::vector<BodySample>> on_foot(spans.size() + 1);   // before each ride, and after the last
    for (const BodySample& sample : recording.body) {
      size_t part = 0;
      bool riding = false;
      for (const RecordedRide& span : spans) {
        if (sample.seconds >= span.first && sample.seconds <= span.last) riding = true;
        if (sample.seconds > span.last) ++part;
      }
      if (!riding) on_foot[part].push_back(sample);
    }
    for (size_t i = 0; i < spans.size(); ++i) {
      const int vehicle = spans[i].car < 0 ? item : out.cars[static_cast<size_t>(spans[i].car)];
      Ride ride;
      ride.vehicle = vehicle;
      ride.seat = 0;
      ride.from = frame_of(spans[i].first);
      // Out at the first moment they were seen on foot after it; never out of the last at the end.
      const std::vector<BodySample>& after = on_foot[i + 1];
      ride.until = after.empty() ? -1 : frame_of(after.front().seconds);
      if (ride.until <= ride.from) ride.until = -1;
      if (vehicle == 0) continue;   // a vehicle the director has not
      if (!rides.empty() && (rides.back().until < 0 || ride.from < rides.back().until)) break;
      rides.push_back(ride);
    }
    for (const Ride& ride : rides) ClearTheSeat(doc, ride.vehicle, ride.seat, actor);
    const std::vector<BodySample>& before = on_foot.front();
    if (Item* edit = doc->EditItem(actor, kLabel, kGesture)) {
      // He stands where the person began on foot; with nothing of that, where the vehicle does.
      const BodyKey& first = keys.front();
      for (int i = 0; i < 3; ++i) edit->position[i] = before.empty() ? first.place[static_cast<size_t>(i)] : before.front().place[static_cast<size_t>(i)];
      edit->heading = (before.empty() ? first.heading : before.front().heading) * kDegrees;
      edit->marked = true;
      edit->faced = true;
      edit->hidden = false;
      // A C Actor's look is its person, chosen in the store: a recording never changes it.
      // Nor the look of the actor a take was recorded for: it is that actor driving, not the character.
      if (!edit->custom && !driver->picked) edit->outfit = std::max(0, recording.outfit);
      edit->walks.clear();
      // On foot before the first ride: from the film's start; after each, from the frame he is out at.
      for (size_t i = 0; i <= rides.size(); ++i) {
        if (i > 0 && rides[i - 1].until < 0) break;
        const std::vector<BodySample>& part = on_foot[i];
        const BodyUse movement = part.empty() ? BodyUse{} : MovementFrom(recording, part.front().seconds);
        std::vector<BodyKey> walked = WalkedKeys(part, movement.has());
        if (walked.empty()) continue;
        Walk walk;
        walk.start = i == 0 ? 0 : rides[i - 1].until;
        walk.name = out.name;   // one recording: the walks and the drives have its name
        walk.take = std::move(walked);
        walk.jumps = JumpsOfBody(part);
        walk.climbs = ClimbsOfBody(part);
        walk.body = movement;
        edit->walks.push_back(std::move(walk));
      }
      edit->rides = edit->seat = edit->rides_from = 0;
      edit->rides_until = -1;
      edit->later_rides = rides;
      edit->seat_body = MovementFrom(recording, began + (rides.empty() ? 0.0 : static_cast<double>(rides.front().from) / fps));
      edit->seat_body_at = rides.empty() ? 0 : rides.front().from;
      SettleRides(edit);
      // It plays the recording: off a vehicle's hood or roof (core/car_perch.h), never perched and riding.
      edit->perch = 0;
      edit->perch_spot.clear();
    }
    out.driver = actor;
  }
  std::vector<int> by_key;
  AddOthers(doc, recording, out.name, fps, &out.others, &by_key);
  if (out.driver) AddGun(doc, recording, out.driver, fps, by_key);
  out.player_view = AddPlayerView(doc, recording, out.name, fps);
  doc->EditShot(kLabel, kGesture)->length = LengthAfterRecording(doc->shot(), item, out.frames, fps, gaits, plan_for);
  doc->EndGesture();
  doc->SetPlayhead(0);
  out.item = item;
  return out;
}

Recorded AddRecordedWalk(Document* doc, int item, const std::string& kit, const std::string& name, const std::string& detail,
                         const Recording& recording, const GaitTable& gaits, const PlanFor& plan_for) {
  Recorded out;
  const std::vector<BodyKey> keys = KeysOfBody(recording.body);
  if (keys.size() < 2) return out;
  const int fps = std::max(1, doc->film().fps);
  doc->Stop();
  doc->EditShot(kLabel, kGesture);
  if (!ItemOf(doc->shot(), item, ItemKind::Actor)) {
    item = doc->AddItem(ItemKind::Actor, name.empty() ? std::string("You") : name, kGesture, false);
    if (Item* made = doc->EditItem(item, kLabel, kGesture)) {
      made->kit = kit;
      made->detail = detail;
    }
  }
  Walk walk;
  walk.start = 0;
  walk.name = NextRecordingName(doc->shot());
  walk.take = keys;
  walk.jumps = JumpsOfBody(recording.body);   // and where they jumped
  walk.climbs = ClimbsOfBody(recording.body);   // and climbed
  walk.body = MovementFrom(recording, recording.body.front().seconds);
  out.name = walk.name;
  if (Item* actor = doc->EditItem(item, kLabel, kGesture)) {
    for (int i = 0; i < 3; ++i) actor->position[i] = keys.front().place[static_cast<size_t>(i)];
    actor->marked = true;
    actor->heading = keys.front().heading * kDegrees;
    actor->faced = true;
    actor->hidden = false;
    if (!actor->custom) actor->outfit = std::max(0, recording.outfit);   // a C Actor keeps its person
    actor->walks.clear();
    actor->walks.push_back(std::move(walk));
    actor->rides = actor->seat = actor->rides_from = 0;   // on foot all along: out of what an earlier recording drove
    actor->rides_until = -1;
    actor->seat_body = {};
    actor->seat_body_at = 0;
    actor->perch = 0;   // and off a vehicle's hood or roof: it walks the recording (core/car_perch.h)
    actor->perch_spot.clear();
  }
  out.frames = std::max(RecordingFrames(recording.seconds, fps), WalksEnd(WalkBlocksOf(*ItemOf(doc->shot(), item, ItemKind::Actor), fps, gaits)));
  std::vector<int> by_key;
  AddOthers(doc, recording, out.name, fps, &out.others, &by_key);
  AddGun(doc, recording, item, fps, by_key);
  out.player_view = AddPlayerView(doc, recording, out.name, fps);
  doc->EditShot(kLabel, kGesture)->length = LengthAfterRecording(doc->shot(), item, out.frames, fps, gaits, plan_for);
  doc->EndGesture();
  doc->SetPlayhead(0);
  out.item = item;
  return out;
}

}  // namespace gta6d
