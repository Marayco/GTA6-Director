#pragma once

// How far each of a film's people, vehicles and clips is from where the film has it, tick by tick (`sync` command):
// measured in the game what tests/sync_tests.cpp measures of a game that is played.
//
// The camera and the clips are looked at as a tick begins, before anything is told or put: the game has just moved everything
// by the last frame's step. People on foot and vehicles are looked at as it ends, once those the step left off are put where the
// film has them: the picture shows them there.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace gta6d {

struct SyncRow {
  uint64_t tick = 0;
  double film = 0;         // the film's frame it is compared at (with a part of one)
  float step_ms = 0;       // of the world's, that the last frames moved it
  int item = 0;
  char kind = ' ';         // 'v' a vehicle on a drive, 'w' someone who walks, 'c' a clip, 'p' someone who stands, 'k' the camera
  bool stands = false;     // the film stands: paused, or put at this moment by hand
  bool picture = false;    // a video's picture is made of this: its world stands, everything put
  float place[3] = {};     // where the game has it
  float heading = 0;       // degrees
  float metres = 0;        // off, over the ground
  float degrees = 0;       // someone on foot is turned no faster than core/game_walk.h kTurnsWithThePlan: told, not held to the limit
  float clip_ms = 0;       // of the clip
  float points[9] = {};    // the left hand, the right hand and the pelvis, in the world: the pose
  bool posed = false;
};

struct SyncOff {
  uint32_t rows = 0, over = 0;   // over: past the limit
  float metres = 0, degrees = 0, clip_ms = 0;   // the most
  double sum = 0;                // of metres
};

// The limits of tests/sync_tests.cpp, for what is played.
inline constexpr float kSyncMetres = 0.05f;
inline constexpr float kSyncDegrees = 1.0f;
inline constexpr float kSyncClipMs = 1000.0f / 60.0f;

class SyncWatch {
 public:
  static constexpr size_t kMost = 120000;

  void Begin() {
    rows_.clear();
    offs_.clear();
    on_ = true;
  }
  void End() { on_ = false; }
  bool on() const { return on_; }
  void Add(const SyncRow& row) {
    if (!on_) return;
    SyncOff& off = offs_[{row.item, row.kind}];
    ++off.rows;
    off.metres = std::max(off.metres, row.metres);
    off.degrees = std::max(off.degrees, row.degrees);
    off.clip_ms = std::max(off.clip_ms, row.clip_ms);
    off.sum += row.metres;
    const bool on_foot = row.kind == 'w' || row.kind == 'p';
    if (row.metres > kSyncMetres || (!on_foot && row.degrees > kSyncDegrees) || row.clip_ms > kSyncClipMs) ++off.over;
    if (rows_.size() < kMost) rows_.push_back(row);
  }
  size_t rows() const { return rows_.size(); }
  const std::map<std::pair<int, char>, SyncOff>& offs() const { return offs_; }

  // One line each, for a spreadsheet. `pictures`: a video's alone, without the ticks' numbers: the same film made twice
  // gives the same file.
  std::string Csv(bool pictures) const {
    std::string out = pictures ? "film,item,kind,x,y,z,heading,metres,degrees,clip_ms,lx,ly,lz,rx,ry,rz,px,py,pz\n"
                               : "tick,film,step_ms,item,kind,stands,picture,x,y,z,heading,metres,degrees,clip_ms,lx,ly,lz,rx,ry,rz,px,py,pz\n";
    char text[400];
    for (const SyncRow& row : rows_) {
      if (pictures && !row.picture) continue;
      int n = 0;
      if (!pictures) {
        n = std::snprintf(text, sizeof(text), "%llu,%.4f,%.4f,%d,%c,%d,%d,", static_cast<unsigned long long>(row.tick), row.film, row.step_ms, row.item,
                          row.kind, row.stands ? 1 : 0, row.picture ? 1 : 0);
      } else {
        n = std::snprintf(text, sizeof(text), "%.4f,%d,%c,", row.film, row.item, row.kind);
      }
      out.append(text, static_cast<size_t>(std::max(0, n)));
      n = std::snprintf(text, sizeof(text), "%.4f,%.4f,%.4f,%.3f,%.4f,%.3f,%.2f", row.place[0], row.place[1], row.place[2], row.heading, row.metres,
                        row.degrees, row.clip_ms);
      out.append(text, static_cast<size_t>(std::max(0, n)));
      for (const float point : row.points) {
        if (row.posed) {
          n = std::snprintf(text, sizeof(text), ",%.4f", point);
          out.append(text, static_cast<size_t>(std::max(0, n)));
        } else {
          out.push_back(',');
        }
      }
      out.push_back('\n');
    }
    return out;
  }

 private:
  bool on_ = false;
  std::vector<SyncRow> rows_;
  std::map<std::pair<int, char>, SyncOff> offs_;
};

}  // namespace gta6d
