#include "core/hand_looks.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

bool IsATurn(const std::array<float, 4>& turn) {
  const float square = turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2] + turn[3] * turn[3];
  return square > 0.5f && square < 1.5f;   // none is not a number
}

}  // namespace

std::vector<int> BonesOfTheHands(const int16_t* parents, const uint8_t* hands, size_t count, const int palms[2]) {
  std::vector<int> out;
  const auto add = [&](int bone) {
    if (bone >= 0 && static_cast<size_t>(bone) < count && std::find(out.begin(), out.end(), bone) == out.end()) out.push_back(bone);
  };
  for (int i = 0; i < 2; ++i) {
    if (palms[i] < 0 || static_cast<size_t>(palms[i]) >= count) continue;
    add(palms[i]);
    add(parents[palms[i]]);
  }
  for (size_t i = 0; i < count; ++i) {
    if (hands[i] != 0) add(static_cast<int>(i));
  }
  return out;
}

HandTurns TurnsOf(const RawBone* bones, size_t count, const std::vector<int>& of) {
  HandTurns out(of.size(), {NAN, NAN, NAN, NAN});
  for (size_t i = 0; i < of.size(); ++i) {
    if (of[i] < 0 || static_cast<size_t>(of[i]) >= count) continue;
    std::copy_n(bones[of[i]].turn, 4, out[i].begin());
  }
  return out;
}

float DegreesMoved(const HandTurns& then, const HandTurns& now) {
  float most = 0;
  if (then.size() != now.size()) return most;
  for (size_t i = 0; i < now.size(); ++i) {
    if (IsATurn(then[i]) && IsATurn(now[i])) most = std::max(most, DegreesApart(then[i].data(), now[i].data()));
  }
  return most;
}

int WhoseHandsNext(const std::vector<HandsDue>& all, double now, uint64_t turn) {
  int takes = -1, first = -1, moved = -1, waited = -1;
  double most_moved = 0, longest = 0;
  for (size_t i = 0; i < all.size(); ++i) {
    const HandsDue& one = all[i];
    const int is = static_cast<int>(i);
    if (one.takes && (takes < 0 || one.looked < all[static_cast<size_t>(takes)].looked)) takes = is;
    if (one.looked < 0) {
      if (first < 0 || one.away < all[static_cast<size_t>(first)].away) first = is;
      continue;
    }
    const double by = std::max(static_cast<double>(one.moved) / (one.walks ? kWalkingHandsMoved : kHandsMoved), one.falls ? 1.0 : 0.0);
    if (by >= 1 && (moved < 0 || by > most_moved)) {
      moved = is;
      most_moved = by;
    }
    const double waits = (now - one.looked) * (one.away <= kNearHands ? 2 : 1);
    if (waited < 0 || waits > longest) {
      waited = is;
      longest = waits;
    }
  }
  if (takes >= 0) return takes;
  if (first >= 0) return first;
  return moved >= 0 && turn % 2 != 0 ? moved : waited;
}

}  // namespace gta6d
