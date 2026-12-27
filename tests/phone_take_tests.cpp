#include "check.h"
#include "core/camera_track.h"
#include "core/film_io.h"
#include "core/phone_take.h"

using namespace gta6d;

int main() {
  Film film;
  film.fps = 60;
  film.shots.emplace_back();
  film.shots.front().length = 240;
  Item camera;
  camera.kind = ItemKind::Camera;
  camera.id = 2;
  camera.name = "Camera 1";
  camera.keys = {37};
  camera.views.emplace_back();
  camera.phone_portrait = camera.phone_overlay = camera.phone_walk = true;
  camera.phone_pace = 0.75f;
  film.shots.front().items.push_back(camera);
  Document doc(film);
  doc.Select(2);
  doc.SetPlayhead(42);
  doc.SetLookingThrough(true);
  PhoneTake take;
  CHECK(take.Arm(doc, camera));
  CHECK(take.armed() && !doc.playing() && !doc.looking_through());
  CameraView view;
  view.yaw = 0.1f;
  take.Tick(doc, view);
  CHECK(take.armed() && doc.playhead() == 42 && !doc.CanUndo());
  take.Cancel();
  CHECK(!take.armed() && !take.active() && doc.shot().items.size() == 1);
  doc.Play();
  CHECK(take.Arm(doc, camera));
  CHECK(!doc.playing());
  doc.SetPlayhead(51);
  view.yaw = 0.7f;
  view.position[0] = 15;
  view.fov = 65;
  take.Tick(doc, view);
  doc.TogglePlay();
  take.Tick(doc, view);
  CHECK(take.active());
  doc.Advance(0.5f);
  view.yaw = 0.9f;
  view.position[0] = 18;
  view.fov = 47;
  take.Tick(doc, view);
  doc.TogglePlay();
  take.Tick(doc, view);
  const int id = take.Finish(doc);
  CHECK(id > 2 && doc.selected_id() == id && !doc.playing());
  if (!doc.selected() || doc.selected()->played.size() != 2) return 1;
  const auto& recorded = *doc.selected();
  CHECK(recorded.phone_seed == 2 && recorded.phone_overlay && recorded.phone_walk && recorded.phone_portrait);
  CHECK(IsPhoneTake(recorded) && !IsPhoneTake(doc.shot().items[0]));
  CHECK(recorded.phone_pace == 0.75f && recorded.keys.empty());
  CHECK(recorded.played.front().frame == 51 && recorded.played.front().yaw == 0.7f);
  CHECK(recorded.played.front().fov == 65 && recorded.played.front().position[0] == 15);
  CHECK(recorded.played.back().frame == 81 && recorded.played.back().fov == 47);
  CHECK(doc.shot().items[0].keys == camera.keys);
  Film saved;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &saved, &error));
  const auto* back = ViewCamera(saved.shots.front(), id);
  CHECK(back && back->phone_seed == 2 && back->played.size() == 2);
  if (back) {
    FlyPose p;
    float fov = 0;
    CHECK(PathOf(*back, 60).Sample(66.0f / 60, &p, &fov));
    CHECK(p.position[0] > 16 && p.position[0] < 17 && fov > 55 && fov < 57);
  }
  CHECK(doc.Undo() && doc.shot().items.size() == 1 && !doc.CanUndo());
  CHECK(doc.Redo() && doc.shot().items.size() == 2);
  doc.SetPlayhead(239);
  CHECK(!take.Arm(doc, camera));
  Film fresh = film;
  fresh.shots.front().items.front().keys.clear();
  Document phone(fresh);
  phone.Select(2);
  CHECK(take.Arm(phone, *phone.selected()));
  phone.Play();
  take.Tick(phone, view);
  phone.Advance(0.3f);
  take.Tick(phone, view);
  phone.TogglePlay();
  CHECK(take.Finish(phone) == 2);
  CHECK(phone.shot().items.size() == 1 && phone.selected()->played.size() >= 2);
  CHECK(phone.Undo() && phone.selected()->played.empty());
  return test::Finish("phone_take_tests");
}
