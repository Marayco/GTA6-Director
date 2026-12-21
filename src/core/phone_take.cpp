#include "core/phone_take.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace gta6d {

bool PhoneTake::Arm(Document& doc, const Item& camera) {
  if (active() || camera.kind != ItemKind::Camera || doc.cinematic() || doc.frozen() ||
      doc.playhead() >= doc.shot().length - 1) return false;
  camera_ = camera.id;
  shot_ = doc.shot_index();
  serial_ = doc.serial();
  views_.clear();
  if (doc.playing()) doc.TogglePlay();
  doc.SetLookingThrough(false);
  return true;
}

bool PhoneTake::Matches(const Document& doc) const {
  return camera_ != 0 && doc.serial() == serial_ && doc.shot_index() == shot_;
}

void PhoneTake::Tick(Document& doc, const CameraView& lens) {
  if (!Matches(doc)) return;
  if (armed()) {
    const Item* source = ViewCamera(doc.shot(), doc.selected_id());
    if (!source || source->id != camera_ || doc.cinematic() || doc.looking_through() || doc.frozen()) {
      Cancel();
      return;
    }
    if (!doc.playing()) return;
    // Latch the final framing immediately before playback's first step.
    doc.PlayRange(doc.playhead(), doc.shot().length - 1);
  }
  const double frame = doc.time();
  if (!std::isfinite(frame) || (!views_.empty() && frame <= views_.back().frame)) return;
  PlayedView view;
  view.frame = frame;
  std::copy_n(lens.position, 3, view.position);
  view.yaw = lens.yaw;
  view.pitch = lens.pitch;
  view.roll = lens.roll;
  view.fov = lens.fov;
  views_.push_back(view);
}

int PhoneTake::Finish(Document& doc) {
  const bool valid = Matches(doc);
  const int id = std::exchange(camera_, 0);
  if (!valid || views_.size() < 2 || views_.back().frame - views_.front().frame < 1) return 0;
  const auto& items = doc.shot().items;
  const auto source = std::find_if(items.begin(), items.end(), [id](const Item& item) { return item.id == id; });
  if (source == items.end() || source->kind != ItemKind::Camera) return 0;
  const int seed = source->phone_seed > 0 ? source->phone_seed : id;
  const bool walk = source->phone_walk, overlay = source->phone_overlay, portrait = source->phone_portrait;
  const float pace = source->phone_pace;
  const float smooth = source->smooth;
  const float rattle = source->rattle;
  const float flash = source->phone_flash;
  const bool af_breathe = source->af_breathe;
  int number = 1;
  std::string name;
  do {
    name = "Phone take " + std::to_string(number++);
  } while (std::any_of(items.begin(), items.end(), [&](const Item& item) { return item.name == name; }));
  doc.Stop();
  // An empty phone is the recorder itself. Keep its name, selection and tape.
  const bool empty_phone = !source->locked && source->keys.empty() && source->played.empty() &&
                           (walk || overlay || portrait);
  const int take = empty_phone ? id : doc.AddItem(ItemKind::Camera, name, "record-phone");
  Item* camera = doc.EditItem(take, "Record phone take", "record-phone");
  if (!camera) return 0;
  camera->played = std::move(views_);
  camera->detail = "Phone";
  camera->phone_seed = seed;
  camera->phone_walk = walk;
  camera->phone_overlay = overlay;
  camera->phone_portrait = portrait;
  camera->phone_pace = pace;
  camera->smooth = smooth;
  camera->rattle = rattle;
  camera->phone_flash = flash;
  camera->af_breathe = af_breathe;
  doc.EndGesture();
  return take;
}

}  // namespace gta6d
