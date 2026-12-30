#pragma once

// Story and side missions with checkpoints: offered in a dedicated section of the Scenes window
// so players can jump straight to a mission or checkpoint with outfit continuity without mixing
// stock game content into their saved scenes.

#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

enum class MissionKind { Story, Side };

struct MissionCheckpoint {
  std::string id;       // internal checkpoint key
  int index = 0;        // 0-based checkpoint index in the mission flow
  std::string name;     // short checkpoint title
  std::string detail;   // what happens here (e.g. start location / beat)
};

struct MissionEntry {
  std::string id;       // internal mission / script identifier
  MissionKind kind = MissionKind::Story;
  int order = 0;        // chronological story order
  std::string chapter;  // e.g. "Chapter 1: Just Like Paradise"
  std::string name;     // mission display title
  std::string lead;     // playable lead(s), e.g. "Jason & Lucia"
  std::string area;     // location / district
  std::vector<MissionCheckpoint> checkpoints;
};

// Parses data/missions.txt (pipe-delimited lines, '#' comments).
std::vector<MissionEntry> ParseMissions(std::string_view text);

}  // namespace gta6d
