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
//
// The game also drops a tell now and then (the ped has no task half a second later): it is told again in place,
// straight in. And a scene that played is watched while its clip lasts: let go by the game, it is told again.

#include <cstdint>
#include <string_view>

namespace gta6d {

enum class SceneWay { None, InPlace, AtSeat };

// One actor's scene on its way in, and while it plays.
struct SceneStart {
  uint32_t scene = 0;              // the one wished
  SceneWay way = SceneWay::None;   // how it was told last
  bool tried_place = false;
  bool tried_seat = false;
  uint64_t told_ms = 0;
  bool settled = false;            // it plays, or it was given up
  bool failed = false;             // given up: the game took it neither way
  int tells = 0;                   // how often it was told this way, since it last played
  bool straight = false;           // told again: straight into the scene, without its way in
  bool lost = false;               // the game holds nothing of it (no task, not in it)
  uint64_t lost_ms = 0;            // since then
  int lost_times = 0;              // how often it was told again after the game let it go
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

// A scene the game took holds its task at once (PED_HAS_USE_SCENARIO_TASK), long before its way in is over, and lets go
// of it for a moment now and then on its way (2026-12-17: 0.2 to 0.7 s told straight in, up to 1 s on a lean's way in).
// One that stays without it was dropped, and is told again, straight in: in place by then, or at once once the world
// stands (no time passes there, and one dropped as the world stood never comes back by itself). 2026-12-17, a film's
// Actors 1 and 4: "Lean Railing Front Drink Drunk" and "Lean Railing On Right Cellphone" told while the film
// stood were dropped when the world stood again before they leaned, time after time.
inline constexpr uint64_t kTaskShowsMs = 500;      // standing: the half second of the world a tell is given
inline constexpr uint64_t kDroppedForMs = 1500;    // running: without the task this long
// Actor 1's lean (holding a rifle, a zombie a step away) was taken at the third tell, and at the fifth: some
// scenes are taken only now and then, so they are asked for a good while (about 45 s of the world running).
inline constexpr int kMostTells = 30;
// A scene that played and that the game let go of (the ped has neither the task nor the scene) for this long while
// the world runs, or at once while it stands, is told again, straight in: a scene clip plays until its end.
inline constexpr uint64_t kLostForMs = 2500;
inline constexpr int kMostLosses = 12;

// The world's time a scene told while the world stands is let run (the film paused, frozen or scrubbed). Told by the
// film, it takes its pose (kScenePoseSeconds). Played by hand from the animation browser with its way in, the whole way
// in runs first, up to ten seconds of it: 2026-12-17, a film's C Actor stood with a newspaper half out after "Check
// Map" was played on a paused film (its way in had 1.2 s of the world, the scene was dropped mid-way and took no other).
inline constexpr float kScenePoseSeconds = 1.2f;
inline constexpr float kLongestHandWaySeconds = 10.0f;
inline float WorldForATell(bool by_hand_with_its_way_in, float way_in_seconds) {
  if (!by_hand_with_its_way_in) return kScenePoseSeconds;
  const float way = way_in_seconds > 0 ? way_in_seconds : 0.0f;
  return (way < kLongestHandWaySeconds ? way : kLongestHandWaySeconds) + kScenePoseSeconds;
}

// A scene told while the film played and not yet in its pose when the film stopped: the game holds its task, and with no
// time passing it never goes in (the latency pass, 2026-12-18: after a plugin swap three leans told 0.3 s into a play
// held their tasks for the 2.5 s it played, and stood empty from the stop on). While the world stands such a tell is
// let run its time until the game plays it, for at most kTellRunsMs of the world after the tell: the first tells after a
// plugin swap played 3.75 to 3.98 s of the world after them, and once not within 6 s (the clips load for new peds).
inline constexpr uint64_t kTellRunsMs = 10000;
inline bool WorldRunsForATell(bool world_stands, bool has_task, bool active, bool settled, uint64_t world_ms_since_tell) {
  return world_stands && has_task && !active && !settled && world_ms_since_tell < kTellRunsMs;
}

// What to do now for an actor who is to play `wanted` (not 0). `active`: the game says its ped is in a scenario.
// `has_task`: it has the task of one (on its way in, or in it). `stands`: the world's time stands now and no moment of
// it is being let run. `known`: the way that worked for this scene before (None when it was not played yet).
// `for_seat`: its name says it is made for a seat. After a TellInPlace or TellAtSeat, `straight` says whether to tell
// it without its way in.
inline SceneStep NextSceneStep(SceneStart* start, uint32_t wanted, bool active, bool has_task, bool stands, SceneWay known,
                               bool for_seat, uint64_t now_ms) {
  const auto tell_again = [&](SceneWay way) {
    start->way = way;
    start->straight = true;
    start->told_ms = now_ms;
    start->lost = false;
    return way == SceneWay::AtSeat ? SceneStep::TellAtSeat : SceneStep::TellInPlace;
  };
  if (start->scene != wanted) {
    *start = SceneStart{};
    start->scene = wanted;
    const bool seat_first = known == SceneWay::AtSeat || (known == SceneWay::None && for_seat);
    start->way = seat_first ? SceneWay::AtSeat : SceneWay::InPlace;
    (start->way == SceneWay::AtSeat ? start->tried_seat : start->tried_place) = true;
    start->told_ms = now_ms;
    start->tells = 1;
    return start->way == SceneWay::AtSeat ? SceneStep::TellAtSeat : SceneStep::TellInPlace;
  }
  if (start->failed) return SceneStep::Nothing;
  // Since when the game has held nothing of it.
  if (active || has_task) {
    start->lost = false;
  } else if (!start->lost) {
    start->lost = true;
    start->lost_ms = now_ms;
  }
  const uint64_t without = start->lost ? now_ms - start->lost_ms : 0;
  if (start->settled) {
    // It plays: told again when the game let it go.
    if (!start->lost || (!stands && without < kLostForMs)) return SceneStep::Nothing;
    if (start->lost_times >= kMostLosses) {
      start->failed = true;
      start->way = SceneWay::None;
      return SceneStep::GiveUp;
    }
    ++start->lost_times;
    start->settled = false;
    start->tells = 1;
    return tell_again(start->way);
  }
  if (active) {
    start->settled = true;
    return SceneStep::Nothing;
  }
  const uint64_t waited = now_ms - start->told_ms;
  // Dropped in place: told again there, a few times, before anything else is tried.
  const bool dropped = start->lost && (stands ? waited >= kTaskShowsMs : without >= kDroppedForMs);
  if (start->way == SceneWay::InPlace && dropped) {
    if (start->tells < kMostTells) {
      ++start->tells;
      return tell_again(SceneWay::InPlace);
    }
    // A lean is no seat (told at one it hung 0.45 m up, leaning on nothing): only a scene made for one goes there.
    if (for_seat && !start->tried_seat) {
      start->tried_seat = true;
      start->tells = 1;
      start->straight = false;
      start->way = SceneWay::AtSeat;
      start->told_ms = now_ms;
      start->lost = false;
      return SceneStep::TellAtSeat;
    }
    start->settled = true;
    start->failed = true;
    start->way = SceneWay::None;
    return SceneStep::GiveUp;
  }
  if (waited < (start->way == SceneWay::AtSeat ? kSeatTakesMs : kPlaceTakesMs)) return SceneStep::Nothing;
  // Held all that time and never played: a seat of a scene whose name does not say so, or the other way round.
  if (!start->tried_seat) {
    start->tried_seat = true;
    start->way = SceneWay::AtSeat;
    start->told_ms = now_ms;
    start->tells = 1;
    start->lost = false;
    return SceneStep::TellAtSeat;
  }
  if (!start->tried_place) {
    start->tried_place = true;
    start->way = SceneWay::InPlace;
    start->told_ms = now_ms;
    start->tells = 1;
    start->lost = false;
    return SceneStep::TellInPlace;
  }
  start->settled = true;
  start->failed = true;
  start->way = SceneWay::None;
  return SceneStep::GiveUp;
}

// A scene given up is asked for again, from its first tell, when the person does something that would show it: the
// mark moved, the film started or stopped playing, or the playhead was moved while the film stands. Given up for good,
// it stayed off whatever they did until the playhead left the clip (2026-12-17: after a long session the game took no
// scene at all, and rebuilding the film did not help; after a restart of the game the same film played them at the
// first tell). Nothing is asked again by itself:
// thirty tells run the world for half a minute. But once when the place has come (`place_came`, SceneAndPlace).
inline bool SceneTriedAgain(bool failed, bool mark_moved, bool runs_now, bool ran_then, int frame_now, int frame_then,
                            bool place_came = false) {
  if (!failed) return false;
  if (mark_moved || place_came || runs_now != ran_then) return true;
  return !runs_now && frame_now != frame_then;
}

// A film opened in another part of the map tells its scenes while the ground under them is still on its way, and the game
// took none of them there (2026-12-26: kneeling, looking through binoculars and on patrol, all three stood about until the
// film was played). Told again when the place had come, it took them all. This is one scene's round of tells, from the
// first to where it is given up; with a place that was there from the first, another round would be no other.
class SceneAndPlace {
 public:
  // Each tick of the round. `came`: how many places have come so far.
  void Tick(bool place_comes, int came) {
    if (!place_comes) return;
    early_ = true;
    came_ = came;
  }
  // Given up: it is asked for again now.
  bool Again(bool runs, int came) const { return early_ && !runs && came != came_; }
  // It plays, but its ped sank: a scene begun before what it stands on had come (the deck of a loader, a roof, a bridge)
  // has the game set the ped down on the ground there is, and there it stays (2026-12-26: a man 1.7 m deep in the deck,
  // in two of three openings from 9 km away). Told again as soon as there is something to stand on at its place
  // (`ground`), and at the latest when the place has come. `told_again`: how often it was for this.
  bool Sank(bool runs, int came, float ped_y, float place_y, bool ground, int told_again) const {
    return early_ && !runs && told_again < kMostLifts && ped_y < place_y - kSunk && (ground || came != came_);
  }
  // Whether it is worth looking for the ground: it sank, and may be told again.
  bool MaySink(bool runs, float ped_y, float place_y, int told_again) const {
    return early_ && !runs && told_again < kMostLifts && ped_y < place_y - kSunk;
  }
  static constexpr float kSunk = 0.3f;     // metres: more than a scene's own way of standing (3 to 5 cm)
  static constexpr int kMostLifts = 3;

 private:
  bool early_ = false;
  int came_ = 0;
};

// A scene's way in (a ped sits down, lies down, takes out its phone) is played when the person plays it by hand from
// the browser, or when its clip eases in (core/scene_ease.h) and the film plays into the frames before it. A clip
// without an ease is a cut: its actor goes straight into the scene wherever the film is told, playing or not. Played
// with its way in from the clip's start, the person's leans by a car took 9 s to be leaning (the drink and the phone
// came out first); a scene put back to its start each time the playhead moved in it looked like several animations.
inline bool SceneEnters(bool by_hand, bool in_its_way_in) { return by_hand || in_its_way_in; }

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
