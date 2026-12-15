// The World page's weathers (core/weather_kinds.h).

#include "core/weather_kinds.h"

#include <cctype>
#include <cstring>
#include <set>
#include <string>

#include "check.h"
#include "core/model_key.h"

using namespace gta6d;

int main() {
  CHECK(kWeatherKindCount == 33);
  std::set<std::string> ids, labels;
  for (const WeatherKind& kind : kWeatherKinds) {
    CHECK(kind.id && kind.id[0]);
    CHECK(kind.label && kind.label[0]);
    // The game hashes the name as it is written here: lower case, no spaces.
    for (const char* c = kind.id; *c; ++c) CHECK(*c == '_' || std::islower(static_cast<unsigned char>(*c)));
    CHECK(ids.insert(kind.id).second);
    CHECK(labels.insert(kind.label).second);
  }
  // The hash the game gave back as its weather after "am_clear" was set (2026-12-15).
  CHECK(Joaat("am_clear") == 0xCF3A0F21u);
  CHECK(ids.count("am_clear") == 1 && ids.count("am_heavyrain") == 1 && ids.count("am_fog") == 1);
  return test::Finish("weather_kinds_tests");
}
