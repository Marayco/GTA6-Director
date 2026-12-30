// The timeline's stretch of time (zoomed and moved along), and its graph: the curves between the keys of whatever has any
// (core/graph_track.h), with the keys to drag and each key's handles to bend the curve by.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>

#include "core/graph_track.h"
#include "core/timecode.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"
#include "ui/ui_style.h"

namespace gta6d::ui {
namespace {

constexpr double kFewestFrames = 8;   // the closest the timeline is looked at
const char* const kEaseActions[kKeyEaseCount] = {"graph-smooth", "graph-ease", "graph-in", "graph-out", "graph-linear", "graph-hold"};
const char* const kEaseLabels[kKeyEaseCount] = {"Smooth", "Ease", "In", "Out", "Linear", "Hold"};
const char* const kEaseTitles[kKeyEaseCount] = {
    "Smooth: through the picked keys at speed, never past them", "Ease: slows to rest on the picked keys, and leaves them from rest",
    "Ease in: slows to rest on the picked keys, leaves them at speed", "Ease out: comes to the picked keys at speed, leaves them from rest",
    "Linear: straight to the picked keys and straight on", "Hold: stays until the next key, then cuts to it"};

ImVec2 Min(const Rect& r) { return ImVec2(r.x, r.y); }
ImVec2 Max(const Rect& r) { return ImVec2(r.right(), r.bottom()); }

bool In(const std::vector<int>& frames, int frame) { return std::binary_search(frames.begin(), frames.end(), frame); }

void SortUnique(std::vector<int>* frames) {
  std::sort(frames->begin(), frames->end());
  frames->erase(std::unique(frames->begin(), frames->end()), frames->end());
}

// 1, 2 or 5 times a power of ten: the first that keeps the lines of a graph `least` apart.
double NiceStep(double least) {
  const double ten = std::pow(10.0, std::floor(std::log10(std::max(least, 1e-9))));
  for (const double times : {1.0, 2.0, 5.0}) {
    if (ten * times >= least) return ten * times;
  }
  return ten * 10.0;
}

// The keys a graph shows, as the timeline has them.
int KeysOf(const GraphTrack& track) {
  switch (track.kind) {
    case GraphKind::Camera: return TrackKeyList(track.item);
    case GraphKind::Look: return LookKeyList(static_cast<LookChannel>(track.value));
    case GraphKind::Light: return LightKeyList(track.item, static_cast<LightValue>(track.value));
    case GraphKind::Pose: return PoseKeyList(track.item);
    case GraphKind::Overlay: return OverlayKeyList(track.item);
    case GraphKind::Speed: return SpeedKeyList();
  }
  return 0;
}

}  // namespace

// --- the stretch of time shown -------------------------------------------------------------------

void DirectorUi::ShowTime(double from, double to) {
  const double whole = std::max(1, doc_->shot().length - 1);
  double wide = std::clamp(to - from, std::min(kFewestFrames, whole), whole);
  from = std::clamp(from, 0.0, whole - wide);
  time_from_ = wide >= whole ? 0.0 : from;
  time_to_ = wide >= whole ? 0.0 : from + wide;
}

void DirectorUi::ZoomTime(double around, double by) {
  const double whole = std::max(1, doc_->shot().length - 1);
  const double from = TimeZoomed() ? time_from_ : 0.0, to = TimeZoomed() ? time_to_ : whole;
  const double wide = std::clamp((to - from) * by, std::min(kFewestFrames, whole), whole);
  const double share = std::clamp((around - from) / std::max(1e-6, to - from), 0.0, 1.0);
  ShowTime(around - wide * share, around - wide * share + wide);
}

void DirectorUi::FitTime() {
  if (graph_open_) {
    const std::vector<GraphKey> keys = GraphKeys(doc_->shot(), graph_track_, doc_->film().fps);
    if (keys.size() > 1) {
      const double first = keys.front().frame, last = keys.back().frame;
      const double room = std::max(1.0, (last - first) * 0.06);
      const double from = time_from_, to = time_to_;
      ShowTime(first - room, last + room);
      if (time_from_ != from || time_to_ != to) return;   // fitted already: the whole film then
    }
  }
  time_from_ = time_to_ = 0;
}

// The wheel over the timeline, and what is shown kept with the playhead. Where the film's first frame is and how wide it is
// drawn over follow from it: with `lane_x` and `lane_w` as they come out every lane is drawn and read as it always was.
void DirectorUi::TimeWindow(const Rect& lanes, float ruler, float length, float* lane_x, float* lane_w) {
  if (time_serial_ != doc_->serial() || time_shot_ != doc_->shot_index()) {
    time_serial_ = doc_->serial();
    time_shot_ = doc_->shot_index();
    time_from_ = time_to_ = 0;
  }
  if (TimeZoomed()) ShowTime(time_from_, time_to_);   // the film may be shorter than it was
  const float left = *lane_x, width = *lane_w;
  const double whole = length;
  const auto from = [&] { return TimeZoomed() ? time_from_ : 0.0; };
  const auto wide = [&] { return TimeZoomed() ? time_to_ - time_from_ : whole; };
  ImGuiIO& io = ImGui::GetIO();
  // Not while something is dragged: how far it went is measured on the film as it lies on the screen.
  const bool over = !ImGui::IsMouseDown(ImGuiMouseButton_Left) && io.MousePos.x >= lanes.x && io.MousePos.x < lanes.right() && io.MousePos.y >= lanes.y && io.MousePos.y < lanes.bottom() &&
                    ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_NoPopupHierarchy | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
  if (over && io.MouseWheel != 0.0f) {
    const double at = from() + (io.MousePos.x - left) / width * wide();
    if (io.KeyShift) {
      ShowTime(from() - io.MouseWheel * wide() * 0.12, from() - io.MouseWheel * wide() * 0.12 + wide());
      io.MouseWheel = 0;
    } else if (io.KeyCtrl || graph_open_ || io.MousePos.y < lanes.y + ruler) {
      ZoomTime(at, std::pow(0.82, static_cast<double>(io.MouseWheel)));
      io.MouseWheel = 0;
    }
  }
  if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) time_grab_ = from() + (io.MousePos.x - left) / width * wide();
  if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) time_grab_ = -1;
  if (time_grab_ >= 0 && TimeZoomed()) {
    const double start = time_grab_ - (io.MousePos.x - left) / width * wide();
    ShowTime(start, start + wide());
  }
  // The playhead moved out of what is shown: played on, the next stretch of the film; put or dragged there, just that far.
  const double head = doc_->time();
  if (TimeZoomed() && head != time_head_ && (head < time_from_ || head > time_to_)) {
    const double w = wide();
    const double start = doc_->playing() ? head - w * 0.03 : head < time_from_ ? head : head - w;
    ShowTime(start, start + w);
  }
  time_head_ = head;
  if (!TimeZoomed()) return;
  *lane_w = static_cast<float>(width * whole / wide());
  *lane_x = static_cast<float>(left - time_from_ / whole * *lane_w);
}

// A slim bar along the timeline's foot while only a part of the film is shown: which part, and dragged, another.
void DirectorUi::DrawTimeBar(const Rect& bar) {
  if (!TimeZoomed()) return;
  ImDrawList* list = ImGui::GetWindowDrawList();
  const double whole = std::max(1, doc_->shot().length - 1);
  ImGui::SetCursorScreenPos(ImVec2(bar.x, bar.y));
  ImGui::InvisibleButton("##time-bar", ImVec2(bar.w, bar.h));
  const bool held = ImGui::IsItemActive(), hovered = ImGui::IsItemHovered();
  const float x = ImGui::GetIO().MousePos.x;
  if (ImGui::IsItemActivated()) {
    const double at = (x - bar.x) / bar.w * whole;
    time_bar_grab_ = at >= time_from_ && at <= time_to_ ? at - time_from_ : (time_to_ - time_from_) * 0.5;
  }
  if (held) {
    const double from = (x - bar.x) / bar.w * whole - time_bar_grab_;
    ShowTime(from, from + time_to_ - time_from_);
    if (!TimeZoomed()) return;
  }
  const float a = bar.x + bar.w * static_cast<float>(time_from_ / whole), b = bar.x + bar.w * static_cast<float>(time_to_ / whole);
  list->AddRectFilled(ImVec2(bar.x, bar.y), ImVec2(bar.right(), bar.bottom()), Hex(0x101010));
  list->AddRectFilled(ImVec2(a, bar.y + px(2)), ImVec2(std::max(b, a + px(12)), bar.bottom() - px(1)), held || hovered ? Hex(0x6A6A6A) : color::kLineStrong, px(2));
  if (record_boxes_) boxes_["time-bar"] = bar;
}

// --- the graph -----------------------------------------------------------------------------------

void DirectorUi::GraphActions(const std::function<void(const char*, const char*, const char*, std::function<void()>)>& add) {
  add("timeline-graph", "Graph editor: the curves between the keys", "Timeline", [this] {
    graph_open_ = !graph_open_;
    graph_drag_ = GraphDrag::None;
    if (graph_open_) {
      panels_.timeline = true;
      graph_fresh_ = true;
    } else {
      time_from_ = time_to_ = 0;
    }
  });
  add("timeline-fit", "Show the whole film, or fit the graph to its keys", "Timeline", [this] { FitTime(); });
  add("timeline-zoom-in", "Zoom the timeline in", "Timeline", [this] { ZoomTime(doc_->time(), 0.7); });
  add("timeline-zoom-out", "Zoom the timeline out", "Timeline", [this] { ZoomTime(doc_->time(), 1.0 / 0.7); });
  for (int i = 0; i < kKeyEaseCount; ++i) {
    add(kEaseActions[i], kEaseTitles[i], "Timeline", [this, i] {
      if (!graph_open_ || graph_picks_.empty()) {
        Notify("Open the timeline's Graph and pick a key first.");
        return;
      }
      SetGraphEase(doc_, graph_track_, graph_picks_, static_cast<KeyEase>(i));
      graph_focus_ = true;   // the keys stay the ones Delete is about
    });
  }
}

void DirectorUi::GraphEaseButtons(float right, float y, float height, float least) {
  std::vector<GraphKey> keys = GraphKeys(doc_->shot(), graph_track_, doc_->film().fps);
  int shared = -2;   // what the picked keys share; -1: nothing
  for (const GraphKey& key : keys) {
    if (!In(graph_picks_, key.frame)) continue;
    const int ease = key.bent ? -1 : static_cast<int>(key.ease);
    shared = shared == -2 || shared == ease ? ease : -1;
  }
  GroupButton eases[kKeyEaseCount];
  for (int i = 0; i < kKeyEaseCount; ++i) {
    eases[i] = GroupButton{kEaseActions[i], Icon::Play, shared == i, !graph_picks_.empty()};
    eases[i].label = kEaseLabels[i];
  }
  const float cell = TextWidth(fonts_.caption, "Smooth") + px(16);
  const float width = cell * kKeyEaseCount;
  if (right - width < least) return;   // no room: a right click on a key has them too
  ButtonGroup(ImVec2(right - width, y), cell, height, eases, kKeyEaseCount);
  if (record_boxes_) boxes_["graph-eases"] = Rect{right - width, y, width, height};
}

void DirectorUi::RemoveGraphPicks() {
  const int taken = RemoveGraphKeys(doc_, graph_track_, graph_picks_);
  graph_picks_.clear();
  graph_focus_ = false;
  if (taken > 0) Notify(taken == 1 ? "Key removed. Ctrl+Z brings it back." : std::to_string(taken) + " keys removed. Ctrl+Z brings them back.", 1);
}

// Which value's curve is shown: the one chosen for as long as it has keys, and the same value of the camera in use when
// another is taken.
void DirectorUi::FollowGraphTrack(const std::vector<GraphTrack>& tracks) {
  const GraphTrack before = graph_track_;
  if (const Item* camera = Camera(); graph_track_.kind == GraphKind::Camera && camera) graph_track_.item = camera->id;
  if (!tracks.empty() && (!graph_chosen_ || std::find(tracks.begin(), tracks.end(), graph_track_) == tracks.end())) graph_track_ = tracks.front();
  graph_chosen_ = true;
  if (graph_track_ != before) {
    graph_picks_.clear();
    graph_drag_ = GraphDrag::None;
    graph_low_ = graph_high_ = 0;
  }
  if (graph_fresh_) {
    graph_fresh_ = false;
    time_from_ = time_to_ = 0;
    FitTime();
    // The keys picked on the tracks are the ones this is about.
    if (graph_track_.kind == GraphKind::Camera && key_picks_.item == graph_track_.item) {
      graph_picks_ = key_picks_.frames;
      SortUnique(&graph_picks_);
      graph_focus_ = !graph_picks_.empty();
    }
  }
}

void DirectorUi::PickedInGraph() {
  if (graph_track_.kind != GraphKind::Camera) return;
  PickThese(&key_picks_, graph_track_.item, graph_picks_);
  // Delete takes them after a click on the Camera page too; the graph asks first while it has the keyboard.
  key_focus_ = !key_picks_.frames.empty();
}

std::string DirectorUi::GraphName(const GraphTrack& track) const {
  return track.kind == GraphKind::Look ? LookLabel(static_cast<LookChannel>(track.value)) : GraphValueName(track);
}

// The names, on the panel at the left: every value with keys, under what it is of. A click shows its curve.
void DirectorUi::DrawGraphNames(const Rect& area, const std::vector<GraphTrack>& tracks) {
  const Shot& shot = doc_->shot();
  const int fps = std::max(1, doc_->film().fps);
  ImGui::SetCursorScreenPos(Min(area));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
  ImGui::BeginChild("##graph-names", ImVec2(area.w, area.h), false, ImGuiWindowFlags_NoScrollWithMouse);
  SmoothScrolling();
  ImDrawList* list = ImGui::GetWindowDrawList();
  std::unordered_map<int, const Item*> items_by_id;
  items_by_id.reserve(shot.items.size());
  for (const Item& one : shot.items) items_by_id[one.id] = &one;
  const auto owner = [&](const GraphTrack& track) {
    const auto it = items_by_id.find(track.item);
    const Item* item = it != items_by_id.end() ? it->second : nullptr;
    switch (track.kind) {
      case GraphKind::Look: return std::string("Look");
      case GraphKind::Speed: return std::string("Film");
      case GraphKind::Overlay: {
        const Overlay* overlay = OverlayOf(shot, track.item);
        return overlay ? OverlayTitle(*overlay) : std::string();
      }
      case GraphKind::Pose: {
        const int joint = PoseJointOf(track.joint);
        return (item ? item->name + ", " : std::string()) + (joint >= 0 ? PoseJoints()[static_cast<size_t>(joint)].label : track.joint.c_str());
      }
      default: return item ? item->name : std::string();
    }
  };
  const float head = px(22), row = px(24);
  std::string under;
  GraphTrack chosen = graph_track_;
  for (size_t i = 0; i < tracks.size(); ++i) {
    const GraphTrack& track = tracks[i];
    if (const std::string of = owner(track); of != under) {
      under = of;
      const ImVec2 at = ImGui::GetCursorScreenPos();
      DrawTextFit(list, fonts_.caption, ImVec2(at.x + px(14), at.y + std::round((head - fonts_.caption->FontSize) * 0.5f) + px(1)), area.w - px(28),
                  color::kTextFaint, of);
      ImGui::Dummy(ImVec2(area.w, head));
    }
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushID(static_cast<int>(i));
    if (ImGui::InvisibleButton("##value", ImVec2(area.w, row))) chosen = track;
    ImGui::PopID();
    const bool hovered = ImGui::IsItemHovered(), current = track == graph_track_;
    RowPlate(list, ImVec2(at.x + px(6), at.y + Pixel()), ImVec2(at.x + area.w - px(6), at.y + row - Pixel()), current, hovered);
    const float ty = at.y + std::round((row - fonts_.caption->FontSize) * 0.5f);
    const std::string now = Format(LimitsOf(track).format, GraphCurve(shot, track, fps)(doc_->time()));
    const float width = TextWidth(fonts_.caption, now);
    list->AddRectFilled(ImVec2(at.x + px(16), at.y + row * 0.5f - px(1)), ImVec2(at.x + px(26), at.y + row * 0.5f + px(1)), GraphTint(track), px(1));
    DrawTextFit(list, fonts_.caption, ImVec2(at.x + px(34), ty), area.w - px(34) - width - px(26), current ? color::kText : color::kTextDim, GraphName(track));
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(at.x + area.w - px(16) - width, ty), current ? color::kTextDim : color::kTextFaint, now.c_str());
    if (record_boxes_) boxes_["graph-value:" + std::to_string(i)] = Rect{at.x, at.y, area.w, row};
  }
  ImGui::EndChild();
  ImGui::PopStyleVar();
  if (chosen != graph_track_) {
    graph_track_ = chosen;
    graph_picks_.clear();
    // Another value of the same keys: the picked ones stay picked.
    if (chosen.kind == GraphKind::Camera && key_picks_.item == chosen.item) {
      graph_picks_ = key_picks_.frames;
      SortUnique(&graph_picks_);
    }
    graph_low_ = graph_high_ = 0;
  }
}

ImU32 DirectorUi::GraphTint(const GraphTrack& track) const {
  if (track.kind == GraphKind::Camera) {
    constexpr int kTints[kViewValueCount] = {4, 5, 7, 3, 0, 2, 1};
    return Tape(kTints[std::clamp(track.value, 0, kViewValueCount - 1)]);
  }
  return Tape(track.kind == GraphKind::Pose ? track.value % 3 + 3 : track.value);
}

void DirectorUi::DrawGraph(const Rect& area, float header, float lane_x, float lane_w, float length) {
  const int fps = std::max(1, doc_->film().fps);
  // Put away in the middle of a drag, and back: that drag is over.
  if (graph_drag_ != GraphDrag::None && ImGui::GetFrameCount() != graph_seen_ + 1) {
    doc_->EndGesture();
    graph_drag_ = GraphDrag::None;
  }
  graph_seen_ = ImGui::GetFrameCount();
  const std::vector<GraphTrack> tracks = GraphTracks(doc_->shot(), Camera() ? Camera()->id : 0);
  FollowGraphTrack(tracks);
  DrawGraphNames(Rect{area.x, area.y, header, area.h}, tracks);

  ImDrawList* list = ImGui::GetWindowDrawList();
  const Rect plot{area.x + header + Pixel(), area.y, area.w - header - Pixel(), area.h};
  if (record_boxes_) boxes_["graph"] = plot;
  list->AddRectFilled(Min(plot), Max(plot), Hex(0x121212));
  std::vector<GraphKey> keys = GraphKeys(doc_->shot(), graph_track_, fps);
  if (tracks.empty() || keys.empty()) {
    graph_picks_.clear();
    const char* none = "Nothing has keys yet. Key the camera (K) or a value on the Look page, and its curve is drawn here.";
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(plot.x + px(16), plot.y + std::round((plot.h - fonts_.caption->FontSize) * 0.5f)),
                  color::kTextFaint, none);
    return;
  }
  graph_picks_.erase(std::remove_if(graph_picks_.begin(), graph_picks_.end(),
                                    [&](int frame) { return std::none_of(keys.begin(), keys.end(), [&](const GraphKey& key) { return key.frame == frame; }); }),
                     graph_picks_.end());
  const GraphLimits limits = LimitsOf(graph_track_);
  std::function<double(double)> curve = GraphCurve(doc_->shot(), graph_track_, fps);
  const ImU32 tint = GraphTint(graph_track_);
  const ImGuiIO& io = ImGui::GetIO();
  const ImVec2 mouse = io.MousePos;
  const auto x_of = [&](double frame) { return lane_x + lane_w * static_cast<float>(frame / length); };
  const auto frame_of = [&](float x) { return static_cast<double>((x - lane_x) / lane_w) * length; };
  // Where a key's handle ends, and whether it has one to that side.
  const auto handle = [&](size_t i, bool out, double* frame, double* value) {
    const GraphKey& key = keys[i];
    const float reach = out ? key.handles.out_reach : key.handles.in_reach;
    if (!(reach > 0) || (out ? i + 1 >= keys.size() : i == 0)) return false;
    const double span = out ? keys[i + 1].frame - key.frame : key.frame - keys[i - 1].frame;
    const double along = reach * span * (out ? 1.0 : -1.0);
    *frame = key.frame + along;
    *value = key.value + along * (out ? key.handles.out_slope : key.handles.in_slope);
    return true;
  };

  // How high it is drawn: over what the curve does in the stretch of time shown, with room for the picked keys' handles. It
  // stays put while something is dragged, and slides to its new height after.
  if (graph_drag_ == GraphDrag::None || graph_low_ >= graph_high_) {
    double low = 1e300, high = -1e300;
    const auto take = [&](double v) {
      low = std::min(low, v);
      high = std::max(high, v);
    };
    const double from = std::max(0.0, frame_of(plot.x)), to = std::min<double>(length, frame_of(plot.right()));
    for (int i = 0; i <= 160; ++i) take(curve(from + (to - from) * i / 160.0));
    for (const GraphKey& key : keys) {
      if (key.frame >= from && key.frame <= to) take(key.value);
    }
    const double rise = std::max(high - low, limits.narrowest);
    const double floor = low - rise * 0.5, roof = high + rise * 0.5;
    for (size_t i = 0; i < keys.size(); ++i) {
      double frame = 0, value = 0;
      for (const bool out : {false, true}) {
        if (In(graph_picks_, keys[i].frame) && handle(i, out, &frame, &value)) take(std::clamp(value, floor, roof));
      }
    }
    const double lacks = std::max(0.0, limits.narrowest - (high - low)) * 0.5;
    low -= lacks;
    high += lacks;
    const double slide = graph_low_ >= graph_high_ ? 1.0 : std::min(1.0, io.DeltaTime * 14.0);
    graph_low_ += (low - graph_low_) * slide;
    graph_high_ += (high - graph_high_) * slide;
    if (std::fabs(low - graph_low_) <= std::max(1e-9, std::fabs(low) * 1e-6)) graph_low_ = low;
    if (std::fabs(high - graph_high_) <= std::max(1e-9, std::fabs(high) * 1e-6)) graph_high_ = high;
  }
  const float roof = plot.y + px(16), floor = std::max(roof + px(20), plot.bottom() - px(14));
  const double tall = std::max(1e-9, graph_high_ - graph_low_);
  const auto y_of = [&](double value) { return static_cast<float>(floor - (value - graph_low_) / tall * (floor - roof)); };
  const auto value_of = [&](float y) { return graph_low_ + (floor - y) / (floor - roof) * tall; };

  // What the pointer is on: a handle before a key, a key before the curve.
  ImGui::SetCursorScreenPos(Min(plot));
  ImGui::InvisibleButton("##graph-plot", ImVec2(plot.w, plot.h));
  const bool hovered = ImGui::IsItemHovered(), activated = ImGui::IsItemActivated();
  const bool active = ImGui::IsItemActive(), let_go = ImGui::IsItemDeactivated();
  int near_key = -1, near_handle = 0;   // -1: the handle in, 1: the handle out
  if (hovered || activated) {
    float best = px(9);
    for (size_t i = 0; i < keys.size(); ++i) {
      if (!In(graph_picks_, keys[i].frame)) continue;
      for (const bool out : {false, true}) {
        double frame = 0, value = 0;
        if (!handle(i, out, &frame, &value)) continue;
        const float d = std::hypot(mouse.x - x_of(frame), mouse.y - y_of(value));
        if (d < best) {
          best = d;
          near_key = static_cast<int>(i);
          near_handle = out ? 1 : -1;
        }
      }
    }
    for (size_t i = 0; i < keys.size(); ++i) {
      const float d = std::hypot(mouse.x - x_of(keys[i].frame), mouse.y - y_of(keys[i].value));
      if (d < std::min(best, px(8))) {
        best = d;
        near_key = static_cast<int>(i);
        near_handle = 0;
      }
    }
  }
  const bool near_curve = near_key < 0 && hovered && keys.size() > 1 && frame_of(mouse.x) > keys.front().frame && frame_of(mouse.x) < keys.back().frame &&
                          std::fabs(mouse.y - y_of(curve(frame_of(mouse.x)))) < px(7);

  if (activated) {
    graph_press_[0] = mouse.x;
    graph_press_[1] = mouse.y;
    graph_moved_ = false;
    graph_focus_ = true;
    graph_shifted_ = 0;
    graph_step_ = doc_->last_step();
    doc_->EndGesture();
    key_focus_ = actor_focus_ = clip_focus_ = walk_focus_ = drive_focus_ = false;
    if (near_key >= 0) {
      const GraphKey key = keys[static_cast<size_t>(near_key)];
      graph_key_ = key.frame;
      if (near_handle != 0) {
        graph_drag_ = near_handle > 0 ? GraphDrag::Out : GraphDrag::In;
        double frame = 0, value = 0;
        handle(static_cast<size_t>(near_key), near_handle > 0, &frame, &value);
        graph_grab_[0] = x_of(frame) - mouse.x;
        graph_grab_[1] = y_of(value) - mouse.y;
        // The two handles of a key in one line stay in one line: the curve runs through the key without a corner.
        const double apart = std::fabs(key.handles.in_slope - key.handles.out_slope) * std::max(1.0f, length * px(60) / lane_w);
        graph_joined_ = key.handles.in_reach > 0 && key.handles.out_reach > 0 && apart < tall * 0.01;
      } else {
        const bool picked = In(graph_picks_, key.frame);
        if (io.KeyCtrl || io.KeyShift) {
          if (!picked) {
            graph_picks_.push_back(key.frame);
            SortUnique(&graph_picks_);
          } else if (io.KeyCtrl) {
            graph_picks_.erase(std::remove(graph_picks_.begin(), graph_picks_.end(), key.frame), graph_picks_.end());
          }
        } else if (!picked) {
          graph_picks_ = {key.frame};
        }
        graph_drag_ = In(graph_picks_, key.frame) ? GraphDrag::Key : GraphDrag::Idle;   // let go of with Ctrl: nothing to drag
        graph_start_.clear();
        for (const GraphKey& one : keys) {
          if (In(graph_picks_, one.frame)) graph_start_.push_back({one.frame, one.value});
        }
      }
    } else if (near_curve && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
      const int frame = static_cast<int>(std::lround(frame_of(mouse.x)));
      if (AddGraphKey(doc_, graph_track_, frame)) {
        graph_picks_ = {frame};
      } else if (const Item* camera = Camera(); graph_track_.kind == GraphKind::Camera && camera && camera->rig != CameraRig::Own) {
        Notify("This camera works with a person: put the playhead here and press K for a key.");
      }
      graph_drag_ = GraphDrag::Idle;
    } else {
      graph_drag_ = GraphDrag::Sweep;
    }
  }
  if (active && graph_drag_ != GraphDrag::None && graph_step_ != doc_->last_step()) {   // undone under the drag
    doc_->EndGesture();
    graph_drag_ = GraphDrag::Idle;
  }
  if (active && graph_drag_ != GraphDrag::None && graph_drag_ != GraphDrag::Idle) {
    const float dx = mouse.x - graph_press_[0], dy = mouse.y - graph_press_[1];
    if (std::hypot(dx, dy) >= px(3)) graph_moved_ = true;
    if (graph_moved_) StopPlayback();
    if (graph_moved_ && graph_drag_ == GraphDrag::Key) {
      // In time and value both; a key keeps its frame until it is pulled clearly to a side, so that changing its value does
      // not shift the moment by accident. Shift: only along the way it is pulled most.
      const bool across = !io.KeyShift || std::fabs(dx) > std::fabs(dy), up = !io.KeyShift || !across;
      const int frames = across && std::fabs(dx) >= px(7) ? static_cast<int>(std::lround(dx / lane_w * length)) : 0;
      const int moved = MoveGraphKeys(doc_, graph_track_, graph_picks_, frames - graph_shifted_, "graph");
      for (int& frame : graph_picks_) frame += moved;
      graph_shifted_ += moved;
      graph_key_ += moved;
      const double raise = up && std::fabs(dy) >= px(3) ? value_of(mouse.y) - value_of(graph_press_[1]) : 0.0;
      std::vector<GraphValueAt> values;
      for (const GraphValueAt& start : graph_start_) values.push_back({start.frame + graph_shifted_, start.value + raise});
      SetGraphValues(doc_, graph_track_, values, "graph");
    } else if (graph_moved_ && (graph_drag_ == GraphDrag::In || graph_drag_ == GraphDrag::Out)) {
      const auto at = std::find_if(keys.begin(), keys.end(), [&](const GraphKey& key) { return key.frame == graph_key_; });
      const bool out = graph_drag_ == GraphDrag::Out;
      if (at != keys.end() && (out ? at + 1 != keys.end() : at != keys.begin())) {
        const double span = out ? (at + 1)->frame - at->frame : at->frame - (at - 1)->frame;
        const double to = frame_of(mouse.x + graph_grab_[0]) - at->frame;
        const double along = std::clamp(out ? to : -to, span * kLeastReach, span);
        const double rise = (value_of(mouse.y + graph_grab_[1]) - at->value) * (out ? 1.0 : -1.0);
        const float slope = io.KeyShift ? 0.0f : static_cast<float>(rise / along), reach = static_cast<float>(along / span);
        KeyBend bend = at->own;
        (out ? bend.out_slope : bend.in_slope) = slope;
        (out ? bend.out_reach : bend.in_reach) = reach;
        if (graph_joined_ && !io.KeyAlt) {
          (out ? bend.in_slope : bend.out_slope) = slope;
          (out ? bend.in_reach : bend.out_reach) = out ? at->handles.in_reach : at->handles.out_reach;
        } else if (graph_joined_) {
          graph_joined_ = false;   // Alt: a corner from here on
        }
        SetGraphBend(doc_, graph_track_, graph_key_, bend, "graph");
      }
    } else if (graph_moved_ && graph_drag_ == GraphDrag::Sweep) {
      const float x0 = std::min(mouse.x, graph_press_[0]), x1 = std::max(mouse.x, graph_press_[0]);
      const float y0 = std::min(mouse.y, graph_press_[1]), y1 = std::max(mouse.y, graph_press_[1]);
      graph_picks_.clear();
      for (const GraphKey& key : keys) {
        const float x = x_of(key.frame), y = y_of(key.value);
        if (x >= x0 - px(4) && x <= x1 + px(4) && y >= y0 - px(4) && y <= y1 + px(4)) graph_picks_.push_back(key.frame);
      }
    }
    graph_step_ = doc_->last_step();
    keys = GraphKeys(doc_->shot(), graph_track_, fps);
    curve = GraphCurve(doc_->shot(), graph_track_, fps);
  }
  if (let_go) {
    doc_->EndGesture();
    if (!graph_moved_ && graph_drag_ == GraphDrag::Key && !io.KeyCtrl && !io.KeyShift) {
      graph_picks_ = {graph_key_};
      StopPlayback();
      doc_->SetPlayhead(graph_key_);
    } else if (!graph_moved_ && graph_drag_ == GraphDrag::Sweep) {
      graph_picks_.clear();
      StopPlayback();
      doc_->SetPlayhead(std::clamp(static_cast<int>(std::lround(frame_of(mouse.x))), 0, static_cast<int>(length)));
    }
    graph_drag_ = GraphDrag::None;
  }
  if (activated || active || let_go) PickedInGraph();
  if (hovered && near_key >= 0 && near_handle == 0 && ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
    const int frame = keys[static_cast<size_t>(near_key)].frame;
    if (!In(graph_picks_, frame)) graph_picks_ = {frame};
    graph_focus_ = true;
    key_focus_ = actor_focus_ = clip_focus_ = walk_focus_ = drive_focus_ = false;
    PickedInGraph();
    ImGui::OpenPopup("##graph-key");
  }

  // Drawn: the lines of value with their numbers, the curve, the handles, the keys, the playhead.
  list->PushClipRect(Min(plot), Max(plot), true);
  const double step = NiceStep(tall * px(30) / std::max(1.0f, floor - roof));
  for (double v = std::ceil(value_of(plot.bottom()) / step) * step; v <= value_of(plot.y); v += step) {
    const float y = std::round(y_of(v));
    HLine(list, plot.x, plot.right(), y, std::fabs(v) < step * 0.01 ? Hex(0x333333) : Hex(0x1F1F1F));
  }
  for (const GraphKey& key : keys) {
    const float x = std::round(x_of(key.frame));
    if (x >= plot.x - px(4) && x <= plot.right() + px(4)) VLine(list, x, plot.y, plot.bottom(), Hex(0x222222));
  }
  const float x0 = std::max(plot.x, x_of(0)), x1 = std::min(plot.right(), x_of(length));
  const float first = std::clamp(x_of(keys.front().frame), x0, x1), last = std::clamp(x_of(keys.back().frame), x0, x1);
  // Before the first key and after the last the value stands.
  list->AddLine(ImVec2(x0, y_of(keys.front().value)), ImVec2(first, y_of(keys.front().value)), WithAlpha(tint, 90), px(1.5f));
  list->AddLine(ImVec2(last, y_of(curve(length))), ImVec2(x1, y_of(curve(length))), WithAlpha(tint, 90), px(1.5f));
  const float pace = std::max(1.0f, px(2));
  const bool line_cached = graph_line_cache_.valid && graph_line_cache_.doc_serial == doc_->serial() &&
                           graph_line_cache_.doc_rev == doc_->revision() && graph_line_cache_.shot_index == doc_->shot_index() &&
                           graph_line_cache_.fps == fps && graph_line_cache_.track == graph_track_ &&
                           graph_line_cache_.lane_x == lane_x && graph_line_cache_.lane_w == lane_w &&
                           graph_line_cache_.length == length && graph_line_cache_.plot_x == plot.x &&
                           graph_line_cache_.plot_right == plot.right() && graph_line_cache_.roof == roof &&
                           graph_line_cache_.floor == floor && graph_line_cache_.pace == pace &&
                           graph_line_cache_.low == graph_low_ && graph_line_cache_.high == graph_high_;
  if (!line_cached) {
    graph_line_.clear();
    size_t next = 0;
    for (float x = first; x < last; x += pace) {
      // A point on every key, and two on one that is cut to: corners and steps are where they are, at any zoom.
      while (next < keys.size() && x_of(keys[next].frame) <= x) {
        const float kx = x_of(keys[next].frame);
        if (kx >= first && next > 0 && keys[next - 1].ease == KeyEase::Hold) graph_line_.push_back(ImVec2(kx, y_of(keys[next - 1].value)));
        if (kx >= first) graph_line_.push_back(ImVec2(kx, y_of(keys[next].value)));
        ++next;
      }
      graph_line_.push_back(ImVec2(x, y_of(curve(frame_of(x)))));
    }
    if (keys.size() > 1 && last > first) {
      if (x_of(keys.back().frame) <= x1 && keys[keys.size() - 2].ease == KeyEase::Hold) graph_line_.push_back(ImVec2(last, y_of(keys[keys.size() - 2].value)));
      graph_line_.push_back(ImVec2(last, y_of(curve(frame_of(last)))));
    }
    graph_line_cache_ = {doc_->serial(), doc_->revision(), doc_->shot_index(), fps, graph_track_, lane_x, lane_w, length,
                         plot.x, plot.right(), roof, floor, pace, graph_low_, graph_high_, true};
  }
  if (keys.size() > 1 && last > first && !graph_line_.empty()) {
    list->AddPolyline(graph_line_.data(), static_cast<int>(graph_line_.size()), tint, ImDrawFlags_None, std::max(1.5f, px(2)));
  }
  // The numbers over the lines, on a little shade so that a curve behind them does not hide them.
  for (double v = std::ceil(value_of(plot.bottom()) / step) * step; v <= value_of(plot.y); v += step) {
    const float y = std::round(y_of(v)) - fonts_.caption->FontSize * 0.5f;
    if (y < plot.y || y + fonts_.caption->FontSize > plot.bottom()) continue;
    const std::string text = Format(limits.format, std::fabs(v) < step * 0.01 ? 0.0 : v);
    const float width = TextWidth(fonts_.caption, text);
    list->AddRectFilled(ImVec2(plot.x, y), ImVec2(plot.x + width + px(12), y + fonts_.caption->FontSize), Hex(0x121212, 210));
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(plot.x + px(6), y), color::kTextFaint, text.c_str());
  }
  const float head_x = std::round(x_of(doc_->time())), head_w = std::max(1.0f, std::round(s_));
  list->AddLine(ImVec2(head_x, plot.y), ImVec2(head_x, plot.bottom()), color::Accent(), head_w);
  const KeyLane lane = LaneOfKeys("graph", KeysOf(graph_track_));
  KeyPile pile(list);
  for (size_t i = 0; i < keys.size(); ++i) {
    const ImVec2 c(x_of(keys[i].frame), y_of(keys[i].value));
    const bool picked = In(graph_picks_, keys[i].frame), under = near_key == static_cast<int>(i) && !active;
    if (!picked && !under && (c.x < plot.x - px(40) || c.x > plot.right() + px(40) || c.y < plot.y - px(40) || c.y > plot.bottom() + px(40))) {
      continue;
    }
    if (picked) {
      for (const bool out : {false, true}) {
        double frame = 0, value = 0;
        if (!handle(i, out, &frame, &value)) continue;
        const ImVec2 end(x_of(frame), y_of(value));
        const bool lit = (under && near_handle == (out ? 1 : -1)) || (graph_key_ == keys[i].frame && graph_drag_ == (out ? GraphDrag::Out : GraphDrag::In));
        list->AddLine(c, end, lit ? color::kText : color::kTextDim, std::max(1.0f, px(1)));
        list->AddCircleFilled(end, lit ? px(4.5f) : px(3.5f), color::kText);
        list->AddCircle(end, lit ? px(4.5f) : px(3.5f), Hex(0x050505), 0, Pixel());
        if (record_boxes_) boxes_["graph-handle:" + std::to_string(i) + (out ? ":out" : ":in")] = Rect{end.x - px(4), end.y - px(4), px(8), px(8)};
      }
    }
    const bool dragged = picked && graph_moved_ && graph_drag_ == GraphDrag::Key;
    const float r = pile.Put(c, px(5.5f), picked ? color::Accent() : tint, LookOfKey(lane, keys[i].frame, under && near_handle == 0, picked, dragged));
    if (record_boxes_) boxes_["graph-key:" + std::to_string(i)] = Rect{c.x - r, c.y - r, r * 2, r * 2};
  }
  pile.Finish();
  for (size_t i = 0; i < keys.size(); ++i) {
    const ImVec2 c(x_of(keys[i].frame), y_of(keys[i].value));
    const bool picked = In(graph_picks_, keys[i].frame), under = near_key == static_cast<int>(i) && !active;
    // What a key is at: beside the one picked, and beside the one the pointer is on.
    if ((picked && graph_picks_.size() == 1) || (under && near_handle == 0)) {
      const std::string text = Format(limits.format, keys[i].value) + "   " + FormatTimecode(keys[i].frame, fps);
      const float width = TextWidth(fonts_.caption, text) + px(12), height = fonts_.caption->FontSize + px(6);
      ImVec2 at(c.x + px(12), c.y - height - px(8));
      if (at.x + width > plot.right() - px(4)) at.x = c.x - px(12) - width;
      if (at.y < plot.y + px(2)) at.y = c.y + px(10);
      list->AddRectFilled(at, ImVec2(at.x + width, at.y + height), Hex(0x0A0A0A, 225), px(4));
      list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(at.x + px(6), at.y + px(3)), color::kText, text.c_str());
    }
  }
  if (graph_drag_ == GraphDrag::Sweep && graph_moved_) {
    const ImVec2 a(std::min(mouse.x, graph_press_[0]), std::min(mouse.y, graph_press_[1])), b(std::max(mouse.x, graph_press_[0]), std::max(mouse.y, graph_press_[1]));
    list->AddRectFilled(a, b, WithAlpha(color::Accent(), 34), px(2));
    list->AddRect(a, b, WithAlpha(color::Accent(), 150), px(2), 0, Pixel());
  }
  list->PopClipRect();
  if (hovered && !active) {
    if (near_key >= 0 && near_handle != 0) {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      Tooltip("Drag to bend the curve. Shift keeps it flat, Alt bends this side alone", {});
    } else if (near_key >= 0) {
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
      Tooltip("Drag to change it, Shift for one way only. Right-click for its ease", {});
    } else if (near_curve) {
      Tooltip("Double-click to add a key here", {});
    }
  }

  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  const bool popup = ImGui::BeginPopup("##graph-key");
  ImGui::PopStyleVar(2);
  if (popup) {
    int ease = -1;
    bool remove = false;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
    ImGui::PushFont(fonts_.body);
    for (int i = 0; i < kKeyEaseCount; ++i) {
      const bool all = std::all_of(keys.begin(), keys.end(), [&](const GraphKey& key) {
        return !In(graph_picks_, key.frame) || (!key.bent && key.ease == static_cast<KeyEase>(i));
      });
      if (MenuRow(kEaseLabels[i], nullptr, all && !graph_picks_.empty())) ease = i;
      if (record_boxes_) NoteBox(std::string("graph-menu:") + kEaseActions[i]);
    }
    ImGui::Separator();
    if (MenuRow(graph_picks_.size() > 1 ? "Remove keys" : "Remove key")) remove = true;
    if (record_boxes_) NoteBox("graph-menu:remove");
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::EndPopup();
    if (ease >= 0) SetGraphEase(doc_, graph_track_, graph_picks_, static_cast<KeyEase>(ease));
    if (remove) RemoveGraphPicks();
  }
}

}  // namespace gta6d::ui
