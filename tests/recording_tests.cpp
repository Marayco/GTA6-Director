#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/camera_track.h"
#include "core/drive_plan.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recording.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

BodySample At(double seconds, float x, float y, float z, float heading = 0, float pitch = 0, float roll = 0) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {x, y, z};
  sample.heading = heading;
  sample.pitch = pitch;
  sample.roll = roll;
  return sample;
}

// A drive of `seconds`: it stands a second, then goes along -z at 10 m/s, sampled 30 times a second, the
// clock beginning at any number.
Recording ADrive(double seconds, double clock = 500.0) {
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i <= static_cast<int>(seconds * 30); ++i) {
    const double t = i / 30.0;
    const float gone = t < 1 ? 0.0f : static_cast<float>((t - 1) * 10);
    recording.car.push_back(At(clock + t, 100, 5, 200 - gone, 0, t < 1 ? 0.0f : 0.02f, 0));
  }
  return recording;
}

Recording AWalk(double seconds) {
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i <= static_cast<int>(seconds * 30); ++i) {
    const double t = i / 30.0;
    recording.body.push_back(At(9.0 + t, 10 + static_cast<float>(t) * 1.5f, 2, 20, 1.0f));
  }
  return recording;
}

const Item* Find(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

int Cameras(const Document& doc) {
  int count = 0;
  for (const Item& item : doc.shot().items) count += item.kind == ItemKind::Camera ? 1 : 0;
  return count;
}

void TestTheFilmIsAsLongAsTheRecording() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  CHECK(doc.shot().length != 20 * fps);
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(20.0), MeasuredGaits());
  CHECK(made.item > 0 && made.frames == 20 * fps);
  CHECK(doc.shot().length == 20 * fps);
  CHECK(doc.playhead() == 0 && !doc.playing());
  // A shorter one after it on the same vehicle: the film is that long then.
  const Recorded again = AddRecordedDrive(&doc, made.item, "", "", "", ADrive(8.0), MeasuredGaits());
  CHECK(again.item == made.item && doc.shot().length == 8 * fps);
}

// A recording is not a row of keys: no camera is made, no item gets a key, and the
// recording is one drive on the vehicle's row.
void TestARecordingIsOneBarAndNoKeys() {
  Document doc(GameFilm());
  const int cameras = Cameras(doc);
  const size_t items = doc.shot().items.size();
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(12.0), MeasuredGaits());
  CHECK(doc.shot().items.size() == items + 1 && Cameras(doc) == cameras);
  const Item* car = Find(doc, made.item);
  CHECK(car && car->kind == ItemKind::Vehicle && car->kit == "Vehicles/Sports/banshee/Banshee" && car->name == "Banshee");
  CHECK(car && car->keys.empty() && car->views.empty());
  CHECK(car && car->drives.size() == 1 && car->drives[0].start == 0 && car->drives[0].name == "Recording 1");
  CHECK(made.name == "Recording 1" && made.start == 0);
  const std::vector<DriveBlock> blocks = car ? DriveBlocks(*car, doc.film().fps) : std::vector<DriveBlock>();
  CHECK(blocks.size() == 1 && blocks[0].start == 0 && blocks[0].frames == 12 * doc.film().fps);
  // One undo step takes all of it back, and it is named for the recording (the lab said "Add vehicle").
  const int length = GameFilm().shots[0].length;
  CHECK(doc.UndoLabel() == "Record");
  CHECK(doc.Undo());
  CHECK(doc.shot().items.size() == items && doc.shot().length == length && !doc.CanUndo());
}

// The vehicle stands where the drive began, and the film has it where the person drove it at each moment,
// rising and leaning as it did.
void TestTheVehicleGoesWhereThePersonDroveIt() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(6.0), MeasuredGaits());
  const Item* car = Find(doc, made.item);
  CHECK(car && car->position[0] == 100 && car->position[1] == 5 && car->position[2] == 200 && car->heading == 0);
  DriveBakery bakery;
  const std::shared_ptr<const DriveTracks> tracks = bakery.Get(doc, DriveWorld());
  const std::shared_ptr<const DriveTrack> track = TrackOf(*tracks, made.item);
  CHECK(track != nullptr);
  if (!track) return;
  const VehiclePose standing = TrackAt(*track, 0.5 * fps);
  CHECK(std::fabs(standing.position[2] - 200) < 0.01f && standing.pitch == 0);
  const VehiclePose going = TrackAt(*track, 3.0 * fps);
  CHECK(std::fabs(going.position[0] - 100) < 0.01f && std::fabs(going.position[2] - 180) < 0.05f);
  CHECK(std::fabs(going.position[1] - (5 + kVehicleRest)) < 0.01f);
  CHECK(std::fabs(going.pitch - 0.02f) < 1e-4f && going.bank == 0);
  float velocity[3] = {}, spin[3] = {};
  TrackMotion(*track, 3.0 * fps, fps, velocity, spin);
  CHECK(std::fabs(velocity[2] + 10) < 0.2f && std::fabs(velocity[0]) < 0.05f);
  const VehiclePose ended = TrackAt(*track, 6.0 * fps);
  CHECK(std::fabs(ended.position[2] - 150) < 0.05f);
}

// A drive that began some way into the recording (the person got in then) begins there on the timeline;
// the film is still as long as the whole recording.
void TestADriveBegunLaterStartsLater() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = ADrive(5.0);
  recording.seconds = 9.0;
  recording.car_from = 4.0;
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
  const Item* car = Find(doc, made.item);
  CHECK(made.start == 4 * fps && car && car->drives.size() == 1 && car->drives[0].start == 4 * fps);
  CHECK(doc.shot().length == 9 * fps);
}

// The first sample comes a tick or two after the recording's clock began (in the game: 0.03 s, and the bar
// began at frame 2 with a gap before it, 2026-12-16). Such a drive begins the film.
void TestADriveBegunWithTheRecordingStartsTheFilm() {
  Document doc(GameFilm());
  Recording recording = ADrive(5.0);
  recording.car_from = 0.04;
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
  const Item* car = Find(doc, made.item);
  CHECK(made.start == 0 && car && car->drives.size() == 1 && car->drives[0].start == 0);
}

// A vehicle recorded from a slope stands on it nose up before its drive sets off, as it stood when the
// recording began: level at the mark it would tip over at the drive's first frame.
void TestAVehicleStandsAsItStoodBeforeItsDrive() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording;
  recording.seconds = 8.0;
  recording.car_from = 3.0;
  for (int i = 0; i <= 150; ++i) {
    const double t = i / 30.0;
    recording.car.push_back(At(70 + t, 100, 5, 200 - static_cast<float>(t) * 8, 0, 0.2f, -0.05f));
  }
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
  CHECK(made.start == 3 * fps);
  DriveBakery bakery;
  const std::shared_ptr<const DriveTracks> tracks = bakery.Get(doc, DriveWorld());
  const std::shared_ptr<const DriveTrack> track = TrackOf(*tracks, made.item);
  CHECK(track != nullptr);
  if (!track) return;
  const VehiclePose before = TrackAt(*track, fps);
  const VehiclePose first = TrackAt(*track, made.start);
  CHECK(std::fabs(before.pitch - 0.2f) < 1e-3f && std::fabs(before.bank + 0.05f) < 1e-3f);
  CHECK(std::fabs(first.pitch - before.pitch) < 1e-3f && std::fabs(first.bank - before.bank) < 1e-3f);
  for (int i = 0; i < 4; ++i) CHECK(std::fabs(before.rotation[i] - first.rotation[i]) < 1e-3f);
}

// On foot all along: an actor in the person's place walks the recording, one bar, and the film is as long.
void TestARecordingOnFootIsAnActorsWalk() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const int cameras = Cameras(doc);
  CHECK(!IsRecordedDrive(AWalk(7.0)) && IsRecordedDrive(ADrive(7.0)));
  Recording walked = AWalk(7.0);
  walked.outfit = 12;
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", walked, MeasuredGaits());
  const Item* you = Find(doc, made.item);
  // It wears what the person's character wore.
  CHECK(you && you->outfit == 12);
  CHECK(you && you->kind == ItemKind::Actor && you->name == "You" && you->kit == "player_story000_00" && you->detail == "Lucia");
  CHECK(you && you->marked && you->faced && you->position[0] == 10 && std::fabs(you->heading - 57.29578f) < 1e-3f);
  CHECK(you && you->walks.size() == 1 && you->walks[0].start == 0 && you->walks[0].name == "Recording 1" && IsTake(you->walks[0]));
  CHECK(you && you->keys.empty() && Cameras(doc) == cameras);
  CHECK(doc.shot().length == 7 * fps);
  // Recorded again, the same actor has the new one and only that.
  const Recorded again = AddRecordedWalk(&doc, made.item, "", "", "", AWalk(3.0), MeasuredGaits());
  const Item* same = Find(doc, again.item);
  CHECK(again.item == made.item && same && same->walks.size() == 1 && same->walks[0].name == "Recording 2");
  CHECK(doc.shot().length == 3 * fps);
}

// Another item's recording that runs longer keeps the film that long: recording a second car does not cut
// the first one's drive short.
void TestAnEarlierRecordingIsNotCutShort() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Recorded first = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(15.0), MeasuredGaits());
  const Recorded second = AddRecordedDrive(&doc, 0, "Vehicles/Sports/growler/Growler", "Growler", "", ADrive(6.0), MeasuredGaits());
  CHECK(first.item != second.item && second.name == "Recording 2");
  CHECK(doc.shot().length == 15 * fps);
  CHECK(LengthAfterRecording(doc.shot(), second.item, 6 * fps, fps, MeasuredGaits()) == 15 * fps);
  CHECK(LengthAfterRecording(doc.shot(), first.item, 4 * fps, fps, MeasuredGaits()) == 6 * fps);
}

void TestARecordingWithNothingInItChangesNothing() {
  Document doc(GameFilm());
  const size_t items = doc.shot().items.size();
  Recording empty;
  empty.seconds = 5;
  CHECK(AddRecordedDrive(&doc, 0, "k", "t", "", empty, MeasuredGaits()).item == 0);
  CHECK(AddRecordedWalk(&doc, 0, "k", "n", "", empty, MeasuredGaits()).item == 0);
  CHECK(doc.shot().items.size() == items && !doc.CanUndo());
  CHECK(RecordingFrames(0, 60) == 2 && RecordingFrames(1.0, 60) == 60 && RecordingFrames(1.004, 60) == 61);
}

// The tilt of a recorded drive is kept by a saved film; a walk's take stays five numbers a key.
void TestASavedFilmKeepsTheDrive() {
  Document doc(GameFilm());
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", ADrive(4.0), MeasuredGaits());
  const Recorded walk = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", AWalk(4.0), MeasuredGaits());
  const std::string text = FilmToText(doc.film());
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error));
  const Item* car = nullptr;
  const Item* you = nullptr;
  for (const Item& item : read.shots[0].items) {
    if (item.id == made.item) car = &item;
    if (item.id == walk.item) you = &item;
  }
  const Item* was = Find(doc, made.item);
  CHECK(car && was && car->drives.size() == 1 && car->drives[0].take.size() == was->drives[0].take.size());
  CHECK(car && car->drives[0].name == "Recording 1" && std::fabs(car->drives[0].take.back().pitch - 0.02f) < 1e-5f);
  CHECK(you && you->walks.size() == 1 && you->walks[0].take.back().pitch == 0);
}

// The person's jumps (IS_PED_JUMPING each tick): each jump the moment it began, on the take's clock. Fails if a
// jump is counted for every tick in it, one under way when the recording began counts, or a sample out of
// order makes one.
void TestJumpsAreWhereTheyBegan() {
  Recording walked = AWalk(7.0);
  for (BodySample& sample : walked.body) {
    const double t = sample.seconds - 9.0;
    sample.jumping = (t >= 2.0 - 1e-9 && t < 2.6) || (t >= 4.5 - 1e-9 && t < 5.1);
  }
  const std::vector<float> jumps = JumpsOfBody(walked.body);
  CHECK(jumps.size() == 2);
  if (jumps.size() == 2) CHECK(std::fabs(jumps[0] - 2.0f) < 1e-3f && std::fabs(jumps[1] - 4.5f) < 1e-3f);
  // A jump under way at the start is none; nor is a sample that goes back in time.
  std::vector<BodySample> begun = walked.body;
  for (size_t i = 0; i < 6; ++i) begun[i].jumping = true;
  CHECK(JumpsOfBody(begun).size() == 2);
  std::vector<BodySample> back = {At(1.0, 0, 0, 0), At(2.0, 1, 0, 0), At(1.5, 1, 0, 0), At(3.0, 2, 0, 0)};
  back[2].jumping = true;
  CHECK(JumpsOfBody(back).empty());
  CHECK(JumpsOfBody({}).empty());
}

// The film plays a jump when the playhead goes over its moment while playing; put there, or gone back, it
// plays none. Fails if a jump is played twice, or for a playhead moved by hand.
void TestAJumpIsPlayedWhenTheFilmGoesOverIt() {
  const std::vector<float> jumps = {1.0f, 2.0f};
  CHECK(JumpsPlayed(jumps, 0.95, 1.0) == 1);
  CHECK(JumpsPlayed(jumps, 1.0, 1.05) == 0);
  CHECK(JumpsPlayed(jumps, 0.6, 1.0) == 1);
  CHECK(JumpsPlayed(jumps, 1.5, 2.0) == 1);
  CHECK(JumpsPlayed(jumps, -1.0, 1.0) == 0);    // nothing played before
  CHECK(JumpsPlayed(jumps, 0.4, 1.1) == 0);     // leapt there
  CHECK(JumpsPlayed(jumps, 2.1, 1.9) == 0);     // went back
  CHECK(JumpsPlayed({}, 0.9, 1.1) == 0);
}

// A recording on foot keeps its jumps with its walk, and so does a saved film; a file's jumps out of the take
// or out of order are left out. Fails if the actor's walk loses the jumps, or a bad one is read.
void TestARecordedWalkKeepsItsJumps() {
  Document doc(GameFilm());
  Recording walked = AWalk(4.0);
  for (BodySample& sample : walked.body) {
    const double t = sample.seconds - 9.0;
    sample.jumping = t >= 1.5 - 1e-9 && t < 2.0;
  }
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", walked, MeasuredGaits());
  const Item* you = Find(doc, made.item);
  CHECK(you && you->walks.size() == 1 && you->walks[0].jumps.size() == 1);
  if (you && !you->walks.empty() && !you->walks[0].jumps.empty()) CHECK(std::fabs(you->walks[0].jumps[0] - 1.5f) < 1e-3f);
  Film film = doc.film();
  for (Item& item : film.shots[0].items) {
    if (item.id == made.item && !item.walks.empty()) item.walks[0].jumps = {-1.0f, 0.5f, 0.4f, 1.5f, 99.0f};
  }
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &read, &error));
  const Item* again = nullptr;
  for (const Item& item : read.shots[0].items) {
    if (item.id == made.item) again = &item;
  }
  CHECK(again && again->walks.size() == 1 && again->walks[0].jumps == std::vector<float>({0.5f, 1.5f}));
  // A take with no jumps writes none.
  CHECK(FilmToText(GameFilm()).find("jumps") == std::string::npos);
}

// A recorded drive's walks, before the person got in and after they got out, keep their jumps, each on its
// own walk's clock. Fails if a jump lands on the wrong walk or at the recording's time.
void TestADrivesWalksKeepTheirJumps() {
  Document doc(GameFilm());
  Recording recording = ADrive(6.0, 500.0);
  for (int k = 0; k < 90; ++k) {   // on foot for three seconds before the vehicle, a jump a second in
    BodySample sample = At(497.0 + k / 30.0, 90 + k * 0.05f, 5, 200);
    sample.jumping = k >= 30 && k < 45;
    recording.body.push_back(sample);
  }
  for (int k = 1; k <= 90; ++k) {   // and three after it, a jump at 507 s
    BodySample sample = At(506.0 + k / 30.0, 100 + k * 0.05f, 5, 140);
    sample.jumping = k >= 30 && k < 45;
    recording.body.push_back(sample);
  }
  recording.seconds = 12;
  RecordedDriver driver;
  driver.kit = "player_story000_00";
  driver.name = "You";
  const Recorded made = AddRecordedDrive(&doc, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
  const Item* you = Find(doc, made.driver);
  CHECK(you && you->walks.size() == 2);
  if (you && you->walks.size() == 2) {
    CHECK(you->walks[0].jumps.size() == 1 && you->walks[1].jumps.size() == 1);
    if (!you->walks[0].jumps.empty()) CHECK(std::fabs(you->walks[0].jumps[0] - 1.0f) < 1e-3f);
    if (!you->walks[1].jumps.empty()) CHECK(std::fabs(you->walks[1].jumps[0] - (1.0f - 1.0f / 30.0f)) < 1e-3f);
  }
}

}  // namespace

// What the game showed while the person played is a camera of the film, the player view.
void TestARecordingHasItsPlayerView() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording walked = AWalk(4.0);
  for (int i = 0; i <= 120; ++i) {
    PlayedView seen;
    const double t = i / 30.0;
    seen.frame = t;   // seconds into the recording
    seen.position[0] = 10 + static_cast<float>(t);
    seen.position[1] = 3.6f;
    seen.position[2] = 15;
    seen.yaw = 0.5f * static_cast<float>(t);
    seen.pitch = -0.1f;
    seen.fov = 45;
    walked.views.push_back(seen);
  }
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", walked, MeasuredGaits());
  const Item* view = Find(doc, made.player_view);
  CHECK(view && view->kind == ItemKind::Camera && IsPlayerView(*view));
  CHECK(view && view->name == "Player view" && view->detail == "Recording 1" && view->keys.empty());
  CHECK(view && view->played.size() == 121 && std::fabs(view->played.back().frame - 4.0 * fps) < 1e-6);
  int first = -1, last = -1;
  CHECK(view && CameraSpan(*view, &first, &last) && first == 0 && last == 4 * fps);
  // It plays its moments as its path: halfway through, where the game's camera was then.
  FlyPose pose;
  float fov = 0;
  CHECK(view && PathOf(*view, fps).Sample(2.0f, &pose, &fov));
  CHECK(std::fabs(pose.position[0] - 12.0f) < 0.01f && std::fabs(pose.yaw - 1.0f) < 0.01f && std::fabs(fov - 45) < 0.01f);
  // A cinematic plays it from its first moment to its last.
  CHECK(view && CinematicCamera(doc.shot(), view->id) == view);
  doc.Select(made.player_view);
  CHECK(doc.PlayCinematic() && doc.playing() && doc.cinematic());
  doc.Stop();
  // It takes no keys: no camera path is put on it.
  CHECK(!doc.KeyCamera(made.player_view, CameraView{}) && !doc.ToggleKey());
  CHECK(Find(doc, made.player_view)->keys.empty());
  // Saved and opened again, it is the same.
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error));
  const Item* back = nullptr;
  for (const Item& item : read.shots[0].items) {
    if (item.id == made.player_view) back = &item;
  }
  CHECK(back && back->played.size() == 121 && std::fabs(back->played[60].position[0] - 12.0f) < 1e-4f &&
        std::fabs(back->played[60].frame - 2.0 * fps) < 1e-6);
  // A second recording has a second player view.
  Recording again = AWalk(2.0);
  again.views = std::vector<PlayedView>(walked.views.begin(), walked.views.begin() + 61);
  const Recorded second = AddRecordedWalk(&doc, made.item, "", "", "", again, MeasuredGaits());
  const Item* other = Find(doc, second.player_view);
  CHECK(other && other->name == "Player view 2" && other->detail == "Recording 2");
  // Undone, the recording and its player view go together.
  CHECK(doc.Undo() && !Find(doc, second.player_view) && Find(doc, made.player_view));
  // A recording the game showed nothing of has none.
  const Recorded none = AddRecordedWalk(&doc, 0, "k", "n", "", AWalk(2.0), MeasuredGaits());
  CHECK(none.item != 0 && none.player_view == 0);
}

int main() {
  TestTheFilmIsAsLongAsTheRecording();
  TestARecordingIsOneBarAndNoKeys();
  TestTheVehicleGoesWhereThePersonDroveIt();
  TestADriveBegunLaterStartsLater();
  TestADriveBegunWithTheRecordingStartsTheFilm();
  TestAVehicleStandsAsItStoodBeforeItsDrive();
  TestARecordingOnFootIsAnActorsWalk();
  TestAnEarlierRecordingIsNotCutShort();
  TestARecordingWithNothingInItChangesNothing();
  TestASavedFilmKeepsTheDrive();
  TestJumpsAreWhereTheyBegan();
  TestAJumpIsPlayedWhenTheFilmGoesOverIt();
  TestARecordedWalkKeepsItsJumps();
  TestADrivesWalksKeepTheirJumps();
  TestARecordingHasItsPlayerView();
  return test::Finish("recording_tests");
}
