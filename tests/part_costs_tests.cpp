// What each part of the plugin's frame costs (core/part_costs.h).

#include <cmath>
#include <string>

#include "core/part_costs.h"
#include "check.h"

using namespace gta6d;

namespace {

bool Near(double a, double b) { return std::fabs(a - b) < 1e-9; }

void EachPartKeepsItsOwnTimes() {
  PartCosts costs;
  costs.Add("cast", 0.2);
  costs.Add("scenes", 1.0);
  costs.Add("cast", 0.6);
  const PartCost* cast = costs.Of("cast");
  CHECK(cast != nullptr);
  CHECK(cast->runs == 2);
  CHECK(Near(cast->last_ms, 0.6));
  CHECK(Near(cast->worst_ms, 0.6));
  CHECK(Near(cast->total_ms, 0.8));
  // The average starts at the first time and moves a 32nd of the way to each one after it.
  CHECK(Near(cast->average_ms, 0.2 + (0.6 - 0.2) / 32.0));
  CHECK(costs.Of("walks") == nullptr);
}

void TheCostliestComesFirst() {
  PartCosts costs;
  costs.Add("a", 0.1);
  costs.Add("b", 2.0);
  costs.Add("c", 0.5);
  costs.Add("a", 3.0);
  const std::vector<PartCost> sorted = costs.Sorted();
  CHECK(sorted.size() == 3);
  CHECK(std::string(sorted[0].name) == "a");
  CHECK(std::string(sorted[1].name) == "b");
  CHECK(std::string(sorted[2].name) == "c");
  costs.Clear();
  CHECK(costs.Sorted().empty());
}

// A name made at run time is the same part as the literal of the same text.
void ANameIsItsText() {
  PartCosts costs;
  costs.Add("wardrobe", 1.0);
  const std::string made = std::string("ward") + "robe";
  costs.Add(made.c_str(), 1.0);
  CHECK(costs.Sorted().size() == 1);
  CHECK(costs.Of("wardrobe")->runs == 2);
}

}  // namespace

int main() {
  EachPartKeepsItsOwnTimes();
  TheCostliestComesFirst();
  ANameIsItsText();
  return test::Finish("part_costs_tests");
}
