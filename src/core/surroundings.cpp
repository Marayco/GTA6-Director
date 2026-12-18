#include "core/surroundings.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace gta6d {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kDegree = kPi / 180.0f;
// The heights over the feet the lines go out at: a curb's, a step's, a ledge's, a seat's, a table's, a railing's, a
// car's roof, a head's. A thing met at 1.6 m is as tall as a person: a wall, or a tall vehicle.
constexpr float kHeights[] = {0.08f, 0.3f, 0.5f, 0.75f, 1.0f, 1.25f, 1.6f};
constexpr int kHeightCount = static_cast<int>(sizeof(kHeights) / sizeof(kHeights[0]));
// Lines that meet within this much of the nearest one met the same thing.
constexpr float kSameFace = 0.35f;
// How far past the face the top is looked for, and where its depth is tried.
constexpr float kTopIn = 0.12f;
constexpr float kDepthIn = 0.45f;
// A top this high or higher is a table's, a counter's or a railing's (a table is 0.72 to 0.78 m); lower, a ledge's.
constexpr float kTableLeast = 0.68f;
// Two directions side by side belong to one thing when they met the same entity, or their faces look the same way
// within kSameFacing degrees (one flat side seen at a slant: a car's beside the feet), or they are within kSameThing
// of each other and look within kSameBend (a rounded thing). Two walls at a corner look 90 degrees apart: two things.
constexpr float kSameFacing = 30.0f;
constexpr float kSameThing = 0.3f;
constexpr float kSameBend = 60.0f;
// A line beside a thing that meets something this much further than its face (a wall seen at a slant) still met it.
constexpr float kNarrowFar = 0.6f;
// A narrow thing met this high is a post to lean on; lower, nothing (a bollard, a hydrant, a parking meter).
constexpr float kPostLeast = 1.25f;

float Wrap(float degrees) {
  float d = std::fmod(degrees, 360.0f);
  if (d < 0) d += 360.0f;
  return d;
}

// The heading that looks along (x, z).
float HeadingAlong(float x, float z) { return Wrap(std::atan2(-x, -z) / kDegree); }

struct Found {
  bool there = false;
  SurroundKind kind = SurroundKind::Wall;
  float bearing = 0;
  float distance = 0;
  float top = 0;
  float point[3] = {};
  float facing = 0;
  uint64_t entity = 0;
};

float Apart(float a, float b) {
  const float d = std::fabs(std::remainder(a - b, 360.0f));
  return d;
}

Found Look(const float feet[3], float bearing, const RayFn& ray) {
  Found found;
  const float dx = -std::sin(bearing * kDegree), dz = -std::cos(bearing * kDegree);
  float reach[kHeightCount];
  bool vehicle[kHeightCount] = {};
  RayHit hits[kHeightCount];
  float nearest = std::numeric_limits<float>::infinity();
  int nearest_at = -1;
  for (int k = 0; k < kHeightCount; ++k) {
    reach[k] = std::numeric_limits<float>::infinity();
    const float from[3] = {feet[0], feet[1] + kHeights[k], feet[2]};
    const float to[3] = {from[0] + dx * kSurroundReach, from[1], from[2] + dz * kSurroundReach};
    hits[k] = ray(from, to);
    // The ground rising ahead (a slope, a ramp) is no thing to lean on: its face looks up.
    if (!hits[k].hit || hits[k].normal[1] > 0.7f) continue;
    const float ax = hits[k].point[0] - feet[0], az = hits[k].point[2] - feet[2];
    reach[k] = std::sqrt(ax * ax + az * az);
    vehicle[k] = hits[k].vehicle;
    if (reach[k] < nearest) {
      nearest = reach[k];
      nearest_at = k;
    }
  }
  if (nearest_at < 0 || nearest < 0.05f) return found;
  int highest = -1;
  bool any_vehicle = false;
  for (int k = 0; k < kHeightCount; ++k) {
    if (reach[k] > nearest + kSameFace) continue;
    highest = k;
    any_vehicle = any_vehicle || vehicle[k];
  }
  float top = kHeights[highest];
  SurroundKind kind = SurroundKind::Wall;
  if (highest == kHeightCount - 1) {
    kind = any_vehicle ? SurroundKind::Vehicle : SurroundKind::Wall;
  } else {
    // Its top: a line down just past the face, from over the highest line that met it.
    const float over = feet[1] + kHeights[highest + 1] + 0.02f;
    const auto down = [&](float in, float* height) {
      const float x = feet[0] + dx * (reach[highest] + in), z = feet[2] + dz * (reach[highest] + in);
      const float from[3] = {x, over, z};
      const float to[3] = {x, feet[1] - 0.3f, z};
      const RayHit hit = ray(from, to);
      if (!hit.hit || hit.normal[1] < 0.5f) return false;
      *height = hit.point[1] - feet[1];
      return true;
    };
    float height = 0;
    const bool topped = down(kTopIn, &height) && height > 0.02f;
    if (topped) top = height;
    float deeper = 0;
    const bool deep = down(kDepthIn, &deeper) && std::fabs(deeper - top) < 0.12f;
    if (any_vehicle) {
      kind = SurroundKind::Vehicle;
    } else if (top >= 1.35f) {
      kind = SurroundKind::Wall;
    } else if (top >= kTableLeast) {
      kind = deep ? SurroundKind::Table : SurroundKind::Railing;
    } else if (top >= 0.3f) {
      if (deep) {
        kind = SurroundKind::Ledge;
      } else if (top >= 0.6f) {
        kind = SurroundKind::Railing;
      } else {
        return found;
      }
    } else if (top >= 0.06f && topped) {
      // A curb's or a step's top is there to be found: a post's foot, or the ground bending up, has none.
      kind = SurroundKind::Curb;
    } else {
      return found;
    }
  }
  if (kind == SurroundKind::Wall || kind == SurroundKind::Railing) {
    // How wide it is: two lines beside the nearest, kNarrowSide to either hand at the highest height that met it.
    // Neither meeting anything near it: a pole, not a wall or a railing.
    const float h = feet[1] + kHeights[highest];
    int beside = 0;
    for (const float side : {-kNarrowSide, kNarrowSide}) {
      const float from[3] = {feet[0] - dz * side, h, feet[2] + dx * side};
      const float to[3] = {from[0] + dx * (kSurroundReach + kNarrowFar), h, from[2] + dz * (kSurroundReach + kNarrowFar)};
      const RayHit hit = ray(from, to);
      if (!hit.hit || hit.normal[1] > 0.7f) continue;
      const float along = (hit.point[0] - from[0]) * dx + (hit.point[2] - from[2]) * dz;
      if (along <= nearest + kNarrowFar) ++beside;
    }
    if (beside == 0) {
      if (kHeights[highest] < kPostLeast) return found;
      kind = SurroundKind::Post;
    }
  }
  found.there = true;
  found.kind = kind;
  found.bearing = Wrap(bearing);
  found.distance = nearest;
  found.top = top;
  found.point[0] = feet[0] + dx * nearest;
  found.point[1] = feet[1];
  found.point[2] = feet[2] + dz * nearest;
  // The way its face looks: the normals along the ground of the lines that met it, together, or straight back at the
  // feet when they have none to speak of. (A thing seen in several directions is turned by the line through them:
  // ScanSurroundings.)
  float nx = 0, nz = 0;
  for (int k = 0; k < kHeightCount; ++k) {
    if (reach[k] > nearest + kSameFace) continue;
    const float x = hits[k].normal[0], z = hits[k].normal[2];
    const float flat = std::sqrt(x * x + z * z);
    if (flat < 0.5f) continue;
    nx += x / flat;
    nz += z / flat;
  }
  const float flat = std::sqrt(nx * nx + nz * nz);
  found.facing = flat > 0.3f ? HeadingAlong(nx / flat, nz / flat) : Wrap(bearing + 180.0f);
  found.entity = hits[nearest_at].entity;
  return found;
}

std::string Lower(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (const char c : text) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

bool Has(const std::string& text, const char* words) { return text.find(words) != std::string::npos; }

// A whole word of the name: "table" is not in "tablet", nor "bench" in "workbench".
bool HasWord(const std::string& text, const char* word) {
  const size_t length = std::char_traits<char>::length(word);
  const auto letter = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; };
  for (size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) {
    const bool starts = at == 0 || !letter(text[at - 1]);
    const bool ends = at + length >= text.size() || !letter(text[at + length]);
    if (starts && ends) return true;
  }
  return false;
}

// One sat on a chair, a stool, a bench, a booth or a sofa needs that seat, which the lines do not find.
constexpr const char* kSeats[] = {"chair", "armchair", "stool", "bench", "booth", "sofa", "couch", "seat"};

}  // namespace

const char* SurroundName(SurroundKind kind) {
  switch (kind) {
    case SurroundKind::Wall: return "Wall";
    case SurroundKind::Vehicle: return "Car";
    case SurroundKind::Railing: return "Railing";
    case SurroundKind::Post: return "Post";
    case SurroundKind::Table: return "Table";
    case SurroundKind::Ledge: return "Ledge";
    case SurroundKind::Curb: return "Curb";
  }
  return "";
}

const char* SurroundHeading(SurroundKind kind) {
  switch (kind) {
    case SurroundKind::Wall: return "Against the wall";
    case SurroundKind::Vehicle: return "On the car";
    case SurroundKind::Railing: return "At the railing";
    case SurroundKind::Post: return "Against the post";
    case SurroundKind::Table: return "At the table";
    case SurroundKind::Ledge: return "On the ledge";
    case SurroundKind::Curb: return "On the curb";
  }
  return "";
}

const char* SideWords(SceneSide side) {
  switch (side) {
    case SceneSide::Back: return "back to it";
    case SceneSide::Front: return "facing it";
    case SceneSide::Left: return "with it on the left";
    case SceneSide::Right: return "with it on the right";
  }
  return "";
}

std::vector<Surround> ScanSurroundings(const float feet[3], const RayFn& ray) {
  Found around[kSurroundDirections];
  const float step = 360.0f / kSurroundDirections;
  for (int d = 0; d < kSurroundDirections; ++d) around[d] = Look(feet, d * step, ray);
  const auto same = [&](int a, int b) {
    const Found& x = around[a];
    const Found& y = around[b];
    if (!x.there || !y.there || x.kind != y.kind) return false;
    if (x.entity != 0 && x.entity == y.entity) return true;
    const float bend = Apart(x.facing, y.facing);
    return bend < kSameFacing || (std::fabs(x.distance - y.distance) < kSameThing && bend < kSameBend);
  };
  // Runs of directions that met one thing, going round; a run may wrap past the first direction.
  int start = -1;
  for (int d = 0; d < kSurroundDirections; ++d) {
    const int before = (d + kSurroundDirections - 1) % kSurroundDirections;
    if (around[d].there && !same(before, d)) {
      start = d;
      break;
    }
  }
  std::vector<Surround> out;
  const auto take = [&](int first, int count) {
    int best = first;
    int best_i = 0;
    for (int i = 0; i < count; ++i) {
      const int d = (first + i) % kSurroundDirections;
      if (around[d].distance < around[best].distance) {
        best = d;
        best_i = i;
      }
    }
    const Found& f = around[best];
    // Seen in more than one direction: its face is the line through the points met beside the nearest one (a
    // tarp's folds, a wall's bricks tilt each normal; the line through points half a metre apart does not care).
    float facing = f.facing;
    if (count >= 2) {
      const int before = best_i > 0 ? (best + kSurroundDirections - 1) % kSurroundDirections : best;
      const int after = best_i < count - 1 ? (best + 1) % kSurroundDirections : best;
      const float tx = around[after].point[0] - around[before].point[0], tz = around[after].point[2] - around[before].point[2];
      const float length = std::sqrt(tx * tx + tz * tz);
      if (before != after && length > 0.05f) {
        float nx = -tz / length, nz = tx / length;
        // Toward the feet.
        if (nx * (feet[0] - f.point[0]) + nz * (feet[2] - f.point[2]) < 0) {
          nx = -nx;
          nz = -nz;
        }
        const float lined = HeadingAlong(nx, nz);
        // Only a face that is near flat there: a corner of a car, or a round post, keeps its normals' way.
        if (Apart(lined, f.facing) < 50.0f) facing = lined;
      }
    }
    Surround s;
    s.kind = f.kind;
    s.bearing = f.bearing;
    s.distance = f.distance;
    s.top = f.top;
    for (int k = 0; k < 3; ++k) s.point[k] = f.point[k];
    s.facing = facing;
    s.width = static_cast<float>(count) * step;
    out.push_back(s);
  };
  if (start < 0) {
    // All round one thing (a narrow passage of one wall), or nothing.
    if (around[0].there) take(0, kSurroundDirections);
  } else {
    int d = start;
    for (int seen = 0; seen < kSurroundDirections;) {
      if (!around[d].there) {
        d = (d + 1) % kSurroundDirections;
        ++seen;
        continue;
      }
      int count = 1;
      while (count < kSurroundDirections - seen && same((d + count - 1) % kSurroundDirections, (d + count) % kSurroundDirections)) {
        ++count;
      }
      take(d, count);
      d = (d + count) % kSurroundDirections;
      seen += count;
    }
  }
  std::stable_sort(out.begin(), out.end(), [](const Surround& a, const Surround& b) { return a.distance < b.distance; });
  return out;
}

SceneUse SceneUseOf(const std::string& path) {
  SceneUse use;
  // "Scenes/<group>/<name>"
  const size_t first = path.find('/');
  const size_t second = first == std::string::npos ? std::string::npos : path.find('/', first + 1);
  if (second == std::string::npos) return use;
  const std::string group = Lower(path.substr(first + 1, second - first - 1));
  const std::string name = Lower(path.substr(second + 1));
  if (group == "animals") return use;
  const uint8_t wall = SurroundBit(SurroundKind::Wall), vehicle = SurroundBit(SurroundKind::Vehicle),
                railing = SurroundBit(SurroundKind::Railing), table = SurroundBit(SurroundKind::Table),
                ledge = SurroundBit(SurroundKind::Ledge), curb = SurroundBit(SurroundKind::Curb),
                post = SurroundBit(SurroundKind::Post);
  const auto set = [&](uint8_t kinds, SceneSide side, float standoff, int rank) {
    use.fits = true;
    use.kinds = kinds;
    use.side = side;
    use.standoff = standoff;
    use.rank = rank;
    return use;
  };
  // A railing's or a bar's scene played facing it or beside it rests the arms or an elbow on its top.
  const auto rest = [&](uint8_t kinds, SceneSide side, float standoff, int rank) {
    set(kinds, side, standoff, rank);
    use.rests = side != SceneSide::Back;
    return use;
  };
  // An activity on top of the lean (a dance, a drink) fits a little less well than the lean itself.
  const int extra = (group == "lean") ? 0 : 1;
  // A post is leaned on as a wall is with a shoulder, less well with the back; ScenesForKinds ranks the post's own
  // scenes first for one.
  if (Has(name, "back on wall")) return set(wall, SceneSide::Back, 0.30f, 1);
  if (Has(name, "wall back")) return set(wall | post, SceneSide::Back, 0.32f, extra);
  if (Has(name, "wall on left")) return set(wall | post, SceneSide::Left, 0.36f, extra);
  if (Has(name, "wall on right")) return set(wall | post, SceneSide::Right, 0.36f, extra);
  if (Has(name, "wall front")) return set(wall, SceneSide::Front, 0.45f, 1);
  // Work done on a wall: a drill, a hammer.
  if (Has(name, "drill wall") || Has(name, "hammer wall")) return set(wall, SceneSide::Front, 0.5f, 2);
  // A ledge at a seat's height is a bench with no back: sat on as one, after the ledge's own scenes (not at a table,
  // not leaning on a backrest it has not got).
  if (group == "sit" && HasWord(name, "bench") && !Has(name, "at table") && !Has(name, "onbackrest")) {
    return set(ledge, SceneSide::Back, 0.28f, Has(name, "no back") ? 1 : 2);
  }
  // A seated scene at a table or a bar is not played standing at one (the review, 2026-12-17: "Sit Chair At Table
  // Drink" and "Sit Bar Stool At Bar Interested Left Drink" were offered at a table).
  for (const char* seat : kSeats) {
    if (HasWord(name, seat)) return use;
  }
  const uint8_t to_lean_on = railing | vehicle | table;
  if (Has(name, "railing on back")) return set(to_lean_on, SceneSide::Back, 0.32f, extra);
  if (Has(name, "railing on left")) return rest(to_lean_on, SceneSide::Left, 0.38f, extra);
  if (Has(name, "railing on right")) return rest(to_lean_on, SceneSide::Right, 0.38f, extra);
  if (Has(name, "railing front")) return rest(to_lean_on, SceneSide::Front, 0.48f, extra);
  if (Has(name, "lean railing")) return rest(railing, SceneSide::Front, 0.48f, 1);
  if (Has(name, "chainlinkfence")) return set(railing | wall, SceneSide::Front, 0.45f, 1);
  // Before "lean bar", which its name holds ("c-lean bar"): a cloth on a bar, not the arms.
  if (Has(name, "clean bar")) return set(table | railing, SceneSide::Front, 0.45f, 1);
  if (Has(name, "bar on back")) return set(to_lean_on, SceneSide::Back, 0.32f, extra);
  if (Has(name, "bar on left")) return rest(to_lean_on, SceneSide::Left, 0.38f, extra);
  if (Has(name, "bar on right")) return rest(to_lean_on, SceneSide::Right, 0.38f, extra);
  if (Has(name, "bar interested left")) return rest(table | railing, SceneSide::Front, 0.45f, 1);
  if (Has(name, "bar front")) return rest(to_lean_on, SceneSide::Front, 0.45f, extra);
  if (Has(name, "lean bar")) return rest(to_lean_on, SceneSide::Front, 0.45f, 1);
  if (group == "sit") {
    if (name.rfind("ledge", 0) == 0) {
      const bool special = Has(name, "pool") || Has(name, "fishing") || Has(name, "vomit");
      return set(ledge, SceneSide::Back, 0.28f, special ? 2 : 0);
    }
    if (name.rfind("curb", 0) == 0) return set(curb, SceneSide::Back, 0.0f, 0);
    if (name.rfind("steps", 0) == 0) return set(curb, SceneSide::Back, 0.0f, 1);
    return use;
  }
  if (Has(name, "sit curb")) return set(curb, SceneSide::Back, 0.0f, 1);
  if (Has(name, "sit steps")) return set(curb, SceneSide::Back, 0.0f, 1);
  if (Has(name, "sit ledge")) return set(ledge, SceneSide::Back, 0.28f, 1);
  if (group == "lying down") return use;
  if (Has(name, "counter on back") || Has(name, "counter back")) return set(table, SceneSide::Back, 0.32f, extra);
  if (Has(name, "counter")) return set(table, SceneSide::Front, 0.45f, Has(name, "lean counter") || group == "lean" ? 0 : 1);
  if (Has(name, "browse table") || Has(name, "lean table")) return set(table, SceneSide::Front, 0.45f, 0);
  if (HasWord(name, "table")) return set(table, SceneSide::Front, 0.5f, 2);
  // Hands on a car part at a bench's height: over a bonnet, not into a door.
  if (Has(name, "carpart")) return rest(vehicle, SceneSide::Front, 0.5f, 1);
  if (Has(name, "window")) return set(wall, SceneSide::Front, 0.55f, 1);
  if (Has(name, "post on left")) return set(post | railing | wall, SceneSide::Left, 0.35f, 2);
  if (Has(name, "post on right")) return set(post | railing | wall, SceneSide::Right, 0.35f, 2);
  return use;
}

void PlaceAgainst(const Surround& s, SceneSide side, float standoff, const float feet[3], float place[3], float* heading) {
  const float ox = -std::sin(s.facing * kDegree), oz = -std::cos(s.facing * kDegree);
  place[0] = s.point[0] + ox * standoff;
  place[1] = feet[1];
  place[2] = s.point[2] + oz * standoff;
  float h = s.facing;
  switch (side) {
    case SceneSide::Back: h = s.facing; break;
    case SceneSide::Front: h = s.facing + 180.0f; break;
    case SceneSide::Left: h = s.facing + 90.0f; break;
    case SceneSide::Right: h = s.facing - 90.0f; break;
  }
  *heading = Wrap(h);
}

uint8_t KindsOf(const Surround& s) {
  uint8_t kinds = SurroundBit(s.kind);
  // A van or a bus is as tall as a wall to lean on.
  if (s.kind == SurroundKind::Vehicle && s.top >= 1.55f) kinds = static_cast<uint8_t>(kinds | SurroundBit(SurroundKind::Wall));
  return kinds;
}

std::vector<std::string> ScenesFor(const Surround& s, const std::vector<std::string>& paths) {
  return ScenesForKinds(KindsOf(s), paths, TopToRestOn(s));
}

std::vector<std::string> ScenesForKinds(uint8_t kinds, const std::vector<std::string>& paths, bool top_to_rest_on) {
  const bool vehicle = (kinds & SurroundBit(SurroundKind::Vehicle)) != 0;
  const bool post = (kinds & SurroundBit(SurroundKind::Post)) != 0;
  std::vector<std::pair<int, size_t>> fits;
  for (size_t i = 0; i < paths.size(); ++i) {
    const SceneUse use = SceneUseOf(paths[i]);
    if (!Fits(use, kinds)) continue;
    if (use.rests && !top_to_rest_on) continue;
    const std::string name = Lower(paths[i]);
    // A van is a wall to lean on with the back or a shoulder, not one to face: a car's side is not flat, and the hands of
    // a wall's scene played facing it (a drunk's on the wall, a look in at a window, a drill, a chain-link fence's
    // fingers) go through its door and its glass.
    if (vehicle && (use.kinds & SurroundBit(SurroundKind::Vehicle)) == 0 && use.side == SceneSide::Front) continue;
    if (vehicle && (Has(name, "chainlinkfence") || Has(name, "window") || Has(name, "drill wall") || Has(name, "hammer wall"))) {
      continue;
    }
    int rank = use.rank * 2;
    if (vehicle && use.side != SceneSide::Back) rank += 2;
    // Against a post its own scenes first, then a shoulder's, then the back's.
    if (post) rank = Has(name, "post on") ? 0 : use.side == SceneSide::Back ? 4 : 2;
    if (Has(name, "drunk") || Has(name, "vomit") || Has(name, "injured")) rank += 5;
    fits.emplace_back(rank, i);
  }
  std::stable_sort(fits.begin(), fits.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  std::vector<std::string> out;
  out.reserve(fits.size());
  for (const auto& [rank, i] : fits) out.push_back(paths[i]);
  return out;
}

}  // namespace gta6d
