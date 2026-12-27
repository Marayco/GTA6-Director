#include "core/picture_place.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace gta6d {

std::vector<BodySample> WhereItWasSeen(std::vector<BodySample> path, const std::vector<PlayedView>& views) {
  if (views.empty()) return path;
  for (BodySample& sample : path) {
    auto view = std::lower_bound(views.begin(), views.end(), sample.seconds, [](const PlayedView& one, double seconds) { return one.frame < seconds; });
    if (view == views.end() || (view != views.begin() && sample.seconds - (view - 1)->frame < view->frame - sample.seconds)) --view;
    const float* at = view->position;
    if (std::hypot(at[0] - sample.place[0], at[1] - sample.place[1], at[2] - sample.place[2]) < kPictureElsewhere) continue;
    for (size_t i = 0; i < 3; ++i) sample.place[i] = at[i];
  }
  return path;
}

double SeenTogether(const std::vector<OtherSample>& one, const std::vector<OtherSample>& other) {
  double together = 0, before = 0;
  bool were = false;
  size_t at = 0;
  for (const OtherSample& sample : one) {
    const double now = sample.body.seconds;
    while (at < other.size() && other[at].body.seconds < now - kSameTick) ++at;
    const bool are = at < other.size() && other[at].body.seconds <= now + kSameTick;
    if (are && were && now - before <= kOtherMostGap) together += now - before;
    were = are;
    before = now;
  }
  return together;
}

}  // namespace gta6d
