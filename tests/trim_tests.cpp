#include <cmath>
#include <vector>

#include "check.h"
#include "core/act_clips.h"
#include "core/camera_path.h"
#include "core/camera_track.h"
#include "core/drive_plan.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/look_track.h"
#include "core/trim.h"
#include "core/walk_plan.h"
#include "core/wreck_lead.h"

using namespace gta6d;

#define CHECK_NEAR(a, b, within) CHECK(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (within))

// Trimming the film to a stretch: core/trim.h.

namespace {

constexpr int kFps = 60;

// A take that goes 1 m a second along +x for `seconds`, a key every half second, facing 0.
std::vector<BodyKey> StraightTake(double seconds) {
  std::vector<BodyKey> take;
  for (double t = 0; t <= seconds + 1e-9; t += 0.5) {
    BodyKey key;
    key.seconds = static_cast<float>(t);
    key.place = {static_cast<float>(t), 0.0f, 0.0f};
    key.heading = 0;
    take.push_back(key);
  }
  return take;
}

Item Recorded(int id, double seconds) {
  Item actor;
  actor.id = id;
  actor.kind = ItemKind::Actor;
  actor.name = "Actor";
  actor.marked = true;
  Walk walk;
  walk.start = 0;
  walk.name = "Recording 1";
  walk.take = StraightTake(seconds);
  walk.jumps = {1.0f, 4.0f, 9.5f};
  actor.walks.push_back(walk);
  return actor;
}

Shot OneShot(int length) {
  Shot shot;
  shot.id = 1;
  shot.name = "Shot";
  shot.length = length;
  return shot;
}

// The take is cut to the stretch: the actor stands at frame 0 where the take had him at the cut, and goes on from
// there along the rest of it, at the same places at the same moments. Fails if he starts back at the take's first
// place, or the take keeps the part cut away.
void ATakeIsCutAndTheActorStartsWhereItHadHim() {
  Shot shot = OneShot(600);
  shot.items.push_back(Recorded(2, 10.0));
  const GaitTable gaits = MeasuredGaits();
  const Item before = shot.items[0];
  CHECK(TrimShot(&shot, 120, 479, kFps, gaits));
  CHECK(shot.length == 360);
  const Item& actor = shot.items[0];
  CHECK_NEAR(actor.position[0], 2.0, 1e-4);
  CHECK(actor.walks.size() == 1);
  CHECK(actor.walks[0].start == 0);
  CHECK_NEAR(TakeSeconds(actor.walks[0].take), 6.0, 1e-4);
  for (int frame = 0; frame < 360; frame += 30) {
    const Stand now = StandOf(actor, frame, kFps, gaits);
    const Stand then = StandOf(before, frame + 120, kFps, gaits);
    CHECK_NEAR(now.position[0], then.position[0], 0.01);
    CHECK_NEAR(now.position[2], then.position[2], 0.01);
  }
  // Its jumps in the stretch, on the new clock: the one at 1 s was cut away, 4 s is 2 s in, 9.5 s is past it.
  CHECK(actor.walks[0].jumps.size() == 1);
  CHECK_NEAR(actor.walks[0].jumps[0], 2.0, 1e-4);
}

// Cut only at its end, the actor's mark stays.
void TrimmedAtTheEndTheMarkStays() {
  Shot shot = OneShot(600);
  shot.items.push_back(Recorded(2, 10.0));
  CHECK(TrimShot(&shot, 0, 299, kFps, MeasuredGaits()));
  CHECK(shot.length == 300);
  CHECK_NEAR(shot.items[0].position[0], 0.0, 1e-6);
  CHECK_NEAR(TakeSeconds(shot.items[0].walks[0].take), 5.0, 1e-3);
}

// A passer-by of the recording nowhere in the stretch goes from the film, and one riding only a vehicle that went
// goes with it; one in the stretch stays.
void APasserByOutOfTheStretchGoes() {
  Shot shot = OneShot(600);
  Item early = Recorded(2, 1.0);   // walks frames 0 to 60
  early.passing = true;
  Item late = Recorded(3, 1.0);
  late.passing = true;
  late.walks[0].start = 300;
  Item car;
  car.id = 4;
  car.kind = ItemKind::Vehicle;
  car.passing = true;
  car.kit = "banshee";
  Drive drive;
  drive.start = 0;
  drive.take = StraightTake(1.0);
  car.drives.push_back(drive);
  Item rider;
  rider.id = 5;
  rider.kind = ItemKind::Actor;
  rider.passing = true;
  rider.rides = 4;
  shot.items = {early, late, car, rider};
  CHECK(TrimShot(&shot, 120, 479, kFps, MeasuredGaits()));
  CHECK(shot.items.size() == 1);
  CHECK(shot.items[0].id == 3);
  CHECK(shot.items[0].walks[0].start == 180);
}

// Nor is one of them named any more by those who stay. Fails if an aim is still at them: it is none in the editor, and one at their
// place in the film's file.
void WhoGoesIsNamedNoMore() {
  Shot shot = OneShot(600);
  Item early = Recorded(2, 1.0);   // walks frames 0 to 60
  early.passing = true;
  Item shooter = Recorded(3, 10.0);
  shooter.gun.aims = {GunAim{30, 200, 2, {1, 2, 3}}, GunAim{250, 300, 4, {}}};
  shooter.gun.shots = {GunShot{150, 2, {1, 2, 3}}};
  Clip act;
  act.label = ActClipLabel("fight", 2);
  act.start = 100;
  act.length = 100;
  shooter.clips = {act};
  Item other = Recorded(4, 10.0);
  other.dies_at = 300;
  other.killed_by = 2;
  shot.items = {early, shooter, other};
  shot.dof_focus_actor = 2;
  CHECK(TrimShot(&shot, 120, 479, kFps, MeasuredGaits()));
  CHECK(shot.items.size() == 2 && shot.items[0].id == 3 && shot.dof_focus_actor == 0);
  const Gunplay& gun = shot.items[0].gun;
  CHECK(gun.aims.size() == 2 && gun.aims[0].target == 0 && gun.aims[0].at[1] == 2 && gun.aims[1].target == 4);
  CHECK(gun.shots.size() == 1 && gun.shots[0].target == 0 && shot.items[0].clips.empty());
  CHECK(shot.items[1].killed_by == 0 && shot.items[1].dies_at == 180);
}

// The gun of a recording and a death on the new clock. Fails if an aim or a shot is left at its old frame, or a
// person killed before the stretch is alive in it.
void TheGunAndTheDeadGoWithIt() {
  Shot shot = OneShot(600);
  Item shooter;
  shooter.id = 2;
  shooter.kind = ItemKind::Actor;
  shooter.gun.held = {GunHeld{0, 111}, GunHeld{50, 222}, GunHeld{300, 333}, GunHeld{500, 444}};
  shooter.gun.aims = {GunAim{100, 200, 7, {}}, GunAim{450, 520, 0, {}}};
  shooter.gun.shots = {GunShot{110, 7, {}}, GunShot{150, 7, {}}, GunShot{470, 0, {}}};
  Item dead_before;
  dead_before.id = 3;
  dead_before.kind = ItemKind::Actor;
  dead_before.dies_at = 100;
  Item dies_in;
  dies_in.id = 4;
  dies_in.kind = ItemKind::Actor;
  dies_in.dies_at = 300;
  Item dies_after;
  dies_after.id = 5;
  dies_after.kind = ItemKind::Actor;
  dies_after.dies_at = 550;
  shot.items = {shooter, dead_before, dies_in, dies_after};
  CHECK(TrimShot(&shot, 120, 479, kFps, MeasuredGaits()));
  const Gunplay& gun = shot.items[0].gun;
  CHECK(gun.held.size() == 2);
  CHECK(gun.held[0].frame == 0 && gun.held[0].weapon == 222);
  CHECK(gun.held[1].frame == 180 && gun.held[1].weapon == 333);
  CHECK(gun.aims.size() == 2);
  CHECK(gun.aims[0].from == 0 && gun.aims[0].until == 80 && gun.aims[0].target == 7);
  CHECK(gun.aims[1].from == 330 && gun.aims[1].until == 359);
  CHECK(gun.shots.size() == 2);
  CHECK(gun.shots[0].frame == 30 && gun.shots[1].frame == 350);
  CHECK(shot.items[1].dies_at == 0);
  CHECK(shot.items[2].dies_at == 180);
  CHECK(shot.items[3].dies_at == -1);
}

// Cut to begin at the very frame of a throw, what was thrown is known still. Fails if it is lost with the frames before.
void AThrowKeepsWhatWasThrown() {
  Shot shot = OneShot(600);
  Item thrower;
  thrower.id = 2;
  thrower.kind = ItemKind::Actor;
  thrower.gun.held = {GunHeld{0, 555}, GunHeld{120, 0}, GunHeld{150, 555}};
  thrower.gun.shots = {GunShot{120, 0, {1, 2, 3}}};
  shot.items = {thrower};
  CHECK(TrimShot(&shot, 120, 479, kFps, MeasuredGaits()));
  const Gunplay& gun = shot.items[0].gun;
  CHECK(gun.shots.size() == 1 && gun.shots[0].frame == 0 && gun.shots[0].weapon == 555 && gun.shots[0].at[1] == 2);
  CHECK(HeldAt(gun, 0, nullptr) == 0 && HeldAt(gun, 30, nullptr) == 555);
}

// An older film's camera goes to a key wider than any lens is now: cut before that key, it shows what it showed. Fails if the key at
// the cut has what is shown there: the lens opens slower all the way to it.
void AWiderLensThanThereIsKeepsItsCurve() {
  CameraView narrow, wide;
  narrow.fov = 40;
  wide.fov = 150;
  narrow.ease = wide.ease = KeyEase::Linear;
  Item camera;
  camera.id = 2;
  camera.kind = ItemKind::Camera;
  camera.keys = {0, 100};
  camera.views = {narrow, wide};
  Shot shot = OneShot(200);
  shot.items = {camera};
  CHECK(TrimShot(&shot, 0, 94, kFps, MeasuredGaits()));
  CHECK(shot.items[0].keys == (std::vector<int>{0, 94}));
  Item keyed = camera;   // or a key put on the curve there
  CHECK(InsertCameraKey(&keyed, 94, kFps) && keyed.keys == (std::vector<int>{0, 94, 100}));
  const auto lens = [](const Item& of, int frame) {
    FlyPose pose;
    float fov = 0;
    CHECK(PathOf(of, kFps).Sample(static_cast<float>(frame) / kFps, &pose, &fov));
    return fov;
  };
  CHECK_NEAR(lens(camera, 45), 89.5, 0.01);
  CHECK_NEAR(shot.items[0].views[1].fov, 143.4, 0.01);
  CHECK(lens(camera, 94) == kWidestLens && lens(shot.items[0], 94) == kWidestLens);   // and no picture of it is wider than there is
  for (int frame = 0; frame <= 100; ++frame) CHECK_NEAR(lens(keyed, frame), lens(camera, frame), 0.01);
  // The same of a new film's, whose handle takes the lens past it between two keys that are not: with handles a cut leaves the curve
  // as it is.
  camera.views[0].fov = 100;
  camera.views[1].fov = 120;
  camera.views[0].bends[static_cast<size_t>(ViewValue::Fov)] = KeyBend{0, 0, 2.0f, 0.5f};
  shot = OneShot(200);
  shot.items = {camera};
  keyed = camera;
  CHECK(lens(camera, 50) == kWidestLens && lens(camera, 10) < kWidestLens && lens(camera, 95) < kWidestLens);
  CHECK(TrimShot(&shot, 50, 150, kFps, MeasuredGaits()) && InsertCameraKey(&keyed, 50, kFps));
  for (int frame = 0; frame <= 100; ++frame) {
    CHECK_NEAR(lens(keyed, frame), lens(camera, frame), 0.05);
    if (frame >= 50) CHECK_NEAR(lens(shot.items[0], frame - 50), lens(camera, frame), 0.05);
  }
}

// A camera's path cut on both sides keeps a key at each cut with the view it had there; a Player view keeps its
// moments in the stretch, from frame 0.
void CamerasKeepTheirPathOverTheStretch() {
  Shot shot = OneShot(600);
  Item camera;
  camera.id = 2;
  camera.kind = ItemKind::Camera;
  camera.keys = {0, 300, 599};
  CameraView a, b, c;
  a.position[0] = 0;
  b.position[0] = 30;
  c.position[0] = 60;
  b.yaw = 0.5f;
  camera.views = {a, b, c};
  Item player;
  player.id = 3;
  player.kind = ItemKind::Camera;
  for (int frame = 0; frame < 600; frame += 2) {
    PlayedView seen;
    seen.frame = frame;
    seen.position[0] = static_cast<float>(frame);
    player.played.push_back(seen);
  }
  shot.items = {camera, player};
  const CameraPath before = PathOf(shot.items[0], kFps);
  CHECK(TrimShot(&shot, 121, 480, kFps, MeasuredGaits()));
  const Item& cut = shot.items[0];
  CHECK(cut.keys.size() == 3);
  CHECK(cut.keys.front() == 0 && cut.keys[1] == 179 && cut.keys.back() == 359);
  FlyPose pose;
  float fov = 0;
  CHECK(before.Sample(121.0f / kFps, &pose, &fov));
  CHECK_NEAR(cut.views.front().position[0], pose.position[0], 1e-3);
  CHECK(before.Sample(480.0f / kFps, &pose, &fov));
  CHECK_NEAR(cut.views.back().position[0], pose.position[0], 1e-3);
  const Item& view = shot.items[1];
  CHECK(IsPlayerView(view));
  CHECK(view.played.front().frame == 0.0);
  CHECK_NEAR(view.played.front().position[0], 121.0, 1e-3);
  CHECK(view.played.back().frame <= 359.0);
  for (size_t i = 1; i < view.played.size(); ++i) CHECK(view.played[i].frame > view.played[i - 1].frame);
}

// A Player view with few moments is cut between two of them on both sides: it goes on to the last frame, and one with none
// inside the stretch is still a Player view.
void APlayerViewGoesOnToTheLastFrame() {
  Item player;
  player.id = 3;
  player.kind = ItemKind::Camera;
  for (int frame = 0; frame <= 600; frame += 100) {
    PlayedView seen;
    seen.frame = frame;
    seen.position[0] = 0.02f * static_cast<float>(frame);
    player.played.push_back(seen);
  }
  for (const int last : {180, 350}) {
    Shot shot = OneShot(700);
    shot.items = {player};
    CHECK(TrimShot(&shot, 120, last, kFps, MeasuredGaits()));
    const Item& view = shot.items[0];
    CHECK(IsPlayerView(view));
    if (!IsPlayerView(view)) continue;
    CHECK(view.played.size() == (last == 180 ? 2u : 4u));
    CHECK(view.played.front().frame == 0.0);
    CHECK_NEAR(view.played.front().position[0], 2.4, 1e-3);
    CHECK(view.played.back().frame == last - 120.0);
    CHECK_NEAR(view.played.back().position[0], 0.02 * last, 1e-3);
  }
  // Cut at a moment of its own, or after its end, it gets none more.
  for (const int last : {300, 650}) {
    Shot shot = OneShot(700);
    shot.items = {player};
    CHECK(TrimShot(&shot, 100, last, kFps, MeasuredGaits()));
    CHECK(shot.items[0].played.size() == (last == 300 ? 3u : 6u));
  }
}

// Keyed values and a light's switches: a side cut away leaves a key at the cut with the value there.
void KeysOfValuesAndLights() {
  Shot shot = OneShot(600);
  shot.brightness_keys = {LookKey{0, 0.0f, KeyEase::Linear}, LookKey{400, 1.0f, KeyEase::Linear}};
  float at = 0;
  SampleLookCurve(shot.brightness_keys, 100, &at);
  Item light;
  light.id = 2;
  light.kind = ItemKind::Light;
  light.light = LightKind::Own;
  light.keys = {0, 50, 300};
  light.switches = {1, 0, 1};
  shot.items = {light};
  CHECK(TrimShot(&shot, 100, 399, kFps, MeasuredGaits()));
  CHECK(shot.brightness_keys.size() == 2);
  CHECK(shot.brightness_keys[0].frame == 0);
  CHECK_NEAR(shot.brightness_keys[0].value, at, 1e-4);
  CHECK(shot.brightness_keys[1].frame == 299);
  const Item& kept = shot.items[0];
  CHECK(kept.keys.size() == 2 && kept.switches.size() == 2);
  CHECK(kept.keys[0] == 0 && kept.switches[0] == 0);
  CHECK(kept.keys[1] == 200 && kept.switches[1] == 1);
}

// Rides over before the stretch go; the next is the first.
void RidesOverBeforeTheStretchGo() {
  Shot shot = OneShot(600);
  Item actor;
  actor.id = 2;
  actor.kind = ItemKind::Actor;
  actor.rides = 9;
  actor.rides_from = 50;
  actor.rides_until = 100;
  actor.later_rides = {Ride{8, 1, 200, -1}};
  Item car;
  car.id = 9;
  car.kind = ItemKind::Vehicle;
  Item other;
  other.id = 8;
  other.kind = ItemKind::Vehicle;
  shot.items = {actor, car, other};
  CHECK(TrimShot(&shot, 150, 599, kFps, MeasuredGaits()));
  const Item& kept = shot.items[0];
  CHECK(kept.rides == 8 && kept.seat == 1 && kept.rides_from == 50 && kept.rides_until == -1);
  CHECK(kept.later_rides.empty());
}

// A vehicle's burnout set by hand is where it was in the stretch, cut at its ends, and one outside of it is gone.
void ABurnoutSetByHandGoesWithIt() {
  const auto cut = [](int start, float seconds, int first, int last) {
    Shot shot = OneShot(600);
    Item car;
    car.id = 2;
    car.kind = ItemKind::Vehicle;
    car.kit = "banshee";
    car.burnout_start = start;
    car.burnout_seconds = seconds;
    shot.items = {car};
    CHECK(TrimShot(&shot, first, last, kFps, MeasuredGaits()));
    return shot.items[0];
  };
  Item car = cut(200, 2.0f, 150, 499);   // whole
  CHECK(car.burnout_start == 50);
  CHECK_NEAR(car.burnout_seconds, 2.0, 1e-4);
  car = cut(200, 2.0f, 260, 499);        // the first second is cut off
  CHECK(car.burnout_start == 0);
  CHECK_NEAR(car.burnout_seconds, 1.0, 1e-4);
  car = cut(200, 2.0f, 100, 229);        // the last one and a half
  CHECK(car.burnout_start == 100);
  CHECK_NEAR(car.burnout_seconds, 0.5, 1e-4);
  CHECK(cut(200, 2.0f, 320, 499).burnout_start == -1);
  CHECK(cut(200, 2.0f, 0, 199).burnout_start == -1);
  CHECK(cut(-1, 4.5f, 100, 499).burnout_start == -1);
}

// A recorded drive cut at its start: the vehicle stands at frame 0 where the drive had it.
void ADriveIsCutAndTheVehicleStartsThere() {
  Shot shot = OneShot(600);
  Item car;
  car.id = 2;
  car.kind = ItemKind::Vehicle;
  car.kit = "banshee";
  Drive drive;
  drive.start = 60;
  drive.take = StraightTake(8.0);
  drive.engine_off = {0, 1, 1.5f, 3, 6, 8};
  drive.rotors = {{0, 0.2f}, {4, 1.0f}, {8, 1.0f}};
  drive.blown = 40.0f / kFps;
  car.drives.push_back(drive);
  car.cues = {VehicleCue{100, VehicleCueKind::Explode}};
  shot.items = {car};
  // The rows of its wreck are cut with it (core/wreck_lead.h): from the blast on, or from the cut when that is later.
  struct Cut {
    int first, end;
    float blown;
  };
  for (const Cut& one : {Cut{80, 599, 20.0f / kFps}, Cut{0, 590, 40.0f / kFps}, Cut{0, 90, -1.0f}}) {
    Shot some = shot;
    CHECK(TrimShot(&some, one.first, one.end, kFps, MeasuredGaits()));
    CHECK(some.items[0].drives.size() == 1);
    CHECK_NEAR(some.items[0].drives[0].blown, one.blown, 1e-4);
    const std::shared_ptr<const DriveTrack> track = TrackOf(BakeDrives(some.items, kFps, {}), 2);
    CHECK(track && RowsOfWreck(*track, some.items[0].cues).any() == (one.blown >= 0));
  }
  CHECK(TrimShot(&shot, 180, 599, kFps, MeasuredGaits()));
  const Item& kept = shot.items[0];
  CHECK_NEAR(kept.position[0], 2.0, 1e-3);
  CHECK(kept.drives.size() == 1 && kept.drives[0].start == 0);
  CHECK_NEAR(TakeSeconds(kept.drives[0].take), 6.0, 1e-3);
  CHECK((kept.drives[0].engine_off == std::vector<float>{0, 1, 4, 6}));
  // Its rotors turn as they did at the cut, and on from there.
  CHECK(kept.drives[0].rotors.size() == 3 && kept.drives[0].rotors[0].time == 0);
  CHECK_NEAR(kept.drives[0].rotors[0].speed, 0.6, 1e-3);
  CHECK_NEAR(kept.drives[0].rotors[1].time, 2.0, 1e-3);
  CHECK(kept.cues.size() == 1 && kept.cues[0].frame == 0 && kept.drives[0].blown == 0);
}

// A shot as it is once its film was saved and opened again; `old`: by a version that did not write yet when a recording saw a
// vehicle blow up.
Shot Opened(const Shot& shot, bool old = false) {
  Film film, read;
  std::string error;
  film.fps = kFps;
  film.shots = {shot};
  std::string text = FilmToText(film);
  for (size_t at = 0; old && (at = text.find("\"blown\"", at)) != std::string::npos;) text.replace(at, 7, "\"other\"");
  CHECK(FilmFromText(text, &read, &error) && read.shots.size() == 1 && read.shots[0].items.size() == shot.items.size());
  return read.shots.size() == 1 ? read.shots[0] : Shot{};
}

// A vehicle that blows up at the frame 100 in a drive from 60 on, and is thrown for as long as that lasts: 1 m a second along.
Shot Blown(double seconds = 8.0, int cue = 100) {
  Shot shot = OneShot(1200);
  Item car;
  car.id = 2;
  car.kind = ItemKind::Vehicle;
  car.kit = "banshee";
  Drive drive;
  drive.start = 60;
  drive.take = StraightTake(seconds);
  drive.engine_off = {40.0f / kFps, static_cast<float>(seconds)};
  drive.blown = 40.0f / kFps;
  car.drives.push_back(drive);
  car.cues = {VehicleCue{cue, VehicleCueKind::Explode}};
  shot.items = {car};
  return shot;
}

// What a shot that is cut at `first` has its vehicle do in its first frame.
struct AtFirst {
  bool before = false;   // it went up before that: nobody sees or hears it
  bool led = false;      // it goes, or lies, as its recording has it
  int cue = -1;
};
AtFirst CutAt(Shot* shot, int first) {
  CHECK(first == 0 || TrimShot(shot, first, shot->length - 1, kFps, MeasuredGaits()));
  AtFirst is;
  CHECK(shot->items.size() == 1);
  if (shot->items.size() != 1) return is;
  const std::vector<VehicleCue>& cues = shot->items[0].cues;
  const auto track = TrackOf(BakeDrives(shot->items, kFps, {}), 2);
  is.before = BlewUpBefore(track.get(), cues);
  is.led = track && RowsOfWreck(*track, cues).any();
  is.cue = FirstExplodeFrame(cues);
  return is;
}

// The film of an older version that was cut to begin with an explosion opens with it still seen, and led. One such a version
// cut later is as it was there too, until it is cut again: then the blast is over.
void AnOldFilmKeepsTheBlastItBeginsWith() {
  for (const int first : {100, 130}) {
    Shot shot = Blown();
    CHECK(TrimShot(&shot, first, 1199, kFps, MeasuredGaits()));
    CHECK(CutAt(&shot, 0).before == (first > 100));
    shot = Opened(shot, true);
    AtFirst is = CutAt(&shot, 0);
    CHECK(!is.before && is.led && is.cue == 0);
    CHECK(shot.items[0].drives[0].blown == kGoesUpAtOnce);
    is = CutAt(&shot, 20);
    CHECK(is.before && is.led && is.cue == 0);
  }
}

// A vehicle goes up at its explosion, which the person can have moved by a frame: that, not the recording's own second, says
// whether a cut has it behind it.
void ABlastAFrameOffIsCutWhereItIs() {
  for (const int cue : {99, 100, 101}) {
    Shot whole = Blown(8.0, cue);
    CHECK(CutAt(&whole, 0).led);
    for (const int first : {98, 99, 100, 101, 102, 103}) {
      Shot shot = Blown(8.0, cue);
      const AtFirst is = CutAt(&shot, first);
      CHECK(is.cue == std::max(0, cue - first) && is.led && is.before == (cue < first));
    }
  }
}

// A recording can end while its wreck is still thrown. After that nobody knows where it lies: it is not hung up in the air where
// its rows end, but is the game's, and has gone up unseen all the same. Saved, opened and cut again too.
void AWreckNobodySawComeDownIsNotHeldInTheAir() {
  // Thrown along, thrown up and at the top of its way as the recording ends, turning on the spot, and with a recording that ends
  // a tenth of a second after the blast.
  const auto thrown = [](double seconds, int how) {
    Shot shot = Blown(seconds);
    std::vector<BodyKey>& take = shot.items[0].drives[0].take;
    if (how == 0) return shot;
    take.clear();
    for (int i = 0; i <= static_cast<int>(seconds * 60 + 0.5); ++i) {
      BodyKey key;
      key.seconds = i / 60.0f;
      const float up = std::max(0.0f, key.seconds - 40.0f / kFps), top = static_cast<float>(seconds) - 40.0f / kFps;
      if (how == 1) key.place[1] = 9.8f * (top * up - up * up / 2);
      if (how == 2) key.roll = 2.0f * up;
      take.push_back(key);
    }
    take.back().seconds = static_cast<float>(seconds);
    return shot;
  };
  for (const int how : {0, 1, 2}) {
    for (const double seconds : {40.0 / kFps + 0.1, 1.5, 3.0}) {
      if (how == 0 && seconds < 1) continue;   // a key every half second
      const int ends = 60 + static_cast<int>(std::lround(seconds * kFps));
      for (const int first : {ends + 1, ends + 60}) {
        Shot shot = thrown(seconds, how);
        AtFirst is = CutAt(&shot, first);
        CHECK(is.before && !is.led && is.cue == 0);
        shot = Opened(shot);
        for (const int later : {0, 3, 30}) {
          Shot again = shot;
          is = CutAt(&again, later);
          CHECK(is.before && !is.led && is.cue == 0);
        }
      }
      // Cut into its way it is led along what is left of that.
      Shot inside = thrown(seconds, how);
      const AtFirst is = CutAt(&inside, ends - 3);
      CHECK(is.before && is.led);
    }
  }
}

// Driven on by hand after its recording, a vehicle does not lie where its wreck did: what is left at its last mark is no wreck of
// that recording.
void AWreckIsNotLedFromWhereALaterDriveEnds() {
  Shot shot = Blown();
  shot.items[0].drives[0].tyres = {{0, {}}, {1, Sound(1, 0)}};
  Drive drawn;
  drawn.start = 600;
  drawn.points = {{40, 0, 0}};
  drawn.speed = 20;
  shot.items[0].drives.push_back(drawn);
  const int ends = [&] {
    const DriveBlock last = DriveBlocks(shot.items[0], kFps).back();
    return last.start + last.frames;
  }();
  CHECK(ends > 600 && ends < 1100);
  Shot between = shot;
  CHECK(CutAt(&shot, ends + 10).cue == 0);
  CHECK(shot.items[0].drives.size() == 1 && shot.items[0].drives[0].blown == -1);
  const AtFirst is = CutAt(&between, 580);   // before that drive it does
  CHECK(is.before && between.items[0].drives.size() == 2);
}

// Cut after its blast a recorded vehicle is a burnt wreck from the first frame on, where its rows have it, and that blast is over:
// also when its drive had ended by then, and when what is left is cut again. Fails if it blows up there a second time, or is left
// to the game's physics.
void AWreckLiesThereFromTheFirstFrameOn() {
  constexpr int kBlast = 100, kStarts = 60, kEnds = kStarts + 8 * kFps;
  Shot whole = OneShot(1200);
  Item car;
  car.id = 2;
  car.kind = ItemKind::Vehicle;
  car.kit = "banshee";
  Drive drive;
  drive.start = kStarts;
  drive.take = StraightTake(8.0);
  for (size_t i = 0; i < drive.take.size(); ++i) {
    drive.take[i].place[0] = std::min(drive.take[i].place[0], 6.0f);
    drive.take[i].place[1] = i > 1 ? 0.3f : 0.0f;
    drive.take[i].roll = i > 1 ? 3.0f : 0.0f;   // it comes to rest on its roof
  }
  drive.engine_off = {40.0f / kFps, 8};
  drive.blown = 40.0f / kFps;
  car.drives.push_back(drive);
  car.cues = {VehicleCue{kBlast, VehicleCueKind::Explode}};
  whole.items = {car};
  const auto before = TrackOf(BakeDrives(whole.items, kFps, {}), 2);
  CHECK(before && !BlewUpBefore(before.get(), car.cues));
  const auto opened = [](const Shot& shot) { return Opened(shot); };
  // It lies as the whole film has it at that frame, and is led there however short its drive is.
  const auto lies = [&](const Shot& shot, int first) {
    CHECK(shot.items.size() == 1 && shot.items[0].drives.size() == 1);
    if (shot.items.size() != 1 || shot.items[0].drives.empty()) return;
    const Item& is = shot.items[0];
    CHECK(is.drives[0].start == 0 && is.drives[0].blown == 0 && is.cues.size() == 1 && is.cues[0].frame == 0);
    const auto track = TrackOf(BakeDrives(shot.items, kFps, {}), 2);
    CHECK(track && BlewUpBefore(track.get(), is.cues));
    if (!track) return;
    const WreckRows rows = RowsOfWreck(*track, is.cues);
    CHECK(rows.any() && rows.before && rows.from == 0 && rows.last >= 1);
    const VehiclePose was = TrackAt(*before, first), now = TrackAt(*track, 0);
    for (int i = 0; i < 3; ++i) CHECK_NEAR(was.position[i], now.position[i], 1e-3);
    CHECK_NEAR(was.bank, now.bank, 1e-3);
    CHECK_NEAR(was.heading, now.heading, 1e-3);
  };
  // Just after the blast and two seconds after it, on the last frames of the drive, as that is over, and two seconds later.
  for (const int first : {kBlast + 1, kBlast + 2 * kFps, kEnds - 2, kEnds, kEnds + 2 * kFps}) {
    Shot shot = whole;
    CHECK(TrimShot(&shot, first, 1199, kFps, MeasuredGaits()));
    lies(shot, first);
    shot = opened(shot);
    lies(shot, first);
    Shot again = shot;   // at its end alone, inside what is left of the drive, and after that
    CHECK(TrimShot(&again, 0, 300, kFps, MeasuredGaits()));
    lies(again, first);
    for (const int later : {3, 30}) {
      again = shot;
      CHECK(TrimShot(&again, later, 400, kFps, MeasuredGaits()));
      lies(again, first + later);
    }
  }
  // Cut at the frame of the blast it goes up in the film's first one, and that is seen.
  Shot shot = whole;
  CHECK(TrimShot(&shot, kBlast, 1199, kFps, MeasuredGaits()));
  shot = opened(shot);
  auto track = TrackOf(BakeDrives(shot.items, kFps, {}), 2);
  CHECK(track && !BlewUpBefore(track.get(), shot.items[0].cues) && RowsOfWreck(*track, shot.items[0].cues).any());
  // So it is when the end is cut off later.
  CHECK(TrimShot(&shot, 0, 400, kFps, MeasuredGaits()));
  track = TrackOf(BakeDrives(shot.items, kFps, {}), 2);
  CHECK(track && !BlewUpBefore(track.get(), shot.items[0].cues) && RowsOfWreck(*track, shot.items[0].cues).any());
  // The person put its blast later, or took it away: it is whole at the cut, and has no rows of a wreck.
  for (const int put : {-1, kEnds + 3 * kFps}) {
    for (const int first : {kBlast + 2 * kFps, kEnds + 2 * kFps}) {
      shot = whole;
      shot.items[0].cues.clear();
      if (put >= 0) shot.items[0].cues.push_back({put, VehicleCueKind::Explode});
      CHECK(TrimShot(&shot, first, 1199, kFps, MeasuredGaits()));
      track = TrackOf(BakeDrives(shot.items, kFps, {}), 2);
      CHECK(!BlewUpBefore(track.get(), shot.items[0].cues) && !BlewUpBefore(track.get(), {VehicleCue{0, VehicleCueKind::Explode}}));
      CHECK(!track || !RowsOfWreck(*track, shot.items[0].cues).any());
    }
  }
}

// Cut after its recorded drive it stands as the drive left it: the tyre flat, the door open, the damage it was found with,
// its engine off. One that passed by is gone, and one with nothing to show stands on its mark without a drive.
void AVehicleStandsAsItsDriveLeftIt() {
  Item car;
  car.id = 2;
  car.kind = ItemKind::Vehicle;
  car.kit = "Vehicles/Sedans/allander/Allander";
  Drive drive;
  drive.start = 60;
  drive.take = StraightTake(8.0);
  drive.take.back().roll = 0.1f;
  drive.tyres = {{0, {}}, {6, Sound(1, 0)}};
  drive.windows = {{5, 0x01}};
  DoorsOpen open;
  open.open[0] = 100;
  drive.doors = {{0, {}}, {7.4f, {}}, {7.6f, open}};
  drive.condition = 77;
  drive.found.dents = 0.4f;
  drive.engine_off = {7, 8};
  car.drives.push_back(drive);
  Shot whole = OneShot(1200);
  whole.items = {car};
  Item other = car;
  other.id = 3;
  Drive later;
  later.start = 900;
  later.points = {{40, 0, 20}};
  other.position[2] = 20;
  other.drives.push_back(later);
  whole.items.push_back(other);
  Item gone = car;
  gone.id = 4;
  gone.passing = true;
  gone.position[2] = 40;
  whole.items.push_back(gone);
  Item plain = car;
  plain.id = 5;
  plain.position[2] = 60;
  plain.drives[0].tyres = {{0, {}}};
  plain.drives[0].windows.clear();
  plain.drives[0].doors.clear();
  plain.drives[0].condition = 0;
  plain.drives[0].engine_off.clear();
  whole.items.push_back(plain);
  Item quiet = plain;   // whole and shut too, but its driver stopped the engine, with the radio on until then
  quiet.id = 6;
  quiet.position[2] = 80;
  quiet.drives[0].engine_off = {7, 8};
  quiet.drives[0].radio_on = {0, 8};
  whole.items.push_back(quiet);
  for (const int first : {700, 897}) {
    Shot shot = whole;
    CHECK(TrimShot(&shot, first, 1199, kFps, MeasuredGaits()));
    CHECK(shot.items.size() == 4 && shot.items[2].id == 5 && shot.items[2].drives.empty());
    const auto before = BakeDrives(whole.items, kFps, {}), after = BakeDrives(shot.items, kFps, {});
    // Without a drive its engine runs. Fails if a stopped engine alone is not kept.
    CHECK(shot.items.back().id == 6 && shot.items.back().drives.size() == 1);
    const auto stands = TrackOf(after, 6);
    CHECK(stands && stands->EngineOff(0) && stands->EngineOff(6 * kFps) && !stands->RadioOn(0) && !stands->RadioOn(6 * kFps));
    for (const int id : {2, 3}) {
      const auto was = TrackOf(before, id), is = TrackOf(after, id);
      CHECK(was && is);
      if (!was || !is) continue;
      CHECK(is->condition == 77 && is->found.dents == 0.4f);
      for (const int frame : {first, first + 1, 898, 899}) {
        const float then = frame / static_cast<float>(kFps), now = (frame - first) / static_cast<float>(kFps);
        CHECK(TyresAt(is->tyres, now) == TyresAt(was->tyres, then) && TyresAt(is->tyres, now).flat == 1);
        CHECK(WindowsAt(is->windows, now) == 0x01 && WindowsAt(was->windows, then) == 0x01);
        if (id == 2 || first == 700) CHECK(DoorsAt(is->doors, now) == DoorsAt(was->doors, then));
        CHECK(is->EngineOff(frame - first) && was->EngineOff(frame));
        const VehiclePose a = TrackAt(*was, frame), b = TrackAt(*is, frame - first);
        CHECK_NEAR(a.position[0], b.position[0], 1e-3);
        CHECK_NEAR(a.bank, b.bank, 1e-3);
      }
      if (id == 3) CHECK(shot.items[1].drives.size() == 2 && shot.items[1].drives[1].start == 900 - first);
    }
  }
}

// A clip cut at its head begins later in its cue.
void AClipCutAtItsHead() {
  Shot shot = OneShot(600);
  Item actor;
  actor.id = 2;
  actor.kind = ItemKind::Actor;
  Clip clip;
  clip.start = 100;
  clip.length = 100;
  clip.label = "scene";
  actor.clips = {clip};
  shot.items = {actor};
  CHECK(TrimShot(&shot, 150, 599, kFps, MeasuredGaits()));
  CHECK(shot.items[0].clips.size() == 1);
  CHECK(shot.items[0].clips[0].start == 0 && shot.items[0].clips[0].length == 50);
  CHECK(shot.items[0].clips[0].in == 50);
}

// What cannot be trimmed is left alone.
void NothingToTrim() {
  Shot shot = OneShot(600);
  CHECK(!CanTrimShot(shot, 0, 599));
  CHECK(!CanTrimShot(shot, 300, 300));
  CHECK(!CanTrimShot(shot, 300, 200));
  CHECK(!CanTrimShot(shot, -1, 200));
  CHECK(!CanTrimShot(shot, 0, 600));
  CHECK(CanTrimShot(shot, 0, 598));
  CHECK(!TrimShot(&shot, 0, 599, kFps, MeasuredGaits()));
  CHECK(shot.length == 600);
}

// The clothes an actor has on at the cut are those the film begins with, and the later ones come as many frames earlier.
void WhoChangesIsInTheRightClothes() {
  Shot shot = OneShot(600);
  shot.items = {Recorded(2, 10)};
  Item& they = shot.items[0];
  they.dress = {DressPiece{1}};
  they.dress_sets.resize(2);
  they.dress_sets[0].dress = {DressPiece{2}};
  they.dress_sets[1].dress = {DressPiece{3}};
  they.dress_at = {{60.5, 1}, {200.25, 2}, {500, 0}};
  CHECK(TrimShot(&shot, 120, 479, kFps, MeasuredGaits()));
  const Item& cut = shot.items[0];
  // The first set is not there any more: the one worn longest is the actor's own.
  CHECK(cut.dress == std::vector<DressPiece>{DressPiece{3}} && cut.dress_sets.size() == 1 && cut.dress_sets[0].dress == std::vector<DressPiece>{DressPiece{2}});
  CHECK(cut.dress_at.size() == 2 && cut.dress_at[0].frame == 0 && cut.dress_at[0].set == 1 && cut.dress_at[1].frame == 80.25 && cut.dress_at[1].set == 0);
}

}  // namespace

int main() {
  {
    Shot shot;
    shot.length = 120;
    shot.capture_in = 22;
    shot.capture_out = 66;
    shot.markers = {{8,"intro"}, {23,"turn"}, {90,"tail"}};
    shot.HoldSpan(12, 33);
    shot.HoldSpan(50, 80);
    CHECK(TrimShot(&shot, 22, 66, 30, MeasuredGaits()));
    CHECK(shot.capture_in == -1 && shot.capture_out == -1);
    CHECK(shot.markers.size() == 1 && shot.markers.at(1) == "turn");
    CHECK(shot.FrozenAt(0) && !shot.FrozenAt(11) && shot.FrozenAt(44));
    CHECK_NEAR(shot.SceneAt(44), 17, .001);
  }
  ATakeIsCutAndTheActorStartsWhereItHadHim();
  TrimmedAtTheEndTheMarkStays();
  APasserByOutOfTheStretchGoes();
  WhoChangesIsInTheRightClothes();
  WhoGoesIsNamedNoMore();
  TheGunAndTheDeadGoWithIt();
  AThrowKeepsWhatWasThrown();
  CamerasKeepTheirPathOverTheStretch();
  AWiderLensThanThereIsKeepsItsCurve();
  APlayerViewGoesOnToTheLastFrame();
  KeysOfValuesAndLights();
  RidesOverBeforeTheStretchGo();
  ABurnoutSetByHandGoesWithIt();
  ADriveIsCutAndTheVehicleStartsThere();
  AWreckLiesThereFromTheFirstFrameOn();
  AnOldFilmKeepsTheBlastItBeginsWith();
  ABlastAFrameOffIsCutWhereItIs();
  AWreckNobodySawComeDownIsNotHeldInTheAir();
  AWreckIsNotLedFromWhereALaterDriveEnds();
  AVehicleStandsAsItsDriveLeftIt();
  AClipCutAtItsHead();
  NothingToTrim();
  return test::Finish("trim_tests");
}
