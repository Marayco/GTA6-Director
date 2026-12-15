#pragma once

// The editor's hands for someone who is not at the machine: a script of pointer and key steps that
// the plugin feeds to the editor in memory, a frame at a time, so the editor can be worked from the
// command line while the person uses their own mouse and keyboard for something else. Nothing here
// touches the system's pointer, its keys or the window in front.
//
// A script is steps apart at ';':
//
//     move X,Y            the pointer, in the picture's pixels (what `ui state` reports)
//     at X,Y              the pointer, in a screenshot's pixels (the game window's client area)
//     down [button]       left (the default), right or middle
//     up [button]
//     click [button]      down, two frames, up
//     wait [N]            N frames with nothing new (1 when left out)
//     wheel N             N notches, up for positive
//     key NAME            a key down and up again, with Ctrl+, Shift+ and Alt+ before it as wanted:
//                         a letter, a digit, F1 to F12, Enter, Escape, Tab, Space, Backspace, Delete,
//                         Insert, Home, End, PageUp, PageDown, Left, Right, Up, Down
//     hold NAME           the key down, until `release NAME`
//     release NAME
//     type TEXT           the characters of the rest of the step, as typed
//
// Each step takes a frame of the editor's, so one thing happens after the other as a person's would.

#include <string>
#include <vector>

namespace gta6d {

struct HandStep {
  enum class Kind { Move, MoveClient, Down, Up, Wait, Wheel, KeyDown, KeyUp, Text };
  Kind kind = Kind::Wait;
  float x = 0, y = 0;   // Move, MoveClient
  int n = 0;            // the button (0 left, 1 right, 2 middle), the frames, the notches, the virtual key
  std::string text;     // Text
};

// The steps of a script. False with the reason for one that cannot be read; `steps` is then empty.
bool ParseHands(const std::string& script, std::vector<HandStep>* steps, std::string* error);

// The virtual key a name stands for ("Enter", "f5", "K"); 0 for none.
int HandKey(const std::string& name);

inline constexpr int kHandCtrl = 0xA2, kHandShift = 0xA0, kHandAlt = 0xA4;   // the left ones

}  // namespace gta6d
