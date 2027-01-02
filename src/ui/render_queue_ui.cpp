// The render queue (core/render_queue.h): the scenes that wait to be made into videos, and the button that makes them
// all, one after another. File > Render queue, and "Add to queue" in Export video's window.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include "core/joined_video.h"
#include "core/render_queue.h"
#include "imgui_internal.h"
#include "ui/director_ui.h"
#include "ui/files.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {

namespace {

// The end of a folder's path, which is the part that tells one from another: "GTA6 Director\\Videos" of a long one.
std::string FolderEnd(const std::string& folder) {
  std::string end = folder;
  while (!end.empty() && (end.back() == '/' || end.back() == '\\')) end.pop_back();
  size_t at = end.find_last_of("/\\");
  if (at != std::string::npos && at > 0) at = end.find_last_of("/\\", at - 1);
  return at == std::string::npos ? end : end.substr(at + 1);
}

// The window the list being drawn is in.
Rect QueuePanel() {
  const ImGuiWindow* window = ImGui::GetCurrentWindowRead()->RootWindow;
  return Rect{window->Pos.x, window->Pos.y, window->Size.x, window->Size.y};
}

}  // namespace

int DirectorUi::QueueWaiting() const {
  const auto queue = host_->Queue();
  return queue ? queue->queue.Count(RenderState::Waiting) : 0;
}

void DirectorUi::OpenRenderQueue() {
  if (!host_->Queue()) {
    Notify("There is no render queue here.", 2);
    return;
  }
  if (queue_open_) {   // the menu or the action again closes it, as the other small windows' do
    queue_open_ = false;
    return;
  }
  queue_open_ = true;
  queue_focus_ = true;
  queue_picking_ = false;
  if (std::string why; !host_->QueueInHand(&why) && !why.empty()) Notify(why, 2);   // what it shows is not what waits
}

// What an export of this window's choices is, with what this host cannot do left out.
ExportSettings DirectorUi::ExportAsked() const {
  const VideoNow video = host_->VideoState();
  ExportSettings settings = settings_.video;
  if (const Item* camera = Camera(); export_phone_range_ && camera && IsPhoneTake(*camera)) settings.range = ExportRange::CameraKeys;
  if (!host_->StillState().supersample) settings.supersample = 1.0f;   // only the game draws larger
  if (!video.finer) {
    settings.samples = 1;
    settings.lens = 0;
    settings.shutter = 0.0f;
    settings.from_look = false;
  }
  if (const Item* camera = Camera(); camera && camera->phone_overlay) settings.lens = 0;   // the viewfinder is in every frame
  if (!video.finer || !video.can_layer) settings.separate = false;
  if (!OverlaysToExport()) settings.layers.overlays = false;
  // Those of another scene are no one in this one.
  auto& who = settings.layers.who;
  const auto& items = doc_->shot().items;
  who.erase(std::remove_if(who.begin(), who.end(),
                           [&](int id) { return std::none_of(items.begin(), items.end(), [&](const Item& one) { return one.id == id; }); }),
            who.end());
  if (settings.width == 0) {   // never chosen: what Export video's window begins with
    if (settings.height <= 0) settings.height = 1080;
    settings.width = settings.height * 16 / 9;
  }
  if (settings.folder.empty()) settings.folder = VideosFolder();
  return settings;
}

void DirectorUi::AddToQueue() {
  if (!host_->Queue()) {
    Notify("There is no render queue here.", 2);
    return;
  }
  StopPlayback();
  PutDownForAnExport();
  EndPlacing(true);   // one not there yet is not in the scene
  ForgetWhoOfAnotherFilm();
  std::string said;
  const bool added = host_->QueueOpenFilm(ExportAsked(), &said);
  Notify(said, added ? 1 : 2);
}

void DirectorUi::RunQueue() {
  std::string error;
  StopPlayback();
  if (catalog_open_) CloseCatalog();
  PutDownForAnExport();
  EndPlacing(true);
  if (!host_->QueueDo(QueueAct::Run, 0, &error)) {
    if (!error.empty()) error[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(error[0])));
    Notify(error + ".", 2);
    return;
  }
  export_open_ = still_open_ = false;
}

// One scene of the list, `width` wide from `min`: its name, what it is or how it went, and under the pointer what can be
// done with it.
// `first`: in one video, the scene whose size and rate it has too.
void DirectorUi::DrawQueueRow(const RenderJob& job, const RenderJob* first, int place, ImVec2 min, float width, float height) {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const ImVec2 max(min.x + width, min.y + height - Pixel());
  const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseHoveringRect(min, max);
  RowPlate(list, min, max, false, hovered);
  if (hovered) {
    // As it was added; or as its film's file has it, for one that never played.
    HoverScene(job.name, QueueFolder() + "\\" + std::to_string(job.id) + kFilmExtension, job.source,
               Rect{min.x, min.y, width, height}, QueuePanel());
  }
  ImGui::PushID(job.id);
  const bool ended = job.state == RenderState::Done || job.state == RenderState::Failed;
  float right = max.x - px(8);
  if (hovered) {
    const float y = min.y + px(4);
    const auto act = [&](const char* id, const char* label, const char* tip, QueueAct what) {
      if (CaptionButton(id, label, ImVec2(right, y), tip)) {
        std::string ignored;
        host_->QueueDo(what, job.id, &ignored);
      }
      right -= TextWidth(fonts_.caption, label) + px(14);
    };
    act("##remove", "Remove", "Takes it out of the queue. A video that was made stays where it is", QueueAct::Remove);
    if (ended) act("##again", "Render again", "It waits in the queue again", QueueAct::Again);
    act("##down", "Down", "Later in the queue", QueueAct::Down);
    act("##up", "Up", "Earlier in the queue", QueueAct::Up);
  } else {
    const char* state = job.state == RenderState::Done ? "Done" : job.state == RenderState::Failed ? "Not made" : "Waiting";
    const ImU32 colour = job.state == RenderState::Done ? color::kGo : job.state == RenderState::Failed ? color::kRecord : color::kTextFaint;
    const float w = TextWidth(fonts_.caption, state);
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(right - w, min.y + px(8)), colour, state);
    right -= w + px(12);
  }
  const float number = px(30);
  list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(min.x + px(10), min.y + px(8)), color::kTextFaint,
                std::to_string(place).c_str());
  DrawTextFit(list, fonts_.body, ImVec2(min.x + number, min.y + px(6)), right - min.x - number, color::kText, job.name);
  std::string line = job.note;
  if (job.state == RenderState::Waiting) {
    const ExportSettings s = first ? SettingsInOneVideo(first->settings, first->settings.fps, job.settings) : job.settings;
    const std::string what = s.format == ExportFormat::Sound ? "Sound alone (WAV), into " + FolderEnd(s.folder) :
                             std::to_string(s.width) + " x " + std::to_string(s.height) + ", " +
                             (s.fps > 0 ? std::to_string(s.fps) + " fps" : std::string("the film's rate")) + ", " +
                             std::string(ExportFormatLabel(s.format)) + (Separate(s) ? " with " + LayersWords(s.layers) : std::string()) +
                             ", into " + FolderEnd(s.folder);
    line = line.empty() ? what : line + " " + what;
  } else if (job.state == RenderState::Done && job.seconds > 0) {
    line += Format(", made in %.0f s", job.seconds);
  }
  DrawTextFit(list, fonts_.caption, ImVec2(min.x + number, min.y + px(27)), max.x - px(10) - min.x - number,
              job.state == RenderState::Failed ? color::kRecord : color::kTextFaint, line);
  ImGui::PopID();
}

// In one video, how a scene comes in after the one above it: a strip between their two rows.
void DirectorUi::DrawQueueJoin(const RenderJob& job, ImVec2 min, float width) {
  constexpr Choice kJoins[] = {{0, "Straight cut", "The scene begins where the one above ends"},
                               {1, "Crossfade", "The two scenes pass over into each other, their sound too"}};
  const float page_width = row_width_, page_share = label_share_;
  ImGui::PushID(job.id);
  const bool dragged = queue_fade_ == job.id;
  float seconds = dragged ? queue_fade_seconds_ : static_cast<float>(job.crossfade);
  ImGui::SetCursorScreenPos(ImVec2(min.x + px(30), min.y + px(3)));
  row_width_ = std::round((width - px(38)) * 0.56f);
  label_share_ = 0;
  const int join = ChoiceField("", kJoins, 2, seconds > 0 ? 1.0f : 0.0f);
  if (join >= 0 && (join == 1) != (seconds > 0)) host_->QueueCrossfade(job.id, join == 1 ? 1.0 : 0.0);
  if (seconds > 0) {
    const float left = min.x + px(30) + row_width_ + px(8);
    ImGui::SetCursorScreenPos(ImVec2(left, min.y + px(3)));
    row_width_ = min.x + width - px(8) - left;
    if (SliderField("", &seconds, static_cast<float>(kLeastCrossfade), static_cast<float>(kMostCrossfade), Format("%.1f s", seconds))) {
      queue_fade_ = job.id;
      queue_fade_seconds_ = std::max(static_cast<float>(kLeastCrossfade), std::round(seconds * 10.0f) / 10.0f);
    }
    if (ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y), ImVec2(field_box_.right(), field_box_.bottom()))) {
      Tooltip("How long the crossfade takes: at most half of the shorter scene", {});
    }
    if (dragged && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {   // written once, when it is let go
      host_->QueueCrossfade(job.id, queue_fade_seconds_);
      queue_fade_ = 0;
    }
  }
  ImGui::PopID();
  row_width_ = page_width;
  label_share_ = page_share;
}

// Under the list: whether all that wait become one video, and what that is called.
void DirectorUi::DrawOneVideo(const RenderQueue& queue, const Rect& row) {
  const float page_width = row_width_, page_share = label_share_;
  row_width_ = px(190);
  label_share_ = 0.42f;
  ImGui::SetCursorScreenPos(ImVec2(row.x, row.y));
  bool on = queue.one_video().on;
  if (ToggleField("One video", &on)) host_->QueueOneVideo(on, queue.one_video().name);
  if (ImGui::IsMouseHoveringRect(ImVec2(row.x, row.y), ImVec2(row.x + row_width_, row.bottom())) && ImGui::IsWindowHovered()) {
    Tooltip("All that wait are joined into one finished video, in the list's order. Its size, rate and quality are the first scene's, and it has no layers beside it", {});
  }
  row_width_ = page_width;
  label_share_ = page_share;
  if (!on || !queue.one_video().on) {
    queue_naming_ = false;
    return;
  }
  ImDrawList* list = ImGui::GetWindowDrawList();
  const char* label = "Name";
  const float text_y = row.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f);
  const float name_x = row.x + px(200);
  list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(name_x, text_y), color::kTextDim, label);
  const ImVec2 well_min(name_x + TextWidth(fonts_.body, label) + px(10), row.y), well_max(row.right(), row.y + px(28));
  if (!queue_naming_) queue_name_ = OneVideoName(queue);
  Recessed(list, well_min, well_max, px(5), color::kInset);
  ImGui::SetCursorScreenPos(well_min);
  ImGui::SetNextItemWidth(well_max.x - well_min.x);
  PushWellStyle(px(8), px(28));
  InputString("##one-video-name", &queue_name_);
  PopWellStyle();
  if (ImGui::IsItemActive()) {
    queue_naming_ = true;
    FocusRim(list, well_min, well_max, px(5));
  }
  if (ImGui::IsItemHovered()) Tooltip("What the video is called. Empty: after its first and last scene", {});
  if (queue_naming_ && ImGui::IsItemDeactivated()) {
    queue_naming_ = false;
    host_->QueueOneVideo(true, queue_name_);
  }
}

void DirectorUi::DrawRenderQueue() {
  if (!queue_open_) return;
  const auto now = host_->Queue();
  if (!now || now->running) {
    queue_open_ = false;
    return;
  }
  const RenderQueue& queue = now->queue;
  const float width = std::min(px(600), in_->width - px(40));
  const float height = std::min(px(470), in_->height - px(40));
  const ImVec2 anchor((layout_.left.w > 0 ? layout_.left.right() : 0.0f) + px(10) + width, layout_.picture.y + px(10));
  Rect content;
  const bool focus = queue_focus_;
  queue_focus_ = false;
  if (queue_picking_ && queue_films_read_ != scenes_.read) {
    queue_films_read_ = scenes_.read;
    queue_films_ = scenes_.list.films;
    std::sort(queue_films_.begin(), queue_films_.end(), [](const SavedFilm& a, const SavedFilm& b) {
      return SameName(a.project, b.project) ? NameBefore(a.name, b.name) : NameBefore(a.project, b.project);
    });
  }
  bool run = false;
  if (BeginPopOut("##render-queue", queue_picking_ ? "Add saved films to the queue" : "Render queue", ImVec2(width, height),
                  ImVec2(width, height), &queue_open_, focus, &content, &anchor)) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float caption = fonts_.caption->FontSize;
    const float button_y = ImGui::GetWindowPos().y + height - px(18) - px(32);
    const int waiting = queue.Count(RenderState::Waiting);
    // What the list has, or how many films are ticked.
    std::string summary = queue_picking_ ? std::to_string(queue_picks_.size()) + " of " + std::to_string(queue_films_.size()) + " ticked"
                                         : RenderQueueSummary(queue);
    if (summary.empty()) summary = "Empty";
    list->AddText(fonts_.caption, caption, ImVec2(content.x, content.y + px(2)), color::kTextDim, summary.c_str());
    if (queue_picking_) {
      const bool all = !queue_films_.empty() && queue_picks_.size() == queue_films_.size();
      if (CaptionButton("##all", all ? "Tick none" : "Tick all", ImVec2(content.right(), content.y - px(2)), {})) {
        queue_picks_.clear();
        if (!all) for (const SavedFilm& film : queue_films_) queue_picks_.insert(film.path);
      }
    } else if (queue.Count(RenderState::Done) > 0 &&
               CaptionButton("##clear-done", "Clear done", ImVec2(content.right(), content.y - px(2)), "Their videos stay where they are")) {
      std::string ignored;
      host_->QueueDo(QueueAct::ClearDone, 0, &ignored);
    }

    const ImVec2 box_min(content.x, content.y + caption + px(12));
    const float one_y = button_y - px(12) - px(28);
    const ImVec2 box_max(content.right(), queue_picking_ ? button_y - px(14) : one_y - px(10));
    if (!queue_picking_) DrawOneVideo(queue, Rect{content.x, one_y, content.w, px(28)});
    Recessed(list, box_min, box_max, px(6), color::kInset);
    const bool nothing = queue_picking_ ? queue_films_.empty() : queue.jobs().empty();
    if (nothing) {
      list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(box_min.x + px(14), box_min.y + px(14)), color::kTextDim,
                    queue_picking_ ? scenes_.working ? "Reading the folder..." : "No films saved yet."
                                   : "Add each scene here once you are happy with it, then render them all in one go: they are made "
                                     "one after another, each into its own video with the scene's name, or all into one.",
                    nullptr, box_max.x - box_min.x - px(28));
    } else {
      ImGui::SetCursorScreenPos(ImVec2(box_min.x + px(4), box_min.y + px(4)));
      ImGui::BeginChild(queue_picking_ ? "##picks" : "##jobs", ImVec2(box_max.x - box_min.x - px(8), box_max.y - box_min.y - px(8)), false,
                        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
      SmoothScrolling();
      ImDrawList* rows = ImGui::GetWindowDrawList();
      const float row_w = ImGui::GetContentRegionAvail().x;
      const float row_h = queue_picking_ ? px(32) : px(48);
      const ImVec2 origin = ImGui::GetCursorScreenPos();
      const size_t count = queue_picking_ ? queue_films_.size() : queue.jobs().size();
      float joins = 0;   // the strips between the rows so far
      if (queue_picking_) {
        // Clip saved-films list to visible viewport rows (OPT-19).
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(count), row_h);
        while (clipper.Step()) {
          for (int idx = clipper.DisplayStart; idx < clipper.DisplayEnd; ++idx) {
            const size_t i = static_cast<size_t>(idx);
            const ImVec2 min(origin.x, origin.y + row_h * static_cast<float>(i));
            const SavedFilm& film = queue_films_[i];
            const ImVec2 max(min.x + row_w, min.y + row_h - Pixel());
            ImGui::SetCursorScreenPos(min);
            ImGui::PushID(idx);
            const bool clicked = ImGui::InvisibleButton("##film", ImVec2(row_w, row_h));
            const bool hovered = ImGui::IsItemHovered();
            NoteBox("queue:pick:" + SceneName(film.project, film.name));
            ImGui::PopID();
            if (clicked && !queue_picks_.erase(film.path)) queue_picks_.insert(film.path);
            const bool ticked = queue_picks_.count(film.path) > 0;
            RowPlate(rows, min, max, ticked, hovered);
            if (hovered) HoverScene(film.name, film.path, {}, Rect{min.x, min.y, row_w, row_h}, QueuePanel());
            const ImVec2 mark(min.x + px(12), min.y + std::round((row_h - px(14)) * 0.5f));
            Recessed(rows, mark, ImVec2(mark.x + px(14), mark.y + px(14)), px(3), color::kInsetHover);
            if (ticked) {
              const ImVec2 tick[] = {{mark.x + px(3), mark.y + px(7)}, {mark.x + px(6), mark.y + px(10)}, {mark.x + px(11), mark.y + px(4)}};
              rows->AddPolyline(tick, 3, color::kText, 0, px(1.8f));
            }
            const std::string when = (film.project.empty() ? std::string() : film.project + "    ") + WhenText(film.modified);
            const float when_w = std::min(TextWidth(fonts_.caption, when), row_w * 0.5f);
            DrawTextFit(rows, fonts_.body, ImVec2(min.x + px(36), min.y + std::round((row_h - fonts_.body->FontSize) * 0.5f)),
                        row_w - when_w - px(60), color::kText, film.name);
            DrawTextFit(rows, fonts_.caption, ImVec2(max.x - px(12) - when_w, min.y + std::round((row_h - caption) * 0.5f)), when_w + Pixel(),
                        color::kTextFaint, when);
          }
        }
      } else {
        for (size_t i = 0; i < count; ++i) {
          const ImVec2 min(origin.x, origin.y + row_h * static_cast<float>(i) + joins);
          const RenderJob& job = queue.jobs()[i];
          if (queue.one_video().on && job.state == RenderState::Waiting && job.id != queue.Next()) {
            DrawQueueJoin(job, min, row_w);
            joins += px(34);
          }
          DrawQueueRow(job, queue.one_video().on ? queue.Find(queue.Next()) : nullptr, static_cast<int>(i) + 1,
                       ImVec2(min.x, origin.y + row_h * static_cast<float>(i) + joins), row_w, row_h);
        }
      }
      ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + row_h * static_cast<float>(count) + joins));
      ImGui::Dummy(ImVec2(row_w, 0));
      ImGui::EndChild();
    }

    if (queue_picking_) {
      const std::string add = queue_picks_.empty() ? std::string("Add") : "Add " + std::to_string(queue_picks_.size()) + "##add-picked";
      const float add_w = DialogButtonWidth(add.c_str()), back_w = DialogButtonWidth("Back");
      const ImVec2 at(content.right() - add_w, button_y);
      if (DialogButton("Back", ImVec2(at.x - px(10) - back_w, button_y), back_w, 0)) queue_picking_ = false;
      const bool added = DialogButton(add.c_str(), at, add_w, 1, !queue_picks_.empty());
      NoteBox("queue:add");
      if (added) {
        std::vector<std::string> paths;   // in the order of their names: SC_01 before SC_02
        for (const SavedFilm& film : queue_films_) {
          if (queue_picks_.count(film.path)) paths.push_back(film.path);
        }
        QueueScenes(std::move(paths));
        queue_picking_ = false;
      }
    } else {
      const float this_w = DialogButtonWidth("Add this film"), saved_w = DialogButtonWidth("Add saved films...");
      if (DialogButton("Add this film", ImVec2(content.x, button_y), this_w, 0)) AddToQueue();
      const bool saved = DialogButton("Add saved films...", ImVec2(content.x + this_w + px(10), button_y), saved_w, 0);
      NoteBox("queue:add-saved");
      if (saved) {
        queue_films_.clear();
        queue_films_read_ = 0;
        ReadScenes();
        queue_picks_.clear();
        queue_picking_ = true;
      }
      const std::string what = queue.one_video().on ? "Render one video" : "Render the queue";
      const std::string label = waiting ? what + " (" + std::to_string(waiting) + ")##run" : what + "##run";
      const float run_w = DialogButtonWidth(label.c_str());
      run = DialogButton(label.c_str(), ImVec2(content.right() - run_w, button_y), run_w, 1, waiting > 0);
    }
  }
  EndPopOut();
  if (run) RunQueue();
}

// While its scenes are made the editor waits behind one card for all of them. True while it does.
bool DirectorUi::DrawQueueProgress() {
  const auto now = host_->Queue();
  if (!now) return false;
  if (now->runs != queue_runs_seen_) {
    queue_runs_seen_ = now->runs;
    video_serial_ = host_->VideoState().serial;   // its videos have been told of in one sentence
    if (!now->note.empty()) Notify(now->note, now->failed ? 2 : 1);
  }
  if (!now->running) return false;
  const VideoNow video = host_->VideoState();
  const RenderJob* job = now->queue.Find(now->id);
  std::string line = now->step.empty() ? std::string("Getting ready...") : now->step + "...";
  float share = 0;
  if (now->step.empty() && video.busy) {
    if (video.throws) {
      line = "Waiting for the last thrown weapon to go out...";
    } else if (video.settling) {
      line = ExportWaitText(video.loading, host_->Arrival());
    } else if (video.frames > 0) {
      share = static_cast<float>(video.frame) / static_cast<float>(video.frames);
      line = (video.layers ? "Its layers: frame " : "Frame ") + std::to_string(video.frame) + " of " + std::to_string(video.frames);
      if (video.frame > 0) line += ", about " + Format("%.0f s", std::max(1.0, video.seconds_left)) + " left of this one";
    }
  }
  if (job) line = job->name + ": " + line;
  const std::string title = (now->queue.one_video().on ? "Rendering one video: scene " : "Rendering the queue: ") +
                            std::to_string(std::max(1, now->number)) + " of " + std::to_string(std::max(1, now->of));
  const float whole = (static_cast<float>(std::max(0, now->number - 1)) + share) / static_cast<float>(std::max(1, now->of));
  if (ProgressCard("##queue-progress", title.c_str(), line, whole, "Stop")) {
    std::string ignored;
    host_->QueueDo(QueueAct::Stop, 0, &ignored);
  }
  return true;
}

}  // namespace gta6d::ui
