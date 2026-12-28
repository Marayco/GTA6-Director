#include "core/studio_light.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "core/light_preset.h"
#include "core/own_light.h"

namespace gta6d {

bool IsStudioLight(const Item& light) {
  return light.kind == ItemKind::Light && light.light == LightKind::Own &&
         (light.light_shape != LightShape::Point || light.light_preset != LightPreset::None);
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
  out.preset = light.light_preset;
  out.soft = light.light_shape == LightShape::Soft;
  for (int i = 0; i < 3; ++i) out.position[i] = aim.position[i];
  DirectionOf(aim.yaw, aim.pitch, out.forward);
  out.across[0] = std::cos(aim.yaw);
  out.across[1] = 0;
  out.across[2] = -std::sin(aim.yaw);
  if (light.light_roll != 0) {   // towards the sheet's own up, which is square to both
    const float up[3] = {out.across[1] * out.forward[2] - out.across[2] * out.forward[1],
                         out.across[2] * out.forward[0] - out.across[0] * out.forward[2],
                         out.across[0] * out.forward[1] - out.across[1] * out.forward[0]};
    const float c = std::cos(light.light_roll / 57.2957795f), s = std::sin(light.light_roll / 57.2957795f);
    for (int i = 0; i < 3; ++i) out.across[i] = out.across[i] * c + up[i] * s;
  }
  if (light.light_shape != LightShape::Point) {
    out.outer = std::clamp(light.light_cone, kConeLeast, kConeMost) / 57.2957795f;
    out.inner = out.outer * (1.0f - std::clamp(light.light_edge, 0.0f, 1.0f));
  }
  out.width = std::clamp(light.light_width, kSheetLeast, kSheetMost);
  out.height = std::clamp(light.light_height, kSheetLeast, kSheetMost);
  const uint32_t colour = LightColourAt(light, time);
  for (int i = 0; i < 3; ++i) out.colour[i] = static_cast<float>((colour >> (16 - 8 * i)) & 0xFF) / 255.0f;
  out.reach = std::min(LightReachAt(light, time), kStudioReachMost);
  out.bright = std::clamp(LightBrightAt(light, time), 0.0f, 1.0f);
  out.shadows = light.light_shadows;
  out.mode = light.light_mode;
  return out;
}

bool StudioRig::ReadPresets(StudioGame* game) {
  presets_.clear();
  const int count = std::min(game->Presets(), 64);
  std::map<int, StudioPreset> read;
  std::set<int> named;
  for (int i = 0; i < count; ++i) {
    StudioPreset preset;
    if (game->ReadPreset(i, &preset)) read[i] = preset;
  }
  const auto good = [](const StudioPreset& preset) { return std::isfinite(preset.most) && preset.most > 0; };
  for (int p = 0; p < kLightPresets; ++p) {
    const LightPresetInfo& info = LightPresetAt(p);
    for (const auto& [index, preset] : read) {
      if (preset.title != info.title || presets_.count(info.preset)) continue;
      named.insert(index);
      if (good(preset)) presets_[info.preset] = {index, preset};
    }
  }
  // Those with a name that is not known: the place they have in the photo mode's own order, unless another one has it.
  for (int p = 0; p < kLightPresets; ++p) {
    const LightPreset kind = LightPresetAt(p).preset;
    const auto at = read.find(p);
    if (!presets_.count(kind) && at != read.end() && !named.count(p) && good(at->second)) presets_[kind] = {p, at->second};
  }
  return presets_.count(LightPreset::Stage) && presets_.count(LightPreset::Softbox);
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
  if (switched_) {
    // Not owed when they were on and are not any more: the game switched them off itself, and the next ones are its own.
    if (seen_ || game->Faulted() || game->On()) game->SwitchOff();
    else owed_ = true;
  }
  Forget();
  lost_ = 0;
}

bool StudioRig::Settle(StudioGame* game) {
  if (!owed_ || !game->On()) return false;
  game->SwitchOff();
  owed_ = false;
  return true;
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
  for_player_ = switched_ = seen_ = begun_ = false;
  presets_.clear();
  state_ = State::Off;
  why_.clear();
  since_ = idle_ = waited_ = 0;
  calm_ = 0;
}

bool StudioRig::HoldsTheRest() const {
  const double at = std::fmod(waited_, kHoldsAgain);
  return at >= kHoldsFrom && at < kHoldsUntil;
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
    waited_ = 0;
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
      // Those still owed are ours, whether they have come by now or not. Otherwise, on already, someone else has them (the
      // game's own photo mode): used as they are, and left on afterwards.
      if (owed_) {
        owed_ = false;
        switched_ = true;
      } else if (!game->On()) {
        if (!game->Quiet()) {
          waited_ += passed;
          return shine;
        }
        game->SwitchOn();
        switched_ = true;
      }
      waited_ = 0;
      state_ = State::Coming;
      since_ = 0;
      calm_ = 0;
      return shine;
    case State::Coming:
      if (!game->On()) {
        calm_ = 0;
        if (!switched_) {   // whoever had them on has switched them off
          state_ = State::Off;
          since_ = 0;
          return shine;
        }
        if (since_ >= kComesWithin) Refuse(game, "The game did not switch its studio lights on");
        return shine;
      }
      seen_ = true;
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
    if (static_cast<int>(keys.size()) < kMostStudioLights && Has(light.Kind())) keys.insert(light.key);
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
    const LightPreset kind = light.Kind();
    const Found& preset = presets_.at(kind);
    auto held = held_.find(light.key);
    if (held == held_.end()) {
      const int added = game->Add();
      if (added < 0) continue;
      held = held_.emplace(light.key, Held{added, kind, light.shadows}).first;
      if (!game->Begin(added, preset.index)) {
        game->Remove(added);
        held_.erase(held);
        continue;
      }
    } else if (held->second.kind != kind || (light.preset != LightPreset::None && light.shadows && !held->second.shadows)) {
      // Another preset, or the shadows it has of itself again.
      if (!game->Begin(held->second.light, preset.index)) continue;
      held->second.kind = kind;
    }
    held->second.shadows = light.shadows;
    if (light.on) {
      game->Put(held->second.light, light, preset.preset);
    } else {
      game->Hide(held->second.light);
    }
    shine.push_back(light.key);
  }
  return shine;
}

}  // namespace gta6d
