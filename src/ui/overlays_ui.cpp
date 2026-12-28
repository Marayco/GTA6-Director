// The film's overlays in the editor (core/overlays.h): their part of the Look page, where one is added and changed, and
// their rows on the timeline, where one is moved, made longer and faded. The looks the person keeps under a name lie in
// a file of their own beside settings.json, so that every film offers them.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/timecode.h"
#include "core/timeline_snap.h"
#include "ui/director_ui.h"
#include "ui/files.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr char kAddPopup[] = "##overlay-add";
constexpr char kBarPopup[] = "##overlay-menu";
constexpr char kDragged[] = "drag-overlay";
constexpr char kFile[] = "\\overlays.json";

enum Drag { kNone, kMove, kStart, kEnd, kFadeIn, kFadeOut };

int TintOf(OverlayKind kind) {
  constexpr int kTints[kOverlayKinds] = {0, 7, 6, 3, 2, 1, 4, 7, 5};
  return kTints[static_cast<int>(kind)];
}

bool SamePlace(const Overlay& a, const Overlay& b) {
  return a.first == b.first && a.length == b.length && a.fade_in == b.fade_in && a.fade_out == b.fade_out && a.to_end == b.to_end;
}

bool SameLook(const OverlayLook& a, const OverlayLook& b) {
  return a.kind == b.kind && a.blend == b.blend && a.speed == b.speed && std::equal(a.value, a.value + kOverlayValues, b.value) &&
         std::equal(a.colour[0], a.colour[0] + 3, b.colour[0]) && std::equal(a.colour[1], a.colour[1] + 3, b.colour[1]);
}

bool Holds(const std::vector<int>& ids, int id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

std::string ValueText(const OverlayValue& value, float number) {
  return Format(value.decimals == 0 ? "%.0f" : value.decimals == 1 ? "%.1f" : "%.2f", number) + (value.unit ? value.unit : "");
}

}  // namespace

// --- the person's own looks ----------------------------------------------------------------------------

const std::vector<OwnOverlay>& DirectorUi::OwnOverlays() {
  if (!overlays_.own_read) {
    overlays_.own_read = true;
    const std::string folder = host_->OwnFolder();
    std::string text, error;
    if (!folder.empty() && FileExists(folder + kFile)) {
      overlays_.own_broken = !ReadText(folder + kFile, &text, &error) || !OwnOverlaysFromText(text, &overlays_.own);
    }
  }
  return overlays_.own;
}

bool DirectorUi::SaveOwnOverlays(std::vector<OwnOverlay> own) {
  const std::string folder = host_->OwnFolder();
  std::string error;
  if (!folder.empty()) {
    // A file that could not be read is somebody's all the same: it is put aside, not written over.
    for (int i = 1; overlays_.own_broken && i < 100; ++i) {
      if (RenameFile(folder + kFile, folder + "\\overlays-unread-" + std::to_string(i) + ".json", &error)) overlays_.own_broken = false;
    }
    if (overlays_.own_broken || !WriteText(folder + kFile, OwnOverlaysToText(own), &error)) {
      Notify("The look could not be saved: " + error + ".", 2);
      return false;
    }
  }
  overlays_.own = std::move(own);
  return true;
}

// --- picked, added, taken away -------------------------------------------------------------------------

const Overlay* DirectorUi::ShownOverlay() const { return overlays_.shown ? OverlayOf(doc_->shot(), overlays_.shown) : nullptr; }

void DirectorUi::TakeOverlay(int id) {
  overlays_.shown = id;
  overlays_.focus = true;
  overlays_.keeping = false;
  vehicle_focus_ = walk_focus_ = drive_focus_ = cue_focus_ = gait_key_focus_ = graph_focus_ = false;
  clip_focus_ = actor_focus_ = key_focus_ = props_.focus = false;   // Delete and Ctrl+D are the overlay's now
  page_ = Page::Look;
  panels_.right = true;
}

Overlay* DirectorUi::EditOverlay(int id, const std::string& label, std::string_view gesture) {
  return OverlayOf(doc_->shot(), id) ? OverlayOf(doc_->EditShot(label, gesture), id) : nullptr;
}

void DirectorUi::AddOverlayLook(const OverlayLook& look, float seconds, const std::string& ready, bool own) {
  const Shot& shot = doc_->shot();
  const int fps = std::max(1, doc_->film().fps);
  // At the playhead, and near the film's end so far before it that it has its whole length.
  const int frames = static_cast<int>(std::lround(seconds * static_cast<float>(fps)));
  const int first = seconds > 0 ? std::min(doc_->playhead(), std::max(0, shot.length - frames)) : doc_->playhead();
  Overlay overlay = NewOverlay(shot, fps, look, seconds, first);
  overlay.ready = ready;
  overlay.ready_own = own;
  if (shot.overlays.size() >= kMostOverlays) {
    Notify("The film has " + std::to_string(kMostOverlays) + " overlays, as many as it can hold.", 2);
    return;
  }
  const std::string title = OverlayTitle(overlay), at = FormatTimecode(overlay.first, fps);
  const bool to_end = overlay.to_end;
  TakeOverlay(AddOverlay(doc_->EditShot("Add overlay"), std::move(overlay)));
  panels_.timeline = true;
  Notify(title + (to_end ? " added from " + at + " to the end." : " added at " + at + ". Play to see it."), 1);
}

void DirectorUi::RemoveShownOverlay() {
  const Overlay* overlay = ShownOverlay();
  if (!overlay) return;
  const std::string title = OverlayTitle(*overlay);
  const int id = overlay->id;
  RemoveOverlay(doc_->EditShot("Remove overlay"), id);
  overlays_.shown = 0;
  overlays_.focus = false;
  overlays_.drag = kNone;
  Notify("Removed " + title + ". Ctrl+Z brings it back.", 1);
}

void DirectorUi::CopyOverlay() {
  const Overlay* overlay = ShownOverlay();
  if (!overlay) return;
  overlays_.copied.assign(1, *overlay);
  overlays_.copied_last = true;
  Notify(OverlayTitle(*overlay) + " is copied. Ctrl+V puts it down at the playhead.", 1);
}

// A copy at `first`, picked. As long as the one it is of, so far as there is film.
void DirectorUi::PutOverlayCopy(Overlay copy, int first, const char* label) {
  const Shot& shot = doc_->shot();
  if (shot.overlays.size() >= kMostOverlays) {
    Notify("The film has " + std::to_string(kMostOverlays) + " overlays, as many as it can hold.", 2);
    return;
  }
  MoveOverlay(&copy, std::clamp(first, 0, std::max(0, shot.length - 1)));
  if (!copy.to_end && copy.first + copy.length > shot.length) SetOverlaySpan(&copy, copy.first, shot.length);
  const int id = AddOverlay(doc_->EditShot(label), std::move(copy));
  doc_->KeepClipsToTheEnd();
  TakeOverlay(id);
  panels_.timeline = true;
}

void DirectorUi::PasteOverlay() {
  if (overlays_.copied.empty()) return;
  PutOverlayCopy(overlays_.copied.front(), doc_->playhead(), "Paste overlay");
  Notify("Pasted at " + FormatTimecode(doc_->playhead(), std::max(1, doc_->film().fps)) + ".", 1);
}

void DirectorUi::DuplicateOverlay() {
  const Overlay* overlay = ShownOverlay();
  if (!overlay) return;
  // After it, or where there is no film left on top of it.
  const int after = overlay->first + overlay->length;
  PutOverlayCopy(*overlay, after < doc_->shot().length ? after : overlay->first, "Duplicate overlay");
}

void DirectorUi::SplitShownOverlay() {
  const Overlay* overlay = ShownOverlay();
  const int at = doc_->playhead();
  if (!overlay || at <= overlay->first || at >= overlay->first + overlay->length) {
    Notify("Pick an overlay on the timeline and put the playhead inside it: it is split there.", 2);
    return;
  }
  const int id = overlay->id;
  if (const int rest = SplitOverlay(doc_->EditShot("Split overlay"), id, at)) TakeOverlay(rest);
}

void DirectorUi::ShuffleOverlay() {
  const Overlay* overlay = ShownOverlay();
  if (!overlay) return;
  if (Overlay* edit = EditOverlay(overlay->id, "Shuffle overlay")) edit->variation = NextVariation(edit->variation);
}

// Every kind with its ready-made looks, and the person's own: the rows of the + and of the Effects menu.
void DirectorUi::OverlayAddRows() {
  const std::vector<OwnOverlay> own = OwnOverlays();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  for (int i = 0; i < kOverlayKinds; ++i) {
    const OverlayKindInfo& info = OverlayInfo(static_cast<OverlayKind>(i));
    const bool open = BeginMenuRow(info.label);
    NoteBox(std::string("overlay-kind:") + info.id);
    if (!open) continue;
    for (const ReadyOverlay& ready : ReadyOverlays(info.kind)) {
      const std::string length = ready.seconds > 0 ? Format("%.1f s", ready.seconds) : std::string("To the end");
      if (MenuRow(ready.label, length.c_str())) AddOverlayLook(ready.look, ready.seconds, ready.id, false);
      NoteBox(std::string("overlay-look:") + ready.id);
    }
    ImGui::EndMenu();
  }
  if (!own.empty()) {
    ImGui::Separator();
    const bool open = BeginMenuRow("My looks");
    NoteBox("overlay-kind:own");
    if (open) {
      for (size_t i = 0; i < own.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (MenuRow(own[i].name.c_str(), OverlayInfo(own[i].look.kind).label)) AddOverlayLook(own[i].look, own[i].seconds, own[i].name, true);
        NoteBox("overlay-look:own:" + std::to_string(i));
        ImGui::PopID();
      }
      ImGui::EndMenu();
    }
  }
  ImGui::PopStyleVar(2);
}

bool DirectorUi::BeginOverlayPopup(const char* id) {
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  const bool open = ImGui::BeginPopup(id);
  ImGui::PopStyleVar(2);
  if (!open) return false;
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
  ImGui::PushFont(fonts_.body);
  ImGui::Dummy(ImVec2(px(170), 0));
  return true;
}
void DirectorUi::EndOverlayPopup() {
  ImGui::PopFont();
  ImGui::PopStyleVar();
  ImGui::EndPopup();
}

// --- the Look page -------------------------------------------------------------------------------------

// The film's overlays, with the + that adds one. A click on one opens it in the page's place.
void DirectorUi::DrawOverlayList() {
  const Shot& shot = doc_->shot();
  const int fps = std::max(1, doc_->film().fps);
  const size_t count = shot.overlays.size();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  // The outliner's header, its arrow and its words where this page has its own.
  ImGui::SetCursorScreenPos(ImVec2(at.x - px(14), at.y));
  const std::string folded = count == 0 ? std::string("None") : std::to_string(count);
  const bool add = FoldHeader("Overlays", &overlays_.open, folded, true, "Lay a film burn, a light leak, dust or a glitch over the picture") ||
                   std::exchange(overlays_.ask_add, false);
  boxes_["overlay:add"] = Rect{at.x + row_width_ - px(26), at.y + px(6), px(24), px(24)};
  if (add) ImGui::OpenPopup(kAddPopup);
  if (BeginOverlayPopup(kAddPopup)) {
    OverlayAddRows();
    EndOverlayPopup();
  }
  int open = 0, remove = 0;
  float y = ImGui::GetCursorScreenPos().y;
  if (overlays_.open && count == 0) {
    Note(fonts_.caption, at.x, y, row_width_, "Film burns, light leaks, dust, video tape, glitches, ink, paper: + lays one over the picture at the playhead.");
    y = ImGui::GetCursorScreenPos().y + px(4);
  }
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float height = px(30);
  const std::vector<int> waiting = overlays_.open ? OverlaysWaiting(shot, doc_->time()) : std::vector<int>();
  // The one laid over the others first, as the timeline has them.
  for (size_t i = count; overlays_.open && i-- > 0;) {
    const Overlay& overlay = shot.overlays[i];
    const ImVec2 min(at.x, y), max(at.x + row_width_, y + height);
    ImGui::SetCursorScreenPos(min);
    ImGui::PushID(overlay.id);
    if (ImGui::InvisibleButton("##overlay", ImVec2(row_width_, height - px(1)))) open = overlay.id;
    ImGui::SetItemAllowOverlap();
    NoteBox("overlay:row:" + std::to_string(overlay.id));
    const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(min, max);
    const bool here = OverlayStrengthAt(overlay, doc_->time()) > 0 && !Holds(waiting, overlay.id);
    RowPlate(list, min, ImVec2(max.x, max.y - px(1)), false, hovered);
    TapeStrip(list, ImVec2(min.x + px(8), min.y + px(8)), ImVec2(min.x + px(13), max.y - px(9)), Tape(TintOf(overlay.look.kind)), px(1.5f));
    const std::string when = FormatTimecode(overlay.first, fps);
    const float when_w = hovered ? px(26) : TextWidth(fonts_.caption, when);
    const float mid = min.y + std::round((height - fonts_.body->FontSize) * 0.5f) - Pixel();
    DrawTextFit(list, fonts_.body, ImVec2(min.x + px(22), mid), row_width_ - px(38) - when_w, here ? color::kText : color::kTextDim, OverlayTitle(overlay));
    if (hovered) {
      if (IconButton("remove", Icon::Close, ImVec2(max.x - px(27), min.y + px(3)), px(22), "Take " + OverlayTitle(overlay) + " out of the film", {})) remove = overlay.id;
      if (!ImGui::IsItemHovered()) Tooltip(std::string(OverlayInfo(overlay.look.kind).label) + ": click to change it", {});
    } else {
      list->AddText(fonts_.caption, fonts_.caption->FontSize,
                    ImVec2(max.x - px(8) - when_w, min.y + std::round((height - fonts_.caption->FontSize) * 0.5f)), color::kTextFaint, when.c_str());
    }
    ImGui::PopID();
    y = max.y;
  }
  if (!waiting.empty()) {
    const std::string which = waiting.size() == 1 ? OverlayTitle(*OverlayOf(shot, waiting.front())) + " does" : std::to_string(waiting.size()) + " overlays here do";
    Note(fonts_.caption, at.x, y + px(4), row_width_, (which + " not show: four show at once.").c_str());
    boxes_["overlay:waiting"] = Rect{at.x, y + px(4), row_width_, ImGui::GetCursorScreenPos().y - y - px(4)};
    y = ImGui::GetCursorScreenPos().y + px(4);
  }
  ImGui::SetCursorScreenPos(ImVec2(at.x, y + (overlays_.open ? px(2) : 0)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  if (remove) {
    TakeOverlay(remove);
    RemoveShownOverlay();
  } else if (open) {
    TakeOverlay(open);
  }
}

// The overlay picked, in the Look page's place. False with none: the page is as ever.
bool DirectorUi::DrawOverlayPage() {
  const Overlay* found = ShownOverlay();
  if (!found) {
    overlays_.shown = 0;   // an undo took it away
    return false;
  }
  const Overlay overlay = *found;   // the edits below change the film it lies in
  const int id = overlay.id;
  const OverlayKindInfo& info = OverlayInfo(overlay.look.kind);
  const Shot& shot = doc_->shot();
  const int fps = std::max(1, doc_->film().fps), frame = doc_->playhead();
  ImDrawList* list = ImGui::GetWindowDrawList();
  const auto edit = [&](const std::string& what, std::string_view gesture = {}) { return EditOverlay(id, what, gesture); };
  // A row just drawn from `top`: what it does, while the pointer rests on it, and where its field is, for the tests.
  const auto about = [&](const ImVec2& top, const std::string& box, const std::string& tip) {
    boxes_["overlay:" + box] = field_box_;
    if (!tip.empty() && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsWindowHovered() &&
        ImGui::IsMouseHoveringRect(top, ImVec2(top.x + row_width_, top.y + px(28)))) {
      Tooltip(tip, {});
    }
  };
  const auto slider = [&](const char* label, const std::string& box, float value, float low, float high, const std::string& text,
                          const std::string& tip, float* out) {
    const ImVec2 top = ImGui::GetCursorScreenPos();
    const bool changed = SliderField(label, &value, low, high, text);
    about(top, box, tip);
    if (changed) {
      *out = value;
      overlays_.sliding = true;
    }
    return changed;
  };

  // --- which one it is ---
  const ImVec2 at = ImGui::GetCursorScreenPos();
  constexpr char kBack[] = "    Back to Look";   // the arrow is drawn before the words
  const ImVec2 back_end(at.x + TextWidth(fonts_.body, kBack) + px(20), at.y + px(26));
  if (TextButton("##overlays", kBack, at, back_end, "To the picture's values and the other overlays")) overlays_.shown = 0;
  NoteBox("overlay:back");
  {
    const float x = at.x + px(10), y = std::round((at.y + back_end.y) * 0.5f);
    const ImU32 ink = ImGui::IsMouseHoveringRect(at, back_end) ? color::kText : color::kTextDim;
    list->AddLine(ImVec2(x, y), ImVec2(x + px(9), y), ink, px(1.4f));
    const ImVec2 head[] = {ImVec2(x + px(4), y - px(4)), ImVec2(x, y), ImVec2(x + px(4), y + px(4))};
    list->AddPolyline(head, 3, ink, 0, px(1.4f));
  }
  if (IconButton("##remove-overlay", Icon::Close, ImVec2(at.x + row_width_ - px(26), at.y), px(26), "Take it out of the film", ShortcutText(*FindAction("unkey")))) {
    RemoveShownOverlay();
    return true;
  }
  NoteBox("overlay:remove");
  TapeStrip(list, ImVec2(at.x, at.y + px(38)), ImVec2(at.x + px(5), at.y + px(78)), Tape(TintOf(overlay.look.kind)), px(1.5f));
  DrawTextFit(list, fonts_.title, ImVec2(at.x + px(16), at.y + px(36)), row_width_ - px(16), color::kText, OverlayTitle(overlay));
  const std::string when = std::string(info.label) + ", " + FormatTimecode(overlay.first, fps) + (overlay.to_end ? " to the end" : Format(", %.1f s", static_cast<double>(overlay.length) / fps));
  DrawTextFit(list, fonts_.caption, ImVec2(at.x + px(16), at.y + px(64)), row_width_ - px(16), color::kTextFaint, when);
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(88)));
  // What keeps it from showing, if anything does.
  const std::string problem = host_->OverlayProblem();
  const bool inside = frame >= overlay.first && frame < overlay.first + overlay.length;
  const std::string note = !problem.empty() ? "It does not show: " + problem + "."
                           : Holds(OverlaysWaiting(shot, doc_->time()), id)
                               ? "Four overlays show at once, and four are under this one here. Move it, or take one of them away."
                           : !inside ? "The playhead is outside it." : std::string();
  if (!note.empty()) {
    const ImVec2 note_at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, note_at.x, note_at.y, row_width_, note.c_str(), inside || !problem.empty() ? color::Accent() : color::kTextFaint);
    boxes_["overlay:note"] = Rect{note_at.x, note_at.y, row_width_, ImGui::GetCursorScreenPos().y - note_at.y};
    ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y + px(8)));
  }
  ImGui::Dummy(ImVec2(row_width_, 0));

  // --- its look: a ready-made one, or one of the person's own ---
  label_indent_ = KeyGutter();   // every name starts where the amount's does, after its key diamond
  const std::vector<OwnOverlay> own = OwnOverlays();
  {
    const ReadyOverlayList ready = ReadyOverlays(info.kind);
    std::vector<DropdownOption> options;
    std::vector<std::pair<OverlayLook, std::pair<std::string, bool>>> looks;
    int current = 0;
    const auto offer = [&](const OverlayLook& look, const std::string& key, bool mine, const std::string& label) {
      looks.push_back({look, {key, mine}});
      options.push_back({static_cast<int>(looks.size()), label, mine ? "Mine" : ""});
      if (overlay.ready == key && overlay.ready_own == mine) current = static_cast<int>(looks.size());
    };
    for (const ReadyOverlay& one : ready) offer(one.look, one.id, false, one.label);
    for (const OwnOverlay& one : own) {
      if (one.look.kind == info.kind) offer(one.look, one.name, true, one.name);
    }
    int chosen = current;
    if (DropdownField("overlay:look", "Look", options, current, info.tip, &chosen) && chosen > 0) {
      if (Overlay* change = edit("Overlay's look")) {
        const auto& [look, key] = looks[static_cast<size_t>(chosen - 1)];
        change->look = look;
        change->ready = key.first;
        change->ready_own = key.second;
      }
    }
  }

  // --- how much of it shows, keyed as a value of the Look page is ---
  {
    const std::vector<LookKey>& keys = overlay.amount_keys;
    const bool here = std::any_of(keys.begin(), keys.end(), [&](const LookKey& key) { return key.frame == frame; });
    const bool mark = KeyMark("##amount-key", "overlay:key", here ? 2 : keys.empty() ? 0 : 1,
                              here ? "A key is here: click to take it away" : "Key the amount at the playhead: it then changes over the film from key to key");
    float amount = OverlayAmountAt(overlay, doc_->time());
    const bool set = slider("Amount", "amount", amount, 0, 100, Format("%.0f%%", amount), "How much of it shows", &amount);
    if (set) {
      if (Overlay* change = edit(keys.empty() ? "Overlay's amount" : "Key overlay's amount", "overlay-amount")) {
        if (keys.empty()) change->amount = std::round(amount);
        else SetLookKey(&change->amount_keys, frame, std::round(amount));
      }
    } else if (mark) {
      if (Overlay* change = edit(here ? "Remove key of overlay's amount" : "Key overlay's amount")) {
        if (here) {
          RemoveOverlayKey(change, frame);
        } else {
          if (BentAt(change->amount_keys, frame)) InsertLookKey(&change->amount_keys, frame);   // its curve runs on as it did
          SetLookKey(&change->amount_keys, frame, amount);
        }
      }
    }
  }

  // --- the kind's own values and colours ---
  for (int i = 0; i < info.values; ++i) {
    const OverlayValue& value = info.value[i];
    float now = overlay.look.value[i];
    ImGui::PushID(i);
    bool set = false;
    if (value.low == 0 && value.high == 1 && value.decimals == 0) {
      const ImVec2 top = ImGui::GetCursorScreenPos();
      bool on = now > 0.5f;
      set = ToggleField(value.label, &on);
      about(top, value.id, value.tip);
      now = on ? 1.0f : 0.0f;
    } else {
      set = slider(value.label, value.id, now, value.low, value.high, ValueText(value, now), value.tip, &now);
    }
    ImGui::PopID();
    if (!set) continue;
    if (Overlay* change = edit(std::string("Overlay's ") + value.label, std::string("overlay-") + value.id)) {
      change->look.value[i] = now;
      ClampOverlayLook(change->look);
    }
  }
  for (int c = 0; c < 2; ++c) {
    if (!info.colour_label[c]) continue;
    const ImVec2 top = ImGui::GetCursorScreenPos();
    RowLabel(info.colour_label[c]);
    const ImVec2 box = ImGui::GetCursorScreenPos();
    float rgb[3] = {overlay.look.colour[c][0], overlay.look.colour[c][1], overlay.look.colour[c][2]};
    ImGui::PushID(c);
    ImGui::SetCursorScreenPos(ImVec2(box.x, box.y + px(2)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, px(4));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(px(6), std::max(0.0f, (px(24) - ImGui::GetFontSize()) * 0.5f)));
    const bool set = ImGui::ColorEdit3("##colour", rgb, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_PickerHueWheel);
    ImGui::PopStyleVar(2);
    NoteBox(c ? "overlay:colour2" : "overlay:colour");
    ImGui::PopID();
    if (set) {
      if (Overlay* change = edit("Overlay's colour", c ? "overlay-colour2" : "overlay-colour")) {
        std::copy(rgb, rgb + 3, change->look.colour[c]);
        ClampOverlayLook(change->look);
      }
      overlays_.sliding = true;
    }
    ImGui::SetCursorScreenPos(ImVec2(top.x, top.y + px(34)));
    ImGui::Dummy(ImVec2(row_width_, 0));
  }

  // --- its time ---
  Section("Time", false);
  const float seconds = 1.0f / static_cast<float>(fps);
  const float run = static_cast<float>(OverlayRun(overlay)) * seconds;
  float value = 0;
  const float fade_in = static_cast<float>(overlay.fade_in) * seconds, fade_out = static_cast<float>(overlay.fade_out) * seconds;
  const float longest = std::min(run, 5.0f);
  if (slider("Fade in", "fade-in", fade_in, 0, longest, Format("%.1f s", fade_in), "How long it takes to come. The upper left corner of its bar does the same", &value)) {
    if (Overlay* change = edit("Overlay's fade in", "overlay-fade-in")) SetOverlayFades(change, static_cast<int>(std::lround(value * static_cast<float>(fps))), change->fade_out);
  }
  if (slider("Fade out", "fade-out", fade_out, 0, longest, Format("%.1f s", fade_out), "How long it takes to go. The upper right corner of its bar does the same", &value)) {
    if (Overlay* change = edit("Overlay's fade out", "overlay-fade-out")) SetOverlayFades(change, change->fade_in, static_cast<int>(std::lround(value * static_cast<float>(fps))));
  }
  if (slider("Speed", "speed", overlay.look.speed, kOverlaySpeedLow, kOverlaySpeedHigh, Format("%.2f\xC3\x97", overlay.look.speed),
             info.kind == OverlayKind::Ink ? "How fast it grows. At 1 it is done on its last frame" : "How fast it moves. 0 holds it still", &value)) {
    if (Overlay* change = edit("Overlay's speed", "overlay-speed")) change->look.speed = std::round(value * 20.0f) / 20.0f;
  }
  {
    const ImVec2 top = ImGui::GetCursorScreenPos();
    bool to_end = overlay.to_end;
    const bool set = ToggleField("To the end", &to_end);
    about(top, "to-end", "It lasts as long as the film does, also when the film is made longer");
    if (set) {
      if (Overlay* change = edit(to_end ? "Overlay to the end" : "Overlay not to the end")) change->to_end = to_end;
      doc_->KeepClipsToTheEnd();
    }
  }

  // --- how it lies over the picture ---
  Section("Over the picture", false);
  {
    constexpr const char* kDoes[kOverlayBlends] = {"Its light is added", "Its light, softer", "It darkens", "It lies on top"};
    std::vector<DropdownOption> options;
    for (int i = 0; i < kOverlayBlends; ++i) options.push_back({i, OverlayBlendLabel(static_cast<OverlayBlend>(i)), kDoes[i]});
    int chosen = static_cast<int>(overlay.look.blend);
    if (DropdownField("overlay:blend", "Laid over", options, chosen, std::string("How it is laid over the picture. Usual for this kind: ") + OverlayBlendLabel(info.blend), &chosen)) {
      if (Overlay* change = edit("Overlay's blend")) change->look.blend = static_cast<OverlayBlend>(chosen);
    }
    bool across = overlay.mirror_x, down = overlay.mirror_y;
    if (ToggleField("Mirror", &across)) {
      if (Overlay* change = edit("Mirror overlay")) change->mirror_x = across;
    }
    boxes_["overlay:mirror"] = field_box_;
    if (ToggleField("Upside down", &down)) {
      if (Overlay* change = edit("Turn overlay upside down")) change->mirror_y = down;
    }
    boxes_["overlay:upside-down"] = field_box_;
    const ImVec2 top = ImGui::GetCursorScreenPos();
    RowLabel("Variation");
    const ImVec2 box = ImGui::GetCursorScreenPos();
    const std::string number = std::to_string(overlay.variation);
    if (TextButton("##shuffle", "Shuffle", box, ImVec2(top.x + row_width_ - px(48), box.y + px(28)), "The same look, drawn anew: another shape, other specks, other lines")) ShuffleOverlay();
    NoteBox("overlay:shuffle");
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(top.x + row_width_ - TextWidth(fonts_.caption, number), box.y + std::round((px(28) - fonts_.caption->FontSize) * 0.5f)),
                  color::kTextFaint, number.c_str());
    ImGui::SetCursorScreenPos(ImVec2(top.x, top.y + px(40)));
    ImGui::Dummy(ImVec2(row_width_, 0));
  }

  // --- back to its ready-made look, and kept as one of the person's own ---
  label_indent_ = 0;
  const OverlayLook back = ReadyLookOf(overlay, own);
  const ImVec2 foot = ImGui::GetCursorScreenPos();
  const float mid = foot.x + row_width_ * 0.5f;
  EtchH(list, foot.x, foot.x + row_width_, foot.y);
  const float by = foot.y + px(10);
  const bool changed = !SameLook(back, overlay.look);
  if (TextButton("##overlay-reset", "Reset look", ImVec2(foot.x, by), ImVec2(mid - px(3), by + px(30)),
                 changed ? "Back to " + OverlayTitle(overlay) + " as it was" : "It is as " + OverlayTitle(overlay) + " was") && changed) {
    if (Overlay* change = edit("Reset overlay")) change->look = back;
  }
  NoteBox("overlay:reset");
  if (TextButton("##overlay-keep", "Save look\xE2\x80\xA6", ImVec2(mid + px(3), by), ImVec2(foot.x + row_width_, by + px(30)), "Keep it under a name, for this and other films")) {
    overlays_.keeping = !overlays_.keeping;
    strncpy_s(overlays_.name, overlay.ready_own ? overlay.ready.c_str() : "", _TRUNCATE);
    overlays_.keep_focus = true;
  }
  NoteBox("overlay:save");
  float y = by + px(36);
  if (overlays_.keeping) {
    const ImVec2 min(foot.x, y), max(foot.x + row_width_ - px(66), y + px(28));
    Recessed(list, min, max, px(5), color::kInset);
    ImGui::SetCursorScreenPos(min);
    PushWellStyle(px(8), px(28));
    ImGui::SetNextItemWidth(max.x - min.x);
    if (std::exchange(overlays_.keep_focus, false)) ImGui::SetKeyboardFocusHere();
    const bool enter = ImGui::InputTextWithHint("##overlay-name", "Its name", overlays_.name, sizeof(overlays_.name), ImGuiInputTextFlags_EnterReturnsTrue);
    PopWellStyle();
    NoteBox("overlay:name");
    const bool save = TextButton("##overlay-save", "Save", ImVec2(max.x + px(6), y), ImVec2(foot.x + row_width_, y + px(28)), "");
    NoteBox("overlay:save-name");
    if (enter || save) {
      OwnOverlay one;
      one.name = overlays_.name;
      one.look = overlay.look;
      one.seconds = overlay.to_end ? 0.0f : run;
      std::vector<OwnOverlay> next = own;
      if (!KeepOwnOverlay(&next, one)) {
        Notify(next.size() >= kMostOwnOverlays ? "There are as many looks of your own as can be kept." : "Give the look a name first.", 2);
      } else if (SaveOwnOverlays(next)) {
        overlays_.keeping = false;
        std::string name = one.name;
        for (const OwnOverlay& kept : next) {   // as it was kept, without the blanks around it
          if (FindOwnOverlay({kept}, one.name)) name = kept.name;
        }
        if (Overlay* change = edit("Overlay's look")) {
          change->ready = name;
          change->ready_own = true;
        }
        Notify(name + " is among your looks: + offers it in every film.", 1);
      }
    }
    y += px(34);
  } else if (overlay.ready_own && FindOwnOverlay(own, overlay.ready)) {
    if (TextButton("##overlay-forget", ("Forget " + overlay.ready).c_str(), ImVec2(foot.x, y), ImVec2(foot.x + row_width_, y + px(28)),
                   "Take it out of your looks. The overlays made of it stay as they are")) {
      std::vector<OwnOverlay> next = own;
      next.erase(next.begin() + (FindOwnOverlay(next, overlay.ready) - next.data()));
      if (SaveOwnOverlays(next)) Notify(overlay.ready + " is no longer among your looks.", 1);
    }
    NoteBox("overlay:forget");
    y += px(34);
  }
  ImGui::SetCursorScreenPos(ImVec2(foot.x, y));
  ImGui::Dummy(ImVec2(row_width_, 0));

  // A drag of a slider or in a colour's picker is one step of undo: it ends when the button is let go.
  if (overlays_.sliding && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    doc_->EndGesture();
    overlays_.sliding = false;
  }
  return true;
}

// --- the timeline --------------------------------------------------------------------------------------

// The bar held: once a frame, from what it was when it was taken, so that nothing is lost on the way.
void DirectorUi::DragOverlay(float lane_w, float span) {
  OverlaysUi& ui = overlays_;
  if (ui.drag == kNone) return;
  const Shot& shot = doc_->shot();
  const Overlay* now = OverlayOf(shot, ui.grabbed.id);
  if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || !now) {
    if (ui.moved) doc_->EndGesture();
    ui.drag = kNone;
    return;
  }
  const float far = ImGui::GetIO().MousePos.x - ui.press_x;
  ImGui::SetMouseCursor(ui.drag == kMove ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_ResizeEW);
  if (!ui.moved && std::fabs(far) < px(3)) return;
  ui.moved = true;
  const int by = static_cast<int>(std::lround(far / std::max(1.0f, lane_w) * span));
  const Overlay& was = ui.grabbed;
  const int end = was.first + was.length;
  // What a dragged clip lands on, and the other overlays' ends. Alt held: where the pointer says.
  std::vector<int> edges;
  if (!ImGui::GetIO().KeyAlt) {
    edges = SnapEdges(shot, doc_->playhead(), std::max(1, doc_->film().fps), 0, -1, -1, -1, ActorPlansNow());
    for (const Overlay& other : shot.overlays) {
      if (other.id != was.id) edges.insert(edges.end(), {other.first, other.first + other.length});
    }
    std::sort(edges.begin(), edges.end());
  }
  const double reach = static_cast<double>(px(8)) * span / std::max(1.0f, lane_w);
  Overlay next = was;
  if (ui.drag == kMove) {
    const int start = SnapBlock(was.first + by, was.length, edges, reach, &snap_line_);
    MoveOverlay(&next, std::clamp(start, 0, std::max(0, was.to_end ? end - 1 : shot.length - was.length)));
    if (was.to_end) SetOverlaySpan(&next, next.first, end);
  } else if (ui.drag == kStart) {
    SetOverlaySpan(&next, std::clamp(SnapFrame(was.first + by, edges, reach, &snap_line_), 0, end - 1), end);
  } else if (ui.drag == kEnd) {
    next.to_end = false;
    SetOverlaySpan(&next, was.first, std::clamp(SnapFrame(end + by, edges, reach, &snap_line_), was.first + 1, std::max(was.first + 1, shot.length)));
  } else if (ui.drag == kFadeIn) {
    SetOverlayFades(&next, was.fade_in + by, was.fade_out);
  } else {
    SetOverlayFades(&next, was.fade_in, was.fade_out - by);
  }
  if (SamePlace(next, *now)) return;
  const char* label = ui.drag == kMove ? "Move overlay" : ui.drag == kFadeIn || ui.drag == kFadeOut ? "Fade overlay" : "Change overlay's length";
  if (Overlay* change = EditOverlay(was.id, label, kDragged)) *change = std::move(next);
}

// A bar for each overlay, the one laid over the others in the row above theirs, and a row for the keys of one's amount.
void DirectorUi::OverlayTrackRows(ImDrawList* rows, float left, float header, float width, float row, float lane_x, float lane_w, float span) {
  if (doc_->shot().overlays.empty()) {
    overlays_.drag = kNone;
    return;
  }
  DragOverlay(lane_w, span);
  const Shot& shot = doc_->shot();
  const std::vector<int> places = OverlayRows(shot), waiting = OverlaysWaiting(shot, doc_->time());
  const int count = *std::max_element(places.begin(), places.end()) + 1;
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const auto x_of = [&](double frame) { return std::round(lane_x + lane_w * static_cast<float>(frame) / span); };
  const float r = px(3.5f);
  int menu_for = 0;
  for (int line = count - 1; line >= 0; --line) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushID("overlay-row");
    ImGui::PushID(line);
    const bool top = line == count - 1;
    const ImVec2 plus(at.x + header - px(29), at.y + std::round((row - px(24)) * 0.5f));
    if (ImGui::InvisibleButton("##head", ImVec2(header, row))) {
      overlays_.shown = 0;
      page_ = Page::Look;
      panels_.right = true;
      overlays_.ask_add = top && mouse.x >= plus.x && mouse.x < plus.x + px(24);
    }
    const bool head_hovered = ImGui::IsItemHovered();
    NoteBox("overlay-track:" + std::to_string(line));
    ImGui::SameLine(0, 0);
    ImGui::InvisibleButton("##lane", ImVec2(std::max(1.0f, width - header), row));
    const bool hovered = ImGui::IsItemHovered(), activated = ImGui::IsItemActivated(), active = ImGui::IsItemActive();
    const bool right = ImGui::IsItemClicked(ImGuiMouseButton_Right);
    ImGui::PopID();
    ImGui::PopID();

    // The bar under the pointer, and which part of it: a corner is its fade, an end its length, the rest moves it.
    const auto bar = [&](const Overlay& one) {
      const float x0 = x_of(one.first);
      return Rect{x0, at.y + px(4), std::max(px(3), x_of(one.first + one.length) - x0), row - px(9)};
    };
    // Where the grip of a fade is: no fade has it in the corner.
    const auto grip = [&](const Overlay& one, const Rect& b, bool in) {
      const float frames = static_cast<float>(in ? std::max(0, one.fade_in - one.skip) : std::max(0, one.fade_out - (OverlayRun(one) - one.skip - one.length)));
      const float reach = std::min(b.w - r, std::max(r, frames * lane_w / span));
      return ImVec2(in ? b.x + reach : b.right() - reach, b.y + r);
    };
    int under = 0, part = kNone;
    for (size_t i = 0; (hovered || activated) && overlays_.drag == kNone && i < shot.overlays.size(); ++i) {
      const Overlay& one = shot.overlays[i];
      const Rect b = bar(one);
      if (places[i] != line || mouse.x < b.x - px(2) || mouse.x > b.right() + px(2)) continue;
      under = one.id;
      part = kMove;
      if (b.w < px(16)) continue;
      const ImVec2 in = grip(one, b, true), out = grip(one, b, false);
      if (mouse.y < b.y + b.h * 0.45f && std::fabs(mouse.x - in.x) <= px(6)) part = kFadeIn;
      else if (mouse.y < b.y + b.h * 0.45f && std::fabs(mouse.x - out.x) <= px(6)) part = kFadeOut;
      else if (mouse.x <= b.x + px(6)) part = kStart;
      else if (mouse.x >= b.right() - px(6)) part = kEnd;
    }
    if (activated || right) {
      StopPlayback();
      if (const Overlay* one = under ? OverlayOf(shot, under) : nullptr) {
        overlays_.grabbed = *one;
        overlays_.press_x = mouse.x;
        overlays_.moved = false;
        overlays_.drag = right ? kNone : part;
        TakeOverlay(under);
        if (right) menu_for = under;
      } else {
        overlays_.focus = false;
      }
    }
    if (active && overlays_.drag == kNone && !overlays_.focus) {
      doc_->SetPlayhead(std::clamp(static_cast<int>(std::lround((mouse.x - lane_x) / lane_w * span)), 0, std::max(0, shot.length - 1)));
    }
    if (under && overlays_.drag == kNone) {
      ImGui::SetMouseCursor(part == kMove ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_ResizeEW);
      const Overlay* one = OverlayOf(shot, under);
      Tooltip(part == kFadeIn    ? std::string("Drag to fade it in")
              : part == kFadeOut ? std::string("Drag to fade it out")
              : part != kMove    ? std::string("Drag to make it longer or shorter")
                                 : OverlayTitle(*one) + ", " + OverlayInfo(one->look.kind).label +
                                       ". Drag to move it, its ends for its length, its upper corners to fade it. Right-click for more." +
                                       (Holds(waiting, under) ? " It does not show at the playhead: four show at once." : ""),
              {});
    }

    // The name plate, and the lane.
    RowPlate(rows, ImVec2(at.x + px(6), at.y + px(1)), ImVec2(at.x + header - px(6), at.y + row - px(1)), false, head_hovered || hovered);
    DrawIcon(rows, Icon::Look, ImVec2(at.x + px(34), at.y + row * 0.5f), px(15), color::kTextDim);
    DrawTextFit(rows, fonts_.body, ImVec2(at.x + px(50), at.y + std::round((row - fonts_.body->FontSize) * 0.5f)), header - px(84), Hex(0xC8C8C8),
                top ? "Overlays" : "Overlays " + std::to_string(count - line));
    if (top) {
      const bool over = head_hovered && mouse.x >= plus.x && mouse.x < plus.x + px(24);
      DrawIcon(rows, Icon::Plus, ImVec2(plus.x + px(12), at.y + row * 0.5f), px(15), over ? color::kText : color::kTextDim);
      if (over) Tooltip("Add an overlay at the playhead", {});
    }
    const ImVec2 lane_min(left + header + Pixel(), at.y), lane_max(left + width, at.y + row);
    if (head_hovered || hovered) rows->AddRectFilled(lane_min, lane_max, Hex(0x181818));
    HLine(rows, lane_min.x, lane_max.x, at.y + row - Pixel(), Hex(0x0B0B0B));

    rows->PushClipRect(lane_min, lane_max, true);
    for (size_t i = 0; i < shot.overlays.size(); ++i) {
      if (places[i] != line) continue;
      const Overlay& one = shot.overlays[i];
      const Rect b = bar(one);
      const ImVec2 min(b.x, b.y), max(b.right(), b.bottom());
      const bool picked = overlays_.shown == one.id && page_ == Page::Look, lit = picked || under == one.id, waits = Holds(waiting, one.id);
      const ImU32 tape = Tape(TintOf(one.look.kind));
      boxes_["overlay-bar:" + std::to_string(one.id)] = b;
      SoftShadow(rows, min, max, px(4), px(2.5f), 66);
      FillV(rows, min, max, Blend(Hex(0x262626), tape, waits ? 0.14f : lit ? 0.62f : 0.46f), Blend(Hex(0x1C1C1C), tape, waits ? 0.10f : lit ? 0.46f : 0.32f), px(4));
      // What a fade takes of it is dark: a corner cut off by the line the fade runs along.
      const ImVec2 in = grip(one, b, true), out = grip(one, b, false);
      if (in.x > b.x + r + Pixel()) rows->AddTriangleFilled(min, ImVec2(in.x, b.y), ImVec2(b.x, b.bottom()), Hex(0x101010, 170));
      if (out.x < b.right() - r - Pixel()) rows->AddTriangleFilled(ImVec2(max.x, b.y), max, ImVec2(out.x, b.y), Hex(0x101010, 170));
      rows->AddRect(min, max, picked ? color::Accent() : Hex(0x080808), px(4), 0, picked ? std::max(1.0f, px(1.5f)) : Pixel());
      if (b.w > px(26)) {
        rows->PushClipRect(ImVec2(min.x + px(2), min.y), ImVec2(max.x - px(7), max.y), true);
        rows->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(std::max(min.x, lane_min.x) + px(9), std::round((min.y + max.y - fonts_.caption->FontSize) * 0.5f)),
                      waits ? color::kTextDim : lit ? color::kText : Hex(0xDADADA), OverlayTitle(one).c_str());
        rows->PopClipRect();
      }
      if (b.w >= px(16) && lit) {
        for (const ImVec2& c : {in, out}) {
          rows->AddCircleFilled(c, r + Pixel(), Hex(0x000000, 160), 12);
          rows->AddCircleFilled(c, r, Hex(0xE8E8E8), 12);
        }
        boxes_["overlay-fade-in"] = Rect{in.x - r, in.y - r, r * 2, r * 2};
        boxes_["overlay-fade-out"] = Rect{out.x - r, out.y - r, r * 2, r * 2};
      }
    }
    rows->PopClipRect();
  }

  // The amount's keys, a row for each overlay that has them.
  std::vector<int> keyed;
  for (const Overlay& one : shot.overlays) {
    if (!one.amount_keys.empty()) keyed.push_back(one.id);
  }
  for (const int id : keyed) {
    const Overlay* one = OverlayOf(doc_->shot(), id);
    if (!one) continue;
    std::vector<int> frames;
    for (const LookKey& key : one->amount_keys) frames.push_back(key.frame);
    const std::string tail = std::to_string(id), label = OverlayTitle(*one) + " amount";
    const KeyRowDid did = ValueKeyRow(rows, OverlayKeyList(id), "overlay-keys:" + tail, "overlay-key:" + tail, label.c_str(), frames, {}, left, header,
                                      width, row, lane_x, lane_w, span);
    if (did.head) TakeOverlay(id);
    if (did.to >= 0) {
      if (Overlay* change = EditOverlay(id, "Move key of overlay's amount", "drag-value-key")) {
        for (LookKey& key : change->amount_keys) {
          if (key.frame == did.from) key.frame = did.to;
        }
        std::sort(change->amount_keys.begin(), change->amount_keys.end(), [](const LookKey& a, const LookKey& b) { return a.frame < b.frame; });
      }
    }
    if (did.ended) doc_->EndGesture();
    if (did.removed >= 0) {
      if (Overlay* change = EditOverlay(id, "Remove key of overlay's amount")) RemoveOverlayKey(change, did.removed);
      Notify("Key removed. Ctrl+Z brings it back.", 1);
    }
  }

  // A bar's menu, on the overlay picked.
  if (menu_for) ImGui::OpenPopup(kBarPopup);
  if (BeginOverlayPopup(kBarPopup)) {
    if (const Overlay* found = ShownOverlay()) {
      const Overlay one = *found;
      const int at = doc_->playhead();
      const auto keys = [&](const char* action) { return ShortcutText(*FindAction(action)); };
      if (MenuRow("Duplicate", keys("duplicate-actor").c_str())) DuplicateOverlay();
      NoteBox("overlay-menu:duplicate");
      if (MenuRow("Copy", keys("copy-performances").c_str())) CopyOverlay();
      NoteBox("overlay-menu:copy");
      if (MenuRow("Split at the playhead", nullptr, false, at > one.first && at < one.first + one.length)) SplitShownOverlay();
      NoteBox("overlay-menu:split");
      if (MenuRow("Shuffle")) ShuffleOverlay();
      NoteBox("overlay-menu:shuffle");
      ImGui::Separator();
      // Tried on a copy first: an undo step is made only for a change.
      Shot tried;
      tried.overlays = doc_->shot().overlays;
      for (const int step : {1, -1}) {
        Shot after = tried;
        const bool can = RaiseOverlay(&after, one.id, step);
        if (MenuRow(step > 0 ? "Lay it over the next one" : "Lay it under the next one", nullptr, false, can)) RaiseOverlay(doc_->EditShot("Overlays' order"), one.id, step);
        NoteBox(step > 0 ? "overlay-menu:over" : "overlay-menu:under");
      }
      ImGui::Separator();
      if (MenuRow("Remove", keys("unkey").c_str())) RemoveShownOverlay();
      NoteBox("overlay-menu:remove");
    } else {
      ImGui::CloseCurrentPopup();
    }
    EndOverlayPopup();
  }
}

}  // namespace gta6d::ui
