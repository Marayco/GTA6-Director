#include "core/film_tracks.h"

#include <algorithm>
#include <utility>

#include "core/body_follow.h"
#include "core/body_play.h"

namespace gta6d {

std::vector<int> KeepTracks(BodyFile* file, const std::vector<int>& film, const std::vector<uint8_t>& cast, size_t most) {
  const size_t count = file->tracks.size();
  std::vector<int> now(count);
  for (size_t i = 0; i < count; ++i) now[i] = static_cast<int>(i);
  size_t prop_count = 0;
  for (const BodyTrack& track : file->tracks) {
    if (track.is_prop()) ++prop_count;
  }
  if (count <= most) return now;
  const size_t keep_props = std::min(prop_count, most);
  const size_t keep_actors = most - keep_props;
  std::vector<TrackWorth> worth(count);
  for (size_t i = 0; i < count; ++i) {
    worth[i].cast = i < cast.size() && cast[i] != 0;
    if (file->tracks[i].is_prop()) {
      worth[i].cast = false;
      worth[i].samples = 0;
      continue;
    }
    for (const BodyBlock& block : file->tracks[i].blocks) worth[i].samples += block.times.size();
  }
  for (size_t rank = 0; rank < film.size(); ++rank) {
    if (film[rank] < 0 || static_cast<size_t>(film[rank]) >= count) continue;
    TrackWorth& one = worth[static_cast<size_t>(film[rank])];
    if (one.in_film < 0) one.in_film = static_cast<int>(rank);
  }
  std::fill(now.begin(), now.end(), -1);
  std::vector<BodyTrack> kept;
  for (const size_t i : TracksToKeep(worth, keep_actors)) {
    if (file->tracks[i].is_prop()) continue;
    now[i] = static_cast<int>(kept.size());
    kept.push_back(std::move(file->tracks[i]));
  }
  // Always preserve rigged prop skeleton tracks alongside the kept actor tracks.
  size_t added_props = 0;
  for (size_t i = 0; i < count && added_props < keep_props; ++i) {
    if (!file->tracks[i].is_prop()) continue;
    now[i] = static_cast<int>(kept.size());
    kept.push_back(std::move(file->tracks[i]));
    ++added_props;
  }
  file->tracks = std::move(kept);
  return now;
}

void KeepTheFilmsTracks(Recording* recording, BodyFile* file, const std::vector<uint8_t>& cast, const Shot& shot,
                        const std::vector<int>& again, size_t most) {
  if (file->tracks.size() <= most) return;
  std::vector<int> film = {recording->movement_track};
  for (const size_t one : PeopleForTheFilm(*recording, shot, again)) film.push_back(recording->others[one].movement);
  const std::vector<int> now = KeepTracks(file, film, cast, most);
  const auto number = [&](int was) { return was >= 0 && static_cast<size_t>(was) < now.size() ? now[static_cast<size_t>(was)] : -1; };
  recording->movement_track = number(recording->movement_track);
  for (OtherTrack& track : recording->others) {
    if (track.movement < 0) continue;
    track.movement = number(track.movement);
    track.movement_let_go = track.movement < 0;
  }
}

HowTheyMove HowTheyMoveIn(const Shot& shot, const Recording& recording, const Recorded& made) {
  HowTheyMove out;
  for (const int id : made.others) {
    const auto item = std::find_if(shot.items.begin(), shot.items.end(), [&](const Item& one) { return one.id == id; });
    if (item == shot.items.end() || item->kind != ItemKind::Actor) continue;
    ++out.people;
    if (HasRealMovement(*item)) {
      ++out.as_recorded;
      continue;
    }
    if (item->walks.empty()) {
      ++out.only_sit;
      continue;
    }
    const auto track = std::find_if(recording.others.begin(), recording.others.end(), [&](const OtherTrack& one) {
      return !one.vehicle && one.key >= 0 && made.Of(one.key) == id;
    });
    const bool known = track != recording.others.end();
    ++(known && track->movement_let_go ? out.no_room : known && track->movement_given_up ? out.given_up : out.walk);
    if (!item->gun.aims.empty() || !item->gun.shots.empty()) ++out.armed;
  }
  return out;
}

}  // namespace gta6d
