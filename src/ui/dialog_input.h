#pragma once

#include <atomic>
#include <cstdint>

namespace gta6d::ui {
// Shared by the STA picker, the render thread and the input watchers.
// The standalone UI has no raw-input registration to suspend.
inline std::atomic<bool> folder_open{false};
inline std::atomic<uint64_t> folder_closed_at{0};
inline void (*folder_input)(bool) = nullptr;
inline uintptr_t (*folder_owner)() = nullptr;
}  // namespace gta6d::ui
