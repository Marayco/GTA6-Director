// The film as a file: New, Open (scenes_ui.cpp), Save and Save as, from the File menu and their keys. Films
// are kept in Documents\GTA6 Director\Films (ui/files.h), one .gta6film file each
// (core/film_io.h). The dialogs are the editor's own, drawn like its other panels: a Windows
// file dialog would stop the game's frames while it is up.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

#include "core/file_names.h"
#include "core/film_io.h"
#include "imgui_internal.h"
#include "ui/director_ui.h"
#include "ui/files.h"
#include "ui/luts.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

ImVec2 Min(const Rect& r) { return ImVec2(r.x, r.y); }

}  // namespace

std::string DirectorUi::FilmName() const {
  const std::string& title = doc_->film().title;
  return title.empty() ? std::string("Untitled film") : title;
}

void DirectorUi::AskToSave(AfterSave then) {
  if (!doc_->dirty()) {
    Then(then);
    return;
  }
  CloseFilmDialog();
  unsaved_then_ = then;
  unsaved_question_ = true;
  unsaved_frame_ = ImGui::GetFrameCount();
}

void DirectorUi::Then(AfterSave then) {
  switch (then) {
    case AfterSave::Nothing:
      return;
    case AfterSave::NewFilm:
      StopPlayback();
      *doc_ = Document(GameFilm());
      Notify("A new film.", 1);
      return;
    case AfterSave::OpenChosen: {
      const std::string path = open_path_;
      open_path_.clear();
      ReadFilm(path);
      return;
    }
  }
}

void DirectorUi::NewFilm() { AskToSave(AfterSave::NewFilm); }

void DirectorUi::OpenFilm() {
  if (film_dialog_ != FilmDialog::Open) {
    ScenesWindow now;
    now.disk = scenes_.disk;
    now.list = std::move(scenes_.list);   // as it was read last, until it is read again
    now.read = scenes_.read;
    now.shown = settings_.scenes_project;
    now.by_name = settings_.scenes_by_name;
    now.fresh = now.to_show = now.to_show_project = true;
    scenes_ = std::move(now);
  }
  film_dialog_ = FilmDialog::Open;
  film_dialog_focus_ = true;
  ReadScenes();
}

void DirectorUi::SaveFilm() {
  if (doc_->file_path().empty()) {
    SaveFilmAs(AfterSave::Nothing);
    return;
  }
  WriteFilm(doc_->file_path());
}

void DirectorUi::SaveFilmAs(AfterSave then) {
  strncpy_s(save_name_, FilmName().c_str(), _TRUNCATE);
  replace_armed_ = false;
  after_save_ = then;
  film_dialog_ = FilmDialog::SaveAs;
  film_dialog_focus_ = true;
  // Its own project, or for a film without a file the one looked at last.
  const SavedFilm own = PlaceOf(doc_->file_path(), FilmsFolders());
  save_project_ = own.folder >= 0 ? own.project : settings_.scenes_project;
  const std::vector<std::string> folders = FilmsFolders();
  const bool there = std::any_of(folders.begin(), folders.end(), [this](const std::string& films) { return FolderExists(films + "\\" + save_project_); });
  if (save_project_ == kAllProjects || !there) save_project_.clear();
  save_new_project_ = false;
  save_project_name_.clear();
  ReadScenes();
}

void DirectorUi::CloseFilmDialog() {
  const bool scenes = film_dialog_ == FilmDialog::Open;
  film_dialog_ = FilmDialog::None;
  replace_armed_ = false;
  const bool remember_project = scenes_.shown != kStoryMissions && scenes_.shown != kSideMissions &&
                                scenes_.shown != kStoryCinematics && scenes_.shown != kSideCinematics;
  const std::string target_project = remember_project ? scenes_.shown : settings_.scenes_project;
  if (!scenes || (target_project == settings_.scenes_project && scenes_.by_name == settings_.scenes_by_name)) return;
  Settings next = settings_;
  next.scenes_project = target_project;
  next.scenes_by_name = scenes_.by_name;
  ChangeSettings(next);
}

// The film's LUT goes with it: a copy of it beside the file it is saved to.
void DirectorUi::CarryLut(const std::string& path) {
  const std::string lut = doc_->film().look.lut;
  const std::string from = FindLut(doc_->file_path(), lut);
  if (from.empty() || from == LutsFolder(path) + "\\" + lut) return;
  std::string name, error;
  if (!PutLut(from, path, &name, &error)) {
    Notify("The film's LUT was not copied beside it: " + error + ".", 2);
  } else if (name != lut) {
    doc_->EditFilm("LUT")->look.lut = name;   // another one has its name there
  }
}

void DirectorUi::NoteFile() {
  file_known_ = doc_->file_path();
  file_written_ = file_known_.empty() ? 0 : FileWritten(file_known_);
  doc_->MarkFileNewer(false);
}

bool DirectorUi::FileTaken() const {
  if (doc_->file_newer()) return FileExists(doc_->file_path());
  if (file_written_ == 0 || !SamePath(file_known_, doc_->file_path())) return false;
  const int64_t written = FileWritten(file_known_);
  return written != 0 && written != file_written_;
}

bool DirectorUi::FolderGone() const {
  const std::string& path = doc_->file_path();
  return !path.empty() && !FolderExists(path.substr(0, path.find_last_of("\\/")));
}

bool DirectorUi::WriteFilm(const std::string& to, bool over) {
  // A film that is being moved just now is waited for: it is saved to where it is then.
  std::unique_lock<std::mutex> hold;
  const bool own = to == doc_->file_path();
  FollowFilms(&hold);
  const std::string path = own ? doc_->file_path() : to;
  // It was deleted a moment ago, or Explorer or another program was at it: the person says where it goes (DrawSaveAs says why).
  if (path.empty() || (own && (FolderGone() || (!over && FileTaken())))) {
    SaveFilmAs(AfterSave::Nothing);
    return false;
  }
  std::string error;
  host_->BeforeSaving();
  CarryLut(path);
  if (!WriteText(path, FilmToText(doc_->film()), &error, over || SamePath(path, doc_->file_path()))) {
    Notify("The film was not saved: " + error + ".", 2);
    return false;
  }
  const std::string before = doc_->file_path();
  doc_->MarkSaved();
  doc_->SetFilePath(path);
  NoteFile();
  host_->FilmSaved(path, before);
  Notify("Saved " + FilmName() + ".", 1);
  return true;
}

bool DirectorUi::JumpToScene(bool notify) {
  CameraView opening;
  float focus[3] = {};
  bool lock_camera = false;
  const Item* cam = Camera();
  if (!OpeningViewOf(doc_->shot(), cam ? cam->id : 0, &opening, focus, &lock_camera)) {
    if (notify) Notify("Nothing in this film has a location yet.", 2);
    return false;
  }
  BeginArrival(opening);   // while the camera is still where it was
  const bool moved = host_->JumpCamera(opening, focus);
  if (!moved) arrival_.Drop();
  if (lock_camera) doc_->SetLookingThrough(true);
  if (notify) Notify(moved || lock_camera ? "Moved camera to the scene." : "Could not move the camera to the scene.", moved || lock_camera ? 1 : 2);
  return moved || lock_camera;
}

bool DirectorUi::ReadFilm(const std::string& path) {
  std::string text;
  std::string error;
  Film film;
  bool newer = false;
  // Nothing is moved meanwhile: what became of the films before this is not taken for this one's.
  std::unique_lock<std::mutex> hold;
  FollowFilms(&hold);
  if (!ReadText(path, &text, &error) || !FilmFromText(text, &film, &error, nullptr, &newer)) {
    Notify("That film did not open: " + error + ".", 2);
    return false;
  }
  // Saved over, a newer director's film would lose what this one does not know: it has no file to be saved to,
  // and Save asks for a name.
  ShowFilm(std::move(film), newer ? std::string() : path);
  NoteFile();
  if (newer) {
    Notify("Opened " + FilmName() + ". A newer GTA6 Director made it, and some of it may be missing here: save it under a new name.", 2);
  } else {
    Notify("Opened " + FilmName() + ".", 1);
  }
  return true;
}

void DirectorUi::ShowFilm(Film film, const std::string& path) {
  StopPlayback();
  // The prop in the hand is the other film's: one of this film can have its number.
  props_.placing = props_.dragged = props_.following = 0;
  props_.focus = false;
  overlays_.shown = overlays_.drag = 0;
  overlays_.focus = false;
  ClosePropPicker();
  CloseLightPicker();
  if (!export_open_) export_phone_range_ = false;   // it was the other film's take
  *doc_ = Document(std::move(film));
  doc_->SetFilePath(path);
  // Default to the shot's recorded Player view camera when opening a film so the user lands in-frame immediately.
  const Item* current_cam = Camera();
  const bool current_has_view = current_cam && !current_cam->hidden &&
                                (!current_cam->played.empty() || !current_cam->keys.empty() || !current_cam->views.empty());
  if (!current_has_view) {
    for (const Item& one : doc_->shot().items) {
      if (one.kind == ItemKind::Camera && !one.hidden && !one.played.empty()) {
        doc_->Select(one.id);
        break;
      }
    }
  }
  JumpToScene(false);
}

void DirectorUi::ShowFilmsFolder() { ShowProjectFolder({}); }

void DirectorUi::ShowProjectFolder(const std::string& project) {
  std::string folder = FilmsFolder(), error;
  if (!folder.empty() && !project.empty() && project != kAllProjects) {
    for (const std::string& films : FilmsFolders()) {
      if (!FolderExists(films + "\\" + project)) continue;
      folder = films + "\\" + project;
      break;
    }
  }
  if (folder.empty()) {
    Notify("Windows does not let the game write to your Documents folder.", 2);
  } else if (!ShowFolder(folder, &error)) {
    Notify("The folder did not open: " + error + ".", 2);
  }
}

std::string DirectorUi::FilmsWhere() const {
  const std::string folder = FilmsFolder();
  return folder.empty()      ? "Windows does not let the game write to your Documents folder"
         : HomeIsDocuments() ? "In Documents\\GTA6 Director\\Films"
                             : "In " + folder;
}

// The panel of a dialog over a dimmed workspace, in the middle of the window, a little above
// it. Returns its rectangle; call ImGui::End when done.
Rect DirectorUi::BeginDialog(const char* id, float width, float height) {
  width = std::min(width, in_->width - px(40));
  height = std::min(height, in_->height - px(40));
  const Rect panel{std::round((in_->width - width) * 0.5f), std::round(std::max(px(20), (in_->height - height) * 0.42f)),
                   width, height};
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(ImVec2(in_->width, in_->height));
  ImGui::Begin(id, nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse);
  // In front of all but its own menus and lists.
  if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
  ImDrawList* list = ImGui::GetWindowDrawList();
  list->AddRectFilled(ImVec2(0, 0), ImVec2(in_->width, in_->height), IM_COL32(0, 0, 0, 125));
  const ImVec2 min = Min(panel);
  const ImVec2 max(panel.right(), panel.bottom());
  SoftShadowOutside(list, min, max, px(11), px(24), 145);
  Raised(list, min, max, px(11), Hex(0x323232), Hex(0x252525));
  return panel;
}

// A button of a dialog. `kind`: 0 plain, 1 the one Enter presses (the accent, a little darker),
// 2 one that removes or replaces something (red).
bool DirectorUi::DialogButton(const char* label, ImVec2 min, float width, int kind, bool enabled) {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float height = px(32);
  ImGui::SetCursorScreenPos(min);
  const bool clicked = ImGui::InvisibleButton(label, ImVec2(width, height)) && enabled;
  const bool hovered = enabled && ImGui::IsItemHovered();
  const bool held = enabled && ImGui::IsItemActive();
  const ImVec2 max(min.x + width, min.y + height);
  SoftShadow(list, min, max, px(6), px(2.5f), 80);
  // White letters, unless the accent chosen is too light for them (core/accent.h LettersOn).
  ImU32 letters = IM_COL32_WHITE;
  if (kind != 0 && enabled) {
    const uint32_t fill = AccentFill(settings_.accent);
    if (kind == 1) letters = Hex(LettersOn(fill));
    const ImU32 base = kind == 2 ? color::kRecord : Hex(fill);
    const ImU32 top = held ? Shade(base, 0.62f) : hovered ? Blend(base, IM_COL32_WHITE, 0.1f) : base;
    Raised(list, min, max, px(6), top, Shade(top, 0.8f));
  } else {
    ButtonFace(list, min, max, px(6), held ? Face::Held : hovered ? Face::Hover : Face::Rest);
  }
  const char* end = ImGui::FindRenderedTextEnd(label);
  const float label_width = fonts_.body->CalcTextSizeA(fonts_.body->FontSize, FLT_MAX, 0, label, end).x;
  list->AddText(fonts_.body, fonts_.body->FontSize,
                ImVec2(std::round(min.x + (width - label_width) * 0.5f),
                       std::round(min.y + (height - fonts_.body->FontSize) * 0.5f) + (held ? Pixel() : 0.0f)),
                !enabled ? color::kTextFaint : kind != 0 ? letters : color::kText, label, end);
  return clicked;
}

float DirectorUi::DialogButtonWidth(const char* label) const {
  const char* end = ImGui::FindRenderedTextEnd(label);
  return std::max(px(92), fonts_.body->CalcTextSizeA(fonts_.body->FontSize, FLT_MAX, 0, label, end).x + px(32));
}

// A click outside the panel closes a dialog, but not the one that closed a list or a menu of it.
bool DirectorUi::ClickedBeside(const Rect& panel) const {
  return ImGui::IsMouseClicked(0) && !scenes_.popup &&
         !ImGui::IsMouseHoveringRect(Min(panel), ImVec2(panel.right(), panel.bottom()), false);
}

void DirectorUi::DrawFilmDialog() {
  if (film_dialog_ == FilmDialog::Open) DrawScenes();
  if (film_dialog_ == FilmDialog::SaveAs) DrawSaveAs();
}

void DirectorUi::DrawSaveAs() {
  constexpr int kNone = 0, kNew = -1;   // the projects have the numbers between
  const float pad = px(20);
  const Rect panel = BeginDialog("##film-dialog", px(480), save_new_project_ ? px(300) : px(256));
  ImDrawList* list = ImGui::GetWindowDrawList();
  float y = panel.y + pad;
  list->AddText(fonts_.title, fonts_.title->FontSize, ImVec2(panel.x + pad, y), color::kText, "Save the film as");
  y += fonts_.title->FontSize + px(6);
  const std::string films_folder = FilmsFolder();
  DrawTextFit(list, fonts_.caption, ImVec2(panel.x + pad, y), panel.w - pad * 2, color::kTextFaint, FilmsWhere());
  y += fonts_.caption->FontSize + px(14);
  const float button_y = panel.bottom() - pad - px(32);
  const float inner_w = panel.w - pad * 2;
  bool cancel = false;

  // The name, as the film is called and its file named.
  const auto field = [&](float x, float width) {
    const ImVec2 min(x, y), max(x + width, y + px(34));
    Recessed(list, min, max, px(6), color::kInsetHover);
    ImGui::SetCursorScreenPos(min);
    PushWellStyle(px(10), px(34));
    ImGui::SetNextItemWidth(width);
  };
  const auto field_ends = [&](float x, float width) {
    const bool typing = ImGui::IsItemActive();
    PopWellStyle();
    if (typing) FocusRim(list, ImVec2(x, y), ImVec2(x + width, y + px(34)), px(6));
    y += px(34) + px(10);
  };
  field(panel.x + pad, inner_w);
  if (film_dialog_focus_) ImGui::SetKeyboardFocusHere();
  if (ImGui::InputText("##save-name", save_name_, sizeof(save_name_), ImGuiInputTextFlags_AutoSelectAll)) replace_armed_ = false;
  field_ends(panel.x + pad, inner_w);

  // The project it goes to, and the name of one that is not there yet.
  std::vector<DropdownOption> options{{kNone, "No project", ""}};
  int current = kNone;
  for (const std::string& project : scenes_.list.projects) {
    options.push_back({static_cast<int>(options.size()), project, ""});
    if (SameName(project, save_project_)) current = options.back().value;
  }
  if (!save_project_.empty() && current == kNone) {   // the folders are not read yet
    current = static_cast<int>(options.size());
    options.push_back({current, save_project_, ""});
  }
  options.push_back({kNew, "New project...", ""});
  if (save_new_project_) current = kNew;
  row_width_ = inner_w;
  ImGui::SetCursorScreenPos(ImVec2(panel.x + pad, y));
  int picked = current;
  bool name_it = false;
  if (DropdownField("save-project", "Project", options, current, {}, &picked)) {
    save_new_project_ = name_it = picked == kNew;
    if (picked != kNew) save_project_ = picked == kNone ? std::string() : options[static_cast<size_t>(picked)].label;
    replace_armed_ = false;
  }
  y += px(28) + px(10);
  std::string project = save_project_, problem;
  if (save_new_project_) {
    field(panel.x + pad, inner_w);
    if (name_it) ImGui::SetKeyboardFocusHere();
    if (InputString("##save-new-project", &save_project_name_)) replace_armed_ = false;
    if (save_project_name_.empty()) {
      list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(panel.x + pad + px(10), y + std::round((px(34) - fonts_.body->FontSize) * 0.5f)),
                    color::kTextFaint, "The new project's name");
    }
    NoteBox("save-new-project");
    field_ends(panel.x + pad, inner_w);
    if (!ProjectName(save_project_name_, &project, &problem)) project.clear();
  }

  const std::string name = SafeFileName(save_name_);
  const std::string path = films_folder.empty() || !problem.empty() ? std::string() : FilmPath(films_folder, project, name);
  const bool own = SamePath(path, doc_->file_path());
  const bool exists = !path.empty() && (!own || FileTaken()) && FileExists(path);
  const bool gone = !exists && problem.empty() && FolderGone();
  const std::string note = films_folder.empty() ? "It cannot be saved until Windows lets the game write there."
                           : !problem.empty()   ? save_project_name_.empty() ? std::string() : static_cast<char>(std::toupper(problem[0])) + problem.substr(1) + "."
                           : exists && own      ? "Its file was changed outside the editor."
                           : exists             ? "A film named " + name + " is there already."
                           : gone               ? "The folder it was saved in is not there any more."
                                                : "Saved as " + (project.empty() ? std::string() : project + "\\") + name + kFilmExtension;
  DrawTextFit(list, fonts_.caption, ImVec2(panel.x + pad, y), inner_w, exists || gone || !problem.empty() ? color::Accent() : color::kTextFaint, note);
  const char* save_label = exists && replace_armed_ ? "Replace it" : "Save";
  const float save_w = DialogButtonWidth(save_label);
  const float cancel_w = DialogButtonWidth("Cancel##save");
  const ImVec2 save_min(panel.right() - pad - save_w, button_y);
  const bool ok = !path.empty();
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
  bool save = DialogButton(save_label, save_min, save_w, exists && replace_armed_ ? 2 : 1, ok);
  NoteBox("save-as:save");
  if (DialogButton("Cancel##save", ImVec2(save_min.x - px(10) - cancel_w, button_y), cancel_w, 0)) cancel = true;
  if (ok && !popup && ImGui::IsKeyPressed(ImGuiKey_Enter, false)) save = true;
  if (save) {
    if (exists && !replace_armed_) {
      replace_armed_ = true;   // the first press says it is there; the second replaces it
    } else {
      std::string title = save_name_, error;
      const size_t first = title.find_first_not_of(' ');
      title = first == std::string::npos ? std::string() : title.substr(first);
      while (!title.empty() && title.back() == ' ') title.pop_back();
      if (!project.empty() && !FolderExists(films_folder + "\\" + project) && !MakeProject({films_folder}, project, &error)) {
        Notify("The film was not saved: the project was not made (" + error + ").", 2);
      } else {
        if (!title.empty() && title != doc_->film().title) doc_->EditFilm("Name the film")->title = title;
        if (WriteFilm(path, exists && replace_armed_)) {
          const AfterSave then = after_save_;
          after_save_ = AfterSave::Nothing;
          CloseFilmDialog();
          ImGui::End();
          Then(then);
          return;
        }
      }
    }
  }
  film_dialog_focus_ = false;
  const bool outside = ClickedBeside(panel);
  scenes_.popup = popup;
  ImGui::End();
  if (cancel || outside) {
    after_save_ = AfterSave::Nothing;
    open_path_.clear();
    CloseFilmDialog();
  }
}

void DirectorUi::DrawUnsavedQuestion() {
  if (!unsaved_question_) return;
  const float pad = px(20);
  const std::string title = "Save the changes to " + FilmName() + "?";
  const char* body = "Changes that are not saved are lost.";
  const Rect panel = BeginDialog("##unsaved-question", px(470), px(150));
  ImDrawList* list = ImGui::GetWindowDrawList();
  float y = panel.y + pad;
  DrawTextFit(list, fonts_.title, ImVec2(panel.x + pad, y), panel.w - pad * 2, color::kText, title);
  y += fonts_.title->FontSize + px(10);
  list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(panel.x + pad, y), color::kTextDim, body);
  const float button_y = panel.bottom() - pad - px(32);
  const float save_w = DialogButtonWidth("Save");
  const float drop_w = DialogButtonWidth("Don't save");
  const float cancel_w = DialogButtonWidth("Cancel##unsaved");
  const ImVec2 save_min(panel.right() - pad - save_w, button_y);
  const ImVec2 drop_min(save_min.x - px(10) - drop_w, button_y);
  // The Enter that asked for another film is not also the answer.
  const bool save = DialogButton("Save", save_min, save_w, 1) ||
                    (ImGui::GetFrameCount() != unsaved_frame_ && ImGui::IsKeyPressed(ImGuiKey_Enter, false));
  const bool drop = DialogButton("Don't save", drop_min, drop_w, 2);
  boxes_["unsaved:drop"] = Rect{drop_min.x, drop_min.y, drop_w, px(32)};
  const bool cancel = DialogButton("Cancel##unsaved", ImVec2(drop_min.x - px(10) - cancel_w, button_y), cancel_w, 0);
  const bool outside =
      ImGui::IsMouseClicked(0) && !ImGui::IsMouseHoveringRect(Min(panel), ImVec2(panel.right(), panel.bottom()), false);
  ImGui::End();
  const AfterSave then = unsaved_then_;
  if (save) {
    unsaved_question_ = false;
    if (doc_->file_path().empty()) {
      SaveFilmAs(then);   // the rest follows once it is saved
    } else if (WriteFilm(doc_->file_path())) {
      Then(then);
    } else if (film_dialog_ == FilmDialog::SaveAs) {
      after_save_ = then;   // it asks where to first
    }
  } else if (drop) {
    unsaved_question_ = false;
    Then(then);
  } else if (cancel || outside) {
    unsaved_question_ = false;
    open_path_.clear();
  }
}

}  // namespace gta6d::ui
