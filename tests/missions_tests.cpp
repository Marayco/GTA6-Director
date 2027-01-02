#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/mission_envelope.h"
#include "core/missions.h"

using namespace gta6d;

namespace {

template <typename T>
void PushLe(std::vector<uint8_t>* out, T v) {
  const auto* p = reinterpret_cast<const uint8_t*>(&v);
  out->insert(out->end(), p, p + sizeof(T));
}

std::vector<uint8_t> MakeSyntheticEnvelope(const std::vector<std::pair<uint64_t, std::vector<uint8_t>>>& entries) {
  std::vector<uint8_t> buf;
  PushLe<uint64_t>(&buf, kEnvTagRoot);
  PushLe<uint64_t>(&buf, 2ull);
  PushLe<uint32_t>(&buf, 0xFEu);
  PushLe<uint32_t>(&buf, 0xFFu);
  PushLe<uint64_t>(&buf, kEnvTagFieldA);
  PushLe<uint64_t>(&buf, 3ull);
  PushLe<uint64_t>(&buf, kEnvTagFieldB);
  PushLe<uint64_t>(&buf, 4ull);
  PushLe<uint64_t>(&buf, static_cast<uint64_t>(entries.size()));
  PushLe<uint64_t>(&buf, 0ull);
  PushLe<uint64_t>(&buf, 0x80000014ull);
  PushLe<uint64_t>(&buf, kEnvTagMapEntry);
  PushLe<uint32_t>(&buf, static_cast<uint32_t>(entries.size()));
  for (size_t i = 0; i < entries.size(); ++i) PushLe<uint64_t>(&buf, static_cast<uint64_t>(2u * i + 5u));
  for (size_t i = 0; i < entries.size(); ++i) {
    PushLe<uint64_t>(&buf, kEnvTagMapEntry);
    PushLe<uint64_t>(&buf, entries[i].first);
    PushLe<uint64_t>(&buf, static_cast<uint64_t>(2u * i + 6u));
    PushLe<uint64_t>(&buf, kEnvTagBlob);
    PushLe<uint32_t>(&buf, static_cast<uint32_t>(entries[i].second.size()));
    buf.insert(buf.end(), entries[i].second.begin(), entries[i].second.end());
  }
  return buf;
}

void TestParsesLinesAndCheckpoints() {
  const std::vector<MissionEntry> missions = ParseMissions(
      "# comment line\n"
      "\n"
      "story|1|m_test_1|Chapter 1|First Job|Jason|Keys|Start~Arrive at site~0x1234ABCD;Escape~Lose the cops~0xDEADBEEF|script=0x73E0C081,flow=0xB90DD244,pos=10.5,-20.25,3.5,1.25\r\n"
      "side|2|csc_side_1|Strangers|Side Run|Lucia|Vice City|Intro~Meet contact\n");
  CHECK(missions.size() == 2);
  if (missions.size() != 2) return;
  CHECK(missions[0].kind == MissionKind::Story && missions[0].order == 1 && missions[0].id == "m_test_1");
  CHECK(missions[0].chapter == "Chapter 1" && missions[0].name == "First Job");
  CHECK(missions[0].script_hash == 0x73E0C081u && missions[0].flow_node == 0xB90DD244u);
  CHECK(missions[0].has_trigger && missions[0].trigger[0] == 10.5f && missions[0].trigger[1] == -20.25f &&
        missions[0].trigger[2] == 3.5f && missions[0].trigger[3] == 1.25f);
  CHECK(missions[0].checkpoints.size() == 2);
  CHECK(missions[0].checkpoints[0].index == 0 && missions[0].checkpoints[0].name == "Start" &&
        missions[0].checkpoints[0].hash == 0x1234ABCDu);
  CHECK(missions[0].checkpoints[1].index == 1 && missions[0].checkpoints[1].detail == "Lose the cops" &&
        missions[0].checkpoints[1].hash == 0xDEADBEEFu);
  CHECK(missions[1].kind == MissionKind::Side && missions[1].order == 2 && missions[1].checkpoints.size() == 1 &&
        missions[1].checkpoints[0].hash == 0 && !missions[1].has_trigger);
  CHECK(FindMission(missions, "m_test_1") == &missions[0]);
  CHECK(FindMission(missions, "0x73E0C081") == &missions[0]);
  CHECK(FindMission(missions, "first job") == &missions[0]);
  CHECK(FindMission(missions, "missing") == nullptr);
}

void TestFullCatalogInDataMissionsTxt() {
  std::ifstream file("data/missions.txt", std::ios::binary);
  CHECK(file.good());
  std::stringstream text;
  text << file.rdbuf();
  const std::vector<MissionEntry> missions = ParseMissions(text.str());
  int story = 0;
  int side = 0;
  int with_script = 0;
  int with_cp_hashes = 0;
  std::set<std::string> ids;
  std::set<std::string> chapters;
  bool all_have_checkpoints = true;
  bool found_cartel_heist = false;
  bool found_mall_rats = false;
  for (const MissionEntry& m : missions) {
    CHECK(!m.id.empty() && !m.name.empty() && !m.chapter.empty());
    CHECK(ids.insert(m.id).second);
    if (m.checkpoints.empty()) all_have_checkpoints = false;
    if (m.script_hash != 0) ++with_script;
    if (!m.checkpoints.empty() && m.checkpoints[0].hash != 0) ++with_cp_hashes;
    if (m.kind == MissionKind::Story) {
      ++story;
      chapters.insert(m.chapter);
      if (m.id == "m_ban_carte" && m.checkpoints.size() >= 4 && m.script_hash == 0x73E0C081u) {
        found_cartel_heist = true;
      }
    } else {
      ++side;
      if (m.id == "csc_drt_mall" && m.checkpoints.size() >= 2 && m.script_hash == 0x3DBF3026u) {
        found_mall_rats = true;
      }
    }
  }
  CHECK(story == 94);
  CHECK(side == 51);
  CHECK(chapters.size() == 5);
  CHECK(all_have_checkpoints);
  CHECK(found_cartel_heist);
  CHECK(found_mall_rats);
  CHECK(with_script >= 130);
  CHECK(with_cp_hashes >= 130);
}

void TestLaunchEnvelopeSpliceAndPatch() {
  // Build an envelope with ParentRpc (low32 = 0x2ED9079E) and Service (low32 = 0x889E32F0).
  // Checkpoint key low32 is 0x5C3E68A7, so sorted insertion must land right between them (index 1).
  std::vector<uint8_t> svc_blob(16, 0);
  uint64_t svc_tag = kEnvTagService0FAC;
  uint32_t old_id = 42u;
  uint32_t old_hash = 0x11223344u;
  std::memcpy(svc_blob.data(), &svc_tag, 8);
  std::memcpy(svc_blob.data() + 8, &old_id, 4);
  std::memcpy(svc_blob.data() + 12, &old_hash, 4);

  const std::vector<uint8_t> env = MakeSyntheticEnvelope({
      {kEnvKeyParentRpc, {1, 2, 3, 4}},
      {kEnvKeyService, svc_blob},
  });

  LaunchEnvelopeInfo info;
  CHECK(ParseLaunchEnvelope(env.data(), env.size(), &info));
  CHECK(info.valid && info.canonical_slots && info.entry_count == 2);
  CHECK(info.has_parent_rpc && !info.has_story_service && !info.has_checkpoint_blob);
  CHECK(info.service_id == 42u && info.service_hash == 0x11223344u);

  // Patch story service ID in place.
  std::vector<uint8_t> patched = env;
  CHECK(PatchEnvelopeServiceId(&patched, 99u, kStoryActorServiceHash));
  CHECK(ParseLaunchEnvelope(patched.data(), patched.size(), &info));
  CHECK(info.has_story_service && info.service_id == 99u && info.service_hash == kStoryActorServiceHash);

  // Insert checkpoint sorted at index 1.
  std::vector<uint8_t> spliced;
  std::string mode;
  CHECK(SpliceCheckpointEnvelope(patched.data(), patched.size(), 0x33824F3Bu, &spliced, &mode));
  CHECK(mode == "insert-sorted");
  CHECK(ParseLaunchEnvelope(spliced.data(), spliced.size(), &info));
  CHECK(info.valid && info.canonical_slots && info.entry_count == 3);
  CHECK(info.checkpoint_index == 1 && info.has_checkpoint_blob && info.existing_checkpoint == 0x33824F3Bu);
  CHECK(info.entries[0].key_hash == kEnvKeyParentRpc && info.entries[1].key_hash == kEnvKeyCheckpoint &&
        info.entries[2].key_hash == kEnvKeyService);

  // Second splice replaces in place with exact same byte length.
  std::vector<uint8_t> replaced;
  CHECK(SpliceCheckpointEnvelope(spliced.data(), spliced.size(), 0x10D94553u, &replaced, &mode));
  CHECK(mode == "replace-in-place");
  CHECK(replaced.size() == spliced.size());
  CHECK(ParseLaunchEnvelope(replaced.data(), replaced.size(), &info));
  CHECK(info.existing_checkpoint == 0x10D94553u);

  // Reject truncated / corrupt envelopes.
  CHECK(!ParseLaunchEnvelope(spliced.data(), spliced.size() - 1, &info));
  std::vector<uint8_t> bad = spliced;
  bad[0] ^= 0xFF;
  CHECK(!SpliceCheckpointEnvelope(bad.data(), bad.size(), 0x10D94553u, &replaced, &mode));
}

// The story's service as it lies in the script heap: its tag, the id, the service's hash.
std::vector<uint8_t> Descriptor(uint32_t id, uint32_t service) {
  std::vector<uint8_t> out;
  PushLe<uint64_t>(&out, kEnvTagService0FAC);
  PushLe<uint32_t>(&out, id);
  PushLe<uint32_t>(&out, service);
  return out;
}

void TestTheStorysServiceIsFoundInTheHeap() {
  std::vector<uint8_t> heap(20, 0x5A);   // it need not lie at eight bytes
  const auto add = [&heap](const std::vector<uint8_t>& bytes) { heap.insert(heap.end(), bytes.begin(), bytes.end()); };
  CHECK(StoryServiceIn(heap.data(), heap.size()) == 0);
  add(Descriptor(12, kStoryActorServiceHash));
  heap.insert(heap.end(), 4, 0);
  add(Descriptor(400, 0x042879F4u));   // another service's id says nothing
  add(Descriptor(31, kStoryActorServiceHash));
  add(Descriptor(3, kStoryActorServiceHash));
  CHECK(StoryServiceIn(heap.data(), heap.size()) == 31);        // the last one given
  CHECK(StoryServiceIn(heap.data(), heap.size(), 40) == 40);    // of a piece looked at before
  CHECK(StoryServiceIn(heap.data(), heap.size() - 17) == 12);   // the second one is cut off with the rest
  // The hash without its tag, and an id no session comes to.
  std::vector<uint8_t> alike(8, 0);
  PushLe<uint32_t>(&alike, 77u);
  PushLe<uint32_t>(&alike, kStoryActorServiceHash);
  const std::vector<uint8_t> wild = Descriptor(0x80000000u, kStoryActorServiceHash);
  alike.insert(alike.end(), wild.begin(), wild.end());
  CHECK(StoryServiceIn(alike.data(), alike.size()) == 0);
  CHECK(StoryServiceIn(nullptr, 64, 5) == 5);
}

void TestWhichLaunchMayBecomeAMission() {
  const auto launch = [](uint32_t service, bool area, bool checkpoint) {
    LaunchEnvelopeInfo env;
    env.valid = true;
    env.service_hash = service;
    env.service_id = 9;
    env.has_trigger_area = area;
    env.checkpoint_index = checkpoint ? 0 : -1;
    return env;
  };
  CHECK(CanCarryAMission(launch(0x042879F4u, false, false)));
  CHECK(CanCarryAMission(launch(0x843A7830u, false, false)));
  CHECK(CanCarryAMission(launch(0x8A6A62BFu, false, false)));
  CHECK(!CanCarryAMission(launch(0x042879F4u, true, false)));             // one with an area to walk into
  CHECK(!CanCarryAMission(launch(0x843A7830u, false, true)));             // one with a checkpoint of its own
  CHECK(!CanCarryAMission(launch(kStoryActorServiceHash, false, false)));   // the story's own
  CHECK(!CanCarryAMission(launch(0x81B1B9D0u, false, false)));             // the free world itself
  CHECK(!CanCarryAMission(LaunchEnvelopeInfo{}));
}

void TestExtractAndFindCinematics() {
  std::ifstream file("data/missions.txt", std::ios::binary);
  CHECK(file.good());
  std::stringstream text;
  text << file.rdbuf();
  const std::vector<MissionEntry> missions = ParseMissions(text.str());
  const std::vector<CinematicEntry> cinematics = ExtractCinematics(missions);
  CHECK(cinematics.size() >= 180);
  std::set<std::string> ids;
  std::set<std::string> scenes;
  bool found_cartel_intro = false;
  bool found_cartel_left_behind = false;
  bool found_cartel_false_hope = false;
  for (const CinematicEntry& c : cinematics) {
    CHECK(!c.id.empty() && !c.mission_id.empty() && !c.scene_name.empty());
    CHECK(c.script_hash != 0 && c.checkpoint_hash != 0);
    CHECK(c.scene_name.rfind("Cinematics/", 0) == 0);
    CHECK(ids.insert(c.id).second);
    CHECK(scenes.insert(c.scene_name).second);
    if (c.mission_id == "m_ban_carte" && c.checkpoint_index == 0) found_cartel_intro = true;
    if (c.mission_id == "m_ban_carte" && c.checkpoint_index == 27) found_cartel_left_behind = true;
    if (c.mission_id == "m_ban_carte" && c.checkpoint_index == 37) found_cartel_false_hope = true;
  }
  CHECK(found_cartel_intro);
  CHECK(found_cartel_left_behind);
  CHECK(found_cartel_false_hope);
  const CinematicEntry* by_id = FindCinematic(cinematics, "m_ban_carte:0");
  CHECK(by_id != nullptr && by_id->checkpoint_hash == 0x33824F3Bu);
  const CinematicEntry* by_mission = FindCinematic(cinematics, "m_ban_carte");
  CHECK(by_mission != nullptr && by_mission->mission_id == "m_ban_carte");
  CHECK(FindCinematic(cinematics, "does_not_exist") == nullptr);
}

}  // namespace

int main() {
  TestParsesLinesAndCheckpoints();
  TestFullCatalogInDataMissionsTxt();
  TestLaunchEnvelopeSpliceAndPatch();
  TestTheStorysServiceIsFoundInTheHeap();
  TestWhichLaunchMayBecomeAMission();
  TestExtractAndFindCinematics();
  return test::Finish("missions_tests");
}
