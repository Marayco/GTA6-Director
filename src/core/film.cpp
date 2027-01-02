#include "core/film.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <set>
#include <utility>

#include "core/act_clips.h"
#include "core/camera_track.h"
#include "core/performance.h"
#include "core/recorded_sky.h"
#include "core/ride.h"

namespace gta6d {
namespace {

constexpr int kTapeColours = 8;
const std::string kNoLabel;

Item MakeItem(int id, ItemKind kind, std::string name, std::string detail, int tape) {
  Item item;
  item.id = id;
  item.kind = kind;
  item.name = std::move(name);
  item.detail = std::move(detail);
  item.tape = tape;
  return item;
}

// The first tape colour no item of the shot has; the last one when every colour is taken.
int FreeTape(const Shot& shot) {
  int tape = 0;
  for (; tape < kTapeColours - 1; ++tape) {
    const bool used = std::any_of(shot.items.begin(), shot.items.end(), [tape](const Item& item) { return item.tape == tape; });
    if (!used) break;
  }
  return tape;
}

template <typename T>
size_t BytesOf(const std::vector<T>& list) {
  return list.size() * sizeof(T);
}

template <typename T>
size_t BytesOf(const CowVec<T>& list) {
  return list.size() * sizeof(T);
}

}  // namespace

size_t FilmBytes(const Film& film) {
  size_t bytes = sizeof(Film);
  for (const Shot& shot : film.shots) {
    bytes += sizeof(Shot) + BytesOf(shot.overlays) + BytesOf(shot.blasts) + BytesOf(shot.effects) + BytesOf(shot.doors) + BytesOf(shot.skies) + BytesOf(shot.places);
    for (const WorldDoor& door : shot.doors) bytes += BytesOf(door.keys);
    for (const WorldSky& sky : shot.skies) bytes += BytesOf(sky.hours) + BytesOf(sky.weather);
    for (const Item& item : shot.items) {
      bytes += sizeof(Item) + BytesOf(item.keys) + BytesOf(item.views) + BytesOf(item.clips) + BytesOf(item.played) +
               BytesOf(item.parts) + BytesOf(item.dress) + BytesOf(item.dress_parts) + BytesOf(item.gun.held) + BytesOf(item.gun.aims) + BytesOf(item.gun.shots) +
               BytesOf(item.gun.reloads) + BytesOf(item.gun.picked_up) + BytesOf(item.gun.setups) + BytesOf(item.dress_sets) + BytesOf(item.dress_at) + BytesOf(item.dress_tied) +
               BytesOf(item.transform_keys);
      for (const DressSet& set : item.dress_sets) bytes += BytesOf(set.dress) + BytesOf(set.undress) + BytesOf(set.dress_parts);
      for (const Walk& walk : item.walks) {
        bytes += sizeof(Walk) + BytesOf(walk.points) + BytesOf(walk.take) + BytesOf(walk.jumps) + BytesOf(walk.climbs) + BytesOf(walk.chute);
      }
      for (const Drive& drive : item.drives) {
        bytes += sizeof(Drive) + BytesOf(drive.points) + BytesOf(drive.take) + BytesOf(drive.wheels) + BytesOf(drive.rotors) + BytesOf(drive.burnouts) +
                 BytesOf(drive.doors) + BytesOf(drive.engine_off) + BytesOf(drive.siren_on) + BytesOf(drive.radio_on) + BytesOf(drive.horn_on) +
                 BytesOf(drive.tyres) + BytesOf(drive.windows) + BytesOf(drive.later_damage);
      }
    }
    bytes += BytesOf(shot.things);
    for (const WorldThing& thing : shot.things) bytes += BytesOf(thing.keys);
    bytes += ThingWaysBytes(shot.thing_ways);
    bytes += BytesOf(shot.winds);
    for (const WorldWind& wind : shot.winds) bytes += BytesOf(wind.keys);
    bytes += BytesOf(shot.vegetation);
    for (const WorldVegetation& veg : shot.vegetation) {
      bytes += BytesOf(veg.damage) + BytesOf(veg.keys);
      for (const VegBranchKey& k : veg.keys) bytes += BytesOf(k.branches);
    }
    bytes += BytesOf(shot.wheel_fx);
    for (const WorldWheelFx& wf : shot.wheel_fx) bytes += BytesOf(wf.events);
    bytes += BytesOf(shot.ped_stains);
    for (const WorldPedStains& ps : shot.ped_stains) bytes += BytesOf(ps.keys);
    bytes += BytesOf(shot.vehicle_dirt);
    for (const WorldVehicleDirt& vd : shot.vehicle_dirt) bytes += BytesOf(vd.keys);
    bytes += shot.scene_clock.size() * sizeof(ClockTick);
  }
  return bytes;
}

size_t UndoStepsToDrop(const std::vector<size_t>& sizes) {
  size_t kept = 0, bytes = 0;
  // From the newest back, as many as fit.
  for (size_t i = sizes.size(); i-- > 0;) {
    bytes += sizes[i];
    if (kept >= kUndoSteps || (kept >= kUndoStepsLeast && bytes > kUndoBytes)) break;
    ++kept;
  }
  return sizes.size() - kept;
}

Film GameFilm() {
  Film film;
  film.fps = 60;
  Shot shot;
  shot.id = 1;
  shot.name = "Scene";
  shot.length = 600;
  shot.items.push_back(MakeItem(2, ItemKind::Camera, "Camera 1", {}, 4));
  film.shots.push_back(shot);
  return film;
}

bool SameView(const CameraView& a, const CameraView& b) {
  constexpr float kMetres = 0.001f;
  constexpr float kRadians = 0.000175f;
  constexpr float kDegrees = 0.01f;
  for (int i = 0; i < 3; ++i) {
    if (std::fabs(a.position[i] - b.position[i]) > kMetres) return false;
  }
  return std::fabs(a.yaw - b.yaw) <= kRadians && std::fabs(a.pitch - b.pitch) <= kRadians &&
         std::fabs(a.roll - b.roll) <= kRadians && std::fabs(a.fov - b.fov) <= kDegrees;
}

float ClipSpeed(float speed) {
  if (!std::isfinite(speed) || !(speed > 0.0f)) return 1.0f;
  return std::clamp(speed, kSlowestClipSpeed, kFastestClipSpeed);
}

void NobodyNamedWhoIsGone(Shot* shot) {
  std::set<int> items, actors;
  for (const Item& item : shot->items) {
    items.insert(item.id);
    if (item.kind == ItemKind::Actor) actors.insert(item.id);
  }
  if (shot->dof_focus_actor > 0 && !items.count(shot->dof_focus_actor)) shot->dof_focus_actor = 0;
  for (WorldEffect& effect : shot->effects) {
    if (effect.attach_item > 0 && !items.count(effect.attach_item)) effect.attach_item = 0;
  }
  for (Item& item : shot->items) {
    if (!actors.count(item.killed_by)) item.killed_by = 0;
    for (GunAim& aim : item.gun.aims) {
      if (!actors.count(aim.target)) aim.target = 0;
    }
    for (GunShot& fired : item.gun.shots) {
      if (!actors.count(fired.target)) fired.target = 0;
    }
    const auto alone = [&](const Clip& clip) {
      int other = 0;
      return ParseActClip(clip.label, nullptr, &other) && !actors.count(other);
    };
    item.clips.erase(std::remove_if(item.clips.begin(), item.clips.end(), alone), item.clips.end());
  }
}

Document::Document(Film film) {
  static std::atomic<uint64_t> made{0};
  serial_ = ++made;
  state_.film = std::move(film);
  if (state_.film.shots.empty()) {
    Shot shot;
    shot.name = "Shot 1";
    state_.film.shots.push_back(shot);
  }
  for (Shot& shot : state_.film.shots) {
    next_id_ = std::max(next_id_, shot.id + 1);
    for (const Item& item : shot.items) next_id_ = std::max(next_id_, item.id + 1);
  }
  for (Shot& shot : state_.film.shots) {
    if (shot.id == 0) shot.id = next_id_++;
    if (shot.length < 1) shot.length = 1;
    // Every key of a camera has a view, and every key of a light a switch (on, where one was lost),
    // so the lists can be walked together.
    for (Item& item : shot.items) {
      if (item.kind == ItemKind::Camera) item.views.resize(item.keys.size());
      if (item.kind == ItemKind::Light) item.switches.resize(item.keys.size(), 1);
    }
  }
}

Item* Document::FindItem(int item_id) {
  if (item_id == 0) return nullptr;
  for (Item& item : state_.film.shots[static_cast<size_t>(state_.shot)].items) {
    if (item.id == item_id) return &item;
  }
  return nullptr;
}

const Item* Document::selected() const {
  return const_cast<Document*>(this)->FindItem(state_.selected);
}

// After anything that may have changed the film under the view: the shot index, the
// selection and the playhead must still point at something that exists.
void Document::ClampView() {
  const int last = static_cast<int>(state_.film.shots.size()) - 1;
  state_.shot = std::max(0, std::min(state_.shot, last));
  if (!FindItem(state_.selected)) state_.selected = 0;
  playhead_ = std::max(0, std::min(playhead_, shot().length - 1));
}

void Document::SelectShot(int index) {
  if (index < 0 || index >= static_cast<int>(state_.film.shots.size()) || index == state_.shot) return;
  state_.shot = index;
  state_.selected = 0;
  frozen_at_ = -1.0;   // a moment of the shot left behind
  EndGesture();
  ClampView();
}

void Document::Select(int item_id) {
  state_.selected = FindItem(item_id) ? item_id : 0;
  EndGesture();
}

void Document::SetPlayhead(int frame) {
  playhead_ = frame;
  fraction_ = 0;
  ClampView();
}

void Document::SetTime(double frames) {
  const double last = static_cast<double>(std::max(0, shot().length - 1));
  const double time = !(frames > 0.0) ? 0.0 : std::min(frames, last);
  playhead_ = static_cast<int>(time);
  fraction_ = time - static_cast<double>(playhead_);
  ClampView();
}

void Document::Play() {
  const int end = std::max(0, shot().length - 1);
  if (loop_enabled_ && loop_in_ >= 0 && loop_out_ > loop_in_) {
    const int lo = std::clamp(loop_in_, 0, end);
    const int hi = std::clamp(loop_out_, lo, end);
    if (hi > lo && (playhead_ == hi || playhead_ >= end)) playhead_ = lo;
  } else if (playhead_ >= end) {
    playhead_ = 0;
  }
  fraction_ = 0;
  stop_at_ = -1;
  playing_ = true;
  paused_ = false;
  cinematic_ = false;
}

void Document::PlayRange(int first, int last) {
  SetPlayhead(first);
  stop_at_ = std::max(playhead_, last);
  playing_ = true;
  paused_ = false;
  cinematic_ = false;
}

bool Document::PlayCinematic(Preview range, const std::vector<int>& picked) {
  const Item* camera = CinematicCamera(shot(), state_.selected);
  int first = 0, last = 0;
  if (!camera || !CameraSpan(*camera, &first, &last)) return false;
  if (range == Preview::FromHere) {
    if (playhead_ >= last) return false;
    first = std::max(first, playhead_);
  } else if (range == Preview::Segment) {
    const auto& keys = camera->keys;
    if (keys.size() < 2 || IsPlayerView(*camera)) return false;
    // Ignore stale picks after undo or retiming. A single pick follows the playhead.
    int lo = last, hi = first;
    for (const int frame : picked) {
      if (!std::binary_search(keys.begin(), keys.end(), frame)) continue;
      lo = std::min(lo, frame);
      hi = std::max(hi, frame);
    }
    if (lo < hi) {
      first = lo;
      last = hi;
    } else {
      auto end = std::upper_bound(keys.begin(), keys.end(), playhead_);
      if (end == keys.end()) --end;
      if (end == keys.begin()) ++end;
      first = *(end - 1);
      last = *end;
    }
  }
  Select(camera->id);
  PlayRange(first, last);
  cinematic_ = true;
  return true;
}

void Document::TogglePlay() {
  if (playing_) {
    playing_ = false;
    paused_ = true;
  } else if (paused_ && (cinematic_ || stop_at_ >= 0 || playhead_ < std::max(0, shot().length - 1))) {
    paused_ = false;
    playing_ = true;
  } else {   // stopped, or paused on its last frame: there is nothing after it to go on with
    Play();
  }
}

void Document::FreezeAtFrame() {
  Freeze(true);
  if (playing_) {
    playing_ = false;
    paused_ = true;
  }
  SetPlayhead(0);
}

void Document::LetGoOfFrame() {
  if (!frozen()) return;
  const double at = frozen_at_;
  Freeze(false);
  playing_ = false;
  paused_ = true;
  stop_at_ = -1;
  cinematic_ = false;
  SetPlayhead(static_cast<int>(at));
  fraction_ = 0;
}

void Document::Stop() {
  playing_ = false;
  paused_ = false;
  cinematic_ = false;
}

void Document::SetSpeed(float speed) {
  if (!std::isfinite(speed)) return;
  speed_ = std::max(kSlowest, std::min(kFastest, speed));
}

void Document::SetLoopRange(int first, int last) {
  if (first < 0 || last <= first) {
    ClearLoopRange();
    return;
  }
  loop_in_ = first;
  loop_out_ = last;
}

void Document::ClearLoopRange() {
  loop_in_ = -1;
  loop_out_ = -1;
}

double Shot::SceneAt(double frame) const {
  double scene = frame;
  for (const auto& [start, end] : freezes) {
    if (frame <= start) break;
    scene -= std::min(frame, static_cast<double>(end)) - start;
  }
  return scene;
}

double Shot::CameraAt(double scene) const {
  double frame = scene;
  for (const auto& [start, end] : freezes) {
    if (frame <= start) break;
    frame += end - start;
  }
  return frame;
}

bool Shot::FrozenAt(double frame) const {
  const auto after = freezes.upper_bound(static_cast<int>(frame));
  return after != freezes.begin() && frame < std::prev(after)->second;
}

double Shot::ThawsAt(double frame) const {
  return FrozenAt(frame) ? std::prev(freezes.upper_bound(static_cast<int>(frame)))->second : -1.0;
}

void Shot::HoldSpan(int first, int end) {
  first = std::max(0, first);
  end = std::min(length, end);
  if (first >= end) return;
  auto at = freezes.lower_bound(first);
  if (at != freezes.begin() && std::prev(at)->second >= first) --at;
  while (at != freezes.end() && at->first <= end) {
    first = std::min(first, at->first);
    end = std::max(end, at->second);
    at = freezes.erase(at);
  }
  freezes.emplace(first, end);
}

void Shot::FreezeSpan(int first, int end) {
  const double scene = SceneAt(length);
  HoldSpan(first, end);
  length = std::max(length, static_cast<int>(CameraAt(scene)));
}

// Use the same midpoint sample as BuildRampedFrames for the camera and world.
float Document::PlaybackRate(float seconds) const {
  const auto& keys = shot().speed_keys;
  if (keys.empty()) return speed_;
  const double half = .5 * seconds * speed_ * std::max(1, film().fps);
  return speed_ * SampleSpeedRamp(keys, time() + half * SampleSpeedRamp(keys, time()));
}

void Document::Advance(float seconds) { AdvanceFilm(static_cast<double>(seconds) * PlaybackRate(seconds)); }

namespace {
constexpr double kThere = 1e-3;   // frames: this near a freeze or the end, the film is there
}

// Whether it goes round from here, and from where to where: a work area that lies past the film's end is none.
// Playheads placed strictly before or after the Workspace range play freely outside the loop.
bool Document::GoesRound(int* from, int* to) const {
  if (!loop_enabled_ || cinematic_ || stop_at_ >= 0 || loop_in_ < 0 || loop_out_ <= loop_in_) return false;
  const int shot_end = std::max(0, shot().length - 1);
  *from = std::clamp(loop_in_, 0, shot_end);
  *to = std::clamp(loop_out_, *from, shot_end);
  return *to > *from && playhead_ >= *from && playhead_ <= *to;
}

// A stretch ends on its own last frame, unless the playhead was moved on past it.
int Document::LastFrame() const {
  const int shot_end = std::max(0, shot().length - 1);
  return stop_at_ >= 0 && playhead_ <= stop_at_ ? std::min(shot_end, stop_at_) : shot_end;
}

int Document::EndsWithin(double frames) const {
  int lo = 0, hi = 0;
  if (!playing_ || !(frames > 0.0) || GoesRound(&lo, &hi)) return -1;
  const int last = LastFrame();
  return time() + frames >= static_cast<double>(last) - kThere ? last : -1;
}

void Document::AdvanceFilm(double seconds) {
  if (!playing_ || !(seconds > 0.0)) return;
  int lo = 0, hi = 0;
  if (GoesRound(&lo, &hi)) {
    const double now = time() + seconds * std::max(1, state_.film.fps);
    if (now >= static_cast<double>(hi)) {
      const double span = static_cast<double>(hi - lo);
      ComeTo(static_cast<double>(lo) + std::fmod(now - static_cast<double>(lo), span));
      return;
    }
    ComeTo(now);
    return;
  }
  const int last = LastFrame();
  const double now = time() + seconds * std::max(1, state_.film.fps);
  if (now >= static_cast<double>(last) - kThere) {
    playhead_ = last;
    fraction_ = 0;
    Stop();
    return;
  }
  ComeTo(now);
}

void Document::ComeTo(double now) {
  // At a freeze's edge, or by the clock's last digits short of it: there. A hair before the freeze its world was told a
  // whole step more, and everyone in it went on past the moment it holds.
  const auto next = shot().freezes.upper_bound(static_cast<int>(now));
  if (next != shot().freezes.end() && next->first - now < kThere) now = next->first;
  const double ends = shot().ThawsAt(now);
  if (ends >= 0 && ends - now < kThere) now = ends;
  playhead_ = static_cast<int>(now);
  fraction_ = now - static_cast<double>(playhead_);
}

double Document::ToThaw(double seconds) const {
  const double ends = shot().ThawsAt(time());
  return ends < 0 ? seconds : std::min(seconds, (ends - time()) / std::max(1, state_.film.fps));
}

double Document::ToFreeze() const {
  if (shot().FrozenAt(time())) return -1;
  const auto next = shot().freezes.upper_bound(playhead_);
  return next == shot().freezes.end() ? -1 : (next->first - time()) / std::max(1, state_.film.fps);
}

double Document::ToAStand() const {
  const double freeze = ToFreeze();
  const int shot_end = std::max(0, shot().length - 1);
  const bool stretch = stop_at_ >= 0 && playhead_ <= stop_at_;
  int lo = 0, hi = 0;
  if (GoesRound(&lo, &hi)) return freeze;
  const double end = ((stretch ? std::min(shot_end, stop_at_) : shot_end) - time()) / std::max(1, state_.film.fps);
  if (!(end > 0)) return freeze;
  return freeze >= 0 ? std::min(freeze, end) : end;
}

void Document::RunOn(double seconds) {
  if (playing_ || !paused_ || frozen() || !(seconds > 0.0)) return;
  int last = std::max(0, shot().length - 1), lo = 0, hi = 0;
  if (stop_at_ >= 0 && playhead_ <= stop_at_) last = std::min(last, stop_at_);
  else if (GoesRound(&lo, &hi)) last = hi;
  const double now = std::min(static_cast<double>(last), time() + seconds * std::max(1, state_.film.fps));
  if (now > time()) ComeTo(now);
}

bool Document::NextKey(int* frame) const {
  bool found = false;
  int best = 0;
  for (const Item& item : shot().items) {
    if (state_.selected != 0 && item.id != state_.selected) continue;
    for (const int key : item.keys) {
      if (key > playhead_ && (!found || key < best)) {
        best = key;
        found = true;
      }
    }
  }
  if (found) *frame = best;
  return found;
}

bool Document::PrevKey(int* frame) const {
  bool found = false;
  int best = 0;
  for (const Item& item : shot().items) {
    if (state_.selected != 0 && item.id != state_.selected) continue;
    for (const int key : item.keys) {
      if (key < playhead_ && (!found || key > best)) {
        best = key;
        found = true;
      }
    }
  }
  if (found) *frame = best;
  return found;
}

void Document::BeginEdit(std::string_view label, std::string_view gesture) {
  const bool same_gesture = !gesture.empty() && gesture == gesture_ && !undo_.empty();
  if (!same_gesture) {
    undo_.push_back({state_, std::string(label), ++next_step_, FilmBytes(state_.film)});
    std::vector<size_t> sizes;
    sizes.reserve(undo_.size());
    for (Step& step : undo_) {
      if (step.bytes == 0) step.bytes = FilmBytes(step.state.film);
      sizes.push_back(step.bytes);
    }
    for (size_t drop = UndoStepsToDrop(sizes); drop > 0; --drop) undo_.pop_front();
    // A gesture's step keeps what it ends, for AbandonGesture; any other edit ends it for good, and so
    // does the step of a gesture going on after an undo or a redo cut it (what it ends holds the
    // gesture's own step).
    const bool goes_on = !gesture.empty() && gesture == cut_gesture_;
    cut_gesture_.clear();
    gesture_redo_.clear();
    if (!gesture.empty() && !goes_on) gesture_redo_.swap(redo_);
    redo_.clear();
  }
  gesture_ = std::string(gesture);
  state_.revision = ++next_revision_;
}

const Shot& Document::ShotBefore(std::string_view gesture) const {
  if (gesture.empty() || gesture != gesture_ || undo_.empty() || undo_.back().state.shot != state_.shot) return shot();
  return undo_.back().state.film.shots[static_cast<size_t>(state_.shot)];
}

Item* Document::EditItem(int item_id, std::string_view label, std::string_view gesture) {
  if (!FindItem(item_id)) return nullptr;
  BeginEdit(label, gesture);
  return FindItem(item_id);
}

Shot* Document::EditShot(std::string_view label, std::string_view gesture) {
  BeginEdit(label, gesture);
  return &state_.film.shots[static_cast<size_t>(state_.shot)];
}

Film* Document::EditFilm(std::string_view label, std::string_view gesture) {
  BeginEdit(label, gesture);
  return &state_.film;
}

bool Document::AmendItem(int item_id, const std::function<void(Item*)>& amend) {
  if (!FindItem(item_id) || !amend) return false;
  const auto in = [&](Film* film) {
    for (Shot& shot : film->shots) {
      for (Item& item : shot.items) {
        if (item.id == item_id) amend(&item);
      }
    }
  };
  in(&state_.film);
  for (std::deque<Step>* steps : {&undo_, &redo_, &gesture_redo_}) {
    for (Step& step : *steps) {
      in(&step.state.film);
      step.bytes = 0;
    }
  }
  state_.revision = ++next_revision_;
  return true;
}

void Document::AmendFilm(const std::function<void(Film*)>& amend) {
  amend(&state_.film);
  for (std::deque<Step>* steps : {&undo_, &redo_, &gesture_redo_}) {
    for (Step& step : *steps) {
      amend(&step.state.film);
      step.bytes = 0;
    }
  }
  state_.revision = ++next_revision_;
}

bool Document::SetWorld(const FilmWorld& world) {
  const FilmWorld before = state_.film.world;
  if (before == world) return false;
  const auto spread = [&](FilmWorld* to) {
    if (world.hour != before.hour) to->hour = world.hour;
    if (world.clock_runs != before.clock_runs) to->clock_runs = world.clock_runs;
    if (world.weather != before.weather) to->weather = world.weather;
    if (world.wetness != before.wetness) to->wetness = world.wetness;
    if (world.people != before.people) to->people = world.people;
    if (world.parked != before.parked) to->parked = world.parked;
  };
  spread(&state_.film.world);
  for (std::deque<Step>* steps : {&undo_, &redo_, &gesture_redo_}) {
    for (Step& step : *steps) spread(&step.state.film.world);
  }
  state_.revision = ++next_revision_;
  return true;
}

void Document::SetHour(float hour, float now, std::string_view gesture) {
  const auto clock = [](float value) { return std::isfinite(value) ? std::clamp(value, 0.0f, 23.999f) : 12.0f; };
  // Undone, the film has the hour it was in; or that of its recording again, which goes on with it.
  if (state_.film.world.hour < 0 && !HasRecordedHour(shot())) {
    FilmWorld world = state_.film.world;
    world.hour = clock(now);
    SetWorld(world);
  }
  if (state_.film.world.hour == clock(hour)) return;
  EditFilm("Time of day", gesture)->world.hour = clock(hour);
}

bool Document::ClearHour(std::string_view label, std::string_view gesture) {
  if (state_.film.world.hour < 0 || !HasRecordedHour(shot())) return false;
  EditFilm(label, gesture)->world.hour = -1;
  return true;
}

bool Document::ClearLook(const std::vector<LookChannel>& channels, bool lut, std::string_view label, std::string_view gesture) {
  const bool keyed = std::any_of(channels.begin(), channels.end(),
                                 [this](LookChannel channel) { return !LookKeysOf(shot(), channel).empty(); });
  lut = lut && !film().look.lut.empty();
  if (!keyed && !lut) return false;
  Film* edit = EditFilm(keyed ? label : std::string_view("Remove LUT"), gesture);
  if (lut) edit->look.lut.clear();
  for (const LookChannel channel : channels) LookKeysOf(edit->shots[static_cast<size_t>(state_.shot)], channel).clear();
  return true;
}

bool Document::SetLook(const FilmLook& look) {
  const auto put = [&](FilmLook* to) {
    to->kept = look.kept;
    to->set = look.set;
  };
  FilmLook now = state_.film.look;
  put(&now);
  if (state_.film.look == now) return false;
  put(&state_.film.look);
  for (std::deque<Step>* steps : {&undo_, &redo_, &gesture_redo_}) {
    for (Step& step : *steps) put(&step.state.film.look);
  }
  state_.revision = ++next_revision_;
  return true;
}

bool Document::KeepClipsToTheEnd() {
  bool changed = false;
  for (Shot& shot : state_.film.shots) changed = ::gta6d::KeepClipsToTheEnd(&shot) || changed;
  if (changed) state_.revision = ++next_revision_;
  return changed;
}

void Document::EndGesture() {
  gesture_.clear();
  gesture_redo_.clear();
  cut_gesture_.clear();
}

// A gesture under way is never the one cut (a step of it cleared that), so with none under way the
// gesture an earlier undo or redo cut stays cut.
void Document::CutGesture() {
  if (!gesture_.empty()) cut_gesture_ = gesture_;
  gesture_.clear();
  gesture_redo_.clear();
}

// gesture_ names the gesture of the newest step only while nothing else has been edited since that
// step was opened (another edit, an undo, a redo or a new selection changes it), so gesture_redo_
// is what that step found.
bool Document::AbandonGesture(std::string_view gesture) {
  // The UI gives this gesture up: a cut of it ends here, whether or not anything of it is left to
  // give up, so a later gesture of the same name starts afresh.
  if (!gesture.empty() && gesture == cut_gesture_) cut_gesture_.clear();
  if (gesture.empty() || gesture != gesture_ || undo_.empty()) return false;
  state_ = std::move(undo_.back().state);
  undo_.pop_back();
  redo_ = std::move(gesture_redo_);
  gesture_redo_.clear();
  gesture_.clear();
  ClampView();
  return true;
}

int Document::AddItem(ItemKind kind, std::string name, std::string_view gesture, bool select) {
  BeginEdit("Add " + std::string(kind == ItemKind::Actor     ? "actor"
                                 : kind == ItemKind::Vehicle ? "vehicle"
                                 : kind == ItemKind::Camera  ? "camera"
                                 : kind == ItemKind::Light   ? "light"
                                 : kind == ItemKind::Prop    ? "prop"
                                                             : "world"),
            gesture);
  Shot& current = state_.film.shots[static_cast<size_t>(state_.shot)];
  Item item = MakeItem(next_id_++, kind, std::move(name), {}, FreeTape(current));
  // New things go in before the world entry, which stays last.
  auto where = std::find_if(current.items.begin(), current.items.end(),
                            [](const Item& other) { return other.kind == ItemKind::World; });
  if (kind == ItemKind::World) where = current.items.end();
  const int id = item.id;
  current.items.insert(where, std::move(item));
  if (select) state_.selected = id;
  return id;
}

int Document::AddCopy(Item item, std::string_view label, std::string_view gesture, bool select) {
  BeginEdit(label, gesture);
  Shot& current = state_.film.shots[static_cast<size_t>(state_.shot)];
  item.id = next_id_++;
  item.tape = FreeTape(current);
  auto where = std::find_if(current.items.begin(), current.items.end(),
                            [](const Item& other) { return other.kind == ItemKind::World; });
  if (item.kind == ItemKind::World) where = current.items.end();
  const int id = item.id;
  current.items.insert(where, std::move(item));
  if (select) state_.selected = id;
  return id;
}

bool Document::RemoveSelected() {
  const Item* selected = FindItem(state_.selected);
  return selected && RemoveItem(selected->id, "Remove " + selected->name);
}

bool Document::RemoveItem(int id, std::string_view label, std::string_view gesture) {
  if (!FindItem(id)) return false;
  BeginEdit(label, gesture);
  Shot& current = state_.film.shots[static_cast<size_t>(state_.shot)];
  TakeEveryoneOff(&current, id);
  current.items.erase(std::remove_if(current.items.begin(), current.items.end(),
                                     [id](const Item& item) { return item.id == id; }),
                      current.items.end());
  NobodyNamedWhoIsGone(&current);
  if (state_.selected == id) state_.selected = 0;
  return true;
}

bool Document::KeyLight(int item_id, bool on, std::string_view gesture) {
  const Item* current = FindItem(item_id);
  if (!current || current->kind != ItemKind::Light) return false;
  const auto found = std::lower_bound(current->keys.begin(), current->keys.end(), playhead_);
  size_t index = static_cast<size_t>(found - current->keys.begin());
  const bool present = found != current->keys.end() && *found == playhead_;
  const uint8_t value = on ? 1 : 0;
  // One of the film's own that is off for the whole film is shown again.
  const bool shows = on && current->hidden && current->light == LightKind::Own;
  if (!shows && present && index < current->switches.size() && current->switches[index] == value) return false;
  BeginEdit(on ? "Light on" : "Light off", gesture);
  Item* item = FindItem(item_id);
  item->switches.resize(item->keys.size(), 1);
  if (shows) {
    item->hidden = false;
    // Without keys it would shine from the start: it stays off until here.
    if (item->keys.empty() && playhead_ > 0 && !item->light_camera) {
      item->keys.push_back(0);
      item->switches.push_back(0);
      index = 1;
    }
  }
  if (present) {
    item->switches[index] = value;
  } else {
    item->keys.insert(item->keys.begin() + static_cast<std::ptrdiff_t>(index), playhead_);
    item->switches.insert(item->switches.begin() + static_cast<std::ptrdiff_t>(index), value);
  }
  return true;
}

bool Document::KeyCamera(int item_id, const CameraView& view, std::string_view gesture) {
  const Item* current = FindItem(item_id);
  // A player view is what the game showed: it takes no keys.
  if (!current || current->kind != ItemKind::Camera || IsPlayerView(*current)) return false;
  bool present = std::binary_search(current->keys.begin(), current->keys.end(), playhead_);
  BeginEdit(present ? "Update key" : "Add key", gesture);
  Item* item = FindItem(item_id);
  // A view of a curve that goes past the widest lens has only that: the key keeps the curve's own.
  const float lens = KeyLens(*item, playhead_, state_.film.fps, view.fov);
  // On a stretch with handles the curve is cut there first, so that what lies on both sides runs on as it did.
  if (!present && BentCameraAt(*item, playhead_)) present = InsertCameraKey(item, playhead_, state_.film.fps);
  const auto at = std::lower_bound(item->keys.begin(), item->keys.end(), playhead_);
  const auto index = at - item->keys.begin();
  if (present) {
    CameraView& seen = item->views[static_cast<size_t>(index)];
    const CameraView before = seen;
    seen = view;
    seen.fov = lens;
    seen.ease = before.ease;             // the key's own: seen anew, it is come to and left as before
    std::copy(std::begin(before.bends), std::end(before.bends), std::begin(seen.bends));
  } else {
    item->keys.insert(at, playhead_);
    item->views.insert(item->views.begin() + index, view)->fov = lens;
  }
  return true;
}

const CameraView* Document::KeyView(int item_id, int frame) const {
  const Item* item = const_cast<Document*>(this)->FindItem(item_id);
  if (!item || item->kind != ItemKind::Camera) return nullptr;
  const auto at = std::lower_bound(item->keys.begin(), item->keys.end(), frame);
  if (at == item->keys.end() || *at != frame) return nullptr;
  const size_t index = static_cast<size_t>(at - item->keys.begin());
  return index < item->views.size() ? &item->views[index] : nullptr;
}

bool Document::RemoveKey(int item_id, int frame) {
  const Item* current = FindItem(item_id);
  if (!current || !std::binary_search(current->keys.begin(), current->keys.end(), frame)) return false;
  BeginEdit("Remove key", {});
  Item* item = FindItem(item_id);
  const auto at = std::lower_bound(item->keys.begin(), item->keys.end(), frame);
  const auto index = at - item->keys.begin();
  item->keys.erase(at);
  if (item->kind == ItemKind::Camera) item->views.erase(item->views.begin() + index);
  if (item->kind == ItemKind::Light && static_cast<size_t>(index) < item->switches.size()) {
    item->switches.erase(item->switches.begin() + index);
  }
  return true;
}

bool Document::MoveKey(int item_id, int from, int to, std::string_view gesture) {
  const Item* current = FindItem(item_id);
  if (!current || !std::binary_search(current->keys.begin(), current->keys.end(), from)) return false;
  to = std::max(0, std::min(to, shot().length - 1));
  if (to == from || std::binary_search(current->keys.begin(), current->keys.end(), to)) return false;
  BeginEdit("Move key", gesture);
  Item* item = FindItem(item_id);
  const bool camera = item->kind == ItemKind::Camera;
  const bool light = item->kind == ItemKind::Light;
  if (light) item->switches.resize(item->keys.size(), 1);
  const auto old_index = std::lower_bound(item->keys.begin(), item->keys.end(), from) - item->keys.begin();
  CameraView view;
  uint8_t switched = 1;
  if (camera) {
    view = item->views[static_cast<size_t>(old_index)];
    item->views.erase(item->views.begin() + old_index);
  }
  if (light) {
    switched = item->switches[static_cast<size_t>(old_index)];
    item->switches.erase(item->switches.begin() + old_index);
  }
  item->keys.erase(item->keys.begin() + old_index);
  const auto at = std::lower_bound(item->keys.begin(), item->keys.end(), to);
  const auto index = at - item->keys.begin();
  item->keys.insert(at, to);
  if (camera) item->views.insert(item->views.begin() + index, view);
  if (light) item->switches.insert(item->switches.begin() + index, switched);
  return true;
}

int Document::MoveKeys(int item_id, const std::vector<int>& frames, int delta, std::string_view gesture) {
  const Item* current = FindItem(item_id);
  if (!current || delta == 0) return 0;
  const auto asked = [&frames](int frame) { return std::find(frames.begin(), frames.end(), frame) != frames.end(); };
  int first = -1, last = -1, count = 0;                 // the first and the last key that moves
  for (const int key : current->keys) {
    if (!asked(key)) continue;
    if (first < 0) first = key;
    last = key;
    ++count;
  }
  if (count == 0) return 0;
  // Together, as far as the shot lets all of them go.
  delta = std::max(-first, std::min(delta, std::max(0, shot().length - 1 - last)));
  if (delta == 0) return 0;
  // A key that stays behind keeps its frame to itself.
  for (const int key : current->keys) {
    if (!asked(key) && asked(key - delta) && std::binary_search(current->keys.begin(), current->keys.end(), key - delta)) {
      return 0;
    }
  }
  BeginEdit(count == 1 ? "Move key" : "Move keys", gesture);
  Item* item = FindItem(item_id);
  const bool camera = item->kind == ItemKind::Camera;
  const bool light = item->kind == ItemKind::Light;
  if (light) item->switches.resize(item->keys.size(), 1);
  struct Key {
    int frame;
    CameraView view;
    uint8_t switched;
  };
  std::vector<Key> keys;
  keys.reserve(item->keys.size());
  for (size_t i = 0; i < item->keys.size(); ++i) {
    const int frame = item->keys[i];
    keys.push_back({asked(frame) ? frame + delta : frame, camera && i < item->views.size() ? item->views[i] : CameraView{},
                    light ? item->switches[i] : uint8_t{1}});
  }
  std::stable_sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) { return a.frame < b.frame; });
  for (size_t i = 0; i < keys.size(); ++i) {
    item->keys[i] = keys[i].frame;
    if (camera && i < item->views.size()) item->views[i] = keys[i].view;
    if (light) item->switches[i] = keys[i].switched;
  }
  return delta;
}

int Document::RemoveKeys(int item_id, const std::vector<int>& frames) {
  const Item* current = FindItem(item_id);
  if (!current) return 0;
  const auto asked = [&frames](int frame) { return std::find(frames.begin(), frames.end(), frame) != frames.end(); };
  const int count = static_cast<int>(std::count_if(current->keys.begin(), current->keys.end(), asked));
  if (count == 0) return 0;
  BeginEdit(count == 1 ? "Remove key" : "Remove keys", {});
  Item* item = FindItem(item_id);
  const bool camera = item->kind == ItemKind::Camera;
  const bool light = item->kind == ItemKind::Light;
  if (light) item->switches.resize(item->keys.size(), 1);
  size_t kept = 0;
  for (size_t i = 0; i < item->keys.size(); ++i) {
    if (asked(item->keys[i])) continue;
    item->keys[kept] = item->keys[i];
    if (camera && i < item->views.size() && kept < item->views.size()) item->views[kept] = item->views[i];
    if (light) item->switches[kept] = item->switches[i];
    ++kept;
  }
  item->keys.resize(kept);
  if (camera) item->views.resize(kept);
  if (light) item->switches.resize(kept);
  return count;
}

bool Document::SetKeyEase(int item_id, const std::vector<int>& frames, KeyEase ease, std::string_view gesture) {
  const Item* current = FindItem(item_id);
  if (!current || current->kind != ItemKind::Camera) return false;
  std::vector<size_t> changed;
  for (size_t i = 0; i < current->keys.size() && i < current->views.size(); ++i) {
    const CameraView& view = current->views[i];
    const bool bent = std::any_of(std::begin(view.bends), std::end(view.bends), [](const KeyBend& bend) { return bend.bent(); });
    if (view.ease == ease && !bent) continue;
    if (std::find(frames.begin(), frames.end(), current->keys[i]) != frames.end()) changed.push_back(i);
  }
  if (changed.empty()) return false;
  BeginEdit(changed.size() == 1 ? "Ease key" : "Ease keys", gesture);
  Item* item = FindItem(item_id);
  for (const size_t index : changed) {
    item->views[index].ease = ease;
    std::fill(std::begin(item->views[index].bends), std::end(item->views[index].bends), KeyBend{});
  }
  return true;
}

const std::string& Document::UndoLabel() const { return undo_.empty() ? kNoLabel : undo_.back().label; }
const std::string& Document::RedoLabel() const { return redo_.empty() ? kNoLabel : redo_.back().label; }

bool Document::Undo() {
  if (undo_.empty()) return false;
  Step step = std::move(undo_.back());
  undo_.pop_back();
  redo_.push_back({std::move(state_), step.label, step.id, 0});
  state_ = std::move(step.state);
  CutGesture();
  ClampView();
  return true;
}

bool Document::Redo() {
  if (redo_.empty()) return false;
  Step step = std::move(redo_.back());
  redo_.pop_back();
  undo_.push_back({std::move(state_), step.label, step.id, 0});
  state_ = std::move(step.state);
  CutGesture();
  ClampView();
  return true;
}

bool Document::Retract(uint64_t step) {
  if (step == 0 || undo_.empty() || undo_.back().id != step || !redo_.empty()) return false;
  state_ = std::move(undo_.back().state);
  undo_.pop_back();
  gesture_.clear();
  gesture_redo_.clear();
  cut_gesture_.clear();
  ClampView();
  return true;
}

Item* Document::EditInStep(uint64_t step, int item_id) {
  if (step == 0 || undo_.empty() || undo_.back().id != step || !redo_.empty()) return nullptr;
  Item* item = FindItem(item_id);
  if (item) state_.revision = ++next_revision_;
  return item;
}

bool Document::SetRigView(int item_id, const CameraView& view, double frame) {
  Item* item = FindItem(item_id);
  if (!item || item->kind != ItemKind::Camera) return false;
  item->has_rig_view = true;
  item->rig_view = view;
  item->rig_frame = frame;
  state_.revision = ++next_revision_;
  return true;
}

const Item* ViewCamera(const Shot& shot, int preferred_id) {
  const Item* first = nullptr;
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Camera || item.hidden) continue;
    if (item.id == preferred_id) return &item;
    if (!first) first = &item;
  }
  return first;
}

const Item* CinematicCamera(const Shot& shot, int selected_id) {
  const auto has_path = [](const Item& item) {
    return item.kind == ItemKind::Camera && !item.hidden && (item.keys.size() >= kCinematicKeys || IsPlayerView(item));
  };
  // The selection, when it is a camera, is the camera seen through.
  if (const Item* seen = ViewCamera(shot, selected_id); seen && has_path(*seen)) return seen;
  for (const Item& item : shot.items) {
    if (has_path(item)) return &item;
  }
  return nullptr;
}

bool IsPlayerView(const Item& camera) { return camera.kind == ItemKind::Camera && camera.played.size() >= 2; }

bool CameraSpan(const Item& camera, int* first, int* last) {
  if (camera.kind != ItemKind::Camera) return false;
  if (IsPlayerView(camera)) {
    *first = static_cast<int>(std::floor(camera.played.front().frame));
    *last = static_cast<int>(std::ceil(camera.played.back().frame));
    return *last > *first;
  }
  if (camera.keys.empty()) return false;
  *first = camera.keys.front();
  *last = camera.keys.back();
  return true;
}

bool OpeningViewOf(const Shot& shot, int preferred_camera_id, CameraView* view, float focus[3],
                   bool* lock_camera) {
  if (!view || !focus) return false;
  if (lock_camera) *lock_camera = false;
  const auto from_camera = [&](const Item& cam, bool is_preferred) -> bool {
    if (cam.kind != ItemKind::Camera || cam.hidden) return false;
    if (!cam.views.empty()) {
      *view = cam.views.front();
      for (int i = 0; i < 3; ++i) focus[i] = view->position[i];
      if (lock_camera) *lock_camera = is_preferred;
      return true;
    }
    if (!cam.played.empty()) {
      const PlayedView& p = cam.played.front();
      CameraView v;
      for (int i = 0; i < 3; ++i) v.position[i] = p.position[i];
      v.yaw = p.yaw;
      v.pitch = p.pitch;
      v.roll = p.roll;
      v.fov = p.fov > 1.0f ? p.fov : 50.0f;
      *view = v;
      for (int i = 0; i < 3; ++i) focus[i] = v.position[i];
      if (lock_camera) *lock_camera = is_preferred;
      return true;
    }
    return false;
  };
  const Item* preferred = ViewCamera(shot, preferred_camera_id);
  if (preferred && from_camera(*preferred, true)) return true;
  for (const Item& item : shot.items) {
    if (preferred && item.id == preferred->id) continue;
    if (from_camera(item, false)) return true;
  }
  // No camera has keys or recorded frames yet: frame the first placed actor, vehicle, prop, or light.
  static constexpr float kPi = 3.14159265358979323846f;
  const auto wrap = [](float a) {
    a = std::fmod(a + kPi, 2.0f * kPi);
    if (a < 0) a += 2.0f * kPi;
    return a - kPi;
  };
  const auto frame_spot = [&](const float target[3], float yaw, float back, float cam_up, float look_up) {
    CameraView v;
    v.position[0] = target[0] + back * std::sin(yaw);
    v.position[1] = target[1] + cam_up;
    v.position[2] = target[2] + back * std::cos(yaw);
    v.yaw = wrap(yaw);
    v.pitch = -std::atan2(v.position[1] - (target[1] + look_up), back);
    v.roll = 0.0f;
    v.fov = 50.0f;
    *view = v;
    for (int i = 0; i < 3; ++i) focus[i] = target[i];
    return true;
  };
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Actor) continue;
    if (item.marked) {
      const float heading = item.heading * kPi / 180.0f;
      const float yaw = item.faced ? wrap(heading + kPi) : 0.0f;
      return frame_spot(item.position, yaw, 5.5f, 2.0f, 1.2f);
    }
    if (!item.walks.empty() && !item.walks.front().points.empty()) {
      return frame_spot(item.walks.front().points.front().data(), 0.0f, 5.5f, 2.0f, 1.2f);
    }
  }
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Vehicle) continue;
    if (item.marked) {
      const float heading = item.heading * kPi / 180.0f;
      const float yaw = item.faced ? wrap(heading + kPi + 0.55f) : 0.55f;
      return frame_spot(item.position, yaw, 9.0f, 2.8f, 1.0f);
    }
    if (!item.drives.empty() && !item.drives.front().points.empty()) {
      return frame_spot(item.drives.front().points.front().data(), 0.55f, 9.0f, 2.8f, 1.0f);
    }
  }
  for (const Item& item : shot.items) {
    if (item.kind == ItemKind::Prop && item.marked) return frame_spot(item.position, 0.55f, 6.0f, 2.0f, 0.8f);
  }
  for (const Item& item : shot.items) {
    if (item.kind == ItemKind::Light && item.marked) {
      return frame_spot(item.position, 0.0f, 6.0f, 2.2f, 0.0f);
    }
  }
  return false;
}

}  // namespace gta6d
