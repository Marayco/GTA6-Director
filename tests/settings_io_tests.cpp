#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/accent.h"
#include "core/keymap.h"
#include "core/settings_io.h"
#include "core/stars.h"

using namespace gta6d;

namespace {

bool SameKeys(const Keymap& a, const Keymap& b) {
  if (a.bindings().size() != b.bindings().size()) return false;
  for (size_t i = 0; i < a.bindings().size(); ++i) {
    const KeyBinding& x = a.bindings()[i];
    const KeyBinding& y = b.bindings()[i];
    if (x.id != y.id || x.chords[0] != y.chords[0] || x.chords[1] != y.chords[1]) return false;
  }
  return true;
}

Settings Read(const std::string& text, bool* ok = nullptr, std::string* error = nullptr) {
  Settings settings;
  std::string ignored;
  const bool read = SettingsFromText(text, &settings, error ? error : &ignored);
  if (ok) *ok = read;
  return settings;
}

void TestTheDefaultsComeBack() {
  const Settings settings;
  bool ok = false;
  const Settings back = Read(SettingsToText(settings), &ok);
  CHECK(ok);
  CHECK(SameKeys(back.keys, Keymap()));
  CHECK(back.interface_size == kInterfaceSizeDefault);
}

void TestPathOverlayModesComeBack() {
  CHECK(Read(R"({"format":"gta6-director-settings","version":2})").path_overlays == PathOverlayMode::Selected);
  for (const auto mode : {PathOverlayMode::Selected, PathOverlayMode::Always, PathOverlayMode::Transparent}) {
    Settings settings;
    settings.path_overlays = mode;
    bool ok = false;
    const Settings back = Read(SettingsToText(settings), &ok);
    CHECK(ok);
    CHECK(back.path_overlays == mode);
  }
  CHECK(Read(R"({"format":"gta6-director-settings","path_overlays":"unknown"})").path_overlays ==
        PathOverlayMode::Selected);
}

// How the camera flies comes back; a file without it, or with values that cannot be read, flies as before.
void TestTheFlightComesBack() {
  const FlightSettings usual;
  CHECK(Read(R"({"format":"gta6-director-settings","version":2})").flight == usual);
  CHECK(usual.speed == 6 && usual.mouse == 1 && !usual.invert_mouse && !usual.gentle);
  Settings chosen;
  chosen.flight.speed = 2.5f;
  chosen.flight.mouse = 0.5f;
  chosen.flight.invert_mouse = true;
  chosen.flight.gentle = true;
  chosen.flight.pad.on = false;
  chosen.flight.pad.layout = PadLayout::Drone;
  chosen.flight.pad.dead_zone = 0.25f;
  chosen.flight.pad.response = 2.5f;
  chosen.flight.pad.look_speed = 60;
  chosen.flight.pad.invert_look = true;
  bool ok = false;
  CHECK(Read(SettingsToText(chosen), &ok).flight == chosen.flight);
  CHECK(ok);
  const FlightSettings wild = Read(R"({"format":"gta6-director-settings","flight":{"speed":-5,"mouse":"fast","gentle":1,
      "controller":{"layout":"tank","dead_zone":9,"response":0,"look_speed":1e40}}})").flight;
  CHECK(wild.speed == kFlySpeedLeast && wild.mouse == 1 && !wild.gentle);
  CHECK(wild.pad.layout == PadLayout::Standard && wild.pad.dead_zone == kPadDeadZoneMost && wild.pad.response == 1);
  CHECK(wild.pad.look_speed == kPadLookMost);
  CHECK(Read(R"({"format":"gta6-director-settings","flight":[1,2]})").flight == usual);
}

// Record's choice: asked until it is remembered, and each
// answer comes back; what the file does not say right leaves it as it was.
void TestTheRecordChoiceComesBack() {
  CHECK(Read(R"({"format":"gta6-director-settings","version":2})").record_director == RecordDirector::Ask);
  for (const auto choice : {RecordDirector::Ask, RecordDirector::Hide, RecordDirector::Show}) {
    Settings settings;
    settings.record_director = choice;
    bool ok = false;
    const Settings back = Read(SettingsToText(settings), &ok);
    CHECK(ok);
    CHECK(back.record_director == choice);
  }
  CHECK(Read(R"({"format":"gta6-director-settings","record_director":"x"})").record_director == RecordDirector::Ask);
  CHECK(Read(R"({"format":"gta6-director-settings","record_director":7})").record_director == RecordDirector::Ask);
  // A value the file gives wrong leaves the one there was, not the default.
  for (const char* wrong : {R"({"format":"gta6-director-settings","record_director":"x"})",
                            R"({"format":"gta6-director-settings","record_director":7})"}) {
    Settings shown;
    shown.record_director = RecordDirector::Show;
    std::string error;
    CHECK(SettingsFromText(wrong, &shown, &error));
    CHECK(shown.record_director == RecordDirector::Show);
  }
  CHECK(SettingsToText(Settings{}).find("\"record_director\": \"ask\"") != std::string::npos);
}

// World > Game people, off (2026-12-17: the city's people walked through the person's scene after a plugin swap): the
// choice is kept, and a file without it leaves the city as the game has it.
void TestTheCitysPeopleStayHeldBack() {
  CHECK(!Read(R"({"format":"gta6-director-settings","version":2})").hold_people);
  for (const bool held : {false, true}) {
    Settings settings;
    settings.hold_people = held;
    bool ok = false;
    CHECK(Read(SettingsToText(settings), &ok).hold_people == held);
    CHECK(ok);
  }
}

// View > Hide the game's HUD: hidden unless the person showed it, also after a file from before the setting.
void TestTheGamesHudStaysHidden() {
  CHECK(Settings{}.hide_hud);
  CHECK(Read(R"({"format":"gta6-director-settings","version":2})").hide_hud);
  CHECK(Read(R"({"format":"gta6-director-settings","version":2,"hide_hud":"no"})").hide_hud);
  for (const bool hidden : {false, true}) {
    Settings settings;
    settings.hide_hud = hidden;
    bool ok = false;
    CHECK(Read(SettingsToText(settings), &ok).hide_hud == hidden);
    CHECK(ok);
  }
}

void TestChangedKeysComeBack() {
  Settings settings;
  CHECK(settings.keys.Set("pause", 0, Chord{'P', false, false, false}));
  CHECK(settings.keys.Set("save-film", 1, Chord{'W', true, true, false}));
  settings.keys.Clear("free-camera", 1);
  settings.interface_size = 1.25f;
  bool ok = false;
  const Settings back = Read(SettingsToText(settings), &ok);
  CHECK(ok);
  CHECK(SameKeys(back.keys, settings.keys));
  CHECK(back.keys.Get("pause") == (Chord{'P', false, false, false}));
  CHECK(back.keys.Get("free-camera", 1).key == 0);
  CHECK(back.interface_size == 1.25f);
}

void TestTheFileNamesTheKeys() {
  const std::string text = SettingsToText(Settings());
  CHECK(text.find("\"format\": \"gta6-director-settings\"") != std::string::npos);
  CHECK(text.find("\"free-camera\"") != std::string::npos);
  CHECK(text.find("\"F2\"") != std::string::npos);
  CHECK(text.find("\"Ctrl+Shift+S\"") != std::string::npos);
}

// A file written by hand, or by an older or newer editor, keeps what it can.
void TestWhatTheFileDoesNotSayStaysAsItWas() {
  bool ok = false;
  const Settings back = Read(R"({"format": "gta6-director-settings", "version": 1,
                                "keys": {"freeze": ["P", ""], "no-such-action": ["Q", ""]}})",
                             &ok);
  CHECK(ok);
  CHECK(back.keys.Get("pause") == (Chord{'P', false, false, false}));
  CHECK(back.keys.Get("cinematic") == Keymap().Get("cinematic"));
  CHECK(back.keys.IsDefault("play"));
  CHECK(back.interface_size == kInterfaceSizeDefault);
}

void TestAKeyItCannotReadLeavesTheBindingAsItWas() {
  bool ok = false;
  const Settings back = Read(R"({"format": "gta6-director-settings", "version": 1,
                                "keys": {"freeze": ["Hyper+N", "P"], "cinematic": ["Esc", ""], "stop": 4}})",
                             &ok);
  CHECK(ok);
  CHECK(back.keys.IsDefault("pause"));
  CHECK(back.keys.IsDefault("cinematic"));
  CHECK(back.keys.IsDefault("stop"));
}

// A file from before the timeline's keys were in it: they are as they come, but for one the person had given to something else.
void TestAnOlderFileKeepsAKeyOfTheTimelines() {
  bool ok = false;
  const Settings back = Read(R"({"format": "gta6-director-settings", "version": 2,
                                "keys": {"guides": ["M", ""], "play": ["Space", "Shift+Right"]}})",
                             &ok);
  CHECK(ok);
  CHECK(back.keys.Get("guides") == (Chord{'M', false, false, false}));
  CHECK(back.keys.Get("marker") == Chord());
  CHECK(back.keys.Get("play", 1) == (Chord{0x27, false, true, false}) && back.keys.Get("next-second") == Chord());
  CHECK(back.keys.Get("workspace-in") == (Chord{'I', false, false, false}) && back.keys.IsDefault("remove-marker"));
  CHECK(SameKeys(Read(SettingsToText(back)).keys, back.keys));
}

void TestAKeyGivenTwiceGoesToTheLaterBinding() {
  bool ok = false;
  const Settings back = Read(R"({"format": "gta6-director-settings", "version": 1,
                                "keys": {"freeze": ["P", ""], "cinematic": ["P", ""]}})",
                             &ok);
  CHECK(ok);
  CHECK(back.keys.Get("cinematic") == (Chord{'P', false, false, false}));
  CHECK(back.keys.Get("pause").key == 0);
}

// Regression (2026-12-08): N was "freeze", the world and the film stopped together, until the user
// said "n is supposed to pause and unpause not freeze ... n should pause and un-pause the timeline".
// A file from before that (version 1, or none) keeps the person's pause key under "freeze": it is
// read as the timeline's ("pause"), and freezing the world keeps no key, as by default. A file of
// this version means what it says.
void TestAnOlderFilesFreezeKeyIsThePauseKey() {
  bool ok = false;
  Settings back = Read(R"({"format": "gta6-director-settings", "version": 1,
                           "keys": {"freeze": ["N", ""], "cinematic": ["F3", ""]}})",
                       &ok);
  CHECK(ok);
  CHECK(back.keys.Get("pause") == (Chord{'N', false, false, false}));
  CHECK(back.keys.Get("freeze") == Chord());
  back = Read(R"({"format": "gta6-director-settings", "version": 1, "keys": {"freeze": ["P", "Shift+N"]}})");
  CHECK(back.keys.Get("pause", 0) == (Chord{'P', false, false, false}));
  CHECK(back.keys.Get("pause", 1) == (Chord{'N', false, true, false}));
  CHECK(back.keys.Get("freeze") == Chord());
  back = Read(R"({"format": "gta6-director-settings", "keys": {"freeze": ["M", ""]}})");   // no version: an old one
  CHECK(back.keys.Get("pause") == (Chord{'M', false, false, false}));
  back = Read(R"({"format": "gta6-director-settings", "version": 2,
                  "keys": {"freeze": ["P", ""], "pause": ["N", ""]}})",
              &ok);
  CHECK(ok);
  CHECK(back.keys.Get("freeze") == (Chord{'P', false, false, false}));
  CHECK(back.keys.Get("pause") == (Chord{'N', false, false, false}));
  // And what is written is of this version, with both.
  const std::string text = SettingsToText(Settings());
  CHECK(text.find("\"version\": 2") != std::string::npos);
  CHECK(text.find("\"pause\"") != std::string::npos && text.find("\"freeze\"") != std::string::npos);
  CHECK(SameKeys(Read(text).keys, Keymap()));
}

// Record had no key by default until 0.2.8, and every file says so: such a file gets the key, and a file written
// since keeps what the person chose, no key too.
void TestAnOlderFileGetsRecordsKey() {
  const Chord f12{0x7B, false, false, false};
  Settings back = Read(R"({"format": "gta6-director-settings", "version": 2, "keys": {"record": ["", ""]}})");
  CHECK(back.keys.Get("record") == f12);
  back = Read(R"({"format": "gta6-director-settings", "version": 2, "keys": {"record": ["Shift+R", ""]}})");
  CHECK(back.keys.Get("record") == (Chord{'R', false, true, false}));
  // F12 given to something else by the person stays there.
  back = Read(R"({"format": "gta6-director-settings", "version": 2, "keys": {"record": ["", ""], "pause": ["F12", ""]}})");
  CHECK(back.keys.Get("pause") == f12 && back.keys.Get("record") == Chord());
  Settings none;
  none.keys.Clear("record", 0);
  CHECK(Read(SettingsToText(none)).keys.Get("record") == Chord());
  CHECK(Read(SettingsToText(Settings())).keys.Get("record") == f12);
}

void TestTheInterfaceSizeStaysInItsRange() {
  CHECK(Read(R"({"format": "gta6-director-settings", "interface_size": 9})").interface_size == kInterfaceSizeMost);
  CHECK(Read(R"({"format": "gta6-director-settings", "interface_size": 0.1})").interface_size == kInterfaceSizeLeast);
  CHECK(Read(R"({"format": "gta6-director-settings", "interface_size": "big"})").interface_size == kInterfaceSizeDefault);
}

// The panels' sizes the person dragged, in units, come back as they were left; a panel the
// layout sizes (0) is not named in the file.
void TestPanelSizesComeBack() {
  const Settings defaults;
  CHECK(defaults.panels.left == 0 && defaults.panels.right == 0 && defaults.panels.timeline == 0);
  Settings settings;
  settings.panels = {312, 405, 260};
  bool ok = false;
  Settings back = Read(SettingsToText(settings), &ok);
  CHECK(ok);
  CHECK(back.panels.left == 312 && back.panels.right == 405 && back.panels.timeline == 260);
  const std::string text = SettingsToText(settings);
  CHECK(text.find("\"panels\"") != std::string::npos && text.find("\"outliner\": 312") != std::string::npos &&
        text.find("\"properties\": 405") != std::string::npos && text.find("\"timeline\": 260") != std::string::npos);

  settings.panels = {0, 405, 0};
  back = Read(SettingsToText(settings), &ok);
  CHECK(ok && back.panels.left == 0 && back.panels.right == 405 && back.panels.timeline == 0);
  CHECK(SettingsToText(settings).find("\"outliner\"") == std::string::npos);
  CHECK(SettingsToText(Settings()).find("\"outliner\"") == std::string::npos);

  // Kept to the unit.
  settings.panels = {312.4f, 0, 0};
  CHECK(Read(SettingsToText(settings)).panels.left == 312);
}

// A file from before the panels could be sized leaves them to the layout; a size that cannot be
// read is passed over; one past what a panel can be is brought into its range.
void TestPanelSizesFromAnOlderOrAHandMadeFile() {
  bool ok = false;
  Settings back = Read(R"({"format": "gta6-director-settings", "version": 2, "interface_size": 0.9})", &ok);
  CHECK(ok && back.interface_size == 0.9f);
  CHECK(back.panels.left == 0 && back.panels.right == 0 && back.panels.timeline == 0);
  back = Read(R"({"format": "gta6-director-settings",
                  "panels": {"outliner": 20, "properties": 99999, "timeline": "tall", "other": 5}})",
              &ok);
  CHECK(ok);
  CHECK(back.panels.left == kOutlinerLeast);
  CHECK(back.panels.right == kPanelMost);
  CHECK(back.panels.timeline == 0);
  back = Read(R"({"format": "gta6-director-settings", "panels": {"outliner": 0, "properties": -40, "timeline": 150}})", &ok);
  CHECK(ok && back.panels.left == 0 && back.panels.right == 0 && back.panels.timeline == 150);
  back = Read(R"({"format": "gta6-director-settings", "panels": [1, 2, 3]})", &ok);
  CHECK(ok && back.panels.left == 0 && back.panels.right == 0 && back.panels.timeline == 0);
}

// The camera's label on the picture and the editor's small motions are on unless switched off
// (Settings > Editor), and come back as they were left.
void TestTheLabelAndTheMotionsComeBack() {
  const Settings defaults;
  CHECK(defaults.camera_label);
  CHECK(defaults.motion);
  bool ok = false;
  const Settings back = Read(SettingsToText(defaults), &ok);
  CHECK(ok);
  CHECK(back.camera_label);
  CHECK(back.motion);

  Settings off;
  off.camera_label = false;
  off.motion = false;
  const std::string text = SettingsToText(off);
  CHECK(text.find("\"camera_label\": false") != std::string::npos);
  CHECK(text.find("\"animations\": false") != std::string::npos);
  const Settings off_back = Read(text, &ok);
  CHECK(ok);
  CHECK(!off_back.camera_label);
  CHECK(!off_back.motion);

  // A file from before they were there, or one that says something else, leaves them on.
  CHECK(Read(R"({"format": "gta6-director-settings", "version": 1})").camera_label);
  CHECK(Read(R"({"format": "gta6-director-settings", "camera_label": "no", "animations": 0})").motion);
  CHECK(Read(R"({"format": "gta6-director-settings", "camera_label": "no", "animations": 0})").camera_label);
}

// R turns the picked actors with the mouse at once, no click, until R again;
// Settings > Editor can make it turn only while an actor is dragged, as before. Kept in the file.
void TestHowRTurnsActorsComesBack() {
  const Settings defaults;
  CHECK(defaults.turn_follows_mouse);
  bool ok = false;
  CHECK(Read(SettingsToText(defaults), &ok).turn_follows_mouse);
  CHECK(ok);
  Settings drag;
  drag.turn_follows_mouse = false;
  const std::string text = SettingsToText(drag);
  CHECK(text.find("\"turn_follows_mouse\": false") != std::string::npos);
  CHECK(!Read(text, &ok).turn_follows_mouse);
  CHECK(Read(R"({"format": "gta6-director-settings", "version": 1})").turn_follows_mouse);
  CHECK(Read(R"({"format": "gta6-director-settings", "turn_follows_mouse": "no"})").turn_follows_mouse);
}

// The mission runs unless the person asks for it to be held (World > Hold the mission: holding
// ends it), and what they said is kept.
void TestTheMissionIsHeldOnlyWhenAsked() {
  const Settings defaults;
  CHECK(!defaults.hold_mission);
  bool ok = false;
  CHECK(!Read(SettingsToText(defaults), &ok).hold_mission);
  CHECK(ok);
  Settings held;
  held.hold_mission = true;
  const std::string text = SettingsToText(held);
  CHECK(text.find("\"hold_mission\": true") != std::string::npos);
  CHECK(Read(text, &ok).hold_mission);
  CHECK(ok);
  // A file from before the setting, or one that says something else than yes or no: not held.
  CHECK(!Read(R"({"format": "gta6-director-settings", "version": 1})").hold_mission);
  CHECK(!Read(R"({"format": "gta6-director-settings", "hold_mission": "yes"})").hold_mission);
}

// The police and the enemies are the game's in a recording unless the person says otherwise, and that is kept.
void TestWhetherTheyIgnoreYouWhileRecordingIsKept() {
  bool ok = false;
  CHECK(!Settings().ignore_while_recording);
  CHECK(!Read(SettingsToText(Settings()), &ok).ignore_while_recording);
  Settings ignored;
  ignored.ignore_while_recording = true;
  CHECK(SettingsToText(ignored).find("\"ignore_while_recording\": true") != std::string::npos);
  CHECK(Read(SettingsToText(ignored), &ok).ignore_while_recording);
  CHECK(ok);
  CHECK(!Read(R"({"format": "gta6-director-settings", "version": 1})").ignore_while_recording);
  CHECK(!Read(R"({"format": "gta6-director-settings", "ignore_while_recording": "yes"})").ignore_while_recording);
}

// Where diagnostics go is kept when the person chose it, and the file says nothing of it before.
void TestTheDiagnosticFolderIsKept() {
  CHECK(SettingsToText(Settings()).find("diagnostics_folder") == std::string::npos);
  Settings chosen;
  chosen.diagnostics_folder = "D:\\My \xC3\xA9t\xC3\xA9\\Bugs";
  bool ok = false;
  CHECK(Read(SettingsToText(chosen), &ok).diagnostics_folder == chosen.diagnostics_folder);
  CHECK(ok);
  CHECK(Read(R"({"format": "gta6-director-settings", "diagnostics_folder": 5})").diagnostics_folder.empty());

  // Open diagnostic folder after saving: on by default, round-trips false, older/malformed files leave it on.
  CHECK(Settings{}.open_diagnostics_after_save);
  CHECK(Read(SettingsToText(Settings{}), &ok).open_diagnostics_after_save && ok);
  Settings off;
  off.open_diagnostics_after_save = false;
  const std::string off_text = SettingsToText(off);
  CHECK(off_text.find("\"open_diagnostics_after_save\": false") != std::string::npos);
  CHECK(!Read(off_text, &ok).open_diagnostics_after_save && ok);
  CHECK(Read(R"({"format": "gta6-director-settings", "version": 2})").open_diagnostics_after_save);
  CHECK(Read(R"({"format": "gta6-director-settings", "open_diagnostics_after_save": "no"})").open_diagnostics_after_save);
}

// The game's notices are answered unless the person says no (World > Answer the game's notices), and
// what they said is kept.
void TestTheNoticesAreAnsweredUnlessSwitchedOff() {
  const Settings defaults;
  CHECK(defaults.answer_notices);
  bool ok = false;
  CHECK(Read(SettingsToText(defaults), &ok).answer_notices);
  CHECK(ok);
  Settings off;
  off.answer_notices = false;
  const std::string text = SettingsToText(off);
  CHECK(text.find("\"answer_notices\": false") != std::string::npos);
  CHECK(!Read(text, &ok).answer_notices);
  CHECK(ok);
  // A file from before the setting, or one that says something else than yes or no: answered.
  CHECK(Read(R"({"format": "gta6-director-settings", "version": 1})").answer_notices);
  CHECK(Read(R"({"format": "gta6-director-settings", "answer_notices": "no"})").answer_notices);
}

// File > Export video keeps its last choices (2026-12-08): they come back as they were left; a file
// without them (every file before) gives the path of the camera, quickly made and with the Look page's motion blur.
void TestTheExportsChoicesComeBack() {
  bool ok = false;
  const Settings old = Read(R"({"format": "gta6-director-settings", "version": 2})", &ok);
  CHECK(ok);
  CHECK(old.video.from_look && old.video.samples == kSamplesFitted && old.video.streaks);
  // What an editor from before the blur had kept on its own (none) becomes that too; a film camera's keeps its shutter.
  const auto kept = [](const char* video) {
    return Read(std::string(R"({"format": "gta6-director-settings", "version": 2, "export": )") + video + "}").video;
  };
  CHECK(kept(R"({"samples": 1, "blur": 0})").from_look && kept(R"({"samples": 1, "blur": 0})").samples == kSamplesFitted);
  CHECK(Fitted(kept(R"({"samples": 8, "blur": 180})")) && !kept(R"({"samples": 8, "blur": 180})").from_look);
  CHECK(kept(R"({"samples": 16, "blur": 90})").samples == 16 && kept(R"({"samples": 16, "blur": 90})").shutter == 0.25f);
  // Switched off in this one, it stays off.
  Settings sharp;
  sharp.video.shutter = 0;
  sharp.video.from_look = false;
  CHECK(!Blurred(Read(SettingsToText(sharp)).video) && !Read(SettingsToText(sharp)).video.from_look);
  CHECK(old.video.range == ExportRange::CameraKeys && old.video.fps == 0 && old.video.height == 0);
  Settings chosen;
  ApplyPreset(ExportPreset::Editing, &chosen.video);
  chosen.video.range = ExportRange::Custom;
  chosen.video.in = 30;
  chosen.video.out = 240;
  chosen.video.fps = 24;
  chosen.video.height = 720;
  const Settings back = Read(SettingsToText(chosen), &ok);
  CHECK(ok);
  CHECK(back.video.format == ExportFormat::Png16Sequence && back.video.range == ExportRange::Custom);
  CHECK(back.video.in == 30 && back.video.out == 240 && back.video.fps == 24 && back.video.height == 720);
  ExportPreset preset = ExportPreset::Best;
  CHECK(PresetOf(back.video, &preset) && preset == ExportPreset::Editing);
}

// File > Export still keeps its last choices too ("still" in the file); a file without them gives
// the best still: 16 bits a channel, drawn at twice the size.
void TestTheStillsChoicesComeBack() {
  bool ok = false;
  const Settings old = Read(R"({"format": "gta6-director-settings", "version": 2})", &ok);
  CHECK(ok);
  StillPreset preset = StillPreset::Quick;
  CHECK(StillPresetOf(old.still, &preset) && preset == StillPreset::Best);
  Settings chosen;
  ApplyStillPreset(StillPreset::Quick, &chosen.still);
  chosen.still.supersample = 1.5f;
  chosen.still.height = 1080;
  chosen.still.hide_interface = false;
  const Settings back = Read(SettingsToText(chosen), &ok);
  CHECK(ok);
  CHECK(back.still == chosen.still);
}

// The shelf of the animation browser (core/pose_shelf.h): poses, starred clips and the clips used
// last are the person's, kept with the settings ("shelf" in the file) and read back as they were. A
// file without one (every file before) gives an empty shelf.
void TestTheShelfComesBack() {
  bool ok = false;
  const Settings old = Read(R"({"format": "gta6-director-settings", "version": 2})", &ok);
  CHECK(ok && old.shelf.poses.empty() && old.shelf.favourites.empty() && old.shelf.recent.empty());
  Settings kept;
  Pose kneel;
  kneel.name = "Kneel and aim";
  kneel.clip = "Game/Anim/Soldier/Kneel_Aim_01";
  kneel.moment = 45;
  KeepPose(&kept.shelf, kneel);
  ToggleFavourite(&kept.shelf, "Game/Anim/Soldier/Wave_01");
  NoteRecent(&kept.shelf, "Game/Anim/Soldier/Wave_01");
  NoteRecent(&kept.shelf, "Halt, raise fist");
  const std::string text = SettingsToText(kept);
  CHECK(text.find("\"shelf\"") != std::string::npos && text.find("Kneel and aim") != std::string::npos);
  const Settings back = Read(text, &ok);
  CHECK(ok);
  CHECK(back.shelf == kept.shelf);
  CHECK(back.shelf.recent.size() == 2 && back.shelf.recent[0] == "Halt, raise fist");
}

// Starred people (Select your actor) and places (Go to a place) are the person's and come back as they were.
// Until the person stars or takes the star of anyone, the file says nothing of the people starred, so the
// soldiers starred by default stay the default; once they have, the list they left is kept, even an empty one.
void TestTheStarsComeBack() {
  const Settings defaults;
  CHECK(!defaults.cast_stars_set && defaults.cast_stars.empty() && defaults.place_stars.empty());
  CHECK(SettingsToText(defaults).find("\"cast_stars\"") == std::string::npos);
  bool ok = false;
  const Settings fresh = Read(SettingsToText(defaults), &ok);
  CHECK(ok && !fresh.cast_stars_set);

  Settings starred;
  starred.cast_stars_set = true;
  CHECK(ToggleStar(&starred.cast_stars, "s_m_x_aa_navycombat_00"));
  CHECK(ToggleStar(&starred.cast_stars, "player_story000_00"));
  CHECK(ToggleStar(&starred.place_stars, "Mile Zero Air Station"));
  const Settings back = Read(SettingsToText(starred), &ok);
  CHECK(ok && back.cast_stars_set);
  CHECK(back.cast_stars == starred.cast_stars);
  CHECK(back.place_stars.size() == 1 && back.place_stars[0] == "Mile Zero Air Station");

  Settings none;
  none.cast_stars_set = true;   // every star taken away: nobody is starred, the soldiers neither
  const Settings empty = Read(SettingsToText(none), &ok);
  CHECK(ok && empty.cast_stars_set && empty.cast_stars.empty());

  // A file mended by hand: what is no name, and a name given twice, are passed over.
  const Settings mended = Read(
      R"({"format": "gta6-director-settings", "cast_stars": ["a", 7, "", "b", "a"], "place_stars": "x"})", &ok);
  CHECK(ok && mended.cast_stars_set);
  CHECK(mended.cast_stars.size() == 2 && mended.cast_stars[0] == "a" && mended.cast_stars[1] == "b");
  CHECK(mended.place_stars.empty());
}

// A star goes on and comes off again; the starred come first, each part in the list's own order.
void TestStarsPutTheStarredFirst() {
  std::vector<std::string> stars;
  CHECK(!IsStarred(stars, "a"));
  CHECK(ToggleStar(&stars, "a") && IsStarred(stars, "a"));
  CHECK(!ToggleStar(&stars, "a") && !IsStarred(stars, "a") && stars.empty());
  CHECK(!ToggleStar(&stars, "") && stars.empty());
  CHECK(!IsStarred({""}, ""));
  const std::vector<int> rows = {0, 1, 2, 3, 4, 5};
  const std::vector<int> order = StarredFirst(rows, [](int row) { return row == 4 || row == 1; });
  CHECK((order == std::vector<int>{1, 4, 0, 2, 3, 5}));
  CHECK(StarredFirst({}, [](int) { return true; }).empty());
  CHECK(std::string(kStarredCastGroup) == "Military & Coast Guard");
}

// The accent (Settings > Editor) is amber until another is chosen, is kept as #RRGGBB, and comes
// back as it was left. A file that names a colour some other way, or not at all, leaves it be.
void TestTheAccentComesBack() {
  const Settings defaults;
  CHECK(defaults.accent == kDefaultAccent);
  CHECK(SettingsToText(defaults).find("\"accent\": \"#FFB224\"") != std::string::npos);

  Settings blue;
  blue.accent = 0x6CB6FF;
  const std::string text = SettingsToText(blue);
  CHECK(text.find("\"accent\": \"#6CB6FF\"") != std::string::npos);
  bool ok = false;
  const Settings back = Read(text, &ok);
  CHECK(ok);
  CHECK(back.accent == 0x6CB6FFu);

  Settings own;
  own.accent = 0x123ABC;   // a colour of the person's own, not one of those offered
  CHECK(Read(SettingsToText(own)).accent == 0x123ABCu);

  CHECK(Read(R"({"format": "gta6-director-settings", "accent": "violet"})").accent == 0xBF9BFFu);
  CHECK(Read(R"({"format": "gta6-director-settings", "accent": "3cd3d3"})").accent == 0x3CD3D3u);
  CHECK(Read(R"({"format": "gta6-director-settings", "accent": "#12345"})").accent == kDefaultAccent);
  CHECK(Read(R"({"format": "gta6-director-settings", "accent": 7})").accent == kDefaultAccent);
  CHECK(Read(R"({"format": "gta6-director-settings", "version": 1})").accent == kDefaultAccent);
}

bool Near(float a, float b) { return a > b - 1e-4f && a < b + 1e-4f; }

// The editor's size multiplies the scale it takes by itself, to the hundredth, and never so
// small that its words cannot be read.
void TestTheEditorSizeScalesTheEditor() {
  CHECK(Near(EditorScale(1.0f, 1.0f), 1.0f));
  CHECK(Near(EditorScale(0.7f, 1.0f), 0.7f));
  CHECK(Near(EditorScale(1.0f, 1.15f), 1.15f));
  CHECK(Near(EditorScale(1.0f, 0.75f), 0.75f));
  CHECK(Near(EditorScale(2.0f, 1.3f), 2.5f));       // 2.6, the most there is
  CHECK(Near(EditorScale(0.7f, 0.75f), 0.6f));      // 0.525, the least there is
  CHECK(Near(EditorScale(0.85f, 1.15f), 0.98f));    // 0.9775 to the nearest hundredth
  CHECK(Near(EditorScale(1.0f, 0.0f), 0.6f));       // a size out of its range is brought into it
  CHECK(Near(EditorScale(1.0f, 9.0f), 1.5f));
  for (float automatic = 0.7f; automatic <= 2.5f; automatic += 0.05f) {
    for (const float size : {0.5f, 0.75f, 0.87f, 0.9f, 1.0f, 1.15f, 1.3f, 1.5f}) {
      const float scale = EditorScale(automatic, size);
      const float steps = scale / 0.01f;
      CHECK(std::fabs(steps - std::round(steps)) < 1e-2f);
      CHECK(scale >= 0.6f - 1e-4f && scale <= 2.5f + 1e-4f);
    }
  }
}

// A size of one's own is kept to
// the percent, so that 87 is not the same as 85 or 90.
void TestASizeOfOnesOwnIsKeptToThePercent() {
  CHECK(Near(EditorScale(1.0f, 0.87f), 0.87f));
  CHECK(Near(EditorScale(1.0f, 1.07f), 1.07f));
  CHECK(Near(EditorScale(0.8f, 0.87f), 0.7f));      // 0.696
  CHECK(EditorScale(0.95f, 0.85f) < EditorScale(0.95f, 0.87f));
  CHECK(EditorScale(0.95f, 0.87f) < EditorScale(0.95f, 0.9f));
}

// The number as it is typed: a percentage, with or without its sign, brought into the range.
void TestTheSizeIsTypedAsAPercentage() {
  float size = 0;
  CHECK(InterfaceSizeFromText("87", &size) && Near(size, 0.87f));
  CHECK(InterfaceSizeFromText("87%", &size) && Near(size, 0.87f));
  CHECK(InterfaceSizeFromText(" 110 % ", &size) && Near(size, 1.1f));
  CHECK(InterfaceSizeFromText("112.5", &size) && Near(size, 1.13f));   // to the percent
  CHECK(InterfaceSizeFromText("20", &size) && size == kInterfaceSizeLeast);
  CHECK(InterfaceSizeFromText("900", &size) && size == kInterfaceSizeMost);
  size = 0.42f;
  CHECK(!InterfaceSizeFromText("", &size) && size == 0.42f);
  CHECK(!InterfaceSizeFromText("big", &size) && size == 0.42f);
  CHECK(!InterfaceSizeFromText("87 percent", &size) && size == 0.42f);
  CHECK(!InterfaceSizeFromText("-87", &size) && size == 0.42f);
  CHECK(!InterfaceSizeFromText("%", &size) && size == 0.42f);
  CHECK(InterfaceSizeText(0.87f) == "87");
  CHECK(InterfaceSizeText(1.0f) == "100");
  CHECK(InterfaceSizeText(1.149999f) == "115");
  CHECK(kInterfaceSizeLeast == 0.5f && kInterfaceSizeMost == 1.5f);
}

void TestWhatIsNotSettingsIsRefused() {
  Settings settings;
  CHECK(settings.keys.Set("pause", 0, Chord{'P', false, false, false}));
  const Settings before = settings;
  std::string error;
  CHECK(!SettingsFromText("{\"format\": \"gta6-director-film\"}", &settings, &error));
  CHECK(error.find("not GTA6 Director settings") != std::string::npos);
  CHECK(!SettingsFromText("{\"format\": \"gta6-director-settings\", \"version\": 3}", &settings, &error));
  CHECK(error.find("newer") != std::string::npos);
  CHECK(!SettingsFromText("{\n  \"format\": \"gta6-director-settings\",\n}", &settings, &error));
  CHECK(error.find("line 2") != std::string::npos);   // where the comma that has nothing after it is
  CHECK(error.find("trailing comma") != std::string::npos);
  CHECK(!SettingsFromText("[]", &settings, &error));
  CHECK(SameKeys(settings.keys, before.keys));
}

// The list of saved scenes opens on the project looked at last, in the order chosen; a file from before it on all of them.
void TestTheScenesListComesBack() {
  Settings settings, read;
  std::string error;
  CHECK(SettingsFromText(SettingsToText(settings), &read, &error) && read.scenes_project == kAllProjects && !read.scenes_by_name);
  settings.scenes_project = "Military";
  settings.scenes_by_name = true;
  CHECK(SettingsFromText(SettingsToText(settings), &read, &error) && read.scenes_project == "Military" && read.scenes_by_name);
  settings.scenes_project.clear();   // those without a project
  CHECK(SettingsFromText(SettingsToText(settings), &read, &error) && read.scenes_project.empty());
  // One from before it, and one with something else there: as it was.
  CHECK(SettingsFromText("{\"format\":\"gta6-director-settings\"}", &read, &error) && read.scenes_project.empty());
  CHECK(SettingsFromText("{\"format\":\"gta6-director-settings\",\"scenes\":{\"project\":3,\"order\":null}}", &read, &error) &&
        read.scenes_project.empty() && !read.scenes_by_name);
}

void TestTheRecordingBudgetComesBack() {
  Settings s;
  CHECK(s.recording_budget == PresetBudget(RecordingSize::Standard));
  s.recording_budget = PresetBudget(RecordingSize::High);
  bool ok = false;
  Settings back = Read(SettingsToText(s), &ok);
  CHECK(ok && back.recording_budget == PresetBudget(RecordingSize::High));
  s.recording_budget = {RecordingSize::Custom, 120, 90, 36, 480};
  back = Read(SettingsToText(s), &ok);
  CHECK(ok && back.recording_budget.preset == RecordingSize::Custom && back.recording_budget.vehicles == 120 &&
        back.recording_budget.people == 90 && back.recording_budget.bodies == 36 && back.recording_budget.most == 480);
  // Clamping out-of-range values from hand-edited JSON.
  back = Read(R"({"format":"gta6-director-settings","recording_budget":{"preset":"custom","vehicles":999,"people":1,"bodies":99,"most":50}})", &ok);
  CHECK(ok && back.recording_budget.vehicles == RecordingBudget::kVehiclesMost &&
        back.recording_budget.people == RecordingBudget::kPeopleLeast &&
        back.recording_budget.bodies == RecordingBudget::kBodiesMost &&
        back.recording_budget.most >= back.recording_budget.vehicles + back.recording_budget.people + 16);
}

void TestPlaybackSettingsComeBack() {
  const Settings defaults;
  CHECK(!defaults.workspace_caching && defaults.loop_workspace && defaults.wait_for_scene_on_play &&
        defaults.streaming_pace == StreamingPace::Auto);
  bool ok = false;
  Settings back = Read(SettingsToText(defaults), &ok);
  CHECK(ok && !back.workspace_caching && back.loop_workspace && back.wait_for_scene_on_play &&
        back.streaming_pace == StreamingPace::Auto);

  Settings custom;
  custom.workspace_caching = true;
  custom.loop_workspace = false;
  custom.wait_for_scene_on_play = false;
  custom.streaming_pace = StreamingPace::Gentle;
  const std::string text = SettingsToText(custom);
  back = Read(text, &ok);
  CHECK(ok && back.workspace_caching && !back.loop_workspace && !back.wait_for_scene_on_play &&
        back.streaming_pace == StreamingPace::Gentle);

  custom.streaming_pace = StreamingPace::Fast;
  back = Read(SettingsToText(custom), &ok);
  CHECK(ok && back.streaming_pace == StreamingPace::Fast);

  // Older files without playback settings keep defaults (workspace_caching off by default).
  back = Read(R"({"format":"gta6-director-settings","version":2})", &ok);
  CHECK(ok && !back.workspace_caching && back.loop_workspace && back.wait_for_scene_on_play &&
        back.streaming_pace == StreamingPace::Auto);
}

void TestMovementCaptureComesBack() {
  const Settings defaults;
  CHECK(defaults.movement_capture == MovementCapture::Lossless);
  const std::string def_text = SettingsToText(defaults);
  CHECK(def_text.find("\"movement_capture\": \"lossless\"") != std::string::npos);
  bool ok = false;
  Settings back = Read(def_text, &ok);
  CHECK(ok && back.movement_capture == MovementCapture::Lossless);

  Settings compact;
  compact.movement_capture = MovementCapture::Compact;
  const std::string compact_text = SettingsToText(compact);
  CHECK(compact_text.find("\"movement_capture\": \"compact\"") != std::string::npos);
  back = Read(compact_text, &ok);
  CHECK(ok && back.movement_capture == MovementCapture::Compact);

  // Older files without movement_capture default to Lossless.
  back = Read(R"({"format":"gta6-director-settings","version":2})", &ok);
  CHECK(ok && back.movement_capture == MovementCapture::Lossless);

  // Malformed or unknown values preserve the prior value instead of failing.
  Settings kept;
  kept.movement_capture = MovementCapture::Compact;
  std::string error;
  CHECK(SettingsFromText(R"({"format":"gta6-director-settings","movement_capture":"ultra"})", &kept, &error));
  CHECK(kept.movement_capture == MovementCapture::Compact);
  CHECK(SettingsFromText(R"({"format":"gta6-director-settings","movement_capture":42})", &kept, &error));
  CHECK(kept.movement_capture == MovementCapture::Compact);
}

}  // namespace

int main() {
  TestTheDefaultsComeBack();
  TestPathOverlayModesComeBack();
  TestTheFlightComesBack();
  TestTheRecordChoiceComesBack();
  TestTheCitysPeopleStayHeldBack();
  TestTheGamesHudStaysHidden();
  TestChangedKeysComeBack();
  TestTheFileNamesTheKeys();
  TestWhatTheFileDoesNotSayStaysAsItWas();
  TestAKeyItCannotReadLeavesTheBindingAsItWas();
  TestAnOlderFileKeepsAKeyOfTheTimelines();
  TestAKeyGivenTwiceGoesToTheLaterBinding();
  TestAnOlderFilesFreezeKeyIsThePauseKey();
  TestAnOlderFileGetsRecordsKey();
  TestTheInterfaceSizeStaysInItsRange();
  TestPanelSizesComeBack();
  TestPanelSizesFromAnOlderOrAHandMadeFile();
  TestWhatIsNotSettingsIsRefused();
  TestTheEditorSizeScalesTheEditor();
  TestASizeOfOnesOwnIsKeptToThePercent();
  TestTheSizeIsTypedAsAPercentage();
  TestTheLabelAndTheMotionsComeBack();
  TestTheAccentComesBack();
  TestHowRTurnsActorsComesBack();
  TestTheMissionIsHeldOnlyWhenAsked();
  TestWhetherTheyIgnoreYouWhileRecordingIsKept();
  TestTheDiagnosticFolderIsKept();
  TestTheNoticesAreAnsweredUnlessSwitchedOff();
  TestTheExportsChoicesComeBack();
  TestTheStillsChoicesComeBack();
  TestTheShelfComesBack();
  TestTheStarsComeBack();
  TestStarsPutTheStarredFirst();
  TestTheScenesListComesBack();
  TestTheRecordingBudgetComesBack();
  TestPlaybackSettingsComeBack();
  TestMovementCaptureComesBack();
  return test::Finish("settings_io_tests");
}
