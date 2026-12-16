#include "core/recording.h"

#include <algorithm>
#include <cmath>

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

int LengthAfterRecording(const Shot& shot, int item, int frames, int fps, const GaitTable& gaits) {
  int length = std::max(2, frames);
  for (const Item& other : shot.items) {
    if (other.id == item) continue;
    if (!other.walks.empty()) length = std::max(length, WalksEnd(WalkBlocksOf(other, fps, gaits)));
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

// What the person walked of these samples, as a take's keys: none for under kWalkedToTheVehicle (standing
// beside a vehicle and getting in or out is no walk).
std::vector<BodyKey> WalkedKeys(const std::vector<BodySample>& samples) {
  std::vector<BodyKey> keys = KeysOfBody(samples);
  float gone = 0;
  for (size_t i = 1; i < keys.size(); ++i) {
    gone += std::hypot(keys[i].place[0] - keys[i - 1].place[0], keys[i].place[2] - keys[i - 1].place[2]);
  }
  if (gone < kWalkedToTheVehicle) keys.clear();
  return keys;
}

// The people and the traffic around the person (Recording::others) as items of the shot, in the step under
// way: each in the scene only while its take plays (Item::passing), the take named for the recording.
void AddOthers(Document* doc, const Recording& recording, const std::string& name, int fps, std::vector<int>* made) {
  if (recording.others.empty()) return;
  std::vector<BodySample> path = recording.body;
  path.insert(path.end(), recording.car.begin(), recording.car.end());
  for (const KeptOther& kept : KeptOthers(recording.others, path)) {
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
      item->walks.push_back(std::move(walk));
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

}  // namespace

Recorded AddRecordedDrive(Document* doc, int item, const std::string& kit, const std::string& title, const std::string& version,
                          const Recording& recording, const GaitTable& gaits, const RecordedDriver* driver) {
  Recorded out;
  const std::vector<BodyKey> keys = KeysOfBody(recording.car);
  if (keys.size() < 2) return out;
  const int fps = std::max(1, doc->film().fps);
  doc->Stop();
  doc->EditShot(kLabel, kGesture);   // the step is named for the recording, not for the item it adds
  if (!ItemOf(doc->shot(), item, ItemKind::Vehicle)) {
    item = doc->AddItem(ItemKind::Vehicle, title.empty() ? std::string("Vehicle") : title, kGesture, false);
    if (Item* made = doc->EditItem(item, kLabel, kGesture)) {
      made->kit = kit;
      made->detail = version;
    }
  }
  Drive drive;
  // A drive begun with the recording starts the film: the first sample comes a tick or two after the
  // clock, and those frames would stand as a gap before the bar.
  drive.start = recording.car_from < kFromTheStart ? 0 : static_cast<int>(std::lround(recording.car_from * fps));
  drive.name = NextRecordingName(doc->shot());
  drive.take = keys;
  out.name = drive.name;
  out.start = drive.start;
  if (Item* vehicle = doc->EditItem(item, kLabel, kGesture)) {
    // It stands where the drive began: a take is played from where its vehicle stands.
    for (int i = 0; i < 3; ++i) vehicle->position[i] = keys.front().place[static_cast<size_t>(i)];
    vehicle->heading = keys.front().heading * kDegrees;
    vehicle->hidden = false;
    vehicle->engine = true;
    vehicle->drives.clear();
    vehicle->drives.push_back(std::move(drive));
  }
  out.frames = std::max(RecordingFrames(recording.seconds, fps), DrivesEnd(DriveBlocks(*ItemOf(doc->shot(), item, ItemKind::Vehicle), fps)));
  if (driver) {
    int actor = driver->item;
    const Item* had = ItemOf(doc->shot(), actor, ItemKind::Actor);
    if (!had || had->kit != driver->kit) {
      actor = doc->AddItem(ItemKind::Actor, driver->name.empty() ? std::string("You") : driver->name, kGesture, false);
      if (Item* made = doc->EditItem(actor, kLabel, kGesture)) {
        made->kit = driver->kit;
        made->detail = driver->detail;
      }
    }
    // What the person did on foot before the vehicle's first sample.
    std::vector<BodySample> before;
    if (!recording.car.empty()) {
      for (const BodySample& sample : recording.body) {
        if (sample.seconds < recording.car.front().seconds) before.push_back(sample);
      }
    }
    // And after its last: they got out, and what they did on foot then. The frame they were out at counts
    // on the recording's clock (the vehicle's first sample was `car_from` into it).
    std::vector<BodySample> after;
    if (!recording.car.empty()) {
      for (const BodySample& sample : recording.body) {
        if (sample.seconds > recording.car.back().seconds) after.push_back(sample);
      }
    }
    const int out_at = after.empty() ? -1
                                     : static_cast<int>(std::lround((after.front().seconds - recording.car.front().seconds + recording.car_from) * fps));
    std::vector<BodyKey> walked = WalkedKeys(before);
    std::vector<BodyKey> walked_on = WalkedKeys(after);
    if (const int other = RiderOn(doc->shot(), item, 0, actor); other != 0) {
      if (Item* edit = doc->EditItem(other, kLabel, kGesture)) {
        edit->rides = edit->seat = edit->rides_from = 0;
        edit->rides_until = -1;
      }
    }
    const int start = out.start;
    if (Item* edit = doc->EditItem(actor, kLabel, kGesture)) {
      // He stands where the person began on foot; with nothing of that, where the vehicle does.
      const BodyKey& first = keys.front();
      for (int i = 0; i < 3; ++i) edit->position[i] = before.empty() ? first.place[static_cast<size_t>(i)] : before.front().place[static_cast<size_t>(i)];
      edit->heading = (before.empty() ? first.heading : before.front().heading) * kDegrees;
      edit->marked = true;
      edit->faced = true;
      edit->hidden = false;
      edit->outfit = std::max(0, recording.outfit);
      edit->walks.clear();
      if (!walked.empty()) {
        Walk walk;
        walk.start = 0;
        walk.name = out.name;   // one recording: the walk and the drive have its name
        walk.take = std::move(walked);
        walk.jumps = JumpsOfBody(before);
        edit->walks.push_back(std::move(walk));
      }
      edit->rides = item;
      edit->seat = 0;
      edit->rides_from = start;
      // Out of it before the recording ended: out at that frame, and on from there as they went.
      edit->rides_until = out_at > start ? out_at : -1;
      if (edit->rides_until >= 0 && !walked_on.empty()) {
        Walk walk;
        walk.start = edit->rides_until;
        walk.name = out.name;
        walk.take = std::move(walked_on);
        walk.jumps = JumpsOfBody(after);
        edit->walks.push_back(std::move(walk));
      }
    }
    out.driver = actor;
  }
  AddOthers(doc, recording, out.name, fps, &out.others);
  doc->EditShot(kLabel, kGesture)->length = LengthAfterRecording(doc->shot(), item, out.frames, fps, gaits);
  doc->EndGesture();
  doc->SetPlayhead(0);
  out.item = item;
  return out;
}

Recorded AddRecordedWalk(Document* doc, int item, const std::string& kit, const std::string& name, const std::string& detail,
                         const Recording& recording, const GaitTable& gaits) {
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
  out.name = walk.name;
  if (Item* actor = doc->EditItem(item, kLabel, kGesture)) {
    for (int i = 0; i < 3; ++i) actor->position[i] = keys.front().place[static_cast<size_t>(i)];
    actor->marked = true;
    actor->heading = keys.front().heading * kDegrees;
    actor->faced = true;
    actor->hidden = false;
    actor->outfit = std::max(0, recording.outfit);
    actor->walks.clear();
    actor->walks.push_back(std::move(walk));
    actor->rides = actor->seat = actor->rides_from = 0;   // on foot all along: out of what an earlier recording drove
    actor->rides_until = -1;
  }
  out.frames = std::max(RecordingFrames(recording.seconds, fps), WalksEnd(WalkBlocksOf(*ItemOf(doc->shot(), item, ItemKind::Actor), fps, gaits)));
  AddOthers(doc, recording, out.name, fps, &out.others);
  doc->EditShot(kLabel, kGesture)->length = LengthAfterRecording(doc->shot(), item, out.frames, fps, gaits);
  doc->EndGesture();
  doc->SetPlayhead(0);
  out.item = item;
  return out;
}

}  // namespace gta6d
