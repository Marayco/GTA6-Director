// A recorded drive's bar is moved on the timeline or taken out (core/ride_carry.h): its explosions, and those who ride in it, go
// along, as they were when the bar was taken hold of.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/bar_drag.h"
#include "core/dress_times.h"
#include "core/drive_plan.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recorded_scene.h"
#include "core/ride.h"
#include "core/ride_carry.h"
#include "core/timeline_snap.h"
#include "core/vehicle_cue.h"
#include "core/walk_plan.h"
#include "core/world_doors.h"
#include "core/world_things.h"

using namespace gta6d;

namespace {

constexpr int kFps = 60;
constexpr char kStep[] = "drag-drive";
constexpr uint32_t kPistol = 7, kRifle = 8;

std::vector<BodyKey> TakeOfSeconds(double seconds, float x = 0) {
  std::vector<BodyKey> take;
  for (int i = 0; i <= 10; ++i) {
    BodyKey key;
    key.seconds = static_cast<float>(seconds * i / 10);
    key.place = {x + static_cast<float>(i), 0, 0};
    take.push_back(key);
  }
  return take;
}
Walk Walked(int start, double seconds, float x) {
  Walk walk;
  walk.start = start;
  walk.name = "Recording 1";
  walk.take = TakeOfSeconds(seconds, x);
  return walk;
}
Clip Performed(int start, int length) {
  Clip clip;
  clip.start = start;
  clip.length = length;
  return clip;
}
std::vector<int> Frames(const std::vector<VehicleCue>& cues) {
  std::vector<int> frames;
  for (const VehicleCue& cue : cues) frames.push_back(cue.frame);
  return frames;
}

// A film of 1200 frames in which a car drives from 300 to 600 and blows up at 590 as it did in the recording, and at 900 by hand.
struct Stage {
  Document doc{GameFilm()};
  int car = 0, driver = 0, other = 0;
  Stage() {
    doc.EditShot("Length")->length = 1200;
    car = doc.AddItem(ItemKind::Vehicle, "Banshee");
    driver = doc.AddItem(ItemKind::Actor, "Ann");
    other = doc.AddItem(ItemKind::Actor, "Bob");
    Item* vehicle = doc.EditItem(car, "Car");
    vehicle->marked = true;
    vehicle->drives.resize(1);
    vehicle->drives[0].start = 300;
    vehicle->drives[0].name = "Recording 1";
    vehicle->drives[0].take = TakeOfSeconds(5);
    vehicle->drives[0].blown = 290.0f / kFps;
    vehicle->cues = {VehicleCue{590}, VehicleCue{900}};
    doc.EndGesture();
  }
  const Item& Now(int id) const {
    return *std::find_if(doc.shot().items.begin(), doc.shot().items.end(), [&](const Item& item) { return item.id == id; });
  }
  Item* Edit(int id) { return doc.EditItem(id, "Set"); }
  std::string Text() const { return FilmToText(doc.film()); }
  // As the editor stores a vehicle's drives (DirectorUi::StoreDrives).
  std::vector<int> Store(std::vector<Drive> drives) {
    CarryRideCues(&doc, car, drives, "Move drive", kStep);
    const std::vector<int> riders = CarryRiders(&doc, car, drives, "Move drive", kStep);
    CarryRideDoors(&doc, car, Now(car).drives, drives, "Move drive", kStep);
    CarryRideThings(&doc, car, Now(car).drives, drives, "Move drive", kStep);
    doc.EditItem(car, "Move drive", kStep)->drives = std::move(drives);
    return riders;
  }
  std::vector<int> DragTo(int start) {
    std::vector<Drive> drives = Now(car).drives;
    drives[0].start = start;
    return Store(std::move(drives));
  }
  // There and back in single frames, by way of the film's start.
  void DragAboutTo(int start) {
    int at = Now(car).drives[0].start;
    while (at > 0) DragTo(--at);
    while (at < start) DragTo(++at);
  }
  // Gets in at 300 after a walk to the car, with a pistol put away on the way; aims and shoots from the seat, is out at 500, walks on
  // with a rifle, gets in again at 560, and dies on the seat at 595.
  void Drives() {
    Item* ann = Edit(driver);
    ann->marked = true;
    ann->walks = {Walked(0, 4, 100), Walked(500, 0.5, 200)};
    ann->rides = car;
    ann->rides_from = 300;
    ann->rides_until = 500;
    ann->later_rides = {Ride{car, 1, 560, -1}};
    ann->seat_body.file = "0123456789abcdef";
    ann->seat_body.from = 5;
    ann->seat_body_at = 300;
    ann->dies_at = 595;
    ann->gun.held = {GunHeld{0, kPistol, 0}, GunHeld{280, 0, 0}, GunHeld{340, kPistol, 0}, GunHeld{505, kRifle, 0}};
    ann->gun.aims = {GunAim{100, 150, 0, {1, 2, 3}}, GunAim{345, 380, 0, {1, 2, 3}}, GunAim{510, 520, 0, {1, 2, 3}}};
    ann->gun.shots = {GunShot{120, 0, {1, 2, 3}, 0, {}}, GunShot{350, 0, {1, 2, 3}, 0, {}}, GunShot{515, 0, {1, 2, 3}, 0, {}}};
    ann->gun.reloads = {130, 360, 525};
    ann->clips = {Performed(250, 30), Performed(400, 40), Performed(700, 60)};
    ann->faces = {FaceKey{0, "talk"}, FaceKey{260, "sad"}, FaceKey{420, "angry"}};
    doc.EndGesture();
  }
};

// The explosion of the recording goes with the drive's bar and one set outside it stays, wherever the bar was in the meantime, and
// one undo brings it all back. Fails if it stays where it was, or is worked out from one step of the drag to the next.
void TheExplosionGoesWithItsDrive() {
  Stage stage;
  const std::string before = stage.Text();
  for (const int start : {301, 360, 480}) stage.DragTo(start);
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{770, 900}));
  stage.DragTo(609);   // onto the other's frame: one of them is there
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{899, 900}));
  stage.DragTo(610);
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{900}));
  stage.DragTo(480);
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{770, 900}));
  stage.DragAboutTo(300);
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{590, 900}) && stage.Text() == before);
  stage.DragTo(480);
  stage.doc.EndGesture();
  CHECK(FirstExplodeFrame(stage.Now(stage.car).cues) == 770 && stage.doc.Undo() && stage.Text() == before);
  // One of the person's own in the drive goes along too: it is at that place of its way.
  stage.Edit(stage.car)->cues = {VehicleCue{450}, VehicleCue{590}, VehicleCue{900}};
  stage.DragTo(320);
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{470, 610, 900}));
}

// With the drive its own explosion is gone, and not one of the person's. Fails if the car, which stands there now, still blows up.
void ADriveTakenOutTakesItsExplosion() {
  Stage stage;
  stage.Store({});
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{900}));
  stage.doc.EndGesture();
  CHECK(stage.doc.Undo());
  stage.Edit(stage.car)->cues = {VehicleCue{450}, VehicleCue{590}};
  stage.Store({});
  CHECK((Frames(stage.Now(stage.car).cues) == std::vector<int>{450}));
  // Of a drive that did not blow up in the recording they are all the person's.
  Stage own;
  own.Edit(own.car)->drives[0].blown = -1;
  own.Store({});
  CHECK((Frames(own.Now(own.car).cues) == std::vector<int>{590, 900}));
}

// Drives drawn beside it are pushed along or moved: nothing of the recorded one's goes. One without a recording has nothing to carry.
void ADrawnDriveMovesNothing() {
  Stage stage;
  stage.Drives();
  Drive drawn;
  drawn.start = 700;
  drawn.points = {{20, 0, 0}, {30, 0, 0}};
  std::vector<Drive> drives = stage.Now(stage.car).drives;
  drives.push_back(drawn);
  const std::vector<VehicleCue> cues = stage.Now(stage.car).cues;
  CHECK(stage.Store(drives).empty() && stage.Now(stage.car).cues == cues && stage.Now(stage.driver).rides_until == 500);
  drives[1].start = 880;
  CHECK(stage.Store(drives).empty() && stage.Now(stage.car).cues == cues);
  stage.Edit(stage.car)->drives = {drawn};
  drawn.start = 100;
  CHECK(stage.Store({drawn}).empty() && stage.Now(stage.car).cues == cues);
}

// Who drives gets in, gets out and does everything after getting in as much later as the drive begins; what they did on foot before
// that stays. By way of the film's start and back, and by a second drag, they are what they were. Fails if they stay behind: they
// would get out of a car that drives, and walk where it does not come to for three seconds yet.
void WhoRidesGoesWithTheDrive() {
  Stage stage;
  stage.Drives();
  const std::string before = stage.Text();
  CHECK(stage.DragTo(480) == std::vector<int>{stage.driver});
  const Item& ann = stage.Now(stage.driver);
  CHECK(ann.rides_from == 480 && ann.rides_until == 680 && ann.later_rides.size() == 1 && ann.later_rides[0].from == 740 && ann.later_rides[0].until == -1);
  CHECK(ann.seat_body_at == 480 && ann.seat_body.from == 5 && ann.dies_at == 775);
  CHECK(ann.walks[0].start == 0 && ann.walks[1].start == 680);
  CHECK(ann.gun.held.size() == 4 && ann.gun.held[1].frame == 280 && ann.gun.held[2].frame == 520 && ann.gun.held[3].frame == 685);
  CHECK(ann.gun.aims[0].from == 100 && ann.gun.aims[1].from == 525 && ann.gun.aims[1].until == 560 && ann.gun.aims[2].until == 700);
  CHECK(ann.gun.shots[0].frame == 120 && ann.gun.shots[1].frame == 530 && ann.gun.shots[2].frame == 695);
  CHECK((ann.gun.reloads == std::vector<int>{130, 540, 705}));
  CHECK(ann.clips[0].start == 250 && ann.clips[1].start == 580 && ann.clips[2].start == 880);
  CHECK(ann.faces[0].frame == 0 && ann.faces[1].frame == 260 && ann.faces[2].frame == 600);
  CHECK(stage.Now(stage.other).walks.empty() && stage.Now(stage.other).rides == 0);
  stage.DragAboutTo(300);
  CHECK(stage.Text() == before);
  // Let go, taken hold of again, and put back.
  stage.DragTo(480);
  stage.doc.EndGesture();
  const std::string later = stage.Text();
  stage.DragTo(300);
  stage.doc.EndGesture();
  CHECK(stage.Text() == before);
  CHECK(stage.doc.Undo() && stage.Text() == later && stage.doc.Undo() && stage.Text() == before);
}

// Earlier than they came to the car: what they did in the frames they ride now is not done from the seat, and what the person gave
// them before it stays. A ride that would be over before the walk to the car is, ends with that.
void ADriveBeforeTheyCameToTheCar() {
  Stage stage;
  stage.Drives();
  stage.DragTo(110);   // 190 earlier: in at 110, out at 310, 70 after the walk to it is over
  const Item& ann = stage.Now(stage.driver);
  CHECK(ann.rides_from == 110 && ann.rides_until == 310 && ann.walks[0].start == 0 && ann.walks[1].start == 310 && ann.dies_at == 405);
  // The pistol was put away by the time they got in, and out again 40 frames later.
  CHECK(ann.gun.held.size() == 4 && ann.gun.held[0].frame == 0 && ann.gun.held[1].frame == 110 && ann.gun.held[1].weapon == 0 && ann.gun.held[2].frame == 150);
  CHECK(ann.gun.aims.size() == 3 && ann.gun.aims[0].from == 100 && ann.gun.aims[0].until == 109 && ann.gun.aims[1].from == 155);
  CHECK(ann.gun.shots.size() == 2 && ann.gun.shots[0].frame == 160 && (ann.gun.reloads == std::vector<int>{170, 335}));
  CHECK(ann.clips[0].start == 250 && ann.clips[1].start == 280 && ann.clips[2].start == 580);   // not over the first
  CHECK(ann.faces[1].frame == 260 && ann.faces[2].frame == 261);
  stage.DragTo(0);
  CHECK(ann.rides_from == 40 && ann.rides_until == 240 && ann.walks[1].start == 240);   // the walk to the car lasts to 240
  stage.DragTo(300);
  CHECK(ann.rides_from == 300 && ann.gun.shots.size() == 3 && ann.clips[1].start == 400);
  // One of the street whom nobody saw from the end of that walk until they sat in the car: gone for no time at all then, and as
  // before once the bar is taken hold of again and put back.
  Stage street;
  street.Drives();
  Item* bob = street.Edit(street.driver);
  bob->passing = true;
  bob->away = {Away{240, 300, false, true}};
  street.doc.EndGesture();
  street.DragTo(110);
  street.doc.EndGesture();
  CHECK(street.Now(street.driver).away[0].from == 240 && street.Now(street.driver).away[0].until == 110);
  street.DragTo(300);
  CHECK(street.Now(street.driver).away[0].from == 240 && street.Now(street.driver).away[0].until == 300);
}

// What they change into on the seat and after it goes with the drive, there and back. Earlier than the change they made on foot,
// they get in with it on. Fails if the changes stay where they were, or go on from one step of the drag to the next.
void WhoChangesClothesOnTheSeat() {
  Stage stage;
  stage.Drives();
  Item* them = stage.Edit(stage.driver);
  them->dress_sets.resize(2);
  them->dress_sets[0].outfit = 2;
  them->dress_sets[1].outfit = 3;
  them->dress_at = {DressTime{200, 1}, DressTime{400, 2}};
  stage.doc.EndGesture();
  const std::string before = stage.Text();
  stage.DragTo(480);
  const Item& ann = stage.Now(stage.driver);
  CHECK(DressSetAt(ann, 199) == 0 && DressSetAt(ann, 200) == 1 && DressSetAt(ann, 480) == 1 && DressSetAt(ann, 579) == 1 && DressSetAt(ann, 580) == 2);
  stage.DragAboutTo(300);
  CHECK(DressSetAt(ann, 199) == 0 && DressSetAt(ann, 399) == 1 && DressSetAt(ann, 400) == 2);
  CHECK(stage.Text() == before);
  stage.DragTo(110);   // 190 earlier
  CHECK(DressSetAt(ann, 109) == 0 && DressSetAt(ann, 110) == 1 && DressSetAt(ann, 209) == 1 && DressSetAt(ann, 210) == 2);
}

// Changed as they got in, let go at the film's start and dragged back later: on the way to the car they have on what they had. Fails if
// what they change into is moved into the film's first frame, which is where what they wear from the start is.
void WhatTheyHadOnBeforeTheRideIsKept() {
  Stage stage;
  stage.Drives();
  Item* them = stage.Edit(stage.driver);
  them->walks.clear();   // they stand beside it until then
  them->dress_sets.resize(1);
  them->dress_sets[0].outfit = 2;
  them->dress_at = {DressTime{300, 1}};
  stage.doc.EndGesture();
  stage.DragTo(0);
  stage.doc.EndGesture();
  CHECK(stage.Now(stage.driver).rides_from == 1 && DressSetAt(stage.Now(stage.driver), 1) == 1);
  stage.DragTo(300);
  const Item& ann = stage.Now(stage.driver);
  CHECK(DressSetAt(ann, 0) == 0 && DressSetAt(ann, 299) == 0 && DressSetAt(ann, 301) == 1 && DressSetAt(ann, 900) == 1);
}

// In the car from the film's start they stay so, sit in it until it drives, and what was recorded of them on the seat begins with
// the drive.
void WhoSatInItFromTheStartWaits() {
  Stage stage;
  stage.Edit(stage.car)->drives[0].start = 0;
  stage.Edit(stage.car)->cues = {VehicleCue{290}};
  Item* ann = stage.Edit(stage.driver);
  ann->walks = {Walked(200, 1, 200)};
  ann->rides = stage.car;
  ann->rides_until = 200;
  ann->seat_body.file = "0123456789abcdef";
  ann->gun.held = {GunHeld{0, kPistol, 0}, GunHeld{100, 0, 0}};
  ann->gun.shots = {GunShot{0, 0, {1, 2, 3}, 0, {}}};
  ann->faces = {FaceKey{0, "talk"}};
  // Beside them one who rides to the end, one of the street with a gap, and one who is dead from the start.
  Item* bob = stage.Edit(stage.other);
  bob->rides = stage.car;
  bob->seat = 1;
  bob->dies_at = 0;
  const int passer = stage.doc.AddItem(ItemKind::Actor, "Passer-by");
  Item* passing = stage.Edit(passer);
  passing->passing = true;
  passing->rides = stage.car;
  passing->seat = 2;
  passing->rides_until = 100;
  passing->walks = {Walked(250, 1, 300)};
  passing->away = {Away{100, 250, true, false}, Away{310, kMostFilmFrames, false, false}};
  stage.doc.EndGesture();
  const std::string before = stage.Text();
  CHECK(stage.DragTo(180).size() == 3);
  const Item& now = stage.Now(stage.driver);
  CHECK(now.rides_from == 0 && now.rides_until == 380 && now.walks[0].start == 380 && now.seat_body_at == 180 && now.seat_body.from == 0);
  CHECK(now.gun.held[0].frame == 0 && now.gun.held[1].frame == 280 && now.gun.shots[0].frame == 180 && now.faces[0].frame == 0);
  CHECK(stage.Now(stage.other).rides_from == 0 && stage.Now(stage.other).rides_until == -1 && stage.Now(stage.other).dies_at == 0);
  const Item& they = stage.Now(passer);
  CHECK(they.rides_until == 280 && they.walks[0].start == 430 && they.away.size() == 2);
  CHECK(they.away[0].from == 280 && they.away[0].until == 430 && they.away[1].from == 490 && they.away[1].until == kMostFilmFrames);
  stage.doc.EndGesture();
  stage.DragAboutTo(0);
  CHECK(stage.Text() == before);
}

// Let go at the film's start, saved and opened again, and taken hold of once more: they walk to the car as before, and in the
// meantime nobody sees it go without them for a frame. Fails if they are in it from the start from then on and what was the way to it
// comes after the ride.
void WhoWalkedToItDoesSoAgain() {
  for (const int until : {-1, 600}) {
    for (const int let_go : {0, 1, 100, 240}) {
      Stage stage;
      Item* ann = stage.Edit(stage.driver);
      ann->marked = true;
      ann->walks = {Walked(150, 1.5, 100)};   // to 240, and not there before
      if (until >= 0) ann->walks.push_back(Walked(until, 1, 200));
      ann->rides = stage.car;
      ann->rides_from = 300;
      ann->rides_until = until;
      ann->seat_body.file = "0123456789abcdef";
      ann->seat_body.from = 5;
      ann->seat_body_at = 300;
      ann->gun.held = {GunHeld{0, kPistol, 0}, GunHeld{340, kRifle, 0}};
      ann->gun.shots = {GunShot{350, 0, {1, 2, 3}, 0, {}}};
      ann->clips = {Performed(0, 60), Performed(400, 40)};
      ann->faces = {FaceKey{0, "talk"}, FaceKey{420, "angry"}};
      // One of the street who was seen for a while, and found on the seat behind; and one of it nobody saw before that.
      const int passer = stage.doc.AddItem(ItemKind::Actor, "Passer-by");
      for (const int id : {passer, stage.other}) {
        Item* they = stage.Edit(id);
        they->passing = true;
        they->rides = stage.car;
        they->seat = id == passer ? 1 : 2;
        they->rides_from = 300;
        they->rides_until = until;
        if (id == passer) they->walks = {Walked(0, 0.5, 300), Walked(150, 1, 310)};
        they->away = {Away{id == passer ? 210 : 0, 300, false, true}};
        if (id == passer) they->away.insert(they->away.begin(), Away{30, 150, false, false});
      }
      stage.doc.EndGesture();
      const std::string before = stage.Text();
      CHECK(stage.DragTo(let_go).size() == 3);
      stage.doc.EndGesture();
      for (const int id : {stage.driver, passer, stage.other}) {
        const Item& now = stage.Now(id);
        CHECK(now.rides_from == std::max(1, let_go) && now.rides_until == (until < 0 ? -1 : let_go + 300));
        CHECK(RidesAt(stage.doc.shot(), now, let_go) && InScene(stage.doc.shot(), now, let_go, kFps, MeasuredGaits()));
        CHECK(let_go < 2 || !RidesAt(stage.doc.shot(), now, let_go - 1));
      }
      CHECK(stage.Now(stage.driver).walks[0].start == 150);
      if (let_go < 210) {   // the gap of the first is none then, and not kept in a file
        stage.DragTo(300);
        stage.doc.EndGesture();
        CHECK(stage.Text() == before);
        stage.DragTo(let_go);
        stage.doc.EndGesture();
      }
      std::string error;
      Film read;
      CHECK(FilmFromText(stage.Text(), &read, &error));
      stage.doc = Document(read);
      stage.DragTo(300);
      stage.doc.EndGesture();
      if (let_go < 210) stage.Edit(passer)->away.push_back(Away{210, 300, false, true});
      CHECK(stage.Text() == before);
    }
  }
}

// Out of it with no walk after, the ride is over no sooner than the walk to the car either: on foot again they would go on with that.
void NobodyIsOutBeforeTheyCame() {
  Stage stage;
  Item* ann = stage.Edit(stage.driver);
  ann->walks = {Walked(0, 4, 100)};
  ann->rides = stage.car;
  ann->rides_from = 300;
  ann->rides_until = 400;
  stage.doc.EndGesture();
  stage.DragTo(0);
  CHECK(stage.Now(stage.driver).rides_from == 140 && stage.Now(stage.driver).rides_until == 240);
  // Put into it by hand in the middle of a walk, and out of it in the middle of the next: the one stays and the other goes along.
  ann = stage.Edit(stage.driver);
  stage.Edit(stage.car)->drives[0].start = 300;
  ann->walks = {Walked(200, 2, 100), Walked(480, 2, 100)};
  ann->rides_from = 300;
  ann->rides_until = 500;
  stage.doc.EndGesture();
  stage.DragTo(480);
  const Item& now = stage.Now(stage.driver);
  CHECK(now.rides_from == 480 && now.rides_until == 680 && now.walks[0].start == 200 && now.walks[1].start == 660);
}

// Dragged as the editor does it (DirectorUi::DriveBarInput), a frame of the pointer at a time: the bar is where that is, and once it is
// held still nothing is stored. Fails if the bar snaps to the walk that goes along with it: it goes on in jumps, or by itself.
void TheBarIsWhereThePointerHasIt() {
  for (const int walks_from : {500, 600, 601, 602}) {
    Stage stage;
    Item* ann = stage.Edit(stage.driver);
    ann->walks = {Walked(0, 4, 100), Walked(walks_from, walks_from == 500 ? 100.0 / kFps : 5, 200)};
    ann->rides = stage.car;
    ann->rides_from = 300;
    ann->rides_until = walks_from;
    stage.doc.EndGesture();
    constexpr double kReach = 8;
    BarDrag<Drive> drag;
    drag.Take(stage.Now(stage.car).drives, 0, SnapEdges(stage.doc.shot(), stage.doc.playhead(), kFps, stage.car, -1, -1, 0));
    int stored = 0;
    const auto picture = [&](int pointer) {
      const int wanted = SnapBlock(pointer, 300, drag.edges(), kReach, nullptr);
      if (std::vector<Drive> drives; drag.To(wanted, &drives)) {
        stage.Store(std::move(drives));
        ++stored;
      }
      return stage.Now(stage.car).drives[0].start;
    };
    for (int pointer = 301; pointer <= 330; ++pointer) {
      const int at = picture(pointer);
      CHECK(pointer > 300 + std::max(0, walks_from - 600) + kReach ? at == pointer : std::abs(at - pointer) <= kReach);
    }
    const int moved = stored;
    for (int i = 0; i < 40; ++i) CHECK(picture(330) == 330);
    CHECK(stored == moved && stage.Now(stage.driver).walks[1].start == walks_from + 30);
  }
}

// The film grows for who went along alone, and for all they do. Fails if a performance falls off its end, or if one who stayed where
// they were, or a drive that was drawn, makes a film longer that the person made shorter.
void TheFilmGrowsForWhoWentAlong() {
  const auto end = [](const Stage& stage) { return CarriedEnd(stage.doc, stage.car, kStep); };
  Stage stage;
  stage.Edit(stage.car)->cues.clear();
  Item* ann = stage.Edit(stage.driver);
  ann->rides = stage.car;
  ann->rides_from = 300;
  ann->clips = {Performed(700, 180)};
  stage.doc.EditShot("Length")->length = 900;
  // Bob is in the car once it stands, and walks on for a minute.
  Item* bob = stage.Edit(stage.other);
  bob->rides = stage.car;
  bob->seat = 1;
  bob->rides_from = 700;
  bob->rides_until = 800;
  bob->walks = {Walked(800, 60, 200)};
  stage.doc.EndGesture();
  CHECK(end(stage) == 0);
  stage.DragTo(480);
  CHECK(end(stage) == 1060);
  stage.DragTo(300);
  CHECK(end(stage) == 0);   // back where it was: nobody went anywhere
  stage.DragTo(480);
  stage.doc.EndGesture();
  CHECK(end(stage) == 0);
  // A drawn drive beside it is moved.
  Drive drawn;
  drawn.start = 1000;
  drawn.points = {{20, 0, 0}, {30, 0, 0}};
  std::vector<Drive> drives = stage.Now(stage.car).drives;
  drives.push_back(drawn);
  stage.Store(drives);
  stage.doc.EndGesture();
  drives[1].start = 1001;
  CHECK(stage.Store(drives).empty() && end(stage) == 0);
  stage.doc.EndGesture();
  // What the person had cut off stays cut off, and what was in the film stays in it: 20 seconds of a walk that goes on to 60.
  Stage shorter;
  ann = shorter.Edit(shorter.driver);
  ann->rides = shorter.car;
  ann->rides_from = 300;
  ann->rides_until = 600;
  ann->walks = {Walked(600, 50, 200)};
  shorter.doc.EndGesture();
  shorter.DragTo(480);
  CHECK(end(shorter) == 1380);
  shorter.DragTo(200);
  CHECK(end(shorter) == 1100);
}

// Who rides another vehicle too, or is in this one while it stands, is timed to something else: they stay as they are. Fails if a
// part of them goes.
void WhoRidesElsewhereStays() {
  Stage stage;
  const int van = stage.doc.AddItem(ItemKind::Vehicle, "Speedo");
  const Ride drives{stage.car, 0, 300, 500}, once_it_stands{stage.car, 0, 700, -1}, before_it_drives{stage.car, 0, 100, 200};
  const std::vector<std::vector<Ride>> all = {
      {drives, Ride{van, 0, 600, -1}}, {Ride{van, 0, 0, 200}, drives}, {once_it_stands}, {before_it_drives}};
  for (const std::vector<Ride>& rides : all) {
    Item* ann = stage.Edit(stage.driver);
    ann->rides = 0;
    ann->later_rides = rides;
    SettleRides(ann);
    ann->walks = {Walked(800, 1, 200)};
    stage.doc.EndGesture();
    const Item before = stage.Now(stage.driver);
    CHECK(stage.DragTo(480).empty());
    const Item& now = stage.Now(stage.driver);
    CHECK(now.rides_from == before.rides_from && now.rides_until == before.rides_until && now.walks[0].start == 800);
    stage.DragTo(300);
    stage.doc.EndGesture();
  }
}

// The doors and the things of the world go along too, each step from the one before: also they are what they were after the film's
// start.
void TheWorldGoesThroughTheFilmsStart() {
  Stage stage;
  stage.Drives();
  Shot* shot = stage.doc.EditShot("World");
  for (const int ride : {stage.car, 0}) {
    WorldDoor door;
    door.id = 5 + static_cast<uint64_t>(ride);
    door.by = stage.driver;
    door.ride = ride;
    for (const int frame : {0, 1, 20}) door.keys.push_back({(ride ? 300 : 501) + frame, frame / 20.0f});
    shot->doors.push_back(door);
    WorldThing thing;
    thing.id = 9 + static_cast<uint64_t>(ride);
    thing.model = 3;
    thing.by = stage.driver;
    thing.ride = ride;
    for (const int frame : {0, 1, 20}) {
      WorldThingKey key;
      key.frame = (ride ? 300 : 501) + frame;
      thing.keys.push_back(key);
    }
    shot->things.push_back(thing);
  }
  stage.doc.EndGesture();
  const std::string before = stage.Text();
  stage.DragTo(480);
  CHECK(stage.doc.shot().doors[0].keys[0].frame == 480 && stage.doc.shot().doors[1].keys[0].frame == 681);
  CHECK(stage.doc.shot().things[0].keys[0].frame == 480 && stage.doc.shot().things[1].keys[0].frame == 681);
  stage.DragAboutTo(300);
  CHECK(stage.Text() == before);
}

}  // namespace

int main() {
  TheExplosionGoesWithItsDrive();
  ADriveTakenOutTakesItsExplosion();
  ADrawnDriveMovesNothing();
  WhoRidesGoesWithTheDrive();
  ADriveBeforeTheyCameToTheCar();
  WhoChangesClothesOnTheSeat();
  WhatTheyHadOnBeforeTheRideIsKept();
  WhoSatInItFromTheStartWaits();
  WhoRidesElsewhereStays();
  WhoWalkedToItDoesSoAgain();
  NobodyIsOutBeforeTheyCame();
  TheBarIsWhereThePointerHasIt();
  TheFilmGrowsForWhoWentAlong();
  TheWorldGoesThroughTheFilmsStart();
  return test::Finish("ride_carry_tests");
}
