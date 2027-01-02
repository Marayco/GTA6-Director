#pragma once

#include "core/gamepad.h"

namespace gta6d {

// USB, simple Bluetooth (sometimes padded by Windows), and extended Bluetooth.
inline bool DecodeDualSense(const uint8_t* bytes, size_t size, PadState* out) {
  if (!bytes || !size || !out) return false;
  const bool simple = bytes[0] == 1 && (size == 10 || size == 78);
  const bool extended = bytes[0] == 0x31 && size == 78;
  if (!simple && !extended && !(bytes[0] == 1 && size == 64)) return false;
  const auto* data = bytes + (extended ? 2 : 1);
  const auto* buttons = data + (simple ? 4 : 7);
  const auto* triggers = data + (simple ? 7 : 4);
  constexpr uint16_t hats[] = {kPadUp, kPadUp | kPadRight, kPadRight, kPadRight | kPadDown,
                               kPadDown, kPadDown | kPadLeft, kPadLeft, kPadLeft | kPadUp, 0};
  const unsigned hat = buttons[0] & 15;
  if (hat > 8) return false;
  PadState pad;
  const auto axis = [](int v) { return (v - 128) / (v < 128 ? 128.0f : 127.0f); };
  pad.left_x = axis(data[0]);
  pad.left_y = -axis(data[1]);
  pad.right_x = axis(data[2]);
  pad.right_y = -axis(data[3]);
  pad.left_trigger = triggers[0] / 255.0f;
  pad.right_trigger = triggers[1] / 255.0f;
  pad.buttons = hats[hat];
  if (buttons[0] & 0x10) pad.buttons |= kPadX;
  if (buttons[0] & 0x20) pad.buttons |= kPadA;
  if (buttons[0] & 0x40) pad.buttons |= kPadB;
  if (buttons[0] & 0x80) pad.buttons |= kPadY;
  if (buttons[1] & 1) pad.buttons |= kPadLeftBumper;
  if (buttons[1] & 2) pad.buttons |= kPadRightBumper;
  if (buttons[1] & 0x40) pad.buttons |= kPadLeftStick;
  if (buttons[1] & 0x80) pad.buttons |= kPadRightStick;
  *out = pad;
  return true;
}

}  // namespace gta6d
