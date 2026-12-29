#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "core/drive_plan.h"
#include "core/film_io.h"
#include "core/gunplay.h"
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
  TestGunReloads();
  if (g_failed) return 1;
  std::printf("PASS audio_events_tests (%d checks)\n", g_checked);
  return 0;
}
