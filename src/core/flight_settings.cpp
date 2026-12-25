#include "core/flight_settings.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace gta6d {
namespace {

void ReadNumber(const json::Value& from, const char* name, float least, float most, float* out) {
  const json::Value* value = from.Find(name);
  if (!value || !value->is_number() || !std::isfinite(value->as_number())) return;
  *out = static_cast<float>(std::clamp(value->as_number(), static_cast<double>(least), static_cast<double>(most)));
}

void ReadSwitch(const json::Value& from, const char* name, bool* out) {
  const json::Value* value = from.Find(name);
  if (value && value->is_bool()) *out = value->as_bool();
}

}  // namespace

json::Value FlightSettingsValue(const FlightSettings& settings) {
  json::Value pad = json::Value::Object();
  pad.Set("on", json::Value::Bool(settings.pad.on));
  pad.Set("layout", json::Value::String(settings.pad.layout == PadLayout::Drone ? "drone" : "standard"));
  pad.Set("dead_zone", json::Value::Number(settings.pad.dead_zone));
  pad.Set("response", json::Value::Number(settings.pad.response));
  pad.Set("look_speed", json::Value::Number(settings.pad.look_speed));
  pad.Set("invert_look", json::Value::Bool(settings.pad.invert_look));
  json::Value value = json::Value::Object();
  value.Set("speed", json::Value::Number(settings.speed));
  value.Set("mouse", json::Value::Number(settings.mouse));
  value.Set("invert_mouse", json::Value::Bool(settings.invert_mouse));
  value.Set("gentle", json::Value::Bool(settings.gentle));
  value.Set("controller", std::move(pad));
  return value;
}

void ReadFlightSettings(const json::Value& value, FlightSettings* settings) {
  if (!value.is_object()) return;
  ReadNumber(value, "speed", kFlySpeedLeast, kFlySpeedMost, &settings->speed);
  ReadNumber(value, "mouse", kMouseLeast, kMouseMost, &settings->mouse);
  ReadSwitch(value, "invert_mouse", &settings->invert_mouse);
  ReadSwitch(value, "gentle", &settings->gentle);
  const json::Value* pad = value.Find("controller");
  if (!pad || !pad->is_object()) return;
  ReadSwitch(*pad, "on", &settings->pad.on);
  if (const json::Value* layout = pad->Find("layout"); layout && layout->is_string()) {
    if (layout->as_string() == "standard") settings->pad.layout = PadLayout::Standard;
    if (layout->as_string() == "drone") settings->pad.layout = PadLayout::Drone;
  }
  ReadNumber(*pad, "dead_zone", 0.0f, kPadDeadZoneMost, &settings->pad.dead_zone);
  ReadNumber(*pad, "response", 1.0f, kPadResponseMost, &settings->pad.response);
  ReadNumber(*pad, "look_speed", kPadLookLeast, kPadLookMost, &settings->pad.look_speed);
  ReadSwitch(*pad, "invert_look", &settings->pad.invert_look);
}

}  // namespace gta6d
