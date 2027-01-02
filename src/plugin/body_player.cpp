#include "plugin/body_player.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <map>
#include <utility>

#include "core/aim_pose.h"
#include "core/body_handover.h"
#include "core/body_play.h"
#include "core/old_falls.h"
#include "core/prop_looks.h"
#include "core/bags.h"
#include "plugin/body_rig.h"
#include "plugin/bones.h"
#include "plugin/face_sync.h"
#include "plugin/game_clock.h"
#include "plugin/log.h"
#include "plugin/poser.h"
#include "plugin/switched_off.h"

namespace gta6d::body_player {
namespace {

constexpr double kSame = 1e-5;     // seconds of a track
constexpr int kForgotten = 600;    // ticks after which what is known of an actor's body is let go
constexpr uint64_t kRigCheckTicks = 30;   // re-validate body_rig::Still every 30 ticks when active
constexpr size_t kPlayerPlaces = kMostUpPlayed + kMostFallenPlayed;

struct Pose {
  double seconds = 0;            // of the track
  BodyShares shares;
  bool any = false;
  std::vector<BodyBone> bones;   // as the skeleton has them now
};
struct Written {
  uintptr_t skeleton = 0;
  std::shared_ptr<const body_rig::Rig> rig;
  Pose now, ahead;
  bool one = false;              // `ahead` is `now`
  uint32_t frame = 0;            // game_clock::FramesAtTick
};
struct Place {
  Shown<Written> pose;
  std::atomic<double> seconds{-1};        // of the last pose written, and whether it was the one ahead
  std::atomic<bool> ahead{false};
  std::atomic<uint64_t> written{0}, changed{0};
  std::atomic<uint32_t> shared{0}, outside{0};
  std::atomic<uint64_t> sum{0};           // of the frame last written by less than the whole (SumOfTurns)
  std::atomic<bool> mixing{false};        // a thread is at that
  std::atomic<uint64_t> clothed{0};
};
// Cache-line-packed skeleton pointers scanned by AtThePose/AtTheCloth (80 slots = 10 cache lines max).
alignas(64) std::array<std::atomic<uintptr_t>, kPlayerPlaces> g_place_skeletons{};
std::atomic<size_t> g_place_high{0};
std::array<Place, kPlayerPlaces> g_places;
std::atomic<int> g_played{0};
std::atomic<bool> g_faulted{false};
std::atomic<bool> g_allowed{true};

void UpdatePlaceHigh() {
  size_t high = 0;
  for (size_t i = 0; i < kPlayerPlaces; ++i) {
    if (g_place_skeletons[i].load(std::memory_order_relaxed) != 0) high = i + 1;
  }
  g_place_high.store(high, std::memory_order_release);
}

struct Compared {
  uint64_t count = 0;
  float degrees = 0, centimetres = 0;
  int turned = -1, moved = -1;
  double sum = 0;
  uint64_t bones = 0;
};
struct Person {
  natives::Entity ped;
  std::shared_ptr<const body_rig::Rig> rig;
  uint64_t rig_tick = 0;                  // game_clock::Ticks() when rig was last verified/read
  uint64_t rig_changed = 0;               // Place::changed count when rig was last verified
  std::string why;                        // why there is none
  std::shared_ptr<const BodyFile> file;   // and its track, whose groups are matched with the rig's
  int track = -1;
  std::vector<std::vector<int>> begins;   // for each of the track's layouts, core/body_channels.h MatchGroups
  bool fits = false;
  BodyReader reader;
  BodyReader beside;                      // of moments beside the one that is shown
  BodyPose read;
  BodyPose read_raw;                      // pre-FillIn low-LOD pose when FillIn ran (empty otherwise)
  std::vector<BodyBone> raw_rig_bones;    // scratch buffer for PreserveDetachedBonesAcrossLowLod
  int place = -1;
  bool fallen = false, holds = false, unseen = false;   // FitOf's
  bool asked = false;
  int idle = 0;                           // ticks since it was last asked for
  Moment now;
  Moment ahead;
  BodyBone now_own;
  BodyBone ahead_own;
  bool ahead_ok = false;
  int face_slot = -1;
  uintptr_t face_skeleton = 0;
  std::vector<uint16_t> face_vals;
  Compared compared;
};
std::map<int, Person> g_people;   // the script thread's
std::atomic<bool> g_measure{false};

struct PropKey {
  uint64_t a = 0, b = 0;
  bool operator<(const PropKey& o) const { return a != o.a ? a < o.a : b < o.b; }
};
struct PropState {
  natives::Entity entity;
  std::shared_ptr<const body_rig::Rig> rig;
  uint64_t rig_tick = 0;
  uint64_t rig_verified_tick = 0;
  std::shared_ptr<const BodyFile> file;
  int track = -1;
  std::vector<std::vector<int>> begins;
  bool fits = false;
  BodyReader reader;
  BodyReader probe;
  BodyPose read;
  std::vector<BodyBone> posed;
  double last_seconds = -1e9;
  uintptr_t last_skeleton = 0;
  bool asked = false;
  int idle = 0;
};
std::map<PropKey, PropState> g_prop_states;
std::atomic<bool> g_objects_allowed{kObjectPoses};

// Whether an object has kept the pose that was put on it, up to the next one: the game's own update of it, or its physics, may have put
// it back. In the log for the first few of each model.
void SayWhetherItStays(const PropState& state, uint64_t model) {
  constexpr int kMostSaid = 3;
  static std::map<uint64_t, int> said;
  if (!state.rig || state.last_skeleton != state.rig->skeleton || state.posed.size() != state.rig->bones() || said[model] >= kMostSaid) return;
  static std::vector<BodyBone> now;
  if (!body_rig::Posed(*state.rig, &now) || now.size() != state.posed.size()) return;
  const std::vector<RestBone>& rest = state.rig->rest;
  int shaped = 0, lost = 0;
  float most = 0;
  for (size_t i = 0; i < now.size(); ++i) {
    if (!HowFarOffRest(&state.posed[i], &rest[i], 1).any()) continue;
    ++shaped;
    const float* const was = state.posed[i].turn_is == BodyIs::Value ? state.posed[i].turn : rest[i].turn;
    const float degrees = now[i].turn_is == BodyIs::Live ? 180.0f : DegreesApart(now[i].turn_is == BodyIs::Value ? now[i].turn : rest[i].turn, was);
    most = std::max(most, degrees);
    if (degrees > kOffDegrees || !HowFarOffRest(&now[i], &rest[i], 1).any()) ++lost;
  }
  if (shaped == 0) return;
  ++said[model];
  log::Line("movement: object 0x%016llX: %d of its %zu bones were put off their rest, and a tick later %d of those are elsewhere, by %.1f degrees at the most",
            static_cast<unsigned long long>(model), shaped, now.size(), lost, most);
}

bool Whole(const BodyShares& shares) { return shares.of[0] >= 1 && shares.of[1] >= 1 && shares.of[2] >= 1; }

// 1 written, 0 the skeleton has changed, -1 a fault.
int Write(Place* place, const Written& written, const Pose& pose, float* frame, size_t frame_floats, const BoneChannels* channels, WrittenChannels* told) {
  const bool mixes = !Whole(pose.shares);
  // Another thread is at the same numbers for this body's cloth: it mixes them.
  if (mixes && place->mixing.exchange(true, std::memory_order_acquire)) return 1;
  int done = 1;
  __try {
    const body_rig::Rig& rig = *written.rig;
    if (!body_rig::HasGroups(written.skeleton, rig.groups.data(), rig.counts.data(), rig.groups.size())) {
      done = 0;
    } else {
      const size_t body = rig.counts.front();
      // Mixed a second time, the body would be nearer to the recording than its share.
      if (!mixes || SumOfTurns(frame, channels, body) != place->sum.load(std::memory_order_relaxed)) {
        WriteChannels(frame, frame_floats, channels, rig.rest.data(), pose.bones.data(), rig.parts.data(), pose.bones.size(), pose.shares, told);
        if (mixes) place->sum.store(SumOfTurns(frame, channels, body), std::memory_order_relaxed);
      }
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    done = -1;
  }
  if (mixes) place->mixing.store(false, std::memory_order_release);
  return done;
}

// The place of a body that moves as recorded, and its pose for the frame the game is at. A frame later than the tick's: the
// world has gone on since, and the film goes with it.
const Pose* PoseNow(const Written& written, bool* ahead) {
  const uint32_t frames = game_clock::FramesNow();
  *ahead = frames != 0 && frames > written.frame;
  const Pose& pose = *ahead && !written.one ? written.ahead : written.now;
  return pose.any ? &pose : nullptr;
}

bool Same(const Moment& a, const Moment& b) {
  return a.file == b.file && a.track == b.track && a.closed == b.closed && a.right_weapon == b.right_weapon &&
         a.aims == b.aims &&
         std::fabs(a.seconds - b.seconds) < 1e-9 && std::memcmp(a.shares.of, b.shares.of, sizeof a.shares.of) == 0;
}

// The ped's skeleton, read again when it is another. Re-checks body_rig::Still every kRigCheckTicks
// while active (and immediately if AtThePose reported a skeleton group mismatch via Place::changed).
bool RigOf(Person* person, const natives::Entity& ped, std::string* why) {
  const uint64_t tick = game_clock::Ticks();
  if (person->rig && person->ped == ped) {
    const bool has_place = person->place >= 0;
    const uint64_t changed_now = has_place ? g_places[static_cast<size_t>(person->place)].changed.load(std::memory_order_relaxed) : 0;
    const bool group_changed = has_place && changed_now != person->rig_changed;
    const uint64_t interval = has_place ? kRigCheckTicks : 1u;
    if (tick != 0 && !group_changed && tick >= person->rig_tick && tick - person->rig_tick < interval) {
      return true;
    }
    if (body_rig::Still(*person->rig)) {
      person->rig_tick = tick;
      person->rig_changed = changed_now;
      return true;
    }
  }
  person->rig.reset();
  person->rig_tick = 0;
  person->rig_changed = 0;
  person->file.reset();
  person->now = {};
  person->ahead = {};
  person->ahead_ok = false;
  person->ped = ped;
  auto rig = std::make_shared<body_rig::Rig>();
  if (!body_rig::Read(ped, rig.get(), why)) return false;
  person->rig = std::move(rig);
  person->rig_tick = tick;
  person->rig_changed = person->place >= 0 ? g_places[static_cast<size_t>(person->place)].changed.load(std::memory_order_relaxed) : 0;
  return true;
}

// Maps a BodyPose into the rig's bone order, leaving unrecorded groups BodyIs::Live.
bool PoseAsTheRigHasIt(const Person& person, const BodyPose& src, std::vector<BodyBone>* out) {
  if (src.layout < 0 || static_cast<size_t>(src.layout) >= person.begins.size()) return false;
  const std::vector<int>& begins = person.begins[static_cast<size_t>(src.layout)];
  if (begins.empty() || begins.front() < 0) return false;
  BodyBone live;
  live.turn_is = live.place_is = live.size_is = BodyIs::Live;
  out->resize(person.rig->bones());
  size_t at = 0;
  for (size_t g = 0; g < begins.size(); ++g) {
    const size_t bones = person.rig->layout.groups[g].bones;
    if (begins[g] >= 0 && static_cast<size_t>(begins[g]) + bones <= src.bones.size()) {
      std::copy_n(src.bones.begin() + begins[g], bones, out->begin() + static_cast<std::ptrdiff_t>(at));
    } else {
      std::fill_n(out->begin() + static_cast<std::ptrdiff_t>(at), bones, live);
    }
    at += bones;
  }
  return true;
}

bool AsTheRigHasIt(const Person& person, std::vector<BodyBone>* out) {
  return PoseAsTheRigHasIt(person, person.read, out);
}

// Which bones of each layout hang on a hand (BodyReader::HoldsWith).
void TellTheHands(Person* person, const BodyTrack& track) {
  const std::vector<uint8_t>& hands = person->rig->hands;
  for (size_t l = 0; l < track.layouts.size(); ++l) {
    const std::vector<int>& begins = person->begins[l];
    std::vector<uint8_t> holds(track.layouts[l].bones(), 0);
    size_t at = 0;
    for (size_t g = 0; g < begins.size(); ++g) {
      const size_t bones = person->rig->layout.groups[g].bones, to = static_cast<size_t>(std::max(0, begins[g]));
      for (size_t i = 0; begins[g] >= 0 && i < bones && at + i < hands.size() && to + i < holds.size(); ++i) holds[to + i] = hands[at + i];
      at += bones;
    }
    person->reader.HoldsWith(static_cast<int>(l), std::move(holds));
  }
}

// How they lie at the end of a fall that was recorded without it (core/old_falls.h), by the body's own joints. Where the
// recording does show it, how far off that would be is said, a few times.
void TellTheFalls(Person* person, const BodyTrack& track) {
  constexpr int kMostLines = 16;
  static int said = 0;
  const bool all_known = std::all_of(track.falls.begin(), track.falls.end(), [](const OldFall& fall) { return fall.known; });
  if (track.falls.empty() || (all_known && said >= kMostLines)) return;
  std::vector<int> joints;
  std::string none;
  for (const LyingJoint& joint : kLyingJoints) joints.push_back(bones::IndexOf(person->ped, joint.bone, &none));
  const body_rig::Rig& rig = *person->rig;
  std::vector<BodyBone> pose;
  for (size_t f = 0; f < track.falls.size(); ++f) {
    // A known one has the lean in it as it is read: it is taken out again by the bone's own turn.
    const OldFall& fall = track.falls[f];
    if (!person->reader.AtKept(track, fall.until / kBodyTicks, &person->read) || !AsTheRigHasIt(*person, &pose) || pose.empty()) continue;
    std::copy(fall.still, fall.still + 4, pose.front().turn);
    pose.front().turn_is = BodyIs::Value;
    std::vector<LyingPoint> points;
    for (size_t i = 0; i < joints.size(); ++i) {
      LyingPoint point;
      point.thick = kLyingJoints[i].thick;
      point.end = kLyingJoints[i].end;
      if (BoneWithin(pose.data(), rig.rest.data(), rig.parents.data(), rig.bones(), joints[i], point.place)) points.push_back(point);
    }
    float up[3], lies[4];
    if (!UpWhereTheyLie(points, up)) continue;
    LiesSo(fall, up, lies);
    if (!fall.known) person->reader.LiesAt(f, lies);
    if (said++ < kMostLines) {
      const std::string off = fall.known ? ", off by " + std::to_string(std::lround(UpsApart(fall.lies, lies))) + " degrees" : "";
      log::Line("movement: a fall up to %.2f s of track %d was recorded without its lean: %s, by the body's joints up is %.2f %.2f %.2f%s",
                fall.until / kBodyTicks, person->track, fall.known ? "its end shows it" : "it ends limp", up[0], up[1], up[2], off.c_str());
    }
  }
}

// Finds which of the track's bones are the rig's. False when the body itself is another.
bool Match(Person* person, const std::shared_ptr<const BodyFile>& file, int track) {
  if (person->file == file && person->track == track) return person->fits;
  person->file = file;
  person->track = track;
  person->fits = false;
  person->begins.clear();
  person->reader.Forget();
  const BodyTrack& moves = file->tracks[static_cast<size_t>(track)];
  for (const BodyLayout& layout : moves.layouts) {
    person->begins.push_back(MatchGroups(layout, person->rig->layout));
    person->fits = person->fits || (!person->begins.back().empty() && person->begins.back().front() >= 0);
  }
  if (person->fits) {
    TellTheHands(person, moves);
    TellTheFalls(person, moves);
  }
  return person->fits;
}

// Repairs arms recorded in first person, where the game detaches both upper arms ~20 cm off the shoulders toward the
// 1P camera. When both upper arms are pulled far from their rest shoulder sockets, snaps the shoulders back to rest
// and solves 2-bone analytic IK so both hands stay locked at their recorded positions and orientations (clamping reach
// symmetrically so 2-handed rifles remain aligned between both hands).
void FixFirstPersonArms(const body_rig::Rig& rig, std::vector<BodyBone>* bones) {
  const size_t n = bones->size();
  for (int side = 0; side < 2; ++side) {
    for (int j = 0; j < 4; ++j) {
      const int idx = rig.arms[side][j];
      if (idx < 0 || static_cast<size_t>(idx) >= n) return;
      if (j > 0 && rig.parents[static_cast<size_t>(idx)] != rig.arms[side][j - 1]) return;
    }
  }
  const int torso = rig.parents[static_cast<size_t>(rig.arms[0][0])];
  if (torso < 0 || torso != rig.parents[static_cast<size_t>(rig.arms[1][0])]) return;

  const auto local_p = [&](int idx, float out[3]) {
    const BodyBone& b = (*bones)[static_cast<size_t>(idx)];
    const float* src = b.place_is == BodyIs::Value ? b.place : rig.rest[static_cast<size_t>(idx)].place;
    std::memcpy(out, src, 3 * sizeof(float));
  };
  const auto local_q = [&](int idx, float out[4]) {
    const BodyBone& b = (*bones)[static_cast<size_t>(idx)];
    const float* src = b.turn_is == BodyIs::Value ? b.turn : rig.rest[static_cast<size_t>(idx)].turn;
    std::memcpy(out, src, 4 * sizeof(float));
  };
  // Trigger only when BOTH upper arms are pulled well off their rest shoulder sockets (first-person viewmodel offset).
  for (int side = 0; side < 2; ++side) {
    const int up = rig.arms[side][1];
    float p[3];
    local_p(up, p);
    const float* r = rig.rest[static_cast<size_t>(up)].place;
    const float d = std::hypot(p[0] - r[0], p[1] - r[1], p[2] - r[2]);
    if (d < 0.055f) return;
  }

  const auto qmul = [](const float a[4], const float b[4], float o[4]) {
    o[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    o[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    o[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    o[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
  };
  const auto qnorm = [](float q[4]) {
    const float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (l > 1e-6f) {
      for (int c = 0; c < 4; ++c) q[c] /= l;
    } else {
      q[0] = q[1] = q[2] = 0.0f;
      q[3] = 1.0f;
    }
  };
  const auto qrot = [](const float q[4], const float v[3], float o[3]) {
    const float tx = 2.0f * (q[1] * v[2] - q[2] * v[1]);
    const float ty = 2.0f * (q[2] * v[0] - q[0] * v[2]);
    const float tz = 2.0f * (q[0] * v[1] - q[1] * v[0]);
    o[0] = v[0] + q[3] * tx + q[1] * tz - q[2] * ty;
    o[1] = v[1] + q[3] * ty + q[2] * tx - q[0] * tz;
    o[2] = v[2] + q[3] * tz + q[0] * ty - q[1] * tx;
  };
  const auto qbetween = [&](const float a[3], const float b[3], float o[4]) {
    const float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    if (dot < -0.9999f) {
      float ax[3] = {std::fabs(a[0]) < 0.8f ? 1.0f : 0.0f, std::fabs(a[0]) < 0.8f ? 0.0f : 1.0f, 0.0f};
      o[0] = a[1] * ax[2] - a[2] * ax[1];
      o[1] = a[2] * ax[0] - a[0] * ax[2];
      o[2] = a[0] * ax[1] - a[1] * ax[0];
      o[3] = 0.0f;
      qnorm(o);
      return;
    }
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
    o[3] = 1.0f + dot;
    qnorm(o);
  };
  const auto vunit = [](const float v[3], float o[3], const float fallback[3]) {
    const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 1e-5f) {
      o[0] = v[0] / l;
      o[1] = v[1] / l;
      o[2] = v[2] / l;
    } else {
      std::memcpy(o, fallback, 3 * sizeof(float));
    }
  };

  // Forward-kinematics each recorded arm in torso space to capture target hand pose, elbow pole, and rest shoulder socket.
  float hand_p[2][3] = {}, hand_q[2][4] = {}, elbow_p[2][3] = {}, sh_p[2][3] = {}, clav_q[2][4] = {};
  float l1[2] = {}, l2[2] = {};
  for (int side = 0; side < 2; ++side) {
    float q[4] = {0, 0, 0, 1}, p[3] = {0, 0, 0};
    for (int j = 0; j < 4; ++j) {
      const int idx = rig.arms[side][j];
      float lp[3], lq[4], rp[3], nq[4];
      local_p(idx, lp);
      local_q(idx, lq);
      qrot(q, lp, rp);
      for (int c = 0; c < 3; ++c) p[c] += rp[c];
      qmul(q, lq, nq);
      qnorm(nq);
      std::memcpy(q, nq, sizeof nq);
      if (j == 2) std::memcpy(elbow_p[side], p, sizeof p);
      if (j == 3) {
        std::memcpy(hand_p[side], p, sizeof p);
        std::memcpy(hand_q[side], q, sizeof q);
      }
    }
    const int ic = rig.arms[side][0], iu = rig.arms[side][1], ifo = rig.arms[side][2], ih = rig.arms[side][3];
    local_q(ic, clav_q[side]);
    qnorm(clav_q[side]);
    float up_off[3];
    qrot(clav_q[side], rig.rest[static_cast<size_t>(iu)].place, up_off);
    for (int c = 0; c < 3; ++c) sh_p[side][c] = rig.rest[static_cast<size_t>(ic)].place[c] + up_off[c];
    const float* fo_r = rig.rest[static_cast<size_t>(ifo)].place;
    const float* h_r = rig.rest[static_cast<size_t>(ih)].place;
    l1[side] = std::sqrt(fo_r[0] * fo_r[0] + fo_r[1] * fo_r[1] + fo_r[2] * fo_r[2]);
    l2[side] = std::sqrt(h_r[0] * h_r[0] + h_r[1] * h_r[1] + h_r[2] * h_r[2]);
    if (l1[side] < 0.05f || l2[side] < 0.05f) return;
  }

  // If either hand is beyond natural arm reach, shift both hands together toward the mid-shoulder so 2H weapons stay aligned.
  float shift[3] = {0, 0, 0};
  for (int side = 0; side < 2; ++side) {
    float to[3] = {hand_p[side][0] + shift[0] - sh_p[side][0], hand_p[side][1] + shift[1] - sh_p[side][1],
                   hand_p[side][2] + shift[2] - sh_p[side][2]};
    const float dist = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    const float max_reach = (l1[side] + l2[side]) * 0.985f;
    if (dist > max_reach && dist > 1e-5f) {
      const float pull = (dist - max_reach) / dist;
      for (int c = 0; c < 3; ++c) shift[c] -= to[c] * pull;
    }
  }

  for (int side = 0; side < 2; ++side) {
    const int ic = rig.arms[side][0], iu = rig.arms[side][1], ifo = rig.arms[side][2], ih = rig.arms[side][3];
    float target[3] = {hand_p[side][0] + shift[0], hand_p[side][1] + shift[1], hand_p[side][2] + shift[2]};
    float to[3] = {target[0] - sh_p[side][0], target[1] - sh_p[side][1], target[2] - sh_p[side][2]};
    float dist = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    const float min_r = std::fabs(l1[side] - l2[side]) + 0.01f;
    const float max_r = (l1[side] + l2[side]) * 0.985f;
    dist = std::clamp(dist, min_r, max_r);
    const float fb_dir[3] = {0, 0, -1};
    float dir[3];
    vunit(to, dir, fb_dir);
    for (int c = 0; c < 3; ++c) target[c] = sh_p[side][c] + dir[c] * dist;

    // Pole vector from recorded elbow position projected perpendicular to shoulder->hand axis.
    float pole_raw[3] = {elbow_p[side][0] - sh_p[side][0], elbow_p[side][1] - sh_p[side][1], elbow_p[side][2] - sh_p[side][2]};
    const float pd = pole_raw[0] * dir[0] + pole_raw[1] * dir[1] + pole_raw[2] * dir[2];
    for (int c = 0; c < 3; ++c) pole_raw[c] -= dir[c] * pd;
    const float fb_pole[3] = {0, -1, 0};
    float pole[3];
    vunit(pole_raw, pole, fb_pole);

    const float cos_a = std::clamp((l1[side] * l1[side] + dist * dist - l2[side] * l2[side]) / (2.0f * l1[side] * dist), -1.0f, 1.0f);
    const float sin_a = std::sqrt(std::max(0.0f, 1.0f - cos_a * cos_a));
    float new_elbow[3];
    for (int c = 0; c < 3; ++c) new_elbow[c] = sh_p[side][c] + (dir[c] * cos_a + pole[c] * sin_a) * l1[side];

    // Solve upper arm orientation: rotate rest upper-arm bone direction to new_elbow - sh_p, preserving twist via recorded upper-arm orientation.
    float u_dir_want[3], u_axis_rest[3], f_dir_want[3], f_axis_rest[3];
    const float u_vec[3] = {new_elbow[0] - sh_p[side][0], new_elbow[1] - sh_p[side][1], new_elbow[2] - sh_p[side][2]};
    const float f_vec[3] = {target[0] - new_elbow[0], target[1] - new_elbow[1], target[2] - new_elbow[2]};
    const float x_axis[3] = {1, 0, 0};
    vunit(u_vec, u_dir_want, x_axis);
    vunit(rig.rest[static_cast<size_t>(ifo)].place, u_axis_rest, x_axis);
    vunit(f_vec, f_dir_want, x_axis);
    vunit(rig.rest[static_cast<size_t>(ih)].place, f_axis_rest, x_axis);

    float rec_uq[4], rec_u_torso[4], cur_u_dir[3], du[4], u_torso[4];
    local_q(iu, rec_uq);
    qmul(clav_q[side], rec_uq, rec_u_torso);
    qnorm(rec_u_torso);
    qrot(rec_u_torso, u_axis_rest, cur_u_dir);
    qbetween(cur_u_dir, u_dir_want, du);
    qmul(du, rec_u_torso, u_torso);
    qnorm(u_torso);

    float rec_fq[4], rec_f_torso[4], cur_f_dir[3], df[4], f_torso[4];
    local_q(ifo, rec_fq);
    qmul(u_torso, rec_fq, rec_f_torso);
    qnorm(rec_f_torso);
    qrot(rec_f_torso, f_axis_rest, cur_f_dir);
    qbetween(cur_f_dir, f_dir_want, df);
    qmul(df, rec_f_torso, f_torso);
    qnorm(f_torso);

    // Convert back to local bone rotations and restore rest socket translations.
    const float inv_c[4] = {-clav_q[side][0], -clav_q[side][1], -clav_q[side][2], clav_q[side][3]};
    const float inv_u[4] = {-u_torso[0], -u_torso[1], -u_torso[2], u_torso[3]};
    const float inv_f[4] = {-f_torso[0], -f_torso[1], -f_torso[2], f_torso[3]};
    float loc_u[4], loc_f[4], loc_h[4];
    qmul(inv_c, u_torso, loc_u);
    qnorm(loc_u);
    qmul(inv_u, f_torso, loc_f);
    qnorm(loc_f);
    qmul(inv_f, hand_q[side], loc_h);
    qnorm(loc_h);

    auto set_rest_pos = [&](int idx) {
      BodyBone& b = (*bones)[static_cast<size_t>(idx)];
      std::memcpy(b.place, rig.rest[static_cast<size_t>(idx)].place, sizeof b.place);
      b.place_is = BodyIs::Rest;
    };
    set_rest_pos(ic);
    set_rest_pos(iu);
    set_rest_pos(ifo);
    set_rest_pos(ih);
    std::memcpy((*bones)[static_cast<size_t>(iu)].turn, loc_u, sizeof loc_u);
    (*bones)[static_cast<size_t>(iu)].turn_is = BodyIs::Value;
    std::memcpy((*bones)[static_cast<size_t>(ifo)].turn, loc_f, sizeof loc_f);
    (*bones)[static_cast<size_t>(ifo)].turn_is = BodyIs::Value;
    std::memcpy((*bones)[static_cast<size_t>(ih)].turn, loc_h, sizeof loc_h);
    (*bones)[static_cast<size_t>(ih)].turn_is = BodyIs::Value;
  }
}

// During left-shoulder aim in GTA VI, GET_CURRENT_PED_WEAPON still reports the rifle in slot 0 (wh_r_hand), while the
// recorded left-shoulder pose places the actual grip inside wh_l_hand (|loc_p| ~0.08m in skel_l_hand) and moves wh_r_hand
// ~0.31m off skel_r_hand as an unused mirrored helper floating beside the actor. Re-expressing wh_l_hand's model-space
// transform inside skel_r_hand's local space locks the weapon cleanly into the actor's left trigger hand and right handguard
// hand with zero unequip flicker, for both already-recorded and new films. When it is so, core/aim_pose.h says.
bool WeaponBonesOff(const body_rig::Rig& rig, const std::vector<BodyBone>& bones, float* right, float* left) {
  const auto off = [&](int hand, float* out) {
    const int bone = rig.weapon_hands[hand], palm = rig.palms[hand];
    if (bone < 0 || palm < 0 || static_cast<size_t>(bone) >= bones.size() || rig.parents[static_cast<size_t>(bone)] != palm) return false;
    const BodyBone& is = bones[static_cast<size_t>(bone)];
    const float* const place = is.place_is == BodyIs::Value ? is.place : rig.rest[static_cast<size_t>(bone)].place;
    *out = std::hypot(place[0], place[1], place[2]);
    return true;
  };
  return off(0, right) && off(1, left);
}

void AlignLeftShoulderWeapon(const body_rig::Rig& rig, std::vector<BodyBone>* bones) {
  const int wh_r = rig.weapon_hands[0], wh_l = rig.weapon_hands[1];
  const int palm_r = rig.palms[0], palm_l = rig.palms[1];
  const size_t n = bones->size();
  if (wh_r < 0 || wh_l < 0 || palm_r < 0 || palm_l < 0) return;
  if (static_cast<size_t>(wh_r) >= n || static_cast<size_t>(wh_l) >= n ||
      static_cast<size_t>(palm_r) >= n || static_cast<size_t>(palm_l) >= n) return;
  if (rig.parents[static_cast<size_t>(wh_r)] != palm_r || rig.parents[static_cast<size_t>(wh_l)] != palm_l) return;
  const auto local_p = [&](int idx, float out[3]) {
    const BodyBone& b = (*bones)[static_cast<size_t>(idx)];
    const float* src = b.place_is == BodyIs::Value ? b.place : rig.rest[static_cast<size_t>(idx)].place;
    std::memcpy(out, src, 3 * sizeof(float));
  };
  const auto local_q = [&](int idx, float out[4]) {
    const BodyBone& b = (*bones)[static_cast<size_t>(idx)];
    const float* src = b.turn_is == BodyIs::Value ? b.turn : rig.rest[static_cast<size_t>(idx)].turn;
    std::memcpy(out, src, 4 * sizeof(float));
  };
  float wr_lp[3], wl_lp[3];
  local_p(wh_r, wr_lp);
  local_p(wh_l, wl_lp);
  const float len_r = std::sqrt(wr_lp[0] * wr_lp[0] + wr_lp[1] * wr_lp[1] + wr_lp[2] * wr_lp[2]);
  const float len_l = std::sqrt(wl_lp[0] * wl_lp[0] + wl_lp[1] * wl_lp[1] + wl_lp[2] * wl_lp[2]);
  const float blend = LeftShoulderWeaponBlend(len_r, len_l);
  if (blend <= 0.0f) return;
  const auto qmul = [](const float a[4], const float b[4], float o[4]) {
    o[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    o[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    o[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    o[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
  };
  const auto qrot = [](const float q[4], const float v[3], float o[3]) {
    const float tx = 2.0f * (q[1] * v[2] - q[2] * v[1]);
    const float ty = 2.0f * (q[2] * v[0] - q[0] * v[2]);
    const float tz = 2.0f * (q[0] * v[1] - q[1] * v[0]);
    o[0] = v[0] + q[3] * tx + q[1] * tz - q[2] * ty;
    o[1] = v[1] + q[3] * ty + q[2] * tx - q[0] * tz;
    o[2] = v[2] + q[3] * tz + q[0] * ty - q[1] * tx;
  };
  const auto model_of = [&](int bone, float mq[4], float mp[3]) {
    int chain[64];
    int depth = 0;
    for (int cur = bone; cur >= 0 && static_cast<size_t>(cur) < n && depth < 64;) {
      chain[depth++] = cur;
      const int par = rig.parents[static_cast<size_t>(cur)];
      if (par < 0 || par >= cur) break;
      cur = par;
    }
    mq[0] = mq[1] = mq[2] = 0.0f;
    mq[3] = 1.0f;
    mp[0] = mp[1] = mp[2] = 0.0f;
    for (int k = depth - 1; k >= 0; --k) {
      float lq[4], lp[3], nq[4], rp[3];
      local_q(chain[k], lq);
      local_p(chain[k], lp);
      qrot(mq, lp, rp);
      for (int c = 0; c < 3; ++c) mp[c] += rp[c];
      qmul(mq, lq, nq);
      std::memcpy(mq, nq, sizeof nq);
    }
    const float norm = std::sqrt(mq[0] * mq[0] + mq[1] * mq[1] + mq[2] * mq[2] + mq[3] * mq[3]);
    if (norm > 1e-6f) {
      for (int c = 0; c < 4; ++c) mq[c] /= norm;
    }
  };
  float qr[4], pr[3], qwl[4], pwl[3];
  model_of(palm_r, qr, pr);
  model_of(wh_l, qwl, pwl);
  const float inv_qr[4] = {-qr[0], -qr[1], -qr[2], qr[3]};
  float target_q[4], delta[3], target_p[3];
  qmul(inv_qr, qwl, target_q);
  const float tnorm = std::sqrt(target_q[0] * target_q[0] + target_q[1] * target_q[1] + target_q[2] * target_q[2] + target_q[3] * target_q[3]);
  if (tnorm > 1e-6f) {
    for (int c = 0; c < 4; ++c) target_q[c] /= tnorm;
  }
  for (int c = 0; c < 3; ++c) delta[c] = pwl[c] - pr[c];
  qrot(inv_qr, delta, target_p);
  BodyBone& dst = (*bones)[static_cast<size_t>(wh_r)];
  float cur_q[4];
  local_q(wh_r, cur_q);
  if (blend >= 0.999f) {
    std::memcpy(dst.turn, target_q, sizeof dst.turn);
    std::memcpy(dst.place, target_p, sizeof dst.place);
  } else {
    MixTurns(cur_q, target_q, blend, dst.turn);
    for (int c = 0; c < 3; ++c) dst.place[c] = wr_lp[c] + (target_p[c] - wr_lp[c]) * blend;
  }
  dst.turn_is = BodyIs::Value;
  dst.place_is = BodyIs::Value;
}

// Whether the gun is at the left shoulder in the pose that was just read, and was and will be so a while before and after.
bool AtTheLeftShoulder(Person* person, const BodyTrack& track, const Moment& moment, const std::vector<BodyBone>& bones) {
  float right = 0, left = 0;
  if (!moment.aims || !WeaponBonesOff(*person->rig, bones, &right, &left) || !GunBonesAtTheLeftShoulder(right, left)) return false;
  BodyPose shown;
  std::swap(shown, person->read);   // AsTheRigHasIt goes by it
  bool steady = true;
  for (const double beside : {-kLeftShoulderSteady, kLeftShoulderSteady}) {
    const double at = std::clamp(moment.seconds + beside, track.first(), track.last());
    std::vector<BodyBone> then;
    float right_then = 0, left_then = 0;
    steady = steady && person->beside.At(track, at, &person->read) && AsTheRigHasIt(*person, &then) &&
             WeaponBonesOff(*person->rig, then, &right_then, &left_then) && GunBonesAtTheLeftShoulder(right_then, left_then);
  }
  std::swap(shown, person->read);
  return GunIsAtTheLeftShoulder(right, left, moment.aims, steady);
}

// When an off-camera actor drops to low-LOD (low=1), GTA VI leaves some ancestor bones (hand/arm/spine) at rest while
// still recording detached cutscene weapon/prop bones (e.g. wh_r_hand holding a gun 8 m away in another actor's hand)
// relative to that low-LOD ancestor chain. BodyReader's FillIn repairs the missing ancestors by interpolating between
// adjacent full-LOD samples, which rotates any long lever arm away from its live world position. Re-express recorded
// weapon-hand / distant prop bones from their raw low-LOD model-space transform into the repaired parent's local space.
void PreserveDetachedBonesAcrossLowLod(const body_rig::Rig& rig, const std::vector<BodyBone>& raw_bones,
                                       std::vector<BodyBone>* filled_bones) {
  const size_t n = filled_bones->size();
  if (raw_bones.size() != n || rig.parents.size() != n || rig.rest.size() != n) return;
  const auto qmul = [](const float a[4], const float b[4], float o[4]) {
    o[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    o[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    o[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    o[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
  };
  const auto qrot = [](const float q[4], const float v[3], float o[3]) {
    const float tx = 2.0f * (q[1] * v[2] - q[2] * v[1]);
    const float ty = 2.0f * (q[2] * v[0] - q[0] * v[2]);
    const float tz = 2.0f * (q[0] * v[1] - q[1] * v[0]);
    o[0] = v[0] + q[3] * tx + q[1] * tz - q[2] * ty;
    o[1] = v[1] + q[3] * ty + q[2] * tx - q[0] * tz;
    o[2] = v[2] + q[3] * tz + q[0] * ty - q[1] * tx;
  };
  const auto model_of = [&](const std::vector<BodyBone>& src, int bone, float mq[4], float mp[3]) {
    int chain[64];
    int depth = 0;
    for (int cur = bone; cur >= 0 && static_cast<size_t>(cur) < n && depth < 64;) {
      chain[depth++] = cur;
      const int par = rig.parents[static_cast<size_t>(cur)];
      if (par < 0 || par >= cur) break;
      cur = par;
    }
    mq[0] = mq[1] = mq[2] = 0.0f;
    mq[3] = 1.0f;
    mp[0] = mp[1] = mp[2] = 0.0f;
    for (int k = depth - 1; k >= 0; --k) {
      const int idx = chain[k];
      const BodyBone& b = src[static_cast<size_t>(idx)];
      const float* lq = b.turn_is == BodyIs::Value ? b.turn : rig.rest[static_cast<size_t>(idx)].turn;
      const float* lp = b.place_is == BodyIs::Value ? b.place : rig.rest[static_cast<size_t>(idx)].place;
      float rp[3], nq[4];
      qrot(mq, lp, rp);
      for (int c = 0; c < 3; ++c) mp[c] += rp[c];
      qmul(mq, lq, nq);
      std::memcpy(mq, nq, sizeof nq);
    }
    const float norm = std::sqrt(mq[0] * mq[0] + mq[1] * mq[1] + mq[2] * mq[2] + mq[3] * mq[3]);
    if (norm > 1e-6f) {
      for (int c = 0; c < 4; ++c) mq[c] /= norm;
    }
  };
  const size_t body_count = rig.counts.empty() ? n : std::min<size_t>(n, rig.counts.front());
  for (size_t i = 1; i < body_count; ++i) {
    const BodyBone& rb = raw_bones[i];
    if (rb.place_is != BodyIs::Value || rb.turn_is != BodyIs::Value) continue;
    const bool is_weapon_hand = static_cast<int>(i) == rig.weapon_hands[0] || static_cast<int>(i) == rig.weapon_hands[1];
    const float dist = std::hypot(rb.place[0], rb.place[1], rb.place[2]);
    if (!(dist > 0.25f || (is_weapon_hand && dist > 0.12f))) continue;
    const int par = rig.parents[i];
    if (par < 0 || static_cast<size_t>(par) >= n) continue;
    bool ancestor_changed = false;
    for (int cur = par; cur >= 0 && static_cast<size_t>(cur) < n;) {
      const BodyBone& a = raw_bones[static_cast<size_t>(cur)];
      const BodyBone& b = (*filled_bones)[static_cast<size_t>(cur)];
      if (a.turn_is != b.turn_is || a.place_is != b.place_is) {
        ancestor_changed = true;
        break;
      }
      if (a.turn_is == BodyIs::Value &&
          (std::fabs(a.turn[0] - b.turn[0]) > 1e-4f || std::fabs(a.turn[1] - b.turn[1]) > 1e-4f ||
           std::fabs(a.turn[2] - b.turn[2]) > 1e-4f || std::fabs(a.turn[3] - b.turn[3]) > 1e-4f)) {
        ancestor_changed = true;
        break;
      }
      if (a.place_is == BodyIs::Value &&
          (std::fabs(a.place[0] - b.place[0]) > 1e-4f || std::fabs(a.place[1] - b.place[1]) > 1e-4f ||
           std::fabs(a.place[2] - b.place[2]) > 1e-4f)) {
        ancestor_changed = true;
        break;
      }
      const int next = rig.parents[static_cast<size_t>(cur)];
      if (next < 0 || next >= cur) break;
      cur = next;
    }
    if (!ancestor_changed) continue;
    float q_raw[4], p_raw[3], q_par[4], p_par[3];
    model_of(raw_bones, static_cast<int>(i), q_raw, p_raw);
    model_of(*filled_bones, par, q_par, p_par);
    const float inv_qp[4] = {-q_par[0], -q_par[1], -q_par[2], q_par[3]};
    float target_q[4], delta[3], target_p[3];
    qmul(inv_qp, q_raw, target_q);
    const float tnorm = std::sqrt(target_q[0] * target_q[0] + target_q[1] * target_q[1] + target_q[2] * target_q[2] + target_q[3] * target_q[3]);
    if (tnorm > 1e-6f) {
      for (int c = 0; c < 4; ++c) target_q[c] /= tnorm;
    }
    for (int c = 0; c < 3; ++c) delta[c] = p_raw[c] - p_par[c];
    qrot(inv_qp, delta, target_p);
    BodyBone& dst = (*filled_bones)[i];
    std::memcpy(dst.turn, target_q, sizeof dst.turn);
    std::memcpy(dst.place, target_p, sizeof dst.place);
    dst.turn_is = BodyIs::Value;
    dst.place_is = BodyIs::Value;
  }
}

// A moment's pose in the order of the rig's bones. False when the skeleton then was another one.
bool Fill(Person* person, const Moment& moment, Pose* out, BodyBone* own) {
  out->seconds = moment.seconds;
  out->shares = moment.shares;
  out->any = false;
  if (!moment.any()) return true;
  if (!moment.file || moment.track < 0 || static_cast<size_t>(moment.track) >= moment.file->tracks.size()) return false;
  if (!Match(person, moment.file, moment.track)) return false;
  const BodyTrack& track = moment.file->tracks[static_cast<size_t>(moment.track)];
  if (!person->reader.AtKept(track, moment.seconds, &person->read, &person->read_raw)) return false;   // its file stays the person's until Match
  if (own) *own = person->read.body;
  if (!AsTheRigHasIt(*person, &out->bones)) return false;
  if (!person->read_raw.bones.empty() && PoseAsTheRigHasIt(*person, person->read_raw, &person->raw_rig_bones)) {
    PreserveDetachedBonesAcrossLowLod(*person->rig, person->raw_rig_bones, &out->bones);
  }
  // The sizes are the shape of a body and its clothes. The game makes them for those near the camera only, so a recording from
  // far away has none, or half of them, while the actor's own are right at any distance.
  for (BodyBone& bone : out->bones) bone.size_is = BodyIs::Live;
  BodyBone live;
  live.turn_is = live.place_is = live.size_is = BodyIs::Live;
  if (moment.closed) {
    const std::vector<uint8_t>& hands = person->rig->hands;
    for (size_t i = 0; i < hands.size() && i < out->bones.size(); ++i) {
      if (hands[i] & moment.closed) out->bones[i] = live;
    }
  }
  FixFirstPersonArms(*person->rig, &out->bones);
  if (moment.right_weapon && !(moment.closed & kRightHand) && AtTheLeftShoulder(person, track, moment, out->bones)) {
    AlignLeftShoulderWeapon(*person->rig, &out->bones);
  }
  out->any = true;
  return true;
}

// The skeleton as the game left it against the pose that was written for it last.
void CompareNow(Person* person) {
  Place& place = g_places[static_cast<size_t>(person->place)];
  const Written* written = place.pose.shown();
  if (!written || written->rig != person->rig) return;
  const double seconds = place.seconds.load();
  const Pose& pose = written->one || !place.ahead.load() ? written->now : written->ahead;
  if (!pose.any || std::fabs(pose.seconds - seconds) > kSame) return;
  std::vector<BodyBone> bones;
  const body_rig::Rig& rig = *person->rig;
  if (!body_rig::Posed(rig, &bones)) return;
  std::vector<uint8_t> skip(rig.bones());
  for (size_t i = 0; i < skip.size(); ++i) skip[i] = pose.shares.of[rig.parts[i]] < 1.0f;
  const PoseApart apart = Compare(pose.bones.data(), bones.data(), rig.rest.data(), rig.parents.data(), rig.bones(), skip.data());
  if (apart.compared == 0) return;
  Compared& all = person->compared;
  ++all.count;
  if (apart.degrees > all.degrees) {
    all.degrees = apart.degrees;
    all.turned = apart.turned;
  }
  if (apart.centimetres > all.centimetres) {
    all.centimetres = apart.centimetres;
    all.moved = apart.moved;
  }
  all.sum += apart.degrees_in_all;
  all.bones += static_cast<uint64_t>(apart.compared);
}

void LetGo(Person* person) {
  if (person->face_slot >= 0) {
    face_sync::Unbind(person->face_slot);
    person->face_slot = -1;
    person->face_skeleton = 0;
  }
  if (person->place < 0) return;
  const size_t idx = static_cast<size_t>(person->place);
  g_place_skeletons[idx].store(0, std::memory_order_release);
  UpdatePlaceHigh();
  Place& place = g_places[idx];
  place.pose.Show(nullptr);
  place.seconds = -1.0;
  person->place = -1;
  person->now = {};
  person->ahead = {};
  person->ahead_ok = false;
  g_played.fetch_sub(1);
}

// The others who have a place.
BodiesPlayed Others(const Person& person) {
  BodiesPlayed others;
  for (const auto& [item, one] : g_people) {
    if (&one != &person && one.place >= 0) ++(one.fallen ? others.lying : one.unseen ? others.unseen : one.holds ? others.held : others.up);
  }
  return others;
}
// Whether there is room for one more like this one beside them.
bool Room(const Person& person) {
  return person.unseen ? RoomForOneUnseen(Others(person)) : RoomForABody(person.fallen, person.holds, Others(person));
}

bool TakePlace(Person* person) {
  if (person->place >= 0) return true;
  if (!Room(*person)) return false;
  if (NeedsAnUnseenPlace(person->fallen, Others(*person))) {
    const auto unseen = std::find_if(g_people.rbegin(), g_people.rend(),
                                     [&](const auto& one) { return &one.second != person && one.second.place >= 0 && one.second.unseen && !one.second.fallen; });
    if (unseen != g_people.rend()) LetGo(&unseen->second);
  } else if (NeedsAHeldPlace(person->fallen, person->holds, Others(*person))) {
    const auto holds = std::find_if(g_people.rbegin(), g_people.rend(),
                                    [&](const auto& one) { return one.second.place >= 0 && one.second.holds && !one.second.fallen; });
    if (holds != g_people.rend()) LetGo(&holds->second);
  }
  for (size_t i = 0; i < g_places.size(); ++i) {
    if (std::any_of(g_people.begin(), g_people.end(), [&](const auto& one) { return one.second.place == static_cast<int>(i); })) continue;
    Place& place = g_places[i];
    place.seconds = -1.0;
    place.written = place.changed = 0;
    place.shared = place.outside = 0;
    place.sum = 0;
    place.clothed = 0;
    person->place = static_cast<int>(i);
    g_played.fetch_add(1);
    return true;
  }
  return false;
}

}  // namespace

Fit FitOf(int item, const natives::Entity& ped, const std::shared_ptr<const BodyFile>& file, int track, bool fallen, bool holds,
          std::string* why, bool unseen) {
  if (!Allowed()) {
    *why = "it is switched off";
    return Fit::No;
  }
  if (g_faulted) {
    *why = "it reached memory it could not read, and is off until the game starts again";
    return Fit::No;
  }
  if (!poser::HookIn(why)) return Fit::No;
  Person& person = g_people[item];
  person.idle = 0;
  if (!RigOf(&person, ped, why)) return Fit::NotYet;
  const bool same = person.fallen == fallen && person.holds == holds;
  person.fallen = fallen;
  person.holds = holds;
  person.unseen = unseen;
  if ((person.place < 0 || !same || unseen) && !Room(person)) {
    *why = std::to_string(fallen ? kMostFallenPlayed : kMostUpPlayed) + (fallen ? " others lie as recorded already" : " others move as recorded already") + ", and more cannot at once";
    return Fit::No;
  }
  if (Match(&person, file, track)) return Fit::Yes;
  *why = "this actor's body has other bones than the one that was recorded";
  return Fit::No;
}

bool Put(int item, const natives::Entity& ped, const Moment& now, const Moment& ahead, BodyBone* own) {
  if (g_faulted || !g_allowed) return false;
  Person& person = g_people[item];
  std::string why;
  if (person.place >= 0 && g_measure && person.rig) CompareNow(&person);
  if (!RigOf(&person, ped, &why)) return false;
  if (!TakePlace(&person)) return false;
  const size_t place_idx = static_cast<size_t>(person.place);
  Place& place = g_places[place_idx];
  const uint32_t cur_frame = game_clock::FramesAtTick();
  const Written* const had = place.pose.shown();
  // Dirty-key fast path: unchanged (now, ahead) + unchanged skeleton skips dual 44 KB BodyPose fill/copy.
  if (had && had->rig == person.rig && Same(now, person.now) && Same(ahead, person.ahead) && (had->one || had->frame == cur_frame)) {
    if (own && now.any()) *own = person.now_own;
    person.asked = true;
    person.idle = 0;
    return true;
  }
  auto next = place.pose.Spare();
  if (!next) next = std::make_unique<Written>();
  next->skeleton = person.rig->skeleton;
  next->rig = person.rig;
  next->frame = cur_frame;
  // Step-forward fast path: if `now` matches the previous tick's pre-filled `ahead`, reuse it instead of re-reading.
  if (had && !had->one && had->rig == person.rig && person.ahead_ok && Same(now, person.ahead)) {
    next->now = had->ahead;
    person.now_own = person.ahead_own;
    if (own && now.any()) *own = person.now_own;
  } else {
    if (!Fill(&person, now, &next->now, &person.now_own)) return false;
    if (own && now.any()) *own = person.now_own;
  }
  next->one = Same(now, ahead);
  if (!next->one) {
    person.ahead_ok = Fill(&person, ahead, &next->ahead, &person.ahead_own);
  } else {
    person.ahead_ok = false;
  }
  person.now = now;
  person.ahead = ahead;
  person.asked = true;
  person.idle = 0;
  place.pose.Show(std::move(next));
  g_place_skeletons[place_idx].store(person.rig->skeleton, std::memory_order_release);
  UpdatePlaceHigh();
  if (place.pose.old() > 3) place.pose.Settle();

  // Live facial sync: drive recorded facial expression channels whenever this track has them and
  // the face channel share is active (yields automatically when a manual facial clip overrides it).
  const bool want_face = now.any() && now.shares.of[kBodyFace] > 0.5f && now.file && now.track >= 0 &&
                         static_cast<size_t>(now.track) < now.file->tracks.size() &&
                         !now.file->tracks[static_cast<size_t>(now.track)].face.empty();
  if (want_face) {
    const FaceTimeline& face = now.file->tracks[static_cast<size_t>(now.track)].face;
    if (person.face_slot < 0 || person.face_skeleton != person.rig->skeleton) {
      if (person.face_slot >= 0) face_sync::Unbind(person.face_slot);
      std::string face_why;
      face_sync::HookIn(&face_why);
      person.face_slot = face_sync::Bind(person.rig->skeleton, true);
      person.face_skeleton = person.face_slot >= 0 ? person.rig->skeleton : 0;
    }
    if (person.face_slot >= 0 && face.Sample(now.seconds, &person.face_vals)) {
      face_sync::WritePlayback(person.face_slot, face.channels.data(), face.channels.size(), person.face_vals.data(),
                               person.face_vals.size());
    }
  } else if (person.face_slot >= 0) {
    face_sync::Unbind(person.face_slot);
    person.face_slot = -1;
    person.face_skeleton = 0;
  }
  return true;
}

uintptr_t SkeletonOf(int item) {
  const auto person = g_people.find(item);
  return person != g_people.end() && person->second.place >= 0 && person->second.rig ? person->second.rig->skeleton : 0;
}

namespace {
std::map<uint64_t, std::vector<BodyBone>> g_shapes;   // on the script thread
}
void ShapeAs(uint64_t model, std::vector<BodyBone> bones) {
  if (bones.empty()) g_shapes.erase(model);
  else g_shapes[model] = std::move(bones);
}
bool AnyShapes() { return !g_shapes.empty(); }

bool PutProp(const natives::Entity& obj, uint64_t model, const float at[3],
             const std::vector<std::shared_ptr<const BodyFile>>& files, double seconds) {
  if (!Allowed() || !g_objects_allowed.load(std::memory_order_relaxed) || !obj.valid() || model == 0) return false;
  if (const auto shape = g_shapes.find(model); shape != g_shapes.end()) {
    PropState& state = g_prop_states[PropKey{obj.a, obj.b}];
    state.asked = true;
    state.idle = 0;
    const uint64_t tick = game_clock::Ticks();
    const bool need_check = !state.rig || !(state.entity == obj) ||
                            (state.rig_verified_tick == 0 || tick - state.rig_verified_tick >= kRigCheckTicks);
    if (need_check && (!state.rig || !(state.entity == obj) || !body_rig::Still(*state.rig))) {
      auto rig = std::make_shared<body_rig::Rig>();
      std::string why;
      if (!body_rig::ReadObject(obj, rig.get(), &why)) return false;
      state.entity = obj;
      state.rig = std::move(rig);
      state.rig_verified_tick = tick;
    } else if (need_check) {
      state.rig_verified_tick = tick;
    }
    if (shape->second.size() != state.rig->bones()) return false;
    return poser::WriteSkeletonPose(state.rig->skeleton, shape->second.data(), state.rig->rest.data(), shape->second.size());
  }
  const bool bag = IsALootBag(model);   // full, unless its recording has it otherwise (core/bags.h)
  if (files.empty() && !bag) return false;
  constexpr double kItsOwnBag = 3.0;    // metres from the one who has it
  // Reuse cached BodyReader on PropState (avoid fresh stack BodyReader decompression every tick, OPT-06).
  PropState& state = g_prop_states[PropKey{obj.a, obj.b}];
  std::shared_ptr<const BodyFile> best_file;
  int best_track = -1;
  double best_dist = 1e18;
  for (const auto& file : files) {
    if (!file) continue;
    for (size_t ti = 0; ti < file->tracks.size(); ++ti) {
      const BodyTrack& tr = file->tracks[ti];
      if (!tr.is_prop() || tr.model != model || tr.empty()) continue;
      if (seconds < tr.first() - 0.5 || seconds > tr.last() + 0.5) continue;
      double dist = at && bag ? kItsOwnBag + 1 : 0.0;
      if (at) {
        BodyBone root;
        const double clamped = std::clamp(seconds, tr.first(), tr.last());
        if (state.probe.BodyAt(tr, clamped, &root) && root.place_is == BodyIs::Value) {
          dist = std::hypot(root.place[0] - at[0], root.place[1] - at[1], root.place[2] - at[2]);
        }
      }
      if (at && bag && dist > kItsOwnBag) continue;   // somebody else's, which is flat: of a full one there is none
      if (dist < best_dist) {
        best_dist = dist;
        best_file = file;
        best_track = static_cast<int>(ti);
      }
    }
  }
  const uint64_t tick = game_clock::Ticks();
  if (!best_file || best_track < 0) {
    if (!bag) return false;
    state.asked = true;
    state.idle = 0;
    const bool need_check = !state.rig || !(state.entity == obj) ||
                            (state.rig_verified_tick == 0 || tick - state.rig_verified_tick >= kRigCheckTicks);
    if (need_check && (!state.rig || !(state.entity == obj) || !body_rig::Still(*state.rig))) {
      if (state.rig_tick != 0 && tick - state.rig_tick < kRigCheckTicks) return false;
      state.rig_tick = tick;
      auto rig = std::make_shared<body_rig::Rig>();
      std::string why;
      if (!body_rig::ReadObject(obj, rig.get(), &why)) return false;
      state.entity = obj;
      state.rig = std::move(rig);
      state.rig_verified_tick = tick;
      state.last_skeleton = 0;
    } else if (need_check) {
      state.rig_verified_tick = tick;
    }
    state.file.reset();
    state.track = -1;
    const std::vector<BodyBone> full = FullLootBag(state.rig->bones());
    return !full.empty() && poser::WriteSkeletonPose(state.rig->skeleton, full.data(), state.rig->rest.data(), full.size());
  }

  state.asked = true;
  state.idle = 0;
  const bool need_check = !state.rig || !(state.entity == obj) ||
                          (state.rig_verified_tick == 0 || tick - state.rig_verified_tick >= kRigCheckTicks);
  if (need_check && (!state.rig || !(state.entity == obj) || !body_rig::Still(*state.rig))) {
    if (state.rig_tick != 0 && tick - state.rig_tick < kRigCheckTicks) return false;   // one that has none is not asked in every tick
    state.rig_tick = tick;
    state.rig.reset();
    auto rig = std::make_shared<body_rig::Rig>();
    std::string why;
    if (!body_rig::ReadObject(obj, rig.get(), &why) || rig->bones() < 2) return false;
    state.entity = obj;
    state.rig = std::move(rig);
    state.rig_tick = tick;
    state.rig_verified_tick = tick;
    state.file.reset();
    state.track = -1;
    state.last_skeleton = 0;
  } else {
    if (need_check) state.rig_verified_tick = tick;
    SayWhetherItStays(state, model);
  }
  if (state.file != best_file || state.track != best_track) {
    state.file = best_file;
    state.track = best_track;
    state.fits = false;
    state.begins.clear();
    state.reader.Forget();
    const BodyTrack& tr = best_file->tracks[static_cast<size_t>(best_track)];
    for (const BodyLayout& layout : tr.layouts) {
      state.begins.push_back(MatchGroups(layout, state.rig->layout));
      state.fits = state.fits || (!state.begins.back().empty() && state.begins.back().front() >= 0);
    }
    state.last_seconds = -1e9;
  }
  if (!state.fits) return false;
  const BodyTrack& tr = best_file->tracks[static_cast<size_t>(best_track)];
  const double clamped = std::clamp(seconds, tr.first(), tr.last());
  if (state.last_skeleton == state.rig->skeleton && std::fabs(state.last_seconds - clamped) < kSame) {
    return poser::WriteSkeletonPose(state.rig->skeleton, state.posed.data(), state.rig->rest.data(), state.posed.size());
  }
  if (!state.reader.AtKept(tr, clamped, &state.read)) return false;
  if (state.read.layout < 0 || static_cast<size_t>(state.read.layout) >= state.begins.size()) return false;
  const std::vector<int>& begins = state.begins[static_cast<size_t>(state.read.layout)];
  if (begins.empty() || begins.front() < 0) return false;
  BodyBone live;
  live.turn_is = live.place_is = live.size_is = BodyIs::Live;
  state.posed.resize(state.rig->bones());
  size_t off = 0;
  for (size_t g = 0; g < begins.size(); ++g) {
    const size_t bones = state.rig->layout.groups[g].bones;
    if (begins[g] >= 0 && static_cast<size_t>(begins[g]) + bones <= state.read.bones.size()) {
      std::copy_n(state.read.bones.begin() + begins[g], bones, state.posed.begin() + static_cast<std::ptrdiff_t>(off));
    } else {
      std::fill_n(state.posed.begin() + static_cast<std::ptrdiff_t>(off), bones, live);
    }
    off += bones;
  }
  state.last_seconds = clamped;
  state.last_skeleton = state.rig->skeleton;
  return poser::WriteSkeletonPose(state.rig->skeleton, state.posed.data(), state.rig->rest.data(), state.posed.size());
}

bool Tick() {
  bool let_go = false;
  for (auto one = g_people.begin(); one != g_people.end();) {
    Person& person = one->second;
    if (!person.asked && person.place >= 0) {
      LetGo(&person);
      let_go = true;
    }
    person.asked = false;
    one = ++person.idle > kForgotten ? g_people.erase(one) : std::next(one);
  }
  for (auto one = g_prop_states.begin(); one != g_prop_states.end();) {
    one->second.asked = false;
    one = ++one->second.idle > kForgotten ? g_prop_states.erase(one) : std::next(one);
  }
  return let_go;
}

bool Leave(int item) {
  const auto found = g_people.find(item);
  if (found == g_people.end() || found->second.place < 0) return false;
  LetGo(&found->second);
  return true;
}

double Late(int item) {
  const auto found = g_people.find(item);
  if (found == g_people.end() || found->second.place < 0 || !found->second.now.any()) return 0;
  const double shown = g_places[static_cast<size_t>(found->second.place)].seconds.load();
  return shown < 0 ? 1e9 : std::fabs(shown - found->second.now.seconds);
}

void Clear() {
  for (auto& [item, person] : g_people) LetGo(&person);
  g_people.clear();
  g_prop_states.clear();
  for (Place& place : g_places) place.pose.Settle();
}

void AtThePose(uintptr_t skeleton, float* frame, const BoneChannels* channels) {
  if (g_played.load(std::memory_order_acquire) == 0 || !frame || !channels || g_faulted.load(std::memory_order_relaxed)) return;
  const size_t limit = g_place_high.load(std::memory_order_acquire);
  for (size_t i = 0; i < limit; ++i) {
    if (g_place_skeletons[i].load(std::memory_order_relaxed) != skeleton) continue;
    Place& place = g_places[i];
    Shown<Written>::Look look(&place.pose);
    const Written* written = look.get();
    if (!written || written->skeleton != skeleton) continue;
    bool ahead = false;
    const Pose* pose = PoseNow(*written, &ahead);
    if (!pose) return;
    WrittenChannels told;
    const int done = Write(&place, *written, *pose, frame, 0, channels, &told);
    if (done < 0) {
      g_faulted = true;
    } else if (done == 0) {
      place.changed.fetch_add(1, std::memory_order_relaxed);
    } else {
      place.seconds.store(pose->seconds, std::memory_order_relaxed);
      place.ahead.store(ahead, std::memory_order_relaxed);
      place.written.fetch_add(1, std::memory_order_relaxed);
      if (told.written) {
        place.shared.store(told.shared, std::memory_order_relaxed);
        place.outside.store(told.outside, std::memory_order_relaxed);
      }
    }
    return;
  }
}

int AtTheCloth(uintptr_t skeleton, float* frame, size_t frame_floats, const BoneChannels* channels) {
  if (!Plays() || !frame || !channels || g_faulted.load(std::memory_order_relaxed)) return 0;
  const size_t limit = g_place_high.load(std::memory_order_acquire);
  for (size_t i = 0; i < limit; ++i) {
    if (g_place_skeletons[i].load(std::memory_order_relaxed) != skeleton) continue;
    Place& place = g_places[i];
    Shown<Written>::Look look(&place.pose);
    const Written* written = look.get();
    if (!written || written->skeleton != skeleton) continue;
    bool ahead = false;
    const Pose* pose = PoseNow(*written, &ahead);
    if (!pose) return 0;
    WrittenChannels told;
    const int done = Write(&place, *written, *pose, frame, frame_floats, channels, &told);
    if (done > 0) place.clothed.fetch_add(1, std::memory_order_relaxed);
    return done;
  }
  return 0;
}

bool Plays() { return g_played.load(std::memory_order_acquire) > 0; }

std::vector<Look> Looks() {
  std::vector<Look> out;
  for (const auto& [item, person] : g_people) {
    if (person.place < 0 || !person.rig) continue;
    const Place& place = g_places[static_cast<size_t>(person.place)];
    Look look;
    look.item = item;
    look.bones = static_cast<uint32_t>(person.rig->bones());
    look.groups = static_cast<uint32_t>(person.rig->layout.groups.size());
    if (person.read.layout >= 0 && static_cast<size_t>(person.read.layout) < person.begins.size()) {
      for (const int begins : person.begins[static_cast<size_t>(person.read.layout)]) look.matched += begins >= 0 ? 1 : 0;
    }
    look.seconds = place.seconds;
    look.written = place.written;
    look.shared = place.shared;
    look.outside = place.outside;
    look.changed = place.changed;
    look.clothed = place.clothed;
    look.before_scripts = place.ahead;
    look.compared = person.compared.count;
    look.degrees = person.compared.degrees;
    look.centimetres = person.compared.centimetres;
    look.turned = person.compared.turned;
    look.moved = person.compared.moved;
    look.mean_degrees = person.compared.bones ? static_cast<float>(person.compared.sum / static_cast<double>(person.compared.bones)) : 0.0f;
    out.push_back(look);
  }
  return out;
}

void Measure(bool on) {
  g_measure = on;
  if (!on) return;
  for (auto& [item, person] : g_people) person.compared = Compared{};
}

void Allow(bool on) { g_allowed = on; }
void AllowObjects(bool on) { g_objects_allowed.store(on); }
bool ObjectsAllowed() { return g_objects_allowed.load(std::memory_order_relaxed); }
bool Allowed() { return g_allowed && !switched_off::Is(SwitchedPart::BodyPlayback); }

}  // namespace gta6d::body_player
