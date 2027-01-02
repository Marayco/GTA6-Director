#pragma once

// The person's settings as a file (Documents\GTA6 Director\settings.json): the keys they chose
// (Settings > Keys) and the editor's own (Settings > Editor). JSON, so it can be read and mended
// by hand.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/accent.h"
#include "core/export_settings.h"
#include "core/film_projects.h"
#include "core/flight_settings.h"
#include "core/keymap.h"
#include "core/pose_shelf.h"
#include "core/recorded_scene.h"
#include "core/retro_buffer.h"
#include "core/still_settings.h"
#include "core/ui_layout.h"

namespace gta6d {

// The size of the editor as a share of the size Windows gives apps on its screen (Display >
// Scale). The choices in Settings go from 0.75 to 1.5; a number of one's own may be anything in
// this range. Not above 1.5: larger, the page tabs' words do not fit their boxes in a small window
// (tests/ui_layout_tests.cpp TestPageTabsFitAtAnySize).
constexpr float kInterfaceSizeLeast = 0.5f;
constexpr float kInterfaceSizeMost = 1.5f;
// The size a new editor has: 90%, a body text of 14 pixels at 100% on the screen.
constexpr float kInterfaceSizeDefault = 0.9f;

enum class PathOverlayMode { Selected, Always, Transparent };

// What Record does with the editor while the person plays: asks each time, hides it (only
// the take's timer over the game), or keeps it on screen with the game's picture in its monitor.
enum class RecordDirector { Ask, Hide, Show };

// How aggressively actors and vehicles stream in per tick (Settings > Playback).
enum class StreamingPace { Auto, Fast, Gentle };

// Which release channel Director checks for updates (Settings > Editor).
enum class UpdateChannel { Stable, Beta };

// How recorded body movement is captured (Settings > Editor):
// Lossless (Option A): 100% playback-lossless with all cloth & hair bones (~2x smaller files).
// Compact (Option B): full-precision leads with lighter NPC bones & live game cloth/hair (5-9x smaller files).
enum class MovementCapture { Lossless, Compact };

// The most stars a list keeps, so a file mended by hand cannot make a list crawl.
inline constexpr size_t kMostStars = 500;

struct Settings {
  Keymap keys;
  float interface_size = kInterfaceSizeDefault;
  bool camera_label = true;   // the camera's name and lens in the corner of the picture
  PathOverlayMode path_overlays = PathOverlayMode::Selected;
  bool motion = true;         // the editor's small motions: pages, tabs, switches, menus, windows opening
  uint32_t accent = kDefaultAccent;   // 0xRRGGBB: the colour of where you are (core/accent.h)
  // R: the picked actors turn with the mouse at once until R again; false, R makes a drag turn them.
  bool turn_follows_mouse = true;
  // The game's mission is held while the director works (World > Hold the mission): the mission
  // that has the player's character is ended and not started again. Off unless the person asks:
  // the mission only comes back when the save is loaded.
  bool hold_mission = false;
  // The game's full-screen notices ("Couldn't autosave") are answered by the director while the editor
  // has the game's keys (core/game_notice.h; World > Answer the game's notices). On unless the person
  // says no: a notice stops the game's scripts, and a film that plays, until its key is pressed.
  bool answer_notices = true;
  // Where Help > Save diagnostic puts its zips, chosen by the person; empty: Documents\GTA6 Director\Diagnostics. The
  // launcher reads it too (scripts/report.ps1).
  std::string diagnostics_folder;
  // Open the diagnostic folder in Explorer once Help > Save diagnostic finishes writing its zip.
  bool open_diagnostics_after_save = true;
  // Release channel checked for updates (Settings > Editor): Stable (official) or Beta (frequent experimental builds).
  UpdateChannel update_channel = UpdateChannel::Stable;
  // World > Game people off: the city's own people and traffic held back while the director's camera is on
  // (plugin/population.h), remembered so a set stays clear after a reload or a restart of the game.
  bool hold_people = false;
  // The game's HUD (its map, messages, ammo) is left out of the editor's picture (View > Hide the game's HUD;
  // plugin/interface_layer.h). Exports have a choice of their own.
  bool hide_hud = true;
  // Record's choice, remembered ("record_director": "ask", "hide" or "show").
  RecordDirector record_director = RecordDirector::Ask;
  // During a recording the police and everybody else leave the person's character alone (plugin/hunt.h), as they do while
  // the director's camera is on. Off: the game has them as it always does.
  bool ignore_while_recording = false;
  // Recording entity caps (core/recorded_scene.h RecordingBudget), "recording_budget" in the file.
  RecordingBudget recording_budget;
  // How recorded body movement is captured (Option A Lossless vs Option B Compact), "movement_capture" in the file.
  MovementCapture movement_capture = MovementCapture::Lossless;
  // Background retroactive replay ring buffer (Settings > Editor), "retro_recording" in the file.
  RetroSettings retro_recording;
  // Playback & Workspace caching (Settings > Playback).
  bool workspace_caching = false;
  bool loop_workspace = true;
  bool wait_for_scene_on_play = true;
  StreamingPace streaming_pace = StreamingPace::Auto;
  // The last choices of File > Export video (core/export_settings.h), "export" in the file.
  ExportSettings video;
  // And of File > Export still (core/still_settings.h), "still" in the file.
  StillSettings still;
  // How the free camera flies (core/flight_settings.h), "flight" in the file.
  FlightSettings flight;
  // The widths and the height the person dragged the panels' edges to, in units; 0 leaves one to
  // the layout. "panels" in the file, naming only the sizes given.
  PanelSizes panels;
  // The animation browser's shelf: poses kept under a name, starred clips, the clips used last
  // (core/pose_shelf.h), "shelf" in the file. The person's, whatever film is open.
  Shelf shelf;
  // Select your actor's starred people (their models' kits), first in its list (core/stars.h), "cast_stars" in
  // the file. Until the person stars or takes the star of anyone (`cast_stars_set` false, and nothing in the
  // file) the city's soldiers are starred (kStarredCastGroup).
  std::vector<std::string> cast_stars;
  bool cast_stars_set = false;
  // Go to a place's starred places (their names), first in its list after the director's own; "place_stars".
  std::vector<std::string> place_stars;
  // The list of saved scenes: the project looked at last (kAllProjects; empty: those without one), and its order: by name, or the
  // one saved last first. "scenes".
  std::string scenes_project = kAllProjects;
  bool scenes_by_name = false;
};

// The editor's scale: `base` (the window's DPI's, core/ui_layout.h DpiScale) times the person's
// editor size (brought into its range), to the hundredth so that a size of one's own is kept to
// the percent, and never below 0.6 (words still read) or above 2.5.
float EditorScale(float base, float interface_size);

// The scale the editor is drawn at in a `width` x `height` window on a screen of `dpi`: its
// EditorScale for the DPI, but no larger than the window holds (core/ui_layout.h RoomScale), so a
// small window shrinks the editor rather than its panels squeezing the picture. The window's own
// size does not grow it: at 100 percent and the person's 1.0 the editor is 1.0 in any window from
// 1200x675 up.
float EditorScaleFor(unsigned dpi, float interface_size, float width, float height);

// The editor's size as a person types it: a percentage, with or without its sign ("87", "87%"),
// to the percent and brought into the range. False, with *size untouched, for what is no number.
bool InterfaceSizeFromText(std::string_view text, float* size);
// And as it is shown: the percentage's digits.
std::string InterfaceSizeText(float size);

// The text of settings.json.
std::string SettingsToText(const Settings& settings);

// Reads such a text into `settings`. False, with a reason a person can act on in *error, when
// it is not one; *settings is untouched then. What the text does not say stays as it was: a
// binding it does not name, or names with a key that cannot be read or given to it, keeps its
// keys; an action it does not know is passed over.
bool SettingsFromText(std::string_view text, Settings* settings, std::string* error);

}  // namespace gta6d
