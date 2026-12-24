#include "core/underneath.h"

#include <cmath>
#include <string_view>

#include "core/anim_names.h"
#include "core/car_perch.h"
#include "core/film.h"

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

}  // namespace gta6d
