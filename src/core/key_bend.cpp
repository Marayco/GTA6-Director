#include "core/key_bend.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

float CleanReach(float reach) { return std::isfinite(reach) && reach > 0 ? std::clamp(reach, kLeastReach, 1.0f) : 0.0f; }

// One coordinate of the curve through four points, `s` of the way along it.
double Along(double a, double b, double c, double d, double s) {
  const double r = 1.0 - s;
  return r * r * r * a + 3.0 * r * r * s * b + 3.0 * r * s * s * c + s * s * s * d;
}

// How far along the curve its time is `u` (0 to 1). The time only ever rises between handles that reach no further than the
// other key, so halving always finds it; the steps by the slope only get there sooner.
double WhereTimeIs(double out_reach, double in_reach, double u) {
  const double b = out_reach, c = 1.0 - in_reach;
  double least = 0.0, most = 1.0, s = u;
  for (int i = 0; i < 60; ++i) {
    const double off = Along(0.0, b, c, 1.0, s) - u;
    if (std::fabs(off) < 1e-12) break;
    (off > 0 ? most : least) = s;
    const double r = 1.0 - s;
    const double rise = 3.0 * r * r * b + 6.0 * r * s * (c - b) + 3.0 * s * s * (1.0 - c);
    const double next = rise > 1e-9 ? s - off / rise : -1.0;
    s = next > least && next < most ? next : 0.5 * (least + most);
  }
  return s;
}

}  // namespace

KeyBend CleanBend(KeyBend bend) {
  bend.in_reach = std::isfinite(bend.in_slope) ? CleanReach(bend.in_reach) : 0.0f;
  bend.out_reach = std::isfinite(bend.out_slope) ? CleanReach(bend.out_reach) : 0.0f;
  if (bend.in_reach == 0) bend.in_slope = 0;
  if (bend.out_reach == 0) bend.out_slope = 0;
  return bend;
}

double BendAt(const BendSpan& span, double at) {
  if (!(span.length > 0) || at <= 0) return span.from;
  if (at >= span.length) return span.to;
  const double s = WhereTimeIs(span.out_reach, span.in_reach, at / span.length);
  return Along(span.from, span.from + span.out_slope * span.out_reach * span.length,
               span.to - span.in_slope * span.in_reach * span.length, span.to, s);
}

void CutBend(const BendSpan& span, double at, BendSpan* before, BendSpan* after) {
  *before = *after = span;
  const double u = std::clamp(at / span.length, 1e-6, 1.0 - 1e-6);
  const double s = WhereTimeIs(span.out_reach, span.in_reach, u);
  const auto mix = [s](double a, double b) { return a + (b - a) * s; };
  // The points a curve is cut by, once for the time and once for the value.
  struct Cut {
    double ab, bc, cd, abc, bcd, middle;
  };
  const auto cut = [&](double a, double b, double c, double d) {
    Cut p{mix(a, b), mix(b, c), mix(c, d), 0, 0, 0};
    p.abc = mix(p.ab, p.bc);
    p.bcd = mix(p.bc, p.cd);
    p.middle = mix(p.abc, p.bcd);
    return p;
  };
  const Cut t = cut(0.0, span.out_reach, 1.0 - span.in_reach, 1.0);
  const Cut v = cut(span.from, span.from + span.out_slope * span.out_reach * span.length,
                    span.to - span.in_slope * span.in_reach * span.length, span.to);
  before->to = after->from = v.middle;
  before->length = u * span.length;
  after->length = span.length - before->length;
  before->out_reach = std::clamp(t.ab / u, static_cast<double>(kLeastReach), 1.0);
  before->in_reach = std::clamp((u - t.abc) / u, static_cast<double>(kLeastReach), 1.0);
  after->out_reach = std::clamp((t.bcd - u) / (1.0 - u), static_cast<double>(kLeastReach), 1.0);
  after->in_reach = std::clamp((1.0 - t.cd) / (1.0 - u), static_cast<double>(kLeastReach), 1.0);
  // Each slope from where its handle ends: also right where the curve is upright, or a reach was as short as one gets.
  before->out_slope = (v.ab - span.from) / (before->out_reach * before->length);
  before->in_slope = (v.middle - v.abc) / (before->in_reach * before->length);
  after->out_slope = (v.bcd - v.middle) / (after->out_reach * after->length);
  after->in_slope = (span.to - v.cd) / (after->in_reach * after->length);
}

}  // namespace gta6d
