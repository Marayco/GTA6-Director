// Puts the plugin's own functions into the host's import table and takes them out again, one at a time.
//
// An entry is written by making its page writable for a moment. Several of the host's entries lie in one page and
// several of the plugin's threads put theirs in, so without a lock one of them closes the page while another writes.
// In a native-mode build (where the main executable is the wrapped game PE and imports a sibling runtime DLL such as
// tequila_native.dll), host APIs like USER32 and XInput live in that sibling runtime's import table instead.
#pragma once

#include <mutex>

#include "kinhook/core/types.hpp"
#include "kinhook/hooks/iat_hook.hpp"

namespace gta6d::import_hooks {

inline std::mutex& PageLock() {
  static std::mutex lock;
  return lock;
}

kinhook::Status Install(kinhook::hooks::IatHook* hook, const kinhook::hooks::IatHookConfig& config);

inline kinhook::Status Remove(kinhook::hooks::IatHook* hook) {
  std::lock_guard<std::mutex> lock(PageLock());
  return hook->Remove();
}

}  // namespace gta6d::import_hooks
