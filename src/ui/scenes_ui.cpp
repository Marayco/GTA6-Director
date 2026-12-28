// The saved scenes (File > Open a film): the projects at the left, the scenes of the chosen one at the right with their pictures.
// A film is opened from here, moved to another project, renamed, duplicated, deleted. What touches the disk is done by the host's
// other thread (Host::InBackground), so no frame waits for it: the window shows what was read last, and what came of the work in
// the line under the list.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

#include "core/file_names.h"
#include "core/guarded_work.h"
#include "core/render_queue.h"
#include "imgui_internal.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr const char* kPayload = "GTA6D_SCENES";   // the chosen scenes on their way to a project
constexpr const char* kSceneMenu = "##scene-menu";
constexpr const char* kProjectMenu = "##project-menu";
constexpr float kRow = 54, kProjectRow = 30, kPictureWidth = 80, kPictureHeight = 45;   // as large as the pictures allow

std::string Counted(size_t count) { return std::to_string(count) + (count == 1 ? " scene" : " scenes"); }
std::string FilmNameOf(const std::string& path) { return PlaceOf(path, {}).name; }
bool AnyPopup() { return ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel); }

}  // namespace

// --- the disk ----------------------------------------------------------------------------------

ScenesAt DirectorUi::ScenesNow() const { return {FilmsFolders(), doc_->file_path(), doc_->film().look.lut}; }

void DirectorUi::DoScenes(std::function<ScenesDone(FilmFiles*)> work) {
  const std::shared_ptr<ScenesOnDisk> disk = scenes_.disk;
  {
    std::lock_guard<std::mutex> lock(disk->mutex);
    scenes_.working = ++disk->working;
  }
  const bool begun = host_->InBackground([disk, work, folders = FilmsFolders()] {
    ScenesDone done;
    char why[kWhyRoom] = "";
    if (work && !RunWork([&] { done = work(&disk->files); }, why)) {
      done.well = false;
      done.said = why;
    }
    FilmList list;
    const bool read = RunWork([&] { list = ListFilms(folders); });
    std::lock_guard<std::mutex> lock(disk->mutex);
    --disk->working;
    disk->news = true;
    if (read) {
      disk->list = std::move(list);
      ++disk->read;
    }
    if (work) disk->done.push_back(std::move(done));
  });
  if (begun) return;
  std::lock_guard<std::mutex> lock(disk->mutex);
  scenes_.working = --disk->working;
}

void DirectorUi::ReadScenes() { DoScenes(nullptr); }

void DirectorUi::FollowFilms(std::unique_lock<std::mutex>* hold) {
  const std::vector<FilmChange> changes = scenes_.disk->files.Take(hold);
  for (const FilmChange& change : changes) {
    FollowFilm(doc_, change);
    if (!file_known_.empty() && SamePath(file_known_, change.from)) file_known_ = change.to;
  }
  if (!changes.empty()) host_->FilmsMoved(changes);
}

void DirectorUi::TakeScenes() {
  FollowFilms();
  FollowSharing();
  ScenesWindow& w = scenes_;
  if (!w.disk->news.exchange(false)) return;
  std::vector<ScenesDone> all;
  {
    std::lock_guard<std::mutex> lock(w.disk->mutex);
    all.swap(w.disk->done);
    w.working = w.disk->working;
    if (w.read != w.disk->read) {
      w.read = w.disk->read;
      w.list = w.disk->list;
      w.view_for.clear();
    }
  }
  for (ScenesDone& done : all) {
    if (film_dialog_ == FilmDialog::Open) {
      w.said = done.said;
      w.said_well = done.well;
    } else if (!done.said.empty()) {
      Notify(done.said, done.well ? 1 : 2);
    }
    if (!done.chosen.empty()) {
      w.chosen = std::set<std::string>(done.chosen.begin(), done.chosen.end());
      w.at = w.first = done.chosen.front();
      w.to_show = true;
    }
    if (!done.from.empty() && w.shown == done.from) w.shown = done.to.empty() ? kAllProjects : done.to;
    if (done.from.empty() && !done.to.empty() && done.chosen.empty()) w.shown = done.to;   // a new one, with nothing in it yet
    if (!done.from.empty() && save_project_ == done.from) save_project_ = done.to;
  }
}

// --- what is shown and chosen ------------------------------------------------------------------

void DirectorUi::FindScenes() {
  ScenesWindow& w = scenes_;
  if (w.shown != kAllProjects && !w.shown.empty() && w.read != 0) {
    // One that was renamed or removed in Explorer meanwhile, or is written with other letters large.
    const auto there = std::find_if(w.list.projects.begin(), w.list.projects.end(), [&w](const std::string& name) { return SameName(name, w.shown); });
    w.shown = there == w.list.projects.end() ? kAllProjects : *there;
  }
  const std::string key = std::to_string(w.read) + (w.by_name ? "\nname\n" : "\nsaved\n") + w.shown + '\n' + w.search;
  if (w.view_for == key) return;
  w.view_for = key;
  w.view = ViewFilms(w.list, w.shown, w.search, w.by_name);
  // What is not shown is not chosen: nothing is moved or deleted that cannot be seen.
  std::set<std::string> chosen;
  int at = -1;
  for (size_t row = 0; row < w.view.films.size(); ++row) {
    const std::string& path = w.list.films[static_cast<size_t>(w.view.films[row])].path;
    if (w.chosen.count(path)) chosen.insert(path);
    if (path == w.at) at = static_cast<int>(row);
  }
  w.chosen = std::move(chosen);
  if (at >= 0) w.at_row = at;
  if (!w.chosen.empty() || w.view.films.empty()) return;
  int row = std::clamp(w.at_row, 0, static_cast<int>(w.view.films.size()) - 1);
  // The film that is open is not offered again at the top: the next one down is chosen instead.
  if (w.fresh && w.view.films.size() > 1 && w.list.films[static_cast<size_t>(w.view.films[0])].path == doc_->file_path()) row = 1;
  ChooseScene(row, false, false);
  if (w.read != 0) w.fresh = false;
}

void DirectorUi::ChooseScene(int row, bool add, bool through) {
  ScenesWindow& w = scenes_;
  const auto path = [&w](int at) -> const std::string& { return w.list.films[static_cast<size_t>(w.view.films[static_cast<size_t>(at)])].path; };
  const int count = static_cast<int>(w.view.films.size());
  if (row < 0 || row >= count) return;
  if (through) {
    int from = row;
    for (int i = 0; i < count; ++i) {
      if (path(i) == w.first) from = i;
    }
    if (!add) w.chosen.clear();
    for (int i = std::min(from, row); i <= std::max(from, row); ++i) w.chosen.insert(path(i));
  } else if (add) {
    if (!w.chosen.erase(path(row))) w.chosen.insert(path(row));
    w.first = path(row);
  } else {
    w.chosen = {path(row)};
    w.first = path(row);
  }
  w.at = path(row);
  w.at_row = row;
}

void DirectorUi::ShowScenesOf(const std::string& project) {
  ScenesWindow& w = scenes_;
  if (w.shown == project) return;
  w.shown = project;
  w.chosen.clear();
  w.at_row = 0;
  w.to_show = true;
  w.said.clear();
}

std::vector<std::string> DirectorUi::ChosenScenes() const {
  std::vector<std::string> films;
  for (const int at : scenes_.view.films) {
    const std::string& path = scenes_.list.films[static_cast<size_t>(at)].path;
    if (scenes_.chosen.count(path)) films.push_back(path);
  }
  return films;
}

void DirectorUi::QueueScenes(std::vector<std::string> films) {
  if (films.empty()) return;
  Host* const host = host_;
  ExportSettings settings = ExportAsked();
  settings.layers.who.clear();   // people of the open film
  settings.layers.overlays = settings_.video.layers.overlays;   // and whether it has overlays
  settings.lens = host_->VideoState().finer ? settings_.video.lens : 0;   // or a phone's viewfinder
  settings.range = settings_.video.range;   // or a phone take's
  DoScenes([host, films = std::move(films), settings](FilmFiles*) {
    ScenesDone done;
    done.well = host->QueueFilms(films, settings, &done.said);
    return done;
  });
}

void DirectorUi::OpenChosenScene() {
  const std::vector<std::string> films = ChosenScenes();
  if (films.size() != 1) return;
  open_path_ = films.front();
  CloseFilmDialog();
  AskToSave(AfterSave::OpenChosen);
}

void DirectorUi::AskScenes(ScenesWindow::Ask ask, std::vector<std::string> about, const std::string& project) {
  ScenesWindow& w = scenes_;
  w.ask = ask;
  w.about = std::move(about);
  w.project = project;
  std::string name;
  if (ask == ScenesWindow::Ask::Rename) name = FilmNameOf(w.about.front());
  if (ask == ScenesWindow::Ask::RenameProject) name = project;
  strncpy_s(w.name, name.c_str(), _TRUNCATE);
  w.name_focus = true;
  w.asked_frame = ImGui::GetFrameCount();
}

// --- the window --------------------------------------------------------------------------------

void DirectorUi::DrawScenes() {
  ScenesWindow& w = scenes_;
  FindScenes();
  const float pad = px(20);
  const Rect panel = BeginDialog("##film-dialog", px(880), px(590));
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float caption = fonts_.caption->FontSize, body = fonts_.body->FontSize;
  bool open = false;
  const bool quiet = w.ask == ScenesWindow::Ask::None;   // no question over it

  // Its name and where the films are; the order and the search at the right.
  const float tools = px(30);
  const float search_w = std::clamp(panel.w * 0.28f, px(130), px(240)), order_w = px(150);
  const float tools_y = panel.y + pad;
  float y = panel.y + pad;
  list->AddText(fonts_.title, fonts_.title->FontSize, ImVec2(panel.x + pad, y), color::kText, "Scenes");
  y += fonts_.title->FontSize + px(6);
  DrawTextFit(list, fonts_.caption, ImVec2(panel.x + pad, y), panel.w - pad * 2 - search_w - order_w - px(24), color::kTextFaint, FilmsWhere());
  y += caption + px(14);
  {
    const ImVec2 min(panel.right() - pad - search_w, tools_y), max(min.x + search_w, min.y + tools);
    const bool active = ImGui::GetActiveID() == ImGui::GetID("##scene-search");
    Recessed(list, min, max, px(6), active || ImGui::IsMouseHoveringRect(min, max) ? color::kInsetHover : color::kInset);
    if (active) FocusRim(list, min, max, px(6));
    DrawIcon(list, Icon::Search, ImVec2(min.x + px(16), min.y + tools * 0.5f), px(14), color::kTextDim);
    if (w.search.empty()) {
      list->AddText(fonts_.body, body, ImVec2(min.x + px(30), min.y + std::round((tools - body) * 0.5f)), color::kTextFaint, "Search");
    }
    ImGui::SetCursorScreenPos(ImVec2(min.x + px(22), min.y));
    PushWellStyle(px(8), tools);
    ImGui::SetNextItemWidth(search_w - px(22));
    if (w.search_focus) ImGui::SetKeyboardFocusHere();
    w.search_focus = false;
    if (InputString("##scene-search", &w.search)) w.at_row = 0;
    PopWellStyle();
    boxes_["scenes:search"] = Rect{min.x, min.y, search_w, tools};
  }
  {
    const ImVec2 min(panel.right() - pad - search_w - px(10) - order_w, tools_y), max(min.x + order_w, min.y + tools);
    Recessed(list, min, max, px(6), color::kInset);
    const char* const labels[] = {"Last saved", "Name"};
    const float first_w = std::round(order_w * 0.58f), inset = px(2) + Pixel();
    for (int i = 0; i < 2; ++i) {
      const ImVec2 cell_min(min.x + (i ? first_w : 0.0f), min.y), cell_max(i ? max.x : min.x + first_w, max.y);
      ImGui::SetCursorScreenPos(cell_min);
      const bool clicked = ImGui::InvisibleButton(i ? "##by-name" : "##by-saved", ImVec2(cell_max.x - cell_min.x, tools));
      const bool hovered = ImGui::IsItemHovered(), lit = w.by_name == (i == 1);
      NoteBox(i ? "scenes:by-name" : "scenes:by-saved");
      if (lit) ButtonFace(list, ImVec2(cell_min.x + inset, cell_min.y + inset), ImVec2(cell_max.x - inset, cell_max.y - inset), px(4), Face::Rest);
      list->AddText(fonts_.caption, caption, ImVec2(std::round((cell_min.x + cell_max.x - TextWidth(fonts_.caption, labels[i])) * 0.5f),
                                                    cell_min.y + std::round((tools - caption) * 0.5f)),
                    lit ? color::kText : hovered ? color::kTextDim : color::kTextFaint, labels[i]);
      if (clicked) {
        w.by_name = i == 1;
        w.to_show = true;
      }
    }
  }

  // The projects at the left with a way to make one under them, the scenes at the right.
  const float button_y = panel.bottom() - pad - px(32), said_y = button_y - px(12) - caption;
  const float projects_w = std::round(std::clamp(panel.w * 0.26f, px(140), px(230)));
  const Rect projects{panel.x + pad, y, projects_w, said_y - px(10) - y};
  const Rect scenes{projects.right() + px(10), y, panel.right() - pad - projects.right() - px(10), projects.h};
  const auto box = [&](const char* id, const Rect& rect, float below) {
    ImGui::SetCursorScreenPos(ImVec2(rect.x + px(4), rect.y + px(4)));
    ImGui::BeginChild(id, ImVec2(rect.w - px(8), std::max(px(20), rect.h - px(8) - below)), false,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
    SmoothScrolling();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));   // each row begins where the one before ends
  };
  const auto box_ends = [] {
    ImGui::PopStyleVar();
    ImGui::EndChild();
  };
  Recessed(list, ImVec2(projects.x, projects.y), ImVec2(projects.right(), projects.bottom()), px(6), color::kInset);
  Recessed(list, ImVec2(scenes.x, scenes.y), ImVec2(scenes.right(), scenes.bottom()), px(6), color::kInset);
  boxes_["scenes:projects"] = projects;
  boxes_["scenes:list"] = scenes;
  if (w.in_projects && quiet) FocusRim(list, ImVec2(projects.x, projects.y), ImVec2(projects.right(), projects.bottom()), px(6));
  const float new_h = px(kProjectRow);
  box("##projects", projects, new_h + px(6));
  DrawSceneProjects();
  box_ends();
  {
    const ImVec2 min(projects.x + px(4), projects.bottom() - px(4) - new_h), max(projects.right() - px(4), min.y + new_h);
    EtchH(list, min.x + px(6), max.x - px(6), min.y - px(3));
    ImGui::SetCursorScreenPos(min);
    const bool clicked = ImGui::InvisibleButton("##new-project", ImVec2(max.x - min.x, new_h));
    const bool hovered = ImGui::IsItemHovered();
    NoteBox("scenes:new-project");
    RowPlate(list, ImVec2(min.x + px(2), min.y + px(1)), ImVec2(max.x - px(2), max.y - px(1)), false, hovered);
    DrawIcon(list, Icon::Plus, ImVec2(min.x + px(14), min.y + new_h * 0.5f), px(12), hovered ? color::kText : color::kTextDim);
    DrawTextFit(list, fonts_.body, ImVec2(min.x + px(27), min.y + std::round((new_h - body) * 0.5f)), max.x - min.x - px(32),
                hovered ? color::kText : color::kTextDim, "New project...");
    if (clicked) AskScenes(ScenesWindow::Ask::NewProject, {}, {});
  }

  box("##films", scenes, 0);
  const float row_w = ImGui::GetContentRegionAvail().x, row_h = px(kRow);
  if (w.view.films.empty()) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const char* note = w.read == 0           ? "Reading the folder..."
                       : !w.search.empty()   ? "No scene here has that in its name."
                       : w.list.films.empty() ? "No films saved yet. File, Save the film as... keeps the one you are making."
                       : w.shown.empty()     ? "Every scene is in a project."
                                             : "No scenes in this project yet. Drag them here from another, or choose it when you save.";
    Note(fonts_.body, at.x + px(10), at.y + px(10), row_w - px(20), note);
  } else {
    if (w.to_show) {
      const float top = row_h * static_cast<float>(w.at_row), view = ImGui::GetWindowHeight();
      if (top < ImGui::GetScrollY()) ImGui::SetScrollY(top);
      else if (top + row_h > ImGui::GetScrollY() + view) ImGui::SetScrollY(top + row_h - view);
      w.to_show = false;
    }
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(w.view.films.size()), row_h);
    while (clipper.Step()) {
      for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) DrawSceneRow(row, row_w, row_h, panel, &open);
    }
  }
  box_ends();

  // How far an import or an export is, what came of the last work, else what can be done.
  const std::string sharing = SharingNow();
  const std::string line = !sharing.empty()        ? sharing
                           : !w.said.empty()       ? w.said
                           : w.chosen.size() > 1   ? Counted(w.chosen.size()) + " chosen."
                           : w.list.films.empty()  ? std::string()
                                                   : "Drag scenes onto a project to move them. A right click has more.";
  DrawTextFit(list, fonts_.caption, ImVec2(panel.x + pad, said_y), panel.w - pad * 2, !sharing.empty() || w.said.empty() || w.said_well ? color::kTextFaint : color::Accent(), line);
  if (TextWidth(fonts_.caption, line) > panel.w - pad * 2) {
    ImGui::SetCursorScreenPos(ImVec2(panel.x + pad, said_y - px(4)));
    ImGui::InvisibleButton("##said", ImVec2(panel.w - pad * 2, caption + px(8)));
    if (ImGui::IsItemHovered()) Tooltip(line, {});
  }

  // Show the folder and Import at the left; Cancel and Open at the right.
  bool cancel = false;
  const float folder_w = DialogButtonWidth("Show the folder"), open_w = DialogButtonWidth("Open"), cancel_w = DialogButtonWidth("Cancel##open");
  if (DialogButton("Show the folder", ImVec2(panel.x + pad, button_y), folder_w, 0)) ShowProjectFolder(w.shown);
  const ImVec2 import_min(panel.x + pad + folder_w + px(10), button_y);
  if (sharing_) {
    if (DialogButton("Stop##sharing", import_min, DialogButtonWidth("Stop##sharing"), 0, !sharing_->stop)) sharing_->stop = true;
    NoteBox("scenes:stop");
  } else {
    if (DialogButton("Import...", import_min, DialogButtonWidth("Import..."), 0, !PickingFile())) AskImport();
    NoteBox("scenes:import");
  }
  const ImVec2 open_min(panel.right() - pad - open_w, button_y);
  if (DialogButton("Open", open_min, open_w, 1, w.chosen.size() == 1)) open = true;
  NoteBox("scenes:open");
  if (DialogButton("Cancel##open", ImVec2(open_min.x - px(10) - cancel_w, button_y), cancel_w, 0)) cancel = true;
  if (quiet && !AnyPopup() && !w.popup) SceneKeys(&open);
  DrawSceneMenus();
  cancel = cancel || (quiet && ClickedBeside(panel));
  w.popup = AnyPopup();
  ImGui::End();
  film_dialog_focus_ = false;
  if (!quiet) {
    DrawSceneQuestion();
  } else if (open) {
    OpenChosenScene();
  } else if (cancel) {
    CloseFilmDialog();
  }
}

void DirectorUi::DrawSceneProjects() {
  ScenesWindow& w = scenes_;
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x, height = px(kProjectRow);
  const auto row = [&](const std::string& project, const char* label, int count, const std::string& box) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushID(box.c_str());
    const bool clicked = ImGui::InvisibleButton("##project", ImVec2(width, height));
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    NoteBox("scenes:" + box);
    const bool current = w.shown == project;
    RowPlate(list, ImVec2(at.x + px(2), at.y + px(1)), ImVec2(at.x + width - px(2), at.y + height - px(1)), current, hovered);
    if (project != kAllProjects && ImGui::BeginDragDropTarget()) {
      FocusRim(list, ImVec2(at.x + px(2), at.y + px(1)), ImVec2(at.x + width - px(2), at.y + height - px(1)), px(5));
      if (ImGui::AcceptDragDropPayload(kPayload, ImGuiDragDropFlags_AcceptNoDrawDefaultRect)) {
        DoScenes([now = ScenesNow(), films = ChosenScenes(), project](FilmFiles* files) { return MoveScenes(files, now, films, project); });
      }
      ImGui::EndDragDropTarget();
    }
    ImGui::PopID();
    const std::string number = std::to_string(count);
    const float number_w = TextWidth(fonts_.caption, number), room = width - px(30) - number_w;
    if (hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && TextWidth(fonts_.body, label) > room) Tooltip(label, {});
    DrawTextFit(list, fonts_.body, ImVec2(at.x + px(12), at.y + std::round((height - fonts_.body->FontSize) * 0.5f)),
                room, current ? color::Accent() : count ? color::kText : color::kTextDim, label);
    list->AddText(fonts_.caption, fonts_.caption->FontSize,
                  ImVec2(at.x + width - px(10) - number_w, at.y + std::round((height - fonts_.caption->FontSize) * 0.5f)), color::kTextFaint,
                  number.c_str());
    if (current && w.to_show_project) {
      ImGui::SetScrollHereY(0.5f);
      w.to_show_project = false;
    }
    if (clicked) {
      ShowScenesOf(project);
      w.in_projects = false;
    }
    if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
      w.menu = ScenesWindow::Menu::Project;
      w.menu_project = project;
    }
  };
  row(kAllProjects, "All scenes", w.view.all, "all");
  row({}, "No project", w.view.without, "none");
  if (w.list.projects.empty()) return;
  const ImVec2 after = ImGui::GetCursorScreenPos();
  EtchH(list, after.x + px(8), after.x + width - px(8), after.y + px(3));
  ImGui::Dummy(ImVec2(width, px(7)));
  for (size_t i = 0; i < w.list.projects.size() && i < w.view.counts.size(); ++i) {
    row(w.list.projects[i], w.list.projects[i].c_str(), w.view.counts[i], "project:" + w.list.projects[i]);
  }
}

void DirectorUi::DrawSceneRow(int row, float width, float height, const Rect& panel, bool* open) {
  ScenesWindow& w = scenes_;
  const SavedFilm& film = w.list.films[static_cast<size_t>(w.view.films[static_cast<size_t>(row)])];
  const std::string path = film.path;
  ImDrawList* list = ImGui::GetWindowDrawList();
  const ImGuiIO& io = ImGui::GetIO();
  const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + width, min.y + height);
  ImGui::PushID(path.c_str());
  const bool clicked = ImGui::InvisibleButton("##film", ImVec2(width, height));
  const bool hovered = ImGui::IsItemHovered(), pressed = ImGui::IsItemActivated();
  NoteBox("scene:" + SceneName(film.project, film.name));
  // Pressed on one that is chosen already it may be the beginning of a drag of all of them: only let go of it is it chosen alone.
  if (pressed) {
    w.dragged = false;
    w.in_projects = false;
    w.said.clear();
    if (io.KeyCtrl || io.KeyShift || !w.chosen.count(path)) ChooseScene(row, io.KeyCtrl, io.KeyShift);
  } else if (clicked && !w.dragged && !io.KeyCtrl && !io.KeyShift) {
    ChooseScene(row, false, false);
  }
  if (hovered && !io.KeyCtrl && !io.KeyShift && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) *open = true;
  if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
    if (!w.chosen.count(path)) ChooseScene(row, false, false);
    w.at = path;
    w.at_row = row;
    w.menu = ScenesWindow::Menu::Scenes;
  }
  const bool chosen = w.chosen.count(path) != 0;
  if (chosen && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip | ImGuiDragDropFlags_SourceNoHoldToOpenOthers)) {
    w.dragged = true;
    ImGui::SetDragDropPayload(kPayload, nullptr, 0);
    const std::string label = w.chosen.size() == 1 ? film.name : Counted(w.chosen.size());
    ImDrawList* front = ImGui::GetForegroundDrawList();
    const float label_w = std::min(px(260), TextWidth(fonts_.body, label)) + px(20);
    const ImVec2 at(io.MousePos.x + px(14), io.MousePos.y + px(10)), to(at.x + label_w, at.y + px(28));
    SoftShadow(front, at, to, px(6), px(6), 105);
    Raised(front, at, to, px(6), Hex(0x3A3A3A), Hex(0x2C2C2C));
    DrawTextFit(front, fonts_.body, ImVec2(at.x + px(10), at.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)), label_w - px(20), color::kText, label);
    ImGui::EndDragDropSource();
  }
  ImGui::PopID();

  RowPlate(list, min, ImVec2(max.x, max.y - Pixel()), chosen, hovered);
  // Its moving preview beside the window, where there is room for one.
  if (hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && std::max(panel.x, in_->width - panel.right()) >= px(200)) {
    HoverScene(film.name, path, {}, Rect{min.x, min.y, width, height}, panel);
  }
  const ImVec2 picture_min(min.x + px(6), min.y + std::round((height - px(kPictureHeight)) * 0.5f));
  const ImVec2 picture_max(picture_min.x + px(kPictureWidth), picture_min.y + px(kPictureHeight));
  const SmallPicture picture = host_->FilmPicture(path);
  if (picture.texture) {
    list->AddImageRounded(picture.texture, picture_min, picture_max, picture.uv0, picture.uv1, IM_COL32_WHITE, px(3));
  } else {
    Recessed(list, picture_min, picture_max, px(3), color::kInsetHover);
  }
  const float caption = fonts_.caption->FontSize, body = fonts_.body->FontSize, gap = px(5);
  const float text_x = picture_max.x + px(12), text_y = min.y + std::round((height - body - gap - caption) * 0.5f);
  const bool is_open = SamePath(path, doc_->file_path());
  const float open_w = is_open ? TextWidth(fonts_.caption, "Open now") + px(12) : 0.0f;
  const float room = max.x - text_x - px(12) - open_w;
  if (hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && TextWidth(fonts_.body, film.name) > room) Tooltip(film.name, {});
  DrawTextFit(list, fonts_.body, ImVec2(text_x, text_y), room, color::kText, film.name);
  std::string when = WhenText(film.modified);
  if (w.shown == kAllProjects && !film.project.empty()) {
    // The project first, cut short before the time is.
    const float when_w = TextWidth(fonts_.caption, when) + px(14);
    const float project_w = std::min(TextWidth(fonts_.caption, film.project), std::max(px(30), room - when_w));
    DrawTextFit(list, fonts_.caption, ImVec2(text_x, text_y + body + gap), project_w + Pixel(), color::kTextDim, film.project);
    list->AddText(fonts_.caption, caption, ImVec2(text_x + project_w + px(14), text_y + body + gap), color::kTextFaint, when.c_str());
  } else {
    list->AddText(fonts_.caption, caption, ImVec2(text_x, text_y + body + gap), color::kTextFaint, when.c_str());
  }
  if (is_open) {
    list->AddText(fonts_.caption, caption, ImVec2(max.x - open_w, min.y + std::round((height - caption) * 0.5f)), color::Accent(), "Open now");
  }
}

// --- its keys and menus ------------------------------------------------------------------------

void DirectorUi::SceneKeys(bool* open) {
  ScenesWindow& w = scenes_;
  const ImGuiIO& io = ImGui::GetIO();
  const bool typing = io.WantTextInput;
  const auto hit = [](ImGuiKey key, bool repeat = false) { return ImGui::IsKeyPressed(key, repeat); };
  if (io.KeyCtrl && hit(ImGuiKey_F)) w.search_focus = true;
  if (!typing && hit(ImGuiKey_LeftArrow)) w.in_projects = true;
  if (!typing && hit(ImGuiKey_RightArrow)) w.in_projects = false;
  const float view = boxes_["scenes:list"].h;
  int step = (hit(ImGuiKey_DownArrow, true) ? 1 : 0) - (hit(ImGuiKey_UpArrow, true) ? 1 : 0);
  if (w.in_projects && !typing) {
    std::vector<std::string> projects{kAllProjects, {}};
    projects.insert(projects.end(), w.list.projects.begin(), w.list.projects.end());
    const int at = static_cast<int>(std::find(projects.begin(), projects.end(), w.shown) - projects.begin());
    if (step) {
      ShowScenesOf(projects[static_cast<size_t>(std::clamp(at + step, 0, static_cast<int>(projects.size()) - 1))]);
      w.to_show_project = true;
    }
    const bool own = w.shown != kAllProjects && !w.shown.empty();
    if (own && hit(ImGuiKey_F2)) AskScenes(ScenesWindow::Ask::RenameProject, {}, w.shown);
    if (own && hit(ImGuiKey_Delete)) AskScenes(ScenesWindow::Ask::DeleteProject, {}, w.shown);
    if (hit(ImGuiKey_Enter) || hit(ImGuiKey_KeypadEnter)) w.in_projects = false;
    return;
  }
  const int page = std::max(1, static_cast<int>(view / px(kRow)) - 1);
  step += (hit(ImGuiKey_PageDown, true) ? page : 0) - (hit(ImGuiKey_PageUp, true) ? page : 0);
  const int last = static_cast<int>(w.view.films.size()) - 1;
  if (!typing && hit(ImGuiKey_Home)) step = -last;
  if (!typing && hit(ImGuiKey_End)) step = last;
  if (step && last >= 0) {
    ChooseScene(std::clamp(w.at_row + step, 0, last), false, io.KeyShift);
    w.to_show = true;
    w.said.clear();
  }
  if (hit(ImGuiKey_Enter) || hit(ImGuiKey_KeypadEnter)) *open = true;
  if (typing || w.chosen.empty()) return;
  if (io.KeyCtrl && hit(ImGuiKey_A)) {
    for (const int at : w.view.films) w.chosen.insert(w.list.films[static_cast<size_t>(at)].path);
  }
  if (io.KeyCtrl && hit(ImGuiKey_D)) DoScenes([films = ChosenScenes()](FilmFiles* files) { return DuplicateScenes(files, films); });
  if (hit(ImGuiKey_F2) && w.chosen.size() == 1) AskScenes(ScenesWindow::Ask::Rename, ChosenScenes(), {});
  if (hit(ImGuiKey_Delete)) AskScenes(ScenesWindow::Ask::Delete, ChosenScenes(), {});
}

bool DirectorUi::ScenesEscape() {
  if (film_dialog_ != FilmDialog::Open) return false;
  if (scenes_.ask != ScenesWindow::Ask::None) {
    scenes_.ask = ScenesWindow::Ask::None;
    return true;
  }
  if (scenes_.search.empty()) return false;
  scenes_.search.clear();
  scenes_.at_row = 0;
  ImGui::ClearActiveID();   // it has what was typed so far
  return true;
}

void DirectorUi::DrawSceneMenus() {
  ScenesWindow& w = scenes_;
  if (w.menu != ScenesWindow::Menu::None) ImGui::OpenPopup(w.menu == ScenesWindow::Menu::Scenes ? kSceneMenu : kProjectMenu);
  w.menu = ScenesWindow::Menu::None;
  for (const char* menu : {kSceneMenu, kProjectMenu}) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
    const bool shown = ImGui::BeginPopup(menu);
    if (shown) {
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
      ImGui::PushFont(fonts_.body);
      ImGui::Dummy(ImVec2(px(230), 0));   // no narrower than the top bar's menus
      if (menu == kSceneMenu) SceneMenuRows();
      else SceneProjectMenuRows();
      ImGui::PopFont();
      ImGui::PopStyleVar();
      ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
  }
}

// What a menu is about, small over its rows.
static void MenuHeading(ImFont* font, const std::string& text) {
  ImGui::PushFont(font);
  ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(color::kTextFaint));
  ImGui::TextUnformatted(text.c_str());
  ImGui::PopStyleColor();
  ImGui::PopFont();
}

void DirectorUi::SceneMenuRows() {
  ScenesWindow& w = scenes_;
  const std::vector<std::string> films = ChosenScenes();
  if (films.empty()) {   // they went while it was open
    ImGui::CloseCurrentPopup();
    return;
  }
  const bool one = films.size() == 1;
  MenuHeading(fonts_.caption, one ? FilmNameOf(films.front()) : Counted(films.size()));
  if (MenuRow("Open", "Enter", false, one)) OpenChosenScene();
  NoteBox("scenes:menu:open");
  ImGui::Separator();
  if (BeginMenuRow("Move to")) {
    const auto move = [&](const std::string& project, const char* label) {
      ImGui::PushID(label);
      const bool there = std::all_of(films.begin(), films.end(), [&](const std::string& path) {
        return std::any_of(w.list.films.begin(), w.list.films.end(), [&](const SavedFilm& film) { return film.path == path && film.project == project; });
      });
      if (MenuRow(label, nullptr, there, !there)) {
        DoScenes([now = ScenesNow(), films, project](FilmFiles* files) { return MoveScenes(files, now, films, project); });
      }
      NoteBox("scenes:move:" + (project.empty() ? std::string("none") : project));
      ImGui::PopID();
    };
    move({}, "No project");
    for (const std::string& project : w.list.projects) move(project, project.c_str());
    ImGui::Separator();
    if (MenuRow("New project...")) AskScenes(ScenesWindow::Ask::NewProject, films, {});
    NoteBox("scenes:move-new");
    ImGui::EndMenu();
  }
  NoteBox("scenes:menu:move");
  if (MenuRow("Rename...", "F2", false, one)) AskScenes(ScenesWindow::Ask::Rename, films, {});
  NoteBox("scenes:menu:rename");
  if (MenuRow("Duplicate", "Ctrl+D")) DoScenes([films](FilmFiles* files) { return DuplicateScenes(files, films); });
  NoteBox("scenes:menu:duplicate");
  if (host_->Queue()) {
    if (MenuRow("Add to the render queue")) QueueScenes(films);
    NoteBox("scenes:menu:queue");
  }
  if (MenuRow("Export...", nullptr, false, !sharing_ && !PickingFile())) AskExport(films, {});
  NoteBox("scenes:menu:export");
  if (MenuRow("Show in Explorer", nullptr, false, one)) {
    std::string error;
    if (!ShowFile(films.front(), &error)) w.said = "Explorer did not open: " + error + ".";
  }
  ImGui::Separator();
  if (MenuRow("Delete...", "Del")) AskScenes(ScenesWindow::Ask::Delete, films, {});
  NoteBox("scenes:menu:delete");
}

void DirectorUi::SceneProjectMenuRows() {
  ScenesWindow& w = scenes_;
  const std::string project = w.menu_project;
  std::vector<std::string> films;
  for (const int at : ViewFilms(w.list, project, {}, w.by_name).films) films.push_back(w.list.films[static_cast<size_t>(at)].path);
  MenuHeading(fonts_.caption, (project == kAllProjects ? "All scenes" : project.empty() ? "No project" : project) + ", " + Counted(films.size()));
  if (host_->Queue()) {
    if (MenuRow("Add its scenes to the render queue", nullptr, false, !films.empty())) QueueScenes(films);
    NoteBox("scenes:menu:queue-project");
  }
  const bool own = project != kAllProjects && !project.empty();
  if (own) {
    if (MenuRow("Export...", nullptr, false, !films.empty() && !sharing_ && !PickingFile())) AskExport(films, project);
    NoteBox("scenes:menu:export-project");
  }
  if (MenuRow("Show in Explorer")) ShowProjectFolder(project);
  if (!own) return;
  ImGui::Separator();
  if (MenuRow("Rename...")) AskScenes(ScenesWindow::Ask::RenameProject, {}, project);
  NoteBox("scenes:menu:rename-project");
  if (MenuRow("Delete...")) AskScenes(ScenesWindow::Ask::DeleteProject, {}, project);
  NoteBox("scenes:menu:delete-project");
}

// --- its questions -----------------------------------------------------------------------------

void DirectorUi::DrawSceneQuestion() {
  using Ask = ScenesWindow::Ask;
  ScenesWindow& w = scenes_;
  const bool names = w.ask == Ask::Rename || w.ask == Ask::NewProject || w.ask == Ask::RenameProject;
  const float pad = px(20), caption = fonts_.caption->FontSize, body = fonts_.body->FontSize;
  std::vector<std::string> inside;   // the project's scenes
  if (w.ask == Ask::DeleteProject) {
    for (const SavedFilm& film : w.list.films) {
      if (film.project == w.project) inside.push_back(film.path);
    }
  }
  // What is asked, and what comes of it.
  std::string title, note, does = "Delete";
  std::vector<std::string> lines;
  if (w.ask == Ask::Rename) title = "Rename " + FilmNameOf(w.about.front()), does = "Rename";
  if (w.ask == Ask::RenameProject) title = "Rename the project " + w.project, does = "Rename";
  if (w.ask == Ask::NewProject) title = "New project", does = "Create";
  if (w.ask == Ask::DeleteProject) {
    title = "Delete the project " + w.project + "?";
    lines.push_back(inside.empty() ? "There are no scenes in it."
                                   : "Its " + Counted(inside.size()) + (inside.size() == 1 ? " is" : " are") + " kept, and moved to No project.");
  }
  if (w.ask == Ask::Delete) {
    title = w.about.size() == 1 ? "Delete " + FilmNameOf(w.about.front()) + "?" : "Delete " + Counted(w.about.size()) + "?";
    constexpr size_t kNamed = 5;
    for (size_t i = 0; w.about.size() > 1 && i < w.about.size() && i < kNamed; ++i) {
      const SavedFilm film = PlaceOf(w.about[i], FilmsFolders());
      lines.push_back(SceneName(film.project, film.name));
    }
    if (w.about.size() > kNamed) lines.back() = "and " + std::to_string(w.about.size() - kNamed + 1) + " more";
    lines.push_back(w.about.size() == 1 ? "It goes to the recycle bin." : "They go to the recycle bin.");
    if (std::any_of(w.about.begin(), w.about.end(), [this](const std::string& path) { return SamePath(path, doc_->file_path()); })) {
      lines.push_back((w.about.size() == 1 ? "It" : FilmNameOf(doc_->file_path())) + " is open now. It stays open, but is no longer saved.");
    }
  }

  const Rect panel = BeginDialog("##scene-question", px(470), px(names ? 172.0f : 118.0f) + static_cast<float>(lines.size()) * (body + px(6)));
  ImDrawList* list = ImGui::GetWindowDrawList();
  float y = panel.y + pad;
  DrawTextFit(list, fonts_.title, ImVec2(panel.x + pad, y), panel.w - pad * 2, color::kText, title);
  y += fonts_.title->FontSize + px(12);
  bool ok = true;
  if (names) {
    const ImVec2 min(panel.x + pad, y), max(panel.right() - pad, y + px(34));
    Recessed(list, min, max, px(6), color::kInsetHover);
    ImGui::SetCursorScreenPos(min);
    PushWellStyle(px(10), px(34));
    ImGui::SetNextItemWidth(max.x - min.x);
    if (w.name_focus) ImGui::SetKeyboardFocusHere();
    ImGui::InputText("##scene-name", w.name, sizeof(w.name), ImGuiInputTextFlags_AutoSelectAll);
    const bool typing = ImGui::IsItemActive();
    PopWellStyle();
    if (typing) FocusRim(list, min, max, px(6));
    NoteBox("scenes:name");
    y = max.y + px(9);
    std::string name, error;
    if (w.ask == Ask::Rename) {
      const std::string& path = w.about.front();
      ok = std::string(w.name).find_first_not_of(' ') != std::string::npos;
      name = SafeFileName(w.name);
      const std::string to = path.substr(0, path.find_last_of("\\/") + 1) + name + kFilmExtension;
      if (ok && !SameName(to, path) && FileExists(to)) error = "There is a scene of that name already.";
      note = ok ? "The file is called " + name + kFilmExtension : std::string();
    } else {
      ok = ProjectName(w.name, &name, &error);
      const bool there = ok && !SameName(name, w.project) &&
                         std::any_of(w.list.projects.begin(), w.list.projects.end(), [&](const std::string& one) { return SameName(one, name); });
      if (there) error = "There is a project of that name already.";
      else if (!ok) error = w.name[0] ? static_cast<char>(std::toupper(error[0])) + error.substr(1) + "." : std::string();
      note = w.ask != Ask::NewProject ? "Its folder is called that too." : w.about.empty() ? "It is a folder in the Films folder." : Counted(w.about.size()) + (w.about.size() == 1 ? " moves" : " move") + " into it.";
    }
    ok = ok && error.empty();
    DrawTextFit(list, fonts_.caption, ImVec2(panel.x + pad, y), panel.w - pad * 2, error.empty() ? color::kTextFaint : color::Accent(), error.empty() ? note : error);
    y += caption;
  }
  for (const std::string& line : lines) {
    DrawTextFit(list, fonts_.body, ImVec2(panel.x + pad, y), panel.w - pad * 2, color::kTextDim, line);
    y += body + px(6);
  }
  const float button_y = panel.bottom() - pad - px(32), does_w = DialogButtonWidth(does.c_str()), cancel_w = DialogButtonWidth("Cancel##scenes");
  const ImVec2 does_min(panel.right() - pad - does_w, button_y);
  const bool now = ImGui::GetFrameCount() != w.asked_frame;
  bool yes = DialogButton(does.c_str(), does_min, does_w, names ? 1 : 2, ok);
  NoteBox("scenes:yes");
  const bool cancel = DialogButton("Cancel##scenes", ImVec2(does_min.x - px(10) - cancel_w, button_y), cancel_w, 0) || (now && ClickedBeside(panel));
  NoteBox("scenes:no");
  yes = yes || (ok && now && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)));
  w.name_focus = false;
  ImGui::End();
  if (yes) {
    if (w.ask == Ask::DeleteProject) w.about = std::move(inside);
    AnswerScenes(w.name);
  }
  if (yes || cancel) w.ask = Ask::None;
}

void DirectorUi::AnswerScenes(const std::string& name) {
  using Ask = ScenesWindow::Ask;
  const ScenesWindow& w = scenes_;
  DoScenes([ask = w.ask, now = ScenesNow(), films = w.about, project = w.project, name, bin = host_->RecycleBin()](FilmFiles* files) {
    switch (ask) {
      case Ask::Rename: return RenameScene(files, now, films.front(), name);
      case Ask::Delete: return DeleteScenes(files, now, films, bin);
      case Ask::NewProject: return MakeScenesProject(files, now, films, name);
      case Ask::RenameProject: return RenameScenesProject(files, now, project, name);
      case Ask::DeleteProject: return DeleteScenesProject(files, now, films, project, bin);
      case Ask::None: break;
    }
    return ScenesDone();
  });
}

}  // namespace gta6d::ui
