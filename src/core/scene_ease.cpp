#include "core/scene_ease.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

#include "core/anim_names.h"

namespace gta6d {
namespace {

int EndOf(const Clip& clip) { return clip.start + std::max(0, clip.length); }

int FramesOf(float world_seconds, float world_per_film, int fps) {
  if (!(world_seconds > 0) || !(world_per_film > 0) || fps <= 0) return 0;
  return static_cast<int>(std::lround(static_cast<double>(world_seconds) / world_per_film * fps));
}

}  // namespace

EaseSpan EaseFrames(const std::vector<Clip>& clips, size_t index, float in_seconds, float out_seconds, float world_per_film,
                    int fps, int film_length) {
  EaseSpan span;
  if (index >= clips.size()) return span;
  const Clip& clip = clips[index];
  if (!IsScenePath(clip.label)) return span;
  // Room: from the end of the clip before it (or the film's first frame) to the start of the one after (or its end).
  int room_from = 0;
  int room_to = std::max(film_length, EndOf(clip));
  for (size_t i = 0; i < clips.size(); ++i) {
    if (i == index) continue;
    const Clip& other = clips[i];
    if (EndOf(other) <= clip.start) room_from = std::max(room_from, EndOf(other));
    if (other.start >= EndOf(clip)) room_to = std::min(room_to, other.start);
    // One overlapping it leaves no room at that end.
    if (other.start < clip.start && EndOf(other) > clip.start) room_from = clip.start;
    if (other.start < EndOf(clip) && EndOf(other) > EndOf(clip)) room_to = EndOf(clip);
  }
  if (clip.ease_in) {
    const int needed = FramesOf(in_seconds, world_per_film, fps);
    span.before = std::max(0, std::min(needed, clip.start - room_from));
    // Short of room, the way in lands late, inside the clip; one that would land after the clip's end (the film at 4x,
    // the world held to its own pace) is never seen: the clip is cut into straight instead.
    if (needed - span.before >= std::max(1, clip.length)) span.before = 0;
  }
  if (clip.ease_out) span.after = std::max(0, std::min(FramesOf(out_seconds, world_per_film, fps), room_to - EndOf(clip)));
  return span;
}

SceneAt SceneClipAt(const std::vector<Clip>& clips, const std::vector<WaySeconds>& ways, int frame, bool runs,
                    float world_per_film, int fps, int film_length) {
  SceneAt at;
  // Inside a clip first: the last one that holds the frame, as the director has always taken it.
  for (size_t i = 0; i < clips.size(); ++i) {
    const Clip& clip = clips[i];
    if (frame >= clip.start && frame < EndOf(clip) && IsScenePath(clip.label)) {
      at.index = static_cast<int>(i);
      at.part = ScenePart::Inside;
    }
  }
  if (at.index >= 0 || !runs) return at;
  // Any clip at all under the frame (a walk's, a pose) has the actor: no ease of another is played over it.
  for (const Clip& clip : clips) {
    if (frame >= clip.start && frame < EndOf(clip)) return at;
  }
  for (size_t i = 0; i < clips.size() && i < ways.size(); ++i) {
    const Clip& clip = clips[i];
    if (!IsScenePath(clip.label) || (!clip.ease_in && !clip.ease_out)) continue;
    const EaseSpan span = EaseFrames(clips, i, ways[i].in, ways[i].out, world_per_film, fps, film_length);
    if (span.before > 0 && frame >= clip.start - span.before && frame < clip.start) {
      at.index = static_cast<int>(i);
      at.part = ScenePart::WayIn;
      return at;
    }
    if (span.after > 0 && frame >= EndOf(clip) && frame < EndOf(clip) + span.after) {
      at.index = static_cast<int>(i);
      at.part = ScenePart::WayOut;
      return at;
    }
  }
  return at;
}

bool NoteWay(SceneWayBook* book, uint32_t scene, bool way_in, double ms) {
  if (!book || scene == 0 || !(ms > 0) || ms > kLongestWaySeconds * 1000.0) return false;
  SceneWayTimes& times = (*book)[scene];
  uint32_t& kept = way_in ? times.in_ms : times.out_ms;
  const uint32_t now = static_cast<uint32_t>(std::lround(ms));
  const uint32_t next = kept == 0 || now >= kept ? now : static_cast<uint32_t>(std::lround(kept * 0.7 + now * 0.3));
  if (next == kept) return false;
  kept = next;
  return true;
}

std::string FormatSceneWays(const SceneWayBook& book) {
  std::string text;
  for (const auto& [scene, times] : book) {
    char line[64];
    std::snprintf(line, sizeof(line), "%08X %u %u\n", scene, times.in_ms, times.out_ms);
    text += line;
  }
  return text;
}

SceneWayBook ParseSceneWays(const std::string& text) {
  SceneWayBook book;
  std::istringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    std::istringstream words(line);
    unsigned scene = 0, in_ms = 0, out_ms = 0;
    if (!(words >> std::hex >> scene >> std::dec >> in_ms >> out_ms) || scene == 0) continue;
    if (in_ms > kLongestWaySeconds * 1000.0f) in_ms = 0;
    if (out_ms > kLongestWaySeconds * 1000.0f) out_ms = 0;
    book[scene] = SceneWayTimes{in_ms, out_ms};
  }
  return book;
}

WaySeconds WaysOf(const SceneWayBook& book, uint32_t scene) {
  WaySeconds ways{kGuessWayInSeconds, kGuessWayOutSeconds};
  const auto found = book.find(scene);
  if (found == book.end()) return ways;
  if (found->second.in_ms) ways.in = static_cast<float>(found->second.in_ms) / 1000.0f;
  if (found->second.out_ms) ways.out = static_cast<float>(found->second.out_ms) / 1000.0f;
  return ways;
}

}  // namespace gta6d
