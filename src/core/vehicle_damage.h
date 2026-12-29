#pragma once

// The damage of a film's vehicles. Their tyres and windows: which was flat or broken from when on is kept with a recorded drive
// (Drive::tyres, Drive::windows) and played back with it. The rest (dents, glass, bullet holes, smoke) is what the game makes of a vehicle while the film
// plays, and is taken off when the playhead goes back to before it came (DamageWatch). Nothing here knows the game.

#include <algorithm>
#include <cstdint>
#include <optional>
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

// Keeps one vehicle's tyres as they are asked for, a tick at a time. None can burst by itself while it is held. For a burst
// of the film's own that is let go of, and its shield with it, until the tyre is seen flat or was told often enough: when the
// game does what it was told is not known. `Car` is the vehicle in the game:
//   uint8_t Wheels(); bool CanBurst(); void LetBurst(bool can);
//   void Open(); void Shut();       // Open: its tyres can burst and nothing shields it. Shut: neither.
//   bool Read(uint8_t on, const TyresBurst& had, TyresBurst* out); void Burst(int wheel, bool to_the_rim); void Mend(int wheel);
// What is to be undone is noted before the game is told, so that after a fault in between the next tick undoes it.
class TyreKeeper {
 public:
  static constexpr int kRestTicks = 12;   // the playhead moved by hand: a tyre bursts where it comes to rest
  static constexpr int kSeenTicks = 6;    // what was told is looked for this long, and told so many times
  static constexpr int kTries = 3;
  static constexpr int kStanding = 10;    // so many ticks of a world that stands are as one: it may do nothing in them
  enum class Did { Nothing, Told, Seen, GaveUp };

  // `asked`: how they are to be now. `plays`: the film does, or is taken a step. `ran`: the game's world did since the last tick.
  template <class Car>
  Did Tick(const TyresBurst& asked, bool plays, bool ran, Car& car) {
    if (!held_) {
      on_ = car.Wheels();
      could_ = car.CanBurst();
      held_ = true;
      car.LetBurst(false);
    }
    if (on_ == 0) {
      due_ = false;
      return Did::Nothing;
    }
    const TyresBurst wanted = Sound(asked.flat & on_, asked.gone & on_);
    if (plays != played_) lost_ = {};   // a world that stood may have been why
    played_ = plays;
    lost_.flat &= wanted.flat;
    lost_.gone &= wanted.gone;
    if (open_) {
      known_ = Read(wanted, car);
      const TyresBurst missing = known_ ? Without(told_, tyres_) : told_;
      if (missing == TyresBurst{}) {
        Close(car);
        return Did::Seen;
      }
      if (Without(told_, wanted) == TyresBurst{}) {
        if ((waited_ += ran ? kStanding : 1) < kSeenTicks * kStanding) return Did::Nothing;
        if (tries_ < kTries) {
          told_ = Sound(missing.flat, missing.gone);
          Tell(car);
          return Did::Told;
        }
        lost_.flat |= missing.flat;
        lost_.gone |= missing.gone;
        Close(car);
        return Did::GaveUp;
      }
      Close(car);   // the film is no longer where it is to be flat: told and not yet done, it is not to be
    }
    if (!known_ && !(known_ = Read(wanted, car))) {
      due_ = false;
      return Did::Nothing;
    }
    TyreOrder order = TyresTo(wanted, tyres_);
    order.burst &= static_cast<uint8_t>(~((wanted.gone & lost_.gone) | (~wanted.gone & lost_.flat)));
    for (int wheel = 0; wheel < kTyres; ++wheel) {
      if ((order.mend >> wheel) & 1) car.Mend(wheel);
    }
    tyres_ = Sound(tyres_.flat & ~order.mend, tyres_.gone & ~order.mend);
    due_ = order.burst != 0;
    if (!due_) {
      rest_ = 0;
      at_once_ = false;
      return Did::Nothing;
    }
    if (order.mend & order.burst) return Did::Nothing;   // off the rim first
    if (!plays && !at_once_ && ++rest_ < kRestTicks) return Did::Nothing;
    rest_ = tries_ = 0;
    at_once_ = false;
    told_ = Sound(order.burst, order.burst & wanted.gone);
    Tell(car);
    return Did::Told;
  }

  // The vehicle is being made whole, or was: what is to be flat is put so at once then.
  template <class Car>
  void Repaired(Car& car) {
    Close(car);
    lost_ = {};
    rest_ = 0;
    at_once_ = true;
    LookAgain(car);
  }
  // Something else may have changed them.
  template <class Car>
  void LookAgain(Car& car) {
    known_ = false;
    if (held_ && !open_) car.LetBurst(false);
  }
  // Everything as it was before the first tick.
  template <class Car>
  void Release(Car& car) {
    Close(car);
    if (held_ && could_) car.LetBurst(true);
    *this = TyreKeeper{};
  }

  bool held() const { return held_; }
  bool open() const { return open_; }
  bool could() const { return could_; }          // burst, before it was held
  const TyresBurst& told() const { return told_; }
  bool due() const { return !held_ || due_; }    // they may not be as asked yet
  // Whether one of these may be flat now.
  bool AnyFlat(uint8_t of) const { return ((known_ ? tyres_.flat : kEveryTyre) & of) != 0; }

 private:
  static TyresBurst Without(const TyresBurst& of, const TyresBurst& those) {
    TyresBurst left;
    left.flat = static_cast<uint8_t>(of.flat & ~those.flat);
    left.gone = static_cast<uint8_t>(of.gone & ~those.gone);
    return left;
  }
  template <class Car>
  bool Read(const TyresBurst& wanted, Car& car) {
    TyresBurst now;
    if (!car.Read(on_, known_ ? tyres_ : TyresBurst{}, &now)) return false;
    // One that should be flat and went down to its rim by itself is left at that.
    now.gone = static_cast<uint8_t>(now.gone & (wanted.gone | ~wanted.flat));
    tyres_ = now;
    return true;
  }
  template <class Car>
  void Tell(Car& car) {
    ++tries_;
    waited_ = 0;
    open_ = true;
    car.Open();
    for (int wheel = 0; wheel < kTyres; ++wheel) {
      if ((told_.flat >> wheel) & 1) car.Burst(wheel, ((told_.gone >> wheel) & 1) != 0);
    }
  }
  template <class Car>
  void Close(Car& car) {
    if (!open_) return;
    car.Shut();
    open_ = false;
  }

  uint8_t on_ = 0;              // the wheels it has
  bool held_ = false, could_ = true, open_ = false, known_ = false, played_ = false, due_ = false, at_once_ = false;
  TyresBurst tyres_;            // as the game has them, once `known_`
  TyresBurst told_, lost_;      // told to burst; told often enough and not seen
  int rest_ = 0, waited_ = 0, tries_ = 0;
};

// --- windows ---

// Which of its windows broke when: recorded, and broken again at that moment of the film. Without it one that is broken to get
// in stays whole in the replay.
inline constexpr bool kBrokenWindows = false;

// The game's scripts number them: front left and right, rear left and right, middle left and right, windscreen, rear windscreen,
// four more. The natives do not check the number.
inline constexpr int kWindows = 12;
inline constexpr uint16_t kEveryWindow = (1u << kWindows) - 1;

// The broken ones, a bit a window, at one moment of a recording, on the recorder's clock ...
struct WindowSample {
  double seconds = 0;
  uint16_t broken = 0;
};
// ... and of a drive, in seconds on the drive's own clock: these from then on. Before the first none is, and none at all is a
// drive during which none broke: one that was broken before is of how it was found (Drive::condition).
struct WindowKey {
  float time = 0;
  uint16_t broken = 0;
};
inline bool operator==(const WindowKey& a, const WindowKey& b) { return a.time == b.time && a.broken == b.broken; }

// What a recorder saw of one vehicle's windows. The game says of each whether it is up and whole: one that is rolled down, or that
// the vehicle does not have, is no more than one that is broken. Only that something is broken it says apart.
class WindowLog {
 public:
  // It was watched before it is followed: those that were `up` then.
  void Stood(uint16_t up) {
    up_ = up;
    known_ = true;
  }
  // A look. `whole`: no window of it is broken; `up`: of those of ToAsk, or of all.
  void Add(double seconds, bool whole, uint16_t up) {
    if (whole) {
      Now(seconds, 0);   // or mended since
      up_ = up;
    } else if (known_) {
      Now(seconds, static_cast<uint16_t>(broken_ | (up_ & ~up)));
      up_ &= up;
    } else {
      up_ = up;
    }
    known_ = true;
  }
  // Those a look asks about, given what the game says of all of them.
  uint16_t ToAsk(bool whole) const { return whole || !known_ ? kEveryWindow : up_; }
  uint16_t broken() const { return broken_; }
  const std::vector<WindowSample>& samples() const { return kept_; }

 private:
  void Now(double seconds, uint16_t broken) {
    if (broken == broken_) return;
    broken_ = broken;
    kept_.push_back({seconds, broken});
  }

  bool known_ = false;
  uint16_t up_ = 0, broken_ = 0;
  std::vector<WindowSample> kept_;
};

// The broken ones at `time`.
inline uint16_t WindowsAt(const std::vector<WindowKey>& keys, float time) {
  const auto after = std::upper_bound(keys.begin(), keys.end(), time, [](float at, const WindowKey& key) { return at < key.time; });
  return after == keys.begin() ? uint16_t{0} : (after - 1)->broken;
}
// Those of them that broke within the last moment before it, and not in the keys' first: they are seen and heard to break. The
// others are broken, and nothing more.
inline constexpr float kBreaksWithin = 0.5f;   // seconds
inline uint16_t WindowsJustBroken(const std::vector<WindowKey>& keys, float time) {
  return static_cast<uint16_t>(WindowsAt(keys, time) & ~WindowsAt(keys, std::max(0.0f, time - kBreaksWithin)));
}

// Adds a key where it changes something.
inline void AddWindowKey(float time, uint16_t broken, std::vector<WindowKey>* keys) {
  while (!keys->empty() && keys->back().time >= time) keys->pop_back();
  if (broken != (keys->empty() ? 0 : keys->back().broken)) keys->push_back({time, broken});
}
// As CutTyres, KeysOfTyres and AddTyres do for tyres. One that broke in a drive is broken in those after it too.
inline std::vector<WindowKey> CutWindows(const std::vector<WindowKey>& keys, float from, float length) {
  from = std::max(0.0f, from);
  std::vector<WindowKey> cut;
  AddWindowKey(0, WindowsAt(keys, from), &cut);
  for (const WindowKey& key : keys) {
    if (key.time > from && key.time - from <= length) AddWindowKey(key.time - from, key.broken, &cut);
  }
  return cut;
}
inline std::vector<WindowKey> KeysOfWindows(const std::vector<WindowSample>& samples, double zero) {
  std::vector<WindowKey> keys;
  for (const WindowSample& sample : samples) AddWindowKey(std::max(0.0f, static_cast<float>(sample.seconds - zero)), sample.broken, &keys);
  return keys;
}
inline void AddWindows(const std::vector<WindowKey>& drive, float starts, std::vector<WindowKey>* track) {
  while (!track->empty() && track->back().time > starts) track->pop_back();
  const uint16_t had = WindowsAt(*track, starts);
  for (const WindowKey& key : drive) AddWindowKey(starts + key.time, static_cast<uint16_t>(had | key.broken), track);
}

// Keeps one vehicle's windows as they are asked for, a tick at a time. `Car` is the vehicle in the game:
//   bool Up(int window); void Smash(int window); void TakeOut(int window);   // with its shards and its noise, or without
// The game mends none alone: the vehicle is made whole when one is to be whole again (ToMend), and Mended says so.
class WindowKeeper {
 public:
  static constexpr int kSeenTicks = TyreKeeper::kSeenTicks, kTries = TyreKeeper::kTries, kStanding = TyreKeeper::kStanding;
  struct Did {
    uint16_t told = 0, seen = 0, gave_up = 0;
    bool any() const { return told != 0 || seen != 0 || gave_up != 0; }
  };

  // `wanted`: the broken ones; `now`: of them, those that are to be seen to break; `ran`: the game's world did since the last tick.
  template <class Car>
  Did Tick(uint16_t wanted, uint16_t now, bool ran, Car& car) {
    Did did;
    done_ &= wanted;
    for (int window = 0; window < kWindows; ++window) {
      const uint16_t bit = static_cast<uint16_t>(1u << window);
      if (!(wanted & ~done_ & bit)) continue;
      Told& told = told_[window];
      if (!car.Up(window)) {   // broken, or rolled down, or it has none there
        done_ |= bit;
        if (told.tries > 0) did.seen |= bit;
        continue;
      }
      if (told.tries > 0 && (told.waited += ran ? kStanding : 1) < kSeenTicks * kStanding) continue;
      if (told.tries >= kTries) {
        done_ |= bit;
        mine_ &= static_cast<uint16_t>(~bit);
        did.gave_up |= bit;
        continue;
      }
      const bool smash = ((now & bit) != 0) == (told.tries % 2 == 0);   // the other way where one did nothing
      ++told.tries;
      told.waited = 0;
      mine_ |= bit;   // before the game is told
      did.told |= bit;
      if (smash) car.Smash(window);
      else car.TakeOut(window);
    }
    return did;
  }
  // One that was broken here is to be whole.
  bool ToMend(uint16_t wanted) const { return (mine_ & ~wanted) != 0; }
  // Some are not as asked yet.
  bool Due(uint16_t wanted) const { return (wanted & ~done_) != 0; }
  // The glass that is broken is of the recording, no damage the film did.
  bool any() const { return mine_ != 0; }
  void Mended() { *this = WindowKeeper{}; }

 private:
  struct Told {
    int tries = 0, waited = 0;
  };
  uint16_t mine_ = 0, done_ = 0;
  Told told_[kWindows];
};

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
// are all the same to it. What whole looks like is never taken from a look the film could already have changed.
class DamageWatch {
 public:
  enum class Do {
    Nothing,
    Mend,   // the playhead is back before the first damage; said until it is Told
    Wash,   // no damage is known, but something may have marked it while the film ran on from here
  };

  // `as_found`: a vehicle of the game's, which came with the damage of its recording; else one just made, whole.
  void Begin(bool as_found) {
    *this = DamageWatch{};
    as_found_ = as_found;
  }
  // The film goes back with the tick that has it at `seconds`, and no damage is known: a look (Looked) before that Tick
  // tells what came in the last frames before it.
  bool LooksFirst(double seconds) const { return ticked_ && !waits_ && came_ < 0 && seconds < at_ - kBack; }
  // The scene is at `seconds`, each tick; `plays`: it runs on by itself.
  Do Tick(double seconds, bool plays) {
    const bool back = ticked_ && seconds < at_ - kBack;
    if (!ticked_ || back) from_ = seconds;
    const bool ran = ran_;
    at_ = seconds;
    ticked_ = true;
    if (plays) ran_ = touched_ = true;
    if (due_) return Do::Mend;
    if (waits_) {
      back_ = back_ || (back && ran);   // it ran on under the repair
      return back_ ? Do::Mend : Do::Nothing;
    }
    if (came_ >= 0) {
      const bool before = seconds < came_ - kBack;
      back_ = before && (back || back_);
      return back_ ? Do::Mend : Do::Nothing;
    }
    if (!back || !ran) return Do::Nothing;
    ran_ = plays;
    return Do::Wash;
  }
  // The film did not have it for a while: its editor was closed, or the person drove it. It looks like this now. What the
  // film did to it stays, and goes at the same moment as before. What came to it since is its look from now on; on one whose
  // recording says how it was (`recorded`) it is damage that came where the film stands now. One that was only `lent` for a drive
  // is made whole of it: the film knows nothing of that drive.
  void Back(const DamageLook& look, bool recorded, bool lent = false) {
    if (waits_) {   // the repair was cut short
      waits_ = false;
      due_ = true;
    }
    if (lent && known_ && Worse(look, last_)) due_ = true;
    if (lent && !known_) as_found_ = true;   // not looked at before: what it has now is no measure of whole
    if (known_ && !due_ && !recorded && Worse(look, last_)) base_ = last_ = look;
  }
  // How it looks now.
  void Looked(const DamageLook& look) {
    if (waits_) return;
    last_ = look;
    if (!known_) {
      known_ = true;
      if (as_found_) {
        due_ = Worse(look, whole_);
        fresh_ = false;
        return;
      }
      if (!touched_) {   // just made, and the film has not run with it: some have a look of their own
        whole_ = base_ = look;
        fresh_ = false;
        return;
      }
    }
    if (came_ < 0 && Worse(look, base_)) {
      // First seen some frames after a repair, it may have come with the first of them.
      came_ = std::max(from_ + kSoonest, fresh_ ? 0.0 : at_);
    } else if (came_ < 0) {
      base_.damage = std::min(base_.damage, look.damage);
      base_.dents = std::min(base_.dents, look.dents);
      base_.glass = base_.glass && look.glass;
    }
    fresh_ = false;
  }
  // The game was told to make it whole, and does it in the frames that follow.
  void Told() {
    waits_ = true;
    due_ = back_ = ran_ = false;
    from_ = at_;
    came_ = -1;
  }
  // That is over: it is to look as one that is whole, whatever it looks like.
  void Mended() {
    waits_ = due_ = back_ = false;
    known_ = fresh_ = true;
    base_ = last_ = whole_;
    came_ = -1;
  }
  // The damage its recording began with was put back on: it is to look as `found` then.
  void Restored(const DamageLook& found) {
    known_ = fresh_ = true;
    base_ = last_ = found;
  }
  // A tyre was burst while the film stood, and it looked like this before and after: none of the film's damage.
  void TyreBurst(const DamageLook& before, const DamageLook& after) {
    if (came_ < 0 && !waits_ && after.damage > before.damage) base_.damage += after.damage - before.damage;
  }
  double came() const { return came_; }   // the scene's seconds the first damage was seen at; below 0: none

 private:
  static constexpr double kBack = 1e-3;
  static constexpr double kSoonest = 0.01;   // damage of the first frame goes when the film is back on it
  bool as_found_ = false, known_ = false, due_ = false, back_ = false, waits_ = false, ticked_ = false;
  bool ran_ = false;       // the film did, since it was last washed or mended
  bool touched_ = false;   // ... since Begin
  bool fresh_ = true;      // no look yet since it was made, mended or restored
  double at_ = 0;
  double from_ = 0;        // where the film was last put
  double came_ = -1;
  DamageLook whole_, base_;   // as one that is whole, and as it is to look now: some with the damage of their recording
  DamageLook last_;           // as it was last seen
};

// Which recording's first damage is on a vehicle: the game's note of it (Drive::condition), 0 for none.
class DamageFrom {
 public:
  // It is a recording's own, or the person drove it: it has whatever the first recording that takes it along began with.
  void Came() {
    on_ = true;
    known_ = false;
  }
  void PutOn(int condition) {
    on_ = known_ = true;
    condition_ = condition;
  }
  // It was made whole.
  void Off() { on_ = false; }
  // The one of a recording that takes it along is on it.
  bool Has(int condition) const { return on_ && (!known_ || condition_ == condition); }
  // A recording that began with `condition` takes it along. True when another's is on it (that of another film, or of a take
  // that was undone): it is to be made whole first.
  bool AnotherIsOn(int condition) {
    if (on_ && !known_) PutOn(condition);
    return on_ && condition_ != condition;
  }
  bool on() const { return on_; }

 private:
  bool on_ = false, known_ = false;
  int condition_ = 0;
};

// --- what a recorder sees of it ---

// How damaged a vehicle was at one moment, on the recorder's clock or on a drive's own: the game's note of it (Drive::condition), 0
// for none, and what it said (Drive::found).
struct DamageNote {
  double seconds = 0;
  int condition = 0;
  DamageLook found;
};
// The same of a `look`: `note` has the game note it, and is asked for a damaged one alone; 0 when there is no room for one more.
template <class Note>
DamageNote NoteOf(double seconds, const DamageLook& look, const TyresBurst& tyres, Note&& note) {
  DamageNote out;
  out.seconds = seconds;
  if (Worse(look, {}) || tyres.flat != 0) out.condition = note();
  if (out.condition != 0) out.found = look;
  return out;
}

// What a recorder kept of one vehicle's damage.
struct RecordedDamage {
  std::vector<TyreSample> tyres;
  int condition = 0;   // as it was when it was first seen: Drive::condition, Drive::found
  DamageLook found;
  std::vector<DamageNote> later;   // ... and at the looks that say how it was from then on
  std::vector<WindowSample> windows;   // those that broke since
};
// How it was at `seconds`, `first` before all the `later` ones: as it was noted last by then.
inline DamageNote NotedAt(DamageNote first, const std::vector<DamageNote>& later, double seconds) {
  for (const DamageNote& note : later) {
    if (note.seconds <= seconds) first = note;
  }
  return first;
}
// The later ones of a drive that begins at `from` on their clock and lasts `length` from there, on its own.
inline std::vector<DamageNote> CutNotes(const std::vector<DamageNote>& later, double from, double length) {
  std::vector<DamageNote> cut;
  for (DamageNote note : later) {
    note.seconds -= from;
    if (note.seconds > 0 && note.seconds <= length) cut.push_back(note);
  }
  return cut;
}

// Puts that together, a look at a time. A look says how the vehicle is then: how it was before only where nobody knows better.
class DamageLog {
 public:
  // It was watched before it was followed, and was so when it was first seen (core/parked_before.h): whatever is found at the
  // first look has come to it since. Before that look. `unnoted`: it was damaged like this and there is no note of it. That of the
  // first look is taken for it, unless more has come to it by then.
  void Stood(const RecordedDamage& before, const std::optional<DamageLook>& unnoted = {}) {
    before_ = before.tyres;
    condition_ = before.condition;
    found_ = before.found;
    unnoted_ = unnoted;
    known_ = true;
  }
  // At its first look, and at the first after it was out of sight.
  void Noted(const DamageNote& note) {
    const bool as_before = unnoted_ && note.condition != 0 && !Worse(note.found, *unnoted_);
    unnoted_.reset();
    if (!known_ || as_before) {
      condition_ = note.condition;
      found_ = note.found;
    } else if (note.condition != 0) {
      later_.push_back(note);
    }
    known_ = true;
  }
  void Tyres(double seconds, const TyresBurst& now) {
    if (tyres_.samples().empty()) {
      for (const TyreSample& sample : before_) tyres_.Add(sample.seconds, sample.tyres);
    }
    tyres_.Add(seconds, now);
  }
  void Windows(const std::vector<WindowSample>& broken) { windows_ = broken; }   // all of WindowLog's so far
  RecordedDamage Recorded() const { return {tyres_.samples(), condition_, found_, later_, windows_}; }

 private:
  bool known_ = false;
  TyreLog tyres_;
  std::vector<TyreSample> before_;
  int condition_ = 0;
  DamageLook found_;
  std::optional<DamageLook> unnoted_;
  std::vector<DamageNote> later_;
  std::vector<WindowSample> windows_;
};

}  // namespace gta6d
