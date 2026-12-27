#pragma once

// What is in a picture ReShade has been at, told from its events.
//
// Within one present call they come in this order: it begins, each technique is drawn, the effects are finished, its own
// menu and texts are drawn over them, it ends; then the real present call is made. While its effects load they do not come
// between the beginning and the end, and neither do they with the effects switched off. In a game that uses the network
// some of its builds send no events at all for a while.

#include <cstdint>
#include <string_view>

#include "core/keymap.h"

namespace gta6d {

class ReShadePicture {
 public:
  static constexpr uint64_t kQuietMs = 1000;    // without a word for so long it tells nothing any more
  static constexpr uint64_t kLoadMs = 20000;    // effects that load are waited for
  static constexpr int kMostMissed = 30;        // pictures in a row without a copy: it is not waited for any longer

  struct Frame {
    bool tells = false;      // its events come
    bool menu = false;       // its menu is open
    bool effects = false;    // its effects are in the pictures now
    bool copied = false;     // this picture was copied before the menu and the texts were drawn over it
    bool waits = false;      // not to be read: the effects load, or it was not copied yet
    bool uncopied = false;   // nobody wanted a copy when it could be had: read now, its menu and texts would be in it
    bool gave_up = false;    // the effects load for so long that they are not waited for from this picture on
  };

  // The events.
  void Drew() { drew_ = true; }
  // `copied`: the picture was copied. `wanted`: it should have been.
  void Finished(bool copied, bool wanted);
  // Finished outside its present call, where another add-on has them drawn: there is no copy to be had then.
  void FinishedElsewhere();
  void Switched(bool on);
  void Menu(bool open) { menu_ = open; }
  void Ended() { ended_ = true; }

  // The real present call, after them.
  Frame Presented(uint64_t now_ms);

 private:
  bool drew_ = false, finished_ = false, copied_ = false, missed_ = false, elsewhere_ = false, ended_ = false;   // since the last present
  bool menu_ = false;
  bool ever_ = false;        // it has told something
  uint64_t told_ms_ = 0;     // and when it did last
  bool running_ = false;     // the effects are on, and were finished in some picture
  bool missing_ = false;     // and are not in this one
  uint64_t missing_ms_ = 0;
  bool effects_ = false;
  uint64_t effects_ms_ = 0;
  int misses_ = 0;
};

// What opens and closes ReShade's menu, from its settings: the key, Ctrl, Shift and Alt as numbers, with a comma or a zero
// byte between them. Home, its default, where they say nothing; the key 0 is none.
Chord ReShadeMenuKey(std::string_view setting);

}  // namespace gta6d
