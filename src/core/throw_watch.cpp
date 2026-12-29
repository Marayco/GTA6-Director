#include "core/throw_watch.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gta6d {
namespace {

float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

}  // namespace

void ThrowWatch::GoesOff(const Blast& blast) {
  over_ = true;
  std::memcpy(landed_.at, blast.at, sizeof landed_.at);
  landed_.after = static_cast<float>(std::max(0.01, blast.seconds - thrown_));
  landed_.blast = blast.kind;
}

void ThrowWatch::Look(double seconds, const float* at, const Blast* blast) {
  if (over_) return;
  if (blast) {
    seen_ = true;
    GoesOff(*blast);
    return;
  }
  if (at) {
    lies_ = seen_ && Apart(at, last_) < kLiesStill;
    std::memcpy(last_, at, sizeof last_);
    seen_ = true;
    gone_at_ = -1;
    if (seconds - thrown_ > kThrowFollowed) over_ = true;
    return;
  }
  if (!seen_) {
    over_ = seconds - thrown_ > kThrowComesWithin;
    return;
  }
  if (gone_at_ < 0) gone_at_ = seconds;
  if (seconds - gone_at_ <= kBlastWithin || seconds - thrown_ <= kFuseBurns) return;
  Blast unseen;
  unseen.seconds = gone_at_;
  std::memcpy(unseen.at, last_, sizeof last_);
  GoesOff(unseen);
}

}  // namespace gta6d
