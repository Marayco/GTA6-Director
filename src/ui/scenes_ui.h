#pragma once

// The list of the saved scenes and their projects (File > Open a film; core/film_projects.h): what it knows of the disk, and what
// is chosen in it.

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/scene_work.h"
#include "imgui.h"

namespace gta6d::ui {

// A scene's picture as small as the list shows it (Host::FilmPicture).
struct SmallPicture {
  ImTextureID texture = nullptr;   // null while it is read, and when there is none
  ImVec2 uv0, uv1;
};

// Shared with the thread that reads the folders and does the work.
struct ScenesOnDisk {
  explicit ScenesOnDisk(std::function<void()> first = {}) : files(std::move(first)) {}

  FilmFiles files;
  std::mutex mutex;                   // the rest
  std::atomic<bool> news{false};
  FilmList list;
  uint64_t read = 0;                  // counts the readings
  std::vector<ScenesDone> done;
  int working = 0;
};

struct ScenesWindow {
  std::shared_ptr<ScenesOnDisk> disk = std::make_shared<ScenesOnDisk>();
  uint64_t read = 0;                  // the reading `list` is of; 0: none yet
  int working = 0;
  FilmList list;
  std::string shown = kAllProjects;   // the project looked at
  bool by_name = false;
  FilmView view;                      // the scenes shown of it
  std::string view_for;               // what they were found for
  std::string search;
  bool search_focus = false;
  std::set<std::string> chosen;       // files
  std::string at, first;              // the one the keys are at, and the one a choice with Shift goes from
  int at_row = 0;                     // where that is, or was before it went: the one in its place is chosen then
  bool fresh = false;                 // the window has just come up: the film that is open is not the one chosen
  bool to_show = false;               // the list is scrolled to where the keys are
  bool to_show_project = false;       // and the projects to the one looked at
  bool in_projects = false;           // the arrow keys walk the projects
  bool dragged = false;               // the press on a row became a drag
  std::string said;                   // under the list, of the last work
  bool said_well = true;

  enum class Ask { None, Rename, Delete, NewProject, RenameProject, DeleteProject };
  Ask ask = Ask::None;
  std::vector<std::string> about;     // the films it is about
  std::string project;                // or the project
  char name[128] = {};                // the name being typed
  bool name_focus = false;
  int asked_frame = 0;                // the Enter or the click that asked is not also its answer
  enum class Menu { None, Scenes, Project };
  Menu menu = Menu::None;             // to be opened in this frame
  std::string menu_project;
  bool popup = false;                 // one was open in the frame before: the click that closed it does nothing more

  // Stock Story / Side Missions with checkpoints (kept separate from saved user scenes).
  std::string expanded_mission;       // mission id whose checkpoints are expanded inline
  std::string chosen_mission;         // selected mission id
  int chosen_checkpoint = -1;         // -1: mission start; >= 0: checkpoint index inside chosen_mission
  bool keep_outfits = true;           // preserve current character outfits when starting a mission/checkpoint

  // Story / Side Cinematics: opens directly into a Director project file for that cutscene.
  std::string chosen_cinematic;       // selected CinematicEntry::id
};

inline constexpr char kStoryMissions[] = "\x01story-missions";
inline constexpr char kSideMissions[] = "\x01side-missions";
inline constexpr char kStoryCinematics[] = "\x01story-cinematics";
inline constexpr char kSideCinematics[] = "\x01side-cinematics";

}  // namespace gta6d::ui
