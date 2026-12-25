#pragma once

// Lights on the film's timeline. A light of the
// film is one of the level's lights, switched on and off at its keys. This says what the film asks of
// it at a time.
// Nothing here touches the game (plugin/lights.cpp does).

#include <cstdint>
#include <string_view>

#include "core/film.h"

namespace gta6d {

// What the film asks of a light where it asks nothing: the level has it as it will.
inline constexpr int kLightAsTheLevelHasIt = -1;

// 1 on, 0 off, as the light's last key at or before `frame` says; kLightAsTheLevelHasIt before its
// first key, for a light without keys, and for anything that is no light. A key whose switch was
// lost reads as on.
int LightAt(const Item& item, int frame);

// Names for files and commands ("lamp", "spot", "sphere", "panel", "tube", "own") and titles for the editor.
const char* LightKindName(LightKind kind);
// False, and `*kind` as it was, for a name that is none of them.
bool LightKindFromName(std::string_view name, LightKind* kind);
const char* LightKindTitle(LightKind kind);

}  // namespace gta6d
