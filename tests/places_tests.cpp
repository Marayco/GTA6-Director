#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/places.h"

using namespace gta6d;

namespace {

bool Near(float a, float b, float within = 1e-3f) { return std::fabs(a - b) <= within; }

// A line in the game's axes becomes a place in the director's: x as it is, the map's y turned into -z; a name in
// quotes loses them; a preset is first in the list and may say how the camera looks at it.
void TestALineIsAPlace() {
  int skipped = -1;
  const std::vector<Place> places = ParsePlaces(
      "# a remark\n"
      "\n"
      "P1|-6956.5|-6402.9|0|Keys & Islands|Goose Key|Presets||Military Base|Mile Zero Air Station, Goose Key|0\r\n"
      "L1848|-3450.3|5626.2|0|Counties & Wilderness|Kelly County|Nature & Landmarks||\"Ambrosia Hill\"|Kelly County\n"
      "L5268|-2635.5|-4168.6|12.5|Counties & Wilderness|Leonida (unspecified)|Emergency & Government|unconfirmed|"
      "Abandoned Radar Station|\n"
      "P2|1|2|0|R|D|Presets||West|Somewhere|90\n",
      &skipped);
  CHECK(skipped == 0);
  CHECK(places.size() == 4);
  if (places.size() != 4) return;
  const Place& base = places[0];
  CHECK(base.id == "P1" && base.preset && base.name == "Military Base");
  CHECK(base.area == "Mile Zero Air Station, Goose Key" && base.region == "Keys & Islands");
  CHECK(Near(base.x, -6956.5f) && Near(base.z, 6402.9f) && base.height == 0);
  CHECK(base.has_look && Near(base.look, 0));
  const Place& hill = places[1];
  CHECK(!hill.preset && !hill.has_look && hill.name == "Ambrosia Hill" && hill.category == "Nature & Landmarks");
  CHECK(Near(hill.z, -5626.2f));
  const Place& radar = places[2];
  CHECK(radar.area == "Leonida (unspecified)");   // no area: its district stands for it
  CHECK(radar.flags == "unconfirmed" && Near(radar.height, 12.5f));
  CHECK(places[3].has_look && Near(places[3].look, 3.14159265f / 2.0f));
}

// What is not a place is passed over and counted, and the rest is read.
void TestABrokenLineIsPassedOver() {
  int skipped = 0;
  const std::vector<Place> places = ParsePlaces(
      "L1|x|2|0|R|D|C||Name|Area\n"            // no number
      "L2|1|2|0|R|D|C||Name\n"                 // too few fields
      "L3|1|2|0|R|D|C|||Area\n"                // no name
      "P4|1|2|0|R|D|C||Name|Area|north\n"     // a look that is no number
      "L5|1|2|0|R|D|C||Kept|Area\n",
      &skipped);
  CHECK(skipped == 4);
  CHECK(places.size() == 1 && places[0].name == "Kept");
}

// A search finds a place by every word typed, in its name, its area, its region or its kind.
void TestASearchFindsAPlace() {
  const std::vector<Place> places = ParsePlaces(
      "P1|-6956.5|-6402.9|0|Keys & Islands|Goose Key|Presets||Military Base|Mile Zero Air Station, Goose Key|0\n"
      "L1472|1094.9|-23.8|0|Counties & Wilderness|Vice-Dale County|Emergency & Government|enterable|"
      "National Coast Guard|Vice-Dale County\n");
  CHECK(SearchWordsOf("  Military   BASE ") == (std::vector<std::string>{"military", "base"}));
  CHECK(PlaceMatches(places[0], SearchWordsOf("military")));
  CHECK(PlaceMatches(places[0], SearchWordsOf("mile zero")));
  CHECK(PlaceMatches(places[0], SearchWordsOf("goose")));
  CHECK(!PlaceMatches(places[0], SearchWordsOf("military coast")));
  CHECK(PlaceMatches(places[1], SearchWordsOf("coast government")));
  CHECK(PlaceMatches(places[1], SearchWordsOf("")));
}

// The presets first, then the starred, then the rest, each part in the list's order.
void TestPresetsThenStarsThenTheRest() {
  const std::vector<Place> places = ParsePlaces(
      "L1|0|0|0|R|D|C||A|X\n"
      "P2|0|0|0|R|D|C||Base|X\n"
      "L3|0|0|0|R|D|C||B|X\n"
      "L4|0|0|0|R|D|C||C|X\n"
      "P5|0|0|0|R|D|C||Beach|X\n");
  CHECK(PlaceOrder(places, {0, 1, 2, 3, 4}, {}) == (std::vector<int>{1, 4, 0, 2, 3}));
  CHECK(PlaceOrder(places, {0, 1, 2, 3, 4}, {"C", "Beach"}) == (std::vector<int>{4, 1, 3, 0, 2}));
  CHECK(PlaceOrder(places, {2, 3}, {"C"}) == (std::vector<int>{3, 2}));
  CHECK(PlaceOrder(places, {9, -1}, {}).empty());
}

// The camera stands back from the place against the way it looks, up over the ground, and looks down at a person
// there; a person put there faces it.
void TestTheCameraLooksAtThePlace() {
  Place place;
  place.x = 100;
  place.z = -50;
  // Looking north (yaw 0: along -z), the camera is south of it, at +z.
  const PlaceView north = ViewOfPlace(place, 3.0f, 0.0f);
  CHECK(Near(north.position[0], 100) && Near(north.position[2], -50 + kPlaceViewBack));
  CHECK(Near(north.position[1], 3.0f + kPlaceViewUp));
  CHECK(north.pitch < -0.2f && north.pitch > -0.5f);
  // Looking west (yaw 90 degrees: along -x), the camera is east of it.
  const PlaceView west = ViewOfPlace(place, 0.0f, 3.14159265f / 2.0f);
  CHECK(Near(west.position[0], 100 + kPlaceViewBack) && Near(west.position[2], -50));
  // Where it looks is the place: along (-sin yaw, -cos yaw) from the camera.
  const float yaw = 2.2f;
  const PlaceView any = ViewOfPlace(place, 0.0f, yaw);
  CHECK(Near(any.position[0] - kPlaceViewBack * std::sin(yaw), place.x, 1e-2f));
  CHECK(Near(any.position[2] - kPlaceViewBack * std::cos(yaw), place.z, 1e-2f));
  // Nearer, lower: it looks down as steeply.
  const PlaceView near = ViewOfPlace(place, 0.0f, 0.0f, kPlaceViewBack * 0.5f);
  CHECK(Near(near.position[2], -50 + kPlaceViewBack * 0.5f) && near.position[1] < north.position[1] - 3.0f);
  CHECK(near.position[1] >= 2.5f);
  // The tries go round the place from its own look, nearest first, then nearer in.
  const std::vector<ViewTry> tries = ViewTries(0.5f);
  CHECK(tries.size() == 24);
  CHECK(Near(tries[0].yaw, 0.5f) && tries[0].back == kPlaceViewBack);
  CHECK(Near(tries[1].yaw, 0.5f + 3.14159265f / 4.0f, 1e-4f) && Near(tries[2].yaw, 0.5f - 3.14159265f / 4.0f, 1e-4f));
  CHECK(Near(tries[8].yaw, 0.5f) && Near(tries[8].back, kPlaceViewBack * 0.5f));
  CHECK(Near(tries[23].back, kPlaceViewBack * 0.25f));
  CHECK(Near(FacingTheCamera(0.0f), 3.14159265f, 1e-4f));
  CHECK(Near(FacingTheCamera(3.0f), 3.0f - 3.14159265f, 1e-4f));
}

// A place on a tower is landed on the street beside it; a lower roof, a slope and water stay as they are.
void TestATowerIsLandedBeside() {
  const std::vector<GroundAround> ring = GroundRing();
  CHECK(ring.size() == 24);
  CHECK(Near(std::sqrt(ring[0].dx * ring[0].dx + ring[0].dz * ring[0].dz), 15.0f));
  CHECK(Near(std::sqrt(ring[23].dx * ring[23].dx + ring[23].dz * ring[23].dz), 45.0f));
  const auto street = [&](float everywhere) {
    std::vector<GroundAround> around = ring;
    for (GroundAround& spot : around) {
      spot.found = true;
      spot.height = everywhere;
    }
    return around;
  };
  // Leonida Point: the helipad at 145.8 m, the street at 4 m; other towers around at 60 to 120 m.
  std::vector<GroundAround> downtown = street(80.0f);
  downtown[3].height = 120.0f;
  downtown[11].height = 4.2f;    // 30 m out
  downtown[18].height = 4.0f;    // 45 m out: the lowest
  downtown[20].height = 5.0f;    // 45 m, within kStreetRise
  CHECK(StreetBeside(145.8f, downtown) == 11);
  // The coast guard's roof at 12.6 m over a quay at 4 m: under kTowerRise, it stays.
  CHECK(StreetBeside(12.6f, street(4.0f)) == -1);
  // A slope: the place 6 m over its foot.
  CHECK(StreetBeside(30.0f, street(24.0f)) == -1);
  // Water around: no street there, the river's bed is no street.
  std::vector<GroundAround> river = street(-6.0f);
  for (GroundAround& spot : river) spot.water = true;
  CHECK(StreetBeside(20.0f, river) == -1);
  // Nothing found around: the place itself.
  CHECK(StreetBeside(145.0f, ring) == -1);
}

// The list the plugin carries: the presets on top, the Military Base the first of them, and Kerosene's places.
void TestTheListThePluginCarries() {
  std::ifstream file("data/places.txt", std::ios::binary);
  CHECK(file.good());
  std::stringstream text;
  text << file.rdbuf();
  int skipped = -1;
  const std::vector<Place> places = ParsePlaces(text.str(), &skipped);
  CHECK(skipped == 0);
  CHECK(places.size() > 1400);
  if (places.empty()) return;
  CHECK(places[0].preset && places[0].name == "Military Base" && places[0].has_look);
  int presets = 0;
  bool after = false;
  bool in_order = true;
  for (const Place& place : places) {
    if (place.preset) {
      ++presets;
      in_order = in_order && !after;
    } else {
      after = true;
    }
  }
  CHECK(presets >= 1 && in_order);
  // Every place is somewhere in Leonida: well inside the game's map.
  for (const Place& place : places) CHECK(std::fabs(place.x) < 12000 && std::fabs(place.z) < 12000);
}

}  // namespace

int main() {
  TestALineIsAPlace();
  TestABrokenLineIsPassedOver();
  TestASearchFindsAPlace();
  TestPresetsThenStarsThenTheRest();
  TestTheCameraLooksAtThePlace();
  TestATowerIsLandedBeside();
  TestTheListThePluginCarries();
  return test::Finish("places_tests");
}
