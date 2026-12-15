#include "core/game_settings.h"

namespace gta6d {

uint32_t SettingsNameHash(const char* name) {
  uint32_t hash = 5381;
  for (; *name; ++name) {
    const char c = (*name >= 'A' && *name <= 'Z') ? static_cast<char>(*name - 'A' + 'a') : *name;
    hash = (hash * 33u) ^ static_cast<uint8_t>(c);
  }
  return hash;
}

}  // namespace gta6d
