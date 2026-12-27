#pragma once

// The damage of a film's vehicles. Their tyres: which was flat from when on is kept with a recorded drive (Drive::tyres)
// and played back with it. The rest (dents, glass, bullet holes, smoke) is what the game makes of a vehicle while the film
// plays, and is taken off when the playhead goes back to before it came (DamageWatch). Nothing here knows the game.

#include <algorithm>
#include <cstdint>
#include <vector>

namespace gta6d {

// --- tyres ---

// The game's scripts number a vehicle's wheels: front left and right, middle left and right, rear left and right; a
// motorcycle or a bicycle has the first and the fifth. A lorry's wheels past the sixth have no number.
inline constexpr int kTyres = 6;
inline constexpr uint8_t kEveryTyre = (1u << kTyres) - 1;

// The wheels to ask about, a bit a wheel, for a vehicle with so many (0: not known).
inline uint8_t TyresOf(int wheels) {
  if (wheels == 1 || wheels == 2) return 0x11;
  return wheels == 3 || wheels == 4 ? uint8_t{0x33} : kEveryTyre;
}

// A bit a wheel: `flat` has lost its air, `gone` runs on its rim (flat too).
struct TyresBurst {
  uint8_t flat = 0;
  uint8_t gone = 0;
  bool operator==(const TyresBurst& other) const { return flat == other.flat && gone == other.gone; }
  bool operator!=(const TyresBurst& other) const { return !(*this == other); }
};
// As read from a file or the game: only wheels there are, and none on its rim with air in it.
inline TyresBurst Sound(int flat, int gone) {
  TyresBurst out;
  out.gone = static_cast<uint8_t>(gone & kEveryTyre);
  out.flat = static_cast<uint8_t>((flat & kEveryTyre) | out.gone);
  return out;
}

// The tyres at one moment of a recording, on the recorder's clock ...
struct TyreSample {
  double seconds = 0;
  TyresBurst tyres;
};
// ... and of a drive, in seconds on the drive's own clock: like this from then on.
struct TyreKey {
  float time = 0;
  TyresBurst tyres;
};
inline bool operator==(const TyreKey& a, const TyreKey& b) { return a.time == b.time && a.tyres == b.tyres; }

// What a recorder saw of one vehicle's tyres: the first look, then the changes.
class TyreLog {
 public:
  void Add(double seconds, const TyresBurst& now) {
    if (!kept_.empty() && (now == kept_.back().tyres || !(seconds > kept_.back().seconds))) return;
    kept_.push_back({seconds, now});
  }
  const std::vector<TyreSample>& samples() const { return kept_; }

 private:
  std::vector<TyreSample> kept_;
};

// The tyres at `time`: before the first key as at the first.
inline TyresBurst TyresAt(const std::vector<TyreKey>& keys, float time) {
  if (keys.empty()) return {};
  const auto after = std::upper_bound(keys.begin(), keys.end(), time, [](float at, const TyreKey& key) { return at < key.time; });
  return after == keys.begin() ? keys.front().tyres : (after - 1)->tyres;
}

// The keys of a drive cut so that it begins `from` seconds into it and lasts `length` from there: the first says how they are
// then, and none comes after its end.
inline std::vector<TyreKey> CutTyres(const std::vector<TyreKey>& keys, float from, float length) {
  if (keys.empty()) return keys;
  std::vector<TyreKey> cut = {{0, TyresAt(keys, std::max(0.0f, from))}};
  for (TyreKey key : keys) {
    key.time -= std::max(0.0f, from);
    if (key.time > 0 && key.time <= length) cut.push_back(key);
  }
  return cut;
}

// The same as a drive's keys, `zero` the moment on the recorder's clock the drive begins at. The first is at 0; none at all
// means nobody looked, which is not the same as whole.
inline std::vector<TyreKey> KeysOfTyres(const std::vector<TyreSample>& samples, double zero) {
  std::vector<TyreKey> keys;
  for (const TyreSample& sample : samples) {
    const float time = std::max(0.0f, static_cast<float>(sample.seconds - zero));
    if (keys.empty()) keys.push_back({0, sample.tyres});
    else if (time > keys.back().time) keys.push_back({time, sample.tyres});
    else keys.back().tyres = sample.tyres;
  }
  return keys;
}

// Adds the keys of a drive that begins `starts` seconds into the scene to those of the drives before it, which end there.
inline void AddTyres(const std::vector<TyreKey>& drive, float starts, std::vector<TyreKey>* track) {
  if (drive.empty()) return;
  while (!track->empty() && track->back().time >= starts) track->pop_back();
  track->push_back({starts, TyresAt(drive, 0)});
  for (TyreKey key : drive) {
    if (!(key.time > 0)) continue;
    key.time += starts;
    track->push_back(key);
  }
}

// What brings the tyres from how they are to how they should be, a bit a wheel: first the mending, then the bursting. One
// on its rim that is to be flat only is mended and bursts again.
struct TyreOrder {
  uint8_t mend = 0;
  uint8_t burst = 0;
  uint8_t gone = 0;   // of `burst`: down to the rim
  bool any() const { return mend != 0 || burst != 0; }
};
inline TyreOrder TyresTo(const TyresBurst& wanted, const TyresBurst& now) {
  TyreOrder order;
  order.mend = static_cast<uint8_t>((now.flat & ~wanted.flat) | (now.gone & ~wanted.gone));
  order.burst = static_cast<uint8_t>(wanted.flat & (~now.flat | order.mend | (wanted.gone & ~now.gone)));
  order.gone = static_cast<uint8_t>(order.burst & wanted.gone);
  return order;
}

// --- the rest ---

// How damaged the game says a vehicle is.
struct DamageLook {
  float damage = 0;     // of its parts, 0 to 1
  float dents = 0;      // 0 to 1
  bool glass = false;   // a window is broken
};
inline bool operator==(const DamageLook& a, const DamageLook& b) { return a.damage == b.damage && a.dents == b.dents && a.glass == b.glass; }
inline constexpr float kDamageStep = 0.01f;   // less is no more damage
inline bool Worse(const DamageLook& now, const DamageLook& before) {
  return now.damage > before.damage + kDamageStep || now.dents > before.dents + kDamageStep || (now.glass && !before.glass);
}

// When one vehicle of the film is to be made whole again. It goes by the scene's time, so a loop, a stop and a scrub back
// are all the same to it.
class DamageWatch {
 public:
  enum class Do {
    Nothing,
    Mend,   // the playhead is back before the first damage
    Wash,   // no damage is known, but something may have marked it while the film ran on from here
  };

  // `as_found`: a vehicle of the game's, which came with the damage of its recording; else one just made, whole.
  void Begin(bool as_found) {
    *this = DamageWatch{};
    as_found_ = as_found;
  }
  // The scene is at `seconds`, each tick; `plays`: it runs on by itself.
  Do Tick(double seconds, bool plays) {
    const double before = at_;
    at_ = seconds;
    if (plays) ran_ = true;
    if (due_) return Do::Mend;
    if (!(seconds < before - kBack)) return Do::Nothing;
    if (came_ >= 0) return seconds < came_ - kBack ? Do::Mend : Do::Nothing;
    if (!ran_) return Do::Nothing;
    ran_ = plays;
    return Do::Wash;
  }
  // How it looks now. The first look at one that was made, or mended, is what whole looks like: some damage may stay
  // (what it had when its recording began).
  void Looked(const DamageLook& look) {
    if (!known_) {
      known_ = true;
      if (as_found_) due_ = Worse(look, DamageLook{});
      if (!due_) whole_ = look;
      return;
    }
    // A repair may still go on at the first look.
    whole_.damage = std::min(whole_.damage, look.damage);
    whole_.dents = std::min(whole_.dents, look.dents);
    whole_.glass = whole_.glass && look.glass;
    if (came_ < 0 && !due_ && Worse(look, whole_)) came_ = std::max(kSoonest, at_);
  }
  // It was mended: whole from the next look on.
  void Mended() {
    const double at = at_;
    Begin(false);
    at_ = at;
  }
  double came() const { return came_; }   // the scene's seconds the first damage was seen at; below 0: none

 private:
  static constexpr double kBack = 1e-3;
  static constexpr double kSoonest = 0.01;   // damage of the first frame goes when the film is back on it
  bool as_found_ = false, known_ = false, due_ = false, ran_ = false;
  double at_ = 0;
  double came_ = -1;
  DamageLook whole_;
};

// What a recorder kept of one vehicle's damage.
struct RecordedDamage {
  std::vector<TyreSample> tyres;
  int condition = 0;   // Drive::condition, Drive::found
  DamageLook found;
};

}  // namespace gta6d
