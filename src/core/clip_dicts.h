#pragma once

// The animation dictionaries the film's performances, faces and grips need. The game lends one to the script it was asked for in,
// and takes them all back when that script ends (a death, a change of mission): the film's are asked for anew in the next one. A
// clip told while its dictionary is gone does not play, and nobody asked for it again.

#include <cstdint>
#include <map>

namespace gta6d {

class ClipDicts {
 public:
  // A dictionary nothing needed for so long is let go; the film's are needed in every tick.
  static constexpr uint64_t kKeepFor = 20000;   // ms
  // One asked for and not there is asked for again after so long.
  static constexpr uint64_t kAskAgain = 1000;

  struct Game {
    virtual ~Game() = default;
    virtual void Ask(uint32_t dict) = 0;
    virtual bool Has(uint32_t dict) = 0;
    virtual void LetGo(uint32_t dict) = 0;
  };
  // What there is to say of a call of Ready: it asked for the first time, and it came, so long after that.
  struct News {
    bool asked = false, came = false;
    uint64_t after_ms = 0;
  };

  // The script the asks are made in from now on. True when it is another one than before: what the last had is gone.
  bool RunsIn(int64_t script) {
    if (script == script_) return false;
    script_ = script;
    const bool had = !held_.empty();
    held_.clear();
    return had;
  }
  // Whether it is in memory; it is asked for by that.
  bool Ready(uint32_t dict, uint64_t now, Game& game, News* news) {
    Held& held = held_[dict];
    held.wanted = now;
    if (held.here) return true;
    // Asked for once even when the game has it in memory already: Tidy lets it go again, and a let-go never asked for would take
    // away the game's own hold on it.
    if (held.asked == 0) {
      game.Ask(dict);
      held.asked = now;
      news->asked = true;
    }
    held.here = game.Has(dict);
    if (held.here) {
      news->came = true;
      news->after_ms = now - held.asked;
      return true;
    }
    if (now - held.asked >= kAskAgain) {
      game.Ask(dict);
      held.asked = now;
    }
    return false;
  }
  void Tidy(uint64_t now, Game& game) {
    for (auto it = held_.begin(); it != held_.end();) {
      if (now - it->second.wanted < kKeepFor) {
        ++it;
        continue;
      }
      game.LetGo(it->first);
      it = held_.erase(it);
    }
  }

 private:
  struct Held {
    uint64_t wanted = 0;   // when something last needed it
    uint64_t asked = 0;    // when the game was last asked for it
    bool here = false;
  };
  int64_t script_ = -1;
  std::map<uint32_t, Held> held_;
};

}  // namespace gta6d
