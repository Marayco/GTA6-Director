#pragma once

// A picture that is some frames older than the film, as the game's is. Where everything stood in each frame is kept here
// apart from what the editor is told of it, and the marks it draws are held against that.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "core/drive_plan.h"
#include "core/film.h"
#include "core/ground_marks.h"
#include "core/seen_stands.h"

namespace gta6d::lab {

class LatePicture {
 public:
  int frames = 0;   // how much older; 0: the picture shows the film as it is
  // Somebody who goes with the film: at `from` and on by `step` a frame of it, or, with a vehicle, there in its own axes.
  struct Goer {
    int vehicle = 0;
    std::array<float, 3> from{}, step{};
  };
  std::map<int, Goer> goers;

  // A frame of the game: everything is put where the film has it.
  void Keep(const Document& film, const DriveTracks* tracks) {
    ++frame_;
    std::map<int, Stood>& now = stood_[frame_];
    SeenFilm told;
    told.time = film.scene_time();
    for (const Item& item : film.shot().items) {
      if (item.kind != ItemKind::Vehicle && item.kind != ItemKind::Prop) continue;
      Stood one{{item.position[0], item.position[1], item.position[2]}, item.heading * kRadians};
      const auto track = tracks && item.kind == ItemKind::Vehicle ? TrackOf(*tracks, item.id) : nullptr;
      if (track && !item.drives.empty()) {
        const VehiclePose pose = TrackAt(*track, told.time);
        one = {{pose.position[0], pose.position[1] - kVehicleRest, pose.position[2]}, pose.heading};
      }
      now[item.id] = one;
    }
    AddThings(film.shot(), &told);
    for (const Item& item : film.shot().items) {
      if (item.kind != ItemKind::Actor) continue;
      Stood one{{item.position[0], item.position[1], item.position[2]}, item.heading * kRadians};
      if (const auto goer = goers.find(item.id); goer != goers.end()) {
        const Goer& way = goer->second;
        const Stood base = way.vehicle ? now[way.vehicle] : Stood{};
        const float s = std::sin(base.heading), c = std::cos(base.heading), t = static_cast<float>(told.time);
        const float at[3] = {way.from[0] + way.step[0] * t, way.from[1] + way.step[1] * t, way.from[2] + way.step[2] * t};
        one = {{base.place[0] + c * at[0] + s * at[2], base.place[1] + at[1], base.place[2] - s * at[0] + c * at[2]}, base.heading};
      }
      now[item.id] = one;
      SeenStand stand;
      stand.item = item.id;
      stand.marked = true;
      std::copy(one.place, one.place + 3, stand.place);
      std::copy(one.place, one.place + 3, stand.body);
      stand.heading = one.heading;
      told.stands.push_back(stand);
    }
    films_.Push(frame_, std::move(told));
  }
  bool Seen(SeenFilm* out) const { return frames > 0 && frame_ > static_cast<uint64_t>(frames) && films_.Seen(static_cast<double>(frame_ - static_cast<uint64_t>(frames)), out); }
  // Where an actor is now.
  bool Where(int item, float out[3], float* heading) const {
    const auto now = stood_.find(frame_);
    if (frames <= 0 || now == stood_.end()) return false;
    const auto one = now->second.find(item);
    if (one == now->second.end()) return false;
    std::copy(one->second.place, one->second.place + 3, out);
    if (heading) *heading = one->second.heading;
    return true;
  }
  // The editor's marks of this frame: how far each is from its thing in the picture, and from where the film has it now.
  void Hold(const Document& film, const MarksFrame& marks) {
    if (frames <= 0) return;
    const uint64_t shown = std::max<uint64_t>(1, frame_ > static_cast<uint64_t>(frames) ? frame_ - static_cast<uint64_t>(frames) : 1);
    for (const Item& item : film.shot().items) {
      const GroundMark* mark = nullptr;
      for (const GroundMark& one : marks.marks) {
        if (one.item == item.id && one.state != MarkState::Faint) mark = &one;
      }
      if (!mark) continue;
      Kept& kept = kept_[item.id];
      const auto was = stood_[shown].find(item.id);
      kept.off.push_back(was == stood_[shown].end() ? -1 : Apart(*mark, was->second.place));
      kept.turned.push_back(was == stood_[shown].end() ? -1 : std::fabs(std::remainder(mark->heading - was->second.heading, 2 * kPi)));
      kept.hand.push_back(Apart(*mark, item.position));
      const auto is = stood_[frame_].find(item.id);
      kept.went.push_back(was == stood_[shown].end() || is == stood_[frame_].end() ? 0 : std::hypot(is->second.place[0] - was->second.place[0], is->second.place[2] - was->second.place[2]));
    }
  }
  // {"<its name>":{"off":[metres a frame],"turned":[radians],"hand":[metres],"went":[metres]}, ...}, the last frame at the end.
  // "went": how far the thing went since the picture.
  std::string Json(const Document& film) const {
    std::string out;
    for (const Item& item : film.shot().items) {
      const auto it = kept_.find(item.id);
      if (it == kept_.end()) continue;
      const Kept& kept = it->second;
      out += (out.empty() ? "\"" : ",\"") + item.name + "\":{\"off\":" + List(kept.off) + ",\"turned\":" + List(kept.turned) +
             ",\"hand\":" + List(kept.hand) + ",\"went\":" + List(kept.went) + "}";
    }
    return "{" + out + "}";
  }

 private:
  static constexpr float kPi = 3.14159265f, kRadians = kPi / 180;
  struct Stood {
    float place[3] = {0, 0, 0};
    float heading = 0;
  };
  struct Kept {
    std::vector<float> off, turned, hand, went;
  };
  // Along the ground: the marks' height is the ground's.
  static float Apart(const GroundMark& mark, const float place[3]) { return std::hypot(mark.middle[0] - place[0], mark.middle[2] - place[2]); }
  static std::string List(const std::vector<float>& values) {
    std::string out;
    char text[32];
    for (const float value : values) {
      std::snprintf(text, sizeof(text), "%s%.3f", out.empty() ? "" : ",", static_cast<double>(value));
      out += text;
    }
    return "[" + out + "]";
  }

  uint64_t frame_ = 0;
  SeenFilms films_;
  std::map<uint64_t, std::map<int, Stood>> stood_;
  std::map<int, Kept> kept_;
};

}  // namespace gta6d::lab
