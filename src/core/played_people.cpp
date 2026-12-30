#include "core/played_people.h"

#include <algorithm>
#include <cmath>

namespace gta6d {

int PlayedAt(const std::vector<PlayedSpell>& spells, double seconds) {
  int who = spells.empty() ? 0 : spells.front().who;
  for (const PlayedSpell& spell : spells) {
    if (spell.from > seconds) break;
    who = spell.who;
  }
  return who;
}

bool SetDownAnew(const PlayedSpell& spell, const BodySample& before, const BodySample& now) {
  constexpr double kSoon = 10.0;   // seconds after the switch
  constexpr float kFar = 50.0f;    // metres within a tick
  if (before.seconds < spell.from || now.seconds - spell.from > kSoon) return false;
  return std::hypot(now.place[0] - before.place[0], now.place[1] - before.place[1], now.place[2] - before.place[2]) > kFar;
}

std::vector<OtherSample> PlayedWay(const std::vector<BodySample>& body, const std::vector<RecordedSeat>& rode) {
  std::vector<OtherSample> out;
  out.reserve(body.size());
  size_t next = 0;
  for (const BodySample& sample : body) {
    OtherSample one;
    one.body = sample;
    while (next < rode.size() && rode[next].seconds < sample.seconds - kSameTick) ++next;
    if (next < rode.size() && std::fabs(rode[next].seconds - sample.seconds) <= kSameTick) {
      one.seated = true;
      one.car = rode[next].car;
      one.seat = rode[next].seat;
      one.off = rode[next].off;
    }
    out.push_back(one);
  }
  return out;
}

std::vector<OtherSample> JoinedWay(const std::vector<OtherSample>& played, const std::vector<OtherSample>& followed) {
  std::vector<OtherSample> out;
  out.reserve(played.size() + followed.size());
  size_t at = 0;
  for (const OtherSample& sample : played) {
    while (at < followed.size() && followed[at].body.seconds < sample.body.seconds - kSameTick) out.push_back(followed[at++]);
    while (at < followed.size() && followed[at].body.seconds <= sample.body.seconds + kSameTick) ++at;
    out.push_back(sample);
  }
  out.insert(out.end(), followed.begin() + static_cast<std::ptrdiff_t>(at), followed.end());
  return out;
}

std::vector<size_t> OutAtTheSeat(std::vector<OtherSample>* way, const std::function<bool(double from, double until)>& moves) {
  std::vector<size_t> out;
  for (size_t begins = 0; begins < way->size();) {
    const bool seated = (*way)[begins].seated;
    const int car = (*way)[begins].car;
    size_t ends = begins;
    bool sat = false, on_a_seat = false;
    for (; ends < way->size() && (*way)[ends].seated == seated && (*way)[ends].car == car; ++ends) {
      sat = sat || !(*way)[ends].off;
      on_a_seat = on_a_seat || (*way)[ends].seat >= 0;
    }
    // Strip leading off-seat ticks (getting INTO a vehicle: door open / stepping up / climbing into the cab)
    // whenever the ped actually settles into the seat afterwards, so the recorded walk + world-space body plays
    // continuously all the way until they sit down.
    size_t arrives = begins;
    if (seated && sat) {
      while (arrives < ends && (*way)[arrives].off) ++arrives;
    }
    if (arrives - begins >= 2 && (!moves || moves((*way)[begins].body.seconds, (*way)[arrives - 1].body.seconds))) {
      for (size_t i = begins; i < arrives; ++i) {
        OtherSample& sample = (*way)[i];
        sample.seated = sample.off = false;
        sample.car = sample.seat = -1;
        out.push_back(i);
      }
    }
    // Strip trailing off-seat ticks (getting OUT of a vehicle, or standing at a door without ever sitting).
    size_t leaves = ends;
    if (seated && (sat || !on_a_seat)) {
      const size_t floor = arrives > begins && (arrives - begins >= 2) ? arrives : begins;
      while (leaves > floor && (*way)[leaves - 1].off) --leaves;
    }
    // One tick alone is none.
    if (ends - leaves >= 2 && (!moves || moves((*way)[leaves].body.seconds, (*way)[ends - 1].body.seconds))) {
      for (size_t i = leaves; i < ends; ++i) {
        OtherSample& sample = (*way)[i];
        sample.seated = sample.off = false;
        sample.car = sample.seat = -1;
        out.push_back(i);
      }
    }
    begins = ends;
  }
  return out;
}

}  // namespace gta6d
