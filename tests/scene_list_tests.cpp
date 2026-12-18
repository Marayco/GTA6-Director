// The game's scenes as the animation browser lists them (core/scene_list.h), and what the browser
// makes of their names (core/anim_names.h).

#include "core/scene_list.h"

#include <fstream>
#include <set>
#include <sstream>

#include "check.h"
#include "core/anim_names.h"

using namespace gta6d;

namespace {

void TestTheListIsRead() {
  const std::vector<Scene> scenes = ParseScenes(
      "# a comment\n"
      "\n"
      "Stand|0x663E823F|Apply Sun Lotion (Female, Male)\r\n"
      "Dance | 0x92372543 | Stand Dance Techno Cringe High (Male) #1\n"
      "Dance|0x92372543\n"                       // no name
      "Dance|92372543|No Hash Mark\n"            // not a hash
      "Dance|0x9237254Z|Not A Number\n"
      "|0x00000001|No Group\n"
      "Sit|0x00000002|\n"                        // an empty name
      "Lean|0xa7e4aeb4|Railing/Front\n"          // a slash would be a folder of its own
      "Stand|0x11111111|Apply Sun Lotion (Female, Male)\n");   // the same path again
  CHECK(scenes.size() == 3);
  if (scenes.size() != 3) return;
  CHECK(scenes[0].hash == 0x663E823Fu && scenes[0].group == "Stand" && scenes[0].name == "Apply Sun Lotion (Female, Male)");
  CHECK(scenes[0].path == "Scenes/Stand/Apply Sun Lotion (Female, Male)");
  CHECK(scenes[1].hash == 0x92372543u && scenes[1].group == "Dance" && scenes[1].name == "Stand Dance Techno Cringe High (Male) #1");
  CHECK(scenes[2].hash == 0xA7E4AEB4u && scenes[2].path == "Scenes/Lean/Railing-Front");

  CHECK(FindScene(scenes, "Scenes/Dance/Stand Dance Techno Cringe High (Male) #1") == &scenes[1]);
  CHECK(FindScene(scenes, "Scenes/Dance/Nothing") == nullptr);
  CHECK(FindScene(scenes, "") == nullptr);
  CHECK(ParseScenes("").empty());
}

// A scene's path, as the browser's functions take it: its own section, its group as its folder,
// its name as it is, played until it is stopped, and never hidden as an engine fragment.
void TestTheBrowserTakesAScene() {
  const std::string scene = "Scenes/Dance/Stand Dance Techno Cringe High (Male) #1";
  CHECK(IsScenePath(scene));
  CHECK(!IsScenePath("Animations/Glacier/Assets/3P/Locomotion/Stand/A_3P_Stand_Idle_01"));
  CHECK(!IsScenePath("Scenes"));
  CHECK(IsClipPath(scene));
  CHECK(SectionOf(scene) == ClipSection::Scenes);
  CHECK(std::string(SectionLabel(ClipSection::Scenes)) == "Scenes");
  CHECK(ClipFolder(scene) == "Dance");
  CHECK(ClipInFolder(scene, "Dance") && !ClipInFolder(scene, "Sit") && ClipInFolder(scene, ""));
  CHECK(ClipShortName(scene) == "Stand Dance Techno Cringe High (Male) #1");
  CHECK(ClipTitle(scene) == "Stand Dance Techno Cringe High (Male) #1");
  CHECK(ClipTitleAlone(scene) == "Stand Dance Techno Cringe High (Male) #1");
  CHECK(ClipLoops(scene));
  CHECK(ClipCurated(scene, 0));
  // A scene whose name has a word the other game's clips are hidden by is still shown.
  CHECK(ClipCurated("Scenes/Swim/Swim Idle (Female, Male)", 0));
  CHECK(ClipMatches(scene, "techno dance"));
  // Two scenes of one group keep their own names in a list.
  const std::vector<std::string> titles = ClipTitles({"Scenes/Stand/Arms Crossed (Female, Male) #1", "Scenes/Stand/Arms Crossed (Female, Male) #2"});
  CHECK(titles.size() == 2 && titles[0] == "Arms Crossed (Female, Male) #1" && titles[1] == "Arms Crossed (Female, Male) #2");
  // The groups are the folders of the section's tree.
  const std::vector<ClipFolderNode> tree = ClipFolders({scene, "Scenes/Sit/Bench (Female, Male)", "Scenes/Dance/Other"});
  CHECK(tree.size() == 2 && tree[0].path == "Dance" && tree[0].clips == 2 && tree[0].depth == 0 && tree[1].path == "Sit");
}

// The list the plugin carries (data/scenarios.txt; the tests run in the project's folder): every
// line of it is a scene, no path twice.
void TestTheShippedList() {
  std::ifstream file("data/scenarios.txt", std::ios::binary);
  CHECK(file.good());
  std::stringstream text;
  text << file.rdbuf();
  const std::string all = text.str();
  size_t lines = 0;
  size_t at = 0;
  while (at < all.size()) {
    size_t end = all.find('\n', at);
    if (end == std::string::npos) end = all.size();
    if (end > at && all[at] != '#') ++lines;
    at = end + 1;
  }
  const std::vector<Scene> scenes = ParseScenes(all);
  CHECK(scenes.size() > 1000);
  CHECK(scenes.size() == lines);
  // A hash twice only in the Weapon folder: the game's scenes with a weapon, listed again beside the weapon moves.
  std::set<uint32_t> hashes;
  size_t weapon = 0;
  for (const Scene& scene : scenes) {
    CHECK(IsScenePath(scene.path) && ClipFolder(scene.path) == scene.group);
    if (scene.group == "Weapon") {
      ++weapon;
    } else {
      hashes.insert(scene.hash);
    }
  }
  CHECK(hashes.size() == scenes.size() - weapon);
  CHECK(weapon >= 7);
  for (const Scene& scene : scenes) {
    if (scene.group == "Weapon") CHECK(hashes.count(scene.hash) == 1);
  }
  // Each chip the browser offers for scenes finds some of them, and none finds them all.
  for (const std::string& chip : SceneChips()) {
    size_t found = 0;
    for (const Scene& scene : scenes) {
      if (ClipMatches(scene.path + ' ' + ClipTitle(scene.path), chip)) ++found;
    }
    CHECK(found >= 10 && found < scenes.size() / 2);
  }
}

}  // namespace

int main() {
  TestTheListIsRead();
  TestTheBrowserTakesAScene();
  TestTheShippedList();
  return test::Finish("scene_list_tests");
}
