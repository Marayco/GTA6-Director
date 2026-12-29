#include "core/street_watch.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

#include "core/drive_plan.h"
#include "core/police_car.h"
#include "core/recorded_scene.h"

namespace gta6d {
namespace {

constexpr float kSamePlace = 0.05f;    // metres
constexpr float kSitsWithin = 2.5f;    // metres along the ground from a vehicle's middle, and
constexpr float kSitsUpTo = 2.0f;      // so many over or under it
constexpr float kWay = 0.3f;           // metres: a shorter one does not say which way it went
constexpr float kGoesAlong = 0.8f;     // of its way go the way it faces: with its wheels turned as far as they go it is 0.9
constexpr float kTellsATurn = 1.0f;    // metres: one that has not gone as far has turned by less than its way goes askew of how it faces, and
constexpr float kOnItsWheels = 0.94f;  // of that way go the way it faces: recorded ones that turn as they pull out are up to 20 degrees off it
constexpr double kRound = 6.283185307179586;   // radians
constexpr double kPlacesApart = 0.03;  // seconds: the first looks of a recording are one a tick
// TiltOnTheWay. Held against the vehicles of recorded films, whose own tilt was read: half of those on a slope come within a third of
// a degree. Between one look and the next alone, a height that is off by 3 cm would nod by three degrees and more.
constexpr float kSlopeWithin = 5.0f;   // metres of the way to both sides say how it rises: more rounds off the top of a hill
constexpr float kSaysNoSlope = 0.25f;  // square metres: places that are spread by this little say as much of it as the first tilt that was read
constexpr float kEasedOver = 5.0f;     // metres from where it was read, and
constexpr double kEasedFor = 0.3;      // seconds, whichever is longer

float Along(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[2] - b[2]); }
float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// How far the way rises for each metre toward `heading` at one of its places: the line through it and those around it, the nearer ones
// counting more.
float RiseAt(const std::vector<const float*>& way, size_t of, float heading, float otherwise) {
  const float* here = way[of];
  float within = kSlopeWithin;   // and one place more to each side at the least, however fast it went
  if (of > 0) within = std::max(within, 2 * Along(way[of - 1], here));
  if (of + 1 < way.size()) within = std::max(within, 2 * Along(way[of + 1], here));
  const float to_x = -std::sin(heading), to_z = -std::cos(heading);
  float all = 0, ahead = 0, up = 0, spread = 0, rises = 0;
  const auto add = [&](const float* place) {
    const float counts = 1 - Along(place, here) / within;
    if (counts <= 0) return false;   // the way has left it there: one that comes by again later is another road
    const float x = (place[0] - here[0]) * to_x + (place[2] - here[2]) * to_z, y = place[1] - here[1];
    all += counts;
    ahead += counts * x;
    up += counts * y;
    spread += counts * x * x;
    rises += counts * x * y;
    return true;
  };
  for (size_t i = of; i < way.size() && add(way[i]); ++i) {}
  for (size_t i = of; i-- > 0 && add(way[i]);) {}
  spread -= ahead * ahead / all;
  rises -= ahead * up / all;
  return (rises + kSaysNoSlope * otherwise) / (spread + kSaysNoSlope);
}

// How much of the tilt it was read with it has so many seconds and metres from there: 1 all of it.
float Eased(double seconds, float off) {
  const float near = std::clamp(std::max(1 - off / kEasedOver, static_cast<float>(1 - seconds / kEasedFor)), 0.0f, 1.0f);
  return near * near * (3 - 2 * near);
}

void Tilt(WasThere* was, const float turn[3], float share) {
  was->pitch += (turn[0] - was->pitch) * share;
  was->lean += (turn[1] - was->lean) * share;
}

// Whether all of the way from the place `from` of `was`, over those before `end`, to `at` goes across one that faces `heading` there. On its
// wheels none does.
bool GoesAcross(const std::vector<WasThere>& was, size_t from, size_t end, const float* at, float heading) {
  bool across = false;
  for (size_t i = end; i-- > from;) {
    const float way = Along(was[i].at, at);
    if (way < kWay) continue;
    across = std::fabs(std::sin(heading) * (at[0] - was[i].at[0]) + std::cos(heading) * (at[2] - was[i].at[2])) < kGoesAlong * way;
    if (!across) break;
    at = was[i].at;
  }
  return across;
}

// Whether one that faces `heading` at `at` came there from the place `from` of `was` on its wheels, forwards or backwards, and may have turned
// on the way: by the last of it. A push that goes nearly the way it faces looks the same.
bool DroveIn(const std::vector<WasThere>& was, size_t from, const float* at, float heading) {
  for (size_t i = was.size(); i-- > from;) {
    const float way = Along(was[i].at, at);
    if (way < kTellsATurn) continue;
    return std::fabs(std::sin(heading) * (at[0] - was[i].at[0]) + std::cos(heading) * (at[2] - was[i].at[2])) >= kOnItsWheels * way;
  }
  return false;
}

}  // namespace

void SomebodyIn(std::vector<Placed>* all, const std::vector<Placed>& people, float within) {
  for (Placed& vehicle : *all) {
    vehicle.somebody = vehicle.away <= within && std::any_of(people.begin(), people.end(), [&](const Placed& one) {
      const float x = one.at[0] - vehicle.at[0], z = one.at[2] - vehicle.at[2];
      return x * x + z * z <= kSitsWithin * kSitsWithin && std::fabs(one.at[1] - vehicle.at[1]) <= kSitsUpTo;
    });
  }
}

bool StreetWatch::One::Hit() const { return stood_for >= kParkedFor && Along(at, stood) < kPushedUpTo; }

void StreetWatch::Begin(One* one, double seconds, const Placed& placed) {
  one->was.assign(1, Stay{seconds, seconds, {placed.at[0], placed.at[1], placed.at[2]}, placed.away});
  one->cut = false;
  std::memcpy(one->stood, placed.at, sizeof one->stood);
  one->still_since = one->moved = seconds;
  one->stood_for = 0;
  one->moves = one->drives = false;
}

void StreetWatch::Look(double seconds, const std::vector<Placed>& all, const std::vector<std::array<float, 3>>& from) {
  driving_.clear();
  for (auto& [number, one] : all_) one.here = false;
  const auto in_reach_before = [&](const float at[3]) {
    return seconds - looked_ <= kCameBetween && std::any_of(looked_from_.begin(), looked_from_.end(), [&](const auto& was) { return Apart(at, was.data()) <= kCameWithin; });
  };
  for (const Placed& placed : all) {
    if (const auto [since, first_time] = since_.try_emplace(placed.number); first_time) since->second = {seconds, in_reach_before(placed.at)};
    if (!std::isfinite(placed.at[0] + placed.at[1] + placed.at[2])) continue;
    const auto [found, fresh] = all_.try_emplace(placed.number);
    One& one = found->second;
    const double since = seconds - one.seconds;
    if (fresh || std::exchange(one.out_of_sight, false)) {
      Begin(&one, seconds, placed);
    } else if (since > 0) {
      if (Apart(placed.at, one.at) > kVehicleFastest * since + kPushedUpTo) {
        Begin(&one, seconds, placed);   // the game put it elsewhere
      } else if (Moves(Along(placed.at, one.at) / static_cast<float>(since))) {
        if (!one.moves) one.stood_for = one.seconds - one.still_since;
        one.moves = true;
        one.moved = seconds;
        one.drives = one.drives || Along(placed.at, one.stood) >= kWentOff;
      } else if (!one.moves || seconds - one.moved >= kStandsAfter) {
        if (one.moves) one.still_since = seconds;
        one.moves = one.drives = false;
        std::memcpy(one.stood, placed.at, sizeof one.stood);
      }
      if (Apart(placed.at, one.was.back().at) <= kSamePlace) {
        one.was.back().until = seconds;
      } else {
        if (one.was.size() >= kMostPlaces) {
          one.was.erase(one.was.begin(), one.was.begin() + kMostPlaces / 4);   // the rest is moved up: not with each look
          one.cut = one.cut || !one.followed;
        }
        one.was.push_back({seconds, seconds, {placed.at[0], placed.at[1], placed.at[2]}, placed.away});
      }
    }
    one.here = true;
    if (fresh || since > 0) one.seconds = seconds;
    std::memcpy(one.at, placed.at, sizeof one.at);
    one.away = placed.away;
    one.somebody = placed.somebody;
    one.police = placed.police;
    one.drove = one.drove || one.drives;
    if (one.drives && !one.never && !one.Hit()) driving_.push_back(placed.number);
  }
  for (auto it = all_.begin(); it != all_.end();) {
    if (it->second.here) {
      ++it;
      continue;
    }
    Count(it->second, &told_);
    it = all_.erase(it);
  }
  looked_from_ = from;
  looked_ = seconds;
}

StreetWatch::Since StreetWatch::SinceWhen(uint32_t number) const {
  const auto found = since_.find(number);
  return found == since_.end() ? Since{} : found->second;
}

std::vector<StreetWatch::Due> StreetWatch::Whom(Which which, uint64_t tick, uint64_t again, const std::vector<Name>& followed, float within,
                                                size_t most) {
  struct Wanted {
    uint32_t number;
    One* one;
  };
  std::vector<Wanted> wanted;
  for (auto& [number, one] : all_) {
    if (one.never || one.out_of_sight || tick < one.next || !(one.away <= within)) continue;
    if (which == Which::Driving ? !one.drives : which == Which::Occupied && (one.drives || !one.somebody)) continue;
    if (one.name != Name{} && std::binary_search(followed.begin(), followed.end(), one.name)) {
      Follow(&one, one.away);
      continue;
    }
    wanted.push_back({number, &one});
  }
  std::sort(wanted.begin(), wanted.end(), [&](const Wanted& a, const Wanted& b) {
    if (which == Which::Occupied && a.one->next != b.one->next) return a.one->next < b.one->next;
    if (which == Which::All && a.one->police != b.one->police) return a.one->police;
    return a.one->away != b.one->away ? a.one->away < b.one->away : a.number < b.number;
  });
  if (wanted.size() > most) wanted.resize(most);
  std::vector<Due> out;
  for (const Wanted& asked : wanted) {
    One& one = *asked.one;
    one.next = tick + again;
    out.push_back({asked.number, one.name, {one.at[0], one.at[1], one.at[2]}, one.drives, one.Hit()});
  }
  return out;
}

void StreetWatch::Named(uint32_t number, const Name& name) {
  if (const auto found = all_.find(number); found != all_.end()) found->second.name = name;
}
void StreetWatch::Soon(uint32_t number) {
  if (const auto found = all_.find(number); found != all_.end()) found->second.next = 0;
}
void StreetWatch::Never(uint32_t number) {
  if (const auto found = all_.find(number); found != all_.end()) found->second.never = true;
  driving_.erase(std::remove(driving_.begin(), driving_.end(), number), driving_.end());
}
void StreetWatch::Follow(One* one, float from) {
  if (!std::exchange(one->followed, true)) one->from_away = from;
}
void StreetWatch::Follows(uint32_t number, float from) {
  if (const auto found = all_.find(number); found != all_.end()) Follow(&found->second, from);
}
void StreetWatch::NoRoom(uint32_t number) {
  if (const auto found = all_.find(number); found != all_.end()) found->second.no_room = true;
}

void StreetWatch::OutOfSight(const float at[3]) {
  for (auto& [number, one] : all_) one.out_of_sight = one.out_of_sight || Apart(one.at, at) <= kSamePlace;
}

bool StreetWatch::DrivesAt(const float at[3]) const {
  return std::any_of(driving_.begin(), driving_.end(), [&](uint32_t number) { return Apart(all_.at(number).at, at) <= kSamePlace; });
}

uint32_t StreetWatch::At(const float at[3]) const {
  for (const auto& [number, one] : all_) {
    if (Apart(one.at, at) <= kSamePlace) return number;
  }
  return 0;
}

StreetWatch::Off StreetWatch::WentOff(uint32_t number) const {
  const auto found = all_.find(number);
  if (found == all_.end() || found->second.never || found->second.cut) return {};
  const std::vector<Stay>& was = found->second.was;
  const auto gone = std::find_if(was.begin(), was.end(), [&](const Stay& stay) { return Along(stay.at, was.front().at) >= kWentOff; });
  if (gone == was.end() || std::prev(gone)->until - was.front().from < kParkedFor) return {};
  return {std::prev(gone)->until, gone->from};
}

std::vector<WasThere> StreetWatch::Before(uint32_t number, double seconds, float heading, bool nobody) const {
  std::vector<WasThere> out;
  std::vector<size_t> parked;   // the last place of each stay for kParkedFor
  const auto found = all_.find(number);
  if (found == all_.end() || found->second.never) return out;
  const One& one = found->second;
  for (const Stay& stay : one.was) {
    const bool stands = stay.until - stay.from >= kPlaceEvery;
    const auto add = [&](double at) {
      if (at > seconds - kPlacesApart || (!out.empty() && at - out.back().seconds < kPlacesApart)) return;
      out.push_back({at, {stay.at[0], stay.at[1], stay.at[2]}, heading, stands, stay.away});
    };
    for (double at = stay.from; at < stay.until; at += kPlaceEvery) add(at);
    add(stay.until);
    if (stay.until - stay.from >= kParkedFor && !out.empty()) parked.push_back(out.size() - 1);
  }
  // Each faces the next or away from it, from the last one back: the one of the two that is nearer to how it stood there, as it may have
  // backed out of a drive before it went off. Where it did not go far enough to tell it faces as it did there. So does one that stood and
  // was pushed: which way it went from there says nothing of how it faced. The traffic the game took the people out of drives with nobody
  // at its wheel: that one was not pushed.
  const float* next = one.at;
  size_t end = out.size();
  const auto back_to = [&](size_t from, bool pushed) {
    while (end > from) {
      WasThere& was = out[--end];
      if (!pushed && Along(was.at, next) >= kWay) {
        const float x = next[0] - was.at[0], z = next[2] - was.at[2];
        const bool backwards = -std::sin(heading) * x - std::cos(heading) * z < 0;
        heading = backwards ? std::atan2(x, z) : std::atan2(-x, -z);
        next = was.at;
      }
      was.heading = heading;
    }
    if (pushed) next = out[from].at;
  };
  for (; !parked.empty(); parked.pop_back()) {
    const size_t from = parked.back();
    const bool hit = nobody && end == out.size() && Along(out[from].at, one.at) < kPushedUpTo && !DroveIn(out, from, one.at, heading);
    back_to(from, hit || GoesAcross(out, from, end, next, heading));
  }
  back_to(0, false);
  return out;
}

void TiltOnTheWay(std::vector<WasThere>* places, const WasRead& now, const WasRead* left) {
  std::vector<const float*> way;   // each place once, however long it stood there
  std::vector<size_t> of;          // where each of `places` is in it
  for (const WasThere& was : *places) {
    if (way.empty() || std::memcmp(way.back(), was.at, sizeof was.at) != 0) way.push_back(was.at);
    of.push_back(way.size() - 1);
  }
  way.push_back(now.at);
  const float as_followed = std::tan(std::clamp(now.turn[0], -kMostLandPitch, kMostLandPitch));
  float pitch = 0, off = 0;
  for (size_t i = places->size(); i-- > 0;) {
    WasThere& was = (*places)[i];
    if (i + 1 == places->size() || of[i] != of[i + 1]) {
      pitch = std::clamp(std::atan(RiseAt(way, of[i], was.heading, as_followed)), -kMostLandPitch, kMostLandPitch);
      off = std::max(off, Along(was.at, now.at));
    }
    was.pitch = pitch;
    was.lean = 0;
    Tilt(&was, now.turn, Eased(now.seconds - was.seconds, off));
  }
  if (!left) return;
  off = 0;
  for (WasThere& was : *places) {
    if (was.seconds <= left->seconds) continue;
    off = std::max(off, Along(was.at, left->at));
    // The less the nearer it is to now: one that did not go far in between is near to both.
    const double since = was.seconds - left->seconds;
    Tilt(&was, left->turn, Eased(since, off) * static_cast<float>(1 - since / (now.seconds - left->seconds)));
  }
}

void TurnOnTheWay(std::vector<WasThere>* places, const WasRead& stood, const WasRead& now) {
  std::vector<float> gone;   // metres of its way
  float all = 0;
  const float* at = stood.at;
  for (const WasThere& was : *places) {
    if (was.seconds > stood.seconds) {
      all += Apart(at, was.at);
      at = was.at;
    }
    gone.push_back(all);
  }
  all += Apart(at, now.at);
  const double turned = std::remainder(static_cast<double>(now.turn[2]) - stood.turn[2], kRound);
  for (size_t i = 0; i < places->size(); ++i) {
    (*places)[i].heading = static_cast<float>(std::remainder(stood.turn[2] + (all > 0 ? turned * gone[i] / all : 0), kRound));
  }
}

void StreetWatch::Clear() {
  all_.clear();
  since_.clear();
  looked_from_.clear();
  driving_.clear();
  told_ = {};
}

void StreetWatch::Count(const One& one, Told* to) {
  if (!one.drove || one.never) return;
  ++to->drove;
  if (one.followed) {
    to->nearest = to->followed == 0 ? one.from_away : std::min(to->nearest, one.from_away);
    to->farthest = std::max(to->farthest, one.from_away);
    to->late += one.cut ? 1 : 0;
    ++to->followed;
  } else if (one.no_room) {
    ++to->no_room;
  }
}

StreetWatch::Told StreetWatch::told() const {
  Told now = told_;
  for (const auto& [number, one] : all_) Count(one, &now);
  return now;
}

}  // namespace gta6d
