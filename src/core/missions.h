#pragma once

// Story and side missions with checkpoints: offered in a dedicated section of the Scenes window
// so players can jump straight to a mission or checkpoint with outfit continuity without mixing
// stock game content into their saved scenes.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

enum class MissionKind { Story, Side };

struct MissionCheckpoint {
  std::string id;        // internal checkpoint key
  int index = 0;         // 0-based checkpoint index in the mission flow
  uint32_t hash = 0;     // build 1.0.2.1 32-bit checkpoint hash (0 when unspecified)
  std::string name;      // short checkpoint title
  std::string detail;    // what happens here (e.g. start location / beat)
};

struct MissionEntry {
  std::string id;        // internal mission / script identifier
  MissionKind kind = MissionKind::Story;
  int order = 0;         // chronological story order
  uint32_t script_hash = 0;   // build 1.0.2.1 compiled script program hash (0 when unknown)
  uint32_t mission_hash = 0;  // joaat(mission_id) used by blip & mission-flag natives (0 when unknown)
  uint32_t flow_node = 0;     // story000 flow graph jump node id (0 when unknown)
  bool has_trigger = false;   // true when trigger coordinates are present
  float trigger[4] = {};      // game-space trigger {x, y, z, heading}
  std::string chapter;   // e.g. "Chapter 1: Just Like Paradise"
  std::string name;      // mission display title
  std::string lead;      // playable lead(s), e.g. "Jason & Lucia"
  std::string area;      // location / district
  std::vector<MissionCheckpoint> checkpoints;
};

// Parses data/missions.txt (pipe-delimited lines, '#' comments).
std::vector<MissionEntry> ParseMissions(std::string_view text);

// Finds a mission by its id, hex script hash ("0x73E0C081"), or case-insensitive display name.
const MissionEntry* FindMission(const std::vector<MissionEntry>& missions, std::string_view query);

}  // namespace gta6d
