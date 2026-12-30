#pragma once

// A scene that was opened in another part of the map comes in piece by piece: the ground without its buildings, then the
// buildings, its people without their clothes, its vehicles last. While it does, the editor shows the scene's own preview
// in place of the game's picture (ui/arrival_ui.cpp). When that begins, how far it has come and when it is over is worked
// out here.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace gta6d {

// What the host knows of the open scene (Host::Arrival).
struct ArrivalNow {
  bool can = false;               // it can tell
  double calm = 0;                // seconds for which the game has loaded nothing much (core/place_loading.h)
  int people = 0, people_here = 0, people_dressed = 0;
  int vehicles = 0, vehicles_here = 0;
  bool more = false;              // something else of the scene is on its way
  bool room = false;              // the inside of a building the camera is in was late, and is still to come (core/film_insides.h)
  int room_percent = 100;         // 0..100 interior streaming progress
  int map_percent = 100;          // 0..100 map/mesh streaming progress
  int lighting_percent = 100;     // 0..100 shaders/lighting settling progress
  uint64_t inside = 0;            // of a film that is played: which inside its camera is in there, 0 for none or not known yet; `room`: it is to come
  bool workspace = false;         // sync & cast readiness are scoped to the timeline's Workspace [In, Out]
  bool outside_workspace = false; // playhead is outside [In, Out]: plays freely without waiting for Workspace readiness
  bool short_of_memory = false;   // the PC is: all of it takes longer
};

class SceneArrival {
 public:
  static constexpr float kFar = 150.0f;       // metres: nearer, the place is loaded already
  static constexpr double kReadsBegin = 3.0;  // seconds: what was calm before that was the place the camera came from
  static constexpr double kCounts = 1.0;      // seconds: before that the people may be the last scene's
  static constexpr double kCalm = 3.0;        // without much being loaded: the place is there
  static constexpr double kMoreMost = 8.0;    // seconds, with all of it there, that something else is waited for
  static constexpr double kMost = 120.0;      // it is never waited for longer
  static constexpr double kClears = 0.25;     // the preview gives way to the picture in this time

  // A scene was opened whose first view is so many metres from the camera. While the last one's place is still on its way,
  // the camera is there already and the place is not.
  void Begin(float metres) {
    const bool still = on_ && !over_ && !place_;
    *this = SceneArrival();
    on_ = still || !std::isfinite(metres) || metres >= kFar;
  }
  // The person wants to see the picture as it is, or something else has it now.
  void Skip() { over_ = on_; }
  void Drop() { *this = SceneArrival(); }

  // Each frame of the editor.
  void Step(double seconds, const ArrivalNow& now) {
    if (!on_) return;
    if (over_) {
      clearing_ += std::max(0.0, seconds);
      if (clearing_ >= kClears) Drop();
      return;
    }
    since_ += std::max(0.0, seconds);
    place_ = place_ || (since_ >= kReadsBegin && now.calm >= kCalm);
    // A scene the game never takes is told thirty times, and is `more` all that while.
    const bool here = place_ && now.people_dressed >= now.people && now.vehicles_here >= now.vehicles;
    here_for_ = here ? here_for_ + std::max(0.0, seconds) : 0.0;
    const bool whole = here && (!now.more || here_for_ >= kMoreMost);
    const double all = 2.0 + 2.0 * now.people + now.vehicles;
    const double has = (place_ ? 2.0 : 0.0) + std::min(now.people_here, now.people) + std::min(now.people_dressed, now.people) +
                       std::min(now.vehicles_here, now.vehicles);
    part_ = whole ? 1.0f : since_ < kCounts ? 0.0f : std::max(part_, static_cast<float>(has / all));
    if (whole || since_ >= kMost) over_ = true;
  }

  bool on() const { return on_; }                  // the picture is covered, wholly or while it clears
  bool place() const { return place_; }            // the place itself has come
  double since() const { return since_; }
  float part() const { return part_; }             // how much of it is there, 0 to 1; never less than before
  float shown() const { return !on_ ? 0.0f : over_ ? 1.0f - static_cast<float>(std::min(1.0, clearing_ / kClears)) : 1.0f; }

 private:
  bool on_ = false, over_ = false, place_ = false;
  double since_ = 0, clearing_ = 0, here_for_ = 0;
  float part_ = 0;
};

// Whether the camera, once it has come to the opened scene's first view, has been sent somewhere else.
class CameraArrives {
 public:
  static constexpr float kThere = 5.0f, kAway = 20.0f;   // metres from that view
  // Each frame.
  bool Leaves(float metres) {
    there_ = there_ || metres <= kThere;
    return there_ && metres >= kAway;
  }

 private:
  bool there_ = false;
};

// What is still on its way, as one line: "Loading the map, 5 of 7 people dressed, 1 of 2 vehicles here"; empty with all of it
// there. An export and a still that wait for it say the same.
inline std::string StillToCome(bool place, const ArrivalNow& now) {
  std::string text;
  const auto add = [&](const std::string& part) { text += (text.empty() ? "" : ", ") + part; };
  const auto of = [](int here, int all) { return std::to_string(here) + " of " + std::to_string(all); };
  if (now.room) add("The room is still loading");
  else if (!place) add("Loading the map");
  if (now.people_here < now.people) add(of(now.people_here, now.people) + (now.people == 1 ? " person here" : " people here"));
  else if (now.people_dressed < now.people) add(of(now.people_dressed, now.people) + (now.people == 1 ? " person dressed" : " people dressed"));
  if (now.vehicles_here < now.vehicles) add(of(now.vehicles_here, now.vehicles) + (now.vehicles == 1 ? " vehicle here" : " vehicles here"));
  return text;
}

// What an export's or a still's card says until its first picture: what is still to come, a minute and more in a place just
// come to, then that its first view settles (the game's light and its finest meshes come late; a frozen moment keeps its
// light, and only the meshes come).
inline std::string ExportWaitText(bool loading, const ArrivalNow& now) {
  const std::string text = StillToCome(!loading, now);
  return (text.empty() ? "Waiting for the view to settle" : text) + "...";
}

// What is said of those the game did not make (`now`: "1 vehicle"), at a video's start and once more right before its first picture:
// nothing where that was `said` already. One may be refused while the video waits for it.
inline std::string MadeWithoutText(const std::string& now, const std::string& said = {}) {
  if (now.empty() || now == said) return {};
  return "The game did not make " + now + " of this film: the video is made without them.";
}

inline std::string ArrivalText(const SceneArrival& arrival, const ArrivalNow& now) {
  const std::string text = StillToCome(arrival.place(), now);
  return text.empty() ? "Almost there" : text;
}

struct StatusSync {
  int percent = 100;
  bool ready = true;
  std::string text;
};

inline StatusSync StatusSyncOf(const ArrivalNow& now) {
  StatusSync out;
  if (!now.can) return out;
  const double map_part = std::clamp(now.map_percent, 0, 100) / 100.0;
  const double room_part = std::clamp(now.room_percent, 0, 100) / 100.0;
  const double light_part = std::clamp(now.lighting_percent, 0, 100) / 100.0;
  const bool map_ready = !now.room && now.map_percent >= 100 && now.calm >= SceneArrival::kCalm;
  const bool cast_ready = now.people_here >= now.people && now.people_dressed >= now.people;
  const bool cars_ready = now.vehicles_here >= now.vehicles;
  const bool extra_ready = !now.more;
  out.ready = map_ready && cast_ready && cars_ready && extra_ready;

  // Balanced pillar weights so a large cast never hides an unloaded map or interior.
  double weight_all = 0.0;
  double weight_has = 0.0;
  const auto pillar = [&](double w, double part) {
    weight_all += w;
    weight_has += w * std::clamp(part, 0.0, 1.0);
  };
  pillar(25.0, map_part);
  if (now.room) pillar(20.0, room_part);
  if (now.people > 0) {
    const double cast_part =
        (std::min(now.people_here, now.people) + std::min(now.people_dressed, now.people)) / (2.0 * now.people);
    pillar(30.0, cast_part);
  }
  if (now.vehicles > 0) {
    pillar(15.0, static_cast<double>(std::min(now.vehicles_here, now.vehicles)) / static_cast<double>(now.vehicles));
  }
  pillar(15.0, extra_ready ? 1.0 : std::min(light_part, 0.95));

  out.percent = out.ready ? 100 : std::clamp(static_cast<int>(std::floor(weight_has / weight_all * 100.0)), 0, 99);
  const char* const scope = now.workspace ? "Workspace " : "Overall ";
  if (out.ready) {
    out.text = std::string(scope) + "100% (Ready)  \xC2\xB7  Map & lighting ready";
    if (now.people > 0) out.text += "  \xC2\xB7  Cast " + std::to_string(now.people_here) + "/" + std::to_string(now.people);
    if (now.vehicles > 0) out.text += "  \xC2\xB7  Vehicles " + std::to_string(now.vehicles_here) + "/" + std::to_string(now.vehicles);
    if (now.workspace && now.outside_workspace) out.text += "  \xC2\xB7  Free play (outside workspace)";
    return out;
  }
  out.text = std::string(scope) + std::to_string(out.percent) + "%";
  const auto add = [&](const std::string& part) { out.text += "  \xC2\xB7  " + part; };
  if (now.workspace && now.outside_workspace) add("Free play (outside workspace)");
  if (now.room) add("Interior " + std::to_string(std::clamp(now.room_percent, 0, 99)) + "%");
  if (!map_ready && now.map_percent < 100) add("Map " + std::to_string(std::clamp(now.map_percent, 0, 99)) + "%");
  else if (!now.room) add("Map 100%");
  if (now.people > 0) {
    if (now.people_here < now.people) add("Cast " + std::to_string(now.people_here) + "/" + std::to_string(now.people));
    else if (now.people_dressed < now.people) add("Outfits " + std::to_string(now.people_dressed) + "/" + std::to_string(now.people));
  }
  if (now.vehicles > 0 && now.vehicles_here < now.vehicles) {
    add("Vehicles " + std::to_string(now.vehicles_here) + "/" + std::to_string(now.vehicles));
  }
  if (!extra_ready) {
    if (now.lighting_percent < 100) add("Shaders/lighting " + std::to_string(std::clamp(now.lighting_percent, 0, 99)) + "%");
    else add("Finishing assets");
  }
  return out;
}

}  // namespace gta6d
