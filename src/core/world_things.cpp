#include "core/world_things.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <climits>
#include <cmath>
#include <iterator>
#include <tuple>
#include <unordered_set>
#include <utility>

#include "core/ride.h"
#include "core/scenery_watch.h"
#include "core/take_marks.h"

namespace gta6d {
namespace {

using Sample = RecordedThing::Sample;

constexpr double kDegree = 3.14159265358979323846 / 180;
constexpr float kVehicleMoves = 0.5f;      // metres a second
constexpr double kNumberGoes = 0.5;        // seconds after which a number not seen again is no longer the thing's
constexpr float kLedWithin = 0.002f, kLedTurnedWithin = 0.1f;     // metres and degrees: nearer than that it is not told again
constexpr float kStandsWithin = 0.05f, kStandsTurnedWithin = 3.0f;
constexpr double kJustThere = 0.25;        // seconds after a move, in which a thing has its turn yet
constexpr int kHeldAgainTicks = 30;        // one that is not frozen any more is told so again
constexpr double kRefusedFor = 5;          // seconds
// Each time what lies between two keys is left out, a thing may be off by half of what it lies still within: once as it is recorded
// and once as it comes into whole frames. For each of the three axes, and of the four parts of a turn.
constexpr double kThinnedAt = kThingRests / 2 / 1.7320508, kThinnedTurn = kThingRestsTurned / 2 * kDegree / 2 / 2;

bool Within(const ThingPose& a, const ThingPose& b, float metres, float degrees) {
  double square = 0, same = 0, other = 0;
  for (int k = 0; k < 3; ++k) square += (static_cast<double>(a.at[k]) - b.at[k]) * (static_cast<double>(a.at[k]) - b.at[k]);
  if (!(square <= static_cast<double>(metres) * metres)) return false;
  for (int k = 0; k < 4; ++k) {
    same += (static_cast<double>(a.turn[k]) - b.turn[k]) * (static_cast<double>(a.turn[k]) - b.turn[k]);
    other += (static_cast<double>(a.turn[k]) + b.turn[k]) * (static_cast<double>(a.turn[k]) + b.turn[k]);
  }
  const double chord = degrees * kDegree / 2;   // of two turns so little apart
  return std::min(same, other) <= chord * chord;
}

void MakeWhole(float turn[4]) {
  const double size = std::sqrt(static_cast<double>(turn[0]) * turn[0] + static_cast<double>(turn[1]) * turn[1] +
                                static_cast<double>(turn[2]) * turn[2] + static_cast<double>(turn[3]) * turn[3]);
  if (!(size > 1e-3)) {
    turn[0] = turn[1] = turn[2] = 0;
    turn[3] = 1;
    return;
  }
  for (int k = 0; k < 4; ++k) turn[k] = static_cast<float>(turn[k] / size);
}

float Toward(const float a[4], const float b[4]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0 ? -1.0f : 1.0f; }

ThingPose Between(const ThingPose& a, const ThingPose& b, double share) {
  ThingPose out;
  const float way = Toward(a.turn, b.turn);
  for (int k = 0; k < 3; ++k) out.at[k] = static_cast<float>(a.at[k] + (static_cast<double>(b.at[k]) - a.at[k]) * share);
  for (int k = 0; k < 4; ++k) out.turn[k] = static_cast<float>(a.turn[k] + (static_cast<double>(b.turn[k]) * way - a.turn[k]) * share);
  MakeWhole(out.turn);
  return out;
}

double TimeOf(const Sample& sample) { return sample.seconds; }
double TimeOf(const WorldThingKey& key) { return key.frame; }
// Between two keys on the way from the one to the other, before the first as at the first, after the last as at the last.
template <typename Key>
ThingPose PoseAt(const std::vector<Key>& keys, double at) {
  const auto after = std::upper_bound(keys.begin(), keys.end(), at, [](double time, const Key& key) { return time < TimeOf(key); });
  if (after == keys.begin() || after == keys.end()) {
    ThingPose pose = after == keys.begin() ? keys.front().pose : keys.back().pose;
    MakeWhole(pose.turn);
    return pose;
  }
  const Key& a = *(after - 1);
  return Between(a.pose, after->pose, (at - TimeOf(a)) / (TimeOf(*after) - TimeOf(a)));
}

// Whether it is hidden or taken away at that time: as the last key before it says, and before the first as that one does.
template <typename Key>
bool GoneAt(const std::vector<Key>& keys, double at) {
  const auto after = std::upper_bound(keys.begin(), keys.end(), at + 1e-6, [](double time, const Key& key) { return time < TimeOf(key); });
  return !keys.empty() && (after == keys.begin() ? keys.front() : *(after - 1)).gone;
}

bool Sound(const ThingPose& pose) {
  double size = 0;
  for (const float at : pose.at) {
    if (!(std::fabs(at) < 1e6f)) return false;
  }
  for (const float part : pose.turn) size += static_cast<double>(part) * part;
  return std::fabs(size - 1) < 0.01;
}
// One of the map that a table and a recording can tell from the others.
bool HasAName(const WorldThingLook& thing) { return thing.of_the_map && thing.number != 0 && thing.id != 0 && Sound(thing.pose); }

float Apart(const float a[3], const float b[3]) {
  const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
  return std::sqrt(x * x + y * y + z * z);
}

}  // namespace

ThingPose PoseOfAxes(const float at[3], const float axes[9]) {
  ThingPose pose;
  std::copy_n(at, 3, pose.at);
  double m[9];
  for (int row = 0; row < 3; ++row) {
    const double size = std::sqrt(static_cast<double>(axes[row * 3]) * axes[row * 3] + static_cast<double>(axes[row * 3 + 1]) * axes[row * 3 + 1] +
                                  static_cast<double>(axes[row * 3 + 2]) * axes[row * 3 + 2]);
    if (!(size > 1e-6)) return pose;
    for (int k = 0; k < 3; ++k) m[row * 3 + k] = axes[row * 3 + k] / size;
  }
  // From the largest of the four, for the others are divided by it.
  const double w = 1 + m[0] + m[4] + m[8], x = 1 + m[0] - m[4] - m[8], y = 1 - m[0] + m[4] - m[8], z = 1 - m[0] - m[4] + m[8];
  std::array<double, 4> turn;
  if (w >= x && w >= y && w >= z) turn = {m[5] - m[7], m[6] - m[2], m[1] - m[3], w};
  else if (x >= y && x >= z) turn = {x, m[1] + m[3], m[2] + m[6], m[5] - m[7]};
  else if (y >= z) turn = {m[1] + m[3], y, m[5] + m[7], m[6] - m[2]};
  else turn = {m[2] + m[6], m[5] + m[7], z, m[1] - m[3]};
  const double size = std::sqrt(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2] + turn[3] * turn[3]);
  for (size_t k = 0; k < 4; ++k) pose.turn[k] = static_cast<float>(turn[k] / size);
  return pose;
}

void AxesOfTurn(const float turn[4], float axes[9]) {
  const double x = turn[0], y = turn[1], z = turn[2], w = turn[3];
  const double m[9] = {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y), 2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x),
                       2 * (x * z + w * y),     2 * (y * z - w * x), 1 - 2 * (x * x + y * y)};
  for (int k = 0; k < 9; ++k) axes[k] = static_cast<float>(m[k]);
}

void NativeTurnOf(const float turn[4], float out[3]) {
  float axes[9];
  AxesOfTurn(turn, axes);
  out[0] = std::atan2(axes[5], std::hypot(axes[3], axes[4]));
  if (std::hypot(axes[3], axes[4]) > 1e-4f) {
    out[1] = std::atan2(-axes[2], axes[8]);
    out[2] = std::atan2(-axes[3], axes[4]);
  } else {   // its front straight up or down: a lean is a heading then, and its right says which
    out[1] = 0;
    out[2] = std::atan2(axes[1], axes[0]);
  }
}

float ThingsApart(const ThingPose& a, const ThingPose& b) { return Apart(a.at, b.at); }

float ThingsTurned(const ThingPose& a, const ThingPose& b) {
  const float way = Toward(a.turn, b.turn);
  double square = 0;
  for (int k = 0; k < 4; ++k) square += (static_cast<double>(a.turn[k]) - b.turn[k] * way) * (static_cast<double>(a.turn[k]) - b.turn[k] * way);
  return static_cast<float>(4 * std::asin(std::min(1.0, std::sqrt(square) / 2)) / kDegree);
}

bool MayBeLed(const WorldThingLook& thing) {
  return thing.of_the_map && thing.id != 0 && !thing.broken && !thing.part && !thing.fastened && !thing.jointed && !thing.ours && !thing.somebodys;
}

// --- which it is ---

void ThingTable::Look(double seconds, const std::vector<WorldThingLook>& all) {
  ++look_;
  looked_ = seconds;
  there_.clear();
  for (const WorldThingLook& thing : all) {
    if (!HasAName(thing)) continue;
    const uint32_t place = thing.number & kPlace;
    if (place >= spots_.size()) spots_.resize(place + 1024);
    Spot& spot = spots_[place];
    const bool another = spot.number != thing.number || spot.id != thing.id;
    if (another || spot.look + 1 != look_) spot.came = look_;
    if (another) {
      if (homes_.size() >= kMostHomes) homes_.clear();   // an evening's drive through the whole map: those there are begin anew
      spot.number = thing.number;
      spot.id = thing.id;
      spot.home = homes_.try_emplace(thing.id, thing.pose).first->second;
    }
    spot.model = thing.model;
    spot.look = look_;
    there_.push_back(place);
  }
}

bool ThingTable::Has(uint32_t number, uint64_t id) const {
  const uint32_t place = number & kPlace;
  return place < spots_.size() && spots_[place].number == number && spots_[place].id == id && spots_[place].look == look_ && look_ > 0;
}

const ThingPose* ThingTable::HomeOf(uint64_t id) const {
  const auto home = homes_.find(id);
  return home == homes_.end() ? nullptr : &home->second;
}

std::vector<uint64_t> ThingTable::ModelsSince(uint64_t look) const {
  std::vector<uint64_t> models;
  for (const uint32_t place : there_) {
    if (spots_[place].came > look) models.push_back(spots_[place].model);
  }
  std::sort(models.begin(), models.end());
  models.erase(std::unique(models.begin(), models.end()), models.end());
  return models;
}

std::vector<std::vector<ThingTable::Found>> ThingTable::Find(const std::vector<ThingName>& names, ThingsNamedBy by) const {
  std::vector<std::vector<Found>> found(names.size());
  if (names.empty()) return found;
  std::vector<std::pair<uint64_t, size_t>> by_model;
  std::bitset<1u << 16> asked;   // by the last bits of the model: most of what is there is of none that is asked for
  for (size_t i = 0; i < names.size(); ++i) {
    by_model.emplace_back(names[i].model, i);
    asked.set(names[i].model & 0xFFFF);
  }
  std::sort(by_model.begin(), by_model.end());
  struct Seen {
    bool at_home = false, another = false;   // the one with the number is where it was at first; one with another is
  };
  std::vector<Seen> seen(names.size());
  for (const uint32_t place : there_) {
    const Spot& spot = spots_[place];
    if (!asked.test(spot.model & 0xFFFF)) continue;
    for (auto at = std::lower_bound(by_model.begin(), by_model.end(), std::pair<uint64_t, size_t>{spot.model, 0});
         at != by_model.end() && at->first == spot.model; ++at) {
      const ThingName& name = names[at->second];
      const bool same = spot.id == name.id, home = Within(spot.home, name.home, kThingAtHome, kThingTurnedHome);
      std::vector<Found>& its = found[at->second];
      if (by == ThingsNamedBy::Number) {
        if (same) its.push_back({spot.number, spot.id});
        (same ? seen[at->second].at_home : seen[at->second].another) |= home;
      } else if (home) {
        seen[at->second].another |= !its.empty() && its.front().id != spot.id;
        its.push_back({spot.number, spot.id});
      }
    }
  }
  for (size_t i = 0; i < names.size(); ++i) {
    if (seen[i].another && !seen[i].at_home) found[i].clear();
  }
  return found;
}

// --- recording ---

namespace {

constexpr double kUntilMissed = 1 / 60.0;   // seconds after the last look that had it, one is missed

// So near to one that what happens to it may be its doing.
bool NearEnough(const ThingPasser& one, const float at[3]) {
  return Apart(one.at, at) <= (one.blast ? kThingsNearBlasts : one.vehicle ? kThingsNearCars : kThingsNearPeople);
}

void Slopes(const Sample& from, const Sample& to, double slopes[7]) {
  const double seconds = to.seconds - from.seconds;
  const float way = Toward(from.pose.turn, to.pose.turn);
  for (int k = 0; k < 3; ++k) slopes[k] = (static_cast<double>(to.pose.at[k]) - from.pose.at[k]) / seconds;
  for (int k = 0; k < 4; ++k) slopes[3 + k] = (static_cast<double>(to.pose.turn[k]) * way - from.pose.turn[k]) / seconds;
}

}  // namespace

void ThingThinner::Push(const Sample& sample, std::vector<Sample>* keys) {
  if (!begun_) {
    begun_ = true;
    from_ = sample;
    keys->push_back(sample);
    return;
  }
  if (!(sample.seconds > (open_ ? last_ : from_).seconds)) return;
  if (sample.gone != (open_ ? last_ : from_).gone) {   // it is hidden from here on, or there again
    if (open_) keys->push_back(last_);
    keys->push_back(sample);
    from_ = sample;
    open_ = false;
    return;
  }
  double slopes[7];
  Slopes(from_, sample, slopes);
  bool straight = true;
  for (int k = 0; open_ && k < 7; ++k) straight = straight && slopes[k] >= low_[k] && slopes[k] <= high_[k];
  if (!straight) {
    keys->push_back(last_);
    from_ = last_;
    open_ = false;
    Slopes(from_, sample, slopes);
  }
  for (int k = 0; k < 7; ++k) {
    const double off = (k < 3 ? kThinnedAt : kThinnedTurn) / (sample.seconds - from_.seconds);
    low_[k] = open_ ? std::max(low_[k], slopes[k] - off) : slopes[k] - off;
    high_[k] = open_ ? std::min(high_[k], slopes[k] + off) : slopes[k] + off;
  }
  last_ = sample;
  open_ = true;
}

void ThingThinner::End(std::vector<Sample>* keys) {
  if (open_) keys->push_back(last_);
  *this = ThingThinner{};
}

WorldThingLog::Spot* WorldThingLog::SpotOf(double seconds, const WorldThingLook& look) {
  const uint32_t place = look.number & kPlace;
  if (place >= spots_.size()) spots_.resize(place + 1024);
  Spot& spot = spots_[place];
  const bool came = spot.number != look.number || spot.id != look.id;
  if (came) {
    spot = Spot{};
    spot.number = look.number;
    spot.id = look.id;
    spot.model = look.model;
    spot.rest = look.pose;
    spot.seconds = seconds;
  }
  if (!came && !spot.twin) return &spot;
  spot.twin = false;
  const auto had = by_id_.find(look.id);
  if (had == by_id_.end()) return &spot;
  Track& track = tracks_[static_cast<size_t>(had->second)];
  if (track.number != look.number) {
    // It came back under another number, or there are two of them: the one that was first is followed.
    const Spot& first = spots_[track.number & kPlace];
    spot.twin = first.number == track.number && first.id == look.id && seconds - first.seconds < kNumberGoes;
    if (spot.twin) return &spot;
    track.number = look.number;
  }
  spot.track = had->second;
  spot.out = track.over;
  spot.seconds = track.last.seconds;
  return &spot;
}

WorldThingLog::Track* WorldThingLog::TrackOf(Spot* spot, const WorldThingLook& look) {
  if (spot->track >= 0) return &tracks_[static_cast<size_t>(spot->track)];
  if (by_id_.count(look.id) != 0) {
    spot->twin = true;
    return nullptr;
  }
  spot->track = static_cast<int>(tracks_.size());
  return NewTrack(look.id, look.model, look.number, spot->rest);
}

WorldThingLog::Track* WorldThingLog::NewTrack(uint64_t id, uint64_t model, uint32_t number, const ThingPose& rest) {
  by_id_[id] = static_cast<int>(tracks_.size());
  Track& track = tracks_.emplace_back();
  track.id = id;
  track.model = model;
  track.number = number;
  track.home = track.known = track.rest = rest;
  return &track;
}

void WorldThingLog::Follow(double seconds, const WorldThingLook& look) {
  Spot* spot = SpotOf(seconds, look);
  if (spot->out || spot->twin || spot->paused || !(seconds > spot->seconds)) return;
  const double before = std::exchange(spot->seconds, seconds);
  Track* track = spot->track < 0 ? nullptr : &tracks_[static_cast<size_t>(spot->track)];
  if (!track || !track->under_way) {
    if (Within(track ? track->rest : spot->rest, look.pose, kThingRests, kThingRestsTurned)) {
      if (track) track->last.seconds = seconds;
      return;
    }
    track = TrackOf(spot, look);
    if (!track) return;
    if (track->model == 0) track->model = look.model;
    track->under_way = true;   // from the last look at which it lay still
    track->last = track->quiet = {before, track->rest};
    track->thinner = ThingThinner{};
    track->thinner.Push(track->last, &track->part);
  }
  Goes(spot, track, {seconds, look.pose});
}

void WorldThingLog::Goes(Spot* spot, Track* track, const Sample& now) {
  // A look adds two keys at the most, and its last one is yet to come.
  if (track->counts && (track->keys.size() + track->part.size() + 3 > kMostKeys || keys_ + 2 > kMostKeysInAll)) {
    Rests(track);
    track->over = spot->out = true;
    ++left_out_.keys;
    return;
  }
  const size_t had = track->part.size();
  if (now.seconds - track->last.seconds > kUnseenFor) track->thinner.Push({now.seconds - kMovesIn, track->last.pose}, &track->part);
  track->thinner.Push(now, &track->part);
  if (!Within(track->quiet.pose, now.pose, kThingRests, kThingRestsTurned)) track->quiet = now;
  track->last = now;
  if (track->counts) {
    keys_ += track->part.size() - had;
  } else if (!Within(track->known, now.pose, kThingMoved, kThingTurned)) {
    const size_t more = track->part.size() + 1;
    const bool room = keys_ + more <= kMostKeysInAll && track->keys.size() + more <= kMostKeys;
    if (!room || (!track->moved && moving_ >= kMostMoving + (spot->blown ? kMostBlown : 0))) {
      ++(track->moved ? left_out_.keys : left_out_.moving);
      Forget(track);
      track->over = spot->out = true;
      return;
    }
    track->counts = true;
    keys_ += more;
    if (!std::exchange(track->moved, true)) {
      ++moving_;
      if (track->stood) --standing_;
    }
  } else if (track->part.size() > kMostUnsure) {
    Forget(track);
    track->rest = now.pose;
    return;
  }
  if (now.seconds - track->quiet.seconds >= kThingRestsFor) Rests(track);
}

// A move is over, and the thing lies where it is.
void WorldThingLog::Rests(Track* track) {
  const ThingPose rest = track->last.pose;
  if (track->counts) {
    const size_t had = track->part.size();
    track->thinner.End(&track->part);
    const bool joins = !track->keys.empty() && !(track->part.front().seconds > track->keys.back().seconds);   // the same moment
    track->keys.insert(track->keys.end(), track->part.begin() + (joins ? 1 : 0), track->part.end());
    keys_ += track->part.size() - (joins ? 1 : 0);
    keys_ -= had + 1;
    track->known = rest;
  }
  track->part.clear();
  track->thinner = ThingThinner{};
  track->counts = track->under_way = false;
  track->rest = rest;
}

// The move under way is none of the recording's.
void WorldThingLog::Forget(Track* track) {
  if (track->counts) {
    keys_ -= track->part.size() + 1;
    if (track->keys.empty()) {
      track->moved = false;
      --moving_;
      if (track->stood) ++standing_;
    }
  }
  track->part.clear();
  track->thinner = ThingThinner{};
  track->counts = track->under_way = false;
}

// It broke, somebody picked it up, or a closer look says that it is none of those that are followed: then nothing is kept of it.
void WorldThingLog::Over(double seconds, const WorldThingLook& look) {
  Spot* spot = SpotOf(seconds, look);
  if (spot->out || spot->twin) return;
  spot->out = true;
  if (spot->track < 0) return;
  Track& track = tracks_[static_cast<size_t>(spot->track)];
  const bool never = look.part || look.jointed || look.ours;
  track.over = true;
  if (track.under_way) {
    // What it did right before it broke came of what broke it, and the film does that itself.
    if (never || !track.counts || track.last.seconds - track.part.front().seconds < kBreaksWithin) Forget(&track);
    else Rests(&track);
  }
  if (never) {
    if (track.moved) {
      keys_ -= track.keys.size();
      --moving_;
    } else if (track.stood) {
      --standing_;
    }
    track.keys.clear();
    track.moved = track.stood = false;
  }
  track.ends = !track.keys.empty() && !track.gone;
}

// Fastened to somebody or something it does what they do. It is let go of for that time, and goes on from where it is free again: a
// chair that a scene had and left standing elsewhere stands there from then on.
void WorldThingLog::Pauses(double seconds, const WorldThingLook& look) {
  Spot* spot = SpotOf(seconds, look);
  if (spot->out || spot->twin) return;
  spot->paused = true;
  spot->seconds = std::max(spot->seconds, seconds);
  if (spot->track < 0) return;
  Track& track = tracks_[static_cast<size_t>(spot->track)];
  if (track.under_way) {   // as with one that broke
    if (!track.counts || track.last.seconds - track.part.front().seconds < kBreaksWithin) Forget(&track);
    else Rests(&track);
  }
  track.last.seconds = std::max(track.last.seconds, seconds);
  track.ends = !track.keys.empty() && !track.gone;
}

// Whether it is to be seen. One that was gone and is there again has a key for that, wherever it stands by now.
bool WorldThingLog::Shown(double seconds, const WorldThingLook& look) {
  Spot* spot = SpotOf(seconds, look);
  if (!look.shown) {
    if (spot->hidden < 0) spot->hidden = seconds;
    spot->seconds = std::max(spot->seconds, seconds);
    return false;
  }
  spot->shown = seconds;
  spot->hidden = -1;
  if (spot->out || spot->twin || spot->track < 0) return true;
  Track& track = tracks_[static_cast<size_t>(spot->track)];
  if (!track.gone) return true;
  Returns(&track, seconds, look.pose);
  spot->seconds = seconds;
  spot->out = track.over;
  return true;
}

// Hidden for long enough, with somebody near: it is so in the recording from the first look on that had it so. One that was never
// seen otherwise is only kept where a lead comes, as one that stands there.
void WorldThingLog::Hides(double seconds, const WorldThingLook& look, const std::vector<ThingPasser>& who) {
  Spot* spot = &spots_[look.number & kPlace];
  if (spot->out || spot->twin || spot->left_out || spot->hidden < 0 || seconds - spot->hidden < kThingGoneFor) return;
  Track* track = spot->track < 0 ? nullptr : &tracks_[static_cast<size_t>(spot->track)];
  if (track && track->gone) return;
  const double seen = track && (track->moved || track->stood) ? std::max(track->last.seconds, spot->shown) : spot->shown;
  if (std::none_of(who.begin(), who.end(), [&](const ThingPasser& one) { return !one.vehicle && (seen >= 0 || one.lead) && NearEnough(one, look.pose.at); })) return;
  if (seen < 0 && standing_ >= kMostStanding) {
    spot->left_out = true;
    ++left_out_.standing;
    return;
  }
  track = TrackOf(spot, look);
  if (!track) return;
  Vanishes(track, std::min(seen, spot->hidden), spot->hidden, spot->blown);
  spot->out = track->over;
}

// It is not to be seen from `seconds` on. `seen`: the last look that had it there, below 0 for none.
void WorldThingLog::Vanishes(Track* track, double seen, double seconds, bool blown) {
  if (track->over || track->gone) return;
  if (track->under_way) {
    if (track->counts) Rests(track);
    else Forget(track);
  }
  if (seen < 0 && track->keys.empty()) {
    track->stand = {seconds, track->rest, true};
    track->stood = track->gone = true;
    ++standing_;
    return;
  }
  const bool room = track->keys.size() + 3 <= kMostKeys && keys_ + 3 <= kMostKeysInAll;   // and for the one when it is back
  if (!room || (!track->moved && moving_ >= kMostMoving + (blown ? kMostBlown : 0))) {
    ++(track->moved || !room ? left_out_.keys : left_out_.moving);
    track->over = true;
    return;
  }
  if (!std::exchange(track->moved, true)) {
    ++moving_;
    if (track->stood) --standing_;
  }
  if (track->keys.empty()) {
    track->keys.push_back({std::min(seen, seconds - 1e-3), track->rest});
    ++keys_;
  }
  const Sample& had = track->keys.back();
  track->keys.push_back({std::max(seconds, had.seconds + 1e-3), had.pose, true});
  ++keys_;
  track->gone = true;
}

// It is there again, at `pose`.
void WorldThingLog::Returns(Track* track, double seconds, const ThingPose& pose) {
  track->gone = track->under_way = false;
  if (track->keys.empty()) {   // it was hidden for as long as anybody looked
    if (moving_ >= kMostMoving || keys_ + 2 > kMostKeysInAll) {
      ++left_out_.moving;
      track->stood = false;
      track->over = true;
      --standing_;
      return;
    }
    track->keys.push_back(track->stand);
    track->moved = true;
    ++keys_;
    ++moving_;
    --standing_;
  }
  seconds = std::max(seconds, track->keys.back().seconds + 1e-3);
  track->keys.push_back({seconds, pose});
  ++keys_;
  track->known = track->rest = pose;
  track->last = track->quiet = {seconds, pose};
}

// How one that lies there by itself stood as a lead first came near.
void WorldThingLog::Stands(double seconds, const WorldThingLook& look, const std::vector<ThingPasser>& who) {
  if (look.fixed || !look.shown || !look.body) return;
  Spot* spot = &spots_[look.number & kPlace];
  if (spot->out || spot->twin || spot->left_out) return;
  if (spot->track >= 0) {
    const Track& track = tracks_[static_cast<size_t>(spot->track)];
    if (track.moved || track.stood || track.under_way) return;
  }
  const auto comes = [&](const ThingPasser& one) { return one.lead && !one.vehicle && Apart(one.at, look.pose.at) <= kThingsNearPeople; };
  if (std::none_of(who.begin(), who.end(), comes)) return;
  if (standing_ >= kMostStanding) {
    spot->left_out = true;
    ++left_out_.standing;
    return;
  }
  Track* track = TrackOf(spot, look);
  if (!track) return;
  track->last.seconds = seconds;
  track->stood = true;
  track->stand = {seconds, look.pose};
  ++standing_;
}

// Those that are looked at closely and are to be seen.
std::vector<WorldThingLog::Missed> WorldThingLog::Watched() const {
  std::vector<Missed> watched;
  for (const uint32_t number : watched_) {
    const Spot& spot = spots_[number & kPlace];
    if (spot.number != number || spot.out || spot.twin || spot.shown < 0 || spot.hidden >= 0) continue;
    const Track* track = spot.track < 0 ? nullptr : &tracks_[static_cast<size_t>(spot.track)];
    if (track && track->gone) continue;
    watched.push_back({spot.id, spot.model, number, track ? track->rest : spot.rest, spot.shown, spot.blown});
  }
  return watched;
}

// Those that somebody was near and that are not among all there are any more: a script took them away, or has them as its own now. One
// whose place went with it only is where nobody looks: so somebody has to be near yet at a second look, and more to be left around it
// than went with it.
void WorldThingLog::Misses(const std::vector<Missed>& had, const std::vector<WorldThingLook>& all, const std::vector<ThingPasser>& who) {
  std::vector<Missed> missed = std::exchange(missed_, {});
  const size_t before = missed.size();
  missed.insert(missed.end(), had.begin(), had.end());
  if (missed.empty()) return;
  std::unordered_set<uint64_t> there;
  for (const WorldThingLook& look : all) {
    if (HasAName(look)) there.insert(look.id);
  }
  const auto is_there = [&](const Missed& one) { return there.count(one.id) != 0; };
  const auto somebody = [&](const Missed& one) {
    return std::any_of(who.begin(), who.end(), [&](const ThingPasser& near_it) { return !near_it.vehicle && NearEnough(near_it, one.rest.at); });
  };
  for (size_t i = 0; i < missed.size(); ++i) {
    const Missed& one = missed[i];
    if (is_there(one) || !somebody(one)) continue;
    if (i >= before) {
      missed_.push_back(one);
      continue;
    }
    const auto went = std::count_if(missed.begin(), missed.end(), [&](const Missed& other) {
      return !is_there(other) && Apart(other.rest.at, one.rest.at) <= kPlaceReaches;
    });
    const auto stays = std::count_if(all.begin(), all.end(), [&](const WorldThingLook& look) {
      return HasAName(look) && Apart(look.pose.at, one.rest.at) <= kPlaceReaches;
    });
    if (stays <= went) continue;
    const auto its = by_id_.find(one.id);
    Track* track = its != by_id_.end() ? &tracks_[static_cast<size_t>(its->second)] : NewTrack(one.id, one.model, one.number, one.rest);
    Spot& spot = spots_[one.number & kPlace];
    if (spot.number == one.number && spot.id == one.id) spot.track = by_id_[one.id];
    Vanishes(track, one.seen, one.seen + kUntilMissed, one.blown);
  }
}

void WorldThingLog::LookOver(double seconds, const std::vector<WorldThingLook>& all, const std::vector<ThingPasser>& who) {
  const std::vector<Missed> had = Watched();   // now, for another may have the place of one that went
  // By how far east they are: a street has hundreds of people and thousands of things.
  std::vector<const ThingPasser*> people;
  for (const ThingPasser& one : who) {
    if (!one.vehicle || one.speed >= kVehicleMoves) people.push_back(&one);
  }
  std::sort(people.begin(), people.end(), [](const ThingPasser* a, const ThingPasser* b) { return a->at[0] < b->at[0]; });
  constexpr float kNobody = std::numeric_limits<float>::infinity();
  constexpr float kFarthest = std::max({kThingsNearPeople, kThingsNearCars, kThingsNearBlasts});
  std::vector<std::pair<float, uint32_t>> near_by, blown;
  for (const WorldThingLook& look : all) {
    if (!HasAName(look)) continue;
    if (look.broken) {
      Over(seconds, look);
      continue;
    }
    if (Shown(seconds, look)) Follow(seconds, look);
    Spot& spot = spots_[look.number & kPlace];
    if (spot.out || spot.twin) continue;
    float away = kNobody, blast = kNobody;
    for (auto one = std::lower_bound(people.begin(), people.end(), look.pose.at[0] - kFarthest,
                                     [](const ThingPasser* person, float east) { return person->at[0] < east; });
         one != people.end() && (*one)->at[0] <= look.pose.at[0] + kFarthest; ++one) {
      if (!NearEnough(**one, look.pose.at)) continue;
      float& nearest = (*one)->blast ? blast : away;
      nearest = std::min(nearest, Apart((*one)->at, look.pose.at));
    }
    spot.blown = !(away < kNobody) && blast < kNobody;
    if (spot.blown) blown.emplace_back(blast, look.number);
    else if (away < kNobody) near_by.emplace_back(away, look.number);
  }
  const auto nearest = [](std::vector<std::pair<float, uint32_t>>* those, size_t most) {
    if (those->size() <= most) return;
    std::nth_element(those->begin(), those->begin() + static_cast<std::ptrdiff_t>(most), those->end());
    those->resize(most);
  };
  if (near_by.size() > kMostWatched) left_out_.watched = std::max(left_out_.watched, near_by.size() - kMostWatched);
  nearest(&near_by, kMostWatched);
  nearest(&blown, kMostBlown);
  Misses(had, all, who);
  watched_.clear();
  for (const auto& [away, number] : near_by) watched_.push_back(number);
  for (const auto& [away, number] : blown) watched_.push_back(number);
}

std::vector<uint32_t> WorldThingLog::ToRead() const {
  std::vector<uint32_t> numbers = watched_;
  for (const Track& track : tracks_) {
    if (track.under_way) numbers.push_back(track.number);
  }
  std::sort(numbers.begin(), numbers.end());
  numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
  return numbers;
}

void WorldThingLog::Look(double seconds, const std::vector<WorldThingLook>& read, const std::vector<ThingPasser>& who) {
  for (const WorldThingLook& look : read) {
    if (!HasAName(look)) continue;
    if (look.broken || look.part || look.jointed || look.ours) {
      Over(seconds, look);
      continue;
    }
    if (look.fastened) {
      Pauses(seconds, look);
      continue;
    }
    if (Spot* spot = SpotOf(seconds, look); std::exchange(spot->paused, false) && spot->track >= 0 && !spot->out) {
      tracks_[static_cast<size_t>(spot->track)].ends = false;
    }
    if (!Shown(seconds, look)) {
      Hides(seconds, look, who);
      continue;
    }
    Follow(seconds, look);
    Stands(seconds, look, who);
  }
}

std::vector<RecordedThing> WorldThingLog::Kept(const ThingTable* table) const {
  std::vector<RecordedThing> kept, stood;
  for (const Track& track : tracks_) {
    if (!track.moved && !track.stood) continue;
    RecordedThing& one = (track.moved ? kept : stood).emplace_back();
    one.id = track.id;
    one.model = track.model;
    const ThingPose* home = table ? table->HomeOf(track.id) : nullptr;
    one.home = home ? *home : track.home;
    if (!track.moved) {
      one.stood = true;
      one.samples = {track.stand};
      continue;
    }
    WorldThingLog rest;   // one that moves yet as the recording ends has come so far
    rest.keys_ = track.part.size() + 1;
    Track ended = track;
    if (ended.under_way) rest.Rests(&ended);
    one.ends = ended.ends;
    one.samples = std::move(ended.keys);
  }
  const auto first = [](const RecordedThing& a, const RecordedThing& b) { return a.samples.front().seconds < b.samples.front().seconds; };
  std::stable_sort(kept.begin(), kept.end(), first);
  std::stable_sort(stood.begin(), stood.end(), first);
  std::move(stood.begin(), stood.end(), std::back_inserter(kept));
  return kept;
}

std::string LeftOutText(const WorldThingLog::LeftOut& out) {
  if (!out.any()) return {};
  std::string text;
  const auto say = [&](size_t count, const char* what) {
    if (count > 0) text += (text.empty() ? "" : ", ") + std::to_string(count) + what;
  };
  say(out.watched, " more were near at one time than are looked at closely");
  say(out.moving, " that moved are not in the recording");
  say(out.standing, " that stood near are not in it");
  say(out.keys, " stand still from some moment on");
  return "of the things of the map there were too many: " + text;
}

// --- in the film ---

namespace {

// In the order of the frames; of several on one frame the last counts.
void InOrder(std::vector<WorldThingKey>* keys) {
  std::stable_sort(keys->begin(), keys->end(), [](const WorldThingKey& a, const WorldThingKey& b) { return a.frame < b.frame; });
  std::vector<WorldThingKey> kept;
  for (const WorldThingKey& key : *keys) {
    if (!kept.empty() && kept.back().frame == key.frame) kept.pop_back();
    kept.push_back(key);
  }
  *keys = std::move(kept);
}

// A take counts only while the thing moves in it (Counts): the keys go from the last at which it stands as in the beginning to the
// first at which it stands as in the end. One that does not move at all keeps one key.
void KeepTheMovement(WorldThing* thing) {
  std::vector<WorldThingKey>& keys = thing->keys;
  if (keys.empty()) return;
  const auto stands_at = [](const WorldThingKey& pose) {
    return [pose](const WorldThingKey& key) { return Within(key.pose, pose.pose, kThingRests, kThingRestsTurned) && key.gone == pose.gone; };
  };
  const WorldThingKey first = keys.front(), last = keys.back();
  const auto ends = std::find_if_not(keys.rbegin(), keys.rend(), stands_at(last)).base();
  ends->pose = last.pose;
  keys.erase(ends + 1, keys.end());
  const auto moves = std::find_if_not(keys.begin(), keys.end(), stands_at(first));
  if (moves == keys.end()) {
    keys.erase(keys.begin(), keys.end() - 1);
  } else {
    (moves - 1)->pose = first.pose;
    keys.erase(keys.begin(), moves - 1);
  }
  thing->stood = keys.size() == 1;
}

// Those of the walks of `by`: what belongs to a ride goes with its drive.
bool OnFoot(const WorldThing& thing, int by) { return thing.by == by && thing.ride == 0; }

std::vector<int> FramesOf(const std::vector<WorldThing>& things, int by) {
  std::vector<int> frames;
  for (const WorldThing& thing : things) {
    if (!OnFoot(thing, by)) continue;
    for (const WorldThingKey& key : thing.keys) frames.push_back(key.frame);
  }
  return frames;
}
// `frames` as FramesOf gave them, each where it is now.
void PutFrames(std::vector<WorldThing>* things, int by, const std::vector<int>& frames, size_t from = 0) {
  size_t next = from;
  for (WorldThing& thing : *things) {
    if (!OnFoot(thing, by) || thing.keys.empty()) continue;
    std::vector<WorldThingKey> keys;
    for (WorldThingKey key : thing.keys) {
      key.frame = frames[next++];
      if (key.frame != kFrameGone) keys.push_back(key);
    }
    if (frames[next - 1] == kFrameGone) thing.ends = false;   // cut off before it broke
    InOrder(&keys);
    thing.keys = std::move(keys);
  }
  things->erase(std::remove_if(things->begin(), things->end(), [](const WorldThing& thing) { return thing.keys.empty(); }), things->end());
}

bool SamePose(const ThingPose& a, const ThingPose& b) { return std::equal(a.at, a.at + 3, b.at) && std::equal(a.turn, a.turn + 4, b.turn); }
bool SameThings(const std::vector<WorldThing>& a, const std::vector<WorldThing>& b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const WorldThing& x, const WorldThing& y) {
    return x.id == y.id && x.by == y.by && x.ride == y.ride && x.ends == y.ends &&
           std::equal(x.keys.begin(), x.keys.end(), y.keys.begin(), y.keys.end(),
                      [](const WorldThingKey& k, const WorldThingKey& l) { return k.frame == l.frame && k.gone == l.gone && SamePose(k.pose, l.pose); });
  });
}
bool HasAny(const Document& doc, int by) {
  const std::vector<WorldThing>& things = doc.shot().things;
  return by != 0 && std::any_of(things.begin(), things.end(), [&](const WorldThing& one) { return one.by == by; });
}
void Keep(Document* doc, std::vector<WorldThing> now, const char* label, const char* gesture) {
  if (SameThings(now, doc->shot().things)) return;
  if (Shot* shot = doc->EditShot(label, gesture)) shot->things = std::move(now);
}

// The takes the shot has of its things, those of one thing beside each other and in the order of the shot's list.
struct ThingTakes {
  std::vector<const WorldThing*> takes;
  std::vector<size_t> ends;   // of each thing, one past its last
};
ThingTakes TakesOf(const Shot& shot, ThingsNamedBy by) {
  std::vector<int> actors, vehicles;
  for (const Item& item : shot.items) {
    if (item.kind == ItemKind::Actor) actors.push_back(item.id);
    if (item.kind == ItemKind::Vehicle) vehicles.push_back(item.id);
  }
  std::sort(actors.begin(), actors.end());
  std::sort(vehicles.begin(), vehicles.end());
  const auto has = [](const std::vector<int>& ids, int id) { return id == 0 || std::binary_search(ids.begin(), ids.end(), id); };
  ThingTakes out;
  for (const WorldThing& thing : shot.things) {   // as HasThing
    if (!thing.keys.empty() && (thing.ride != 0 ? has(vehicles, thing.ride) : has(actors, thing.by))) out.takes.push_back(&thing);
  }
  const auto name = [by](const WorldThing* thing) { return by == ThingsNamedBy::Number ? thing->id : thing->model; };
  std::stable_sort(out.takes.begin(), out.takes.end(), [&](const WorldThing* a, const WorldThing* b) { return name(a) < name(b); });
  for (size_t i = 0; i < out.takes.size();) {
    size_t end = i + 1;
    while (end < out.takes.size() && name(out.takes[end]) == name(out.takes[i])) ++end;
    // Of one model those that were at one place at first are one thing.
    while (by == ThingsNamedBy::Place && i < end) {
      const ThingPose& home = out.takes[i]->home;
      const auto same = [&](const WorldThing* thing) { return Within(thing->home, home, kThingAtHome, kThingTurnedHome); };
      const auto begin = out.takes.begin();
      i = static_cast<size_t>(std::stable_partition(begin + static_cast<std::ptrdiff_t>(i), begin + static_cast<std::ptrdiff_t>(end), same) - begin);
      out.ends.push_back(i);
    }
    if (by == ThingsNamedBy::Number) out.ends.push_back(end);
    i = end;
  }
  return out;
}

// Of the takes that have one thing, the one that counts at a frame, as with the doors. `take` gives each of them by its place.
template <typename Take>
const WorldThing* Counts(size_t count, const Take& take, double frame) {
  // Under way there, over by then, or yet to come; and of each kind the one that is nearest. Of two that end on one frame the one that
  // began last, as while both were under way.
  using Rank = std::tuple<int, double, double>;
  const auto rank = [&](const WorldThing& thing) {
    const double from = thing.keys.front().frame, to = thing.keys.back().frame;
    if (from <= frame && frame <= to) return Rank{3, from, 0.0};
    return to < frame ? Rank{2, to, from} : Rank{1, -from, 0.0};
  };
  bool moves = false;
  for (size_t i = 0; i < count; ++i) moves = moves || !take(i).stood;
  const WorldThing* best = nullptr;
  for (size_t i = 0; i < count; ++i) {
    const WorldThing& one = take(i);
    if (moves && one.stood) continue;
    if (!best || rank(one) >= rank(*best)) best = &one;   // of two alike the later in the list, the newer
  }
  return best;
}

}  // namespace

std::vector<WorldThing> ThingsOfTake(const std::vector<RecordedThing>& things, int fps, int by) {
  const double rate = std::max(1, fps);
  std::vector<WorldThing> out;
  for (const RecordedThing& thing : things) {
    if (thing.samples.empty() || thing.id == 0 || thing.model == 0) continue;
    WorldThing& one = out.emplace_back();
    one.id = thing.id;
    one.model = thing.model;
    one.home = thing.home;
    one.ends = thing.ends;
    one.by = by;
    // On each side of every sample: between them it is straight.
    std::vector<Sample> frames;
    ThingThinner thinner;
    int last = -1;
    const auto key = [&](double frame) {
      const int whole = static_cast<int>(std::max(0.0, frame));
      if (whole > last) thinner.Push({static_cast<double>(whole), PoseAt(thing.samples, whole / rate), GoneAt(thing.samples, whole / rate)}, &frames);
      last = std::max(last, whole);
    };
    for (const Sample& sample : thing.samples) {
      key(std::floor(sample.seconds * rate));
      if (thing.samples.size() > 1) key(std::ceil(sample.seconds * rate));
    }
    thinner.End(&frames);
    for (const Sample& frame : frames) one.keys.push_back({static_cast<int>(frame.seconds), frame.pose, frame.gone});
    KeepTheMovement(&one);
  }
  return out;
}

std::vector<WorldThing> ThingsByRide(const std::vector<WorldThing>& things, const std::vector<Ride>& rides) {
  std::vector<WorldThing> out;
  for (const WorldThing& thing : things) {
    if (thing.keys.empty()) continue;
    const int first = thing.keys.front().frame, last = thing.keys.back().frame;
    if (first == last) {
      const auto in = std::find_if(rides.begin(), rides.end(), [&](const Ride& ride) { return ride.from <= first && (ride.until < 0 || first < ride.until); });
      out.emplace_back(thing).ride = in == rides.end() ? 0 : in->vehicle;
      continue;
    }
    // What it does from one frame to another, in the vehicle `ride`; nothing where it does not move yet, or no more.
    const auto part = [&](int from, int until, int ride) {
      from = std::max(from, first);
      until = std::min(until, last);
      if (from >= until) return;
      WorldThing& one = out.emplace_back(thing);
      one.ride = ride;
      one.ends = thing.ends && until == last;
      one.keys = {{from, PoseAt(thing.keys, from), GoneAt(thing.keys, from)}};
      for (const WorldThingKey& key : thing.keys) {
        if (key.frame > from && key.frame < until) one.keys.push_back(key);
      }
      one.keys.push_back({until, PoseAt(thing.keys, until), GoneAt(thing.keys, until)});
      KeepTheMovement(&one);
    };
    int out_at = 0;
    for (const Ride& ride : rides) {
      const int until = ride.until < 0 ? INT_MAX : ride.until;
      part(out_at, ride.from, 0);
      part(ride.from, until, ride.vehicle);
      out_at = until;
    }
    part(out_at, INT_MAX, 0);
  }
  return out;
}

bool HasThing(const Shot& shot, const WorldThing& thing) {
  const auto has = [&](int id, ItemKind kind) {
    return id == 0 || std::any_of(shot.items.begin(), shot.items.end(), [&](const Item& item) { return item.id == id && item.kind == kind; });
  };
  return thing.ride != 0 ? has(thing.ride, ItemKind::Vehicle) : has(thing.by, ItemKind::Actor);
}

std::vector<ThingWanted> ThingsWanted(const Shot& shot, double frame, int fps, ThingsNamedBy by) {
  FilmThings things;
  return things.At(shot, {}, frame, fps, by);
}

const std::vector<ThingWanted>& FilmThings::At(const Shot& shot, const State& state, double frame, int fps, ThingsNamedBy by) {
  const bool same = begun_ && state.serial == state_.serial && state.revision == state_.revision && state.shot == state_.shot && fps == fps_ && by == by_ &&
                    shot.things.size() == had_;
  if (same && frame == frame_) return wanted_;
  if (!same) {
    begun_ = true;
    state_ = state;
    fps_ = fps;
    by_ = by;
    had_ = shot.things.size();
    takes_.clear();
    things_.clear();
    const ThingTakes all = had_ > 0 ? TakesOf(shot, by) : ThingTakes{};
    for (const WorldThing* take : all.takes) takes_.push_back(static_cast<uint32_t>(take - shot.things.data()));
    size_t from = 0;
    for (const size_t end : all.ends) {
      Thing& thing = things_.emplace_back();
      thing.end = end;
      thing.moves_from = std::numeric_limits<double>::infinity();   // first, in any of them
      for (; from < end; ++from) {
        if (!all.takes[from]->stood) thing.moves_from = std::min(thing.moves_from, static_cast<double>(all.takes[from]->keys.front().frame));
      }
      thing.held_from = thing.moves_from - kThingHeldBefore * std::max(1, fps);
    }
    wanted_.assign(things_.size(), {});
  }
  frame_ = frame;
  size_t first = 0;
  for (size_t i = 0; i < things_.size(); ++i) {
    Thing& thing = things_[i];
    if (!same || !(frame > thing.from && frame < thing.until)) Find(shot, frame, first, &thing, &wanted_[i]);
    first = thing.end;
  }
  return wanted_;
}

void FilmThings::Find(const Shot& shot, double frame, size_t first, Thing* thing, ThingWanted* wanted) const {
  const auto take = [&](size_t i) -> const WorldThing& { return shot.things[takes_[first + i]]; };
  const size_t count = thing->end - first;
  const WorldThing& one = *Counts(count, take, frame);
  wanted->name = {one.id, one.model, one.home};
  wanted->pose = PoseAt(one.keys, frame);
  const bool over = one.ends && (one.keys.size() == 1 || frame > one.keys.back().frame);   // one key: the film was cut after that
  wanted->gone = !over && GoneAt(one.keys, frame);
  wanted->led = wanted->gone || (frame >= thing->held_from && !over);   // one that was hidden from the first is so before that too
  // Until when that stays so: up to the next frame at which a take begins or ends, or this one moves on.
  thing->from = -std::numeric_limits<double>::infinity();
  thing->until = std::numeric_limits<double>::infinity();
  const auto turns = [&](double at) {
    if (at <= frame) thing->from = std::max(thing->from, at);
    else thing->until = std::min(thing->until, at);
  };
  turns(thing->held_from);
  for (size_t i = 0; i < count; ++i) {
    turns(take(i).keys.front().frame);
    turns(take(i).keys.back().frame);
  }
  bool goes = false, there = false;   // there: only just
  const auto next = std::upper_bound(one.keys.begin(), one.keys.end(), frame, [](double at, const WorldThingKey& key) { return at < key.frame; });
  if (next != one.keys.begin()) {
    const auto last = next - 1;
    turns(last->frame);
    if (next != one.keys.end()) {
      turns(next->frame);
      goes = !SamePose(last->pose, next->pose);
    }
    if (last != one.keys.begin() && !SamePose((last - 1)->pose, last->pose)) {
      const double until = last->frame + kJustThere * std::max(1, fps_);
      turns(until);
      there = frame < until;
    }
  }
  if (goes || thing->from == frame) thing->from = thing->until = frame;   // right on such a frame it may be another than after it
  wanted->moves = goes || there || (wanted->led && !wanted->gone && frame < thing->moves_from);
}

void CarryThings(std::vector<WorldThing>* things, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps) {
  if (by == 0) return;
  const std::vector<int> frames = FramesOf(*things, by);
  if (!frames.empty()) PutFrames(things, by, CarryFrames(frames, was, now, fps));
}

void PlaceThings(std::vector<WorldThing>* things, const Item& before, const Walk& take, const std::vector<WorldThing>& taken, int fps, const GaitTable& gaits,
                 const WalkRestart* restart) {
  std::vector<WorldThing> brought = taken;
  for (WorldThing& thing : brought) thing.by = before.id;
  const std::vector<int> theirs = FramesOf(*things, before.id), its = FramesOf(brought, before.id);
  if (theirs.empty() && its.empty()) return;
  const std::vector<int> now = PlaceFrames(before, theirs, take, its, fps, gaits, restart);
  PutFrames(things, before.id, now);
  PutFrames(&brought, before.id, now, theirs.size());
  things->insert(things->end(), brought.begin(), brought.end());
}

void ShiftThings(std::vector<WorldThing>* things, int by, int frames) {
  for (WorldThing& thing : *things) {
    if (by == 0 || !OnFoot(thing, by)) continue;
    for (WorldThingKey& key : thing.keys) key.frame = std::max(0, key.frame + frames);
    InOrder(&thing.keys);
  }
}

void CarryRideThings(std::vector<WorldThing>* things, int vehicle, const std::vector<Drive>& was, const std::vector<Drive>& now) {
  // A vehicle has one recorded drive: a recording takes the place of all it had.
  const auto recorded = [](const Drive& drive) { return !drive.take.empty(); };
  const auto had = std::find_if(was.begin(), was.end(), recorded), has = std::find_if(now.begin(), now.end(), recorded);
  if (vehicle == 0 || had == was.end()) return;
  if (has == now.end()) {
    things->erase(std::remove_if(things->begin(), things->end(), [&](const WorldThing& thing) { return thing.ride == vehicle; }), things->end());
    return;
  }
  for (WorldThing& thing : *things) {
    if (thing.ride != vehicle) continue;
    for (WorldThingKey& key : thing.keys) key.frame = std::max(0, key.frame + has->start - had->start);
    InOrder(&thing.keys);
  }
}

void CarryThings(Document* doc, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, const char* label, const char* gesture) {
  if (!HasAny(*doc, by)) return;
  std::vector<WorldThing> things = doc->shot().things;
  CarryThings(&things, by, was, now, std::max(1, doc->film().fps));
  Keep(doc, std::move(things), label, gesture);
}

void ShiftThings(Document* doc, int by, int frames, const char* label, const char* gesture) {
  if (!HasAny(*doc, by)) return;
  std::vector<WorldThing> things = doc->shot().things;
  ShiftThings(&things, by, frames);
  Keep(doc, std::move(things), label, gesture);
}

void CarryRideThings(Document* doc, int vehicle, const std::vector<Drive>& was, const std::vector<Drive>& now, const char* label, const char* gesture) {
  if (doc->shot().things.empty()) return;
  std::vector<WorldThing> things = doc->shot().things;
  CarryRideThings(&things, vehicle, was, now);
  Keep(doc, std::move(things), label, gesture);
}

void TrimThings(Shot* shot, int first, int end) {
  if (shot->things.empty()) return;
  const ThingTakes all = TakesOf(*shot, kThingsNamedBy);
  std::vector<std::pair<const WorldThing*, bool>> order;   // and whether it is the one that counts at the cut
  size_t from = 0;
  for (const size_t stop : all.ends) {
    const WorldThing* counts = Counts(stop - from, [&](size_t i) -> const WorldThing& { return *all.takes[from + i]; }, first);
    for (; from < stop; ++from) order.emplace_back(all.takes[from], all.takes[from] == counts);
  }
  // Those under way at the cut all begin with it then: of two such the later in the list counts, which is the one that began last.
  std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) {
    const int one = a.first->keys.front().frame, other = b.first->keys.front().frame;
    return one != other ? one < other : a.first < b.first;
  });
  std::vector<WorldThing> kept;
  for (const auto& [take, counts] : order) {
    const WorldThing& thing = *take;
    const int begins = thing.keys.front().frame, ends = thing.keys.back().frame;
    if (!counts && (ends < first || begins >= end)) continue;   // another has it by then, or until then
    WorldThing cut = thing;
    cut.keys.clear();
    if (begins >= end) {
      // It stands there as before its take, which never comes: its key stays past the end, or it would be held from the start.
      cut.keys.push_back({begins - first, thing.keys.front().pose, thing.keys.front().gone});
    } else {
      if (begins <= first) cut.keys.push_back({0, PoseAt(thing.keys, first), GoneAt(thing.keys, first)});
      for (const WorldThingKey& key : thing.keys) {
        if (key.frame > first && key.frame < end) cut.keys.push_back({key.frame - first, key.pose, key.gone});
      }
      if (ends >= end && cut.keys.back().frame < end - 1 - first) cut.keys.push_back({end - 1 - first, PoseAt(thing.keys, end - 1), GoneAt(thing.keys, end - 1)});
    }
    cut.ends = thing.ends && ends < end;
    kept.push_back(std::move(cut));
  }
  shot->things = std::move(kept);
}

// --- played, and given back ---

struct HeldWorldThings::Work {
  const ThingsTick& tick;
  std::vector<ThingStep> steps;
  int touched = 0, put = 0, references = 0;
  std::vector<uint64_t> came_back;   // of gone_

  void Do(ThingStep::What what, uint32_t number, const ThingPose& pose = {}) { steps.push_back({what, number, pose}); }
};

namespace {

// Those that were read, by their numbers.
class Reads {
 public:
  explicit Reads(const std::vector<WorldThingLook>& read) {
    for (const WorldThingLook& look : read) by_number_.emplace_back(look.number, &look);
    std::sort(by_number_.begin(), by_number_.end());
  }
  // Null when it is gone, or when another has its number by now.
  const WorldThingLook* Of(uint32_t number, uint64_t id, uint64_t model) const {
    const auto at = std::lower_bound(by_number_.begin(), by_number_.end(), number, [](const auto& one, uint32_t wanted) { return one.first < wanted; });
    if (at == by_number_.end() || at->first != number || at->second->id != id || at->second->model != model) return nullptr;
    return at->second;
  }

 private:
  std::vector<std::pair<uint32_t, const WorldThingLook*>> by_number_;
};

}  // namespace

namespace {

bool SameName(const ThingName& a, const ThingName& b) { return a.id == b.id && a.model == b.model && std::equal(a.home.at, a.home.at + 3, b.home.at); }

// So far a thing is off before the keeper of the scenery calls it moved, about.
bool AwayFrom(const ThingPose& a, const ThingPose& b) { return !Within(a, b, kSceneryMoved, static_cast<float>(kSceneryTilted / kDegree)); }

// Whether the game has one yet as the film held it.
bool AsHeld(const WorldThingLook& now, const WorldThingLook& before) {
  return (now.fixed && !before.fixed) || (!now.solid && before.solid) || (!now.shown && before.shown);
}

// Whether it can be moved. One that a plugin before this one left has the reference of that one yet, which is no script's.
bool Free(WorldThingLook now, bool left) {
  if (left) now.somebodys = false;
  return MayBeLed(now);
}

}  // namespace

std::vector<uint32_t> HeldWorldThings::ToRead(const std::vector<ThingWanted>& wanted, const ThingTable& table, const float camera[3]) {
  const auto its = [](const ThingWanted& one, const Slot& slot) { return SameName(one.name, slot.name); };
  const bool same = std::equal(wanted.begin(), wanted.end(), slots_.begin(), slots_.end(), its);
  if (!same) Arrange(wanted);
  LookUp(table);
  Choose(wanted, camera);
  std::vector<uint32_t> numbers = busy_;
  for (const auto& [away, slot] : turn_) {
    for (const ThingTable::Found& thing : slots_[slot].things) numbers.push_back(thing.number);
  }
  for (const ThingTable::Found& thing : back_) numbers.push_back(thing.number);
  std::sort(numbers.begin(), numbers.end());
  numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
  return numbers;
}

// Another film, or another state of it: what is still wanted keeps what was found for it, and the rest is given back.
void HeldWorldThings::Arrange(const std::vector<ThingWanted>& wanted) {
  std::unordered_map<uint64_t, Slot> had;
  for (Slot& slot : slots_) had.try_emplace(slot.name.id, std::move(slot));
  slots_.clear();
  slots_.reserve(wanted.size());
  for (const ThingWanted& one : wanted) {
    Slot& slot = slots_.emplace_back();
    const auto old = had.find(one.name.id);
    if (old != had.end() && SameName(old->second.name, one.name)) slot = std::move(old->second);
    slot.name = one.name;
  }
  fresh_ = true;
  for (auto& [number, one] : held_) one.slot = -1;
  for (size_t i = 0; i < slots_.size(); ++i) Claim(i);
  for (auto& [number, one] : held_) {
    if (one.slot < 0) Busy(number, &one);
  }
}

// What was found for the slot is the film's again, also when it was just being given back.
void HeldWorldThings::Claim(size_t slot) {
  for (const ThingTable::Found& thing : slots_[slot].things) {
    const auto at = held_.find(thing.number);
    if (at == held_.end() || at->second.id != thing.id || at->second.slot >= 0) continue;
    at->second.slot = static_cast<int>(slot);
    at->second.going = false;
    at->second.asks_until = -1;
  }
}
void HeldWorldThings::Unclaim(size_t slot, const ThingTable::Found& thing) {
  const auto at = held_.find(thing.number);
  if (at == held_.end() || at->second.slot != static_cast<int>(slot)) return;
  at->second.slot = -1;
  Busy(at->first, &at->second);
}

void HeldWorldThings::Busy(uint32_t number, One* one) {
  if (!std::exchange(one->busy, true)) busy_.push_back(number);
}

// After a look over all, those are looked for that went, and those of whose kind another came: it may be the one, or say that the
// numbers are not those of the recording any more.
void HeldWorldThings::LookUp(const ThingTable& table) {
  const bool looked = table.looks() != looks_;
  if (!looked && !fresh_) return;
  const std::vector<uint64_t> came = looked && !slots_.empty() ? table.ModelsSince(looks_) : std::vector<uint64_t>();
  std::vector<ThingName> names;
  std::vector<size_t> whose;
  for (size_t i = 0; i < slots_.size(); ++i) {
    Slot& slot = slots_[i];
    const auto went = [&](const ThingTable::Found& thing) { return !table.Has(thing.number, thing.id); };
    if (!slot.fresh && !(looked && (slot.again || std::binary_search(came.begin(), came.end(), slot.name.model) ||
                                    std::any_of(slot.things.begin(), slot.things.end(), went)))) continue;
    slot.fresh = slot.again = false;
    names.push_back(slot.name);
    whose.push_back(i);
  }
  std::vector<std::vector<ThingTable::Found>> found = table.Find(names);
  for (size_t k = 0; k < whose.size(); ++k) {
    std::vector<ThingTable::Found>& things = slots_[whose[k]].things;
    for (const ThingTable::Found& old : things) {
      const auto same = [&](const ThingTable::Found& thing) { return thing.number == old.number && thing.id == old.id; };
      if (std::none_of(found[k].begin(), found[k].end(), same)) Unclaim(whose[k], old);
    }
    things = std::move(found[k]);
    Claim(whose[k]);
  }
  fresh_ = false;
  missing_ = std::any_of(slots_.begin(), slots_.end(), [](const Slot& slot) { return slot.things.empty(); });
  if (!looked) return;
  looks_ = table.looks();

  back_.clear();
  if (gone_.empty()) return;
  names.clear();
  for (const auto& [id, one] : gone_) {
    const ThingPose* home = table.HomeOf(id);
    names.push_back({id, one.model, home ? *home : one.before.pose});
  }
  for (const std::vector<ThingTable::Found>& things : table.Find(names, ThingsNamedBy::Number)) back_.insert(back_.end(), things.begin(), things.end());
  if (back_.empty()) return;
  std::vector<uint32_t> wanted;   // those come back as the film takes them
  for (const Slot& slot : slots_) {
    for (const ThingTable::Found& thing : slot.things) wanted.push_back(thing.number);
  }
  std::sort(wanted.begin(), wanted.end());
  const auto is_wanted = [&](const ThingTable::Found& thing) { return std::binary_search(wanted.begin(), wanted.end(), thing.number); };
  back_.erase(std::remove_if(back_.begin(), back_.end(), is_wanted), back_.end());
}

// The slots that have their turn in this tick, the nearest to the camera first: all of them, or of many those that move just now, and
// of the others so many of those around the camera and of those farther away, one after the other.
void HeldWorldThings::Choose(const std::vector<ThingWanted>& wanted, const float camera[3]) {
  turn_.clear();
  const auto count = static_cast<uint32_t>(wanted.size());
  const auto away = [&](uint32_t i) {
    const float *at = wanted[i].pose.at, x = at[0] - camera[0], y = at[1] - camera[1], z = at[2] - camera[2];
    return x * x + y * y + z * z;
  };
  if (count <= kCloseInATick + kFarInATick) {
    for (uint32_t i = 0; i < count; ++i) turn_.emplace_back(away(i), i);
  } else {
    away_.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
      away_[i] = away(i);
      if (wanted[i].moves) turn_.emplace_back(away_[i], i);
    }
    if (turn_.size() > kMovingInATick) {
      std::nth_element(turn_.begin(), turn_.begin() + static_cast<std::ptrdiff_t>(kMovingInATick), turn_.end());
      turn_.resize(kMovingInATick);
    }
    for (const auto& [far_off, i] : turn_) away_[i] = -1;   // it has its turn
    const auto next = [&](uint32_t* from, size_t most, bool close) {
      uint32_t i = *from < count ? *from : 0;
      for (uint32_t k = 0; k < count && most > 0; ++k, i = i + 1 == count ? 0 : i + 1) {
        if (away_[i] < 0 || (away_[i] <= kClose * kClose) != close) continue;
        turn_.emplace_back(away_[i], i);
        *from = i + 1;
        --most;
      }
    };
    next(&close_next_, kCloseInATick, true);
    next(&far_next_, kFarInATick, false);
  }
  std::sort(turn_.begin(), turn_.end());
}

std::vector<ThingStep> HeldWorldThings::Step(const std::vector<ThingWanted>& wanted, const std::vector<WorldThingLook>& read, const ThingsTick& tick) {
  if (tick.unread) return {};
  const Reads reads(read);
  Work work{tick, {}};
  work.references = tick.references;
  const bool sent = !began_ || tick.frame < frame_ || tick.frame - frame_ > kFilmGoesOn;
  if (sent || (!tick.runs && tick.frame != frame_)) ++run_;
  ++tick_;
  began_ = true;
  frame_ = tick.frame;

  // The second step of those that were let go in a tick before this one.
  std::sort(busy_.begin(), busy_.end());
  busy_.erase(std::unique(busy_.begin(), busy_.end()), busy_.end());
  for (const uint32_t number : busy_) {
    const auto at = held_.find(number);
    if (at == held_.end() || at->second.since < 0) continue;
    if (const WorldThingLook* now = reads.Of(number, at->second.id, at->second.model)) Settle(number, &at->second, *now, &work);
  }

  for (const auto& [away, i] : turn_) {
    if (i >= slots_.size() || i >= wanted.size()) continue;
    std::vector<ThingTable::Found>& things = slots_[i].things;
    for (size_t k = 0; k < things.size();) {
      if (const WorldThingLook* now = reads.Of(things[k].number, things[k].id, slots_[i].name.model)) {
        Keep(static_cast<int>(i), *now, wanted[i], &work);
        ++k;
        continue;
      }
      // It is gone, or another has its number: it is looked for with the next look over all.
      const auto at = held_.find(things[k].number);
      if (at != held_.end() && at->second.id == things[k].id) {
        Lost(at->first, at->second);
        held_.erase(at);
      }
      things.erase(things.begin() + static_cast<std::ptrdiff_t>(k));
      slots_[i].again = missing_ = true;
    }
  }
  for (const ThingTable::Found& thing : back_) {
    const auto gone = gone_.find(thing.id);
    if (gone == gone_.end() || held_.count(thing.number) != 0) continue;
    const WorldThingLook* now = reads.Of(thing.number, thing.id, gone->second.model);
    if (!now) continue;
    ComesBack(*now, gone->second, tick);
    work.came_back.push_back(thing.id);
  }
  for (const uint64_t id : work.came_back) gone_.erase(id);

  for (size_t i = 0; i < busy_.size(); ++i) {
    const auto at = held_.find(busy_[i]);
    if (at == held_.end()) continue;
    One& one = at->second;
    if (one.slot < 0) {
      const WorldThingLook* now = reads.Of(at->first, one.id, one.model);
      if (!now) {
        Lost(at->first, one);
      } else {
        one.broken = now->broken;
        if (one.touched && !one.going) GiveBack(at->first, &one, *now, &work);
      }
      if (!now || !one.touched || (one.going && one.since < 0)) held_.erase(at);
    } else if (one.since < 0) {
      one.busy = false;
    }
  }
  const auto done = [&](uint32_t number) {
    const auto at = held_.find(number);
    return at == held_.end() || !at->second.busy;
  };
  busy_.erase(std::remove_if(busy_.begin(), busy_.end(), done), busy_.end());
  return std::move(work.steps);
}

// One that is wanted, as it is now.
void HeldWorldThings::Keep(int slot, const WorldThingLook& now, const ThingWanted& wanted, Work* work) {
  auto at = held_.find(now.number);
  if (at != held_.end() && at->second.id != now.id) {
    Lost(at->first, at->second);
    held_.erase(at);
    at = held_.end();
  }
  if (at == held_.end()) {
    at = held_.emplace(now.number, One{}).first;
    const auto gone = gone_.find(now.id);
    if (gone != gone_.end()) {   // under another number, and as the game has it now is not how it was
      at->second = gone->second;
      at->second.held = at->second.held && AsHeld(now, at->second.before);
      at->second.hid = at->second.hid && at->second.held && !now.shown;
      if (work->tick.had) work->tick.had(now.number, at->second.before.pose);
      work->came_back.push_back(now.id);
    } else {
      at->second.id = now.id;
      at->second.model = now.model;
      at->second.before = now;
    }
    at->second.slot = slot;
    at->second.going = false;
    if (at->second.since >= 0) Busy(now.number, &at->second);
  }
  One& one = at->second;
  if (one.slot < 0) Claim(static_cast<size_t>(slot));
  if (one.slot != slot) return;   // another of those wanted has it
  one.broken = now.broken;
  // What the plugin before this one held may be hidden by it: that is not written down, but to be seen.
  if (one.left && one.held && one.before.shown && !now.shown) one.hid = true;
  if (wanted.gone && !one.touched && !now.shown) return;   // the person's game has it hidden too
  if (!one.touched) {
    // Until its first touch the game may let go of it, or give it its body. Where it was stays, for by now the film may have pushed it.
    const ThingPose first = one.before.pose;
    one.before = now;
    one.before.pose = first;
  }
  if (!Free(now, one.left)) {
    if (one.held) LetGo(now.number, &one, nullptr, work);
    one.right = false;   // made whole it is put there anew
    one.tries = 0;
  } else if (wanted.led) {
    Lead(now.number, &one, now, wanted, work);
  } else {
    Stand(now.number, &one, now, wanted.pose, work);
  }
}

// Held where the film has it at this moment, and hidden there while a scene of the recording had it so.
void HeldWorldThings::Lead(uint32_t number, One* one, const WorldThingLook& now, const ThingWanted& wanted, Work* work) {
  const ThingPose& pose = wanted.pose;
  const bool off = !wanted.gone && !Within(now.pose, pose, kLedWithin, kLedTurnedWithin);
  if (off && work->put >= kMostPutInATick) return;
  bool tell = !one->held || !one->asked;
  if (tell && !Touch(number, one, now, work)) return;
  if (!tell && one->before.fixed && !now.fixed) {   // the game held it in place, and has let go of it since: it would fall
    one->before.fixed = false;
    tell = true;
  }
  const bool hides = wanted.gone && one->before.shown;
  const bool loose = (!one->before.fixed && !now.fixed) || (one->before.solid && now.solid) || (hides && now.shown);
  if (tell || (loose && tick_ - one->told >= kHeldAgainTicks)) {
    if (one->before.solid) work->Do(ThingStep::What::NotSolid, number);
    if (!one->before.fixed) work->Do(ThingStep::What::Freeze, number);
    if (hides) work->Do(ThingStep::What::Hide, number);
    one->hid = one->hid || hides;
    one->held = true;
    one->since = -1;
    one->told = tick_;
  }
  if (hides && !one->hid) work->Do(ThingStep::What::Hide, number);
  if (off) {
    work->Do(ThingStep::What::Put, number, pose);
    ++work->put;
  }
  if (!hides && one->hid) work->Do(ThingStep::What::Show, number);   // where it stands by now
  one->hid = hides;
  one->put = wanted.gone ? now.pose : pose;
}

// Solid and loose where it stood: put there once for a run of the film, or some times while that stands.
void HeldWorldThings::Stand(uint32_t number, One* one, const WorldThingLook& now, const ThingPose& pose, Work* work) {
  if (one->held) {
    LetGo(number, one, &pose, work);
    one->stands = one->put = pose;
    one->run = run_;
    one->tries = 1;
    one->right = true;
    return;
  }
  if (one->run != run_ || !Within(one->stands, pose, kLedWithin, kLedTurnedWithin)) {
    one->run = run_;
    one->tries = 0;
    one->right = false;
  }
  one->stands = pose;
  if (Within(now.pose, pose, kStandsWithin, kStandsTurnedWithin)) {
    one->right = true;
    return;
  }
  if (work->tick.runs ? one->right : one->tries >= kMostTries) return;
  if (work->put >= kMostPutInATick || !Touch(number, one, now, work)) return;
  work->Do(ThingStep::What::Put, number, pose);
  work->Do(ThingStep::What::Stop, number);
  ++work->put;
  ++one->tries;
  one->right = true;
  one->put = pose;
}

// As it was before the film held it, at `pose` or where it is. What was not solid or was fixed by itself stays so.
void HeldWorldThings::LetGo(uint32_t number, One* one, const ThingPose* pose, Work* work) {
  if (pose) work->Do(ThingStep::What::Put, number, *pose);
  if (std::exchange(one->hid, false)) work->Do(ThingStep::What::Show, number);
  if (one->before.solid) work->Do(ThingStep::What::Solid, number);
  if (!one->before.fixed) {
    work->Do(ThingStep::What::Unfreeze, number);
    one->since = 0;
    one->again = false;
    Busy(number, one);
  }
  if (pose) work->Do(ThingStep::What::Stop, number);
  one->held = false;
}

// Whether the film may have it: asked before the first touch, for that takes a reference of the game's.
bool HeldWorldThings::Touch(uint32_t number, One* one, const WorldThingLook& now, Work* work) {
  if (one->asked) return true;
  const ThingsTick& tick = work->tick;
  if (tick.seconds < one->refused_until || work->touched >= kMostTouchedInATick || work->references <= kReferencesLeft) return false;
  ++work->touched;
  --work->references;
  if (!one->left && tick.may && !tick.may(number)) {
    one->refused_until = tick.seconds + kRefusedFor;
    return false;
  }
  if (!one->touched && tick.home) {
    // One that the film or a take pushed goes back to where the keeper of the scenery had it before that: it was to put it back, or it
    // has done so since the film first had the thing there.
    ThingPose home;
    bool due = false;
    if (tick.home(number, &home, &due) && (due || (AwayFrom(one->before.pose, home) && !AwayFrom(now.pose, home)))) one->before.pose = home;
  }
  one->asked = one->touched = true;
  return true;
}

// Gone while the film had it, and there again without it: given back where the game kept it as the film left it, and let go where it
// only kept it frozen.
void HeldWorldThings::ComesBack(const WorldThingLook& now, const One& gone, const ThingsTick& tick) {
  One one = gone;
  one.held = one.held && AsHeld(now, one.before);
  one.hid = one.held && one.before.shown && !now.shown;
  if (!one.going) {   // else only its second step is left
    const bool as_left = one.left || Within(now.pose, one.put, kStandsWithin, kStandsTurnedWithin);
    if (!as_left && !one.held && one.since < 0) return;
    if (!as_left) one.before.pose = now.pose;   // the game has put it elsewhere by itself, and there it stays
    if (tick.had) tick.had(now.number, one.before.pose);
  }
  Busy(now.number, &held_.emplace(now.number, one).first->second);
}

void HeldWorldThings::GiveBack(uint32_t number, One* one, const WorldThingLook& now, Work* work) {
  const ThingsTick& tick = work->tick;
  if (!tick.at_once) {
    if (one->asks_until < 0) {
      one->asks_until = tick.seconds + kAsksFor;
      one->asks_next = tick.seconds;
    }
    if (tick.seconds < one->asks_next) return;
    one->asks_next = tick.seconds + kAsksEvery;
    const auto in_the_way = [&](const ThingsTick::Person& person) { return Apart(person.at, one->before.pose.at) <= kInTheWay + person.reach; };
    if (tick.seconds < one->asks_until && std::any_of(tick.people.begin(), tick.people.end(), in_the_way)) return;
  }
  if (one->left && one->held && one->before.shown && !now.shown) one->hid = true;   // as in Keep
  const bool put = Free(now, one->left);   // one that broke, or that somebody has by now, is not moved any more
  if (one->held) {
    LetGo(number, one, put ? &one->before.pose : nullptr, work);
  } else if (put) {
    work->Do(ThingStep::What::Put, number, one->before.pose);
    work->Do(ThingStep::What::Stop, number);
  }
  one->going = true;
}

// Let go in one moment a thing stays stuck in the map: some ticks later it is unfrozen once more, and until the game says it is.
void HeldWorldThings::Settle(uint32_t number, One* one, const WorldThingLook& now, Work* work) {
  if (work->tick.world_runs || work->tick.at_once) ++one->since;
  if (one->since < kUnfrozenAgain) return;
  if (one->again && (!now.fixed || one->since > kUnfrozenLast)) {
    one->since = -1;
    return;
  }
  work->Do(ThingStep::What::Unfreeze, number);
  one->again = true;
}

std::vector<ThingStep> HeldWorldThings::GiveBackUnseen(const ThingsTick& tick) {
  Work work{tick, {}};
  slots_.clear();
  busy_.clear();
  for (auto at = held_.begin(); at != held_.end();) {
    One& one = at->second;
    one.slot = -1;
    one.busy = false;
    if (one.touched && !one.going) {
      if (one.held) {
        LetGo(at->first, &one, one.broken ? nullptr : &one.before.pose, &work);
      } else if (!one.broken) {
        work.Do(ThingStep::What::Put, at->first, one.before.pose);
        work.Do(ThingStep::What::Stop, at->first);
      }
      one.going = true;
    } else if (one.since >= 0) {   // nobody can say whether it is loose: it is told so twice
      if (tick.world_runs || tick.at_once) ++one.since;
      if (one.since == kUnfrozenAgain || one.since >= kUnfrozenLast) work.Do(ThingStep::What::Unfreeze, at->first);
      if (one.since >= kUnfrozenLast) one.since = -1;
    }
    if (!one.touched || one.since < 0) {
      at = held_.erase(at);
    } else {
      Busy(at->first, &one);
      ++at;
    }
  }
  return std::move(work.steps);
}

// It is not there any more. How it was is kept, and whether the film held it, for the game may bring it back as the film had it.
void HeldWorldThings::Lost(uint32_t number, const One& one) {
  constexpr size_t kMostGone = 2048;
  if (!one.touched || (one.going && one.since < 0) || (gone_.size() >= kMostGone && !one.held)) return;
  One& gone = gone_.insert_or_assign(one.id, one).first->second;
  gone.before.number = number;
  gone.asked = gone.busy = gone.right = gone.again = false;
  gone.slot = -1;
  gone.tries = 0;
  gone.since = std::min(gone.since, 0);
  gone.asks_until = -1;
  gone.refused_until = 0;
}

bool HeldWorldThings::WantsLook(const ThingTable& table, double seconds) const {
  const double since = seconds - table.looked();
  return (missing_ && since >= kLooksEvery) || (!gone_.empty() && since >= kLooksForGone);
}

bool HeldWorldThings::idle() const {
  return std::none_of(held_.begin(), held_.end(), [](const auto& one) { return one.second.touched; });
}

bool HeldWorldThings::Holds(uint32_t number) const {
  const auto at = held_.find(number);
  return at != held_.end() && at->second.touched;
}

bool HeldWorldThings::Has(uint32_t number) const {
  const auto at = held_.find(number);
  return at != held_.end() && at->second.touched && !at->second.broken;
}

void HeldWorldThings::ShowAsBefore(std::vector<SceneryThing>* things, const std::function<void(const float at[3], float game[3])>& to_game) const {
  if (idle()) return;
  for (SceneryThing& thing : *things) {
    const auto at = held_.find(thing.number);
    if (at == held_.end() || !at->second.touched) continue;
    to_game(at->second.before.pose.at, thing.at);
    AxesOfTurn(at->second.before.pose.turn, thing.axes);
  }
}

std::vector<LeftThing> HeldWorldThings::Leave() const {
  std::vector<LeftThing> left;
  const auto leave = [&](uint32_t number, const One& one) {
    if (!one.touched) return;
    LeftThing& thing = left.emplace_back();
    thing.number = number;
    thing.id = one.id;
    thing.model = one.model;
    std::copy_n(one.before.pose.at, 3, thing.at);
    std::copy_n(one.before.pose.turn, 4, thing.turn);
    thing.how = (one.held || one.since >= 0 ? LeftThing::kHeld : 0) | (one.before.fixed ? LeftThing::kFixed : 0) |
                (one.before.solid ? 0 : LeftThing::kNotSolid) | (one.before.shown ? 0 : LeftThing::kHidden);
  };
  for (const auto& [number, one] : held_) leave(number, one);
  for (const auto& [id, one] : gone_) leave(one.before.number, one);
  std::sort(left.begin(), left.end(), [](const LeftThing& a, const LeftThing& b) { return std::tie(a.number, a.id) < std::tie(b.number, b.id); });
  return left;
}

void HeldWorldThings::TakeOver(const std::vector<LeftThing>& left) {
  for (const LeftThing& thing : left) {
    One one;
    one.id = thing.id;
    one.model = thing.model;
    one.before.number = thing.number;
    one.before.id = thing.id;
    one.before.model = thing.model;
    one.before.of_the_map = true;
    std::copy_n(thing.at, 3, one.before.pose.at);
    std::copy_n(thing.turn, 4, one.before.pose.turn);
    one.before.fixed = (thing.how & LeftThing::kFixed) != 0;
    one.before.solid = (thing.how & LeftThing::kNotSolid) == 0;
    one.before.shown = (thing.how & LeftThing::kHidden) == 0;
    one.held = (thing.how & LeftThing::kHeld) != 0;
    one.touched = one.left = true;
    const auto [at, made] = held_.try_emplace(thing.number, one);
    if (made) Busy(thing.number, &at->second);
    else gone_.try_emplace(thing.id, one);   // of two that had one number at different times one is gone
  }
}

size_t HeldWorldThings::led() const {
  return static_cast<size_t>(std::count_if(held_.begin(), held_.end(), [](const auto& one) { return one.second.held; }));
}

}  // namespace gta6d
