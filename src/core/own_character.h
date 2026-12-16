#pragma once

// The person's own character while the director's camera is on (World > Your character off): a ghost,
// out of the scene without leaving it (plugin/game.h Ghost: not drawn, met by nothing, held where it
// stands, not to be hurt), so that the film's vehicles and people pass it by.

namespace gta6d {

// Whether the character is made a ghost now: the person wants it hidden, the director's camera is on,
// it does not sit in one of the film's vehicles (it is the driver a recording had), and it is not down.
// A dying character is the game's: on 2026-12-16 one hit by traffic while the editor was closed was
// made a ghost as the camera came on, its death never reached the game's record of the character, and
// the game stood at "Wasted" until it was started again.
inline bool GhostTheCharacter(bool hidden_wished, bool camera_on, bool in_film_vehicle, bool down) {
  return hidden_wished && camera_on && !in_film_vehicle && !down;
}

}  // namespace gta6d
