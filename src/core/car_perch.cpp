#include "core/car_perch.h"

#include <algorithm>
#include <cmath>

#include "core/film.h"
#include "core/underneath.h"

namespace gta6d {

namespace {

constexpr float kPi = 3.14159265f;

// The poses' heights (`made_for`) and places, as measured in the game on 2026-12-18: sitting on the hood 0.35 m in
// from its front edge with the hood 0.48 m over what the clip was made for,
// on a Cavalcade XL and a Tailgater S; standing on the roof; leaning back on the hood 0.30 m out from it.
const std::vector<PerchKind> kKinds = {
    {"hood", "Sit on the hood", "Hood", "Performances/On a car/Sit on the hood (Man)",
     "Performances/On a car/Sit on the hood (Woman)", PerchWhere::Front, true, kPerchIn, 0, 0.78f, 0.0f, 0.55f, 1.45f, 0},
    {"hood-lean", "Lean back on the hood", "Lean", "Performances/On a car/Lean back on the hood (Man)",
     "Performances/On a car/Lean back on the hood (Woman)", PerchWhere::Front, false, -0.30f, 0, 0, 0.0f, 0.6f, 1.4f, 0},
    {"trunk", "Sit on the trunk", "Trunk", "Performances/On a car/Sit on the trunk (Man)",
     "Performances/On a car/Sit on the trunk (Woman)", PerchWhere::Back, true, kPerchIn, 0, 0.78f, kPi, 0.55f, 1.35f, 0},
    {"roof", "Stand on the roof", "Roof", "Performances/On a truck/Stand on the roof (Man)",
     "Performances/On a truck/Stand on the roof (Woman)", PerchWhere::Roof, true, 0, 0, 0.6f, 0.0f, 1.1f, 2.4f, 0},
    {"roof-right", "Sit on the roof, right side", "Roof edge", "Performances/On a car/Sit on the hood (Man)",
     "Performances/On a car/Sit on the hood (Woman)", PerchWhere::RoofEdge, true, 0.05f, 0, 0.78f, -kPi / 2, 1.1f, 2.3f,
     1},
    {"roof-left", "Sit on the roof, left side", "Roof edge", "Performances/On a car/Sit on the hood (Man)",
     "Performances/On a car/Sit on the hood (Woman)", PerchWhere::RoofEdge, true, 0.05f, 0, 0.78f, kPi / 2, 1.1f, 2.3f,
     -1},
    {"roof-lean-right", "Lean over the roof, right side", "Lean", "Performances/On a car/Lean over the roof (Man)",
     "Performances/On a car/Lean over the roof (Woman)", PerchWhere::Side, false, -0.35f, 0, 0, kPi / 2, 1.2f, 1.65f,
     1},
    {"roof-lean-left", "Lean over the roof, left side", "Lean", "Performances/On a car/Lean over the roof (Man)",
     "Performances/On a car/Lean over the roof (Woman)", PerchWhere::Side, false, -0.35f, 0, 0, -kPi / 2, 1.2f, 1.65f,
     -1},
    {"side-right", "Lean back on the right side", "Side", "Performances/On a car/Lean back on the side (Man)",
     "Performances/On a car/Lean back on the side (Woman)", PerchWhere::Side, false, -0.25f, 0.7f, 0, -kPi / 2, 1.1f, 2.6f,
     1},
    {"side-left", "Lean back on the left side", "Side", "Performances/On a car/Lean back on the side (Man)",
     "Performances/On a car/Lean back on the side (Woman)", PerchWhere::Side, false, -0.25f, 0.7f, 0, kPi / 2, 1.1f, 2.6f,
     -1},
};

// The height at `along` from samples `from + i * step`, between the two nearest that met the vehicle; below 0 when
// neither did.
float HeightAt(const std::vector<float>& line, float from, float step, float along) {
  if (line.empty() || step <= 0) return -1;
  const float at = (along - from) / step;
  const int below = static_cast<int>(std::floor(at));
  const int above = below + 1;
  const auto sample = [&](int i) { return i >= 0 && i < static_cast<int>(line.size()) ? line[static_cast<size_t>(i)] : -1.0f; };
  const float a = sample(below), b = sample(above);
  if (a < 0 && b < 0) return -1;
  if (a < 0) return b;
  if (b < 0) return a;
  const float t = at - static_cast<float>(below);
  return a + (b - a) * t;
}

}  // namespace

const std::vector<PerchKind>& PerchKinds() { return kKinds; }

const PerchKind* FindPerch(const std::string& key) {
  for (const PerchKind& kind : kKinds)
    if (key == kind.key) return &kind;
  return nullptr;
}

VehicleShape ShapeFromLines(const std::vector<float>& along, float along_from, float along_step, const std::vector<float>& across,
                            float across_step, float side, float origin_up) {
  VehicleShape shape;
  shape.side = side;
  shape.origin_up = origin_up;
  int first = -1, last = -1;
  float top = 0;
  for (size_t i = 0; i < along.size(); ++i) {
    if (along[i] < 0.15f) continue;  // the ground, or a line that met nothing of it
    if (first < 0) first = static_cast<int>(i);
    last = static_cast<int>(i);
    top = std::max(top, along[i]);
  }
  if (first < 0 || along_step <= 0 || side <= 0) return shape;
  // An edge is half a step past the last line that met the vehicle.
  shape.back = along_from + static_cast<float>(first) * along_step - along_step * 0.5f;
  shape.front = along_from + static_cast<float>(last) * along_step + along_step * 0.5f;
  // The roof: of the runs of lines that met it at about one height (each within 0.06 m of the one before, all within
  // 0.15 m of each other), the one longest and highest (its length by its height squared), 0.6 m long or more. Glass
  // lets a line through to the cabin (a sunroof; the Cavalcade XL's roof is glass for 1.2 m, its lines meeting the
  // seats at 0.45 m and the dashboard at 1.0 m): a run goes on past up to seven lines lower than it to more of it at its
  // height, unless something higher stands just after that (a bonnet raised through the roof's height past the
  // windshield). A bonnet or a boot lid standing open is higher, but steep or short: the person's Cypher had its
  // bonnet up, and the Cavalcade's tailgate stood open level at 2.2 m for 0.8 m behind a roof of 1.87 m for 2.8 m
  // (2026-12-18). A hood and a trunk are lower, and so is a pickup's bed.
  const auto at = [&](int i) { return i >= first && i <= last ? along[static_cast<size_t>(i)] : -1.0f; };
  int roof_first = -1, roof_last = -1;
  float roof = 0, best = 0;
  for (int i = first; i <= last; ++i) {
    if (at(i) < 0.15f) continue;
    int j = i;
    float low = at(i), high = at(i), sum = at(i);
    while (j + 1 <= last && at(j + 1) >= 0.15f && std::fabs(at(j + 1) - at(j)) <= 0.06f &&
           std::max(high, at(j + 1)) - std::min(low, at(j + 1)) <= 0.15f) {
      ++j;
      low = std::min(low, at(j));
      high = std::max(high, at(j));
      sum += at(j);
    }
    const float height = sum / static_cast<float>(j - i + 1);
    // On past glass, both ways.
    const auto at_height = [&](int k) { return at(k) >= 0.15f && std::fabs(at(k) - height) <= 0.12f; };
    const auto higher_near = [&](int k, int way) {
      for (int n = 1; n <= 3; ++n)
        if (at(k + way * n) > height + 0.12f) return true;
      return false;
    };
    int span_first = i, span_last = j;
    for (const int way : {1, -1}) {
      int end = way > 0 ? span_last : span_first;
      for (bool grew = true; grew;) {
        grew = false;
        for (int gap = 1; gap <= 8; ++gap) {
          const int k = end + way * gap;
          if (k < first || k > last) break;
          if (at_height(k)) {
            if (gap > 1 && higher_near(k, way)) break;
            end = k;
            grew = true;
            break;
          }
          if (at(k) > height - 0.12f) break;   // not glass: a step up or down of the body
        }
      }
      (way > 0 ? span_last : span_first) = end;
    }
    const float length = static_cast<float>(span_last - span_first + 1) * along_step;
    if (static_cast<float>(j - i + 1) * along_step >= 0.6f - 1e-3f && length * height * height > best) {
      best = length * height * height;
      roof = height;
      roof_first = span_first;
      roof_last = span_last;
    }
    i = j;
  }
  if (roof_first >= 0) {
    shape.roof = roof;
    shape.roof_along = along_from + static_cast<float>(roof_first + roof_last) * 0.5f * along_step;
    shape.roof_length = static_cast<float>(roof_last - roof_first + 1) * along_step;
  } else {
    // Nothing long and level on top (an open car, a bike): no roof to be on; the highest it is stands for it below.
    shape.roof_along = (shape.front + shape.back) * 0.5f;
  }
  const float over = roof_first >= 0 ? roof : top;
  // The roof's half width: the furthest line across that met it within 0.12 m of its height.
  shape.roof_side = 0;
  if (roof_first >= 0) {
    for (size_t i = 0; i < across.size(); ++i)
      if (across[i] >= roof - 0.12f && across[i] <= roof + 0.12f) shape.roof_side = std::max(shape.roof_side, static_cast<float>(i) * across_step);
    shape.roof_side = std::min(shape.roof_side + across_step * 0.5f, side);
  }

  // The hood: kPerchIn in from the front, flat enough to sit on (a van's nose rises), and below the roof.
  const float hood = HeightAt(along, along_from, along_step, shape.front - kPerchIn);
  const float hood_further = HeightAt(along, along_from, along_step, shape.front - kPerchIn - 0.35f);
  if (hood > 0.15f && hood < over - 0.3f && std::fabs(hood_further - hood) < 0.3f) shape.hood = hood;
  // A trunk: a deck at the back that stays level for a while before the rear glass (a hatch or an SUV's back rises).
  const float trunk = HeightAt(along, along_from, along_step, shape.back + kPerchIn);
  const float trunk_further = HeightAt(along, along_from, along_step, shape.back + kPerchIn + 0.35f);
  if (trunk > 0.15f && trunk < over - 0.25f && std::fabs(trunk_further - trunk) < 0.12f) shape.trunk = trunk;
  shape.known = true;
  return shape;
}

float PerchSurface(const PerchKind& kind, const VehicleShape& shape) {
  switch (kind.where) {
    case PerchWhere::Front: return shape.hood;
    case PerchWhere::Back: return shape.trunk;
    case PerchWhere::Roof:
    case PerchWhere::RoofEdge:
    case PerchWhere::Side: return shape.roof;
  }
  return 0;
}

bool PerchFits(const PerchKind& kind, const VehicleShape& shape) {
  if (!shape.known) return false;
  const float surface = PerchSurface(kind, shape);
  if (surface <= 0 || surface < kind.lowest || surface > kind.highest) return false;
  switch (kind.where) {
    case PerchWhere::Roof: return shape.roof_length >= 0.8f && shape.roof_side >= 0.35f;
    case PerchWhere::RoofEdge: return shape.roof_length >= 0.6f && shape.roof_side >= 0.35f;
    default: return true;
  }
}

namespace {

// The spot's place in the vehicle's frame, on the ground under it (across, along).
void SpotOn(const PerchKind& kind, const VehicleShape& shape, float& across, float& along) {
  across = 0;
  along = 0;
  switch (kind.where) {
    case PerchWhere::Front: along = shape.front - kind.in; break;
    case PerchWhere::Back: along = shape.back + kind.in; break;
    case PerchWhere::Roof: along = shape.roof_along + kind.shift; break;
    case PerchWhere::RoofEdge:
      along = shape.roof_along + kind.shift;
      across = static_cast<float>(kind.side) * (shape.roof_side - kind.in);
      break;
    case PerchWhere::Side:
      along = shape.roof_along + kind.shift;
      across = static_cast<float>(kind.side) * (shape.side - kind.in);
      break;
  }
}

}  // namespace

PerchPlace PlaceOn(const PerchKind& kind, const VehicleShape& shape, float feet_below) {
  PerchPlace place;
  SpotOn(kind, shape, place.across, place.along);
  // The ped's origin is `feet_below` over its feet; the clip's origin is on the ground the pose was made for, so it
  // goes up by as much as the vehicle's surface is over that.
  const float lift = kind.on_top ? PerchSurface(kind, shape) - kind.made_for : 0.0f;
  place.up = feet_below - shape.origin_up + lift;
  place.turn = kind.turn;
  return place;
}

void PerchMarker(const PerchKind& kind, const VehicleShape& shape, float out[3]) {
  SpotOn(kind, shape, out[0], out[1]);
  out[2] = kind.on_top ? PerchSurface(kind, shape) : 0.0f;
}

std::string PerchPose(const PerchKind& kind, bool woman) {
  return woman && kind.woman && *kind.woman ? kind.woman : kind.man;
}

void PerchToWorld(const float local[3], const float ground[3], float heading, float out[3]) {
  const float s = std::sin(heading), c = std::cos(heading);
  // Facing h the vehicle looks along (-sin h, 0, -cos h); its right is (cos h, 0, -sin h).
  out[0] = ground[0] + local[0] * c - local[1] * s;
  out[1] = ground[1] + local[2];
  out[2] = ground[2] - local[0] * s - local[1] * c;
}

const Item* VehiclePerchedOn(const Shot& shot, const Item& actor) {
  if (actor.kind != ItemKind::Actor || actor.perch == 0 || actor.perch_spot.empty() || !FindPerch(actor.perch_spot)) return nullptr;
  for (const Item& item : shot.items)
    if (item.id == actor.perch && item.kind == ItemKind::Vehicle) return &item;
  return nullptr;
}

int PercherOn(const Shot& shot, int vehicle, const std::string& spot, int except) {
  for (const Item& item : shot.items)
    if (item.kind == ItemKind::Actor && item.id != except && item.perch == vehicle && item.perch_spot == spot) return item.id;
  return 0;
}

bool PerchActor(Document* doc, int actor, int vehicle, const std::string& spot, std::string_view gesture) {
  const Item* who = nullptr;
  const Item* car = nullptr;
  for (const Item& item : doc->shot().items) {
    if (item.id == actor && item.kind == ItemKind::Actor) who = &item;
    if (vehicle != 0 && item.id == vehicle && item.kind == ItemKind::Vehicle) car = &item;
  }
  if (!who) return false;
  const std::string name = who->name;
  if (vehicle == 0) {
    if (who->perch == 0) return false;
    if (Item* edit = doc->EditItem(actor, "Take " + name + " off the vehicle", gesture)) {
      edit->perch = 0;
      edit->perch_spot.clear();
    }
    if (gesture.empty()) doc->EndGesture();
    return true;
  }
  const PerchKind* kind = FindPerch(spot);
  if (!car || !kind) return false;
  if (who->perch == vehicle && who->perch_spot == spot) return false;
  std::string label = kind->name;
  if (!label.empty() && label[0] >= 'A' && label[0] <= 'Z') label[0] = static_cast<char>(label[0] - 'A' + 'a');
  label = name + ": " + label + " of the " + car->name;
  const std::string own_gesture = gesture.empty() ? std::string("perch") : std::string(gesture);
  if (const int had = PercherOn(doc->shot(), vehicle, spot, actor)) {
    if (Item* other = doc->EditItem(had, label, own_gesture)) {
      other->perch = 0;
      other->perch_spot.clear();
    }
  }
  if (Item* edit = doc->EditItem(actor, label, own_gesture)) {
    edit->perch = vehicle;
    edit->perch_spot = spot;
    edit->rides = edit->seat = edit->rides_from = 0;
    edit->rides_until = -1;
    edit->later_rides.clear();
    if (GesturesGoOver(*edit)) LayGesturesOver(edit);   // its pose on the vehicle stays under them
  }
  if (gesture.empty()) doc->EndGesture();
  return true;
}

std::string PerchLabel(const Shot& shot, const Item& actor) {
  const Item* vehicle = VehiclePerchedOn(shot, actor);
  if (!vehicle) return "On foot";
  std::string name = FindPerch(actor.perch_spot)->name;
  if (!name.empty() && name[0] >= 'A' && name[0] <= 'Z') name[0] = static_cast<char>(name[0] - 'A' + 'a');
  return vehicle->name + ", " + name;
}

}  // namespace gta6d
