#pragma once

// Fixes non-suppressed gunshots sounding distant/muffled when the Director free camera is active
// (GTA VI Xbox Series build 1.0.2.1).
//
// In audWeaponAudioEntity (sub_141500470), suppressed shots bypass the NPC distant/LPF path while
// non-suppressed shots from non-local-player actors (flags & 1 == 0) receive an 800 Hz low-pass filter
// (sub_142428A60), NPC volume attenuation, a forced distant-tail mix (0xF35CE340), and an acoustic layer
// check against the frozen local player ped (qword_14AB56E38) instead of the Director camera.
//
// Post-hooking audWeapon_FillEventFlags (0x10AAC60) promotes real-weapon non-suppressed shots within
// 35 m of the Director camera to hero close acoustics (flags |= 1, keeping bit 0x80 clear so 3D
// spatialization stays on the weapon).

#include <cstdint>

namespace gta6d::gunshot_audio {

// Installs the prologue-verified hook on audWeapon_FillEventFlags (0x10AAC60). Safe no-op on other builds.
bool Install();
// Cleanly removes the hook on plugin unload.
bool Remove();

// Updates the lock-free Director camera position (in GAME coordinates) read by the audio hook.
// Call with active = false when the Director camera is off.
void SetCamera(bool active, float game_x = 0.0f, float game_y = 0.0f, float game_z = 0.0f);

uint64_t PromotedCount();

}  // namespace gta6d::gunshot_audio
