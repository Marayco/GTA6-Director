#pragma once

// The person's own character while the director's camera is on (World > Your character off): a ghost,
// out of the scene without leaving it (plugin/game.h Ghost: not drawn, met by nothing, held where it
// stands, not to be hurt), so that the film's vehicles and people pass it by.

#include <algorithm>

namespace gta6d {

// Whether the character is made a ghost now: the person wants it hidden, the director's camera is on,
// it does not sit in one of the film's vehicles (it is the driver a recording had), and it is not down.
// A dying character is the game's: on 2026-12-16 one hit by traffic while the editor was closed was
// made a ghost as the camera came on, its death never reached the game's record of the character, and
// the game stood at "Wasted" until it was started again.
inline bool GhostTheCharacter(bool hidden_wished, bool camera_on, bool in_film_vehicle, bool down) {
  return hidden_wished && camera_on && !in_film_vehicle && !down;
}

// Nothing of the film hurts the character for as long (seconds of the world's time) after its last throw, or after one of its
// vehicles blew up: also one given back within them, as the camera goes.
inline constexpr double kThrowsHurtFor = 20;
// Until when that is, by the two of them (-1 for none), and -1 for not at all.
inline double UnhurtUntil(double threw_at, double blew_up_at) {
  const double last = std::max(threw_at, blew_up_at);
  return last < 0 ? -1 : last + kThrowsHurtFor;
}
// How long a throw may still fly or burn. A vehicle's blast is over at once: a video does not wait for it.
inline double ThrowsOutFor(double threw_at, double now) { return threw_at < 0 ? 0.0 : std::max(0.0, threw_at + kThrowsHurtFor - now); }

}  // namespace gta6d
