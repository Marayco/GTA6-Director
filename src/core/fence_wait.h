#pragma once

// Waiting until the graphics card has passed a value of a fence.
//
// The event of a wait that ran out is still signalled when the card gets there, and the next wait on the same event then
// ended at once, long before its own value: what the card was still at was reset or let go of. So the event only says that
// it is worth looking, and the fence says whether the card is done.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>

namespace gta6d {

// True once `fence` (an ID3D12Fence) has passed `value`; false after `timeout_ms`, or when it cannot be waited for. A
// device that is gone has passed every value.
template <typename Fence>
bool WaitForFenceValue(Fence* fence, uint64_t value, HANDLE event, DWORD timeout_ms) {
  if (fence->GetCompletedValue() >= value) return true;
  if (FAILED(fence->SetEventOnCompletion(value, event))) return false;
  const ULONGLONG end = GetTickCount64() + timeout_ms;
  for (;;) {
    const ULONGLONG now = GetTickCount64();
    if (now < end) WaitForSingleObject(event, static_cast<DWORD>(end - now));
    if (fence->GetCompletedValue() >= value) return true;
    if (now >= end) return false;
  }
}

}  // namespace gta6d
