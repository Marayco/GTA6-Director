#include <string>
#include <vector>

#include "check.h"
#include "core/switched_off.h"

using namespace gta6d;

namespace {

constexpr SwitchedPart kAll[] = {SwitchedPart::Hud,          SwitchedPart::StudioLights, SwitchedPart::BodyCapture,
                                 SwitchedPart::BodyPlayback, SwitchedPart::BodyCloth,    SwitchedPart::PadHold,
                                 SwitchedPart::ScenePictures, SwitchedPart::Overlays,    SwitchedPart::MarksDepth,
                                 SwitchedPart::LightFlight,   SwitchedPart::ReShadeEvents, SwitchedPart::PhysicsRest};

void TestNothingIsOff() {
  for (const char* text : {"", "\n", "\r\n\r\n", "# hud\n", "   \t\n", "\xEF\xBB\xBF"}) {
    const SwitchedOff read = ReadSwitchedOff(text);
    CHECK(!read.any());
    CHECK(read.unknown.empty());
    CHECK(SwitchedOffNames(read).empty());
  }
}

void TestEachByItsName() {
  CHECK(std::size(kAll) == kSwitchedParts);
  const char* const names[] = {"hud", "studio-lights", "body-capture", "body-playback", "body-cloth", "pad-hold",
                               "scene-pictures", "overlays", "marks-depth", "light-flight", "reshade", "physics-rest"};
  for (size_t i = 0; i < std::size(kAll); ++i) {
    CHECK(std::string(SwitchedPartName(kAll[i])) == names[i]);
    const SwitchedOff read = ReadSwitchedOff(names[i]);
    for (const SwitchedPart part : kAll) CHECK(read.Is(part) == (part == kAll[i]));
    CHECK(SwitchedOffNames(read) == names[i]);
  }
}

void TestAsAFileIsWritten() {
  const SwitchedOff read = ReadSwitchedOff("\xEF\xBB\xBF" "HUD\r\n  Pad-Hold \t\r\n\r\nbody-cloth # the coats\r\nhud");
  CHECK(SwitchedOffNames(read) == "hud, body-cloth, pad-hold");
  CHECK(read.unknown.empty());
  // PowerShell's own: UTF-16 with its mark.
  std::string wide = "\xFF\xFE";
  for (const char c : std::string("studio-lights\r\nhud\r\n")) {
    wide.push_back(c);
    wide.push_back('\0');
  }
  CHECK(SwitchedOffNames(ReadSwitchedOff(wide)) == "hud, studio-lights");
  CHECK(ReadSwitchedOff(wide).unknown.empty());
}

void TestNoNames() {
  const SwitchedOff read = ReadSwitchedOff("hood\nbody\nstudio lights\nhud,pad-hold\n" + std::string(500, 'x') + "\nbody-capture\n");
  CHECK(SwitchedOffNames(read) == "body-capture");
  CHECK((read.unknown == std::vector<std::string>{"hood", "body", "studio lights", "hud,pad-hold", std::string(40, 'x')}));
}

}  // namespace

int main() {
  TestNothingIsOff();
  TestEachByItsName();
  TestAsAFileIsWritten();
  TestNoNames();
  return test::Finish("switched_off_tests");
}
