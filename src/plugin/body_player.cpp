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

#include "core/body_handover.h"
#include "core/body_play.h"
#include "core/old_falls.h"
#include "plugin/body_rig.h"
#include "plugin/bones.h"
#include "plugin/game_clock.h"
#include "plugin/log.h"
#include "plugin/poser.h"
#include "plugin/switched_off.h"

namespace gta6d::body_player {
namespace {

constexpr double kSame = 1e-5;     // seconds of a track
constexpr int kForgotten = 600;    // ticks after which what is known of an actor's body is let go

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
  std::atomic<uintptr_t> skeleton{0};
  Shown<Written> pose;
  std::atomic<double> seconds{-1};        // of the last pose written, and whether it was the one ahead
  std::atomic<bool> ahead{false};
  std::atomic<uint64_t> written{0}, changed{0};
  std::atomic<uint32_t> shared{0}, outside{0};
  std::atomic<uint64_t> sum{0};           // of the frame last written by less than the whole (SumOfTurns)
  std::atomic<bool> mixing{false};        // a thread is at that
  std::atomic<uint64_t> clothed{0};
};
std::array<Place, kMostUpPlayed + kMostFallenPlayed> g_places;
std::atomic<int> g_played{0};
std::atomic<bool> g_faulted{false};
std::atomic<bool> g_allowed{true};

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
  std::string why;                        // why there is none
  std::shared_ptr<const BodyFile> file;   // and its track, whose groups are matched with the rig's
  int track = -1;
  std::vector<std::vector<int>> begins;   // for each of the track's layouts, core/body_channels.h MatchGroups
  bool fits = false;
  BodyReader reader;
  BodyPose read;
  int place = -1;
  bool fallen = false, holds = false, unseen = false;   // FitOf's
  bool asked = false;
  int idle = 0;                           // ticks since it was last asked for
  Moment now;
  Compared compared;
};
std::map<int, Person> g_people;   // the script thread's
std::atomic<bool> g_measure{false};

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
  return a.file == b.file && a.track == b.track && a.closed == b.closed && std::fabs(a.seconds - b.seconds) < 1e-9 && std::memcmp(a.shares.of, b.shares.of, sizeof a.shares.of) == 0;
}

// The ped's skeleton, read again when it is another.
bool RigOf(Person* person, const natives::Entity& ped, std::string* why) {
  const uint64_t tick = game_clock::Ticks();
  if (person->rig && person->ped == ped &&
      ((tick != 0 && person->rig_tick == tick) || body_rig::Still(*person->rig))) {
    person->rig_tick = tick;
    return true;
  }
  person->rig.reset();
  person->rig_tick = 0;
  person->file.reset();
  person->ped = ped;
  auto rig = std::make_shared<body_rig::Rig>();
  if (!body_rig::Read(ped, rig.get(), why)) return false;
  person->rig = std::move(rig);
  person->rig_tick = tick;
  return true;
}

// The pose last read in the order of the rig's bones, those the recording has not left to the game. False when the skeleton
// was another one then.
bool AsTheRigHasIt(const Person& person, std::vector<BodyBone>* out) {
  const std::vector<int>& begins = person.begins[static_cast<size_t>(person.read.layout)];
  if (begins.empty() || begins.front() < 0) return false;
  BodyBone live;
  live.turn_is = live.place_is = live.size_is = BodyIs::Live;
  out->resize(person.rig->bones());
  size_t at = 0;
  for (size_t g = 0; g < begins.size(); ++g) {
    const size_t bones = person.rig->layout.groups[g].bones;
    if (begins[g] >= 0 && static_cast<size_t>(begins[g]) + bones <= person.read.bones.size()) {
      std::copy_n(person.read.bones.begin() + begins[g], bones, out->begin() + static_cast<std::ptrdiff_t>(at));
    } else {
      std::fill_n(out->begin() + static_cast<std::ptrdiff_t>(at), bones, live);
    }
    at += bones;
  }
  return true;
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

// A moment's pose in the order of the rig's bones. False when the skeleton then was another one.
bool Fill(Person* person, const Moment& moment, Pose* out, BodyBone* own) {
  out->seconds = moment.seconds;
  out->shares = moment.shares;
  out->any = false;
  if (!moment.any()) return true;
  if (!moment.file || moment.track < 0 || static_cast<size_t>(moment.track) >= moment.file->tracks.size()) return false;
  if (!Match(person, moment.file, moment.track)) return false;
  const BodyTrack& track = moment.file->tracks[static_cast<size_t>(moment.track)];
  if (!person->reader.AtKept(track, moment.seconds, &person->read)) return false;   // its file stays the person's until Match
  if (own) *own = person->read.body;
  if (!AsTheRigHasIt(*person, &out->bones)) return false;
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
  if (person->place < 0) return;
  Place& place = g_places[static_cast<size_t>(person->place)];
  place.skeleton.store(0, std::memory_order_release);
  place.pose.Show(nullptr);
  place.seconds = -1.0;
  person->place = -1;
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
  Place& place = g_places[static_cast<size_t>(person.place)];
  // One who lies still, or whose film stands, has the pose of the last tick: it is there already.
  if (const Written* had = place.pose.shown(); had && had->one && had->rig == person.rig && Same(now, person.now) && Same(now, ahead) && now.any()) {
    if (own) *own = person.read.body;
    person.asked = true;
    person.idle = 0;
    return true;
  }
  auto next = place.pose.Spare();
  if (!next) next = std::make_unique<Written>();
  next->skeleton = person.rig->skeleton;
  next->rig = person.rig;
  next->frame = game_clock::FramesAtTick();
  if (!Fill(&person, now, &next->now, own)) return false;
  next->one = Same(now, ahead);
  if (!next->one) Fill(&person, ahead, &next->ahead, nullptr);
  person.now = now;
  person.asked = true;
  person.idle = 0;
  place.pose.Show(std::move(next));
  place.skeleton.store(person.rig->skeleton, std::memory_order_release);
  if (place.pose.old() > 3) place.pose.Settle();
  return true;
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
  for (Place& place : g_places) place.pose.Settle();
}

void AtThePose(uintptr_t skeleton, float* frame, const BoneChannels* channels) {
  if (g_played.load(std::memory_order_acquire) == 0 || !frame || !channels || g_faulted.load(std::memory_order_relaxed)) return;
  for (Place& place : g_places) {
    if (place.skeleton.load(std::memory_order_relaxed) != skeleton) continue;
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
  for (Place& place : g_places) {
    if (place.skeleton.load(std::memory_order_relaxed) != skeleton) continue;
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
bool Allowed() { return g_allowed && !switched_off::Is(SwitchedPart::BodyPlayback); }

}  // namespace gta6d::body_player
