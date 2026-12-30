#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/missions.h"

using namespace gta6d;

namespace {

void TestParsesLinesAndCheckpoints() {
  const std::vector<MissionEntry> missions = ParseMissions(
      "# comment line\n"
      "\n"
      "story|1|m_test_1|Chapter 1|First Job|Jason|Keys|Start~Arrive at site;Escape~Lose the cops\r\n"
      "side|2|csc_side_1|Strangers|Side Run|Lucia|Vice City|Intro~Meet contact\n");
  CHECK(missions.size() == 2);
  if (missions.size() != 2) return;
  CHECK(missions[0].kind == MissionKind::Story && missions[0].order == 1 && missions[0].id == "m_test_1");
  CHECK(missions[0].chapter == "Chapter 1" && missions[0].name == "First Job");
  CHECK(missions[0].checkpoints.size() == 2);
  CHECK(missions[0].checkpoints[0].index == 0 && missions[0].checkpoints[0].name == "Start");
  CHECK(missions[0].checkpoints[1].index == 1 && missions[0].checkpoints[1].detail == "Lose the cops");
  CHECK(missions[1].kind == MissionKind::Side && missions[1].order == 2 && missions[1].checkpoints.size() == 1);
}

void TestFullCatalogInDataMissionsTxt() {
  std::ifstream file("data/missions.txt", std::ios::binary);
  CHECK(file.good());
  std::stringstream text;
  text << file.rdbuf();
  const std::vector<MissionEntry> missions = ParseMissions(text.str());
  int story = 0;
  int side = 0;
  std::set<std::string> ids;
  std::set<std::string> chapters;
  bool all_have_checkpoints = true;
  bool found_cartel_heist = false;
  bool found_mall_rats = false;
  for (const MissionEntry& m : missions) {
    CHECK(!m.id.empty() && !m.name.empty() && !m.chapter.empty());
    CHECK(ids.insert(m.id).second);
    if (m.checkpoints.empty()) all_have_checkpoints = false;
    if (m.kind == MissionKind::Story) {
      ++story;
      chapters.insert(m.chapter);
      if (m.id == "m_ban_carte" && m.checkpoints.size() >= 4) found_cartel_heist = true;
    } else {
      ++side;
      if (m.id == "csc_drt_mall" && m.checkpoints.size() >= 2) found_mall_rats = true;
    }
  }
  CHECK(story == 94);
  CHECK(side == 51);
  CHECK(chapters.size() == 5);
  CHECK(all_have_checkpoints);
  CHECK(found_cartel_heist);
  CHECK(found_mall_rats);
}

}  // namespace

int main() {
  TestParsesLinesAndCheckpoints();
  TestFullCatalogInDataMissionsTxt();
  return test::Finish("missions_tests");
}
