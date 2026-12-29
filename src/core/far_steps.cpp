#include "core/far_steps.h"

#include <cmath>
#include <cstddef>

namespace gta6d {

std::vector<BodySample> WithoutFarSteps(const std::vector<BodySample>& samples) {
  std::vector<BodySample> out;
  out.reserve(samples.size());
  const auto goes = [](const BodySample& a, const BodySample& b) {
    return std::hypot(a.place[0] - b.place[0], a.place[1] - b.place[1], a.place[2] - b.place[2]) > kFarSteps;
  };
  for (size_t i = 0; i < samples.size();) {
    size_t end = i + 1;
    while (end < samples.size() && samples[end].place == samples[i].place && samples[end].heading == samples[i].heading) ++end;
    const bool waits = end < samples.size() && samples[end - 1].seconds - samples[i].seconds < kFarStandsFor &&
                       goes(samples[i], samples[end]) && (i == 0 || goes(samples[i - 1], samples[i]));
    for (size_t k = i; k < (waits ? i + 1 : end); ++k) out.push_back(samples[k]);
    i = end;
  }
  return out;
}

}  // namespace gta6d
