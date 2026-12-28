#include "plugin/body_capture.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>

#include "core/body_follow.h"
#include "core/body_handover.h"
#include "core/body_play.h"
#include "core/held_things.h"
#include "plugin/arms.h"
#include "plugin/body_rig.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "core/health.h"
#include "plugin/held_objects.h"
#include "plugin/log.h"
#include "plugin/poser.h"
#include "plugin/switched_off.h"

namespace gta6d::body_capture {
namespace {

constexpr size_t kPlaces = kMostOthers + 1;    // the first is the person's character's
constexpr double kOwnApart = 1.0 / 75;         // seconds between two samples of the person's character, at the least
constexpr double kOthersApart = 1.0 / 36;      // ... and of the others
constexpr int kReadAgain = 30;                 // ticks without a pose after which someone's skeleton is read again
constexpr int kOwnWithout = 3;                 // ... and after which the pose of the own character, or of one who is dead, is read off it
constexpr int kGone = 15;                      // ticks after which someone no longer seen loses their place
constexpr size_t kMostWaiting = 240;           // samples on their way to the thread that makes the tracks
constexpr size_t kReadAtOnce = 2;              // skeletons read in one tick
constexpr uint64_t kLeastLimit = 48ull << 20;
constexpr double kHandsApart = 0.05;            // seconds between two looks at the hands of the own character, and at one other's
constexpr double kSaidBefore = 90;             // seconds before the room runs out

// --- between the game's threads and the script thread -------------------------------------------------------------

struct Target {
  uintptr_t skeleton = 0;
  uint32_t serial = 0;
  std::vector<uintptr_t> groups;
  std::vector<uint16_t> counts;
  size_t bones = 0;
};
struct Raw {
  uint32_t serial = 0;
  uint32_t frame = 0;             // game_clock::FramesNow as it was taken
  std::vector<RawBone> bones;     // room for the largest skeleton
};
struct Place {
  std::atomic<uintptr_t> skeleton{0};   // looked at first: most poses are of nobody followed
  Shown<Target> target;
  LatestOf<Raw> latest;
  std::atomic<bool> changed{false};     // the skeleton is not the one that was read
};
std::array<Place, kPlaces> g_places;
std::atomic<bool> g_taking{false};
std::atomic<bool> g_faulted{false};
std::atomic<uint64_t> g_changed{0};

// 1 taken, 0 the skeleton has changed, -1 a fault.
int Take(uintptr_t skeleton, const Target& target, const float* frame, const BoneChannels* channels, RawBone* out) {
  __try {
    if (!body_rig::HasGroups(skeleton, target.groups.data(), target.counts.data(), target.groups.size())) return 0;
    ReadChannels(frame, channels, target.bones, out);
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

// --- the thread that makes the tracks -------------------------------------------------------------------------------

struct At {
  uint32_t frame = 0;     // game_clock::FramesAtTick
  double seconds = 0;     // from the recording's zero
  float place[3] = {};
  float heading = 0;
  bool seated = false;
};
struct Person {
  natives::Entity ped;
  bool own = false;
  bool close = false;     // sampled as often as the person's own
  bool cast = false;      // the person's character, one who goes with them, or one who matters (Seen)
  // The script thread's.
  bool played = false;    // the person's character now
  int place = -1;
  std::shared_ptr<const body_rig::Rig> rig;
  uint32_t serial = 0;
  int without = 0;        // ticks since its last pose
  int unseen = 0;         // ticks since it was last named
  std::deque<At> ticks;   // its last few
  double last = -1;       // when it was last sampled
  std::string refused;    // why its skeleton could not be read, said once
  float feet_below = 0;
  int fastened_on = -1;   // the last bone but a hand's that something was seen on, for the log
  double hands_at = -1;   // when what is in them was last looked at
  HeldLog held;
  // The track thread's, and after it has done everything End's.
  BodyTrack track;
  std::unique_ptr<BodyWriter> writer;
  FootSlide slide;
  size_t bytes = 0;
};
struct Job {
  Person* person = nullptr;
  std::shared_ptr<const body_rig::Rig> rig;
  At at;
  bool posed = false;               // `bones` is the pose; else `raw` is
  std::vector<RawBone> raw;
  std::vector<BodyBone> bones;
};

std::mutex g_queue_lock;
std::condition_variable g_wake, g_done;
std::deque<std::unique_ptr<Job>> g_queue;
const Person* g_making = nullptr;   // whose job the thread is at
std::vector<std::unique_ptr<Job>> g_spare;
bool g_working = false, g_closing = false;
std::thread* g_thread = nullptr;   // never destroyed by itself: a game that closes has ended it by then
std::atomic<uint64_t> g_samples{0}, g_bytes{0};
std::atomic<float> g_slide[3];

void Make(Job* job) {
  Person& person = *job->person;
  const body_rig::Rig& rig = *job->rig;
  if (!job->posed) {
    job->bones.resize(rig.bones());
    for (size_t i = 0; i < rig.bones(); ++i) job->bones[i] = Meaning(job->raw[i], rig.rest[i]);
  }
  if (job->bones.size() != rig.bones()) return;
  BodyBone body;
  if (!job->at.seated) {
    std::memcpy(body.place, job->at.place, sizeof body.place);
    body.turn[1] = std::sin(job->at.heading * 0.5f);
    body.turn[3] = std::cos(job->at.heading * 0.5f);
    body.place_is = body.turn_is = BodyIs::Value;
  }
  if (!person.writer->Add(job->at.seconds, rig.layout, body, job->bones.data(), job->bones.size())) return;
  g_samples.fetch_add(1, std::memory_order_relaxed);
  if (person.writer->samples() % kBodyBlock == 0) {
    const size_t bytes = person.track.bytes();
    g_bytes.fetch_add(bytes - std::exchange(person.bytes, bytes), std::memory_order_relaxed);
  }
  float feet[2][3] = {};
  if (person.own && !job->at.seated && !job->posed && BoneWithin(job->bones.data(), rig.rest.data(), rig.parents.data(), rig.bones(), rig.feet[0], feet[0]) &&
      BoneWithin(job->bones.data(), rig.rest.data(), rig.parents.data(), rig.bones(), rig.feet[1], feet[1])) {
    // Within a body the game has x to the right, y ahead and z up; the film has y up and ahead against z.
    for (float* foot : {feet[0], feet[1]}) {
      const float ahead = foot[1];
      foot[1] = foot[2];
      foot[2] = -ahead;
    }
    person.slide.Add(job->at.seconds, {job->at.place[0], job->at.place[1], job->at.place[2]}, job->at.heading, feet[0], feet[1]);
    for (int shift = -1; shift <= 1; ++shift) g_slide[shift + 1].store(person.slide.Speed(shift), std::memory_order_relaxed);
  }
}

void Work() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  std::unique_lock<std::mutex> lock(g_queue_lock);
  for (;;) {
    g_wake.wait(lock, [] { return g_closing || !g_queue.empty(); });
    if (g_queue.empty()) return;
    std::unique_ptr<Job> job = std::move(g_queue.front());
    g_queue.pop_front();
    g_working = true;
    g_making = job->person;
    lock.unlock();
    Make(job.get());
    lock.lock();
    g_working = false;
    g_making = nullptr;
    job->rig.reset();
    g_spare.push_back(std::move(job));
    if (g_queue.empty()) g_done.notify_all();
  }
}

// --- the recording ----------------------------------------------------------------------------------------------------

std::mutex g_mutex;   // the script thread's ticks against Begin and End
bool g_on = false;
std::atomic<bool> g_allowed{true};
double g_zero = -1;
double g_now = 0;
std::string g_why;
bool g_off = false;   // nothing can be taken in this recording
bool g_full = false;
double g_full_at = -1;
uint64_t g_limit = 0;
uint64_t g_not_new = 0, g_dropped = 0, g_from_skeleton = 0, g_same_frame = 0, g_frame_before = 0;
uint32_t g_serial = 0;
double g_own_hands_at = -1, g_other_hands_at = -1;
bool g_own_hands_last = false;   // the last look was at the own character's: with both due it is another's turn
uint64_t g_hand_looks = 0, g_hands_unread = 0;
int g_elsewhere_said = 0;
size_t g_tracks = 0;
std::vector<std::unique_ptr<Person>> g_people;
constexpr size_t kMostPeople = 2 * kBodyMostTracks;   // with a track during a recording; its end keeps the best of them
size_t g_given_up = 0;

// Room for one more person's track: the shortest of the street's goes, if there are as many as there may be.
bool RoomForOneMore() {
  if (g_people.size() < kMostPeople) return true;
  std::vector<TrackWorth> worth(g_people.size());
  std::lock_guard<std::mutex> queue(g_queue_lock);
  for (size_t i = 0; i < g_people.size(); ++i) {
    const Person* person = g_people[i].get();
    worth[i].cast = person->cast;
    worth[i].free = person->place < 0 && person != g_making && std::none_of(g_queue.begin(), g_queue.end(), [&](const auto& job) { return job->person == person; });
    if (worth[i].free) worth[i].samples = person->writer->samples();
  }
  const int least = TrackToGiveUp(worth);
  if (least < 0) return false;
  g_bytes.fetch_sub(g_people[static_cast<size_t>(least)]->bytes, std::memory_order_relaxed);
  g_people.erase(g_people.begin() + least);
  ++g_given_up;
  return true;
}

// A quarter of the memory that is free, for the tracks stay in memory while the film that plays them is open.
uint64_t MostBytes() {
  MEMORYSTATUSEX memory{};
  memory.dwLength = sizeof memory;
  const uint64_t part = GlobalMemoryStatusEx(&memory) ? memory.ullAvailPhys / 4 : kLeastLimit;
  return std::clamp<uint64_t>(part, kLeastLimit, kBodyMostFile - (8ull << 20));
}

void Hide(int place) {
  Place& at = g_places[static_cast<size_t>(place)];
  at.skeleton.store(0, std::memory_order_release);
  at.target.Show(nullptr);
}

void Leave(Person* person) {
  if (person->place >= 0) Hide(person->place);
  person->place = -1;
  person->rig.reset();
}

// Reads the skeleton of someone with a place and has the game's threads look out for it.
bool Watch(Person* person) {
  auto rig = std::make_shared<body_rig::Rig>();
  std::string why;
  person->rig.reset();
  Place& at = g_places[static_cast<size_t>(person->place)];
  if (!body_rig::Read(person->ped, rig.get(), &why)) {
    Hide(person->place);
    if (why != person->refused) log::Line("movement: %s is not followed: %s", person->own ? "the own character" : "someone", why.c_str());
    person->refused = why;
    return false;
  }
  for (int i = 0; i < 3; ++i) {
    if (at.latest.of(i).bones.empty()) at.latest.of(i).bones.resize(kBodyMostBones);
  }
  auto target = at.target.Spare();
  if (!target) target = std::make_unique<Target>();
  target->skeleton = rig->skeleton;
  target->serial = person->serial = ++g_serial;
  target->groups = rig->groups;
  target->counts = rig->counts;
  target->bones = rig->bones();
  at.changed = false;
  at.target.Show(std::move(target));
  at.skeleton.store(rig->skeleton, std::memory_order_release);
  person->rig = std::move(rig);
  person->without = 0;
  return true;
}

// Null when too many wait already.
std::unique_ptr<Job> NewJob() {
  std::lock_guard<std::mutex> lock(g_queue_lock);
  if (g_queue.size() >= kMostWaiting) return nullptr;
  if (g_spare.empty()) return std::make_unique<Job>();
  std::unique_ptr<Job> job = std::move(g_spare.back());
  g_spare.pop_back();
  return job;
}

void Queue(std::unique_ptr<Job> job) {
  std::lock_guard<std::mutex> lock(g_queue_lock);
  if (g_closing) return;
  if (!g_thread) g_thread = new std::thread(Work);
  g_queue.push_back(std::move(job));
  g_wake.notify_one();
}

// Those who died, and since when each has lain where it is.
struct Lies {
  natives::Entity ped;
  float at[3] = {};
  double since = 0;
};
std::vector<Lies> g_lies;

// How far somebody is for a place (core/body_follow.h). One who falls is nearer than others, for how they fell is not made
// again; one who has died and come to rest gives the place to another: their last pose holds.
float DistanceOf(const Seen& seen, double now) {
  constexpr float kFallsNearer = 0.25f, kLiesWithin = 0.05f;   // metres
  constexpr double kLiesFor = 2.0;                             // seconds
  const float distance = DistanceToFollow(seen.seated, seen.with, seen.distance);
  if (seen.own || seen.with || distance < 0 || !(seen.dead || seen.limp)) return distance;
  if (seen.dead) {
    auto lies = std::find_if(g_lies.begin(), g_lies.end(), [&](const Lies& one) { return one.ped == seen.ped; });
    if (lies == g_lies.end()) lies = g_lies.insert(lies, Lies{seen.ped, {seen.place[0], seen.place[1], seen.place[2]}, now});
    if (std::hypot(lies->at[0] - seen.place[0], lies->at[1] - seen.place[1], lies->at[2] - seen.place[2]) > kLiesWithin) {
      std::memcpy(lies->at, seen.place, sizeof lies->at);
      lies->since = now;
    }
    if (now - lies->since > kLiesFor) return -1;
  }
  return distance * kFallsNearer;
}

void Sample(Person* person, bool limp, bool dead) {
  const Raw* raw = g_places[static_cast<size_t>(person->place)].latest.Take();
  const At* at = nullptr;
  if (raw && raw->serial == person->serial) {
    person->without = 0;
    // A pose belongs to the tick of the frame it was made in: the game may make it before its scripts run or after them.
    for (const At& tick : person->ticks) {
      if (raw->frame == 0 || tick.frame == raw->frame) at = &tick;
    }
    if (!at) ++g_not_new;
    else if (at == &person->ticks.back()) ++g_same_frame;
    else ++g_frame_before;
  } else {
    raw = nullptr;
    ++person->without;
  }
  const bool off_the_skeleton = limp || ((person->played || dead) && person->without > kOwnWithout);
  if (off_the_skeleton) at = &person->ticks.back();
  if (!at || at->seconds < 0 || (person->last >= 0 && at->seconds - person->last < (person->played || person->close ? kOwnApart : kOthersApart))) return;
  std::unique_ptr<Job> job = NewJob();
  if (!job) {
    ++g_dropped;
    return;
  }
  job->posed = off_the_skeleton;
  if (off_the_skeleton) {
    if (!body_rig::Posed(*person->rig, &job->bones)) return;
    ++g_from_skeleton;
  } else {
    job->raw.assign(raw->bones.begin(), raw->bones.begin() + static_cast<std::ptrdiff_t>(person->rig->bones()));
  }
  job->person = person;
  job->rig = person->rig;
  job->at = *at;
  person->last = at->seconds;
  Queue(std::move(job));
}

// What somebody has in their hands. A weapon on foot is the gun's record (core/gunplay.h), not one of these; in a vehicle
// nothing else has it. What the game counts as a weapon and is none, like a phone, is a thing.
void LookAtHands(Person* person) {
  person->hands_at = g_now;
  ++g_hand_looks;
  std::vector<HeldThing> things;
  const bool seated = !person->ticks.empty() && person->ticks.back().seated;
  const uint32_t weapon = game::CarriedWeapon(person->ped);
  if (weapon != 0 && weapon != kUnarmedWeapon && arms::KindOf(weapon)) {
    if (seated) things.emplace_back().weapon = weapon;
  } else {
    int elsewhere = 0, on = -1;
    if (!held_objects::In(*person->rig, &things, &elsewhere, &on)) {
      ++g_hands_unread;
      return;
    }
    if (elsewhere > 0 && std::exchange(person->fastened_on, on) != on && g_elsewhere_said < 20) {
      ++g_elsewhere_said;
      log::Line("body capture: person %d has %d things on other bones than a hand's, one on %d", person->place, elsewhere, on);
    }
  }
  person->held.Add(g_now, things);
}

// The own character's often, and the others' in turn: one look a tick, for each goes through all the game's objects.
void LookAtSomeHands() {
  Person* own = nullptr;
  Person* next = nullptr;
  for (const auto& person : g_people) {
    if (person->place < 0 || !person->rig || person->unseen > 0) continue;
    if (person->place == 0) own = person.get();
    else if (!next || person->hands_at < next->hands_at) next = person.get();
  }
  if (own && g_own_hands_at >= 0 && g_now - g_own_hands_at < kHandsApart) own = nullptr;
  if (next && g_other_hands_at >= 0 && g_now - g_other_hands_at < kHandsApart) next = nullptr;
  if (!own && !next) return;
  const bool turn_of_own = own && (!next || !g_own_hands_last);
  (turn_of_own ? g_own_hands_at : g_other_hands_at) = g_now;
  g_own_hands_last = turn_of_own;
  LookAtHands(turn_of_own ? own : next);
}

}  // namespace

int Captured::TrackOf(const natives::Entity& ped) const {
  for (const Of& one : of) {
    if (one.ped == ped) return one.track;
  }
  return -1;
}

void AtThePose(uintptr_t skeleton, const float* frame, const BoneChannels* channels) {
  if (!g_taking.load(std::memory_order_acquire) || !frame || !channels) return;
  for (Place& place : g_places) {
    if (place.skeleton.load(std::memory_order_relaxed) != skeleton) continue;
    Shown<Target>::Look look(&place.target);
    const Target* target = look.get();
    if (!target || target->skeleton != skeleton) continue;
    Raw* raw = place.latest.Begin();
    if (!raw) return;
    const int taken = Take(skeleton, *target, frame, channels, raw->bones.data());
    raw->serial = target->serial;
    raw->frame = game_clock::FramesNow();
    place.latest.End(taken > 0);
    if (taken == 0) {
      place.changed.store(true, std::memory_order_relaxed);
      g_changed.fetch_add(1, std::memory_order_relaxed);
    }
    if (taken < 0) {
      g_faulted = true;
      g_taking = false;
    }
    return;
  }
}

void Begin() {
  End();
  std::lock_guard<std::mutex> lock(g_mutex);
  g_people.clear();
  g_lies.clear();
  g_on = true;
  g_off = g_full = false;
  g_why.clear();
  g_zero = g_full_at = -1;
  g_limit = MostBytes();
  g_not_new = g_dropped = g_from_skeleton = g_same_frame = g_frame_before = 0;
  g_samples = g_bytes = g_changed = 0;
  g_tracks = 0;
  g_given_up = 0;
  g_own_hands_at = g_other_hands_at = -1;
  g_own_hands_last = false;
  g_hand_looks = g_hands_unread = 0;
  g_elsewhere_said = 0;
  for (auto& slide : g_slide) slide = -1.0f;
}

void Tick(double now, const std::vector<Seen>& people) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_on || g_off) return;
  if (g_zero < 0) {
    g_zero = now;
    if (!g_allowed || switched_off::Is(SwitchedPart::BodyCapture)) g_why = "it is switched off";
    else if (g_faulted) g_why = "it reached memory it could not read, and is off until the game starts again";
    else if (poser::HookIn(&g_why)) g_why.clear();
    g_off = !g_why.empty();
    log::Off(health::part::kMovement, g_why);
    if (g_off) {
      log::Line("movement: not taken: %s", g_why.c_str());
      return;
    }
    g_taking = true;
  }
  g_now = now - g_zero;
  if (g_faulted) {
    g_off = true;
    g_why = "it reached memory it could not read, and is off until the game starts again";
    log::Off(health::part::kMovement, g_why);
    log::Line("movement: not taken from here on: %s", g_why.c_str());
  } else if (std::string why; !g_full && !people.empty() && !poser::HookIn(&why)) {
    g_off = true;   // another mod may take the hook out at any moment
    g_why = std::move(why);
    log::Off(health::part::kMovement, g_why);
    log::Line("movement: not taken from here on: %s", g_why.c_str());
  }
  if (!g_full && g_bytes.load() >= g_limit) {
    g_full = true;
    g_full_at = g_now;
    log::Line("movement: %llu MB are taken, as many as there is room for: the rest of the recording is walked", static_cast<unsigned long long>(g_limit >> 20));
  }
  if (g_off || g_full) {
    g_taking = false;
    for (const auto& person : g_people) Leave(person.get());
    return;
  }
  for (const auto& person : g_people) ++person->unseen;
  // Who can be followed, and who already is.
  std::vector<const Seen*> others;
  std::vector<float> distance;
  std::vector<int> has;
  const Seen* own = nullptr;
  const auto find = [&](const Seen& seen) {
    const auto at = std::find_if(g_people.begin(), g_people.end(), [&](const auto& one) { return one->ped == seen.ped; });
    return at == g_people.end() ? nullptr : at->get();
  };
  for (const Seen& seen : people) {
    if (seen.own) {
      own = &seen;
      continue;
    }
    const Person* person = find(seen);
    others.push_back(&seen);
    distance.push_back(DistanceOf(seen, now));
    has.push_back(person && person->place > 0 ? person->place - 1 : -1);
  }
  const std::vector<int> places = PlacesOfTheNearest(distance, has, static_cast<int>(kMostOthers));
  const auto follow = [&](const Seen& seen, int place) {
    Person* person = find(seen);
    if (!person) {
      if (place < 0 || !RoomForOneMore()) return;
      auto made = std::make_unique<Person>();
      made->ped = seen.ped;
      made->own = seen.own;
      made->track.model = seen.model;
      made->writer = std::make_unique<BodyWriter>(&made->track);
      g_people.push_back(std::move(made));
      person = g_people.back().get();
    }
    person->unseen = 0;
    person->feet_below = seen.feet_below;
    person->played = seen.own;
    person->close = person->close || seen.close;
    person->cast = person->cast || seen.own || seen.with || seen.matters;
    if (person->place != place) {
      Leave(person);
      person->place = place;
    }
    At at;
    at.frame = game_clock::FramesAtTick();
    at.seconds = g_now;
    std::memcpy(at.place, seen.place, sizeof at.place);
    at.heading = seen.heading;
    at.seated = seen.seated;
    person->ticks.push_back(at);
    if (person->ticks.size() > 4) person->ticks.pop_front();
  };
  // Those who lose their places first, for others get them: also one who is gone, whose place is free already.
  for (const auto& person : g_people) {
    const auto has_it = person->place > 0 ? std::find(places.begin(), places.end(), person->place - 1) : places.end();
    if (has_it != places.end() && !(others[static_cast<size_t>(has_it - places.begin())]->ped == person->ped)) Leave(person.get());
  }
  for (size_t i = 0; i < others.size(); ++i) {
    if (Person* person = find(*others[i]); person && person->place != places[i] + 1) Leave(person);
  }
  for (const auto& person : g_people) {
    if (person->place >= 0 && person->unseen > kGone) Leave(person.get());
  }
  if (own) {
    // The person may have become another character: one place, whoever has it.
    for (const auto& person : g_people) {
      if (person->place == 0 && !(person->ped == own->ped)) Leave(person.get());
    }
    follow(*own, 0);
  }
  for (size_t i = 0; i < others.size(); ++i) follow(*others[i], places[i] < 0 ? -1 : places[i] + 1);
  size_t read = 0;
  for (const auto& person : g_people) {
    if (person->place < 0 || person->unseen > 0) continue;
    Place& place = g_places[static_cast<size_t>(person->place)];
    if (!person->rig || place.changed.load() || person->without > kReadAgain || !body_rig::Still(*person->rig)) {
      if (person->rig) person->rig.reset();
      if (read >= kReadAtOnce) continue;
      ++read;
      if (!Watch(person.get())) continue;
    }
    const auto seen = std::find_if(people.begin(), people.end(), [&](const Seen& one) { return one.ped == person->ped; });
    Sample(person.get(), seen != people.end() && seen->limp, seen != people.end() && seen->dead);
  }
  LookAtSomeHands();
  for (Place& place : g_places) {
    if (place.target.old() > 2) place.target.Settle();
  }
}

Captured End() {
  Captured out;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_on) return out;
  g_on = false;
  g_taking = false;
  for (const auto& person : g_people) Leave(person.get());
  {
    std::unique_lock<std::mutex> queue(g_queue_lock);
    g_done.wait(queue, [] { return g_queue.empty() && !g_working; });
    g_spare.clear();
  }
  out.zero = g_zero;
  auto file = std::make_shared<BodyFile>();
  size_t samples = 0, held = 0, holding = 0;
  std::vector<TrackWorth> worth;
  for (const auto& person : g_people) {
    person->writer->Finish();
    worth.push_back({person->cast, true, person->track.seen.empty() ? 0 : person->writer->samples()});
  }
  const std::vector<size_t> kept = TracksToKeep(worth, kBodyMostTracks);
  if (const auto with = static_cast<size_t>(std::count_if(worth.begin(), worth.end(), [](const TrackWorth& one) { return one.samples > 0; })) + g_given_up;
      with > kept.size()) {
    log::Line("movement: %zu people had some, the film keeps that of %zu: the others walk", with, kept.size());
  }
  for (const size_t at : kept) {
    const auto& person = g_people[at];
    person->track.feet_below = person->feet_below;
    if (!person->track.empty()) person->track.held = person->held.Spans(person->track.first(), person->track.last());
    held += person->track.held.size();
    holding += person->track.held.empty() ? 0 : 1;
    out.of.push_back({person->ped, static_cast<int>(file->tracks.size())});
    if (person->own && out.own < 0) out.own = out.of.back().track;
    file->tracks.push_back(std::move(person->track));
    samples += person->writer->samples();
  }
  g_tracks = file->tracks.size();
  out.why = g_why;
  out.until = g_full_at;
  if (g_tracks) {
    g_bytes = file->bytes();
    out.file = std::move(file);
  } else if (out.why.empty()) {
    out.why = "the game showed no pose of anybody";
    log::Line("movement: not taken: %s", out.why.c_str());
  }
  log::Line("movement: %zu tracks, %zu samples, %.1f MB in %.1f s; %llu read off the skeleton, %llu dropped, %llu of no tick; %llu of the tick's frame, %llu of the one before",
            g_tracks, samples, static_cast<double>(g_bytes.load()) / (1 << 20), g_now, static_cast<unsigned long long>(g_from_skeleton),
            static_cast<unsigned long long>(g_dropped), static_cast<unsigned long long>(g_not_new), static_cast<unsigned long long>(g_same_frame),
            static_cast<unsigned long long>(g_frame_before));
  log::Line("movement: %zu things in the hands of %zu people; %llu looks, %llu of them could not tell", held, holding,
            static_cast<unsigned long long>(g_hand_looks), static_cast<unsigned long long>(g_hands_unread));
  if (g_slide[1].load() >= 0) {
    log::Line("movement: the standing foot slides %.2f, %.2f and %.2f m/s with the poses taken for a tick later, as they are and a tick earlier",
              g_slide[0].load(), g_slide[1].load(), g_slide[2].load());
  }
  g_people.clear();
  return out;
}

State Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  State state;
  state.on = g_on && !g_off;
  state.allowed = g_allowed && !switched_off::Is(SwitchedPart::BodyCapture);
  state.why = g_why;
  for (const auto& person : g_people) state.people += person->rig ? 1 : 0;
  state.tracks = g_on ? g_people.size() : g_tracks;
  state.samples = g_samples;
  state.from_skeleton = g_from_skeleton;
  state.not_new = g_not_new;
  state.dropped = g_dropped;
  state.changed = g_changed;
  state.same_frame = g_same_frame;
  state.frame_before = g_frame_before;
  state.bytes = g_bytes;
  state.limit = g_limit;
  state.full = g_full;
  if (state.on && !g_full && g_now > 5 && state.bytes > 0 && state.limit > state.bytes) {
    state.seconds_left = static_cast<double>(state.limit - state.bytes) / (static_cast<double>(state.bytes) / g_now);
  }
  for (int i = 0; i < 3; ++i) state.slide[i] = g_slide[i];
  return state;
}

std::string Note() {
  const State state = Get();
  if (!state.on && !state.why.empty()) return "Body movement is not recorded: " + state.why;
  if (state.full) return "No room left for body movement: walked again from here";
  if (!state.on || state.seconds_left < 0 || state.seconds_left > kSaidBefore) return {};
  char text[64];
  std::snprintf(text, sizeof text, "Body movement: about %.0f s left", std::ceil(state.seconds_left / 10) * 10);
  return text;
}

void Allow(bool on) { g_allowed = on; }

void Shutdown() {
  End();
  {
    std::lock_guard<std::mutex> lock(g_queue_lock);
    g_closing = true;
  }
  g_wake.notify_all();
  if (!g_thread) return;
  g_thread->join();
  delete std::exchange(g_thread, nullptr);
}

}  // namespace gta6d::body_capture
