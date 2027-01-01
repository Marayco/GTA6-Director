// Which of the running programs has the game in it (core/game_hosts.h), and what a person is told when none has.

#include <string>
#include <vector>

#include "check.h"
#include "core/attach_look.h"
#include "core/game_hosts.h"

namespace gta6d {
namespace {

HostSeen Program(uint32_t pid, const char* exe, bool game = false) {
  HostSeen seen;
  seen.pid = pid;
  seen.exe = exe;
  seen.game = game;
  return seen;
}

HostSeen Closed(uint32_t pid, const char* exe) {
  HostSeen seen = Program(pid, exe);
  seen.readable = false;
  return seen;
}

HostSeen Itself(uint32_t pid, const char* exe) {
  HostSeen seen = Program(pid, exe);
  seen.itself = true;
  return seen;
}

bool Has(const std::string& text, const char* words) { return text.find(words) != std::string::npos; }

void ProgramsAreKnownByTheirFile() {
  CHECK(HostName("vodka.exe") == "Vodka");
  CHECK(LayoutFor("TEQUILA.EXE", 1, 2) == HostLayout::TequilaClassic);
  CHECK(LayoutFor("tequila.exe", 1, 1) == HostLayout::TequilaNative);
  CHECK(LayoutFor("vodka.exe", 1, 2) == HostLayout::Default);
  CHECK(LayoutFor("larp.exe", 1, 1) == HostLayout::Default);
  CHECK(LayoutFor("tequila.exe", 1, 0) == HostLayout::Default);
  CHECK(LayoutFor("tequila-launcher.exe", 1, 1) == HostLayout::Default);
  CHECK(HostName("TEQUILA.EXE") == "Tequila");
  CHECK(HostName("vodka-continued.exe") == "Vodka Continued");
  CHECK(HostName("notepad.exe").empty());
  // A launcher is a file of its own: it never has the game.
  CHECK(HostName("tequila-launcher.exe").empty());
  CHECK(HostName("vodka-launcher.exe").empty());
  CHECK(HostName("").empty());
}

void TheOneWithTheGameIsMeant() {
  // In any order, and whatever else of the kind is open.
  const HostSeen vodka = Program(10, "vodka.exe"), tequila = Program(20, "tequila.exe", true), other = Program(30, "larp.exe");
  for (const std::vector<HostSeen>& seen :
       {std::vector<HostSeen>{vodka, tequila, other}, {tequila, vodka}, {other, tequila}, {tequila}}) {
    const HostChoice choice = ChooseHost(seen);
    CHECK(choice.pid == 20);
    CHECK(choice.game && choice.readable && !choice.several);
    CHECK(choice.name == "Tequila");
  }
  // One that cannot be seen into does not stand in its way.
  const HostChoice choice = ChooseHost({Closed(5, "vodka.exe"), tequila});
  CHECK(choice.pid == 20 && choice.readable);
}

void TwoOfOneNameAreALauncherAndTheGame() {
  CHECK(ChooseHost({Program(10, "vodka.exe"), Program(11, "vodka.exe", true)}).pid == 11);
  const HostChoice none_yet = ChooseHost({Program(10, "vodka.exe"), Program(11, "vodka.exe")});
  CHECK(none_yet.pid == 0 && none_yet.several && none_yet.name == "Vodka");
}

void OneWithoutTheGameIsSaidToHaveNone() {
  const HostChoice choice = ChooseHost({Program(10, "tequila.exe")});
  CHECK(choice.pid == 10 && !choice.game && !choice.several && choice.name == "Tequila");
}

void TwoGamesAreTwo() {
  const HostChoice choice = ChooseHost({Program(10, "vodka.exe", true), Program(20, "tequila.exe", true)});
  CHECK(choice.pid == 0 && choice.several && choice.game);
  CHECK(choice.name.empty());   // neither of them is meant
  CHECK(ChooseHost({Program(10, "vodka.exe", true), Program(11, "vodka.exe", true)}).name == "Vodka");
}

void NothingIsNothing() {
  const HostChoice choice = ChooseHost({});
  CHECK(choice.pid == 0 && !choice.several && choice.readable && !choice.game && !choice.itself && choice.name.empty());
}

void OneThatWindowsClosesIsNamed() {
  HostChoice choice = ChooseHost({Closed(10, "tequila.exe")});
  CHECK(choice.pid == 10 && !choice.readable && choice.name == "Tequila");
  // Of several the closed one is what a person can do something about.
  choice = ChooseHost({Program(9, "vodka.exe"), Closed(10, "tequila.exe")});
  CHECK(choice.pid == 0 && choice.several && !choice.readable && choice.name == "Tequila");
}

void AGameMadeIntoAProgramIsToldApart() {
  HostChoice choice = ChooseHost({Itself(10, "larp.exe")});
  CHECK(choice.pid == 10 && choice.itself && !choice.game && choice.name == "LARP");
  choice = ChooseHost({Program(9, "vodka.exe"), Itself(10, "larp.exe")});
  CHECK(choice.pid == 10 && choice.itself);
  // One the director can go into comes first.
  choice = ChooseHost({Itself(10, "larp.exe"), Program(9, "vodka.exe", true)});
  CHECK(choice.pid == 9 && choice.game && !choice.itself);
}

// The words are the host's that was found, and nobody else's.
void TheWordsNameWhatWasFound() {
  AttachLook look = LookAt(ChooseHost({Closed(10, "tequila.exe")}));
  CHECK(look.running && !look.readable);
  CHECK(Has(WhyNotAttach(look), "Tequila runs as administrator"));
  CHECK(!Has(WhyNotAttach(look), "Vodka"));

  look = LookAt(ChooseHost({Program(10, "vodka.exe"), Program(11, "tequila.exe")}));
  CHECK(!look.running && look.several);
  CHECK(Has(WhyNotAttach(look), "More than one program that runs the game is open"));
  CHECK(!Has(WhyNotAttach(look), "Vodka"));
  look = LookAt(ChooseHost({Program(10, "tequila.exe"), Program(11, "tequila.exe")}));
  CHECK(Has(WhyNotAttach(look), "More than one Tequila is open"));

  look = LookAt(ChooseHost({Itself(10, "larp.exe")}));
  const std::string why = WhyNotAttach(look);
  CHECK(look.running && look.itself);
  CHECK(Has(why, "native mode"));
  // The menu waits for a game that is not there yet. This one is there, and waiting changes nothing.
  CHECK(!Has(why, "not running") && !Has(why, "not loaded yet"));

  look = LookAt(ChooseHost({Program(10, "tequila.exe", true)}));
  look.supported = true;
  CHECK(look.image && WhyNotAttach(look).empty());
}

// The newest version of a change log is its first heading with one, however that is written.
void TheChangelogNamesTheVersion() {
  CHECK(NewestInChangelog("# Changelog\n\n## 0.8.1 - A crash fix\n\n**Upgrade from v0.8.0.**\n\n## 0.8.0 - Gains\n") == "0.8.1");
  CHECK(NewestInChangelog("# Changelog\r\n## [v1.2.3] 2026-12-26\r\n") == "1.2.3");
  CHECK(NewestInChangelog("### Version 0.9") == "0.9");
  CHECK(NewestInChangelog("## 0.7.1.\n") == "0.7.1");
  // Not a year, a step or a number in the text.
  CHECK(NewestInChangelog("## 2026\nNeeds 1.0.2.1\n## 3 fixes\n").empty());
  CHECK(NewestInChangelog("").empty());
  CHECK(NewestInChangelog("##").empty());
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::ProgramsAreKnownByTheirFile();
  gta6d::TheOneWithTheGameIsMeant();
  gta6d::TwoOfOneNameAreALauncherAndTheGame();
  gta6d::OneWithoutTheGameIsSaidToHaveNone();
  gta6d::TwoGamesAreTwo();
  gta6d::NothingIsNothing();
  gta6d::OneThatWindowsClosesIsNamed();
  gta6d::AGameMadeIntoAProgramIsToldApart();
  gta6d::TheWordsNameWhatWasFound();
  gta6d::TheChangelogNamesTheVersion();
  return test::Finish("game_hosts_tests");
}
