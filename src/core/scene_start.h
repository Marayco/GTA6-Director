#pragma once

// How a scene is started on an actor (GTA VI; measured 2026-12-15).
//
// Most scenes start where the ped stands, and the game says the ped is in its scenario only after
// the way in: under two seconds for crossed arms, six to eight for leaning on a wall, over ten for
// lying down. A scene made for a seat (a sofa, a bench, a chair, a bar stool, a bed, a curb, steps)
// does not start so: the ped keeps the task and never goes into it. Told at a position instead, the
// ped is put with its middle at that point, seated, within two seconds. So a scene whose name has a
// seat in it is told at a seat over the actor's mark first and the others in place, each way is
// given the time it takes, and then the other way is tried; the way that worked is remembered for
// the scene, and one that takes neither way (a woman's scene on a man) is given up.

#include <cstdint>
#include <string_view>

namespace gta6d {

enum class SceneWay { None, InPlace, AtSeat };

// One actor's scene on its way in.
struct SceneStart {
  uint32_t scene = 0;              // the one wished
  SceneWay way = SceneWay::None;   // how it was told last
  bool tried_place = false;
  bool tried_seat = false;
  uint64_t told_ms = 0;
  bool settled = false;            // it plays, or it was given up
  bool failed = false;             // given up: the game took it neither way
};

enum class SceneStep { Nothing, TellInPlace, TellAtSeat, GiveUp };

// How long the game is given to take a scene before the other way is tried. At a seat it took up to
// 3.3 s; in place up to 10.4 s (lying down on the ground), which a wait of 2.5 s called refused.
inline constexpr uint64_t kSeatTakesMs = 4000;
inline constexpr uint64_t kPlaceTakesMs = 13000;

// Whether a scene is made for a seat, by its name. Of those tried in place none started: sofas,
// benches, chairs, stools, beds, booths, bleachers, a curb, steps. (A ledge and a railing to sit on
// start in place, slowly.)
inline bool SceneIsForASeat(std::string_view name) {
  for (std::string_view word : {"Sofa", "Bench", "Chair", "chair", "Stool", "Bed", "Booth", "Bleachers", "Curb", "Steps"}) {
    if (name.find(word) != std::string_view::npos) return true;
  }
  return false;
}

// What to do now for an actor who is to play `wanted` (not 0). `active`: the game says its ped is in
// a scenario. `known`: the way that worked for this scene before (None when it was not played yet).
// `for_seat`: its name says it is made for a seat.
inline SceneStep NextSceneStep(SceneStart* start, uint32_t wanted, bool active, SceneWay known, bool for_seat,
                               uint64_t now_ms) {
  if (start->scene != wanted) {
    *start = SceneStart{};
    start->scene = wanted;
    const bool seat_first = known == SceneWay::AtSeat || (known == SceneWay::None && for_seat);
    start->way = seat_first ? SceneWay::AtSeat : SceneWay::InPlace;
    (start->way == SceneWay::AtSeat ? start->tried_seat : start->tried_place) = true;
    start->told_ms = now_ms;
    return start->way == SceneWay::AtSeat ? SceneStep::TellAtSeat : SceneStep::TellInPlace;
  }
  if (start->settled) return SceneStep::Nothing;
  if (active) {
    start->settled = true;
    return SceneStep::Nothing;
  }
  if (now_ms - start->told_ms < (start->way == SceneWay::AtSeat ? kSeatTakesMs : kPlaceTakesMs)) return SceneStep::Nothing;
  if (!start->tried_seat) {
    start->tried_seat = true;
    start->way = SceneWay::AtSeat;
    start->told_ms = now_ms;
    return SceneStep::TellAtSeat;
  }
  if (!start->tried_place) {
    start->tried_place = true;
    start->way = SceneWay::InPlace;
    start->told_ms = now_ms;
    return SceneStep::TellInPlace;
  }
  start->settled = true;
  start->failed = true;
  start->way = SceneWay::None;
  return SceneStep::GiveUp;
}

// A scene's way in (a ped sits down, lies down, takes out its phone) is played when the film plays through the
// clip's first frames, or the person plays it by hand from the browser. Told anywhere else (the playhead put
// inside the clip, paused there, played on from its middle) the ped goes straight into the scene: a scene put
// back to its start each time the playhead moved in it looked like several animations. Frames of the film.
inline constexpr int kEnterWithinFrames = 45;
inline bool SceneEnters(bool by_hand, bool film_plays, int frames_into_clip) {
  if (by_hand) return true;
  return film_plays && frames_into_clip >= 0 && frames_into_clip <= kEnterWithinFrames;
}

// A ped put on its mark is put there by the next frame's orders, and a scene told before that is
// lost with it (2026-12-15: a pair chosen for two who were moved together in the same step never sat
// down). So a scene begins once the mark has stood this many frames.
inline constexpr int kMarkStandsFrames = 4;
inline bool SceneMayBegin(int frames_the_mark_stood) { return frames_the_mark_stood >= kMarkStandsFrames; }

// How high over the floor a seat scene is told, for an actor whose mark is on the floor, by the
// scene's name: a bar stool's seat, a curb's and a step's, or else a sofa's, a bench's or a chair's.
// (Bleachers, booths and cabana beds start at a seat too, but not at a height that was found: told
// 0.45 m up the ped ends under the floor, told 1.5 m up it hangs in the air.)
inline float SceneSeatHeight(std::string_view name) {
  const auto has = [&](std::string_view word) { return name.find(word) != std::string_view::npos; };
  if (has("Bar Stool")) return 0.75f;
  if (has("Curb")) return 0.15f;
  if (has("Steps")) return 0.2f;
  return 0.45f;
}

// Whether a mark is on a seat already (the person put the actor on a real bench): the floor half a
// metre in front of it is lower by a seat's height, not level with it and not a drop.
inline bool MarkIsOnASeat(float mark_y, bool floor_found, float floor_in_front_y) {
  if (!floor_found) return false;
  const float lower = mark_y - floor_in_front_y;
  return lower > 0.25f && lower < 1.1f;
}

}  // namespace gta6d
