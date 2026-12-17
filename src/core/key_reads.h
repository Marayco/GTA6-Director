#pragma once

// What the host's GetAsyncKeyState is answered (plugin/game_input.cpp): a key the director presses for
// the game is down; with the game's input held back (the editor is up) nothing is down; and while the
// director presses a key and the game's window is not really in front, nothing else is down either.
// The host is then told its window is in front so that it reads the pressed key at all, and every other
// key it asks about is the person's, typing in another program: on 2026-12-16 a key typed on the desktop
// during a headless `game key W 1500` opened the game's pause map, twice, and its scripts stood.

namespace gta6d {

enum class KeyRead {
  kDown,       // held for the game by the director
  kUp,         // answered "up"
  kKeyboard,   // the machine's keyboard is asked
};

inline KeyRead AnswerKeyRead(bool pressed_by_director, bool blocked, bool pressing, bool game_really_in_front) {
  if (pressed_by_director) return KeyRead::kDown;
  if (blocked) return KeyRead::kUp;
  if (pressing && !game_really_in_front) return KeyRead::kUp;
  return KeyRead::kKeyboard;
}

}  // namespace gta6d
