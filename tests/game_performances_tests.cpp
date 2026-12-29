// Performances: the game's own clips as clips of an actor's track (core/game_performances.h), and what the animation
// browser makes of their names (core/anim_names.h).

#include "core/game_performances.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>

#include "check.h"
#include "core/anim_names.h"

using namespace gta6d;

namespace {

bool Near(double a, double b, double within = 1e-6) { return std::fabs(a - b) <= within; }

void TestTheListIsRead() {
  const std::vector<GamePerformance> list = ParsePerformances(
      "# a comment\n"
      "\n"
      "Guns/Pistol|Inspect it|ambient@inspect@pistol|inspect_01|4.5|pistol revolver\r\n"
      " Flexing | Flex, both arms | scripted@street_flexing@m | loop_ped_00 | 9.267 | loop\n"
      "Money|Count it|misc@moneystack|count|3|\n"
      "Money|No length|misc@moneystack|count|0|\n"          // no length
      "Money|Not a number|misc@moneystack|count|abc|\n"
      "Money|Too few|misc@moneystack|count\n"
      "|No folder|d|c|1|\n"
      "Money|Count it|misc@moneystack|other|2|\n"            // the same path again
      "/Guns/Rifle/|Over the head/up|d@rifle|up|2.5|Rifle, GUN, rifle\n");
  CHECK(list.size() == 4);
  if (list.size() != 4) return;
  CHECK(list[0].path == "Performances/Guns/Pistol/Inspect it" && list[0].folder == "Guns/Pistol" && list[0].title == "Inspect it");
  CHECK(list[0].dict == "ambient@inspect@pistol" && list[0].clip == "inspect_01" && Near(list[0].seconds, 4.5));
  CHECK(!list[0].loops && list[0].weapons == (std::vector<std::string>{"pistol", "revolver"}));
  CHECK(list[1].path == "Performances/Flexing/Flex, both arms" && list[1].loops && list[1].weapons.empty());
  CHECK(list[2].path == "Performances/Money/Count it" && list[2].clip == "count");
  // Its folder without the slashes at its ends, a title's slash not another folder, a kind once, in any case.
  CHECK(list[3].path == "Performances/Guns/Rifle/Over the head-up");
  CHECK(list[3].weapons == (std::vector<std::string>{"rifle", "gun"}));

  CHECK(ParsePerformances("").empty());
}

void TestWhatSuitsTheWeaponHeld() {
  CHECK(WeaponKindOf("Weapons/pistol/Hawk & Little/0x1B06D571") == "pistol");
  CHECK(WeaponKindOf("Weapons/Rifle/Something/0x1") == "rifle");
  CHECK(WeaponKindOf("") == "" && WeaponKindOf("Weapons/") == "" && WeaponKindOf("Animations/pistol/x") == "");

  const std::vector<GamePerformance> list = ParsePerformances(
      "Guns/Pistol/Inspect|Inspect|d|a|1|pistol\n"
      "Guns/Pistol/Aim|Spin|d|b|1|pistol revolver\n"
      "Guns/Any|Flex it|d|c|1|gun\n"
      "Guns/Rifle|Up high|d|e|1|rifle\n"
      "Gestures|Wave|d|f|1|\n"
      "Melee|Swing|d|g|1|melee\n"
      "Guns/Rifle/Radio|Talk|d|h|1|rifle\n"
      "Guns/Rifle/Radio|Listen|d|i|1|rifle\n");
  CHECK(list.size() == 8);
  if (list.size() != 8) return;
  CHECK(PerformanceSuits(list[0], "pistol") && !PerformanceSuits(list[0], "rifle") && !PerformanceSuits(list[0], ""));
  CHECK(PerformanceSuits(list[1], "revolver"));
  // Any firearm for "gun", not a knife.
  CHECK(PerformanceSuits(list[2], "rifle") && PerformanceSuits(list[2], "shotgun") && !PerformanceSuits(list[2], "melee") &&
        !PerformanceSuits(list[2], ""));
  // Made for no weapon: any hands.
  CHECK(PerformanceSuits(list[4], "") && PerformanceSuits(list[4], "pistol"));
  CHECK(PerformanceSuits(list[5], "melee") && !PerformanceSuits(list[5], "pistol"));

  // The weapon's folder whole, its parts in it: the pistol's two parts count as one, as do the rifle's.
  CHECK(PerformanceFolderFor(list, "pistol") == "Guns/Pistol");
  CHECK(PerformanceFolderFor(list, "rifle") == "Guns/Rifle");
  // None made for a shotgun itself: the folder of those for any gun.
  CHECK(PerformanceFolderFor(list, "shotgun") == "Guns/Any");
  CHECK(PerformanceFolderFor(list, "") == "");
  CHECK(PerformanceFolderFor(list, "thrown") == "");
}

Clip ClipOf(int start, int length) {
  Clip clip;
  clip.start = start;
  clip.length = length;
  clip.label = "Performances/Money/Count it";
  return clip;
}

void TestWhereInItsClip() {
  const int fps = 30;
  // A 4 s clip from frame 30 of a 30 fps film: at frame 90 two seconds of it have played.
  Clip clip = ClipOf(30, 300);
  CHECK(Near(PerformancePhase(clip, 30, fps, 4.0f, false), 0.0));
  CHECK(Near(PerformancePhase(clip, 90, fps, 4.0f, false), 0.5));
  CHECK(Near(PerformancePhase(clip, 0, fps, 4.0f, false), 0.0));   // before it: its start
  // Past its end it holds its last moment, or starts over when it loops.
  CHECK(Near(PerformancePhase(clip, 180, fps, 4.0f, false), 0.999));
  CHECK(!PerformanceOver(clip, 120, fps, 4.0f, false) && PerformanceOver(clip, 150, fps, 4.0f, false));
  CHECK(Near(PerformancePhase(clip, 180, fps, 4.0f, true), 0.25));
  CHECK(!PerformanceOver(clip, 180, fps, 4.0f, true));
  // Its speed, its start and a freeze frame.
  clip.speed = 2.0f;
  CHECK(Near(PerformancePhase(clip, 60, fps, 4.0f, false), 0.5));
  clip.speed = 1.0f;
  clip.in = 60;   // a second in
  CHECK(Near(PerformancePhase(clip, 30, fps, 4.0f, false), 0.25));
  clip.hold = true;
  CHECK(Near(PerformancePhase(clip, 200, fps, 4.0f, false), 0.25));
  CHECK(!PerformanceOver(clip, 1000, fps, 4.0f, false));
  // Reversed: from where it would end back to where it begins.
  Clip back = ClipOf(0, 60);
  back.reverse = true;
  CHECK(Near(PerformancePhase(back, 0, fps, 4.0f, false), 0.5));
  CHECK(Near(PerformancePhase(back, 60, fps, 4.0f, false), 0.0));
  CHECK(Near(PerformancePhase(clip, 0, fps, 0.0f, false), 0.0));   // no length: its start
}

// `frame`: of a film of 30 a second that goes as its world does.
PerformanceTell Tell(double phase, float rate, double frame) {
  PerformanceTell tell;
  tell.path = "Performances/Money/Count it";
  tell.clip_start = 30;
  tell.phase = phase;
  tell.rate = rate;
  tell.world_ms = frame / 30.0 * 1000.0;
  return tell;
}

void TestWhenItIsToldAgain() {
  const float seconds = 4.0f;
  // Played on from a tell at 0.25: a second of the world later the game is at 0.5.
  const PerformanceTell told = Tell(0.25, 1.0f, 60);
  CHECK(Near(TellPhaseAt(told, 3000, seconds, false), 0.5));
  CHECK(Near(TellPhaseAt(Tell(0.25, 2.0f, 60), 3000, seconds, false), 0.75));
  CHECK(Near(TellPhaseAt(told, 1e6, seconds, false), 1.0));
  CHECK(Near(TellPhaseAt(told, 5000, seconds, true), 0.0));
  CHECK(Near(TellPhaseAt(Tell(0.3, 0.0f, 60), 30000, seconds, false), 0.3));   // held

  // The film where the game is: nothing to tell.
  CHECK(!TellAgain(told, Tell(0.5, 1.0f, 90), seconds, false, kPerformanceTolerance));
  // Nothing told yet; another clip; another of the same.
  CHECK(TellAgain(PerformanceTell{}, Tell(0.5, 1.0f, 90), seconds, false, kPerformanceTolerance));
  PerformanceTell other = Tell(0.5, 1.0f, 90);
  other.path = "Performances/Money/Throw it";
  CHECK(TellAgain(told, other, seconds, false, kPerformanceTolerance));
  other = Tell(0.5, 1.0f, 90);
  other.clip_start = 200;
  CHECK(TellAgain(told, other, seconds, false, kPerformanceTolerance));
  // The film stopped (held), or plays at another speed.
  CHECK(TellAgain(told, Tell(0.5, 0.0f, 90), seconds, false, kPerformanceTolerance));
  CHECK(TellAgain(told, Tell(0.5, 0.5f, 90), seconds, false, kPerformanceTolerance));
  // The playhead moved: by a hair it is not told again, by a frame of the cue more it is.
  CHECK(!TellAgain(told, Tell(0.51, 1.0f, 90), seconds, false, kPerformanceTolerance));
  CHECK(TellAgain(told, Tell(0.6, 1.0f, 90), seconds, false, kPerformanceTolerance));
  // The film was put back to the clip's start (a loop of the workspace, a seek): the game is a second further on.
  CHECK(TellAgain(told, Tell(0.25, 1.0f, 90), seconds, false, kPerformanceTolerance));
  // Near the seam of a loop.
  CHECK(!TellAgain(Tell(0.99, 1.0f, 0), Tell(0.995, 1.0f, 0), seconds, true, kPerformanceTolerance));
  CHECK(!TellAgain(Tell(0.999, 0.0f, 0), Tell(0.001, 0.0f, 0), seconds, true, kPerformanceTolerance));
  // Held, scrubbed along it: told at each new moment.
  CHECK(TellAgain(Tell(0.3, 0.0f, 60), Tell(0.4, 0.0f, 72), seconds, false, kPerformanceTolerance));
  CHECK(!TellAgain(Tell(0.3, 0.0f, 60), Tell(0.3, 0.0f, 72), seconds, false, kPerformanceTolerance));
  // The world stands between two steps of a video, and went on by 2 ms in that: the next step is as much shorter.
  PerformanceTell stands = Tell(0.5, 1.0f, 90);
  stands.world_ms += 2;
  CHECK(TellAgain(told, stands, seconds, false, kPictureTolerance));
  CHECK(!TellAgain(told, stands, seconds, false, kPictureTolerance, 2));
  // Told within such a stand it is where the film is until the step, and by that much behind after it.
  PerformanceTell late = Tell(0.5, 1.0f, 90);
  late.world_ms += 1.5;
  CHECK(!TellAgain(late, stands, seconds, false, kPictureTolerance, 2));
  CHECK(TellAgain(late, Tell(0.75, 1.0f, 120), seconds, false, kPictureTolerance));
  // Its mark moved or turned.
  PerformanceTell moved = Tell(0.5, 1.0f, 90);
  moved.place[0] = 0.5f;
  CHECK(TellAgain(told, moved, seconds, false, kPerformanceTolerance));
  moved = Tell(0.5, 1.0f, 90);
  moved.heading = 0.1f;
  CHECK(TellAgain(told, moved, seconds, false, kPerformanceTolerance));
}

void TestTheBrowserTakesAPerformance() {
  const std::string path = "Performances/Guns/Pistol/Spin it on a finger";
  CHECK(IsPerformancePath(path) && !IsScenePath(path) && IsClipPath(path));
  CHECK(!IsPerformancePath("Scenes/Dance/Stand Dance") && !IsPerformancePath("Performance"));
  CHECK(SectionOf(path) == ClipSection::Performances);
  CHECK(std::string(SectionLabel(ClipSection::Performances)) == "Performances");
  CHECK(ClipFolder(path) == "Guns/Pistol");
  CHECK(ClipInFolder(path, "Guns") && ClipInFolder(path, "Guns/Pistol") && !ClipInFolder(path, "Guns/Rifle"));
  // Its title is written for a person already, numbers and all.
  CHECK(ClipTitleAlone(path) == "Spin it on a finger");
  CHECK(ClipTitleAlone("Performances/Dance/Shuffle 2") == "Shuffle 2");
  CHECK(ClipCurated(path, 0) && ClipCurated(path, 10));
}

// The clip player's blend in is the bigger the slower: 0 is at once, and 1000 (GTA V's at once) was never seen.
void TestAMomentIsToldAtOnce() {
  CHECK(kClipAtOnce == 0.0f);
  CHECK(kClipBlendIn > kClipAtOnce && kClipBlendIn <= 0.2f);
  // A short gesture is not swallowed, a dance not snapped into; never longer than a third of a clip.
  CHECK(ClipBlendFor(0.4f) == kClipBlendIn && ClipBlendFor(1.4f) == kClipBlendIn);
  CHECK(ClipBlendFor(14.0f) == kClipBlendInMost);
  for (float seconds = 0.4f; seconds < 20.0f; seconds += 0.1f) {
    CHECK(ClipBlendFor(seconds) >= kClipBlendIn && ClipBlendFor(seconds) <= kClipBlendInMost);
    CHECK(ClipBlendFor(seconds) <= seconds * 0.31f);
    CHECK(ClipBlendFor(seconds + 0.1f) >= ClipBlendFor(seconds));
  }
}

// A clip told with neither the loop nor the hold flag was over at once in the game (2026-12-18): a held moment of a paused
// film and a preview never showed.
void TestAClipIsNeverToldToEndAtOnce() {
  CHECK(ClipFlagsFor(true) != 0);
  CHECK(ClipFlagsFor(false) != 0);
  CHECK((ClipFlagsFor(true) & kClipLoops) != 0);
  CHECK((ClipFlagsFor(false) & kClipHoldsLast) != 0);
  CHECK((ClipFlagsFor(false) & kClipLoops) == 0);
}

void TestExtendedInspection() {
  GamePerformance one;
  one.folder = "Guns/Pistol/Inspect";
  one.seconds = 1.4f;
  Clip clip = ClipOf(196, 84);
  CHECK(!RepeatPerformance(one, clip, 60));
  clip.length = 240;
  CHECK(RepeatPerformance(one, clip, 60));
  CHECK(!InspectionTurn(0.7, 1.4, 1.2).other && Near(InspectionTurn(0.7, 1.4, 1.2).phase, 0.5));
  CHECK(InspectionTurn(1.4, 1.4, 1.2).other && Near(InspectionTurn(1.4, 1.4, 1.2).phase, 0.0));
  CHECK(InspectionTurn(2.0, 1.4, 1.2).other && Near(InspectionTurn(2.0, 1.4, 1.2).phase, 0.5));
  CHECK(!InspectionTurn(3.3, 1.4, 1.2).other && Near(InspectionTurn(3.3, 1.4, 1.2).phase, 0.5));
  clip.hold = true;
  CHECK(!RepeatPerformance(one, clip, 60));
  clip.hold = false;
  clip.speed = 0.25f;
  CHECK(!RepeatPerformance(one, clip, 60));
  clip.in = 36;
  CHECK(RepeatPerformance(one, clip, 60));
  clip.reverse = true;
  CHECK(RepeatPerformance(one, clip, 60));
  one.folder = "Money";
  CHECK(!RepeatPerformance(one, clip, 60));
}

void TestTheShippedList() {
  std::ifstream file("data/performances.txt", std::ios::binary);
  CHECK(file.good());
  std::stringstream text;
  text << file.rdbuf();
  const std::vector<GamePerformance> list = ParsePerformances(text.str());
  CHECK(list.size() > 500);
  std::set<std::string> folders;
  for (const GamePerformance& one : list) {
    folders.insert(one.folder.substr(0, one.folder.find('/')));
    CHECK(IsPerformancePath(one.path));
    CHECK(one.seconds > 0.05f && one.seconds < 1200.0f);   // a pose is a frame or more, a DJ's set nearly 15 minutes
    CHECK(one.dict.find('@') != std::string::npos || one.dict.find('_') != std::string::npos);
  }
  // What the person asked for has a folder of its own.
  for (const char* folder : {"Guns", "Money", "Gang signs", "Gestures", "Flexing", "Dances"}) CHECK(folders.count(folder) == 1);
  std::set<std::set<std::string>> shelves;
  for (const char* kind : {"pistol", "revolver", "rifle", "smg", "shotgun", "sniper", "heavy"}) {
    std::set<std::string> picks;
    for (const auto& one : list) {
      if (!WeaponPick(one, kind)) continue;
      CHECK(one.clip.find("attachhelper") == std::string::npos);
      CHECK(PerformanceSuits(one, kind));
      picks.insert(one.dict + "/" + one.clip);
    }
    CHECK(picks.size() >= 4);
    CHECK(shelves.insert(picks).second);
  }
  const auto shipped = [&](const std::string& path) {
    return std::any_of(list.begin(), list.end(), [&](const GamePerformance& one) { return one.path == path; });
  };
  for (const char* name : {"Raise overhead, one hand", "Relaxed low hold", "Muzzle down at the side", "On back, pistol raised"}) {
    CHECK(shipped(std::string("Performances/Guns/Carry/") + name));
  }
  // A performance for each kind of gun an actor is given most.
  for (const char* kind : {"pistol", "rifle", "smg", "shotgun"}) CHECK(!PerformanceFolderFor(list, kind).empty());
}

}  // namespace

int main() {
  TestTheListIsRead();
  TestWhatSuitsTheWeaponHeld();
  TestWhereInItsClip();
  TestWhenItIsToldAgain();
  TestTheBrowserTakesAPerformance();
  TestAMomentIsToldAtOnce();
  TestAClipIsNeverToldToEndAtOnce();
  TestExtendedInspection();
  TestTheShippedList();
  return test::Finish("game_performances_tests");
}
