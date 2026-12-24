#include "core/underneath.h"

#include <algorithm>
#include <cmath>
#include <string_view>

#include "core/anim_names.h"
#include "core/car_perch.h"
#include "core/film.h"
#include "core/game_performances.h"

namespace gta6d {

bool PutUnderneath(Document* doc, int actor, const std::string& path) {
  const Item* who = nullptr;
  for (const Item& item : doc->shot().items) {
    if (item.id == actor && item.kind == ItemKind::Actor) who = &item;
  }
  if (!who || who->under == path || (!path.empty() && !IsPerformancePath(path))) return false;
  const std::string label = path.empty() ? "Take away what " + who->name + " does underneath" : "Put it under " + who->name + "'s track";
  if (Item* edit = doc->EditItem(actor, label)) {
    edit->under = path;
    if (!path.empty()) LayGesturesOver(edit);
  }
  return true;
}

bool GesturesGoOver(const Item& actor) {
  return !actor.under.empty() || (actor.perch != 0 && actor.perch_spot != "roof");
}

bool PlaysOver(const std::string& path) {
  if (!IsPerformancePath(path)) return false;
  const std::string_view view(path);
  for (const std::string_view own : {std::string_view("Performances/On a car/"), std::string_view("Performances/On a truck/")}) {
    if (view.substr(0, own.size()) == own) return false;
  }
  return true;
}

int LayGesturesOver(Item* actor) {
  int laid = 0;
  for (Clip& clip : actor->clips) {
    if (clip.upper_body || !PlaysOver(clip.label)) continue;
    clip.upper_body = true;
    ++laid;
  }
  return laid;
}

std::string UnderneathOf(const Shot& shot, const Item& actor) {
  if (!actor.under.empty()) return actor.under;
  if (!VehiclePerchedOn(shot, actor)) return std::string();
  const PerchKind* kind = FindPerch(actor.perch_spot);
  return kind ? kind->name : std::string();
}

double UnderneathPhase(const Item& actor, double seconds, float clip_seconds) {
  if (clip_seconds <= 0) return 0;
  // Its own performance begins with the film, as a clip put at its start would.
  if (actor.under.empty()) seconds += actor.id * 1.7;
  const double rounds = seconds / clip_seconds;
  return rounds - std::floor(rounds);
}

const std::vector<JointTurn>& RoomForTheArms(const std::string& path) {
  static const std::vector<JointTurn> none;
  // The right elbow swung out 15 degrees about the line from the shoulder to the hand, which stays where it is and as it
  // is turned: 9.7 cm from the left hand's bones to that arm's, not 6.2.
  static const std::vector<JointTurn> hood = {{"r-arm", {-11.386f, -9.765f, 0.002f}, {}}, {"r-hand", {5.31f, -13.542f, 3.664f}, {}}};
  return path == "Performances/On a car/Lean back on the hood (Man)" ? hood : none;
}

float UnderneathShows(const Item& actor, double frame, int fps, bool goes_over) {
  double gestures = 0;
  const double second = std::max(1, fps);
  for (const Clip& clip : actor.clips) {
    if (!IsPerformancePath(clip.label)) continue;   // a scene, an act or an aim leaves the pose as it is on a vehicle
    const double in = (frame - clip.start) / second, out = (frame - clip.start - clip.length) / second;
    if (in < 0) continue;
    // One held, played backward or begun in its middle is there at once (KeepPerformances).
    const bool at_once = !goes_over || clip.hold || clip.reverse || clip.in >= 15;
    if (out < 0) gestures += at_once ? 1.0 : std::min(1.0, in / kClipBlendInMost);
    else if (goes_over) gestures += std::max(0.0, 1.0 - out / kClipBlendInMost);
  }
  return static_cast<float>(std::clamp(1.0 - gestures, 0.0, 1.0));   // one gesture into the next: never the lean between them
}

std::vector<JointTurn> WithRoom(const std::vector<JointTurn>& pose, const std::vector<JointTurn>& room, float shows) {
  std::vector<JointTurn> all = pose;
  for (JointTurn one : room) {
    for (float& v : one.turn) v *= shows;
    const auto own = std::find_if(all.begin(), all.end(), [&](const JointTurn& turn) { return turn.joint == one.joint; });
    if (own == all.end()) all.push_back(one);
    else TurnOfQuat(Times(QuatOfTurn(one.turn), QuatOfTurn(own->turn)), own->turn);
  }
  return all;
}

}  // namespace gta6d
