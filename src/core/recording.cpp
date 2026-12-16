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
    std::vector<BodyKey> walked = KeysOfBody(before);
    float gone = 0;
    for (size_t i = 1; i < walked.size(); ++i) {
      gone += std::hypot(walked[i].place[0] - walked[i - 1].place[0], walked[i].place[2] - walked[i - 1].place[2]);
    }
    if (gone < kWalkedToTheVehicle) walked.clear();
    if (const int other = RiderOn(doc->shot(), item, 0, actor); other != 0) {
      if (Item* edit = doc->EditItem(other, kLabel, kGesture)) edit->rides = edit->seat = edit->rides_from = 0;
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
        edit->walks.push_back(std::move(walk));
      }
      edit->rides = item;
      edit->seat = 0;
      edit->rides_from = start;
    }
    out.driver = actor;
  }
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
  }
  out.frames = std::max(RecordingFrames(recording.seconds, fps), WalksEnd(WalkBlocksOf(*ItemOf(doc->shot(), item, ItemKind::Actor), fps, gaits)));
  doc->EditShot(kLabel, kGesture)->length = LengthAfterRecording(doc->shot(), item, out.frames, fps, gaits);
  doc->EndGesture();
  doc->SetPlayhead(0);
  out.item = item;
  return out;
}

}  // namespace gta6d
