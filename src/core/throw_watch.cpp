#include "core/throw_watch.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gta6d {
namespace {

float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

}  // namespace

void ThrowWatch::GoesOff(double seconds, int blast) {
  over_ = true;
  std::memcpy(landed_.at, last_, sizeof landed_.at);
  landed_.after = static_cast<float>(std::max(0.01, seconds - thrown_));
  landed_.blast = blast;
}

void ThrowWatch::Look(double seconds, const float* at, int blast) {
  if (over_) return;
  if (at) {
    const bool lies = seen_ && Apart(at, last_) < kLiesStill;
    std::memcpy(last_, at, sizeof last_);
    seen_ = true;
    gone_at_ = -1;
    if (lies && blast != kNoBlast) GoesOff(seconds, blast);
    else if (seconds - thrown_ > kThrowFollowed) over_ = true;
    return;
  }
  if (!seen_) {
    over_ = seconds - thrown_ > kThrowComesWithin;
    return;
  }
  if (gone_at_ < 0) gone_at_ = seconds;
  if (blast != kNoBlast || seconds - gone_at_ > kBlastWithin) GoesOff(gone_at_, blast);
}

bool ThrowPlayed::Look(double since, bool there, bool blast) {
  if (over_) return false;
  seen_ = seen_ || there;
  // One that was never in the air has no explosion of its own: what is there is another's.
  if (blast && seen_) {
    over_ = went_off_ = true;
    return false;
  }
  if (!recorded_.known() || recorded_.blast == kNoBlast) {
    over_ = since > kThrowFollowed || (!seen_ && since > kThrowComesWithin);
    return false;
  }
  if (since < recorded_.after || (there && since < recorded_.after + kBlastMayBeLate)) return false;
  over_ = true;
  return true;
}

bool ThrownTo(const Landed& recorded, const float aimed[3], float to[3]) {
  const bool there = recorded.known() && Apart(recorded.at, aimed) > kRollsOn;
  std::memcpy(to, there ? recorded.at : aimed, sizeof(float) * 3);
  return there;
}

}  // namespace gta6d
