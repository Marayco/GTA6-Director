#pragma once

#include <cstddef>
#include <cstdint>

namespace gta6d {

// Which script the game's script machine runs: cells of the machine that belong together, the thread, that thread's
// variables and its program. The game writes the three at once, also after a script of its own ran in between: then it binds
// the machine anew to the thread it finds there. So whoever changes the thread for a time puts all of them back, or the
// script that goes on reads another one's variables. As they were, not bound anew: the script may be inside a program it
// shares with others. This does it when it goes out of scope, and nothing if the machine was not lent: what the game changes
// for the script that runs there is its own business.
class ScriptBinding {
 public:
  static constexpr size_t kThread = 1, kVariables = 3, kProgram = 4;   // cells of 8 bytes: +0x08, +0x18, +0x20

  // Keeps `machine` as it is now; null for none.
  explicit ScriptBinding(uintptr_t* machine) : machine_(machine) {
    if (!machine_) return;
    for (size_t i = 0; i < kCount; ++i) kept_[i] = machine_[kCells[i]];
  }
  // From now on it is told another thread.
  void Lend() { lent_ = true; }
  ~ScriptBinding() {
    if (!machine_ || !lent_) return;
    for (size_t i = 0; i < kCount; ++i) machine_[kCells[i]] = kept_[i];
  }
  uintptr_t* machine() const { return machine_; }
  ScriptBinding(const ScriptBinding&) = delete;
  ScriptBinding& operator=(const ScriptBinding&) = delete;

 private:
  static constexpr size_t kCount = 3;
  static constexpr size_t kCells[kCount] = {kThread, kVariables, kProgram};
  uintptr_t* machine_;
  uintptr_t kept_[kCount] = {};
  bool lent_ = false;
};

}  // namespace gta6d
