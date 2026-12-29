// The time of day on the World page: one hour for the whole film, or keys of it on the timeline (core/day_time.h). Both
// are edits of the film, with their undo steps.

#include <cmath>
#include <string>

#include "core/day_time.h"
#include "core/recorded_sky.h"
#include "ui/director_ui.h"

namespace gta6d::ui {

void DirectorUi::SetHourHere(float hour, bool slides) {
  if (doc_->shot().hour_keys.empty()) {
    doc_->SetHour(hour, host_->Get(Knob::WorldHour), slides ? "world-hour" : "");
    host_->Set(Knob::WorldHour, hour);   // a clock that runs has gone on from it since
  } else {
    Shot* edit = doc_->EditShot("Key time of day", slides ? "look-key" : "");
    SetLookKey(&edit->hour_keys, doc_->playhead(), ClampLookValue(LookChannel::Hour, hour));
  }
  if (slides) look_sliding_ = true;
}

void DirectorUi::ClearHourKeys(float stays) {
  constexpr char kName[] = "Remove the keys of the time of day";
  doc_->EditShot(kName, "clear-hours")->hour_keys.clear();
  // Without them the film is in the hour of its recording again; one without that stays in the hour it is.
  if (doc_->film().world.hour >= 0 || !HasRecordedHour(doc_->shot())) doc_->EditFilm(kName, "clear-hours")->world.hour = ClockHour(stays);
  doc_->EndGesture();
}

// The light of a day by name, under the slider: a click sets the hour, or keys it at the playhead of a film that has keys.
void DirectorUi::DrawDayMoments() {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float gap = px(6), height = px(28);
  const bool keyed = !doc_->shot().hour_keys.empty();
  constexpr int kInFirst = 2;
  for (int first = 0; first < kDayMomentCount; first += first == 0 ? kInFirst : kDayMomentCount) {
    const int count = first == 0 ? kInFirst : kDayMomentCount - kInFirst;
    // As wide as their words need, over the whole row.
    float words[kDayMomentCount] = {};
    float all = 0;
    for (int i = 0; i < count; ++i) all += words[i] = TextWidth(fonts_.body, kDayMoments[first + i].name);
    const float room = (row_width_ - gap * static_cast<float>(count - 1) - all) / static_cast<float>(count);
    ImVec2 min(at.x, at.y + (first == 0 ? 0.0f : height + gap));
    for (int i = 0; i < count; ++i) {
      const DayMoment& moment = kDayMoments[first + i];
      const float right = i + 1 == count ? at.x + row_width_ : std::round(min.x + words[i] + room);
      ImGui::PushID(first + i);
      if (TextButton("##moment", moment.name, min, ImVec2(right, min.y + height),
                     std::string(moment.tip) + (keyed ? ". Keyed at the playhead" : ""))) {
        SetHourHere(moment.hour, false);
      }
      NoteBox(std::string("world:moment:") + moment.name);
      ImGui::PopID();
      min.x = right + gap;
    }
  }
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + (height + gap) * 2.0f));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

}  // namespace gta6d::ui
