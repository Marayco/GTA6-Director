#include "core/overlays.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/film.h"
#include "core/film_io.h"
#include "core/trim.h"

namespace gta6d {
namespace {

using json::Value;

constexpr const char* kShelfFormat = "gta6d-overlays";

const ReadyOverlay* ReadyOf(OverlayKind kind, std::string_view id) {
  for (const ReadyOverlay& ready : ReadyOverlays(kind)) {
    if (id == ready.id) return &ready;
  }
  return nullptr;
}

double Into(const Overlay& overlay, double frame) { return overlay.skip + (frame - overlay.first); }

bool Runs(const Overlay& overlay, double frame) {
  return frame >= overlay.first && frame < static_cast<double>(overlay.first) + overlay.length;
}

// Neither end cut any more: it is a whole one again.
void Mend(Overlay* overlay) {
  if (overlay->skip == 0 && overlay->whole == overlay->length) overlay->whole = 0;
}

float Number(const Value& object, std::string_view key, float fallback) {
  const Value* value = object.Find(key);
  if (!value || !value->is_number()) return fallback;
  const float number = static_cast<float>(value->as_number());
  return std::isfinite(number) ? number : fallback;
}
int Frames(const Value& object, std::string_view key, int fallback) {
  const Value* value = object.Find(key);
  return value ? std::clamp(value->as_int(fallback), 0, kMostFilmFrames) : fallback;
}
bool Flag(const Value& object, std::string_view key) {
  const Value* value = object.Find(key);
  return value && value->as_bool(false);
}
std::string Text(const Value& object, std::string_view key) {
  const Value* value = object.Find(key);
  return value ? value->as_string() : std::string();
}

void PutLook(const OverlayLook& look, Value* out) {
  const OverlayKindInfo& info = OverlayInfo(look.kind);
  out->Set("kind", Value::String(info.id));
  out->Set("blend", Value::String(OverlayBlendId(look.blend)));
  out->Set("speed", Value::Number(look.speed));
  Value values = Value::Object();
  for (int i = 0; i < info.values; ++i) values.Set(info.value[i].id, Value::Number(look.value[i]));
  out->Set("values", std::move(values));
  for (int c = 0; c < 2; ++c) {
    if (!info.colour_label[c]) continue;
    Value colour = Value::Array();
    for (const float part : look.colour[c]) colour.Push(Value::Number(part));
    out->Set(c ? "colour2" : "colour", std::move(colour));
  }
}

// False for a kind this director does not know. What is missing, or no number, is as the kind begins.
bool ReadLook(const Value& object, OverlayLook* look) {
  OverlayKind kind = OverlayKind::FilmBurn;
  if (!object.is_object() || !OverlayKindFromId(Text(object, "kind").c_str(), kind)) return false;
  *look = StartOverlayLook(kind);
  OverlayBlendFromId(Text(object, "blend").c_str(), look->blend);
  look->speed = Number(object, "speed", look->speed);
  const OverlayKindInfo& info = OverlayInfo(kind);
  if (const Value* values = object.Find("values"); values && values->is_object()) {
    for (int i = 0; i < info.values; ++i) look->value[i] = Number(*values, info.value[i].id, look->value[i]);
  }
  for (int c = 0; c < 2; ++c) {
    const Value* colour = object.Find(c ? "colour2" : "colour");
    if (!colour || colour->items().size() != 3) continue;
    for (int i = 0; i < 3; ++i) look->colour[c][i] = static_cast<float>(colour->items()[i].as_number(look->colour[c][i]));
  }
  ClampOverlayLook(*look);
  return true;
}

std::string Trimmed(std::string_view text) {
  const auto blank = [](char c) { return static_cast<unsigned char>(c) <= ' '; };
  while (!text.empty() && blank(text.front())) text.remove_prefix(1);
  while (!text.empty() && blank(text.back())) text.remove_suffix(1);
  size_t end = std::min<size_t>(text.size(), 60);
  while (end < text.size() && end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;   // no half a letter
  return std::string(text.substr(0, end));
}

}  // namespace

Overlay* OverlayOf(Shot* shot, int id) {
  for (Overlay& overlay : shot->overlays) {
    if (overlay.id == id) return &overlay;
  }
  return nullptr;
}
const Overlay* OverlayOf(const Shot& shot, int id) { return OverlayOf(const_cast<Shot*>(&shot), id); }

std::string OverlayTitle(const Overlay& overlay) {
  if (overlay.ready_own && !overlay.ready.empty()) return overlay.ready;
  if (const ReadyOverlay* ready = ReadyOf(overlay.look.kind, overlay.ready)) return ready->label;
  return OverlayInfo(overlay.look.kind).label;
}

int NextVariation(int variation) { return static_cast<int>((static_cast<uint32_t>(variation) * 25173u + 13849u) & 0xFFFFu); }

Overlay NewOverlay(const Shot& shot, int fps, const OverlayLook& look, float seconds, int first) {
  Overlay overlay;
  overlay.look = look;
  ClampOverlayLook(overlay.look);
  overlay.first = std::clamp(first, 0, std::max(0, shot.length - 1));
  const int room = std::max(1, shot.length - overlay.first);
  overlay.to_end = !(seconds > 0);
  overlay.length = overlay.to_end ? room : std::clamp(static_cast<int>(std::lround(seconds * static_cast<float>(fps))), 1, room);
  // Those that are there all at once, and go so; the others come and go by themselves, or are part of the picture.
  if (look.kind == OverlayKind::LightLeak || look.kind == OverlayKind::Waves) {
    const int fade = std::min(static_cast<int>(std::lround(0.5f * static_cast<float>(fps))), overlay.length / 3);
    SetOverlayFades(&overlay, fade, overlay.to_end ? 0 : fade);
  }
  // Two of one look are not the same picture.
  const auto taken = [&](const Overlay& other) { return other.variation == overlay.variation; };
  do {
    overlay.variation = NextVariation(overlay.variation);
  } while (shot.overlays.size() < kMostOverlays && std::any_of(shot.overlays.begin(), shot.overlays.end(), taken));
  return overlay;
}

int AddOverlay(Shot* shot, Overlay overlay) {
  if (shot->overlays.size() >= kMostOverlays) return 0;
  int id = 1;
  while (OverlayOf(shot, id)) ++id;
  overlay.id = id;
  shot->overlays.push_back(std::move(overlay));
  return id;
}

bool RemoveOverlay(Shot* shot, int id) {
  const auto gone = std::remove_if(shot->overlays.begin(), shot->overlays.end(), [&](const Overlay& one) { return one.id == id; });
  if (gone == shot->overlays.end()) return false;
  shot->overlays.erase(gone, shot->overlays.end());
  return true;
}

bool RaiseOverlay(Shot* shot, int id, int by) {
  std::vector<Overlay>& list = shot->overlays;
  int at = -1;
  for (size_t i = 0; i < list.size(); ++i) {
    if (list[i].id == id) at = static_cast<int>(i);
  }
  if (at < 0 || by == 0) return false;
  // Past the next one it shares a frame with; the others do not lie over or under it.
  const int step = by > 0 ? 1 : -1;
  for (int to = at + step; to >= 0 && to < static_cast<int>(list.size()); to += step) {
    if (list[to].first >= list[at].first + list[at].length || list[at].first >= list[to].first + list[to].length) continue;
    Overlay moved = std::move(list[at]);
    list.erase(list.begin() + at);
    list.insert(list.begin() + to, std::move(moved));
    return true;
  }
  return false;
}

void MoveOverlay(Overlay* overlay, int first) {
  const int by = std::max(0, first) - overlay->first;
  if (by == 0) return;
  overlay->first += by;
  for (LookKey& key : overlay->amount_keys) key.frame += by;
  // What is before the film's first frame is cut there.
  if (!overlay->amount_keys.empty() && overlay->amount_keys.front().frame < 0) {
    TrimValueKeys(&overlay->amount_keys, 0, std::max(1, overlay->amount_keys.back().frame + 1));
  }
}

void SetOverlaySpan(Overlay* overlay, int first, int end) {
  first = std::max(0, first);
  end = std::max(first + 1, end);
  if (overlay->whole > 0) {
    overlay->skip += first - overlay->first;
    if (overlay->skip < 0) {   // further out than it ever began: its run is longer
      overlay->whole -= overlay->skip;
      overlay->skip = 0;
    }
    overlay->whole = std::max(overlay->whole, overlay->skip + (end - first));
  }
  overlay->first = first;
  overlay->length = end - first;
  Mend(overlay);
  SetOverlayFades(overlay, overlay->fade_in, overlay->fade_out);
}

void SetOverlayFades(Overlay* overlay, int in, int out) {
  const int run = OverlayRun(*overlay);
  const bool in_first = in != overlay->fade_in || out == overlay->fade_out;   // the one that is being changed gives way
  in = std::clamp(in, 0, run);
  out = std::clamp(out, 0, run);
  if (in + out > run) (in_first ? in : out) = run - (in_first ? out : in);
  overlay->fade_in = in;
  overlay->fade_out = out;
}

int SplitOverlay(Shot* shot, int id, int frame) {
  Overlay* one = OverlayOf(shot, id);
  if (!one || frame <= one->first || frame >= one->first + one->length || shot->overlays.size() >= kMostOverlays) return 0;
  Overlay rest = *one;
  const int cut = frame - one->first;
  one->whole = rest.whole = OverlayRun(*one);
  one->length = cut;
  one->to_end = false;
  rest.first = frame;
  rest.length -= cut;
  rest.skip += cut;
  rest.id = 1;
  while (OverlayOf(shot, rest.id)) ++rest.id;
  const int made = rest.id;
  shot->overlays.insert(shot->overlays.begin() + (one - shot->overlays.data()) + 1, std::move(rest));
  return made;
}

bool RemoveOverlayKey(Overlay* overlay, int frame) {
  const float held = OverlayAmountAt(*overlay, frame);
  if (!RemoveLookKey(&overlay->amount_keys, frame)) return false;
  if (overlay->amount_keys.empty()) overlay->amount = held;
  return true;
}

bool OverlaysToTheEnd(Shot* shot) {
  bool changed = false;
  for (Overlay& overlay : shot->overlays) {
    if (!overlay.to_end) continue;
    const int end = std::max(overlay.first + 1, shot->length);
    if (overlay.first + overlay.length == end) continue;
    // Its run ends where the film does, cut at the front or not.
    if (overlay.whole > 0) overlay.whole = overlay.skip + (end - overlay.first);
    SetOverlaySpan(&overlay, overlay.first, end);
    changed = true;
  }
  return changed;
}

void TrimOverlays(Shot* shot, int first, int end) {
  std::vector<Overlay> kept;
  for (Overlay& overlay : shot->overlays) {
    const int from = std::max(first, overlay.first), to = std::min(end, overlay.first + overlay.length);
    if (from >= to) continue;
    if (from != overlay.first || (to != overlay.first + overlay.length && !overlay.to_end)) overlay.whole = OverlayRun(overlay);
    overlay.skip += from - overlay.first;
    overlay.first = from - first;
    overlay.length = to - from;
    if (overlay.to_end && overlay.whole > 0) overlay.whole = overlay.skip + overlay.length;
    TrimValueKeys(&overlay.amount_keys, first, end);
    kept.push_back(std::move(overlay));
  }
  shot->overlays = std::move(kept);
}

int OverlayRun(const Overlay& overlay) { return overlay.whole > 0 ? overlay.whole : overlay.length; }

float OverlayAmountAt(const Overlay& overlay, double frame) {
  float amount = overlay.amount;
  SampleLookCurve(overlay.amount_keys, frame, &amount);
  return std::clamp(amount, 0.0f, 100.0f);
}

float OverlayStrengthAt(const Overlay& overlay, double frame) {
  if (!Runs(overlay, frame)) return 0;
  // From the middle of a frame, so that a fade is as long coming as going.
  const double into = Into(overlay, frame) + 0.5, left = OverlayRun(overlay) - into;
  double shows = OverlayAmountAt(overlay, frame) / 100.0;
  if (overlay.fade_in > 0) shows *= std::clamp(into / overlay.fade_in, 0.0, 1.0);
  if (overlay.fade_out > 0) shows *= std::clamp(left / overlay.fade_out, 0.0, 1.0);
  return static_cast<float>(shows);
}

std::vector<int> OverlaysWaiting(const Shot& shot, double frame) {
  std::vector<int> waiting;
  int below = 0;
  for (const Overlay& overlay : shot.overlays) {
    if (OverlayStrengthAt(overlay, frame) > 0 && ++below > kOverlaysAtOnce) waiting.push_back(overlay.id);
  }
  return waiting;
}

std::vector<int> OverlayRows(const Shot& shot) {
  const size_t n = shot.overlays.size();
  std::vector<int> rows;
  rows.reserve(n);
  std::vector<uint8_t> taken(n + 1, 0);
  for (size_t i = 0; i < n; ++i) {
    const Overlay& one = shot.overlays[i];
    std::fill_n(taken.data(), i + 1, uint8_t{0});
    for (size_t j = 0; j < i; ++j) {
      const Overlay& other = shot.overlays[j];
      if (one.first < other.first + other.length && other.first < one.first + one.length) taken[static_cast<size_t>(rows[j])] = 1;
    }
    int row = 0;
    while (taken[static_cast<size_t>(row)]) ++row;
    rows.push_back(row);
  }
  return rows;
}

OverlayLayers OverlayLayersAt(const Shot& shot, double frame, int fps, float dark) {
  OverlayLayers out;
  for (const Overlay& overlay : shot.overlays) {
    const float strength = OverlayStrengthAt(overlay, frame);
    if (strength <= 0) continue;
    if (out.count == kOverlaysAtOnce) break;
    const double into = Into(overlay, frame);
    OverlayLook look = overlay.look;
    ClampOverlayLook(look);   // how often the shader goes round depends on some of them
    float* f = out.layer[out.count++];
    f[0] = static_cast<float>(static_cast<int>(look.kind));
    f[1] = strength;
    f[2] = static_cast<float>(into / std::max(1, fps) * look.speed);
    // 1 on its last frame. All that moves in ink is that it grows, which is then as fast as is asked for.
    const double pace = look.kind == OverlayKind::Ink ? look.speed : 1.0;
    f[3] = static_cast<float>(std::clamp(into * pace / std::max(1, OverlayRun(overlay) - 1), 0.0, 1.0));
    f[4] = static_cast<float>(overlay.variation & 0xFFFF);
    f[5] = static_cast<float>(static_cast<int>(look.blend));
    f[6] = static_cast<float>((overlay.mirror_x ? 1 : 0) | (overlay.mirror_y ? 2 : 0));
    f[7] = std::clamp(dark, 0.0f, 1.0f);
    std::copy(std::begin(look.value), std::end(look.value), f + 8);
    std::copy(std::begin(look.colour[0]), std::end(look.colour[0]), f + 16);
    std::copy(std::begin(look.colour[1]), std::end(look.colour[1]), f + 20);
  }
  return out;
}

json::Value OverlayToJson(const Overlay& overlay) {
  Value out = Value::Object();
  out.Set("id", Value::Number(overlay.id));
  PutLook(overlay.look, &out);
  if (!overlay.ready.empty()) out.Set(overlay.ready_own ? "own" : "ready", Value::String(overlay.ready));
  out.Set("first", Value::Number(overlay.first));
  out.Set("length", Value::Number(overlay.length));
  if (overlay.to_end) out.Set("to_end", Value::Bool(true));
  if (overlay.whole > 0) {
    out.Set("skip", Value::Number(overlay.skip));
    out.Set("whole", Value::Number(overlay.whole));
  }
  if (overlay.fade_in > 0) out.Set("fade_in", Value::Number(overlay.fade_in));
  if (overlay.fade_out > 0) out.Set("fade_out", Value::Number(overlay.fade_out));
  out.Set("amount", Value::Number(overlay.amount));
  if (overlay.mirror_x) out.Set("mirror_x", Value::Bool(true));
  if (overlay.mirror_y) out.Set("mirror_y", Value::Bool(true));
  out.Set("variation", Value::Number(overlay.variation));
  return out;
}

bool OverlayFromJson(const json::Value& value, Overlay* overlay) {
  Overlay read;
  if (!ReadLook(value, &read.look)) return false;
  read.id = value.Find("id") ? value.Find("id")->as_int(0) : 0;
  read.ready_own = value.Find("own") != nullptr;
  read.ready = Trimmed(Text(value, read.ready_own ? "own" : "ready"));
  read.first = Frames(value, "first", 0);
  read.length = std::max(1, Frames(value, "length", 24));
  read.to_end = Flag(value, "to_end");
  read.whole = Frames(value, "whole", 0);
  read.skip = read.whole > 0 ? Frames(value, "skip", 0) : 0;
  if (read.whole < read.skip + read.length) read.skip = read.whole = 0;   // no cut of anything
  read.amount = std::clamp(Number(value, "amount", 100.0f), 0.0f, 100.0f);
  read.mirror_x = Flag(value, "mirror_x");
  read.mirror_y = Flag(value, "mirror_y");
  read.variation = Frames(value, "variation", 0) & 0xFFFF;
  read.fade_in = Frames(value, "fade_in", 0);
  read.fade_out = Frames(value, "fade_out", 0);
  SetOverlayFades(&read, read.fade_in, read.fade_out);
  *overlay = std::move(read);
  return true;
}

const OwnOverlay* FindOwnOverlay(const std::vector<OwnOverlay>& own, std::string_view name) {
  const std::string wanted = Trimmed(name);
  for (const OwnOverlay& one : own) {
    if (!wanted.empty() && one.name == wanted) return &one;
  }
  return nullptr;
}

bool KeepOwnOverlay(std::vector<OwnOverlay>* own, OwnOverlay one) {
  one.name = Trimmed(one.name);
  if (one.name.empty()) return false;
  ClampOverlayLook(one.look);
  if (!(one.seconds > 0) || !std::isfinite(one.seconds)) one.seconds = 0;
  if (const OwnOverlay* there = FindOwnOverlay(*own, one.name)) {
    (*own)[static_cast<size_t>(there - own->data())] = std::move(one);
    return true;
  }
  if (own->size() >= kMostOwnOverlays) return false;
  own->push_back(std::move(one));
  return true;
}

std::string OwnOverlaysToText(const std::vector<OwnOverlay>& own) {
  Value root = Value::Object();
  root.Set("format", Value::String(kShelfFormat));
  Value list = Value::Array();
  for (const OwnOverlay& one : own) {
    Value entry = Value::Object();
    entry.Set("name", Value::String(one.name));
    PutLook(one.look, &entry);
    entry.Set("seconds", Value::Number(one.seconds));
    list.Push(std::move(entry));
  }
  root.Set("overlays", std::move(list));
  return json::Write(root);
}

bool OwnOverlaysFromText(std::string_view text, std::vector<OwnOverlay>* own) {
  Value root;
  if (!json::Parse(text, &root, nullptr) || Text(root, "format") != kShelfFormat) return false;
  own->clear();
  if (const Value* list = root.Find("overlays")) {
    for (const Value& entry : list->items()) {
      OwnOverlay one;
      if (!ReadLook(entry, &one.look)) continue;
      one.name = Text(entry, "name");
      one.seconds = Number(entry, "seconds", 0);
      if (!FindOwnOverlay(*own, one.name)) KeepOwnOverlay(own, std::move(one));
    }
  }
  return true;
}

OverlayLook ReadyLookOf(const Overlay& overlay, const std::vector<OwnOverlay>& own) {
  if (overlay.ready_own) {
    if (const OwnOverlay* one = FindOwnOverlay(own, overlay.ready); one && one->look.kind == overlay.look.kind) return one->look;
  } else if (const ReadyOverlay* ready = ReadyOf(overlay.look.kind, overlay.ready)) {
    return ready->look;
  }
  return ReadyOverlays(overlay.look.kind).first->look;
}

}  // namespace gta6d
