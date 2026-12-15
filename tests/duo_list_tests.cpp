// The game's scenes for two (core/duo_list.h): the list, and where the two stand.

#include "core/duo_list.h"

#include <cmath>
#include <fstream>
#include <sstream>

#include "check.h"
#include "core/duo_acts.h"

using namespace gta6d;

namespace {

bool Near(float a, float b) { return std::fabs(a - b) < 0.001f; }

void TheListIsRead() {
  const auto duos = ParseDuos("# a comment\n"
                              "Sofa|Talking|0xF4DD2DA1|0x77D283F2|0.7|side\r\n"
                              "\n"
                              "Standing|Opposite|0x00000010|0x00000020|1.2|face\n"
                              "Sofa|Talking|0x00000001|0x00000002|0.5|side\n"     // the same pair twice: once
                              "Sofa|No scene|0x0|0x77D283F2|0.7|side\n"
                              "Sofa|No distance|0xF4DD2DA1|0x77D283F2|0|side\n"
                              "Sofa|Far|0xF4DD2DA1|0x77D283F2|12|side\n"
                              "Sofa|How|0xF4DD2DA1|0x77D283F2|0.7|upside\n"
                              "Sofa|Short|0xF4DD2DA1|0x77D283F2|0.7\n"
                              "|Nameless group|0xF4DD2DA1|0x77D283F2|0.7|side\n");
  CHECK(duos.size() == 2);
  if (duos.size() != 2) return;
  CHECK(duos[0].group == "Sofa" && duos[0].name == "Talking");
  CHECK(duos[0].left == 0xF4DD2DA1u && duos[0].right == 0x77D283F2u);
  CHECK(Near(duos[0].apart, 0.7f) && duos[0].stand == DuoStand::Side);
  CHECK(duos[1].stand == DuoStand::Face && Near(duos[1].apart, 1.2f));
  CHECK(DuoGroups(duos) == (std::vector<std::string>{"Sofa", "Standing"}));
  CHECK(ParseDuos("").empty());
}

void APairNeedsBothItsScenes() {
  const auto scenes = ParseScenes("Sit|0xF4DD2DA1|Sofa Interested Right\n"
                                  "Sit|0x77D283F2|Sofa Interested Left\n"
                                  "Stand|0x00000010|One\n");
  const auto duos = ResolveDuos(ParseDuos("Sofa|Talking|0xF4DD2DA1|0x77D283F2|0.7|side\n"
                                          "Standing|Opposite|0x00000010|0x00000020|1.2|face\n"),
                                scenes);
  CHECK(duos.size() == 1);
  if (duos.size() != 1) return;
  CHECK(duos[0].left_path == "Scenes/Sit/Sofa Interested Right");
  CHECK(duos[0].right_path == "Scenes/Sit/Sofa Interested Left");
}

// As measured in the game (2026-12-15): an actor facing 0 looks along -z and has +x at its right.
void TwoStandBesideEachOther() {
  Duo duo;
  duo.apart = 0.7f;
  const float middle[3] = {10.0f, 2.0f, -5.0f};
  DuoSpot left, right;
  DuoSpots(duo, middle, 0.0f, &left, &right);
  CHECK(Near(left.position[0], 9.65f) && Near(left.position[1], 2.0f) && Near(left.position[2], -5.0f));
  CHECK(Near(right.position[0], 10.35f) && Near(right.position[2], -5.0f));
  CHECK(Near(left.degrees, 0.0f) && Near(right.degrees, 0.0f));
  // Turned a quarter to the left they look along -x, and the right one is the one at -z.
  DuoSpots(duo, middle, 90.0f, &left, &right);
  CHECK(Near(left.position[0], 10.0f) && Near(left.position[2], -4.65f));
  CHECK(Near(right.position[0], 10.0f) && Near(right.position[2], -5.35f));
  CHECK(Near(left.degrees, 90.0f) && Near(right.degrees, 90.0f));
}

void TwoStandOppositeEachOther() {
  Duo duo;
  duo.apart = 1.2f;
  duo.stand = DuoStand::Face;
  const float middle[3] = {0.0f, 0.0f, 0.0f};
  DuoSpot left, right;
  DuoSpots(duo, middle, 0.0f, &left, &right);
  CHECK(Near(left.position[0], -0.6f) && Near(right.position[0], 0.6f));
  // The left one looks to +x (270 degrees: -sin 270 = 1), the right one to -x.
  CHECK(Near(left.degrees, 270.0f) && Near(right.degrees, 90.0f));
  CHECK(Near(-std::sin(left.degrees * 3.14159265f / 180.0f), 1.0f));
  CHECK(Near(-std::sin(right.degrees * 3.14159265f / 180.0f), -1.0f));
  // Always a facing an item keeps: 0 up to 360.
  DuoSpots(duo, middle, 300.0f, &left, &right);
  CHECK(left.degrees >= 0.0f && left.degrees < 360.0f && right.degrees >= 0.0f && right.degrees < 360.0f);
  CHECK(Near(right.degrees, 30.0f));
}

void TheOneFurtherLeftTakesTheLeftSpot() {
  const float a[3] = {-1.0f, 0.0f, 0.0f};
  const float b[3] = {1.0f, 0.0f, 0.3f};
  CHECK(FirstStandsLeft(a, b, 0.0f));
  CHECK(!FirstStandsLeft(b, a, 0.0f));
  // Seen the other way round, the other one is left.
  CHECK(!FirstStandsLeft(a, b, 180.0f));
  CHECK(FirstStandsLeft(b, a, 180.0f));
  // One behind the other: they keep their order.
  const float behind[3] = {-1.0f, 0.0f, 2.0f};
  CHECK(FirstStandsLeft(a, behind, 0.0f));
  CHECK(FirstStandsLeft(behind, a, 0.0f));
}

}  // namespace

// The pair stays on the line through the two and turns its front to the camera's side.
void ThePairFacesTheCamera() {
  const auto near = [](float value, float wanted) { return std::fabs(value - wanted) < 0.01f; };
  const float a[3] = {-1.0f, 0, 5.0f}, b[3] = {1.0f, 0, 5.0f};
  const float before[3] = {0.3f, 2, 0}, behind[3] = {0, 2, 9.0f};
  // Facing 0 looks along -z: toward a camera at z 0, whichever of the two is named first.
  CHECK(near(DuoFacing(a, b, before, 77.0f), 0.0f));
  CHECK(near(DuoFacing(b, a, before, 77.0f), 0.0f));
  CHECK(near(DuoFacing(a, b, behind, 77.0f), 180.0f));
  // Two along z, the camera at +x: facing 270 looks along +x.
  const float c[3] = {0, 0, 1.0f}, d[3] = {0, 0, 3.0f}, side[3] = {6.0f, 1, 2.0f};
  CHECK(near(DuoFacing(c, d, side, 77.0f), 270.0f));
  // Two at one place have no line.
  CHECK(near(DuoFacing(a, a, before, 77.0f), 77.0f));
  // Facing the camera at z 0 the pair's right is +x: the one at -x has the left scene.
  CHECK(FirstStandsLeft(a, b, DuoFacing(a, b, before, 0)));
  CHECK(!FirstStandsLeft(b, a, DuoFacing(a, b, before, 0)));
}

// The list the plugin carries (data/duos.txt; the tests run in the project's folder): every pair's
// two scenes are in the list of scenes (data/scenarios.txt), so none is left out in the game.
void TheCarriedListResolves() {
  auto read = [](const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
  };
  const std::vector<Duo> listed = ParseDuos(read("data/duos.txt"));
  const std::vector<Duo> found = ResolveDuos(listed, ParseScenes(read("data/scenarios.txt")));
  CHECK(listed.size() >= 11);
  CHECK(found.size() == listed.size());
  for (const Duo& duo : found) {
    CHECK(!duo.left_path.empty() && !duo.right_path.empty() && duo.left != duo.right);
    CHECK(duo.apart >= 0.5f && duo.apart <= 1.5f);
  }
}

// What two do with each other (core/duo_acts.h): found by its id, and its tip names the two.
void AnActNamesTheTwo() {
  const DuoAct* chase = FindDuoAct("chase");
  CHECK(chase && chase->first == DuoPart::Attack && chase->second == DuoPart::Flee);
  if (chase) CHECK(DuoActTip(*chase, "Jason", "Lucia") == "Lucia runs and Jason goes after");
  CHECK(!FindDuoAct("hug") && !FindDuoAct(""));
  for (const DuoAct& act : kDuoActs) {
    const std::string tip = DuoActTip(act, "A", "B");
    CHECK(tip.find('{') == std::string::npos && tip.find('A') != std::string::npos && tip.find('B') != std::string::npos);
  }
}

int main() {
  TheCarriedListResolves();
  AnActNamesTheTwo();
  ThePairFacesTheCamera();
  TheListIsRead();
  APairNeedsBothItsScenes();
  TwoStandBesideEachOther();
  TwoStandOppositeEachOther();
  TheOneFurtherLeftTakesTheLeftSpot();
  return test::Finish("duo_list_tests");
}
