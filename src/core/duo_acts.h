#pragma once

// What two actors do with each other (GTA VI): the game's own behaviour between two people, each
// given a part of it. Seen in the game that day: two told to
// attack each other fight with the game's own moves for two (one took the other to the ground and
// knelt over him, punching); with guns in their hands they fire at each other; one told to be
// frightened of the other falls and crawls back from him; one knocked out lies where he stood.
//
// An act is played by the game as it goes: it has no fixed course, the two leave their marks while it
// lasts, and they are put back on them when it is stopped.

#include <string>
#include <string_view>

namespace gta6d {

// One actor's part in an act.
enum class DuoPart {
  Attack,       // goes for the other: with his fists, or with what he holds (a gun is fired)
  Cower,        // crouches before the other, arms over his head
  Flee,         // runs from the other
  Frightened,   // falls and backs away from the other, on the ground
  KnockedOut,   // lies knocked out
  Watch,        // stands turned to the other
};

struct DuoAct {
  const char* id;       // kept by the host and in commands: "fight"
  const char* name;     // "Fight"
  const char* tip;      // what the two do, {1} and {2} their names (DuoActTip)
  DuoPart first;        // the part of the one the act is asked for
  DuoPart second;       // the other's
};

inline constexpr DuoAct kDuoActs[] = {
    {"fight", "Fight", "{1} and {2} go for each other: with their fists, or with what they hold (guns are fired)",
     DuoPart::Attack, DuoPart::Attack},
    {"attack", "Attack", "{1} goes for {2}, who cowers and may fight back", DuoPart::Attack, DuoPart::Cower},
    {"chase", "Chase", "{2} runs and {1} goes after", DuoPart::Attack, DuoPart::Flee},
    {"threaten", "Threaten", "{2} falls and backs away on the ground, {1} stands over", DuoPart::Watch, DuoPart::Frightened},
    {"finish", "Attack on the ground", "{2} falls and backs away on the ground, and {1} goes on attacking", DuoPart::Attack,
     DuoPart::Frightened},
    {"knock-out", "Knocked out", "{2} lies knocked out, {1} stands over", DuoPart::Watch, DuoPart::KnockedOut},
};

// An act's tip with the two's names in it.
inline std::string DuoActTip(const DuoAct& act, std::string_view first, std::string_view second) {
  std::string out;
  for (std::string_view tip = act.tip; !tip.empty();) {
    if (tip.substr(0, 3) == "{1}" || tip.substr(0, 3) == "{2}") {
      out += tip[1] == '1' ? first : second;
      tip.remove_prefix(3);
    } else {
      out += tip.front();
      tip.remove_prefix(1);
    }
  }
  return out;
}

inline const DuoAct* FindDuoAct(std::string_view id) {
  for (const DuoAct& act : kDuoActs) {
    if (id == act.id) return &act;
  }
  return nullptr;
}

}  // namespace gta6d
