#pragma once

// The game's own studio lights: the six kinds its photo mode offers, of which it keeps at most five. They are switched on
// as a whole, and that takes the game some frames; its presets may be read only once it says they are on, and only as many
// as it says there are. StudioRig keeps that order whatever the film does meanwhile, puts the film's lights on them and
// takes everything away again; what it asks of the game goes through StudioGame (plugin/studio_lights.cpp), so the order is
// tested without the game.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/film.h"
#include "core/light_place.h"

namespace gta6d {

// What the game answers for the names of its presets, in its own order (read in 1.0.2.1, each seen shining as that one).
inline constexpr uint32_t kStageLightTitle = 0xE28E7C37u;
inline constexpr uint32_t kReflectorTitle = 0x2F3B2D23u;
inline constexpr uint32_t kFlashTitle = 0x7F88E2C4u;
inline constexpr uint32_t kRingLightTitle = 0x1E164ACAu;
inline constexpr uint32_t kSoftboxTitle = 0x53EE94F4u;
inline constexpr uint32_t kBulbTitle = 0x05C37C7Cu;

inline constexpr int kMostStudioLights = 5;
inline constexpr float kStudioReachMost = 50.0f;   // metres
inline constexpr float kConeLeast = 5.0f, kConeMost = 150.0f;   // degrees, the whole cone
inline constexpr float kSheetLeast = 0.1f, kSheetMost = 6.0f;   // metres, a softbox's side

// Whether a light of the film shines as one of the game's studio lights.
bool IsStudioLight(const Item& light);
// The lights of the shot that have one: the first five in the film's order that are not hidden, on or off.
std::vector<int> StudioLightsOf(const Shot& shot);
// Whether `light` is one too many: it shines every way then, without shadows.
// (A bulb shines every way either way.)
bool OverTheStudio(const Shot& shot, int light);

// One light as the film has it at a moment. The directions are the game's own axes.
struct StudioLight {
  int key = 0;                 // the film's item
  bool on = true;
  LightPreset preset = LightPreset::None;   // None: one of an older film, on the stage light or the softbox as it always was
  bool soft = false;           // a sheet of light; else a beam, or with no angle neither
  float position[3] = {};
  float forward[3] = {0, 1, 0};   // unit
  float across[3] = {1, 0, 0};    // unit, square to it: along a softbox's width
  float inner = 0, outer = 0;     // a spot's cone where it is full and where it ends, the whole angle, radians
  float width = 1, height = 1;    // a softbox's, metres
  float colour[3] = {1, 1, 1};
  float reach = 10;            // metres
  float bright = 0.3f;         // 0 to 1
  bool shadows = true;
  LightMode mode = LightMode::Everything;
  // Which of the game's presets it is put on.
  LightPreset Kind() const { return preset != LightPreset::None ? preset : soft ? LightPreset::Softbox : LightPreset::Stage; }
};

// The film's light as its keys have it at `time`, at a place and shining as LightAimAt says.
StudioLight StudioLightOf(const Item& light, const LightAim& aim, double time);

// What is known of a preset, read once while they may be read.
struct StudioPreset {
  uint32_t title = 0;
  float most = 0;              // its strongest intensity
  int curve = 0;               // how the slider goes to it
  bool by_area = false;        // the intensity is for each square metre
};

class StudioGame {
 public:
  virtual ~StudioGame() = default;
  virtual bool Offers() = 0;                    // the game has every call this needs
  virtual bool Faulted() = 0;                   // one of these calls ended in a fault
  virtual bool Quiet() { return true; }         // it is making no person or thing it was asked for
  virtual void SwitchOn() = 0;                  // asks for them; they are on some frames later
  virtual bool On() = 0;
  virtual void SwitchOff() = 0;
  virtual bool ForThePlayer(bool on) = 0;       // the lights are tied to a person: the one the player is
  virtual int Presets() = 0;
  virtual bool ReadPreset(int index, StudioPreset* out) = 0;
  virtual int Add() = 0;                        // a new light's number, below 0 for none
  virtual bool Begin(int light, int preset) = 0;   // the preset copied onto it
  virtual void Put(int light, const StudioLight& as, const StudioPreset& preset) = 0;   // place, aim, shape, strength
  virtual void Hide(int light) = 0;
  virtual void Remove(int light) = 0;
};

class StudioRig {
 public:
  enum class State {
    Off,        // the game's lights are off, and nobody wants them
    Coming,     // asked for, not on yet
    On,
    Refused,    // the game does not have them, or did not switch them on: Why says so
  };
  static constexpr double kComesWithin = 6.0;   // seconds
  static constexpr double kKeptFor = 3.0;       // seconds without a light until they are switched off
  static constexpr int kCalmTicks = 3;          // ticks they are on before anything else is asked of them
  static constexpr int kMostLost = 3;           // times the game may switch them off itself before it is left at that
  static constexpr double kSteady = 60.0;       // seconds on, after which those times are forgotten
  // While the lights wait for a quiet game, nothing new is asked for from the one second to the other, over and over: a
  // busy street alone would keep them waiting for ever, and one slow person all the others.
  static constexpr double kHoldsFrom = 3.0, kHoldsUntil = 15.0, kHoldsAgain = 30.0;

  // Each tick, on the script thread. The keys of the lights that shine this way now; the others are the caller's to show
  // otherwise: those over the five, and those of a preset this game does not have.
  std::vector<int> Step(StudioGame* game, const std::vector<StudioLight>& lights, double seconds);
  // Everything of ours away at once, and tried afresh when lights are wanted again. Lights that are still coming on cannot
  // be switched off yet: the game does nothing then, and they come all the same, with the game paused and nobody there to
  // end it. That is owed, and done by Settle.
  void Release(StudioGame* game);
  // Each tick, with the camera off too: switches off what is owed once it is on. True when it did.
  bool Settle(StudioGame* game);
  bool owes() const { return owed_; }
  // Lights that somebody before this rig asked for, and that are not on yet.
  void Owe() { owed_ = true; }
  // The player is another character now: tied to that one, the lights begun anew.
  void TieAgain(StudioGame* game);

  // Whether nothing new is to be asked for just now. Switched on while the game made people and a vehicle, it stopped for
  // good, so the lights wait until it makes nothing.
  bool HoldsTheRest() const;
  // Wanted lights do not shine yet, but are on their way. Not any more once they have waited long for a quiet game: the
  // film's shine every way until then, or a scene that loads for a minute would be dark.
  bool coming() const {
    return (state_ == State::Off && waited_ < kHoldsUntil) || state_ == State::Coming || (state_ == State::On && !begun_);
  }
  State state() const { return state_; }
  const std::string& why() const { return why_; }
  size_t held() const { return held_.size(); }
  // Whether they are on because of this rig, and the numbers of its lights.
  bool switched() const { return switched_; }
  std::vector<int> Lights() const;
  // Whether the game has the preset, once they are on.
  bool Has(LightPreset preset) const { return presets_.count(preset) != 0; }

 private:
  struct Held {
    int light = -1;
    LightPreset kind = LightPreset::None;
    bool shadows = true;
  };
  struct Found {
    int index = 0;
    StudioPreset preset;
  };
  void Refuse(StudioGame* game, const std::string& why);
  void Forget();   // as it began, without a word to the game
  void RemoveAll(StudioGame* game);
  bool ReadPresets(StudioGame* game);

  State state_ = State::Off;
  std::string why_;
  double since_ = 0;        // seconds in this state
  double idle_ = 0;         // seconds nobody wanted a light
  double waited_ = 0;       // seconds for a quiet game
  int calm_ = 0;
  int lost_ = 0;
  bool switched_ = false;   // by us
  bool seen_ = false;       // ... and on since then
  bool owed_ = false;       // asked for by us and let go of before they were on
  bool for_player_ = false;
  bool begun_ = false;      // on, and the film's lights put there
  std::map<LightPreset, Found> presets_;   // those this game has
  std::map<int, Held> held_;               // by the film's item
};

}  // namespace gta6d
