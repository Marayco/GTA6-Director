// Export and Import in the window of the saved scenes: the file is chosen in Windows' window, on a thread of its own, and
// core/share_scenes.h does the rest where the other work on the films is done (DoScenes). The line under the list says how far
// it is.

#include <algorithm>
#include <chrono>

#include "core/guarded_work.h"
#include "core/render_queue.h"
#include "ui/dialog_input.h"
#include "ui/director_ui.h"

namespace gta6d::ui {

void DirectorUi::AskExport(std::vector<std::string> films, const std::string& project) {
  if (films.empty() || sharing_ || PickingFile()) return;
  const std::string name = !project.empty() ? project : films.size() == 1 ? PlaceOf(films.front(), {}).name : "Scenes";
  share_films_ = std::move(films);
  share_project_ = project;
  share_pick_ = host_->AskScenesFile(name);
}

void DirectorUi::AskImport() {
  if (sharing_ || PickingFile()) return;
  share_films_.clear();
  // Single scenes go to the project that is looked at.
  share_project_ = scenes_.shown == kAllProjects ? std::string() : scenes_.shown;
  share_pick_ = host_->AskScenesFile({});
}

void DirectorUi::FollowSharing() {
  if (sharing_ && sharing_->over) sharing_.reset();
  if (!share_pick_.valid() || share_pick_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
  const std::string file = share_pick_.get();
  std::vector<std::string> films = std::move(share_films_);
  share_films_.clear();
  if (file.empty()) return;
  scenes_.said.clear();
  sharing_out_ = !films.empty();
  const std::shared_ptr<ShareWork> work = sharing_ = std::make_shared<ShareWork>();
  work->leaving = &folder_leaving;   // the plugin goes: its other thread is waited for
  if (!sharing_out_) {
    DoScenes([work, file, folders = FilmsFolders(), project = share_project_](FilmFiles* files) {
      AtEnd over([&work] { work->over = true; });
      return ImportScenes(files, folders, file, project, work.get());
    });
    return;
  }
  const bool unsaved = doc_->dirty() && std::any_of(films.begin(), films.end(), [this](const std::string& film) { return SamePath(film, doc_->file_path()); });
  const std::string open = unsaved ? PlaceOf(doc_->file_path(), {}).name : std::string();
  DoScenes([work, file, films = std::move(films), folders = FilmsFolders(), project = share_project_, version = host_->Version(), open](FilmFiles* files) {
    AtEnd over([&work] { work->over = true; });
    ScenesDone done = ExportScenes(files, folders, films, project, version, file, work.get());
    if (done.well && !work->stop && !open.empty()) done.said += " " + open + " is in it as it was saved last.";
    return done;
  });
}

std::string DirectorUi::SharingNow() const {
  if (!sharing_) return {};
  return sharing_->stop ? "Stopping..." : (sharing_out_ ? "Exporting... " : "Importing... ") + std::to_string(sharing_->Percent()) + "%";
}

}  // namespace gta6d::ui
