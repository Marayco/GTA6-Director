#include "core/studio_light.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "core/own_light.h"

namespace gta6d {

bool IsStudioLight(const Item& light) {
  return light.kind == ItemKind::Light && light.light == LightKind::Own && light.light_shape != LightShape::Point;
}

std::vector<int> StudioLightsOf(const Shot& shot) {
  std::vector<int> out;
  for (const Item& item : shot.items) {
    if (static_cast<int>(out.size()) == kMostStudioLights) break;
    if (IsStudioLight(item) && !item.hidden) out.push_back(item.id);
  }
  return out;
}

bool OverTheStudio(const Shot& shot, int light) {
  const auto found = std::find_if(shot.items.begin(), shot.items.end(), [&](const Item& item) { return item.id == light; });
  if (found == shot.items.end() || !IsStudioLight(*found) || found->hidden) return false;
  const std::vector<int> have = StudioLightsOf(shot);
  return std::find(have.begin(), have.end(), light) == have.end();
}

StudioLight StudioLightOf(const Item& light, const LightAim& aim, double time) {
  StudioLight out;
  out.key = light.id;
  out.soft = light.light_shape == LightShape::Soft;
  for (int i = 0; i < 3; ++i) out.position[i] = aim.position[i];
  DirectionOf(aim.yaw, aim.pitch, out.forward);
  out.across[0] = std::cos(aim.yaw);
  out.across[1] = 0;
  out.across[2] = -std::sin(aim.yaw);
  out.outer = std::clamp(light.light_cone, kConeLeast, kConeMost) / 57.2957795f;
  out.inner = out.outer * (1.0f - std::clamp(light.light_edge, 0.0f, 1.0f));
  out.width = std::clamp(light.light_width, kSheetLeast, kSheetMost);
  out.height = std::clamp(light.light_height, kSheetLeast, kSheetMost);
  const uint32_t colour = LightColourAt(light, time);
  for (int i = 0; i < 3; ++i) out.colour[i] = static_cast<float>((colour >> (16 - 8 * i)) & 0xFF) / 255.0f;
  out.reach = std::min(LightReachAt(light, time), kStudioReachMost);
  out.bright = std::clamp(LightBrightAt(light, time), 0.0f, 1.0f);
  out.shadows = light.light_shadows;
  return out;
}

bool StudioRig::ReadPresets(StudioGame* game) {
  spot_ = soft_ = -1;
  presets_.clear();
  const int count = game->Presets();
  if (count <= 0) return false;
  StudioPreset read;
  for (int i = 0; i < std::min(count, 64); ++i) {
    if (!game->ReadPreset(i, &read)) continue;
    if (read.title == kStageLightTitle && spot_ < 0) {
      spot_ = i;
      presets_[i] = read;
    } else if (read.title == kSoftboxTitle && soft_ < 0) {
      soft_ = i;
      presets_[i] = read;
    }
  }
  // Renamed in another build: the places they had, as far as the list goes.
  const auto by_place = [&](int* preset, int index) {
    if (*preset >= 0 || index >= count || !game->ReadPreset(index, &read)) return;
    *preset = index;
    presets_[index] = read;
  };
  by_place(&spot_, kStageLightIndex);
  by_place(&soft_, kSoftboxIndex);
  for (const auto& [index, preset] : presets_) {
    if (!std::isfinite(preset.most) || !(preset.most > 0)) return false;
  }
  return spot_ >= 0 && soft_ >= 0;
}

void StudioRig::RemoveAll(StudioGame* game) {
  // Lights the game switched off itself are gone already.
  if (!held_.empty() && game->On()) {
    for (const auto& [key, held] : held_) game->Remove(held.light);
  }
  held_.clear();
}

void StudioRig::Release(StudioGame* game) {
  // One light at a time, then the person, then the whole: the other way round than they came.
  RemoveAll(game);
  if (for_player_) game->ForThePlayer(false);
  if (switched_) game->SwitchOff();
  Forget();
  lost_ = 0;
}

void StudioRig::TieAgain(StudioGame* game) {
  if (state_ != State::On) return;
  RemoveAll(game);
  if (for_player_) game->ForThePlayer(false);
  for_player_ = begun_ = false;
  state_ = State::Coming;
  since_ = 0;
  calm_ = 0;
}

std::vector<int> StudioRig::Lights() const {
  std::vector<int> out;
  for (const auto& [key, held] : held_) out.push_back(held.light);
  return out;
}

void StudioRig::Forget() {
  held_.clear();
  for_player_ = switched_ = begun_ = false;
  presets_.clear();
  spot_ = soft_ = -1;
  state_ = State::Off;
  why_.clear();
  since_ = idle_ = 0;
  calm_ = 0;
}

void StudioRig::Refuse(StudioGame* game, const std::string& why) {
  Release(game);
  state_ = State::Refused;
  why_ = why;
}

std::vector<int> StudioRig::Step(StudioGame* game, const std::vector<StudioLight>& wanted, double seconds) {
  std::vector<int> shine;
  const double passed = std::clamp(seconds, 0.0, 1.0);   // a game that was paused did nothing meanwhile
  since_ += passed;
  if (wanted.empty()) {
    RemoveAll(game);
    idle_ += passed;
    // Refused stands until Release: asked again and again, a game that has none would be asked every tick.
    if (idle_ >= kKeptFor && (state_ == State::Coming || state_ == State::On)) Release(game);
    return shine;
  }
  idle_ = 0;
  if (state_ != State::Refused && game->Faulted()) {
    Refuse(game, "The game's studio lights failed");
    return shine;
  }
  switch (state_) {
    case State::Refused: return shine;
    case State::Off:
      if (!game->Offers()) {
        Refuse(game, "This version of the game does not offer its studio lights");
        return shine;
      }
      // On already, someone else has them (the game's own photo mode): used as they are, and left on afterwards.
      if (!game->On()) {
        game->SwitchOn();
        switched_ = true;
      }
      state_ = State::Coming;
      since_ = 0;
      calm_ = 0;
      return shine;
    case State::Coming:
      if (!game->On()) {
        calm_ = 0;
        if (!switched_) {   // whoever had them on has switched them off
          game->SwitchOn();
          switched_ = true;
          since_ = 0;
        }
        if (since_ >= kComesWithin) Refuse(game, "The game did not switch its studio lights on");
        return shine;
      }
      if (++calm_ < kCalmTicks) return shine;
      if (!ReadPresets(game)) {
        Refuse(game, "The game's studio lights are not the ones the editor knows");
        return shine;
      }
      for_player_ = game->ForThePlayer(true);
      if (!for_player_) {
        Refuse(game, "The game did not give its studio lights to the character");
        return shine;
      }
      state_ = State::On;
      since_ = 0;
      return shine;   // the lights themselves from the next tick on
    case State::On: break;
  }
  if (!game->On()) {
    // Switched off by the game itself: its lights went with it, and their numbers mean nothing now. Asked for again, but
    // not for ever.
    Forget();
    if (++lost_ >= kMostLost) Refuse(game, "The game keeps switching its studio lights off");
    return shine;
  }
  if (since_ >= kSteady) lost_ = 0;
  begun_ = true;
  std::set<int> keys;
  for (const StudioLight& light : wanted) {
    if (static_cast<int>(keys.size()) < kMostStudioLights) keys.insert(light.key);
  }
  for (auto held = held_.begin(); held != held_.end();) {
    if (keys.count(held->first) == 0) {
      game->Remove(held->second.light);
      held = held_.erase(held);
    } else {
      ++held;
    }
  }
  for (const StudioLight& light : wanted) {
    if (keys.count(light.key) == 0) continue;
    const int preset = light.soft ? soft_ : spot_;
    auto held = held_.find(light.key);
    if (held == held_.end()) {
      const int added = game->Add();
      if (added < 0) continue;
      held = held_.emplace(light.key, Held{added, light.soft}).first;
      if (!game->Begin(added, preset)) {
        game->Remove(added);
        held_.erase(held);
        continue;
      }
    } else if (held->second.soft != light.soft) {
      if (!game->Begin(held->second.light, preset)) continue;
      held->second.soft = light.soft;
    }
    if (light.on) {
      game->Put(held->second.light, light, presets_.at(preset));
    } else {
      game->Hide(held->second.light);
    }
    shine.push_back(light.key);
  }
  return shine;
}

}  // namespace gta6d
