#pragma once

// A call whose fault (an access violation: a bug of ours) ends here and is handed back as its code, so that the game goes
// on. Everything of ours is built with /EHa (scripts/build.ps1): a fault then runs the destructors of everything it leaves, as
// an exception does, and a lock held on the way down is let go. Under /EHsc it stayed taken, and the next to ask for it
// stood for good (tests/guarded_call_tests.cpp fails with that flag).

#include <excpt.h>

#include <cstdint>
#include <memory>
#include <type_traits>

namespace gta6d {

// On its own, so the structured exception handling has no C++ objects of its own frame to unwind. 0 when `body` came
// back, else the fault's code.
__declspec(noinline) inline uint32_t CallGuarded(void (*body)(void*), void* context) {
  __try {
    body(context);
    return 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return GetExceptionCode();
  }
}

template <typename Body>
uint32_t Guarded(Body&& body) {
  using Plain = std::remove_reference_t<Body>;
  return CallGuarded([](void* it) { (*static_cast<Plain*>(it))(); },
                     const_cast<void*>(static_cast<const void*>(std::addressof(body))));
}

// How often a part of the game's frame has faulted. One that keeps faulting is left out from then on: what it was in the
// middle of is half done, and it would go on from there in every frame.
class PartFaults {
 public:
  static constexpr int kMost = 5;
  // It faulted. True for the fault after which it is left out.
  bool Fault() { return ++faults_ == kMost; }
  bool out() const { return faults_ >= kMost; }

 private:
  int faults_ = 0;
};

}  // namespace gta6d
