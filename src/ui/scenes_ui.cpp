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

bool IsMissionView(const std::string& shown) { return shown == kStoryMissions || shown == kSideMissions; }
bool IsCinematicView(const std::string& shown) { return shown == kStoryCinematics || shown == kSideCinematics; }
bool IsCatalogView(const std::string& shown) { return IsMissionView(shown) || IsCinematicView(shown); }

bool ContainsFold(std::string_view haystack, std::string_view needle) {
  if (needle.empty()) return true;
  if (needle.size() > haystack.size()) return false;
  for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool match = true;
    for (size_t j = 0; j < needle.size(); ++j) {
      if (std::tolower(static_cast<unsigned char>(haystack[i + j])) !=
          std::tolower(static_cast<unsigned char>(needle[j]))) {
        match = false;
        break;
      }
    }
    if (match) return true;
  }
  return false;
}

bool MissionMatchesSearch(const MissionEntry& m, const std::string& search) {
  if (search.empty()) return true;
  // Every whitespace-separated word must match somewhere in the mission or its checkpoints.
  size_t pos = 0;
  while (pos < search.size()) {
    while (pos < search.size() && std::isspace(static_cast<unsigned char>(search[pos]))) ++pos;
    if (pos >= search.size()) break;
    size_t end = pos;
    while (end < search.size() && !std::isspace(static_cast<unsigned char>(search[end]))) ++end;
    const std::string_view word(search.data() + pos, end - pos);
    bool hit = ContainsFold(m.name, word) || ContainsFold(m.chapter, word) || ContainsFold(m.area, word) ||
               ContainsFold(m.lead, word);
    for (const MissionCheckpoint& cp : m.checkpoints) {
      if (hit) break;
      if (ContainsFold(cp.name, word) || ContainsFold(cp.detail, word)) hit = true;
    }
    if (!hit) return false;
    pos = end;
  }
  return true;
}

bool CinematicMatchesSearch(const CinematicEntry& c, const std::string& search) {
  if (search.empty()) return true;
  size_t pos = 0;
  while (pos < search.size()) {
    while (pos < search.size() && std::isspace(static_cast<unsigned char>(search[pos]))) ++pos;
    if (pos >= search.size()) break;
    size_t end = pos;
    while (end < search.size() && !std::isspace(static_cast<unsigned char>(search[end]))) ++end;
    const std::string_view word(search.data() + pos, end - pos);
    const bool hit = ContainsFold(c.mission_name, word) || ContainsFold(c.checkpoint_name, word) ||
                     ContainsFold(c.checkpoint_detail, word) || ContainsFold(c.chapter, word) ||
                     ContainsFold(c.area, word) || ContainsFold(c.lead, word);
    if (!hit) return false;
    pos = end;
  }
  return true;
}

const SavedFilm* FindSavedCinematic(const FilmList& list, const std::string& scene_name) {
  const size_t slash = scene_name.find('/');
  const std::string project = slash == std::string::npos ? std::string() : scene_name.substr(0, slash);
  const std::string name = slash == std::string::npos ? scene_name : scene_name.substr(slash + 1);
  for (const SavedFilm& f : list.films) {
    if (SameName(f.project, project) && SameName(f.name, name)) return &f;
  }
  return nullptr;
}

void DrawChevron(ImDrawList* list, ImVec2 center, float size, bool open, ImU32 col) {
  const float r = size * 0.38f;
  ImVec2 pts[3];
  if (open) {
    pts[0] = ImVec2(center.x - r, center.y - r * 0.55f);
    pts[1] = ImVec2(center.x, center.y + r * 0.65f);
    pts[2] = ImVec2(center.x + r, center.y - r * 0.55f);
  } else {
    pts[0] = ImVec2(center.x - r * 0.45f, center.y - r);
    pts[1] = ImVec2(center.x + r * 0.65f, center.y);
    pts[2] = ImVec2(center.x - r * 0.45f, center.y + r);
  }
  list->AddPolyline(pts, 3, col, ImDrawFlags_None, std::max(1.2f, Pixel() * 1.4f));
}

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
  if (w.shown != kAllProjects && !w.shown.empty() && !IsCatalogView(w.shown) && w.read != 0) {
    // One that was renamed or removed in Explorer meanwhile, or is written with other letters large.
    const auto there = std::find_if(w.list.projects.begin(), w.list.projects.end(), [&w](const std::string& name) { return SameName(name, w.shown); });
    w.shown = there == w.list.projects.end() ? kAllProjects : *there;
  }
  const std::string view_project = IsCatalogView(w.shown) ? std::string(kAllProjects) : w.shown;
  const std::string key = std::to_string(w.read) + (w.by_name ? "\nname\n" : "\nsaved\n") + view_project + '\n' + w.search;
  if (w.view_for == key) return;
  w.view_for = key;
  w.view = ViewFilms(w.list, view_project, w.search, w.by_name);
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

void DirectorUi::OpenMissionsView(MissionKind kind, const std::string& expand_mission_id, int pick_checkpoint) {
  RunAction("open-film");
  scenes_.shown = kind == MissionKind::Story ? kStoryMissions : kSideMissions;
  scenes_.expanded_mission = expand_mission_id;
  scenes_.chosen_mission = expand_mission_id;
  scenes_.chosen_checkpoint = pick_checkpoint;
  scenes_.to_show = !expand_mission_id.empty();
  scenes_.in_projects = false;
  scenes_.said.clear();
}

// --- the window --------------------------------------------------------------------------------

void DirectorUi::DrawScenes() {
  ScenesWindow& w = scenes_;
  FindScenes();
  const std::vector<MissionEntry> all_missions = host_->Missions();
  const std::vector<CinematicEntry> all_cinematics = ExtractCinematics(all_missions);
  if (IsCatalogView(w.shown) && all_missions.empty()) w.shown = kAllProjects;
  const bool in_missions = IsMissionView(w.shown);
  const bool in_cinematics = IsCinematicView(w.shown);
  const bool in_catalog = in_missions || in_cinematics;
  const float pad = px(20);
  const Rect panel = BeginDialog("##film-dialog", px(880), px(590));
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float caption = fonts_.caption->FontSize, body = fonts_.body->FontSize;
  bool open = false;
  bool start_mission = false;
  bool open_cinematic = false;
  bool rerecord_cinematic = false;
  const bool quiet = w.ask == ScenesWindow::Ask::None;   // no question over it

  // Its name and where the films are; the order and the search at the right.
  const float tools = px(30);
  const float search_w = std::clamp(panel.w * 0.28f, px(130), px(240)), order_w = px(150);
  const float tools_y = panel.y + pad;
  float y = panel.y + pad;
  list->AddText(fonts_.title, fonts_.title->FontSize, ImVec2(panel.x + pad, y), color::kText, "Scenes");
  y += fonts_.title->FontSize + px(6);
  const std::string subtitle =
      in_missions    ? (w.shown == kStoryMissions
                            ? "Story missions  \xC2\xB7  Play from any checkpoint with your outfits"
                            : "Side missions  \xC2\xB7  Play from any checkpoint with your outfits")
      : in_cinematics ? (w.shown == kStoryCinematics
                            ? "Story cinematics  \xC2\xB7  Open any cutscene directly as a Director project"
                            : "Side cinematics  \xC2\xB7  Open any cutscene directly as a Director project")
                      : FilmsWhere();
  DrawTextFit(list, fonts_.caption, ImVec2(panel.x + pad, y), panel.w - pad * 2 - search_w - order_w - px(24), color::kTextFaint, subtitle);
  y += caption + px(14);
  {
    const ImVec2 min(panel.right() - pad - search_w, tools_y), max(min.x + search_w, min.y + tools);
    const bool active = ImGui::GetActiveID() == ImGui::GetID("##scene-search");
    Recessed(list, min, max, px(6), active || ImGui::IsMouseHoveringRect(min, max) ? color::kInsetHover : color::kInset);
    if (active) FocusRim(list, min, max, px(6));
    DrawIcon(list, Icon::Search, ImVec2(min.x + px(16), min.y + tools * 0.5f), px(14), color::kTextDim);
    if (w.search.empty()) {
      list->AddText(fonts_.body, body, ImVec2(min.x + px(30), min.y + std::round((tools - body) * 0.5f)), color::kTextFaint,
                    in_missions ? "Search missions" : in_cinematics ? "Search cinematics" : "Search");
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
    const char* const labels[] = {in_catalog ? "Story order" : "Last saved", "Name"};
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
  if (in_missions) {
    DrawMissionList(row_w, all_missions, &start_mission);
  } else if (in_cinematics) {
    DrawCinematicList(row_w, all_cinematics, &open_cinematic);
  } else if (w.view.films.empty()) {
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
  const CinematicNow cin_now = host_->CinematicState();
  const std::string line = in_missions
                               ? (!w.said.empty()
                                      ? w.said
                                      : "Click a mission to inspect checkpoints. Double-click any checkpoint to jump in and play.")
                           : in_cinematics
                               ? (cin_now.busy
                                      ? (cin_now.detail.empty() ? "Capturing cinematic..." : cin_now.detail)
                                      : !w.said.empty()
                                            ? w.said
                                            : "Double-click any cinematic to open its Director project (auto-captures the first time).")
                               : !sharing.empty()       ? sharing
                               : !w.said.empty()        ? w.said
                               : w.chosen.size() > 1    ? Counted(w.chosen.size()) + " chosen."
                               : w.list.films.empty()   ? std::string()
                                                        : "Drag scenes onto a project to move them. A right click has more.";
  DrawTextFit(list, fonts_.caption, ImVec2(panel.x + pad, said_y), panel.w - pad * 2,
              !sharing.empty() || w.said.empty() || w.said_well ? color::kTextFaint : color::Accent(), line);
  if (TextWidth(fonts_.caption, line) > panel.w - pad * 2) {
    ImGui::SetCursorScreenPos(ImVec2(panel.x + pad, said_y - px(4)));
    ImGui::InvisibleButton("##said", ImVec2(panel.w - pad * 2, caption + px(8)));
    if (ImGui::IsItemHovered()) Tooltip(line, {});
  }

  // Footer controls: Missions & Cinematics views show outfit continuity + launch/open actions;
  // User scenes view keeps Show the folder, Import, Cancel and Open.
  bool cancel = false;
  const float cancel_w = DialogButtonWidth("Cancel##open");
  if (in_missions || in_cinematics) {
    // Keep current outfits checkbox on the left.
    const float check_sz = px(16);
    const std::string keep_label = "Keep current outfits";
    const float keep_w = check_sz + px(8) + TextWidth(fonts_.body, keep_label) + px(6);
    const ImVec2 kmin(panel.x + pad, button_y);
    ImGui::SetCursorScreenPos(kmin);
    if (ImGui::InvisibleButton("##keep-outfits", ImVec2(keep_w, px(32)))) w.keep_outfits = !w.keep_outfits;
    const bool khov = ImGui::IsItemHovered();
    NoteBox("scenes:keep-outfits");
    const ImVec2 bmin(kmin.x, kmin.y + std::round((px(32) - check_sz) * 0.5f));
    const ImVec2 bmax(bmin.x + check_sz, bmin.y + check_sz);
    Recessed(list, bmin, bmax, px(4), w.keep_outfits ? WithAlpha(color::Accent(), 45u) : khov ? color::kInsetHover : color::kInset);
    if (w.keep_outfits) {
      list->AddRect(bmin, bmax, color::Accent(), px(4), 0, Pixel());
      const ImVec2 ck[3] = {ImVec2(bmin.x + check_sz * 0.24f, bmin.y + check_sz * 0.52f),
                            ImVec2(bmin.x + check_sz * 0.44f, bmin.y + check_sz * 0.72f),
                            ImVec2(bmin.x + check_sz * 0.78f, bmin.y + check_sz * 0.30f)};
      list->AddPolyline(ck, 3, color::Accent(), ImDrawFlags_None, std::max(1.5f, Pixel() * 1.6f));
    }
    list->AddText(fonts_.body, body, ImVec2(bmax.x + px(8), kmin.y + std::round((px(32) - body) * 0.5f)),
                  khov || w.keep_outfits ? color::kText : color::kTextDim, keep_label.c_str());
    if (khov) {
      Tooltip("Preserves Jason and Lucia's active outfits across the launch so you can keep continuity.", {});
    }

    if (in_missions) {
      const char* start_label = w.chosen_checkpoint >= 0 ? "Start checkpoint" : "Start mission";
      const float start_w = DialogButtonWidth(start_label);
      const ImVec2 start_min(panel.right() - pad - start_w, button_y);
      if (DialogButton(start_label, start_min, start_w, 1, !w.chosen_mission.empty())) start_mission = true;
      NoteBox("scenes:start-mission");
      if (DialogButton("Cancel##open", ImVec2(start_min.x - px(10) - cancel_w, button_y), cancel_w, 0)) cancel = true;
    } else {
      const CinematicEntry* picked_cin = FindCinematic(all_cinematics, w.chosen_cinematic);
      const bool already_saved = picked_cin && FindSavedCinematic(w.list, picked_cin->scene_name) != nullptr;
      if (cin_now.busy) {
        const float stop_w = DialogButtonWidth("Stop capture");
        const ImVec2 stop_min(panel.right() - pad - stop_w, button_y);
        if (DialogButton("Stop capture", stop_min, stop_w, 2)) {
          std::string err;
          if (!host_->CancelCinematic(&err)) {
            w.said = err;
            w.said_well = false;
          }
        }
        if (DialogButton("Cancel##open", ImVec2(stop_min.x - px(10) - cancel_w, button_y), cancel_w, 0)) cancel = true;
      } else {
        const char* primary_label = already_saved ? "Open project" : "Capture & open";
        const float primary_w = DialogButtonWidth(primary_label);
        const ImVec2 primary_min(panel.right() - pad - primary_w, button_y);
        if (DialogButton(primary_label, primary_min, primary_w, 1, picked_cin != nullptr)) open_cinematic = true;
        NoteBox("scenes:open-cinematic");
        float next_x = primary_min.x - px(10);
        if (already_saved) {
          const float recap_w = DialogButtonWidth("Re-capture");
          const ImVec2 recap_min(next_x - recap_w, button_y);
          if (DialogButton("Re-capture", recap_min, recap_w, 0, picked_cin != nullptr)) rerecord_cinematic = true;
          NoteBox("scenes:recapture-cinematic");
          next_x = recap_min.x - px(10);
        }
        if (DialogButton("Cancel##open", ImVec2(next_x - cancel_w, button_y), cancel_w, 0)) cancel = true;
      }
    }
  } else {
    const float folder_w = DialogButtonWidth("Show the folder"), open_w = DialogButtonWidth("Open");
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
  }
  if (quiet && !AnyPopup() && !w.popup) SceneKeys(in_missions ? &start_mission : in_cinematics ? &open_cinematic : &open);
  DrawSceneMenus();
  cancel = cancel || (quiet && ClickedBeside(panel));
  w.popup = AnyPopup();
  ImGui::End();
  film_dialog_focus_ = false;
  if (!quiet) {
    DrawSceneQuestion();
  } else if (start_mission) {
    StartChosenMission(all_missions);
  } else if (open_cinematic || rerecord_cinematic) {
    OpenChosenCinematic(all_cinematics, rerecord_cinematic);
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
  if (!w.list.projects.empty()) {
    const ImVec2 after = ImGui::GetCursorScreenPos();
    EtchH(list, after.x + px(8), after.x + width - px(8), after.y + px(3));
    ImGui::Dummy(ImVec2(width, px(7)));
    for (size_t i = 0; i < w.list.projects.size() && i < w.view.counts.size(); ++i) {
      row(w.list.projects[i], w.list.projects[i].c_str(), w.view.counts[i], "project:" + w.list.projects[i]);
    }
  }

  // Dedicated Stock Missions section: completely separate from user scenes & projects.
  const std::vector<MissionEntry> missions = host_->Missions();
  if (!missions.empty()) {
    int story_count = 0;
    int side_count = 0;
    for (const MissionEntry& m : missions) {
      if (!MissionMatchesSearch(m, w.search)) continue;
      if (m.kind == MissionKind::Story) ++story_count;
      else ++side_count;
    }
    const ImVec2 div = ImGui::GetCursorScreenPos();
    EtchH(list, div.x + px(8), div.x + width - px(8), div.y + px(6));
    ImGui::Dummy(ImVec2(width, px(13)));
    const ImVec2 head = ImGui::GetCursorScreenPos();
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(head.x + px(12), head.y), color::kTextFaint, "MISSIONS");
    ImGui::Dummy(ImVec2(width, fonts_.caption->FontSize + px(5)));

    const auto mission_row = [&](const std::string& key, const char* label, int count, const std::string& box) {
      const ImVec2 at = ImGui::GetCursorScreenPos();
      ImGui::PushID(box.c_str());
      const bool clicked = ImGui::InvisibleButton("##mission-group", ImVec2(width, height));
      const bool hovered = ImGui::IsItemHovered();
      NoteBox("scenes:" + box);
      const bool current = w.shown == key;
      RowPlate(list, ImVec2(at.x + px(2), at.y + px(1)), ImVec2(at.x + width - px(2), at.y + height - px(1)), current, hovered);
      ImGui::PopID();
      const std::string number = std::to_string(count);
      const float number_w = TextWidth(fonts_.caption, number), room = width - px(30) - number_w;
      DrawTextFit(list, fonts_.body, ImVec2(at.x + px(12), at.y + std::round((height - fonts_.body->FontSize) * 0.5f)),
                  room, current ? color::Accent() : count ? color::kText : color::kTextDim, label);
      list->AddText(fonts_.caption, fonts_.caption->FontSize,
                    ImVec2(at.x + width - px(10) - number_w, at.y + std::round((height - fonts_.caption->FontSize) * 0.5f)),
                    color::kTextFaint, number.c_str());
      if (clicked) {
        if (w.shown != key) {
          w.shown = key;
          w.chosen_mission.clear();
          w.chosen_checkpoint = -1;
          w.said.clear();
        }
        w.in_projects = false;
      }
    };
    mission_row(kStoryMissions, "Story missions", story_count, "missions:story");
    mission_row(kSideMissions, "Side missions", side_count, "missions:side");

    // Dedicated Cinematics section: opens directly as a Director project file for any cutscene.
    const std::vector<CinematicEntry> cinematics = ExtractCinematics(missions);
    int story_cin_count = 0;
    int side_cin_count = 0;
    for (const CinematicEntry& c : cinematics) {
      if (!CinematicMatchesSearch(c, w.search)) continue;
      if (c.kind == MissionKind::Story) ++story_cin_count;
      else ++side_cin_count;
    }
    const ImVec2 cdiv = ImGui::GetCursorScreenPos();
    EtchH(list, cdiv.x + px(8), cdiv.x + width - px(8), cdiv.y + px(6));
    ImGui::Dummy(ImVec2(width, px(13)));
    const ImVec2 chead = ImGui::GetCursorScreenPos();
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(chead.x + px(12), chead.y), color::kTextFaint, "CINEMATICS");
    ImGui::Dummy(ImVec2(width, fonts_.caption->FontSize + px(5)));
    mission_row(kStoryCinematics, "Story cinematics", story_cin_count, "cinematics:story");
    mission_row(kSideCinematics, "Side cinematics", side_cin_count, "cinematics:side");
  }
}

void DirectorUi::DrawMissionList(float width, const std::vector<MissionEntry>& all_missions, bool* start_mission) {
  ScenesWindow& w = scenes_;
  const MissionKind want = w.shown == kStoryMissions ? MissionKind::Story : MissionKind::Side;
  std::vector<const MissionEntry*> shown;
  shown.reserve(all_missions.size());
  for (const MissionEntry& m : all_missions) {
    if (m.kind == want && MissionMatchesSearch(m, w.search)) shown.push_back(&m);
  }
  std::sort(shown.begin(), shown.end(), [&w](const MissionEntry* a, const MissionEntry* b) {
    if (w.by_name) return NameBefore(a->name, b->name);
    if (a->order != b->order) return a->order < b->order;
    return NameBefore(a->name, b->name);
  });

  if (shown.empty()) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.body, at.x + px(10), at.y + px(10), width - px(20),
         w.search.empty() ? "No missions available in this category." : "No mission or checkpoint matches that search.");
    return;
  }

  ImDrawList* list = ImGui::GetWindowDrawList();
  const float body = fonts_.body->FontSize, caption = fonts_.caption->FontSize;
  const float row_h = px(52);
  const float cp_h = px(44);
  std::string last_chapter;

  for (const MissionEntry* mp : shown) {
    const MissionEntry& m = *mp;
    if (!w.by_name && !m.chapter.empty() && m.chapter != last_chapter) {
      last_chapter = m.chapter;
      const ImVec2 ch_at = ImGui::GetCursorScreenPos();
      const float ch_h = px(26);
      std::string upper = m.chapter;
      for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
      const float tw = TextWidth(fonts_.caption, upper);
      list->AddText(fonts_.caption, caption, ImVec2(ch_at.x + px(10), ch_at.y + std::round((ch_h - caption) * 0.5f) + px(2)),
                    color::kTextFaint, upper.c_str());
      const float line_x0 = ch_at.x + px(18) + tw;
      if (line_x0 < ch_at.x + width - px(10)) {
        EtchH(list, line_x0, ch_at.x + width - px(10), ch_at.y + std::round(ch_h * 0.5f) + px(2));
      }
      ImGui::Dummy(ImVec2(width, ch_h));
    }

    const bool expanded = w.expanded_mission == m.id;
    const bool selected = w.chosen_mission == m.id && w.chosen_checkpoint < 0;
    const bool has_selected_cp = w.chosen_mission == m.id && w.chosen_checkpoint >= 0;
    const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + width, min.y + row_h);
    ImGui::PushID(m.id.c_str());
    const bool clicked = ImGui::InvisibleButton("##mission", ImVec2(width, row_h));
    const bool hovered = ImGui::IsItemHovered();
    NoteBox("mission:" + m.id);
    if (clicked) {
      w.in_projects = false;
      w.said.clear();
      if (selected && expanded) {
        w.expanded_mission.clear();
      } else {
        w.chosen_mission = m.id;
        w.chosen_checkpoint = -1;
        w.expanded_mission = m.id;
      }
    }
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
      w.chosen_mission = m.id;
      w.chosen_checkpoint = -1;
      *start_mission = true;
    }
    ImGui::PopID();

    RowPlate(list, min, ImVec2(max.x, max.y - Pixel()), selected, hovered);
    DrawChevron(list, ImVec2(min.x + px(19), min.y + row_h * 0.5f), px(12), expanded,
                selected || expanded || hovered ? color::kText : color::kTextDim);

    // Checkpoint count pill on the right.
    const size_t cp_count = m.checkpoints.size();
    const std::string pill_text = cp_count == 0 ? "Start only"
                                  : cp_count == 1 ? "1 checkpoint"
                                                  : std::to_string(cp_count) + " checkpoints";
    const float pill_w = TextWidth(fonts_.caption, pill_text) + px(14);
    const float pill_h = px(20);
    const ImVec2 pmin(max.x - px(12) - pill_w, min.y + std::round((row_h - pill_h) * 0.5f));
    const ImVec2 pmax(pmin.x + pill_w, pmin.y + pill_h);
    list->AddRectFilled(pmin, pmax, expanded ? WithAlpha(color::Accent(), 32u) : Hex(0x1E1E1E), px(4));
    list->AddRect(pmin, pmax, expanded ? WithAlpha(color::Accent(), 110u) : color::kLine, px(4), 0, Pixel());
    list->AddText(fonts_.caption, caption, ImVec2(pmin.x + px(7), pmin.y + std::round((pill_h - caption) * 0.5f)),
                  expanded ? color::Accent() : color::kTextDim, pill_text.c_str());

    const float text_x = min.x + px(34);
    const float text_room = std::max(px(40), pmin.x - text_x - px(12));
    const float gap = px(4);
    const float text_y = min.y + std::round((row_h - body - gap - caption) * 0.5f);
    DrawTextFit(list, fonts_.body, ImVec2(text_x, text_y), text_room,
                selected || has_selected_cp ? color::Accent() : color::kText, m.name);

    std::string meta;
    if (!m.lead.empty()) meta = m.lead;
    if (!m.area.empty()) meta += (meta.empty() ? "" : "  \xC2\xB7  ") + m.area;
    DrawTextFit(list, fonts_.caption, ImVec2(text_x, text_y + body + gap), text_room, color::kTextFaint, meta);

    // Inline expanded checkpoints under the mission.
    if (expanded && !m.checkpoints.empty()) {
      const float rail_x = min.x + px(19);
      const float cps_top = ImGui::GetCursorScreenPos().y;
      const float cps_bottom = cps_top + static_cast<float>(m.checkpoints.size()) * cp_h - px(6);
      list->AddRectFilled(ImVec2(rail_x, cps_top), ImVec2(rail_x + Pixel(), cps_bottom),
                          WithAlpha(color::Accent(), 95u));

      for (const MissionCheckpoint& cp : m.checkpoints) {
        const ImVec2 cmin = ImGui::GetCursorScreenPos(), cmax(cmin.x + width, cmin.y + cp_h);
        const ImVec2 rmin(cmin.x + px(30), cmin.y + px(1)), rmax(cmax.x - px(4), cmax.y - px(1));
        ImGui::PushID(cp.id.c_str());
        const bool cp_clicked = ImGui::InvisibleButton("##cp", ImVec2(width, cp_h));
        const bool cp_hovered = ImGui::IsItemHovered();
        NoteBox("checkpoint:" + m.id + ":" + std::to_string(cp.index));
        const bool cp_selected = w.chosen_mission == m.id && w.chosen_checkpoint == cp.index;
        if (cp_clicked) {
          w.in_projects = false;
          w.chosen_mission = m.id;
          w.chosen_checkpoint = cp.index;
          w.said.clear();
        }
        if (cp_hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
          w.chosen_mission = m.id;
          w.chosen_checkpoint = cp.index;
          *start_mission = true;
        }
        ImGui::PopID();

        // Horizontal tick from vertical rail to checkpoint plate.
        const float mid_y = cmin.y + cp_h * 0.5f;
        list->AddRectFilled(ImVec2(rail_x, mid_y), ImVec2(rmin.x - px(3), mid_y + Pixel()),
                            cp_selected ? color::Accent() : WithAlpha(color::Accent(), 75u));

        RowPlate(list, rmin, rmax, cp_selected, cp_hovered);
        char num[8];
        std::snprintf(num, sizeof(num), "%02d", cp.index + 1);
        const float num_w = px(24), num_h = px(18);
        const ImVec2 nmin(rmin.x + px(8), cmin.y + std::round((cp_h - num_h) * 0.5f));
        const ImVec2 nmax(nmin.x + num_w, nmin.y + num_h);
        list->AddRectFilled(nmin, nmax, cp_selected ? WithAlpha(color::Accent(), 48u) : Hex(0x191919), px(3));
        const float nw = TextWidth(fonts_.caption, num);
        list->AddText(fonts_.caption, caption,
                      ImVec2(nmin.x + std::round((num_w - nw) * 0.5f), nmin.y + std::round((num_h - caption) * 0.5f)),
                      cp_selected ? color::Accent() : color::kTextDim, num);

        const float action_w = (cp_selected || cp_hovered) ? TextWidth(fonts_.caption, "Start here") + px(14) : 0.0f;
        const float cx = nmax.x + px(10);
        const float croom = std::max(px(40), rmax.x - cx - px(10) - action_w);
        const bool has_detail = !cp.detail.empty();
        if (has_detail) {
          const float cgap = px(3);
          const float cy = cmin.y + std::round((cp_h - body - cgap - caption) * 0.5f);
          DrawTextFit(list, fonts_.body, ImVec2(cx, cy), croom, cp_selected ? color::kText : Hex(0xDCDCDC), cp.name);
          DrawTextFit(list, fonts_.caption, ImVec2(cx, cy + body + cgap), croom, color::kTextFaint, cp.detail);
        } else {
          DrawTextFit(list, fonts_.body, ImVec2(cx, cmin.y + std::round((cp_h - body) * 0.5f)), croom,
                      cp_selected ? color::kText : Hex(0xDCDCDC), cp.name);
        }
        if (cp_selected || cp_hovered) {
          list->AddText(fonts_.caption, caption,
                        ImVec2(rmax.x - action_w + px(4), cmin.y + std::round((cp_h - caption) * 0.5f)),
                        cp_selected ? color::Accent() : color::kTextDim, "Start here");
        }
        if (cp_selected && w.to_show) {
          ImGui::SetScrollHereY(0.55f);
          w.to_show = false;
        }
      }
      ImGui::Dummy(ImVec2(width, px(4)));
    }
  }
}

void DirectorUi::StartChosenMission(const std::vector<MissionEntry>& all_missions) {
  ScenesWindow& w = scenes_;
  if (w.chosen_mission.empty()) return;
  const MissionEntry* found = nullptr;
  for (const MissionEntry& m : all_missions) {
    if (m.id == w.chosen_mission) {
      found = &m;
      break;
    }
  }
  const int cp_index = std::max(0, w.chosen_checkpoint);
  std::string error;
  if (!host_->StartMission(w.chosen_mission, cp_index, w.keep_outfits, &error)) {
    w.said = error.empty() ? "Could not start the mission." : error;
    w.said_well = false;
    return;
  }
  std::string note = found ? "Starting " + found->name : "Starting mission";
  if (found && w.chosen_checkpoint >= 0) {
    for (const MissionCheckpoint& cp : found->checkpoints) {
      if (cp.index == w.chosen_checkpoint) {
        note += " (" + cp.name + ")";
        break;
      }
    }
  }
  if (w.keep_outfits) note += " with current outfits.";
  else note += ".";
  CloseFilmDialog();
  Notify(note, 1);
}

void DirectorUi::DrawCinematicList(float width, const std::vector<CinematicEntry>& all_cinematics, bool* open_cinematic) {
  ScenesWindow& w = scenes_;
  const MissionKind want = w.shown == kStoryCinematics ? MissionKind::Story : MissionKind::Side;
  std::vector<const CinematicEntry*> shown;
  shown.reserve(all_cinematics.size());
  for (const CinematicEntry& c : all_cinematics) {
    if (c.kind == want && CinematicMatchesSearch(c, w.search)) shown.push_back(&c);
  }
  std::sort(shown.begin(), shown.end(), [&w](const CinematicEntry* a, const CinematicEntry* b) {
    if (w.by_name) {
      if (a->mission_name != b->mission_name) return NameBefore(a->mission_name, b->mission_name);
      return a->checkpoint_index < b->checkpoint_index;
    }
    if (a->order != b->order) return a->order < b->order;
    return a->checkpoint_index < b->checkpoint_index;
  });

  if (shown.empty()) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.body, at.x + px(10), at.y + px(10), width - px(20),
         w.search.empty() ? "No cinematics available in this category." : "No cinematic matches that search.");
    return;
  }

  ImDrawList* list = ImGui::GetWindowDrawList();
  const float body = fonts_.body->FontSize, caption = fonts_.caption->FontSize;
  const float row_h = px(54);
  std::string last_chapter;

  for (const CinematicEntry* cp : shown) {
    const CinematicEntry& c = *cp;
    if (!w.by_name && !c.chapter.empty() && c.chapter != last_chapter) {
      last_chapter = c.chapter;
      const ImVec2 ch_at = ImGui::GetCursorScreenPos();
      const float ch_h = px(26);
      std::string upper = c.chapter;
      for (char& ch : upper) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
      const float tw = TextWidth(fonts_.caption, upper);
      list->AddText(fonts_.caption, caption, ImVec2(ch_at.x + px(10), ch_at.y + std::round((ch_h - caption) * 0.5f) + px(2)),
                    color::kTextFaint, upper.c_str());
      const float line_x0 = ch_at.x + px(18) + tw;
      if (line_x0 < ch_at.x + width - px(10)) {
        EtchH(list, line_x0, ch_at.x + width - px(10), ch_at.y + std::round(ch_h * 0.5f) + px(2));
      }
      ImGui::Dummy(ImVec2(width, ch_h));
    }

    const bool selected = w.chosen_cinematic == c.id;
    const bool saved = FindSavedCinematic(w.list, c.scene_name) != nullptr;
    const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + width, min.y + row_h);
    ImGui::PushID(c.id.c_str());
    const bool clicked = ImGui::InvisibleButton("##cinematic", ImVec2(width, row_h));
    const bool hovered = ImGui::IsItemHovered();
    NoteBox("cinematic:" + c.id);
    if (clicked) {
      w.in_projects = false;
      w.chosen_cinematic = c.id;
      w.said.clear();
    }
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
      w.chosen_cinematic = c.id;
      *open_cinematic = true;
    }
    ImGui::PopID();

    RowPlate(list, min, ImVec2(max.x, max.y - Pixel()), selected, hovered);

    const char* badge = saved ? "Saved project" : "Capture & open";
    const float pill_w = TextWidth(fonts_.caption, badge) + px(14);
    const float pill_h = px(20);
    const ImVec2 pmin(max.x - px(12) - pill_w, min.y + std::round((row_h - pill_h) * 0.5f));
    const ImVec2 pmax(pmin.x + pill_w, pmin.y + pill_h);
    list->AddRectFilled(pmin, pmax, saved ? WithAlpha(color::Accent(), 36u) : Hex(0x1E1E1E), px(4));
    list->AddRect(pmin, pmax, saved ? WithAlpha(color::Accent(), 120u) : color::kLine, px(4), 0, Pixel());
    list->AddText(fonts_.caption, caption, ImVec2(pmin.x + px(7), pmin.y + std::round((pill_h - caption) * 0.5f)),
                  saved ? color::Accent() : color::kTextDim, badge);

    const float text_x = min.x + px(14);
    const float text_room = std::max(px(40), pmin.x - text_x - px(12));
    const float gap = px(4);
    const float text_y = min.y + std::round((row_h - body - gap - caption) * 0.5f);
    const std::string title = c.mission_name + "  \xC2\xB7  " + c.checkpoint_name;
    DrawTextFit(list, fonts_.body, ImVec2(text_x, text_y), text_room, selected ? color::Accent() : color::kText, title);

    std::string meta;
    if (!c.lead.empty()) meta = c.lead;
    if (!c.area.empty()) meta += (meta.empty() ? "" : "  \xC2\xB7  ") + c.area;
    if (!c.checkpoint_detail.empty() && c.checkpoint_detail != c.checkpoint_name) {
      meta += (meta.empty() ? "" : "  \xC2\xB7  ") + c.checkpoint_detail;
    }
    DrawTextFit(list, fonts_.caption, ImVec2(text_x, text_y + body + gap), text_room, color::kTextFaint, meta);
  }
}

void DirectorUi::OpenChosenCinematic(const std::vector<CinematicEntry>& all_cinematics, bool rerecord) {
  ScenesWindow& w = scenes_;
  const CinematicEntry* found = FindCinematic(all_cinematics, w.chosen_cinematic);
  if (!found) return;
  if (!rerecord) {
    if (const SavedFilm* saved = FindSavedCinematic(w.list, found->scene_name)) {
      open_path_ = saved->path;
      CloseFilmDialog();
      AskToSave(AfterSave::OpenChosen);
      return;
    }
  }
  std::string error;
  if (!host_->OpenCinematic(found->mission_id, found->checkpoint_index, found->scene_name, w.keep_outfits, rerecord, &error)) {
    w.said = error.empty() ? "Could not open the cinematic." : error;
    w.said_well = false;
    return;
  }
  CloseFilmDialog();
  Notify("Capturing cinematic: " + found->mission_name + " (" + found->checkpoint_name + ")...", 1);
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
    if (!host_->Missions().empty()) {
      projects.push_back(kStoryMissions);
      projects.push_back(kSideMissions);
      projects.push_back(kStoryCinematics);
      projects.push_back(kSideCinematics);
    }
    const int at = static_cast<int>(std::find(projects.begin(), projects.end(), w.shown) - projects.begin());
    if (step) {
      ShowScenesOf(projects[static_cast<size_t>(std::clamp(at + step, 0, static_cast<int>(projects.size()) - 1))]);
      w.to_show_project = true;
    }
    const bool own = w.shown != kAllProjects && !w.shown.empty() && !IsCatalogView(w.shown);
    if (own && hit(ImGuiKey_F2)) AskScenes(ScenesWindow::Ask::RenameProject, {}, w.shown);
    if (own && hit(ImGuiKey_Delete)) AskScenes(ScenesWindow::Ask::DeleteProject, {}, w.shown);
    if (hit(ImGuiKey_Enter) || hit(ImGuiKey_KeypadEnter)) w.in_projects = false;
    return;
  }
  if (IsMissionView(w.shown)) {
    if (!typing && (hit(ImGuiKey_Enter) || hit(ImGuiKey_KeypadEnter)) && !w.chosen_mission.empty()) *open = true;
    return;
  }
  if (IsCinematicView(w.shown)) {
    if (!typing && (hit(ImGuiKey_Enter) || hit(ImGuiKey_KeypadEnter)) && !w.chosen_cinematic.empty()) *open = true;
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
