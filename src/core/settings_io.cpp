#include "core/settings_io.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "core/json.h"

namespace gta6d {
namespace {

constexpr char kFormat[] = "gta6-director-settings";
// 2 since 2026-12-08: N went from "freeze" (the world and the film together) to "pause" (the
// timeline alone), and "freeze" became the world's own binding, with no key by default.
constexpr int kVersion = 2;

// In a file written since Record has a key by default. Without it, no key for Record was the default of its time
// and not the person's choice. A word of its own and no new version: an older one still reads the file.
constexpr char kRecordHasKey[] = "record_has_key";

// One binding as the file gives it, read and found good.
struct Given {
  std::string id;
  Chord chords[2];
};

// The keys the file gives a binding; false when one of them cannot be read or given to it.
bool ReadBinding(const KeyBinding& binding, const json::Value& value, Given* out) {
  if (!value.is_array() || value.items().size() > 2) return false;
  out->id = binding.id;
  for (size_t slot = 0; slot < value.items().size(); ++slot) {
    const json::Value& item = value.items()[slot];
    if (!item.is_string()) return false;
    if (item.as_string().empty()) continue;
    Chord chord;
    if (!ParseChord(item.as_string(), &chord) || !CanBind(binding, chord)) return false;
    out->chords[slot] = chord;
  }
  return true;
}

// The panels' sizes as the file names them, with the least each keeps.
struct PanelField {
  const char* name;
  float PanelSizes::*size;
  float least;
};
constexpr PanelField kPanelFields[] = {
    {"outliner", &PanelSizes::left, kOutlinerLeast},
    {"properties", &PanelSizes::right, kPropertiesLeast},
    {"timeline", &PanelSizes::timeline, kTimelineLeast},
};

}  // namespace

std::string SettingsToText(const Settings& settings) {
  json::Value root = json::Value::Object();
  root.Set("format", json::Value::String(kFormat));
  root.Set("version", json::Value::Number(kVersion));
  root.Set("interface_size", json::Value::Number(settings.interface_size));
  root.Set("camera_label", json::Value::Bool(settings.camera_label));
  const char* paths = "selected";
  if (settings.path_overlays == PathOverlayMode::Always) paths = "always";
  if (settings.path_overlays == PathOverlayMode::Transparent) paths = "always-transparent";
  root.Set("path_overlays", json::Value::String(paths));
  root.Set("animations", json::Value::Bool(settings.motion));
  root.Set("accent", json::Value::String(AccentText(settings.accent)));
  root.Set("turn_follows_mouse", json::Value::Bool(settings.turn_follows_mouse));
  root.Set("hold_mission", json::Value::Bool(settings.hold_mission));
  root.Set("answer_notices", json::Value::Bool(settings.answer_notices));
  if (!settings.diagnostics_folder.empty()) root.Set("diagnostics_folder", json::Value::String(settings.diagnostics_folder));
  root.Set("open_diagnostics_after_save", json::Value::Bool(settings.open_diagnostics_after_save));
  root.Set("update_channel", json::Value::String(settings.update_channel == UpdateChannel::Beta ? "beta" : "stable"));
  root.Set("hold_people", json::Value::Bool(settings.hold_people));
  root.Set("hide_hud", json::Value::Bool(settings.hide_hud));
  root.Set("record_director", json::Value::String(settings.record_director == RecordDirector::Hide   ? "hide"
                                                  : settings.record_director == RecordDirector::Show ? "show"
                                                                                                     : "ask"));
  root.Set("ignore_while_recording", json::Value::Bool(settings.ignore_while_recording));
  {
    const RecordingBudget b = ClampBudget(settings.recording_budget);
    json::Value rb = json::Value::Object();
    const char* preset = b.preset == RecordingSize::Light      ? "light"
                         : b.preset == RecordingSize::High     ? "high"
                         : b.preset == RecordingSize::Custom   ? "custom"
                                                               : "standard";
    rb.Set("preset", json::Value::String(preset));
    rb.Set("vehicles", json::Value::Number(b.vehicles));
    rb.Set("people", json::Value::Number(b.people));
    rb.Set("bodies", json::Value::Number(b.bodies));
    rb.Set("most", json::Value::Number(b.most));
    root.Set("recording_budget", std::move(rb));
  }
  root.Set("movement_capture",
           json::Value::String(settings.movement_capture == MovementCapture::Compact ? "compact" : "lossless"));
  root.Set("retro_recording", RetroSettingsValue(settings.retro_recording));
  root.Set("workspace_caching", json::Value::Bool(settings.workspace_caching));
  root.Set("loop_workspace", json::Value::Bool(settings.loop_workspace));
  root.Set("wait_for_scene_on_play", json::Value::Bool(settings.wait_for_scene_on_play));
  root.Set("streaming_pace", json::Value::String(settings.streaming_pace == StreamingPace::Fast     ? "fast"
                                                 : settings.streaming_pace == StreamingPace::Gentle ? "gentle"
                                                                                                    : "auto"));
  root.Set("export", ExportSettingsValue(settings.video));
  root.Set("still", StillSettingsValue(settings.still));
  root.Set("flight", FlightSettingsValue(settings.flight));
  json::Value panels = json::Value::Object();
  for (const PanelField& field : kPanelFields) {
    const float size = settings.panels.*field.size;
    if (std::isfinite(size) && size > 0) panels.Set(field.name, json::Value::Number(std::round(size)));
  }
  root.Set("panels", std::move(panels));
  root.Set("shelf", ShelfValue(settings.shelf));
  const auto names = [](const std::vector<std::string>& list) {
    json::Value out = json::Value::Array();
    for (const std::string& one : list) out.Push(json::Value::String(one));
    return out;
  };
  if (settings.cast_stars_set) root.Set("cast_stars", names(settings.cast_stars));
  root.Set("place_stars", names(settings.place_stars));
  json::Value scenes = json::Value::Object();
  if (settings.scenes_project != kAllProjects) scenes.Set("project", json::Value::String(settings.scenes_project));
  scenes.Set("order", json::Value::String(settings.scenes_by_name ? "name" : "saved"));
  root.Set("scenes", std::move(scenes));
  json::Value keys = json::Value::Object();
  for (const KeyBinding& binding : settings.keys.bindings()) {
    json::Value chords = json::Value::Array();
    for (const Chord& chord : binding.chords) chords.Push(json::Value::String(ChordText(chord)));
    keys.Set(binding.id, std::move(chords));
  }
  root.Set("keys", std::move(keys));
  root.Set(kRecordHasKey, json::Value::Bool(true));
  return json::Write(root);
}

bool SettingsFromText(std::string_view text, Settings* settings, std::string* error) {
  json::Value root;
  std::string reason;
  if (!json::Parse(text, &root, &reason)) {
    *error = "settings.json cannot be read: " + reason;
    return false;
  }
  const json::Value* format = root.Find("format");
  if (!root.is_object() || !format || format->as_string() != kFormat) {
    *error = "not GTA6 Director settings";
    return false;
  }
  if (const json::Value* version = root.Find("version"); version && version->as_int(kVersion) > kVersion) {
    *error = "made by a newer GTA6 Director (format version " + std::to_string(version->as_int()) + ")";
    return false;
  }

  Settings read = *settings;
  if (const json::Value* size = root.Find("interface_size"); size && size->is_number() && std::isfinite(size->as_number())) {
    read.interface_size = std::clamp(static_cast<float>(size->as_number()), kInterfaceSizeLeast, kInterfaceSizeMost);
  }
  if (const json::Value* label = root.Find("camera_label"); label && label->is_bool()) read.camera_label = label->as_bool();
  if (const json::Value* paths = root.Find("path_overlays"); paths && paths->is_string()) {
    const auto mode = paths->as_string();
    if (mode == "selected") read.path_overlays = PathOverlayMode::Selected;
    if (mode == "always") read.path_overlays = PathOverlayMode::Always;
    if (mode == "always-transparent") read.path_overlays = PathOverlayMode::Transparent;
  }
  if (const json::Value* motion = root.Find("animations"); motion && motion->is_bool()) read.motion = motion->as_bool();
  if (const json::Value* turn = root.Find("turn_follows_mouse"); turn && turn->is_bool()) {
    read.turn_follows_mouse = turn->as_bool();
  }
  if (const json::Value* hold = root.Find("hold_mission"); hold && hold->is_bool()) read.hold_mission = hold->as_bool();
  if (const json::Value* folder = root.Find("diagnostics_folder"); folder && folder->is_string()) read.diagnostics_folder = folder->as_string();
  if (const json::Value* open_diag = root.Find("open_diagnostics_after_save"); open_diag && open_diag->is_bool()) {
    read.open_diagnostics_after_save = open_diag->as_bool();
  }
  if (const json::Value* ch = root.Find("update_channel"); ch && ch->is_string()) {
    read.update_channel = ch->as_string() == "beta" ? UpdateChannel::Beta : UpdateChannel::Stable;
  }
  if (const json::Value* answer = root.Find("answer_notices"); answer && answer->is_bool()) read.answer_notices = answer->as_bool();
  if (const json::Value* people = root.Find("hold_people"); people && people->is_bool()) read.hold_people = people->as_bool();
  if (const json::Value* hud = root.Find("hide_hud"); hud && hud->is_bool()) read.hide_hud = hud->as_bool();
  if (const json::Value* record = root.Find("record_director"); record && record->is_string()) {
    const std::string& choice = record->as_string();
    if (choice == "ask") read.record_director = RecordDirector::Ask;
    if (choice == "hide") read.record_director = RecordDirector::Hide;
    if (choice == "show") read.record_director = RecordDirector::Show;
  }
  if (const json::Value* ignore = root.Find("ignore_while_recording"); ignore && ignore->is_bool()) read.ignore_while_recording = ignore->as_bool();
  if (const json::Value* rb = root.Find("recording_budget"); rb && rb->is_object()) {
    RecordingBudget b = read.recording_budget;
    if (const json::Value* preset = rb->Find("preset"); preset && preset->is_string()) {
      const std::string& p = preset->as_string();
      if (p == "light") b = PresetBudget(RecordingSize::Light);
      else if (p == "standard") b = PresetBudget(RecordingSize::Standard);
      else if (p == "high") b = PresetBudget(RecordingSize::High);
      else if (p == "custom") b.preset = RecordingSize::Custom;
    }
    if (b.preset == RecordingSize::Custom) {
      if (const json::Value* v = rb->Find("vehicles"); v && v->is_number()) b.vehicles = v->as_int(b.vehicles);
      if (const json::Value* v = rb->Find("people"); v && v->is_number()) b.people = v->as_int(b.people);
      if (const json::Value* v = rb->Find("bodies"); v && v->is_number()) b.bodies = v->as_int(b.bodies);
      if (const json::Value* v = rb->Find("most"); v && v->is_number()) b.most = v->as_int(b.most);
    }
    read.recording_budget = ClampBudget(b);
  }
  if (const json::Value* mc = root.Find("movement_capture"); mc && mc->is_string()) {
    const std::string& m = mc->as_string();
    if (m == "lossless") read.movement_capture = MovementCapture::Lossless;
    else if (m == "compact") read.movement_capture = MovementCapture::Compact;
  }
  if (const json::Value* rr = root.Find("retro_recording")) ReadRetroSettings(*rr, &read.retro_recording);
  if (const json::Value* wc = root.Find("workspace_caching"); wc && wc->is_bool()) read.workspace_caching = wc->as_bool();
  if (const json::Value* lw = root.Find("loop_workspace"); lw && lw->is_bool()) read.loop_workspace = lw->as_bool();
  if (const json::Value* ws = root.Find("wait_for_scene_on_play"); ws && ws->is_bool()) read.wait_for_scene_on_play = ws->as_bool();
  if (const json::Value* sp = root.Find("streaming_pace"); sp && sp->is_string()) {
    const std::string& p = sp->as_string();
    if (p == "fast") read.streaming_pace = StreamingPace::Fast;
    else if (p == "gentle") read.streaming_pace = StreamingPace::Gentle;
    else read.streaming_pace = StreamingPace::Auto;
  }
  if (const json::Value* video = root.Find("export")) {
    ReadExportSettings(*video, &read.video);
    TakeUpTheBlur(*video, &read.video);
  }
  if (const json::Value* still = root.Find("still")) ReadStillSettings(*still, &read.still);
  if (const json::Value* flight = root.Find("flight")) ReadFlightSettings(*flight, &read.flight);
  if (const json::Value* panels = root.Find("panels"); panels && panels->is_object()) {
    // 0 or less gives the size back to the layout; a size is kept to the unit, between the least
    // the panel's content needs and kPanelMost.
    for (const PanelField& field : kPanelFields) {
      const json::Value* size = panels->Find(field.name);
      if (!size || !size->is_number() || !std::isfinite(size->as_number())) continue;
      const double units = std::round(size->as_number());
      read.panels.*field.size =
          units > 0 ? std::clamp(static_cast<float>(std::min(units, 1e6)), field.least, kPanelMost) : 0.0f;
    }
  }
  if (const json::Value* shelf = root.Find("shelf")) ReadShelf(*shelf, &read.shelf);
  // Starred people and places: names, each once; what is no name is passed over.
  const auto names = [](const json::Value& list) {
    std::vector<std::string> read_names;
    for (const json::Value& one : list.items()) {
      if (!one.is_string() || one.as_string().empty()) continue;
      if (std::find(read_names.begin(), read_names.end(), one.as_string()) != read_names.end()) continue;
      if (read_names.size() >= kMostStars) break;
      read_names.push_back(one.as_string());
    }
    return read_names;
  };
  if (const json::Value* stars = root.Find("cast_stars"); stars && stars->is_array()) {
    read.cast_stars = names(*stars);
    read.cast_stars_set = true;
  }
  if (const json::Value* stars = root.Find("place_stars"); stars && stars->is_array()) read.place_stars = names(*stars);
  if (const json::Value* scenes = root.Find("scenes")) {
    if (const json::Value* project = scenes->Find("project"); project && project->is_string()) read.scenes_project = project->as_string();
    if (const json::Value* order = scenes->Find("order")) read.scenes_by_name = order->as_string() == "name";
  }
  if (const json::Value* accent = root.Find("accent"); accent && accent->is_string()) {
    uint32_t rgb = 0;
    if (ParseAccent(accent->as_string(), &rgb)) read.accent = rgb;
  }
  if (const json::Value* keys = root.Find("keys"); keys && keys->is_object()) {
    // A file of version 1 (or of none) knew the pause key as "freeze": it is read as "pause".
    const json::Value* version = root.Find("version");
    const bool before_pause = !version || version->as_int(1) < 2;
    // Every binding the file gives good keys is emptied first and then given them, so that the
    // file's keys meet only each other: a key it gives twice goes to the later binding.
    std::vector<Given> given;
    for (const auto& [named, value] : keys->members()) {
      const std::string id = before_pause && named == "freeze" ? std::string("pause") : named;
      const KeyBinding* binding = read.keys.Find(id);
      Given one;
      if (!binding || !ReadBinding(*binding, value, &one)) continue;
      if (id == "record" && one.chords[0].key == 0 && one.chords[1].key == 0 && !root.Find(kRecordHasKey)) continue;
      given.push_back(one);
    }
    for (const Given& one : given) {
      read.keys.Clear(one.id, 0);
      read.keys.Clear(one.id, 1);
    }
    for (const Given& one : given) {
      for (int slot = 0; slot < 2; ++slot) {
        if (one.chords[slot].key != 0) read.keys.Set(one.id, slot, one.chords[slot]);
      }
    }
  }
  *settings = std::move(read);
  return true;
}

float EditorScale(float base, float interface_size) {
  constexpr float kStep = 0.01f;
  constexpr float kLeast = 0.6f;
  constexpr float kMost = 2.5f;
  const float size = std::isfinite(interface_size) ? std::clamp(interface_size, kInterfaceSizeLeast, kInterfaceSizeMost) : 1.0f;
  const float scale = std::round(base * size / kStep) * kStep;
  if (!std::isfinite(scale)) return 1.0f;
  return std::clamp(scale, kLeast, kMost);
}

float EditorScaleFor(unsigned dpi, float interface_size, float width, float height) {
  return std::min(EditorScale(DpiScale(dpi), interface_size), RoomScale(width, height));
}

bool InterfaceSizeFromText(std::string_view text, float* size) {
  const auto blank = [](char c) { return c == ' ' || c == '\t'; };
  while (!text.empty() && blank(text.front())) text.remove_prefix(1);
  while (!text.empty() && blank(text.back())) text.remove_suffix(1);
  if (!text.empty() && text.back() == '%') text.remove_suffix(1);
  while (!text.empty() && blank(text.back())) text.remove_suffix(1);
  // Digits with at most one point among them: nothing else is a percentage.
  double percent = 0;
  double place = 0;   // 0 before the point, then the worth of the next digit
  bool any = false;
  for (const char c : text) {
    if (c == '.' && place == 0) {
      place = 0.1;
    } else if (c >= '0' && c <= '9') {
      any = true;
      if (place == 0) {
        percent = std::min(1e6, percent * 10 + (c - '0'));
      } else {
        percent += (c - '0') * place;
        place *= 0.1;
      }
    } else {
      return false;
    }
  }
  if (!any) return false;
  *size = std::clamp(static_cast<float>(std::round(percent) / 100.0), kInterfaceSizeLeast, kInterfaceSizeMost);
  return true;
}

std::string InterfaceSizeText(float size) {
  return std::to_string(static_cast<int>(std::lround(static_cast<double>(size) * 100.0)));
}

}  // namespace gta6d
