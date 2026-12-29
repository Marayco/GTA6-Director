#include "core/lead_bodies.h"

#include <algorithm>
#include <cstddef>
#include <utility>

#include "core/leads.h"
#include "core/model_key.h"
#include "core/picture_place.h"
#include "core/walk_plan.h"

namespace gta6d {
namespace {

constexpr double kJustAfter = 0.001;   // seconds

double First(const SeenBody& body) { return body.up.front().body.seconds; }
double Last(const SeenBody& body) { return body.up.back().body.seconds; }
double Length(const SeenBody& body) { return body.up.empty() ? -1 : Last(body) - First(body); }

// The times it was there, each from its first look to its last.
std::vector<std::pair<double, double>> Times(const SeenBody& body) {
  std::vector<std::pair<double, double>> times;
  for (const OtherSample& sample : body.up) {
    const double at = sample.body.seconds;
    if (times.empty() || at - times.back().second > kOtherMostGap) times.push_back({at, at});
    else times.back().second = at;
  }
  return times;
}

// One was there beside the other, but for the moment in which the game changes one for the other. By the times, not by the
// ticks: one in a vehicle far off is looked at with every third.
bool Beside(const SeenBody& a, const SeenBody& b) {
  double together = 0;
  for (const auto& [from, until] : Times(a)) {
    for (const auto& [since, to] : Times(b)) together += std::max(0.0, std::min(until, to) - std::max(from, since));
  }
  return together >= std::min(kTwoPeopleFrom, std::min(Length(a), Length(b)) / 2);
}

}  // namespace

std::vector<LeadBody> BodiesOfALead(const std::vector<SeenBody>& bodies, bool played) {
  std::vector<LeadBody> out(bodies.size());
  if (bodies.size() < 2 && !played) return out;
  std::vector<size_t> order(bodies.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return Length(bodies[a]) > Length(bodies[b]); });
  std::vector<size_t> lead;
  for (const size_t i : order) {
    const bool first = lead.empty() && !played;
    const bool alone = std::none_of(lead.begin(), lead.end(), [&](size_t other) { return Beside(bodies[i], bodies[other]); });
    out[i].goes_on = first || (!played && alone && Length(bodies[i]) >= kOtherLeastSeconds);
    if (out[i].goes_on) lead.push_back(i);
  }
  for (size_t i = 0; i < bodies.size(); ++i) {
    const SeenBody& body = bodies[i];
    if (body.up.empty()) continue;
    if (!out[i].goes_on) {
      out[i].kept = Length(body) >= kOtherLeastSeconds;
      out[i].from = First(body);
      if (!body.died) out[i].until = Last(body) + kJustAfter;
      continue;
    }
    for (const size_t other : lead) {
      if (other == i || bodies[other].up.empty()) continue;
      if (First(bodies[other]) < First(body)) out[i].from = First(body);   // before that it was put away, and the other the lead
      if (body.died) continue;   // it lies where it fell
      for (const OtherSample& sample : bodies[other].up) {
        const double at = sample.body.seconds;
        if (at <= std::max(First(body), Last(body) - kTwoPeopleFrom)) continue;
        if (out[i].until < 0 || at < out[i].until) out[i].until = at;
        break;
      }
    }
  }
  return out;
}

void SetThere(const LeadBody& there, double first, OtherTrack* track) {
  if (there.from >= first) track->since = there.from - first;
  if (there.until >= first) track->until = there.until - first;
}

std::vector<int> LeadsLeftOver(const Shot& shot, const std::vector<int>& company, int person, const std::vector<int>& made) {
  const auto among = [](const std::vector<int>& ids, int id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
  std::vector<uint64_t> leads;   // of the new recording
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Actor || !(item.id == person ? item.stands_in : among(made, item.id))) continue;
    if (IsLeadModel(ModelKey(item.kit))) leads.push_back(ModelKey(item.kit));
  }
  std::vector<int> left;
  for (const Item& item : shot.items) {
    if (!among(company, item.id) || item.id == person || among(made, item.id)) continue;
    const bool to_do = item.custom || !item.clips.empty() || !item.pose.empty() ||
                       std::any_of(item.walks.begin(), item.walks.end(), [](const Walk& walk) { return !IsTake(walk); });
    if (!to_do && std::find(leads.begin(), leads.end(), ModelKey(item.kit)) != leads.end()) left.push_back(item.id);
  }
  return left;
}

}  // namespace gta6d
