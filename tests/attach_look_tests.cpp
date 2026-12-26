// What a person is told when the plugin cannot go into the game (core/attach_look.h).

#include <string>

#include "check.h"
#include "core/attach_look.h"

namespace gta6d {
namespace {

bool Says(const AttachLook& look, const char* words) { return WhyNotAttach(look).find(words) != std::string::npos; }

void AGameThatIsReadyIsNotTalkedAbout() {
  AttachLook look;
  look.running = look.image = look.supported = true;
  CHECK(WhyNotAttach(look).empty());
  look.image = false;   // a build started without a layer: its own file is the game's
  CHECK(WhyNotAttach(look).empty());
}

// Each of these was "This build of the game is not one the director knows (unknown)".
void OnlyAGameThatWasSeenIsCalledUnknown() {
  AttachLook look;
  look.running = true;
  CHECK(Says(look, "not loaded yet"));
  look.readable = false;
  CHECK(Says(look, "as administrator"));
  look.readable = true;
  look.image = true;
  CHECK(Says(look, "This version of the game is not one Director knows"));
}

// Two of them were "The game is not running".
void SeveralAreNotNone() {
  AttachLook look;
  CHECK(Says(look, "The game is not running"));
  look.several = true;
  CHECK(Says(look, "More than one program that runs the game is open"));
  look.host = "Vodka";
  CHECK(Says(look, "More than one Vodka is open"));
  look.readable = false;
  CHECK(Says(look, "Vodka runs as administrator"));
  look.host.clear();
  CHECK(Says(look, "the program that runs the game was started as administrator"));
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::AGameThatIsReadyIsNotTalkedAbout();
  gta6d::OnlyAGameThatWasSeenIsCalledUnknown();
  gta6d::SeveralAreNotNone();
  return test::Finish("attach_look_tests");
}
