#pragma once

// The insides of buildings a film's camera and people are in. The game brings each of them by itself as its camera comes near
// and lets it go as it leaves. On a PC short of memory the inside of a bank took 42 to 125 s to come, and was gone again 1.6 s
// after the camera had left it (measured 2026-12-28): until then its walls are bare and the street shows through them. One that
// is slow to come is kept for the rest of the film, a few at a time, and an export waits for the one its camera is in. One that
// is there in time is left to the game: nothing is kept, waited for or said. Nothing here touches the game (plugin/insides.h
// does).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <set>
#include <tuple>
#include <vector>

namespace gta6d {

// One the game calls ready is not there to be seen yet: for 60 to 90 s the camera saw pieces of roof and doors in the air, and
// the game read on (measured 2026-12-28). It is once nothing much was read (core/place_loading.h) for this long since then.
inline constexpr double kRoomCalm = 3.0;   // seconds

// One as the game has it at one look.
struct InsideNow {
  int number = 0;        // the game's, another each time its piece of the map comes in; 0 for none
  uint64_t name = 0;     // which one it is, whatever its number
  bool ready = false;    // the game says that all of it is there
  bool pinned = false;   // it stays: for this plugin, or for a script of the game's
  bool off = false;      // the game has switched it off, or refuses it: it comes for nobody
};

// How the inside at a place is there, for the log: one that is switched off and one that is not there at all leave the same bare walls.
enum class InsideHere { None, Off, Comes, Ready };
inline InsideHere HowItIsHere(const InsideNow& now) {
  return now.number == 0 ? InsideHere::None : now.off ? InsideHere::Off : now.ready ? InsideHere::Ready : InsideHere::Comes;
}
inline const char* InsideHereText(InsideHere how) {
  switch (how) {
    case InsideHere::Off: return "the inside here is switched off";
    case InsideHere::Comes: return "the inside here is still coming";
    case InsideHere::Ready: return "the inside here is ready";
    case InsideHere::None: break;
  }
  return "there is no inside here";
}

// The inside a film is played in, and whether it is still to come. `there`: that at the film's own camera at the playhead, for the
// view goes there with Play, wherever it was before. `view`: the one the view is in, `waits` whether it came late and is not to be
// seen yet (FilmInsides::CameraWaits). One that is in is not waited for, and none that comes for nobody.
struct InsideToPlayIn {
  uint64_t name = 0;   // 0 for none
  bool comes = false;
};
inline InsideToPlayIn ToPlayIn(const InsideNow& there, const InsideNow& view, bool waits) {
  if (there.number == 0 || there.off) return {};
  return {there.name, !there.ready || (waits && view.number != 0 && view.name == there.name)};
}

// Where the camera was in the inside of a building while this film is open. The game has no number for one whose piece of the map is
// not in memory, so that a bank 3 km from the view is a place without any. The film's recordings may know more
// (core/place_state.h InsideRecordedAt).
class InsidesKnown {
 public:
  static constexpr float kNear = 10.0f;   // metres from a place where one was, there is one as well
  static constexpr float kApart = 4.0f;   // ... between two that are kept
  static constexpr size_t kMost = 300;
  void Saw(const float place[3], const InsideNow& now) {
    if (now.number != 0 && !now.off && places_.size() < kMost && !Near(place, kApart)) places_.push_back({place[0], place[1], place[2]});
  }
  // The nearest place to this one where one was: null for none.
  const float* At(const float place[3]) const { return Near(place, kNear); }

 private:
  const float* Near(const float place[3], float metres) const {
    const float* nearest = nullptr;
    for (const std::array<float, 3>& one : places_) {
      const float apart = std::hypot(place[0] - one[0], place[1] - one[1], place[2] - one[2]);
      if (apart > metres) continue;
      metres = apart;
      nearest = one.data();
    }
    return nearest;
  }
  std::vector<std::array<float, 3>> places_;
};

// Play is pressed with the view far from the film's own camera, and that is in an inside the game has no number for yet: the view goes
// there in that tick, and a moment later the piece of the map comes, and the number with it. Until then the film stands, so that the
// inside is waited for as any other. Where none is known of nothing waits, and nothing does in the street before one: as soon as the
// game has a number at the place where it is known, the piece is in.
class PieceToCome {
 public:
  static constexpr double kMost = 10.0;   // seconds
  static constexpr double kLands = 3.0;   // ... after which a place's reads have begun
  // The film is played, at `now` (the clock's seconds). `known`: the place near its camera where one is known of, null for none, and where
  // the view is near enough for the game to have it.
  void Played(double now, const float* known) {
    from_ = known && !InVain(known) ? now : -1;
    if (known) std::copy_n(known, 3, known_);
  }
  // Null when it is not on its way.
  const float* known() const { return from_ >= 0 ? known_ : nullptr; }
  // Each tick, that one too: the insides at the film's camera and at known(), and for how long the game has read nothing much. Whether
  // the piece of the map is still to come.
  bool Comes(const InsideNow& there, const InsideNow& at_known, double calm, double now) {
    if (from_ < 0) return false;
    const double stood = now - from_;
    const bool in = there.number != 0 || at_known.number != 0;
    const bool vain = !in && (stood >= kMost || (stood >= kLands && calm >= kRoomCalm));
    if (vain) vain_.push_back({known_[0], known_[1], known_[2]});
    if (in || vain) from_ = -1;
    return from_ >= 0;
  }
  // It did not come there: the mission it belonged to is over. A street before it is not to stand at every Play.
  bool InVain(const float place[3]) const {
    return std::any_of(vain_.begin(), vain_.end(), [&](const std::array<float, 3>& one) {
      return std::hypot(place[0] - one[0], place[1] - one[1], place[2] - one[2]) <= InsidesKnown::kNear;
    });
  }
  // The view is in an inside now: those that are there after all are waited for again. `there`: whether the game has one at a place.
  template <typename There>
  void LookAgain(const There& there) {
    vain_.erase(std::remove_if(vain_.begin(), vain_.end(), [&](const std::array<float, 3>& one) { return there(one.data()); }), vain_.end());
  }
  void AnotherFilm() { vain_.clear(); }   // which may be played already

 private:
  double from_ = -1;
  float known_[3] = {};
  std::vector<std::array<float, 3>> vain_;
};

// The places the camera rests at in a film, each told once: not those it only passes, and not one near a place that was told of the
// same inside.
class InsidesTold {
 public:
  static constexpr double kRests = 3.0;       // seconds it stays where it is
  static constexpr float kStill = 2.0f;       // metres: it has gone on
  static constexpr float kElsewhere = 20.0f;  // ... from a place that was told
  static constexpr size_t kMost = 200;        // of a film
  static constexpr double kLongestTick = 0.5;
  // Each tick, `seconds` after the last: where the camera is, and the inside there. True when that is to be told.
  bool Step(double seconds, const float place[3], const InsideNow& now) {
    if (!(Apart(place, from_) <= kStill)) {
      std::copy_n(place, 3, from_);
      rested_ = 0;
      return false;
    }
    rested_ += std::clamp(seconds, 0.0, kLongestTick);
    if (rested_ < kRests || told_.size() >= kMost) return false;
    const uint64_t name = now.number != 0 ? now.name : 0;
    if (std::any_of(told_.begin(), told_.end(), [&](const Told& one) { return one.name == name && Apart(place, one.at) <= kElsewhere; })) return false;
    told_.push_back({{place[0], place[1], place[2]}, name});
    return true;
  }

 private:
  struct Told {
    float at[3];
    uint64_t name;
  };
  static float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
  float from_[3] = {};
  double rested_ = 0;
  std::vector<Told> told_;
};

// Which of them a film needs, and which are kept.
class FilmInsides {
 public:
  static constexpr double kSoon = 3.0;                 // seconds: there by then, it is the game's own affair
  static constexpr size_t kMost = 3;                   // kept at a time
  static constexpr uint64_t kLittle = 500ull << 20;    // with less memory free only the one the camera is in is kept ...
  static constexpr uint64_t kEnough = 600ull << 20;    // ... until there is as much as this again: one was kept well with that
  static constexpr double kCameraCounts = 1.0;         // seconds it is needed for after the camera, or a cut to come, was seen in it
  static constexpr double kPersonCounts = 12.0;        // ... and after one of the people was: they are looked at in turn
  static constexpr double kLongestTick = 0.5;          // seconds: a game that stands loads nothing meanwhile
  static constexpr int kTries = 3;                     // one the game lets go of all the same is left to it then

  struct Act {
    enum class Is {
      Late,    // it is needed and has not come in time: told once in a film
      Ready,   // one that was not there in time is
      LetGo,   // it is kept no longer
      Keep,    // it is to be kept from here on
    };
    Is is = Is::Late;
    InsideNow inside;
    double waited = 0;   // seconds it was needed for before it was there
    bool ahead = false;  // it was kept for a cut to come alone (Next), and that is over: from here on it is the game's own affair
  };

  // Each tick: the inside the camera is in (without a number: in none). `film`: the film's moment in seconds, here and below.
  void Camera(const InsideNow& now, double film) {
    camera_ = now.number != 0 ? now.name : 0;
    film_ = film;
    Needed(now, film, kCameraCounts);
  }
  // The one somebody near the camera is in, near enough for the game to bring it as well.
  void Person(const InsideNow& now, double film) { Needed(now, film, kPersonCounts); }
  // The one the camera is in after its next cut, at `film`. The game has not been asked for it yet, so that it is not there says
  // nothing: it counts for one that was late before. A video and a film that is played also have the game asked for any other
  // (`asks`): that one is kept until the camera is there and the inside with it, and is not late for that. The first pass over a film
  // came to each of them cold. `ahead`: seconds until the camera is there, of one that is looked at once on the way: it stays for them,
  // and gives way to one that is needed sooner, late before or not.
  void Next(const InsideNow& now, double film, bool asks = false, double ahead = 0) {
    const One* one = Find(now.name);
    const bool late = one && one->late;
    if (late && ahead <= 0) {
      Needed(now, film, kCameraCounts);
    } else if (asks && ((!now.ready && !now.off) || late || (one && one->ours))) {   // one that has come stays until the cut
      if (One* next = Seen(now, film)) next->asked_until = std::max(next->asked_until, clock_ + std::max(0.0, ahead) + kCameraCounts);
    }
  }
  // Whether that cut is looked for: a video and a film that is played go there (`asks`), however the first pass over it went; one that
  // stands goes by what was late before.
  bool LooksAtTheNext(bool flies_the_path, bool asks) const { return asks || (flies_the_path && AnyLate()); }
  // Whether any was late in this film. Until then nothing but the camera and the people is looked at.
  bool AnyLate() const {
    return std::any_of(all_.begin(), all_.end(), [](const One& one) { return one.late; });
  }

  // Then: `seconds` since the last tick, the memory that is free in bytes, for how long the game has read nothing much (`calm`),
  // and how one is now by its number. What is to be told the game and the log, in this order.
  template <typename Look>
  std::vector<Act> Step(double seconds, uint64_t free_memory, double calm, const Look& look) {
    seconds = std::clamp(seconds, 0.0, kLongestTick);
    clock_ += seconds;
    little_ = free_memory < (little_ ? kEnough : kLittle);
    std::vector<Act> acts;
    for (One& one : all_) {
      if (one.late || one.ours || (!one.now.ready && !one.now.off)) SeeAgain(&one, look);
      const bool needed = one.needed_until >= clock_;
      if (one.now.ready) {
        if (one.waits >= kSoon) acts.push_back({Act::Is::Ready, one.now, one.waits});
        one.waits = 0;
      } else {
        one.waits = needed || one.ours ? one.waits + seconds : 0.0;
        if (needed && !one.late && one.waits >= kSoon) {
          one.late = true;
          acts.push_back({Act::Is::Late, one.now, one.waits});
        }
      }
      const bool here = one.now.name == camera_;
      one.there = here && one.now.ready ? one.there + seconds : 0.0;
      one.comes = here && (!one.now.ready || (one.comes && std::min(calm, one.there) < kRoomCalm));
    }
    const auto over = [&](const One& one) { return !one.late && !one.ours && one.needed_until < clock_ && one.asked_until < clock_; };
    all_.erase(std::remove_if(all_.begin(), all_.end(), over), all_.end());
    const std::vector<uint64_t> kept = ToKeep();
    const auto stays = [&](const One& one) { return std::find(kept.begin(), kept.end(), one.now.name) != kept.end(); };
    for (One& one : all_) {
      if (!one.ours || stays(one)) continue;
      acts.push_back({Act::Is::LetGo, one.now, 0, !one.late});
      one.ours = one.now.pinned = false;
    }
    for (One& one : all_) {
      if (one.ours || !stays(one)) continue;
      acts.push_back({Act::Is::Keep, one.now, 0});
      one.ours = one.now.pinned = true;
    }
    return acts;
  }

  // The one the camera is in was not ready as the camera came, and is not to be seen yet.
  bool CameraSeesItCome() const {
    const One* one = Find(camera_);
    return one && one->comes && !one->now.off;
  }
  // ... and it was not there in time either.
  bool CameraWaits() const { return CameraSeesItCome() && Find(camera_)->late; }
  // The memory is short, so that only the one the camera is in is kept.
  bool little() const { return little_; }

  // Those that are kept.
  std::vector<InsideNow> Kept() const {
    std::vector<InsideNow> ours;
    for (const One& one : all_) {
      if (one.ours && one.now.number != 0) ours.push_back(one.now);
    }
    return ours;
  }
  // The film is over: those are to be let go of.
  std::vector<InsideNow> End() {
    const std::vector<InsideNow> ours = Kept();
    *this = FilmInsides();
    return ours;
  }
  // The script that kept them is another now: the game has let go of them with the last.
  void ScriptEnded() {
    for (One& one : all_) one.ours = false;
  }

 private:
  struct One {
    InsideNow now;
    double needed_until = 0;   // by clock_
    double asked_until = 0;    // ... and until when it is kept for a cut to come, though it was not late
    double waits = 0;          // seconds it has been needed for without being there
    double there = 0;          // seconds it has been ready with the camera in it
    bool comes = false;        // the camera was in it before it was ready, and it is not to be seen yet
    bool late = false;         // it was not there in time once: kept from then on, as there is room
    bool ours = false;         // kept by this plugin
    int lost = 0;              // how often the game let go of it all the same
    std::set<int> moments;     // the seconds of the film it was needed in
  };

  const One* Find(uint64_t name) const {
    const auto one = std::find_if(all_.begin(), all_.end(), [&](const One& other) { return other.now.name == name; });
    return one == all_.end() || name == 0 ? nullptr : &*one;
  }
  One* Seen(const InsideNow& now, double film) {
    if (now.number == 0 || now.name == 0) return nullptr;
    One* one = const_cast<One*>(Find(now.name));
    if (!one) {
      all_.emplace_back();
      one = &all_.back();
    }
    one->now = now;
    one->moments.insert(static_cast<int>(std::floor(film)));
    return one;
  }
  void Needed(const InsideNow& now, double film, double counts) {
    if (One* one = Seen(now, film)) one->needed_until = std::max(one->needed_until, clock_ + counts);
  }
  template <typename Look>
  void SeeAgain(One* one, const Look& look) {
    if (one->now.number != 0) {
      const InsideNow again = look(one->now.number);
      if (again.number != 0 && again.name == one->now.name) {
        one->now = again;
      } else {   // its piece of the map went, and its number with it
        one->now.number = 0;
        one->now.ready = one->now.pinned = false;
      }
    }
    if (one->ours && !one->now.pinned) {
      one->ours = false;
      if (one->now.number != 0) ++one->lost;
    }
  }
  // How far the film is from a moment that needs it, in seconds; none for one that is needed now.
  double Off(const One& one) const {
    if (one.needed_until >= clock_) return 0;
    double off = std::numeric_limits<double>::max();
    for (const int moment : one.moments) off = std::min(off, std::fabs(moment - film_));
    return off;
  }
  // The names of those to keep: the camera's first, then as near as the film needs them. One that a script of the game's keeps
  // stays without this, and is that script's to let go of.
  std::vector<uint64_t> ToKeep() const {
    std::vector<const One*> may;
    for (const One& one : all_) {
      const bool games = one.now.pinned && !one.ours;
      const bool asked = one.asked_until >= clock_ || (one.ours && one.needed_until >= clock_);
      if (!(one.late || asked) || one.now.number == 0 || one.now.off || games || one.lost >= kTries) continue;
      if (!one.ours && one.needed_until < clock_ && !asked) continue;   // let go before: it is kept again once it is needed again
      if (little_ && one.now.name != camera_) continue;
      may.push_back(&one);
    }
    // Of two as near it is the one kept already, or they would take turns; else the one needed last.
    const auto rank = [&](const One* one) { return std::make_tuple(one->now.name != camera_, Off(*one), !one->ours, -one->needed_until); };
    std::stable_sort(may.begin(), may.end(), [&](const One* a, const One* b) { return rank(a) < rank(b); });
    if (may.size() > kMost) may.resize(kMost);
    std::vector<uint64_t> names;
    for (const One* one : may) names.push_back(one->now.name);
    return names;
  }

  std::vector<One> all_;
  uint64_t camera_ = 0;   // the name of the one it is in
  double film_ = 0, clock_ = 0;
  bool little_ = false;
};

// The wait of an export for the inside its camera is in: before its first picture, and after each cut into another one. One
// that has not come in the longest time is not waited for again in that export, whose layers are a part of it. One that comes
// each time is waited for each time: without it the pictures were of an empty room, however often the video is made again.
class RoomWait {
 public:
  static constexpr double kMost = 180.0;       // seconds, until it is there to be seen
  static constexpr double kLongestTick = 1.0;  // a game that stands loads nothing meanwhile

  // An export begins. `goes_on`: it is the next scene of one video, or one more still of a film.
  void Begin(bool goes_on) {
    if (!goes_on) given_up_.clear();
    of_ = 0;
    waited_ = 0;
    stage_ = Stage::There;
    without_ = lit_ = false;
  }
  // Each tick of it, `seconds` after the last: the inside its camera is in, and whether that still comes (FilmInsides::
  // CameraSeesItCome: one that was ready as the camera came is left to the wait for any place). `due`: a picture would be taken
  // now. Whether that waits on. `light` has the light of the picture begin anew, which was that of the empty room and of what
  // is seen through its walls, and says whether it could: once, as the wait for the room is over, whichever way. Until it is right
  // the picture waits by what is seen of it (core/light_rest.h).
  template <typename Light>
  bool Waits(const InsideNow& now, bool comes, double seconds, bool due, const Light& light) {
    seconds = std::clamp(seconds, 0.0, kLongestTick);
    const uint64_t name = now.number != 0 && !now.off ? now.name : 0;
    if (name != of_) {
      of_ = name;
      waited_ = 0;
      stage_ = Stage::There;
    }
    if (of_ == 0) return false;
    if (given_up_.count(of_) == 0) {
      if (comes) stage_ = Stage::Comes;
    } else if (!now.ready) {
      without_ = true;
    }
    if (stage_ != Stage::Comes || !due) return false;
    waited_ += seconds;
    if (comes && waited_ < kMost) return true;
    if (comes) {
      given_up_.insert(of_);
      without_ = true;
    }
    lit_ = light();
    stage_ = Stage::There;
    return false;
  }
  // A picture asked for now would wait.
  bool owes() const { return stage_ != Stage::There; }
  // Between two exports: one that has come after all is waited for as any other.
  void Seen(const InsideNow& now) {
    if (now.ready) given_up_.erase(now.name);
  }
  // A picture was taken where the game had no inside yet, and there is one: its piece of the map had not come in.
  void Missed() { without_ = true; }
  // Pictures were made without the one their camera is in, or without all of it.
  bool without() const { return without_; }
  // How many of them it has waited for in vain.
  size_t given_up() const { return given_up_.size(); }
  // The last wait that ended had the light begun anew.
  bool lit() const { return lit_; }

 private:
  enum class Stage {
    There,   // nothing is waited for
    Comes,   // the camera was in it before it was ready
  };
  std::set<uint64_t> given_up_;
  uint64_t of_ = 0;      // the one the camera is in
  Stage stage_ = Stage::There;
  double waited_ = 0;    // seconds pictures have waited for it
  bool without_ = false, lit_ = false;
};

// On which ground somebody is put who goes to a place: on the floor right under it. The highest ground there is, in a building
// its roof, is for a place under all ground; it is found long before the floor of an inside that is still to come.
class FloorBeforeRoof {
 public:
  static constexpr double kFloorComes = 2.0;   // seconds the floor has once there is ground at all

  // A look that found no floor, at `now` (seconds): whether the highest ground was found (`roof`), an inside of a building is
  // still to come there (`room`), and nobody can wait any longer (`last`). Whether it is the highest then.
  bool Roof(double now, bool roof, bool room, bool last) {
    if (!roof || room) from_ = -1;
    else if (from_ < 0) from_ = now;
    return roof && (last || (from_ >= 0 && now - from_ >= kFloorComes));
  }

 private:
  double from_ = -1;   // since when only the floor was missing
};

}  // namespace gta6d
