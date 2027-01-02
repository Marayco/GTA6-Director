#pragma once

// A call whose fault (an access violation: a bug of ours) ends here and is handed back as its code, so that the game goes
// on. Everything of ours is built with /EHa (scripts/build.ps1): a fault then runs the destructors of everything it leaves, as
// an exception does, and a lock held on the way down is let go. Under /EHsc it stayed taken, and the next to ask for it
// stood for good (tests/guarded_call_tests.cpp fails with that flag).

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <excpt.h>

#include <cstdint>
#include <memory>
#include <type_traits>

namespace gta6d {

struct FaultInfo {
  uint32_t code = 0;
  uintptr_t address = 0;
  uint64_t access_kind = 0;     // 0=read, 1=write, 8=DEP (for AV/in-page error)
  uintptr_t access_address = 0;
};

namespace detail {
inline DWORD CaptureFault(EXCEPTION_POINTERS* ep, FaultInfo* info) {
  if (ep && ep->ExceptionRecord && info) {
    info->code = ep->ExceptionRecord->ExceptionCode;
    info->address = reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress);
    if (ep->ExceptionRecord->NumberParameters >= 2) {
      info->access_kind = ep->ExceptionRecord->ExceptionInformation[0];
      info->access_address = static_cast<uintptr_t>(ep->ExceptionRecord->ExceptionInformation[1]);
    }
  }
  return EXCEPTION_EXECUTE_HANDLER;
}
}  // namespace detail

// On its own, so the structured exception handling has no C++ objects of its own frame to unwind. 0 when `body` came
// back, else the fault's code.
__declspec(noinline) inline uint32_t CallGuarded(void (*body)(void*), void* context, FaultInfo* info = nullptr) {
  __try {
    body(context);
    return 0;
  } __except (detail::CaptureFault(GetExceptionInformation(), info)) {
    const uint32_t code = GetExceptionCode();
    if (info && info->code == 0) info->code = code;
    return code;
  }
}

template <typename Body>
uint32_t Guarded(Body&& body, FaultInfo* info = nullptr) {
  using Plain = std::remove_reference_t<Body>;
  return CallGuarded([](void* it) { (*static_cast<Plain*>(it))(); },
                     const_cast<void*>(static_cast<const void*>(std::addressof(body))), info);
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
