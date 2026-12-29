#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "core/drive_plan.h"
#include "core/film_io.h"
#include "core/gunplay.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/trim.h"
#include "core/walk_plan.h"

namespace {

int g_failed = 0;
int g_checked = 0;

void Check(bool ok, const char* what) {
  ++g_checked;
  if (!ok) {
    std::printf("FAIL %s\n", what);
    ++g_failed;
  }
}

void TestSirenAndRadioDrive() {
  gta6d::Document doc(gta6d::GameFilm());
  gta6d::Recording rec;
  rec.seconds = 5.0;
  rec.car_from = 0.0;
  for (int i = 0; i <= 50; ++i) {
    gta6d::BodySample s;
    s.seconds = i * 0.1;
    s.place = {static_cast<float>(i) * 0.5f, 0.0f, 0.0f};
    s.heading = 0.0f;
    s.engine = true;
    s.siren = (s.seconds >= 1.0 && s.seconds < 3.0);
    s.radio = (s.seconds >= 0.5 && s.seconds < 2.5) || (s.seconds >= 4.0);
    rec.car.push_back(s);
  }
  const gta6d::Recorded added =
      gta6d::AddRecordedDrive(&doc, 0, "Vehicles/Emergency/police", "Police", "", rec, gta6d::MeasuredGaits());
  Check(added.item > 0, "recorded drive added");
  const gta6d::Item* car = nullptr;
  for (const gta6d::Item& item : doc.shot().items) {
    if (item.id == added.item) car = &item;
  }
  Check(car != nullptr && car->drives.size() == 1, "car has 1 drive");
  if (!car || car->drives.empty()) return;
  const gta6d::Drive& drive = car->drives[0];
  Check(drive.siren_on.size() == 2, "siren has 1 on/off span");
  Check(std::fabs(drive.siren_on[0] - 1.0f) < 0.05f && std::fabs(drive.siren_on[1] - 3.0f) < 0.05f, "siren span times");
  Check(drive.radio_on.size() == 4, "radio has 2 on/off spans");

  // Bake and query frame-accurate SirenOn / RadioOn.
  gta6d::DriveWorld world;
  const gta6d::DriveTracks baked = gta6d::BakeDrives(doc.shot().items, doc.film().fps, world);
  const auto track = baked.by_item.find(added.item);
  Check(track != baked.by_item.end(), "baked track exists");
  if (track != baked.by_item.end()) {
    const int fps = doc.film().fps;
    Check(!track->second->SirenOn(0.5 * fps), "siren off at 0.5s");
    Check(track->second->SirenOn(1.5 * fps), "siren on at 1.5s");
    Check(!track->second->SirenOn(3.5 * fps), "siren off at 3.5s");
    Check(!track->second->RadioOn(0.2 * fps), "radio off at 0.2s");
    Check(track->second->RadioOn(1.0 * fps), "radio on at 1.0s");
    Check(!track->second->RadioOn(3.0 * fps), "radio off at 3.0s");
    Check(track->second->RadioOn(4.5 * fps), "radio on at 4.5s");
  }

  // Round-trip save/load.
  const std::string json = gta6d::FilmToText(doc.film());
  gta6d::Film loaded;
  std::string err;
  Check(gta6d::FilmFromText(json, &loaded, &err), "load film with siren_on/radio_on");
  const gta6d::Item* loaded_car = nullptr;
  for (const gta6d::Item& item : loaded.shots[0].items) {
    if (item.id == added.item) loaded_car = &item;
  }
  Check(loaded_car && loaded_car->drives.size() == 1 && loaded_car->drives[0].siren_on == drive.siren_on, "siren_on round-trips");
  Check(loaded_car && loaded_car->drives.size() == 1 && loaded_car->drives[0].radio_on == drive.radio_on, "radio_on round-trips");

  // Trim [1.5s .. 4.5s] -> siren [0 .. 1.5s], radio [0 .. 1.0s] and [2.5s .. 3.0s].
  gta6d::Shot trimmed = doc.shot();
  const int fps = doc.film().fps;
  Check(gta6d::TrimShot(&trimmed, static_cast<int>(1.5 * fps), static_cast<int>(4.5 * fps), fps, gta6d::MeasuredGaits()), "trim succeeds");
  const gta6d::Item* trim_car = nullptr;
  for (const gta6d::Item& item : trimmed.items) {
    if (item.id == added.item) trim_car = &item;
  }
  Check(trim_car && trim_car->drives.size() == 1 && trim_car->drives[0].siren_on.size() == 2, "trimmed siren_on");
  if (trim_car && trim_car->drives.size() == 1 && trim_car->drives[0].siren_on.size() == 2) {
    Check(std::fabs(trim_car->drives[0].siren_on[0] - 0.0f) < 0.05f && std::fabs(trim_car->drives[0].siren_on[1] - 1.5f) < 0.05f, "trimmed siren times");
  }
  Check(trim_car && trim_car->drives.size() == 1 && trim_car->drives[0].radio_on.size() == 4, "trimmed radio_on");
}

// A police car that stops with its siren on and whose driver gets out goes on with it, in a film that goes on after its drive
// and in one that is cut to begin after it; one whose siren was off by then stands there quiet. With the engine stopped as they
// got out its radio is off from there on, and the siren is not.
void TestASirenGoesOnAfterItsDrive() {
  for (const int kind : {0, 1, 2}) {
    const bool on = kind != 1, stopped = kind == 2;
    gta6d::Document doc(gta6d::GameFilm());
    gta6d::Recording rec;
    rec.seconds = 5.0;
    rec.car_from = 0.0;
    for (int i = 0; i <= 50; ++i) {
      gta6d::BodySample s;
      s.seconds = i * 0.1;
      s.place = {static_cast<float>(std::min(i, 40)) * 0.5f, 0.0f, 0.0f};
      s.engine = !stopped || i < 49;
      s.siren = s.seconds >= 1.0 && (on || s.seconds < 3.0);
      s.radio = s.siren;
      rec.car.push_back(s);
    }
    const int id = gta6d::AddRecordedDrive(&doc, 0, "Vehicles/Emergency/police", "Police", "", rec, gta6d::MeasuredGaits()).item;
    const int fps = doc.film().fps;
    // 1 for the siren and 2 for the radio.
    const auto after = [&](const gta6d::Shot& shot, double seconds) {
      const gta6d::DriveTracks baked = gta6d::BakeDrives(shot.items, fps, gta6d::DriveWorld());
      const auto track = baked.by_item.find(id);
      if (track == baked.by_item.end()) return 0;
      return (track->second->SirenOn(seconds * fps) ? 1 : 0) + (track->second->RadioOn(seconds * fps) ? 2 : 0);
    };
    const int stays = !on ? 0 : stopped ? 1 : 3;
    Check(after(doc.shot(), 0.5) == 0 && after(doc.shot(), 2.0) == 3, "siren and radio during the drive");
    Check(after(doc.shot(), 9.0) == stays, "siren and radio after the drive");
    gta6d::Shot cut = doc.shot();
    cut.length = 20 * fps;
    Check(gta6d::TrimShot(&cut, 8 * fps, 15 * fps, fps, gta6d::MeasuredGaits()), "trim past the drive");
    Check(after(cut, 0.0) == stays && after(cut, 6.0) == stays, "siren and radio in a film cut to begin after the drive");

    // A drawn drive after it is quiet, and so is the car in a film cut to begin after both.
    gta6d::Shot drawn = doc.shot();
    drawn.length = 40 * fps;
    for (gta6d::Item& item : drawn.items) {
      if (item.id != id) continue;
      gta6d::Drive further;
      further.start = 10 * fps;
      further.points = {{60, 0, 0}};
      item.drives.push_back(further);
    }
    Check(after(drawn, 9.0) == stays && after(drawn, 11.0) == 0 && after(drawn, 34.0) == 0, "quiet from the drawn drive on");
    Check(gta6d::TrimShot(&drawn, 30 * fps, 39 * fps, fps, gta6d::MeasuredGaits()), "trim past both drives");
    Check(after(drawn, 0.0) == 0 && after(drawn, 5.0) == 0, "quiet in a film cut to begin after both");
    for (const gta6d::Item& item : drawn.items) Check(item.id != id || item.drives.empty(), "nothing is left of the drives");
  }
}

// A horn sounded twice while driving, the second time to the end of the drive: heard at those moments and no longer, in the film,
// in one opened again and in one cut within the first; a film cut to begin after the drive is quiet, where a siren goes on.
void TestAHorn() {
  gta6d::Document doc(gta6d::GameFilm());
  gta6d::Recording rec;
  rec.seconds = 5.0;
  rec.car_from = 0.0;
  for (int i = 0; i <= 50; ++i) {
    gta6d::BodySample s;
    s.seconds = i * 0.1;
    s.place = {static_cast<float>(i) * 0.5f, 0.0f, 0.0f};
    s.horn = (i >= 10 && i < 20) || i >= 40;
    rec.car.push_back(s);
  }
  const int id = gta6d::AddRecordedDrive(&doc, 0, "Vehicles/Sedans/car", "Car", "", rec, gta6d::MeasuredGaits()).item;
  const int fps = doc.film().fps;
  const auto drives = [id](const gta6d::Shot& shot) {
    for (const gta6d::Item& item : shot.items) {
      if (item.id == id) return item.drives;
    }
    return std::vector<gta6d::Drive>{};
  };
  const auto heard = [&](const gta6d::Shot& shot, double seconds) {
    const gta6d::DriveTracks baked = gta6d::BakeDrives(shot.items, fps, gta6d::DriveWorld());
    const auto track = baked.by_item.find(id);
    return track != baked.by_item.end() && track->second->HornOn(seconds * fps);
  };
  const auto as_recorded = [&](const gta6d::Shot& shot) {
    return !heard(shot, 0.5) && heard(shot, 1.5) && !heard(shot, 2.5) && heard(shot, 4.5) && !heard(shot, 5.5) && !heard(shot, 9.0);
  };
  Check(drives(doc.shot()).size() == 1 && drives(doc.shot())[0].horn_on.size() == 4, "the horn has 2 spans");
  Check(as_recorded(doc.shot()), "the horn is heard when it was, and not past the drive");

  gta6d::Film loaded;
  std::string err;
  const std::string text = gta6d::FilmToText(doc.film());
  Check(gta6d::FilmFromText(text, &loaded, &err) && as_recorded(loaded.shots[0]), "the horn in a film opened again");

  gta6d::Shot cut = doc.shot();
  Check(gta6d::TrimShot(&cut, static_cast<int>(1.5 * fps), static_cast<int>(4.2 * fps), fps, gta6d::MeasuredGaits()), "trim within the horn");
  Check(heard(cut, 0.2) && !heard(cut, 1.0) && heard(cut, 2.6) && !heard(cut, 4.0), "the horn of a cut film");
  gta6d::Shot after = doc.shot();
  after.length = 20 * fps;
  Check(gta6d::TrimShot(&after, 8 * fps, 15 * fps, fps, gta6d::MeasuredGaits()) && !heard(after, 0.0) && !heard(after, 3.0), "quiet after the drive");

  // Taken out of the film, it is gone from what was baked before too, and from the file.
  gta6d::DriveBakery bakery;
  Check(gta6d::TrackOf(*bakery.Get(doc, gta6d::DriveWorld()), id)->HornOn(1.5 * fps), "the horn of the bakery");
  for (gta6d::Drive& drive : doc.EditItem(id, "Horn", "horn")->drives) drive.horn_on.clear();
  Check(!gta6d::TrackOf(*bakery.Get(doc, gta6d::DriveWorld()), id)->HornOn(1.5 * fps), "baked anew without the horn");
  Check(text.find("horn_on") != std::string::npos && gta6d::FilmToText(doc.film()).find("horn_on") == std::string::npos, "only a film with a horn says so");
}

// A horn is over with the last that was seen of it: a parked car hit with its alarm on, or one of a companion's, is followed again
// a minute later. Fails if it is carried along to there, as a siren is.
void TestAHornEndsWhereNobodyLooks() {
  gta6d::OtherTrack track;
  track.vehicle = track.stood = true;
  for (int i = 0; i <= 100; ++i) {
    gta6d::OtherSample s;
    s.body.seconds = i < 50 ? i * 0.1 : 55.0 + i * 0.1;   // seen to 4.9 s, and from 60 s on
    s.body.horn = i >= 40 && i < 50;
    track.samples.push_back(s);
  }
  const auto horn_of = [](const std::vector<gta6d::BodySample>& way) {
    gta6d::Document doc(gta6d::GameFilm());
    gta6d::Recording rec;
    rec.seconds = 65.0;
    rec.car_from = 0.0;
    rec.car = way;
    const int id = gta6d::AddRecordedDrive(&doc, 0, "Vehicles/Sedans/car", "Car", "", rec, gta6d::MeasuredGaits()).item;
    for (const gta6d::Item& item : doc.shot().items) {
      if (item.id == id && item.drives.size() == 1) return item.drives[0].horn_on;
    }
    return std::vector<float>{};
  };
  const auto over_by_five = [](const std::vector<float>& on) { return on.size() == 2 && std::fabs(on[0] - 4.0f) < 0.05f && on[1] > 4.8f && on[1] < 5.1f; };
  std::vector<gta6d::BodySample> way = gta6d::PlayablePart(track);
  Check(way.size() == track.samples.size() + 1 && over_by_five(horn_of(way)), "the horn of a car that stood ends");
  Check(over_by_five(horn_of(gta6d::WithEngine(way, {{30.0, false}}))), "and with its engine read meanwhile");
  way.clear();
  for (const gta6d::OtherSample& s : track.samples) way.push_back(s.body);
  Check(over_by_five(horn_of(way)), "the horn ends where the next look is far");
  for (size_t i = 50; i < way.size(); ++i) way[i].place[0] = 200;
  Check(over_by_five(horn_of(way)), "the horn of one that was put elsewhere ends");
  // Heard on both sides of it: twice, and quiet between.
  for (size_t i = 50; i < 60; ++i) way[i].horn = true;
  const std::vector<float> twice = horn_of(way);
  Check(twice.size() == 4 && twice[1] < 5.1f && twice[2] > 59.0f, "two horns with nothing between");
  // The engine stops while it sounds: no break in it.
  std::vector<gta6d::BodySample> near_by(way.begin(), way.begin() + 50);
  Check(horn_of(gta6d::WithEngine(near_by, {{4.45, false}})).size() == 2, "one horn while the engine stops");
}

void TestGunReloads() {
  std::vector<gta6d::GunSample> samples;
  for (int i = 0; i <= 40; ++i) {
    gta6d::GunSample s;
    s.seconds = i * 0.1;
    s.weapon = 0x7F0243FEu;
    // Two reload stretches: [1.0..1.4] and [2.5..2.8].
    s.reloading = (i >= 10 && i <= 14) || (i >= 25 && i <= 28);
    samples.push_back(s);
  }
  const gta6d::Gunplay gun = gta6d::GunplayOf(samples, 60, {});
  Check(gun.reloads.size() == 2, "two reload starts captured");
  if (gun.reloads.size() == 2) {
    Check(gun.reloads[0] == 60 && gun.reloads[1] == 150, "reload frames exact (60 and 150)");
  }
  Check(gta6d::ReloadsPlayed(gun, 55.0, 62.0, 15.0).size() == 1, "ReloadsPlayed fires across frame 60");
  Check(gta6d::ReloadsPlayed(gun, 62.0, 70.0, 15.0).empty(), "ReloadsPlayed does not double-fire");
  Check(gta6d::ReloadsPlayed(gun, 10.0, 80.0, 15.0).empty(), "ReloadsPlayed ignores large scrub jump");

  // Save/load round-trip and trim.
  gta6d::Film film = gta6d::GameFilm();
  film.shots[0].length = 300;
  gta6d::Item actor;
  actor.id = 99;
  actor.kind = gta6d::ItemKind::Actor;
  actor.name = "Lucia";
  actor.kit = "cs_lucia";
  actor.gun = gun;
  film.shots[0].items.push_back(actor);

  const std::string json = gta6d::FilmToText(film);
  gta6d::Film loaded;
  std::string err;
  Check(gta6d::FilmFromText(json, &loaded, &err), "load film with reloads");
  Check(!loaded.shots[0].items.empty() && loaded.shots[0].items.back().gun.reloads == gun.reloads, "reloads round-trip");

  gta6d::Shot trimmed = film.shots[0];
  Check(gta6d::TrimShot(&trimmed, 100, 200, 60, gta6d::MeasuredGaits()), "trim shot with reloads");
  Check(!trimmed.items.empty() && trimmed.items.back().gun.reloads.size() == 1 && trimmed.items.back().gun.reloads[0] == 50,
        "trimmed reload frame shifted to 50");
}

}  // namespace

int main() {
  TestSirenAndRadioDrive();
  TestASirenGoesOnAfterItsDrive();
  TestAHorn();
  TestAHornEndsWhereNobodyLooks();
  TestGunReloads();
  if (g_failed) return 1;
  std::printf("PASS audio_events_tests (%d checks)\n", g_checked);
  return 0;
}
