#include "core/chute.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "core/scene_props.h"
#include "core/walk_plan.h"

namespace gta6d {
namespace {

constexpr const char* kNames[] = {"none", "worn", "opening", "open", "landing"};
constexpr double kSameMoment = 1e-6;
constexpr double kEndOfTake = 1e-3;        // seconds: a take's last moment is still in it
constexpr float kBehindTheBack = 0.17f;    // metres from the back bone to the middle of the bag
constexpr float kBagMost = 1.5f;           // a box larger than this is not the bag's
constexpr float kShoulders = 0.45f;        // metres over the body's middle
constexpr float kLinesFrom = 3.0f;         // a model this high has its lines, one lower is the canopy alone
constexpr float kLines = 5.0f;             // how long they are then
constexpr float kNearItsMiddle = 1.0f;     // an origin this near the middle of the model is under it

bool Opened(ChuteState state) { return state == ChuteState::Opening || state == ChuteState::Open || state == ChuteState::Landing; }

}  // namespace

const char* ChuteName(ChuteState state) { return kNames[static_cast<size_t>(state)]; }

bool ChuteFromName(std::string_view name, ChuteState* out) {
  for (size_t i = 0; i < std::size(kNames); ++i) {
    if (name != kNames[i]) continue;
    *out = static_cast<ChuteState>(i);
    return true;
  }
  return false;
}

ChuteState ChuteOfGame(int number, bool in_air) {
  if (number == 0) return in_air ? ChuteState::Worn : ChuteState::None;
  if (number == 1) return ChuteState::Opening;
  if (number == 2) return ChuteState::Open;
  return number == 3 ? ChuteState::Landing : ChuteState::None;
}

std::vector<ChuteKey> ChuteOfBody(const std::vector<BodySample>& samples) {
  struct Stretch {
    double from = 0, until = 0;
    ChuteState is = ChuteState::None;
  };
  std::vector<Stretch> all;
  double first = 0, last = 0;
  bool any = false;
  for (const BodySample& sample : samples) {
    if (any && !(sample.seconds > last)) continue;
    if (!any) first = sample.seconds;
    any = true;
    last = sample.seconds;
    if (all.empty() || all.back().is != sample.chute) all.push_back({last - first, last - first, sample.chute});
    if (all.size() > 1) all[all.size() - 2].until = all.back().from;
    all.back().until = last - first;
  }
  if (!(last > first)) return {};
  std::vector<ChuteKey> keys;
  for (size_t i = 0; i < all.size();) {
    if (all[i].is == ChuteState::None) {
      ++i;
      continue;
    }
    // One use of it: to the next break that is one.
    std::vector<ChuteKey> use;
    bool opened = false;
    const double from = all[i].from;
    double until = from;
    for (; i < all.size(); ++i) {
      if (all[i].is == ChuteState::None) {
        if (i + 1 < all.size() && all[i].until - all[i].from <= kChuteBreak) continue;
        break;
      }
      if (use.empty() || use.back().is != all[i].is) use.push_back({static_cast<float>(all[i].from), all[i].is});
      opened = opened || Opened(all[i].is);
      until = all[i].until;
    }
    if (!opened && until - from < kChuteFallLeast) continue;
    keys.insert(keys.end(), use.begin(), use.end());
    if (until < last - first) keys.push_back({static_cast<float>(until), ChuteState::None});
  }
  return keys;
}

ChuteState ChuteAt(const std::vector<ChuteKey>& keys, double seconds) {
  ChuteState is = ChuteState::None;
  for (const ChuteKey& key : keys) {
    if (key.at > seconds + kSameMoment) break;
    is = key.is;
  }
  return is;
}

bool ChuteSoon(const std::vector<ChuteKey>& keys, double seconds, double ahead) {
  if (ChuteAt(keys, seconds) != ChuteState::None) return true;
  return std::any_of(keys.begin(), keys.end(), [&](const ChuteKey& key) { return key.is != ChuteState::None && key.at > seconds && key.at <= seconds + ahead; });
}

ChuteMoment ChuteOfWalks(const std::vector<Walk>& walks, const std::vector<WalkBlock>& blocks, double frame, int fps, double ahead) {
  ChuteMoment out;
  for (size_t i = 0; i < walks.size() && i < blocks.size(); ++i) {
    const double seconds = (frame - blocks[i].start) / std::max(1, fps);
    if (seconds > TakeSeconds(walks[i].take) + kEndOfTake) {
      out.now = ChuteState::None;
      continue;
    }
    if (seconds >= 0) out.now = ChuteAt(walks[i].chute, seconds);
    out.soon = out.soon || ChuteSoon(walks[i].chute, seconds, ahead);
  }
  return out;
}

std::vector<ChuteKey> CutChute(const std::vector<ChuteKey>& keys, double from, double to) {
  std::vector<ChuteKey> cut;
  if (const ChuteState begins = ChuteAt(keys, from); begins != ChuteState::None) cut.push_back({0.0f, begins});
  for (const ChuteKey& key : keys) {
    if (key.at <= from + kSameMoment || key.at >= to) continue;
    cut.push_back({static_cast<float>(key.at - from), key.is});
  }
  return cut;
}

ChuteFit BagFit(const PropBox* box, const float bone[4]) {
  // Where the model's origin goes from the bone, in the body's directions.
  float at[3] = {0, -kBehindTheBack, 0};
  if (box && UsableBox(*box) && box->high[0] - box->low[0] < kBagMost && box->high[1] - box->low[1] < kBagMost && box->high[2] - box->low[2] < kBagMost) {
    for (int i = 0; i < 3; ++i) at[i] -= (box->low[i] + box->high[i]) / 2;
  }
  float q[4] = {-bone[0], -bone[1], -bone[2], bone[3]};   // back from the bone's turn
  const float length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
  if (!(length > 0.5f) || !std::isfinite(length)) {
    q[0] = q[1] = q[2] = 0;
    q[3] = 1;
  } else {
    for (float& one : q) one /= length;
  }
  const float x = q[0], y = q[1], z = q[2], w = q[3];
  const float m[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
                         {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
                         {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}};
  ChuteFit fit;
  for (int i = 0; i < 3; ++i) fit.offset[i] = m[i][0] * at[0] + m[i][1] * at[1] + m[i][2] * at[2];
  const float up = std::clamp(m[2][1], -1.0f, 1.0f);
  fit.rotation[0] = std::asin(up);
  if (std::fabs(up) < 0.9999f) {
    fit.rotation[1] = std::atan2(-m[2][0], m[2][2]);
    fit.rotation[2] = std::atan2(-m[0][1], m[1][1]);
  } else {
    fit.rotation[2] = std::atan2(m[1][0], m[0][0]);   // y and z turn about one line then: all of it is z's
  }
  return fit;
}

ChuteFit CanopyFit(const PropBox* box) {
  ChuteFit fit;
  fit.offset[2] = kShoulders;
  if (!box || !UsableBox(*box)) return fit;
  const float across = box->high[0] - box->low[0], along = box->high[1] - box->low[1], high = box->high[2] - box->low[2];
  fit.offset[2] += (high >= kLinesFrom ? 0.0f : kLines) - box->low[2];
  float middle[2] = {};
  for (int i = 0; i < 2; ++i) {
    middle[i] = (box->low[i] + box->high[i]) / 2;
    if (std::fabs(middle[i]) < kNearItsMiddle) middle[i] = 0;
  }
  if (along > across * 1.2f) {
    fit.rotation[2] = 1.57079633f;   // x goes to y, and y to where x was from
    fit.offset[0] = middle[1];
    fit.offset[1] = -middle[0];
  } else {
    fit.offset[0] = -middle[0];
    fit.offset[1] = -middle[1];
  }
  return fit;
}

}  // namespace gta6d
