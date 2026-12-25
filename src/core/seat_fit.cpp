#include "core/seat_fit.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>

#include "core/underneath.h"

namespace gta6d {

namespace {

constexpr float kDegrees = 57.29577951f;

struct V3 {
  float x = 0, y = 0, z = 0;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Len(V3 a) { return std::sqrt(Dot(a, a)); }
V3 Unit(V3 a) {
  const float n = Len(a);
  return n > 1e-5f ? a * (1 / n) : V3{};
}
V3 Flat(V3 a) { return Unit({a.x, 0, a.z}); }
V3 At(const float p[3]) { return {p[0], p[1], p[2]}; }
constexpr V3 kUp = {0, 1, 0};
// To the right of one who looks along `ahead`.
V3 RightOf(V3 ahead) { return {-ahead.z, 0, ahead.x}; }
float HeadingOf(V3 ahead) { return std::atan2(-ahead.x, -ahead.z) * kDegrees; }

// The first face a line meets from outside. One it meets from within, where it leaves a thing it began in, is passed.
RayHit Line(const RayFn& ray, V3 from, V3 to) {
  const V3 way = Unit(to - from);
  const float b[3] = {to.x, to.y, to.z};
  for (int pass = 0; pass < 4 && Dot(to - from, way) > 0; ++pass) {
    const float a[3] = {from.x, from.y, from.z};
    const RayHit hit = ray(a, b);
    if (!hit.hit || Dot(At(hit.normal), way) <= 0) return hit;
    from = At(hit.point) + way * 0.005f;
  }
  return {};
}
RayHit Down(const RayFn& ray, V3 at, float above, float below) {
  return Line(ray, {at.x, at.y + above, at.z}, {at.x, at.y - below, at.z});
}

// The joints' numbers.
struct Numbers {
  int hips = PoseJointOf("hips"), belly = PoseJointOf("belly"), chest = PoseJointOf("chest"), neck = PoseJointOf("neck"),
      head = PoseJointOf("head");
  int arm[2] = {PoseJointOf("l-arm"), PoseJointOf("r-arm")}, forearm[2] = {PoseJointOf("l-forearm"), PoseJointOf("r-forearm")},
      hand[2] = {PoseJointOf("l-hand"), PoseJointOf("r-hand")}, middle[2] = {PoseJointOf("l-middle"), PoseJointOf("r-middle")};
  int thigh[2] = {PoseJointOf("l-thigh"), PoseJointOf("r-thigh")}, calf[2] = {PoseJointOf("l-calf"), PoseJointOf("r-calf")},
      foot[2] = {PoseJointOf("l-foot"), PoseJointOf("r-foot")}, toes[2] = {PoseJointOf("l-toes"), PoseJointOf("r-toes")};
};
const Numbers& J() {
  static const Numbers numbers;
  return numbers;
}
bool There(const PosedBody& body, int joint) {
  return joint >= 0 && joint < static_cast<int>(body.joints.size()) && body.joints[static_cast<size_t>(joint)].there;
}
V3 Of(const PosedBody& body, int joint) { return At(body.joints[static_cast<size_t>(joint)].at); }
void Turn(PosedBody* body, int joint, V3 from, V3 to) {
  const float a[3] = {from.x, from.y, from.z}, b[3] = {to.x, to.y, to.z};
  TurnAt(body, joint, Between(a, b));
}

// How thick a body is, in lengths of its thigh (0.44 m on a grown man): from the line through its joints to its skin.
constexpr float kThighThick = 0.155f, kShinThick = 0.12f, kFootThick = 0.1f, kBackThick = 0.25f, kHeadThick = 0.22f,
                kArmThick = 0.1f, kHandThick = 0.05f;
constexpr float kSeatThick = 0.25f;    // from the joint of the hip down to what one sits on: 11 cm on a grown man in the game
constexpr float kAnkleHigh = 0.22f;    // the ankle over the sole: 9 to 10 cm
constexpr float kHeelBehind = 0.16f;   // the heel behind the ankle

float ThighOf(const PosedBody& body) {
  const float left = Len(Of(body, J().calf[0]) - Of(body, J().thigh[0])), right = Len(Of(body, J().calf[1]) - Of(body, J().thigh[1]));
  return (left + right) / 2;
}
bool Known(const PosedBody& body) {
  for (int side = 0; side < 2; ++side) {
    for (int joint : {J().thigh[side], J().calf[side], J().foot[side], J().toes[side]}) {
      if (!There(body, joint)) return false;
    }
  }
  return There(body, J().hips) && There(body, J().chest) && ThighOf(body) > 0.1f;
}

// ---- The limbs that go through something -----------------------------------------------------------------------------

struct Bone {
  const char* name;
  int from, to;
  float thick;    // lengths of the thigh
  float beyond;   // how far the limb goes on past its last joint, in lengths of the thigh
  float least;    // metres its middle line has to be inside: a foot sinks a little into any floor
};
const std::vector<Bone>& Bones() {
  static const std::vector<Bone> bones = [] {
    const Numbers& j = J();
    std::vector<Bone> all = {{"Body", j.hips, j.belly, kBackThick, 0, 0.03f},
                             {"Body", j.belly, j.chest, kBackThick, 0, 0.03f},
                             {"Body", j.chest, j.neck, kBackThick, 0, 0.03f},
                             {"Head", j.neck, j.head, kHeadThick, 0.3f, 0.02f}};
    static const char* const names[][2] = {{"Left thigh", "Right thigh"},         {"Left shin", "Right shin"},
                                           {"Left foot", "Right foot"},           {"Left upper arm", "Right upper arm"},
                                           {"Left forearm", "Right forearm"},     {"Left hand", "Right hand"}};
    for (int s = 0; s < 2; ++s) {
      all.push_back({"Body", j.hips, j.thigh[s], kSeatThick, 0, 0.03f});
      all.push_back({names[0][s], j.thigh[s], j.calf[s], kThighThick, 0, 0.015f});
      all.push_back({names[1][s], j.calf[s], j.foot[s], kShinThick, 0, 0.01f});
      all.push_back({names[2][s], j.foot[s], j.toes[s], kFootThick, 0.1f, 0.03f});
      all.push_back({"Body", j.chest, j.arm[s], kArmThick, 0, 0.03f});
      all.push_back({names[3][s], j.arm[s], j.forearm[s], kArmThick, 0, 0.015f});
      all.push_back({names[4][s], j.forearm[s], j.hand[s], kArmThick, 0, 0.015f});
      all.push_back({names[5][s], j.hand[s], j.middle[s], kHandThick, 0.15f, 0.02f});
    }
    return all;
  }();
  return bones;
}

// A way out of a thing for a point in it: to the sides, up or down, as far as the face that is met from outside.
struct Way {
  V3 dir;
  float far = 0;
  RayHit hit;
};
std::vector<Way> WaysOut(V3 p, float thick, const RayFn& ray) {
  constexpr float kReach = 1.0f, s = 0.70711f;
  static const V3 ways[] = {{1, 0, 0}, {s, 0, s}, {0, 0, 1}, {-s, 0, s}, {-1, 0, 0}, {-s, 0, -s}, {0, 0, -1}, {s, 0, -s}, {0, 1, 0}, {0, -1, 0}};
  std::vector<Way> out;
  for (V3 dir : ways) {
    float free = kReach;
    // What stands behind the thing it is in: only the room before that is looked at.
    if (const RayHit next = Line(ray, p, p + dir * kReach); next.hit) {
      const float at = Dot(At(next.point) - p, dir);
      if (at > 0.01f) free = at - 0.01f;
    }
    const RayHit back = Line(ray, p + dir * free, p);
    if (!back.hit) continue;
    const float far = Dot(At(back.point) - p, dir);
    if (far > free - thick * 2 || far < 0) continue;   // no room for the limb there
    Way way{dir, far, back};
    // Straight away from the face met is shorter than a slant.
    if (const V3 face = At(back.normal); Dot(face, dir) > 0.7f) {
      way.dir = Unit(face);
      way.far = std::max(0.0f, Dot(At(back.point) - p, way.dir));
    }
    out.push_back(way);
  }
  std::stable_sort(out.begin(), out.end(), [](const Way& a, const Way& b) { return a.far < b.far; });
  return out;
}

struct Inside {
  LimbIn limb;
  V3 at;
  float thick = 0;
  std::vector<Way> ways;
};

std::vector<Inside> InsideOf(const PosedBody& body, const RayFn& ray) {
  std::vector<Inside> all;
  if (!Known(body)) return all;
  const float u = ThighOf(body);
  struct Cut {
    bool there = false, one = false;       // `one`: no face on it, so it is where its ends are
    float from = 0, to = 0;                // the part of it that is inside, metres from its first joint
    bool through = false;                  // in at one place and out at another,
    bool across = false;                   // and that on the other side, not over a corner
    RayHit into;
    V3 a, along;
    float length = 0;
  };
  struct End {
    bool in = false, out = false;
    RayHit into;
  };
  const std::vector<Bone>& bones = Bones();
  std::vector<Cut> cuts(bones.size());
  std::vector<End> ends(body.joints.size());
  for (size_t i = 0; i < bones.size(); ++i) {
    const Bone& bone = bones[i];
    Cut& cut = cuts[i];
    if (!There(body, bone.from) || !There(body, bone.to)) continue;
    cut.a = Of(body, bone.from);
    cut.along = Unit(Of(body, bone.to) - cut.a);
    cut.length = Len(Of(body, bone.to) - cut.a) + bone.beyond * u;
    if (cut.length < 0.02f) continue;
    const V3 b = cut.a + cut.along * cut.length;
    // From outside a line meets the face it goes in by; from inside it meets none.
    RayHit on = Line(ray, cut.a, b), back = Line(ray, b, cut.a);
    float s = on.hit ? Dot(At(on.point) - cut.a, cut.along) : 0, t = back.hit ? Dot(At(back.point) - cut.a, cut.along) : 0;
    bool a_in = false, b_in = false;
    if (on.hit && s < 0.004f) a_in = true, on.hit = false;                       // told so at the start
    if (back.hit && t > cut.length - 0.004f) b_in = true, back.hit = false;
    if (on.hit && back.hit && std::fabs(s - t) < 0.004f && Dot(At(on.normal), At(back.normal)) > 0.5f) {
      // One face seen from both sides: the way it looks is outside.
      (Dot(At(on.normal), cut.along) < 0 ? back : on).hit = false;
    }
    End &first = ends[static_cast<size_t>(bone.from)], &last = ends[static_cast<size_t>(bone.to)];
    const auto told = [](End* end, bool in, const RayHit& into) {
      (in ? end->in : end->out) = true;
      if (in) end->into = into;
    };
    if (on.hit && back.hit) {
      cut.there = true;
      cut.into = on;
      cut.through = s <= t;
      cut.across = cut.through && Dot(At(on.normal), At(back.normal)) < -0.3f;
      cut.from = cut.through ? s : 0;
      cut.to = cut.through ? t : cut.length;
      told(&first, !cut.through, back);
      told(&last, !cut.through, on);
    } else if (on.hit || back.hit) {
      cut.there = true;
      cut.into = on.hit ? on : back;
      cut.from = on.hit ? s : 0;
      cut.to = on.hit ? cut.length : t;
      told(&first, !on.hit, back);
      told(&last, on.hit, on);
    } else if (a_in || b_in) {
      told(&first, a_in, on);
      told(&last, b_in, back);
      cut.there = a_in && b_in;
      cut.to = cut.length;
      cut.into = on;
    } else {
      cut.one = true;
    }
  }
  // A limb with no face on it is where the limb beside it ends. Where two of those do not agree it is taken for free.
  for (size_t round = 0; round < bones.size(); ++round) {
    bool more = false;
    for (size_t i = 0; i < bones.size(); ++i) {
      if (!cuts[i].one) continue;
      End &a = ends[static_cast<size_t>(bones[i].from)], &b = ends[static_cast<size_t>(bones[i].to)];
      for (const auto& [from, to] : {std::pair{&a, &b}, std::pair{&b, &a}}) {
        if ((!from->in && !from->out) || to->in || to->out) continue;
        *to = *from;
        more = true;
      }
    }
    if (!more) break;
  }
  for (size_t i = 0; i < bones.size(); ++i) {
    if (!cuts[i].one) continue;
    const End& a = ends[static_cast<size_t>(bones[i].from)];
    if (!a.in || a.out) continue;
    cuts[i].there = true;
    cuts[i].to = cuts[i].length;
    cuts[i].into = a.into;
  }
  for (size_t i = 0; i < bones.size(); ++i) {
    const Cut& cut = cuts[i];
    const Bone& bone = bones[i];
    if (!cut.there) continue;
    Inside one;
    one.thick = bone.thick * u;
    float deep = -1;
    // The middle of the part that is inside, and the end that is.
    const float middle = (cut.from + cut.to) / 2;
    const float end = cut.through ? middle : cut.from <= 0 && cut.to < cut.length ? 0 : cut.to;
    for (float at : {middle, end}) {
      const V3 p = cut.a + cut.along * at;
      std::vector<Way> ways = WaysOut(p, one.thick, ray);
      if (!ways.empty() && ways.front().far > deep) {
        deep = ways.front().far;
        one.at = p;
        one.ways = std::move(ways);
      }
      if (cut.through) break;
    }
    // Through a thin thing the middle is never far from a face, but both ends stand out of it.
    const bool pierced = cut.across && std::min(cut.from, cut.length - cut.to) > std::max(bone.least, one.thick / 2);
    if (deep < 0 || (deep < bone.least && !pierced)) continue;
    one.limb.name = bone.name;
    one.limb.joint = bone.from;
    one.limb.depth = deep + one.thick;
    one.limb.at[0] = one.at.x, one.limb.at[1] = one.at.y, one.limb.at[2] = one.at.z;
    one.limb.into = cut.into.hit ? cut.into : one.ways.front().hit;
    const auto same = std::find_if(all.begin(), all.end(), [&](const Inside& other) { return std::string_view(other.limb.name) == bone.name; });
    if (same == all.end()) {
      all.push_back(std::move(one));
    } else if (same->limb.depth < one.limb.depth) {
      *same = std::move(one);
    }
  }
  std::stable_sort(all.begin(), all.end(), [](const Inside& a, const Inside& b) { return a.limb.depth > b.limb.depth; });
  return all;
}

// ---- The seat --------------------------------------------------------------------------------------------------------

struct Top {
  V3 at;
  RayHit hit;
  float score = 0;
};
constexpr float kLooksUp = 0.64f;   // a face steeper than 50 degrees is nothing to sit on
constexpr float kStep = 0.08f;

// The tops under and around the hips, best first: near them, and near the height they are at now. `floor` is the lowest.
std::vector<Top> TopsAt(V3 hips, float seat, const RayFn& ray, float* floor) {
  std::vector<Top> tops;
  *floor = std::numeric_limits<float>::infinity();
  bool open = false;
  const auto take = [&](const RayHit& hit, float away) {
    if (!hit.hit || hit.normal[1] < kLooksUp) return;
    *floor = std::min(*floor, hit.point[1]);
    tops.push_back({At(hit.point), hit, std::fabs(hit.point[1] - seat) + 0.8f * away});
  };
  for (int ring = 0; ring < 3; ++ring) {
    for (int k = 0; k < (ring == 0 ? 1 : 8); ++k) {
      const float away = 0.2f * static_cast<float>(ring), a = 0.785398f * static_cast<float>(k);
      const V3 at = {hips.x + away * std::sin(a), seat, hips.z + away * std::cos(a)};
      const RayHit first = Down(ray, at, 0.85f, 0.9f);
      take(first, away);
      if (!first.hit) open = true;
      // Under a thing above the seat (a table's top over the thighs) there may be the seat itself.
      if (first.hit && first.point[1] > seat + 0.12f) take(Down(ray, at, 0.1f, 0.9f), away);
    }
  }
  if (open) *floor = -std::numeric_limits<float>::infinity();   // nothing under it at all: any top is a seat
  std::stable_sort(tops.begin(), tops.end(), [](const Top& a, const Top& b) { return a.score < b.score; });
  return tops;
}

struct Reach {
  enum { Open, Edge, Wall } end = Open;
  float far = 0;   // the last place that is on the top
  float top = 0;   // its height there
};
// Along a top from `from` on it, until it ends or something stands on it.
Reach Along(V3 from, V3 dir, float most, const RayFn& ray) {
  Reach reach;
  reach.top = from.y;
  float wall = most;
  if (const RayHit side = Line(ray, from + kUp * 0.08f, from + kUp * 0.08f + dir * most); side.hit && side.normal[1] < kLooksUp) {
    wall = Dot(At(side.point) - from, dir);
    reach.end = Reach::Wall;
  }
  const auto on = [&](float s, float* y) {   // 1 on it, 0 past its edge, 2 at something higher
    const RayHit hit = Down(ray, {from.x + dir.x * s, reach.top, from.z + dir.z * s}, 0.2f, 0.1f);
    if (!hit.hit || hit.normal[1] < 0.7f) return 0;
    *y = hit.point[1];
    return hit.point[1] > reach.top + 0.1f ? 2 : 1;
  };
  float s = kStep;
  for (; s < wall; s += kStep) {
    float y = 0;
    const int is = on(s, &y);
    if (is == 1) {
      reach.far = s;
      reach.top = y;
      continue;
    }
    reach.end = is == 2 ? Reach::Wall : Reach::Edge;
    float past = s;
    for (int i = 0; i < 4; ++i) {
      const float mid = (reach.far + past) / 2;
      (on(mid, &y) == 1 ? reach.far : past) = mid;
    }
    return reach;
  }
  if (reach.end == Reach::Wall) reach.far = wall;
  return reach;
}

struct Edge {
  V3 at;       // on the edge, at the top's height
  V3 out;      // the way it looks, along the ground
  float far = 0;
};
bool EdgeAlong(V3 from, V3 dir, float most, const RayFn& ray, Edge* edge) {
  const Reach reach = Along(from, dir, most, ray);
  if (reach.end != Reach::Edge) return false;
  edge->far = reach.far;
  edge->at = from + dir * reach.far;
  edge->at.y = reach.top;
  edge->out = dir;
  // The front below it tells which way it looks.
  for (float below : {0.02f, 0.08f}) {
    const V3 a = edge->at + dir * 0.3f - kUp * below;
    const RayHit face = Line(ray, a, a - dir * 0.4f);
    if (!face.hit || std::fabs(face.normal[1]) > 0.75f) continue;
    if (const V3 out = Flat(At(face.normal)); Dot(out, dir) > 0.1f) {
      edge->out = out;
      break;
    }
  }
  // Room for the legs in front of it.
  const V3 over = edge->at + kUp * 0.09f;
  const RayHit before = Line(ray, over - edge->out * 0.05f, over + edge->out * 0.35f);
  return !before.hit || before.normal[1] > kLooksUp;
}

BodyFit No(const PosedBody& body, std::string why) {
  BodyFit fit;
  fit.why = std::move(why);
  fit.body = body;
  return fit;
}

void Place(BodyFit* fit, V3 about, float turn, V3 move) {
  fit->about[0] = about.x, fit->about[1] = about.y, fit->about[2] = about.z;
  fit->turn = turn;
  fit->move[0] = move.x, fit->move[1] = move.y, fit->move[2] = move.z;
  MoveWhole(&fit->body, fit->about, turn, fit->move);
}

// The foot turned so that it lies on a floor, or hangs a little.
void LevelFoot(PosedBody* body, int side, float u, bool floor, const Quat& was) {
  TurnAt(body, J().foot[side], Times(was, Back(body->joints[static_cast<size_t>(J().foot[side])].turn)));
  const V3 foot = Of(*body, J().toes[side]) - Of(*body, J().foot[side]);
  const float length = Len(foot), drop = std::min(floor ? 0.15f * u : 0.55f * length, 0.9f * length);
  const V3 ahead = Flat(foot);
  if (Len(ahead) < 0.5f) return;
  Turn(body, J().foot[side], foot, ahead * std::sqrt(length * length - drop * drop) - kUp * drop);
}

// How far in front of the edge the front goes `below` it, at the place `beside` along it (0 for one that falls away).
struct Front {
  float y, out;
};
std::vector<Front> FrontAt(const Edge& edge, V3 beside, float floor, const RayFn& ray) {
  std::vector<Front> fronts;
  const V3 at = beside - edge.out * Dot(beside - edge.at, edge.out);
  for (float below = 0.06f; below < 0.7f && edge.at.y - below > floor + 0.03f; below += 0.12f) {
    const V3 on = {at.x, edge.at.y - below, at.z};
    for (float from : {0.6f, 0.25f}) {
      const RayHit hit = Line(ray, on + edge.out * from, on - edge.out * 0.02f);
      const float out = hit.hit ? Dot(At(hit.point) - edge.at, edge.out) : 0;
      if (out > 0.3f) continue;   // a thing of its own that stands before it
      if (hit.hit && hit.normal[1] < kLooksUp) fronts.push_back({on.y, out});
      break;
    }
  }
  return fronts;
}

struct Made {
  float u = 0, l = 0;         // thigh and lower leg
  V3 hips;                    // between the two joints of the hip
  V3 ahead;                   // the way the legs go, along the ground
  float low = 0;              // the lower ankle
  bool upright = false;       // the back
  bool over = false;          // the legs go down over an edge
  float drop = 0;             // how much lower the hips are than on straight legs, of the leg's length
  float slope = 0;            // how steeply the flatter thigh goes down (1: straight down)
};
Made MadeOf(const PosedBody& body) {
  const Numbers& j = J();
  Made m;
  m.u = ThighOf(body);
  m.l = (Len(Of(body, j.foot[0]) - Of(body, j.calf[0])) + Len(Of(body, j.foot[1]) - Of(body, j.calf[1]))) / 2;
  m.hips = (Of(body, j.thigh[0]) + Of(body, j.thigh[1])) * 0.5f;
  V3 legs;
  m.slope = 1;
  for (int s = 0; s < 2; ++s) {
    const V3 thigh = Of(body, j.calf[s]) - Of(body, j.thigh[s]);
    legs = legs + V3{thigh.x, 0, thigh.z};
    m.slope = std::min(m.slope, -thigh.y / m.u);
  }
  const V3 right = Flat(Of(body, j.thigh[1]) - Of(body, j.thigh[0]));
  m.ahead = Len(legs) > 0.7f * m.u ? Flat(legs) : Len(right) > 0.5f ? V3{right.z, 0, -right.x} : V3{0, 0, -1};
  m.low = std::min(Of(body, j.foot[0]).y, Of(body, j.foot[1]).y);
  m.upright = Unit(Of(body, j.chest) - m.hips).y > 0.4f;
  m.over = m.hips.y - m.low > 0.25f * m.u;
  m.drop = 1 - (m.hips.y - m.low) / (m.u + m.l);
  return m;
}

// Lying, or with the legs up: the whole body laid on the top.
BodyFit RestOn(BodyFit fit, const Made& m, const Top& top, const RayFn& ray) {
  const Numbers& j = J();
  fit.kind = FitKind::Rest;
  fit.on = top.hit;
  fit.top = top.at.y;
  const RayHit under = Down(ray, {m.hips.x, top.at.y, m.hips.z}, 0.3f, 0.3f);
  if (!under.hit || std::fabs(under.point[1] - top.at.y) > 0.1f) Place(&fit, m.hips, 0, {top.at.x - m.hips.x, 0, top.at.z - m.hips.z});
  float up = -std::numeric_limits<float>::infinity();
  const std::pair<int, float> parts[] = {{j.thigh[0], kSeatThick}, {j.thigh[1], kSeatThick}, {j.chest, kBackThick},    {j.head, kHeadThick},
                                         {j.calf[0], kShinThick},  {j.calf[1], kShinThick},  {j.foot[0], kFootThick}, {j.foot[1], kFootThick},
                                         {j.forearm[0], kArmThick}, {j.forearm[1], kArmThick}};
  for (const auto& [joint, thick] : parts) {
    if (!There(fit.body, joint)) continue;
    const V3 at = Of(fit.body, joint);
    const RayHit on = Down(ray, {at.x, top.at.y, at.z}, 0.3f, 0.3f);
    if (on.hit && std::fabs(on.point[1] - top.at.y) < 0.12f) up = std::max(up, on.point[1] + thick * m.u - at.y);
  }
  if (!std::isfinite(up)) up = top.at.y + kSeatThick * m.u - m.hips.y;
  const V3 so_far = At(fit.move);
  Place(&fit, m.hips, 0, {0, up, 0});
  fit.move[0] = so_far.x, fit.move[2] = so_far.z;
  return fit;
}

// Standing against something: brought to its side until the body touches it.
BodyFit LeanOn(const PosedBody& body, const Made& m, const RayFn& ray) {
  const Numbers& j = J();
  const V3 chest = Of(body, j.chest);
  RayHit face;
  float nearest = 0.9f;
  // The back first: that is what most lean with.
  const V3 ways[] = {m.ahead * -1.0f, RightOf(m.ahead), RightOf(m.ahead) * -1.0f, m.ahead};
  for (size_t k = 0; k < 4; ++k) {
    for (const V3& from : {V3{m.hips.x, chest.y, m.hips.z}, m.hips}) {
      const RayHit hit = Line(ray, from, from + ways[k] * 0.9f);
      if (!hit.hit || std::fabs(hit.normal[1]) > 0.5f) continue;
      const float far = Dot(At(hit.point) - from, ways[k]) + (k == 0 ? 0 : 0.15f);
      if (far < nearest) nearest = far, face = hit;
    }
  }
  if (!face.hit) return No(body, "There is nothing to sit or lean on within reach");
  const V3 out = Flat(At(face.normal)), on = At(face.point);
  // What is above the thing's top may stand over it.
  const RayHit top = Down(ray, on - out * 0.06f, 0.9f, 0.0f);
  const float high = top.hit ? top.point[1] : std::numeric_limits<float>::infinity();
  float gap = std::numeric_limits<float>::infinity();
  bool rests = false;   // an arm on its top: it is not drawn further over it
  for (int joint : {j.forearm[0], j.forearm[1], j.hand[0], j.hand[1]}) {
    rests = rests || (There(body, joint) && std::fabs(Of(body, joint).y - high - 0.05f) < 0.1f && Dot(Of(body, joint) - on, out) < 0.03f);
  }
  const std::pair<int, float> parts[] = {{j.hips, kBackThick},     {j.chest, kBackThick},     {j.head, kHeadThick},   {j.arm[0], kArmThick},
                                         {j.arm[1], kArmThick},    {j.forearm[0], kArmThick}, {j.forearm[1], kArmThick}, {j.hand[0], kHandThick},
                                         {j.hand[1], kHandThick},  {j.calf[0], kShinThick},   {j.calf[1], kShinThick},  {j.foot[0], kAnkleHigh},
                                         {j.foot[1], kAnkleHigh}};
  for (const auto& [joint, thick] : parts) {
    if (!There(body, joint) || Of(body, joint).y > high + 0.03f) continue;
    gap = std::min(gap, Dot(Of(body, joint) - on, out) - thick * m.u);
  }
  if (!std::isfinite(gap) || std::fabs(gap) > 0.9f) return No(body, "There is nothing to sit or lean on within reach");
  if (rests) gap = std::min(gap, 0.0f);
  BodyFit fit;
  fit.body = body;
  fit.kind = FitKind::Lean;
  fit.on = face;
  fit.top = high;
  Place(&fit, m.hips, 0, out * -gap);
  return fit;
}

}  // namespace

std::vector<LimbIn> LimbsThrough(const PosedBody& body, const RayFn& ray) {
  std::vector<LimbIn> limbs;
  for (const Inside& one : InsideOf(body, ray)) limbs.push_back(one.limb);
  return limbs;
}

std::string LimbsSaid(const std::vector<LimbIn>& limbs, const std::string& into) {
  const auto listed = [&](const std::string& name) {
    return std::any_of(limbs.begin(), limbs.end(), [&](const LimbIn& one) { return name == one.name; });
  };
  std::vector<std::string> names;
  for (const LimbIn& one : limbs) {
    if (one.into.entity != limbs.front().into.entity) continue;   // another thing
    const std::string name = one.name;
    const std::string side = name.substr(0, name.find(' ') + 1), part = name.substr(side.size());
    // A foot or a hand says nothing more beside the limb it is on.
    if ((part == "foot" && listed(side + "shin")) || (part == "hand" && listed(side + "forearm"))) continue;
    names.push_back(name);
  }
  if (names.empty()) return {};
  if (names.size() == 1) return names[0] + " goes into " + into;
  std::string text = names[0] + " and " + std::to_string(names.size() - 1) + " more";
  if (names.size() == 2) {
    const std::string part = names[0].substr(names[0].find(' ') + 1), other = names[1].substr(names[1].find(' ') + 1);
    names[1][0] = static_cast<char>(names[1][0] + ('a' - 'A'));
    text = part != other ? names[0] + " and " + names[1] : "Both " + (part == "foot" ? "feet" : part + "s");
  }
  return text + " go into " + into;
}

bool IsLimb(std::string_view name) {
  return std::any_of(Bones().begin(), Bones().end(), [&](const Bone& bone) { return name == bone.name; });
}

BodyFit FitToSeat(const PosedBody& was, const std::vector<PoseTrack>& pose, double frame, bool may_turn, const RayFn& ray) {
  if (!Known(was)) return No(was, "The actor's body is not known yet");
  const Numbers& j = J();
  const Made m = MadeOf(was);
  if (m.upright && m.drop < 0.07f) return LeanOn(was, m, ray);
  const float u = m.u;
  float floor = 0;
  const std::vector<Top> tops = TopsAt(m.hips, m.hips.y - kSeatThick * u, ray, &floor);
  if (tops.empty()) return No(was, "There is nothing to sit on within reach");
  // One for each height, the floor last: it is a seat only for one who sits or lies on it, or where it falls away in front.
  std::vector<Top> levels;
  for (bool raised : {true, false}) {
    for (const Top& top : tops) {
      const bool seen = std::any_of(levels.begin(), levels.end(), [&](const Top& other) { return std::fabs(other.at.y - top.at.y) < 0.08f; });
      if (!seen && (top.at.y > floor + 0.08f) == raised) levels.push_back(top);
    }
  }
  BodyFit fit;
  fit.body = was;
  if (!m.over) return RestOn(std::move(fit), m, tops.front().score < 0.15f ? tops.front() : levels.front(), ray);

  // The edge the legs go over: the one ahead, up to 45 degrees askew, or the nearest where there is none.
  Edge edge;
  Top top;
  bool found = false;
  for (size_t i = 0; i < levels.size() && i < 3 && !found; ++i) {
    top = levels[i];
    found = EdgeAlong(top.at, m.ahead, 0.95f, ray, &edge) && Dot(edge.out, m.ahead) > 0.7f;
    if (found) break;
    float best = 0;
    for (int k = 1; k < 8 && may_turn; ++k) {
      const float a = 0.785398f * static_cast<float>(k);
      const V3 dir = m.ahead * std::cos(a) + RightOf(m.ahead) * std::sin(a);
      Edge one;
      if (!EdgeAlong(top.at, dir, 1.2f, ray, &one)) continue;
      const float cost = one.far + 0.08f * static_cast<float>(std::min(k, 8 - k));
      if (found && cost >= best) continue;
      found = true;
      best = cost;
      edge = one;
    }
    if (found) fit.turn = std::remainder(HeadingOf(edge.out) - HeadingOf(m.ahead), 360.0f);
  }
  if (!found) return No(was, may_turn ? "There is no free edge to sit on within reach" : "There is no free edge the way the actor faces");
  // More than 25 degrees askew the edge is in the way of a leg.
  if (const float askew = std::remainder(HeadingOf(edge.out) - HeadingOf(m.ahead), 360.0f); may_turn && fit.turn == 0 && std::fabs(askew) > 26) {
    fit.turn = askew - std::copysign(25.0f, askew);
  }
  const V3 out = edge.out, beside = RightOf(out);
  const auto past = [&](V3 p) { return Dot(p - edge.at, out); };
  fit.kind = FitKind::Seat;
  fit.on = top.hit;
  {
    const float none[3] = {0, 0, 0}, about[3] = {m.hips.x, m.hips.y, m.hips.z};
    MoveWhole(&fit.body, about, fit.turn, none);
  }
  const PosedBody turned = fit.body;
  const bool half = m.slope > 0.6f;   // perched on the edge with the legs under it

  // Where the hips go, from the edge back: the knees just past it, on the top all the same.
  const float knee_out = kShinThick * u + 0.02f, rests = edge.at.y + kShinThick * u + 0.005f;   // `rests`: the knee's height on the edge
  const RayHit before = Down(ray, edge.at + out * 0.2f + beside * Dot(m.hips - edge.at, beside), -0.03f, 1.4f);
  const bool grounded = before.hit && before.normal[1] > kLooksUp;
  const float ground = before.point[1] + kAnkleHigh * u;   // where an ankle is that stands there
  struct Leg {
    V3 hip, thigh, shin;   // from the hips, from the joint of the hip to the knee, and on to the ankle
    bool over = false, stands = false;
  } legs[2];
  float knees = std::numeric_limits<float>::infinity();   // how far behind the edge the hips are for the knees
  for (int s = 0; s < 2; ++s) {
    Leg& leg = legs[s];
    leg.hip = Of(turned, j.thigh[s]) - m.hips;
    leg.thigh = Of(turned, j.calf[s]) - Of(turned, j.thigh[s]);
    leg.shin = Of(turned, j.foot[s]) - Of(turned, j.calf[s]);
    const float ankle = Of(turned, j.foot[s]).y;
    leg.over = m.hips.y - ankle > 0.25f * u;
    leg.stands = leg.over && ankle < m.low + 0.1f;
    if (half || !leg.over) continue;
    const float t = Len(leg.thigh), l = Len(leg.shin), joint = top.at.y + kSeatThick * u + leg.hip.y;
    // A thigh that goes down into the seat is raised to lie on it.
    if (const float least = std::min(rests - joint, 0.9f * t); leg.thigh.y < least) {
      leg.thigh = Flat(leg.thigh) * std::sqrt(t * t - least * least) + kUp * least;
    }
    float rise = leg.thigh.y;
    if (leg.stands) {   // where the knee comes to be over a foot on the floor
      const float most = std::max(0.15f * l, joint + 0.75f * t - ground);
      const float knee = grounded ? ground + std::clamp(-leg.shin.y, std::min({rests - ground, l, most}), most) : 0;
      rise = grounded && knee > rests - 0.02f ? knee - joint : rests - joint;
    }
    rise = std::clamp(rise, -0.98f * t, 0.9f * t);
    knees = std::min(knees, Dot(leg.hip, out) + Dot(Flat(leg.thigh), out) * std::sqrt(t * t - rise * rise) - knee_out);
  }
  // Feet that do not reach the floor from there reach it with the hips nearer to the edge and the thighs going down over it:
  // from a seat of up to about 0.7 m on a grown man. `slope`: how steeply they go then (1: straight down). The height of the
  // top is taken as the edge's first, and then as it is where that puts the hips.
  const float across = std::clamp(std::min(Dot(Flat(legs[0].thigh), out), Dot(Flat(legs[1].thigh), out)), 0.4f, 1.0f);
  const Reach behind = Along(edge.at - out * 0.02f, out * -1.0f, 1.0f, ray);
  float slope = 0, back = 0, along = 0, height = edge.at.y, over = kSeatThick * u;   // `over`: the hips over the edge
  bool perched = half;
  for (int round = 0; round < 2; ++round) {
    const auto behind_for = [&](float goes) { return (over * std::sqrt(1 - goes * goes) - 0.035f) / goes * across; };
    slope = m.slope;
    perched = half;
    back = std::max(knees, 0.1f);
    const float knee = ground + (half ? -std::min(legs[0].shin.y, legs[1].shin.y) : m.l), need = (edge.at.y + over - knee) / u;
    if (grounded && need < 0.98f) {
      if (half) slope = std::max(need, 0.0f);
      if (!half && knee < rests - 0.01f && need > 0.05f && behind_for(need) > 0.065f) perched = true, slope = need;
    }
    if (perched) back = half ? std::clamp(behind_for(std::clamp(slope, 0.3f, 0.95f)), -0.05f, 0.2f) : std::min(back, behind_for(slope));
    if (behind.end != Reach::Open) {
      const float deep = behind.far + 0.02f;
      back = std::min(back, std::max(deep / 2, deep - (behind.end == Reach::Wall ? 0.16f : 0.1f)));
    }

    // Along the edge: where the hips are now, or where the top was found, and wholly on it.
    const V3 line = edge.at - out * std::max(back, 0.02f);
    const auto on_top = [&](float at, float* y) {
      const V3 p = line + beside * at;
      const RayHit hit = Down(ray, {p.x, edge.at.y, p.z}, 0.25f, 0.3f);
      if (!hit.hit || hit.normal[1] < kLooksUp) return false;
      *y = hit.point[1];
      return std::fabs(hit.point[1] - top.at.y) < 0.12f + 0.5f * std::fabs(back);
    };
    along = Dot(m.hips - edge.at, beside);
    if (!on_top(along, &height)) {
      along = Dot(top.at - edge.at, beside);
      if (!on_top(along, &height)) height = edge.at.y;
    }
    V3 seat = line + beside * along;
    seat.y = height;
    constexpr float kHalf = 0.2f;   // half as wide as one sits
    float room[2];
    for (int s = 0; s < 2; ++s) {
      const Reach side = Along(seat, beside * (s == 0 ? -1.0f : 1.0f), 0.42f, ray);
      room[s] = side.end == Reach::Open ? 0.42f : side.far;
    }
    if (room[0] + room[1] < kHalf * 2) {
      along += (room[1] - room[0]) / 2;
    } else {
      along += std::max(0.0f, kHalf - room[0]) - std::max(0.0f, kHalf - room[1]);
    }
    on_top(along, &height);
    const float was_over = over;
    over = height + kSeatThick * u - edge.at.y;
    if (std::fabs(over - was_over) < 0.015f) break;
  }
  fit.top = height;
  float sits = height + kSeatThick * u;
  // The top between the hips and the knees may be higher (a round one, one that rises to its edge).
  const V3 middle = edge.at - out * (back / 2) + beside * along;
  const RayHit between = Down(ray, {middle.x, std::max(height, edge.at.y), middle.z}, 0.25f, 0.3f);
  if (!perched && between.hit) sits = std::max(sits, between.point[1] + kThighThick * u);
  // As steeply as a thigh can go down and still be clear of the edge and of that.
  float steep = 1;
  for (const auto& [y, behind_it] : {std::pair{edge.at.y, back}, std::pair{between.hit ? between.point[1] : edge.at.y - 10, back / 2}}) {
    const float high = sits - y, far = behind_it / across;
    steep = std::min(steep, std::sin(std::acos(std::min(1.0f, 0.035f / std::max(0.035f, std::hypot(high, far)))) - std::atan2(far, high)));
  }
  V3 hips = edge.at - out * back + beside * along;
  hips.y = sits;

  // The legs. What the front below the edge keeps clear, and the floor before it.
  struct Bent {
    V3 thigh, shin;
    bool floor = false, bent = false;
  } bent[2];
  for (int s = 0; s < 2; ++s) {
    const Leg& leg = legs[s];
    if (!leg.over) continue;
    const V3 joint = hips + leg.hip;
    const float t = Len(leg.thigh), l = Len(leg.shin), aside = Dot(leg.shin, beside);
    const V3 way = Len(Flat(leg.thigh)) > 0.5f ? Flat(leg.thigh) : out;
    const auto thigh_of = [&](float rise) {
      const float up = std::clamp(rise, -0.98f * t, 0.9f * t);
      return way * std::sqrt(t * t - up * up) + kUp * up;
    };
    const auto shin_of = [&](float forward) {   // with the ankle `forward` of the knee
      const float flat = std::min(std::sqrt(forward * forward + aside * aside), l * 0.98f);
      return Unit(out * forward + beside * aside) * flat - kUp * std::sqrt(l * l - flat * flat);
    };
    // The knee lies on the seat's edge, or stands higher; for a foot on the floor it goes as low as the edge lets it.
    const float lowest = half ? joint.y - 0.98f * t : std::min(rests, joint.y - std::max(steep, perched ? slope : 0.0f) * t);
    V3 thigh = thigh_of(half ? leg.thigh.y : perched && leg.stands ? -slope * t : leg.stands ? rests - joint.y : std::max(leg.thigh.y, rests - joint.y));
    const V3 knee = joint + thigh;
    float level = -std::numeric_limits<float>::infinity();   // the floor under it, or further out where the thing itself is wider below
    for (float more : {0.0f, 0.15f, 0.3f}) {
      const V3 at = knee + out * more;
      const RayHit under = Down(ray, {at.x, edge.at.y, at.z}, -0.03f, 1.4f);
      if (!under.hit || under.normal[1] < kLooksUp) continue;
      level = under.point[1];
      break;
    }
    // By the shin's inner side: a knee may be just beside the thing's end.
    const std::vector<Front> fronts = FrontAt(edge, knee - beside * std::copysign(kShinThick * u, Dot(leg.hip, beside)), level, ray);
    // How far the ankle has to be past the knee for the shin and the heel to clear the front.
    const auto clear = [&](V3 at, float down) {
      float least = -l;
      for (const Front& front : fronts) {
        const float below = at.y - front.y;
        if (below < 0.02f || below > down + 0.05f) continue;
        least = std::max(least, (front.out + kShinThick * u + 0.01f - past(at)) / std::min(1.0f, below / down));
        if (below > down - 0.12f) least = std::max(least, front.out + kHeelBehind * u + 0.015f - past(at));
      }
      return least;
    };
    const float ahead = Dot(leg.shin, out);
    V3 shin = shin_of(std::max(ahead, clear(knee, std::max(-leg.shin.y, l / 2))));
    if (leg.stands && std::isfinite(level)) {
      // On the floor: the knee as high as the shin holds it over the foot. A shin that leans is set up straighter for a high
      // seat, and goes further out before a low one.
      const float ankle = level + kAnkleHigh * u;
      V3 up = thigh, low = shin;
      for (int round = 0; round < 2; ++round) {
        const float most = std::max(0.15f * l, joint.y + 0.75f * t - ankle);
        const float high = std::clamp(-low.y, std::min({lowest - ankle, l, most}), most);
        const float flat = std::sqrt(std::max(0.0f, l * l - high * high - aside * aside));
        float forward = high > -low.y + 0.001f ? (Dot(low, out) < 0 ? -flat : flat) : high < -low.y - 0.001f ? flat : Dot(low, out);
        forward = std::max(forward, clear({joint.x + up.x, ankle + high, joint.z + up.z}, high));
        low = shin_of(forward);
        up = thigh_of(ankle - low.y - joint.y);
      }
      if (ankle - low.y > lowest - 0.02f) {
        bent[s].floor = true;
        thigh = up;
        shin = low;
      }
    }
    if (leg.stands && !bent[s].floor) shin = shin_of(std::max(clear(knee, l), std::min(ahead, 0.35f * l)));   // not stretched out to a floor that is not there
    bent[s].thigh = thigh;
    bent[s].shin = shin;
    bent[s].bent = Len(thigh - (Of(turned, j.calf[s]) - Of(turned, j.thigh[s]))) > 0.004f || Len(shin - leg.shin) > 0.004f;
    fit.floor = fit.floor || bent[s].floor;
  }
  fit.body = was;
  Place(&fit, m.hips, fit.turn, hips - m.hips);
  const PosedBody moved = fit.body;
  for (int s = 0; s < 2; ++s) {
    if (!bent[s].bent) continue;
    const Quat foot = fit.body.joints[static_cast<size_t>(j.foot[s])].turn;
    Turn(&fit.body, j.thigh[s], Of(fit.body, j.calf[s]) - Of(fit.body, j.thigh[s]), bent[s].thigh);
    Turn(&fit.body, j.calf[s], Of(fit.body, j.foot[s]) - Of(fit.body, j.calf[s]), bent[s].shin);
    LevelFoot(&fit.body, s, u, bent[s].floor, foot);
  }
  fit.joints = TurnsTo(moved, fit.body, pose, frame);
  return fit;
}

BodyFit BringOut(const PosedBody& body, const std::vector<PoseTrack>& pose, double frame, const LimbIn& limb, bool may_move,
                 const RayFn& ray) {
  const Numbers& j = J();
  const std::vector<Inside> before = InsideOf(body, ray);
  const auto it = std::find_if(before.begin(), before.end(), [&](const Inside& one) { return std::string_view(one.limb.name) == limb.name; });
  if (it == before.end()) return No(body, "It goes through nothing");
  int first = -1, second = -1, last = -1;
  bool leg = false;
  for (int s = 0; s < 2; ++s) {
    if (limb.joint == j.arm[s] || limb.joint == j.forearm[s] || limb.joint == j.hand[s]) first = j.arm[s], second = j.forearm[s], last = j.hand[s];
    if (limb.joint == j.thigh[s] || limb.joint == j.calf[s] || limb.joint == j.foot[s]) first = j.thigh[s], second = j.calf[s], last = j.foot[s], leg = true;
  }
  if (std::string_view(limb.name) == "Body" || std::string_view(limb.name) == "Head") first = -1;
  if (first < 0 && !may_move) return No(body, "The whole actor would have to move");
  if (first >= 0 && (!There(body, first) || !There(body, second) || !There(body, last))) return No(body, "The actor's body is not known yet");
  struct Try {
    V3 by;
    float far;
  };
  std::vector<Try> tries;
  for (size_t w = 0; w < it->ways.size() && w < 4; ++w) {
    for (float more : {1.0f, 1.6f, 2.4f}) {
      if (first < 0 && more > 1) break;
      const float far = (it->ways[w].far + it->thick + 0.01f) * more;
      tries.push_back({it->ways[w].dir * far, far});
    }
  }
  std::stable_sort(tries.begin(), tries.end(), [](const Try& a, const Try& b) { return a.far < b.far; });
  for (const Try& one : tries) {
    BodyFit fit;
    fit.kind = FitKind::Limb;
    fit.on = it->limb.into;
    fit.body = body;
    if (first < 0) {
      Place(&fit, Of(body, j.hips), 0, one.by);
    } else {
      const JointPlace &a = body.joints[static_cast<size_t>(first)], &b = body.joints[static_cast<size_t>(second)],
                       &c = body.joints[static_cast<size_t>(last)];
      const float target[3] = {c.at[0] + one.by.x, c.at[1] + one.by.y, c.at[2] + one.by.z};
      Quat upper, lower;
      ReachWith(a.at, b.at, c.at, target, &upper, &lower);
      TurnAt(&fit.body, second, lower);
      TurnAt(&fit.body, first, upper);
      if (leg) TurnAt(&fit.body, last, Times(c.turn, Back(fit.body.joints[static_cast<size_t>(last)].turn)));
      fit.joints = TurnsTo(body, fit.body, pose, frame);
    }
    // Free of everything, and nothing else pushed into anything by it.
    const std::vector<Inside> after = InsideOf(fit.body, ray);
    const bool still = std::any_of(after.begin(), after.end(), [&](const Inside& other) { return std::string_view(other.limb.name) == limb.name; });
    if (!still && after.size() < before.size()) return fit;
  }
  return No(body, "There is no free side near enough to bring it to");
}

void BendAt(Item* actor, int frame, int length, const std::vector<JointTurn>& turns) {
  int first = 0, end = length;
  for (const Clip& clip : actor->clips) {
    if (clip.upper_body || PlaysOver(clip.label)) continue;   // what the legs do goes on under it
    const int over = clip.start + clip.length;
    if (over <= frame) {
      first = std::max(first, over);
    } else if (clip.start > frame) {
      end = std::min(end, clip.start);
    } else {
      first = std::max(first, clip.start), end = std::min(end, over);
    }
  }
  std::vector<int> rests;   // the keys where the joints are as the clips have them
  if (first > 0) rests.push_back(0);
  if (end < length) rests.push_back(end);
  const auto one_of_these = [&](const PoseTrack& track) {
    return track.keys.size() == rests.size() + 1 && std::all_of(track.keys.begin(), track.keys.end(), [&](const PoseKey& key) {
             if (std::find(rests.begin(), rests.end(), key.frame) == rests.end()) return key.frame == first;
             const auto none = [](float v) { return v == 0; };
             return key.ease == KeyEase::Hold && std::all_of(key.turn, key.turn + 3, none) && std::all_of(key.move, key.move + 3, none);
           });
  };
  if (rests.empty() || !std::all_of(actor->pose.begin(), actor->pose.end(), one_of_these)) {
    actor->pose = PoseWith(actor->pose, frame, turns);
    return;
  }
  for (const JointTurn& turn : turns) {
    PoseTrack track;
    track.joint = turn.joint;
    for (int rest : rests) {
      PoseKey key;
      key.frame = rest;
      key.ease = KeyEase::Hold;
      track.keys.push_back(key);
    }
    PoseKey key;
    key.frame = first;
    if (end < length) key.ease = KeyEase::Hold;
    std::copy(turn.turn, turn.turn + 3, key.turn);
    std::copy(turn.move, turn.move + 3, key.move);
    track.keys.push_back(key);
    actor->pose.push_back(std::move(track));   // the later of two for a joint stays
  }
  SettlePose(&actor->pose);
}

void PutFit(const BodyFit& fit, int frame, int length, const float mark[3], float heading, Item* actor) {
  if (fit.kind == FitKind::None) return;
  if (fit.turn != 0 || fit.move[0] != 0 || fit.move[1] != 0 || fit.move[2] != 0) {
    // The mark goes with the body as if the two were one piece.
    const float turn[3] = {0, fit.turn, 0}, from[3] = {mark[0] - fit.about[0], mark[1] - fit.about[1], mark[2] - fit.about[2]};
    float to[3];
    Turned(QuatOfTurn(turn), from, to);
    for (int i = 0; i < 3; ++i) actor->position[i] = to[i] + fit.about[i] + fit.move[i];
    actor->marked = true;
  }
  if (fit.turn != 0) {
    actor->heading = std::fmod(std::fmod(heading + fit.turn, 360.0f) + 360.0f, 360.0f);
    actor->faced = true;
  }
  if (!fit.joints.empty()) BendAt(actor, frame, length, fit.joints);
}

}  // namespace gta6d
