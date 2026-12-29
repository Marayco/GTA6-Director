// An actor in a vehicle's seat (core/ride.h): the Actor page's Seat row, a list of the seats of the
// film's vehicles and On foot, and under it, while he rides, the frame he is in the seat from and the one
// he gets out at, and when he rides again after (Item::later_rides). Only for a
// game that seats people (Host::CanSeat), and only in a film that has a vehicle.

#include <algorithm>
#include <string>
#include <vector>

#include "core/car_perch.h"
#include "core/ride.h"
#include "core/timecode.h"
#include "core/underneath.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {

void DirectorUi::DrawSeat(int item_id, const std::string& name) {
  if (!host_->CanSeat()) return;
  const Shot& shot = doc_->shot();
  const Item* actor = nullptr;
  for (const Item& one : shot.items) {
    if (one.id == item_id && one.kind == ItemKind::Actor) actor = &one;
  }
  if (!actor) return;
  const Item* ridden = VehicleRidden(shot, *actor);
  const auto code = [](int vehicle, int seat) { return vehicle * kMostSeats + seat + 1; };
  std::vector<DropdownOption> options{{0, "On foot", ""}};
  for (const Item& vehicle : shot.items) {
    if (vehicle.kind != ItemKind::Vehicle) continue;
    int seats = std::max(0, std::min(kMostSeats, host_->SeatsOf(vehicle.kit)));
    // The seat he has is listed whatever the game says of the vehicle now.
    if (ridden == &vehicle) seats = std::max(seats, std::min(kMostSeats, actor->seat + 1));
    for (int seat = 0; seat < seats; ++seat) {
      DropdownOption option;
      option.value = code(vehicle.id, seat);
      std::string where = SeatName(seat);
      where[0] = static_cast<char>(where[0] - 'A' + 'a');
      option.label = vehicle.name + ", " + where;
      const int other = RiderOn(shot, vehicle.id, seat, item_id);
      for (const Item& one : shot.items) {
        if (other != 0 && one.id == other) option.detail = one.name + " sits here";
      }
      options.push_back(std::move(option));
    }
  }
  if (options.size() == 1) return;   // no vehicle in the film
  const int current = ridden ? code(ridden->id, actor->seat) : 0;
  int chosen = current;
  if (DropdownField("seat", "Seat", options, current,
                    "Where " + name + " sits: on a seat of one of the film's vehicles, going where it goes, or on foot", &chosen)) {
    const int vehicle = chosen ? (chosen - 1) / kMostSeats : 0;
    const int seat = chosen ? (chosen - 1) % kMostSeats : 0;
    std::string car;
    for (const Item& one : shot.items) {
      if (one.id == vehicle) car = one.name;
    }
    std::vector<MadeRoom> others;
    if (SeatActor(doc_, item_id, vehicle, seat, &others)) {
      host_->Recast();
      std::string where = SeatName(seat);
      where[0] = static_cast<char>(where[0] - 'A' + 'a');
      const std::string taken = MadeRoomText(doc_->shot(), others, doc_->film().fps);
      Notify(vehicle == 0 ? name + " is on foot again."
             : taken.empty() ? name + " sits in the " + car + ": " + where + "."
                             : name + " sits in the " + car + ": " + where + ". " + taken);
    }
    return;
  }
  if (!ridden) return;
  // From when: the film's start, the frame it is now, or the playhead.
  const int fps = std::max(1, doc_->film().fps);
  const int from = actor->rides_from <= 1 ? 0 : actor->rides_from;   // from the second frame on is from the start (core/ride.h RidesOf)
  const int playhead = doc_->playhead();
  std::vector<DropdownOption> starts{{1, "The film's start", ""}};
  if (from > 0) starts.push_back({from + 1, "From " + FormatTimecode(from, fps), ""});
  if (playhead > 0 && playhead != from) starts.push_back({playhead + 1, "From the playhead", FormatTimecode(playhead, fps)});
  int start = from + 1;
  if (DropdownField("seat-from", "In it from", starts, from + 1,
                    "From when " + name + " is in the seat: before that " + name + " is where its mark and walks have it, and gets in when the film comes there",
                    &start)) {
    std::vector<MadeRoom> others;
    if (SetRideStart(doc_, item_id, start - 1, &others)) {
      host_->Recast();
      if (!others.empty()) Notify(MadeRoomText(doc_->shot(), others, fps));
    }
    return;
  }
  // Until when: the film's end, the frame he gets out at now, or the playhead (after he gets in).
  const int until = actor->rides_until;
  std::vector<DropdownOption> ends{{0, "The film's end", ""}};
  if (until >= 0) ends.push_back({until + 1, "Out at " + FormatTimecode(until, fps), ""});
  if (playhead > from && playhead != until) ends.push_back({playhead + 1, "Out at the playhead", FormatTimecode(playhead, fps)});
  int end = until + 1;
  if (DropdownField("seat-until", "In it until", ends, until + 1,
                    "When " + name + " gets out: from then on " + name + " stands beside the door, and its walks after it set off from there",
                    &end)) {
    std::vector<MadeRoom> others;
    if (SetRideEnd(doc_, item_id, end - 1, &others)) {
      host_->Recast();
      std::string said = end > 0 ? name + " gets out at " + FormatTimecode(end - 1, fps) + "." : std::string();
      if (!others.empty()) said += (said.empty() ? "" : " ") + MadeRoomText(doc_->shot(), others, fps);
      if (!said.empty()) Notify(said);
    }
    return;
  }
  // The times he rides again (a recording where the person got in again): told, not chosen here.
  if (!actor->later_rides.empty()) {
    std::string again = "Then";
    for (const Ride& ride : actor->later_rides) {
      std::string car = "a vehicle";
      for (const Item& one : shot.items) {
        if (one.id == ride.vehicle && one.kind == ItemKind::Vehicle) car = "the " + one.name;
      }
      again += (again == "Then" ? " in " : "; in ") + car + " from " + FormatTimecode(ride.from, fps) +
               (ride.until >= 0 ? " to " + FormatTimecode(ride.until, fps) : std::string(" to the end"));
    }
    again += ".";
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, at.x, at.y, row_width_, again.c_str());
    NoteBox("seat:again");
    ImGui::Dummy(ImVec2(row_width_, px(4)));
  }
  const std::string problem = host_->SeatProblem(item_id);
  if (!problem.empty()) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, at.x, at.y, row_width_, problem.c_str());
    NoteBox("seat:problem");
    ImGui::Dummy(ImVec2(row_width_, px(4)));
  }
}

// An actor on one of the film's vehicles (core/car_perch.h): the Actor page's On a vehicle row, the spots the film's
// vehicles have (their hood, their roof...) and Off the vehicles. Dropping the actor on a spot in the picture does the
// same. Only for a game that can (Host::CanPerch), and only in a film that has a vehicle.
void DirectorUi::DrawPerch(int item_id, const std::string& name) {
  if (!host_->CanPerch()) return;
  const Shot& shot = doc_->shot();
  const Item* actor = nullptr;
  for (const Item& one : shot.items) {
    if (one.id == item_id && one.kind == ItemKind::Actor) actor = &one;
  }
  if (!actor) return;
  const std::vector<PerchKind>& kinds = PerchKinds();
  const int count = static_cast<int>(kinds.size());
  const auto code = [&](int vehicle, const std::string& key) {
    for (int i = 0; i < count; ++i) {
      if (key == kinds[static_cast<size_t>(i)].key) return vehicle * (count + 1) + i + 1;
    }
    return 0;
  };
  const Item* on = VehiclePerchedOn(shot, *actor);
  std::vector<DropdownOption> options{{0, "Off the vehicles", ""}};
  bool any = false;
  for (const Item& vehicle : shot.items) {
    if (vehicle.kind != ItemKind::Vehicle) continue;
    any = true;
    std::vector<std::string> keys;
    for (const PerchSpotNow& spot : host_->PerchSpots(vehicle.id)) keys.push_back(spot.key);
    // The spot it has is listed whatever the host says of the vehicle now.
    if (on == &vehicle && std::find(keys.begin(), keys.end(), actor->perch_spot) == keys.end()) keys.push_back(actor->perch_spot);
    for (const std::string& key : keys) {
      const PerchKind* kind = FindPerch(key);
      if (!kind) continue;
      DropdownOption option;
      option.value = code(vehicle.id, key);
      option.label = vehicle.name + ": " + kind->name;
      const int other = PercherOn(shot, vehicle.id, key, item_id);
      for (const Item& one : shot.items) {
        if (other != 0 && one.id == other) option.detail = one.name + " is there";
      }
      options.push_back(std::move(option));
    }
  }
  if (!any) return;   // no vehicle in the film
  const int current = on ? code(on->id, actor->perch_spot) : 0;
  int chosen = current;
  if (DropdownField("perch", "On a vehicle", options, current,
                    "Where on one of the film's vehicles " + name +
                        " is: on its hood, its trunk or its roof, or leaning on it, in the game's own pose for it (drop " + name +
                        " on a spot of a vehicle in the picture to do the same)",
                    &chosen)) {
    if (chosen == current) return;
    const int vehicle = chosen ? (chosen - 1) / (count + 1) : 0;
    const int index = chosen ? (chosen - 1) % (count + 1) : 0;
    const std::string key = chosen ? kinds[static_cast<size_t>(index)].key : std::string();
    PutOnSpot(item_id, vehicle, key);
  }
}

bool DirectorUi::PutOnSpot(int item_id, int vehicle, const std::string& key) {
  const Shot& shot = doc_->shot();
  std::string name, taken, car;
  for (const Item& one : shot.items) {
    if (one.id == item_id) name = one.name;
    if (vehicle != 0 && one.id == PercherOn(shot, vehicle, key, item_id)) taken = one.name;
    if (one.id == vehicle) car = one.name;
  }
  if (!PerchActor(doc_, item_id, vehicle, key)) return false;
  if (vehicle == 0) {
    Notify(name + " is off the vehicle, on its mark.");
    return true;
  }
  const PerchKind* kind = FindPerch(key);
  std::string what = kind ? kind->name : "";
  if (!what.empty()) what[0] = static_cast<char>(what[0] - 'A' + 'a');
  std::string text = name + ": " + what + " of the " + car + ".";
  if (!taken.empty()) text += " " + taken + " is on its mark again.";
  for (const Item& one : doc_->shot().items) {
    if (one.id == item_id && GesturesGoOver(one) && std::any_of(one.clips.begin(), one.clips.end(), [](const Clip& c) { return c.upper_body; })) {
      text += " What is on the track plays over it.";
    }
  }
  Notify(text);
  return true;
}

}  // namespace gta6d::ui
