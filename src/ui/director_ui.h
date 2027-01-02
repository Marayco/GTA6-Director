#pragma once

// The GTA6 Director editor interface. It draws with Dear ImGui into whatever host gives it
// a frame: the injected plugin, or the stand-alone UI lab (tools/ui-lab).
//
// One workspace, docked to the window edges:
//
//   top bar     search for any action, undo; in the game also the window's title bar
//   left        the outliner: the cameras of the film, the keys of the one in use, the actors
//   picture     the game's frame as a monitor, never covered by a panel
//   right       properties, one page at a time: Camera, Look, World, Actor
//   timeline    transport, timecode, one track per camera with its keys
//   status      what the next key press does, and the link to the game
//
// The level's animation clips, hundreds of them, are browsed in a window of their own that
// floats over the workspace: the animation browser, opened from the Actor page.
//
// The film is one timeline: there are no shots to choose between. What a page shows is
// what the host can reach in the game (Host::Has): a control is there only when it works.
//
// Every action lives in one registry. The command palette, the keyboard shortcuts, the
// tooltips and the shortcut sheet are all generated from it, so they cannot disagree.

#include <array>
#include <cstring>
#include <future>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/actor_copy.h"
#include "core/anim_names.h"
#include "core/bar_drag.h"
#include "core/path_preview.h"
#include "core/camera_moves.h"
#include "core/camera_rig.h"
#include "core/clip_fit.h"
#include "core/drive_plan.h"
#include "core/missions.h"
#include "core/duo_list.h"
#include "core/export_settings.h"
#include "core/film.h"
#include "core/game_performances.h"
#include "core/graph_track.h"
#include "core/ground_marks.h"
#include "core/phone_take.h"
#include "core/pose_track.h"
#include "core/key_picks.h"
#include "core/key_watch.h"
#include "core/keymap.h"
#include "core/light_flight.h"
#include "core/light_place.h"
#include "core/mark_ground.h"
#include "core/own_light.h"
#include "core/motion.h"
#include "core/places.h"
#include "core/prop_list.h"
#include "core/render_queue.h"
#include "core/scene_arrival.h"
#include "core/scene_props.h"
#include "core/seen_stands.h"
#include "core/settings_io.h"
#include "core/share_scenes.h"
#include "core/surroundings.h"
#include "core/ui_layout.h"
#include "core/vehicle_kinds.h"
#include "core/vehicle_shop.h"
#include "core/performance_carry.h"
#include "core/ride.h"
#include "core/walk_plan.h"
#include "core/wardrobe_data.h"
#include "core/dress.h"
#include "imgui.h"
#include "ui/files.h"
#include "ui/luts.h"
#include "ui/scenes_ui.h"
#include "ui/ui_style.h"

namespace gta6d::ui {

struct KeyLook;   // ui_parts.h

// A value of the game that a properties page shows and changes. Switches read 0 or 1.
// Each one was seen to change the game's picture before it went in (2026-12-06, measured on
// the frames the game presents); settings the game ignored are not here.
enum class Knob {
  CameraFov,          // degrees
  CameraRoll,         // degrees, positive tips the camera to the right
  FlySpeed,           // metres a second
  LookContrast, LookSaturation, LookTemperature,
  LookShadowTint,     // percent: -100 teal darks to 100 amber ones
  LookHighlightTint,  // percent: -100 blue lights to 100 cream ones
  LookMatte,          // percent: 0 none to 100 faded film's lifted blacks and soft whites
  LookBrightness,     // 0 is the game's own; -1 darker to 1 brighter
  LookFade,           // 0 none to 1 black
  LookSharpness,      // 1 is the game's own; 0 soft to 3 crisp
  LookExposureShift,  // EV added to the game's own metering; 0 is none
  LookVignette,       // switch
  LookVignetteAmount, // 1 is the game's own, 0 none, 2 twice as dark
  LookGrain,          // switch
  LookGrainAmount,    // how strong the grain is: 0 none, about 3 the level's own; below 0: the level's own
  LookGrainSize,      // how coarse, 1 about the level's own, 2 twice as coarse; below 0: the level's own
  LookGrainSaturation,// percent: 0 grey grain, as the level has it, to 100 the colour below at full strength
  LookGrainHue,       // degrees: the grain's colour, as a hue (core/grain_tint.h)
  LookGrainMoving,    // switch: a new grain every frame, as on film; off, one pattern holds still
  LookGrainSoft,      // switch: the grain smoothed, as the level has it; off, crisp to the pixel
  LookHalation,       // percent: 0 none to 100 warm red/amber glow around taillights & flames
  LookChromatic,      // percent: 0 none to 100 subtle radial edge chromatic aberration
  LookFisheye,        // percent: 0 none to 100 wide-angle barrel / fisheye lens warp
  LookFlare,          // percent: 0 none to 100 a lens's ghosts, ring and rays from the brightest lights
  LookStreak,         // percent: 0 none to 100 an anamorphic lens's line of light through them
  LookMotionBlurOn,   // switch: motion blur on / off (Look real-time preview + synced Export)
  LookMotionBlur,     // percent: 0 none to 100 motion blur intensity (50% = 180-degree film shutter)
  LookMotionBlurQuality, // choice: 0 Low, 1 Medium, 2 High, 3 Maximum
  LookLut,            // percent: how much of the film's LUT shows (core/cube_lut.h), 100 all of it
  LookDof,            // switch: depth of field as set below
  LookDofFocus,       // metres
  LookDofBlur,
  WorldFrozen,        // switch
  WorldSpeed,         // 1 is real time
  WorldSoldiers,      // switch: the level's soldiers that are not the film's actors are drawn
  WorldParked,        // switch: the city's own parked cars are there; off, those around the set are cleared away
  WorldOwnSoldier,    // switch: the person's own soldier is drawn; the director starts with it hidden, Reset hides it
  WorldHour,          // the game's time of day, in hours: 0 midnight, 13.5 half past one
  WorldClock,         // switch: the game's clock runs; off, the time of day stands
  WorldWeather,       // which of Host::Weathers() the sky has; below 0: the game's own, as it changes
  WorldWetness,       // percent: 0 default/dry to 100 soaked puddles on the tarmac
  Count,
};

// A look made of several knobs at once. Game puts the game's own back.
enum class LookPreset { Game, Natural, Film };

// One of the values a knob that is a choice can take, as a button.
struct Choice {
  float value;
  const char* label;
  const char* tip;
};

// One option in a popup dropdown field (Aim at, Auto-focus).
struct DropdownOption {
  int value = 0;
  std::string label;
  std::string detail;
};

// How wide the scroll bar of a long list is (the pickers' and the places'), in the editor's pixels: wide
// enough to take hold of.
inline constexpr float kListScrollBar = 10.0f;

// What the top bar does to the host's window when it is the window's title bar.
enum class WindowAct {
  Grab,       // the bar was pressed where there is no control
  Drag,       // and is held: every frame until it is let go (a side being resized too)
  Release,
  Minimise,
  Close,      // the game closes: asked only after the editor has asked the person
  FullScreen, // the picture fills the screen up to the taskbar, or goes back to its size before
};

// The host's window as the editor shows it.
struct WindowNow {
  bool full_screen = false;   // the picture fills the screen (up to the taskbar)
  bool active = true;         // the host's window is in front: its outline is lighter, as Windows draws it
  bool resizing = false;      // a side or a corner is being dragged
  int resize_width = 0;       // while it is: the size the picture is being given
  int resize_height = 0;
};

// An actor of the film as the host has it: the soldier of the level the director gave it.
struct ActorInfo {
  int item = 0;               // the film's actor item
  uint64_t id = 0;            // its soldier: the same for as long as the soldier is in the level
  std::string name;           // the soldier's, such as "Soldier 7"
  bool visible = true;        // drawn in the picture
  bool made = false;          // made for the film (Host::MakeSoldier), not one of the level's
  float position[3] = {};     // metres, at the feet
  float heading = 0;          // radians
  float distance = -1;        // metres from the camera; below 0 when there is no camera to measure from
};

// A light of the film as the host holds it (Host::FilmLight).
struct FilmLightNow {
  bool looked = false;        // the host has looked for it; until then (a few ms after an add) nothing is known
  bool found = false;         // the level has it here
  bool on = false;            // as the game has it now
  bool held = false;          // the film holds it now; else it is as the level has it
  bool own = true;            // on when the film first held it: what it goes back to
  int fights = 0;             // times the level switched it back and the film switched it again
  bool shared = false;        // another light of the film is the same light, and holds it
  float distance = -1;        // metres from the camera; below 0 with none
};

// The game's own studio lights, which the film's lights shine as (core/studio_light.h).
struct StudioLightsNow {
  bool can = false;           // the game has them
  bool coming = false;        // it is switching them on
  bool modes = false;         // they can shine on people or on the surroundings alone
  std::string why;            // why those of the film shine as plain lights; empty while they do not
  std::string missing;        // the presets its own list does not have, by name; empty for none
};

// The film's LUT as the host has it (core/cube_lut.h).
struct LutNow {
  bool reading = false;
  std::string problem;        // why it does not show; empty while it does
  std::string title;          // what the file calls itself
  int size = 0;               // points a side
};

// A vehicle of the film as the host holds it (Host::FilmVehicle).
struct FilmVehicleNow {
  bool looked = false;        // the host has it in hand; until then (a few ms after an add) nothing is known
  bool made = false;          // it stands in the level now
  bool placed = false;        // where and as the film has it
  bool failed = false;        // the last try to make it failed: `note` says why
  bool asked_again = false;   // ... and it is asked for again by itself in a moment
  std::string note;
  float position[3] = {};     // where it stands now, metres
  float distance = -1;        // metres from the camera; below 0 with none
  uint32_t crew = 0;          // soldiers of the level's taken out of it
  int waiting = 0;            // the film's vehicle it would stand inside: it is not put there (`note`)
  bool stuck = false;         // the game threw it off its place again and again: taken away until moved (`note`)
  bool moving = false;        // it goes along one of its drives now (core/vehicle_keeper.h HoldWay::Moving)
  bool wrecked = false;       // an Explode cue blew it up: a wreck now (core/vehicle_cue.h)
  float rpm = 0;              // its rotors' speed now (for helicopters and drones)
  float lag_ms = 0;           // how far behind its track it was when last read back, in milliseconds
  // What it has, once the host has read it (kit_known): a bit a door, by core/vehicle_switches.h's numbers, and a
  // roof that comes down. Until then the Vehicle page offers every door and no roof.
  bool kit_known = false;
  uint8_t doors_had = 0x3F;
  bool convertible = false;
};

// A prop of the scene as the host holds it (Host::FilmProp).
struct FilmPropNow {
  bool there = false;          // it stands in the game
  bool making = false;         // it is being made
  std::string why;             // why the game made none
  bool has_screen = false;     // one a video can be shown on
  bool movie_playing = false;  // its video is loaded and on its screen
  std::string movie_why;       // why the video does not play; empty while it is loading
};

// A spot on one of the film's vehicles an actor can be put on (core/car_perch.h): its kind's key ("hood"), its
// name ("Sit on the hood"), the picture's short label ("Hood"), and where it is in the level now.
struct PerchSpotNow {
  std::string key;
  std::string name;
  std::string chip;
  float position[3] = {};
};

// What the picture's chip says of an actor whose limb goes through something (core/seat_fit.h).
struct LimbNotice {
  std::string text;     // "Right shin goes into the crate"; empty: nothing to say
  std::string button;   // what can be done: "Fit to the seat"; empty: nothing
  std::string limb;     // the limb the button brings out; empty: the whole actor is fitted
};

// An animation clip of the level, as the animation browser lists it.
struct AnimInfo {
  uint64_t id = 0;            // the same for as long as the level is loaded
  std::string name;           // its path, such as "Animations/Soldier/Idle/Stand_01"
  float frames = 0;           // 0 when not known
  float fps = 0;              // 0 when not known
  int sixtieths = 0;          // how long it plays, in 60ths of a second, as the game counts it; 0 when not known
  bool loaded = true;         // its animation is in memory: it can be played
  uint64_t rig = 0;           // what it is made for (core/clip_fit.h ClipBody): 0 when not known
  uint64_t dofs = 0;
};
// A clip dragged out of the animation browser (an ImGui payload): its index in the clips the browser
// was given (AnimListing::shown).
inline constexpr const char* kClipPayload = "GTA6D_CLIP";

// How the stage stands (Host::StageState).
struct StageNow {
  bool can = false;        // the host has a stage at all (the supported build)
  bool scanning = false;   // reading the level's soldiers and cues
  bool ready = false;      // they have been read
  bool busy = false;       // a request is being carried out
  uint64_t serial = 0;     // counts finished requests, so the editor sees a new note
  bool failed = false;     // the last request failed; note says why
  std::string note;        // the last request's outcome, as a sentence
};

// A soldier of the level, as the Actor page's "Played by" list shows him.
struct SoldierChoice {
  uint64_t id = 0;
  std::string name;           // "Soldier 7"
  float distance = -1;        // metres from the camera; below 0 with none
  int actor = 0;              // the film's actor that has him now; 0 for none
};

// A kind of soldier the host can make (Host::SoldierKinds): what the + of the actors lists.
struct SoldierKind {
  uint64_t id = 0;
  std::string name;           // "Enemy Assault"
  std::string kit;            // the path of his kit: what a film keeps of him (core/film.h Item::kit)
  bool ready = false;         // one can be made now
  int in_film = 0;            // actors of the film played by a soldier of this kind
  int portrait = -1;         // his portrait's cell in FrameInput::portraits (core/portrait.h); -1 before he was seen
  std::string group;          // what he is listed under, when the host has it ("Story Characters")
};

// A performance clip added to an actor's timeline track (AddClip).
struct StageCue {
  std::string name;
  float seconds = 0;          // how long it plays once through; 0 when not known
  bool loops = true;          // it starts over until it is stopped
  bool to_end = false;        // its clip lasts until the actor's next one or the film's end (a scene)
};

// The preview of a saved scene (Host::Preview).
struct PreviewNow {
  enum class State { Reading, None, Ready };
  State state = State::None;
  ImTextureID texture = nullptr;   // the picture of this moment, all of it
  float aspect = 16.0f / 9.0f;
  double seconds = 0;              // how long the scene is
};

// How the last video went (Host::VideoState).
struct VideoNow {
  bool can = false;           // the host can make one at all
  bool hides_interface = true;   // it can take the game's interface out of the frames
  bool finer = false;            // it can make each frame of several, and blur them (ExportSettings::samples, shutter)
  bool busy = false;
  bool throws = false;        // while busy: it waits for what the film threw before to be over
  bool settling = false;      // while busy: it waits for the first view's light and detail
  bool loading = false;       // ... which the game still loads
  bool sound = false;         // while busy: the film is played through for its sound, and has come to
  double sound_seconds = 0, sound_of = 0;   // so many seconds of so many
  int frame = 0;              // while busy: frames written, of `frames`
  int frames = 0;
  uint64_t serial = 0;        // counts finished videos, so the editor sees a new outcome
  bool failed = false;
  std::string note;           // the outcome, as a sentence
  int fps = 0;                // the video's rate
  bool png = false;           // a folder of frames, not an MP4
  bool hardware = false;      // the graphics card encodes it
  double seconds_left = 0;    // about, from the frames so far
  // How a frame's time went, in milliseconds on average: waiting for the game to draw it, reading
  // it, making it smaller, writing it (step 1).
  double ms_wait = 0, ms_read = 0, ms_resize = 0, ms_write = 0;
  bool level_blasted = false;       // true once a vehicle exploded in this level session
  uint64_t blast_count = 0;
  bool queued = false;              // it is one of the render queue's, which says how it went itself
  bool can_layer = false;           // the host can write layers beside it (core/video_layers.h)
  std::string no_depth;             // while it cannot make those of the depth: why
  bool layers = false;              // while busy: the video is there, and its film is gone through once more for them
  bool whole = false;               // of the last one: it was made to its end
  LayerChoice made;                 // and its layers: those beside it, and which are not and why
  std::string no_layers;
};

// The render queue (core/render_queue.h) as the editor shows it.
struct QueueNow {
  RenderQueue queue;
  bool running = false;       // its scenes are being made: the editor waits behind a card
  int id = 0;                 // while it runs: the scene being made
  int number = 0, of = 0;     // ... the second of five
  std::string step;           // ... and what it waits for; empty once its video is being written
  uint64_t runs = 0;          // counts finished runs, so the editor sees a new outcome
  bool failed = false;        // a scene of the last run could not be made
  std::string note;           // how it went, as a sentence
};
enum class QueueAct { Remove, Up, Down, Again, ClearDone, Run, Stop };

// How the last new soldier went (Host::NewSoldierState).
struct NewSoldierNow {
  bool can = false;           // the host can make soldiers at all
  bool busy = false;          // one is being made
  uint64_t serial = 0;        // counts finished requests, so the editor sees a new outcome
  bool failed = false;
  std::string note;           // why it failed, as a sentence
  uint64_t soldier = 0;       // the soldier, for GiveSoldier
  std::string name;           // its name
};

// The whole outfits a film's actor, or the person's own character, can be put in (Host::Outfit).
struct OutfitNow {
  int count = 0;       // how many there are to choose from; with none the editor shows no choice
  int worn = 0;        // the one worn, counted from 1; 0 as the game dressed it
  bool busy = false;   // the game is still putting it on
  std::string note;    // why the last one did not go on, as a sentence; empty when it did
};

// The game's mission (Host::MissionState).
struct MissionNow {
  bool can = false;    // a mission can be held here
  bool wish = false;   // the person wants it held
  bool held = false;   // it is held now (not while a mission is still being ended)
};

// A trip to a place (Host::GoToPlace): under way, and how the last one ended.
struct TravelNow {
  bool can = false;        // the host has places to go to
  bool going = false;      // one is under way
  std::string to;          // the place it goes to, or went to last
  uint64_t ended = 0;      // trips ended so far: a new number is a new ending to tell
  bool ok = false;         // the last one got there
  std::string said;        // how it ended, as a sentence
};

// The recorded movement of an actor's take (Host::MovementOf).
struct TakeMovement {
  bool there = true;      // its file is, or is still being read
  std::string problem;    // why the game walks the take all the same; empty when it does not
};

// The take that came back last (Host::TakeState), while the person is asked whether to keep it. It is in
// the film already, so it can be played before the answer; Discard takes it back whole (Host::AnswerTake).
struct TakeNow {
  bool asking = false;
  std::string name;        // "Recording 3", "Take 2"
  double seconds = 0;      // how long it is
};

// One of the game's full-screen notices (Host::NoticeState): it stops the game's scripts, and a film
// that plays, until its key is pressed.
struct NoticeNow {
  bool can = false;        // the game has such notices and the host can answer them
  bool up = false;         // one is in the picture now
  bool answering = false;  // the host is pressing its keys
  bool wish = false;       // the person wants them answered without being asked (Settings::answer_notices)
  uint64_t answered = 0;   // notices that went after a key of the host's
};

// How the last still went (Host::StillState).
struct StillNow {
  bool can = false;           // the host can take one at all
  bool supersample = false;   // and draw it larger (core/still_settings.h)
  bool finer = false;         // and make it of several frames and views (StillSettings::samples, parts)
  bool can_layer = false;     // and write layers beside it (core/layers.h)
  std::string no_depth;       // while it cannot make those of the depth: why
  bool hides_interface = true;   // and take the game's interface out of it
  bool busy = false;
  bool settling = false;      // while busy: it waits for the view's light and detail
  bool loading = false;       // ... which the game still loads
  int done = 0, steps = 0;    // while busy: the game's frames read, of all it is made of (0: of one)
  uint64_t serial = 0;        // counts finished stills, so the editor sees a new outcome
  bool failed = false;
  std::string note;           // the outcome, as a sentence
  std::string path;           // the file the last one went to, when it was saved
  std::vector<std::string> layers;   // and its layers' files
  bool partly = false;        // it was saved, but a layer or some of the place is missing, or one is of another moment: `note` says so
};
// The controller, for the settings, the hints and F1 (Host::Pad).
struct PadNow {
  bool can = false;           // this host flies the camera with one at all
  bool connected = false;     // one is there that flies it
  bool other = false;         // an unsupported device is present
  std::string problem;        // why it cannot, as a sentence; empty when it can
  bool dualsense = false;
};
struct AnimListing {
  bool can_read = false;      // the host can find the level's clips at all
  bool reading = false;       // it is finding them now
  float progress = 0;         // 0..1 while reading
  bool read = false;          // it has found them (perhaps none)
  size_t total = 0;           // clips found
  size_t matching = 0;        // of those, how many match the filter
  uint64_t generation = 0;    // goes up each time a reading's clips are kept
  bool scenes = false;        // they are the game's scenes (core/scene_list.h), a list that comes with the
                              // editor: nothing to read again, no rig to fit, and words of their own as chips
  std::vector<AnimInfo> shown;   // the first of the matching ones, in name order
};

// What the editor is hosted by: the game through the plugin, or a stand-in.
// How long a scene's way in and out take in the film's seconds (Host::SceneEase); `*_known`: the game was timed at it.
struct SceneEaseSeconds {
  float in = 0;
  float out = 0;
  bool in_known = false;
  bool out_known = false;
};

// The C Actor's kind in the catalog (Host::SoldierKinds):
// placing one makes an actor of a plain person (kCustomActorModel) dressed in the store (core/dress.h).
inline constexpr uint64_t kCustomActorKind = 0xCA0000000000C0DEull;
inline constexpr const char* kCustomActorModel = "a_m_y_aa_hiphop_casual_mixed_mid_00";

// A piece a C Actor wears now, as the host read it from the game (Host::WardrobeOf).
struct WornPiece {
  uint32_t item = 0;
  uint32_t pack = kDefaultPack;
  std::string name;          // the wardrobe's name for it ("Baddie Zipped Hoodie (Lilac)"), or "Item 1A2B3C4D"
  int category = -1;         // its wardrobe category (WardrobeData::categories), -1 when it is not listed
  bool listed = false;       // it is on the film's list (Item::dress)
  bool own = false;          // a piece of the person's own look (not on the list): it can be taken off (Item::undress)
  bool hair = false;         // hair or a beard: only ever replaced by another, never just taken off
};

// A C Actor's wardrobe as the host has it now: asked every frame while the store shows it.
struct WardrobeNow {
  bool ready = false;        // its ped is made and was read
  bool busy = false;         // the host is dressing it
  std::string note;          // what it is doing, or why a piece did not go on, as a sentence
  Sex sex = Sex::Any;        // its body: what its list shows first
  bool body = false;         // a body under its clothes: covering clothes can be changed; without, accessories only
  std::vector<WornPiece> worn;           // what it wears now, the film's pieces first
  std::vector<uint64_t> given_up;        // PieceKey of pieces the game would not put on it
  int looks = 0;             // how many looks its model has (its person: Item::outfit)
  // The character the person plays ("Lucia", "Jason"), whose clothes can be put on this actor (Host::DressLikeLead);
  // empty when there is none to copy. The game's own shops and closets dress only the character: what is chosen
  // there comes onto a C Actor this way.
  std::string lead;
};
using WardrobeNowPtr = std::shared_ptr<const WardrobeNow>;

// The store (Host::GoToStore): where a C Actor is dressed, away from the set.
struct StoreNow {
  bool can = false;          // the host has a store to go to
  bool at_store = false;     // an actor is there now (its ped; its mark on the set does not change)
  bool going = false;        // on the way there or back
  int item = 0;              // which actor
  std::string name;          // the store's name ("A1 Fashions, Southside")
  std::string note;          // how the last trip went, as a sentence
};

struct UpdateNow {
  bool available = false;        // a newer release exists on GitHub
  std::string version;           // e.g. "0.3.1"
  std::string date;              // e.g. "Dec 30"
  std::string url;               // release page URL
  std::vector<std::string> notes; // bullet lines from the release body
};

// How an on-demand story/side cinematic capture stands (Host::CinematicState).
struct CinematicNow {
  bool busy = false;
  std::string phase;
  std::string name;
  std::string detail;
  double recorded_s = 0;
};

class Host {
 public:
  virtual ~Host() = default;
  virtual std::string Version() const { return {}; }   // the editor's own, for the Help menu and the bar at the bottom
  virtual std::string RunsIn() const { return {}; }    // the program that runs the game, with its version where it is known
  // Newer Director release found in the background; available == false when current or offline.
  virtual UpdateNow UpdateState() const { return {}; }
  // Opens the release page (or launcher updater) for the newer version.
  virtual bool OpenUpdate(std::string* error) {
    if (error) *error = "not from here";
    return false;
  }
  // Story and side missions with checkpoints (core/missions.h): shown in their own section of
  // the Scenes window so they never mix with saved user scenes. Empty when unsupported.
  virtual std::vector<MissionEntry> Missions() const { return {}; }
  // Starts a story or side mission at `checkpoint` (0 = mission start). When `keep_outfits` is
  // true, preserves the player's current character outfits across the launch.
  virtual bool StartMission(const std::string& mission_id, int checkpoint, bool keep_outfits, std::string* error) {
    (void)mission_id;
    (void)checkpoint;
    (void)keep_outfits;
    if (error) *error = "Mission launching is not available here yet.";
    return false;
  }
  // Opens a story/side cinematic directly as a Director project file (reopening if already saved,
  // or launching & capturing it automatically into `scene_name`).
  virtual bool OpenCinematic(const std::string& mission_id, int checkpoint, const std::string& scene_name,
                             bool keep_outfits, bool rerecord, std::string* error) {
    (void)mission_id;
    (void)checkpoint;
    (void)scene_name;
    (void)keep_outfits;
    (void)rerecord;
    if (error) *error = "Cinematic triggering is not available here yet.";
    return false;
  }
  virtual CinematicNow CinematicState() const { return {}; }
  virtual bool CancelCinematic(std::string* error) {
    if (error) *error = "No cinematic capture is running.";
    return false;
  }
  virtual bool Has(Knob knob) const = 0;             // it can be reached: the editor shows it
  virtual float Get(Knob knob) const = 0;
  virtual void Set(Knob knob, float value) = 0;
  virtual void Reset(Knob knob) = 0;                 // back to the game's own
  virtual float GameFov() const { return 55.0f; }    // the field of view Reset gives back, in degrees
  virtual bool View(CameraView* view) const = 0;     // what the camera sees now; false with none to read
  // The view as a camera key is made of it: without a shake the film put into the camera (core/handheld.h).
  virtual bool KeyView(CameraView* view) const { return View(view); }
  virtual bool PhoneLens(CameraView* view) const { return false; }
  virtual bool CanFly() const = 0;                   // there is a flight to hand the keys back to
  // The Look page's exposure, vignette, grain and the like are the editor's own pass over the game's
  // finished picture (core/grade.h), added to what the game draws, and not the game's own settings:
  // its presets then say and set what the pass adds.
  virtual bool GradesItself() const { return false; }
  virtual bool DepthLensReady() const { return false; }
  // The focus view: what is out of focus greyed, warm in front of the focus and cool behind it. In the editor
  // only, never in a still or a video. False from CanShowFocus: the host has no depth to tell it by.
  virtual bool CanShowFocus() const { return false; }
  virtual bool FocusShown() const { return false; }
  virtual void ShowFocus(bool shown) {}
  // Why this window has no depth to tell it by, or empty: the switch is closed then and shows Off, whatever was asked for.
  virtual std::string NoFocus() const { return {}; }
  // Why nothing is tinted although it is asked for, or empty.
  virtual std::string FocusNote() const { return {}; }
  // The game's own interface (map, messages, ammo, subtitles) left out of the picture on the screen. False from
  // CanHideHud: the host has not made out yet how it is drawn, or cannot.
  virtual bool CanHideHud() const { return false; }
  virtual bool HudHidden() const { return false; }
  virtual void HideHud(bool hide) {}
  virtual void Fly() = 0;                            // the editor goes down and the camera is flown
  // Record mode: the person plays while the host records, and what was recorded comes back into the
  // film as the host has it (in GTA one bar as long as the recording, a vehicle's drive or a walk, and
  // the film as long). Only a request: the host does it away from the drawing.
  virtual bool CanRecord() const { return false; }
  // An actor can be given a weapon (weapon_ui.cpp), and a walk or a take (walk_tool.cpp): the Actor
  // page shows those rows only then.
  virtual bool CanArm() const { return true; }
  // People in vehicles (core/ride.h): whether the game puts an actor on a seat of one of the film's
  // vehicles, where he goes with it; how many seats for people a vehicle of this kind has, the driver's
  // counted; and what keeps an actor that rides from his seat ("The Banshee has no back seats."), empty
  // when nothing does. The Actor page's Seat row is there only for a game that can.
  virtual bool CanSeat() const { return false; }
  virtual int SeatsOf(const std::string& kit) const { return 2; }
  virtual std::string SeatProblem(int actor_item) const { return {}; }
  // The recorded movement of a take of an actor's (core/body_use.h), by its file.
  virtual TakeMovement MovementOf(int actor_item, const std::string& file) const { return {}; }
  // Why a take, by its name, has none; empty when that is not known (any more).
  virtual std::string WhyNotTaken(const std::string& take) const { return {}; }
  // An actor on one of the film's vehicles (core/car_perch.h, Item::perch): whether the game can put one there, and
  // the spots the vehicle `item` has (its hood, its roof...), where they are in the level now. Empty until the host
  // has looked at the vehicle's shape.
  virtual bool CanPerch() const { return false; }
  // Props of the game's own an actor holds, and cash on the floor around it (core/hand_props.h, Item::hold_right).
  virtual bool MakesProps() const { return false; }
  // The faces an actor can be given over the film (core/face_track.h, Item::faces), a folder's together; null for a game
  // that shows none.
  virtual const std::vector<GamePerformance>* Faces() const { return nullptr; }
  // Whether an actor's joints can be turned by hand (core/pose_track.h, Item::pose), and where they are now in the world.
  virtual bool Poses() const { return false; }
  virtual bool Joints(int item, PosedBody* body) const {
    (void)item;
    (void)body;
    return false;
  }
  virtual std::vector<PerchSpotNow> PerchSpots(int item) const {
    (void)item;
    return {};
  }
  virtual bool CanWalk() const { return true; }
  // A walk can be gone crouched: the game has that gait. Without, the editor offers Walk and Run.
  virtual bool CanCrouchWalk() const { return true; }
  // `show_director`: the editor stays on screen while the person plays, the game's picture in its monitor and
  // nothing of it taking the mouse or a key (Settings::record_director); false, only the take's timer is over the game.
  virtual void Record(bool show_director) { (void)show_director; }
  // Record mode for an actor (an item of the film): the person plays as the game shows them and the way
  // their soldier goes becomes a take on that actor's track, from the playhead (core/walk.h
  // Walk::take).
  virtual void RecordTake(int item, bool show_director) {
    (void)item;
    (void)show_director;
  }
  // The take that came back last, while the person is to say whether it stays; and their answer. Discard takes it
  // back as if it had never been recorded, with nothing to redo; either answer ends the question.
  virtual TakeNow TakeState() const { return {}; }
  // True when it was done; `said` says what happened, as a sentence ("Recording 3 was thrown away.").
  virtual bool AnswerTake(bool keep, std::string* said) {
    (void)keep;
    (void)said;
    return false;
  }
  // The editor fills a window the host can move, minimise and close: the top bar is then
  // that window's title bar, with its buttons at the far right. A host without one has no
  // such buttons. Only requests: the host must not wait on the window from here.
  virtual bool HasWindow() const { return false; }
  virtual void Window(WindowAct act) {}
  // A side or a corner of the window was pressed (core/window_frame.h, window_edge bits): the
  // window's sides follow the pointer, Drag and Release as for Grab. The game's picture takes
  // the window's size, so this is how its resolution is chosen.
  virtual void ResizeWindow(int edges) {}
  virtual WindowNow WindowState() const { return {}; }
  // The film's actors whose soldiers are in the level, as the host has them now (ActorInfo::item
  // says which actor). An actor of the film that is not among them has no soldier here. The host
  // draws each actor's soldier unless the actor is hidden, and the level's other soldiers as the
  // World page says.
  virtual std::vector<ActorInfo> Actors() const { return {}; }
  // Where the actor `item` stands now when a cue takes him away from his mark (its root motion,
  // core/root_motion.h), and the way he faces there (radians): his ring is drawn there. False when he
  // stands on his mark.
  virtual bool StandsAt(int item, float out[3], float* heading) const { return false; }
  // Where the film and its actors are in the picture on the screen, which is some frames older than the film is now
  // (core/seen_stands.h). False where the picture shows the film as it is.
  virtual bool FilmInPicture(SeenFilm* out) const { return false; }
  // What stands around `feet` that a scene can be played against (core/surroundings.h), for the film's actor
  // `item`: the editor's arrows to them in the picture. False while the game has not answered for this place.
  virtual bool SurroundingsAt(int item, const float feet[3], std::vector<Surround>* out) { return false; }
  // Whether the film's actor `item` can be brought onto what it sits or leans on (core/seat_fit.h), or the reason why not.
  // FitActor begins it, a `limb` alone or, with none, the whole actor: it changes the film within a second or two, as part
  // of the step `step` while that is still the newest (0: a step of its own), and says how it went.
  virtual bool CanFitActor(int item, std::string* why) const { return false; }
  virtual void FitActor(int item, const std::string& limb, uint64_t step) {}
  // The pose an actor had before it was fitted, while it has had no other since: for another scene in the place of that one.
  virtual bool PoseBeforeFit(int item, std::vector<PoseTrack>* pose) const { return false; }
  // A limb of the actor that goes through something. Asked for each frame while the film stands: looked for meanwhile.
  virtual LimbNotice LimbsIn(int item) { return {}; }
  // What the film's plan of an actor is read with (core/camera_rig.h PlanSource), for a camera that
  // watches, rides or sees through the eyes of one: how far his clips' cues carry him, and what the
  // film does not say (where an actor without a mark is, the way one without a facing of his own
  // faces). A host without the game's cues carries him by none: his mark and his walks. The editor
  // sets the rate.
  virtual PlanSource CameraRigSource() const { return {}; }
  // The soldier of the level nearest the middle of the picture that the actor `item` may take (0:
  // an actor not added yet): not the person's own, nor another actor's. 0 when there is none,
  // with the reason as a sentence in `error`; `name` is the soldier's.
  virtual uint64_t SoldierInView(int item, std::string* name, std::string* error) const {
    *error = "There are no soldiers here";
    return 0;
  }
  // Gives the actor `item` that soldier, in place of the one it had.
  virtual void GiveSoldier(int item, uint64_t soldier) {}
  // The actor `item` was recast as another kind (Item::kit): he lets go of the soldier he has, and
  // the host gives him one of his kind, a spare or one made on his mark, as
  // it does for an actor of a film just opened. The one let go goes as a spare does.
  virtual void LetGoOfSoldier(int item) {}
  // What the line from `from` to `to` meets first of the level's ground and buildings (not its
  // soldiers): how the editor knows where the floor is. False when it meets nothing or the host
  // cannot tell; the editor then guesses from where the soldiers stand.
  virtual bool Ground(const float from[3], const float to[3], float hit[3]) const { return false; }
  // The same for a line of sight whose foot (core/floor_guess.h LineToFoot) is asked for next: the host may look it up along
  // with it, so that both come in one of the game's frames.
  virtual bool GroundInSight(const float from[3], const float to[3], const float direction[3], float hit[3]) const {
    return Ground(from, to, hit);
  }
  // For how long the game itself has stood still, its picture with it, while the editor goes on: it loads a place, or its own
  // menu is open. In seconds, 0 while it runs.
  virtual double GameStandsFor() const { return 0; }
  // The same for what is only drawn, asked every frame: what is known of it now, no longer ago than fresh_ms, without
  // waiting for the level. While `known` is false it was asked for, and is known a frame or two later.
  virtual bool GroundSoon(const float from[3], const float to[3], double fresh_ms, float hit[3], bool* known) const {
    *known = true;
    return Ground(from, to, hit);
  }
  // A soldier of the film's own: a new one, made by the game with its feet at place, turned to
  // heading (radians), rather than one of the level's taken over. kind is one of SoldierKinds,
  // or 0 for the level's ordinary soldier; grounded says place is on the ground the host told
  // of (else he is dropped onto it from a little above). Only a request (it takes a second or two,
  // away from the drawing): NewSoldierState says how it went, and the actor is added when the
  // soldier is there. False, with the reason as a sentence, when it could not be asked for.
  virtual NewSoldierNow NewSoldierState() const { return {}; }
  virtual std::vector<SoldierKind> SoldierKinds() const { return {}; }
  virtual bool MakeSoldier(uint64_t kind, const float place[3], float heading, bool grounded, std::string* error) {
    *error = "No soldiers can be made here";
    return false;
  }
  // The game's mission: held, it is ended and not started again, so no cutscene, objective or
  // failure of it goes on. The wish is the person's setting (Settings::hold_mission).
  virtual MissionNow MissionState() const { return {}; }
  // The stars the person's character had when the director's camera came on, which come back with a recording or when the
  // camera goes off, unless the person has them forgotten.
  virtual int StarsKept() const { return 0; }
  virtual void ForgetStars() {}
  // The game's full-screen notices: whether one is up, and its answer when the person asks for it
  // (the keys the notice wants, pressed for the game by the host).
  virtual NoticeNow NoticeState() const { return {}; }
  virtual void AnswerNotice() {}
  // Places to go to (World > Go to a place; core/places.h): the presets first, then the city's named places.
  // GoToPlace takes the camera there and puts the person's character on the ground under it (or on the water)
  // over the frames to come, the world streaming in; TravelState tells how it goes. False, with the reason as a
  // sentence, when it cannot go now.
  virtual std::vector<Place> Places() const { return {}; }
  virtual bool GoToPlace(const Place& place, std::string* error) {
    (void)place;
    *error = "There are no places to go to here";
    return false;
  }
  virtual TravelNow TravelState() const { return {}; }
  // The outfits of an actor of the film, by its item; with item 0, of the person's own character.
  // An actor's choice is the film's (Item::outfit), and the host dresses its person by it.
  virtual OutfitNow Outfit(int item) const { return {}; }
  // Puts the person's own character in an outfit, counted from 1.
  virtual void SetOwnOutfit(int outfit) {}
  // Current world position (director Y-up) and heading (radians) of the person's own character, when shown.
  virtual bool OwnCharacterPose(float position[3], float* heading) const {
    (void)position;
    (void)heading;
    return false;
  }
  // Moves the person's own character to `position` and `heading` (radians); snaps to ground when `snap_ground` is true.
  virtual void MoveOwnCharacter(const float position[3], float heading, bool snap_ground) {
    (void)position;
    (void)heading;
    (void)snap_ground;
  }
  // The weathers Knob::WorldWeather chooses from, by their place in this list (`value` is that place).
  virtual std::vector<DropdownOption> Weathers() const { return {}; }
  // The film changed whom it draws (an actor shown, hidden or taken away): the host draws them
  // so now rather than on its next look.
  virtual void Recast() {}
  // Moves the camera, keeping the way it faces, until the soldier stands in the middle of the
  // picture a few metres away. False when the soldier is gone or there is no camera to move.
  virtual bool FrameActor(uint64_t id) { return false; }
  // The same for a point: the camera, facing the way it does, backs away from it to `metres`.
  virtual bool FramePoint(const float point[3], float metres) { return false; }
  // Teleports the free camera directly to `view` and streams world collision around `focus`
  // (e.g. when opening a saved film located elsewhere on the map). False when no camera can move.
  virtual bool JumpCamera(const CameraView& view, const float focus[3]) {
    (void)view;
    (void)focus;
    return false;
  }
  virtual void TestWorldEffect(const WorldEffect& fx) { (void)fx; }
  // The level's lights (plugin/lights.h): lamps
  // and lights by themselves, which a light of the film switches on and off at its keys. The host
  // holds each light of the film as the film says at the playhead while the camera flies, and gives
  // it back to the level's state when the film lets go of it. CanLight: it has lights at all.
  virtual bool CanLight() const { return false; }
  // The lights are the film's own (core/own_light.h): the host has no lights of a level to take, and
  // draws a light where the film puts one. The Lights' + then adds one in front of the camera, and
  // the Light page has its colour, how bright it is and how far it reaches.
  virtual bool MakesLights() const { return false; }
  // A scene clip's ease (core/scene_ease.h): its way in played before it and its way out after it. EasesScenes: the
  // host plays scenes' ways in and out at all. SceneEase: how long they take, in the film's seconds as it plays at
  // its own speed (the game's, as measured, or guessed for a scene not played yet).
  virtual bool EasesScenes() const { return false; }
  virtual SceneEaseSeconds SceneEase(const std::string& label) const { return {}; }
  virtual FilmLightNow FilmLight(int item) const { return {}; }
  virtual StudioLightsNow StudioLights() const { return {}; }
  // A light moved with the controls that fly the camera, which then stands still (core/light_flight.h). FlyLight takes them
  // for the light, asked for in every frame, and says what they moved since the last one; LetLight gives them back.
  virtual bool CanFlyLight() const { return false; }
  virtual LightMove FlyLight() { return {}; }
  virtual void LetLight() {}
  virtual LutNow Lut() const { return {}; }
  // Why the film's overlays do not show (core/overlays.h); empty while they do, or would.
  virtual std::string OverlayProblem() const { return {}; }
  // The folder settings.json lies in, where the person's own overlays are kept too; empty: only until the editor goes.
  virtual std::string OwnFolder() const { return {}; }
  // Help > Save diagnostic: one zip for a bug report, written to `path` while the game goes on. False, with the reason,
  // when it cannot begin. DiagnosticDone says once how it ended: with an empty reason when the zip is there.
  virtual bool SaveDiagnostic(const std::string& path, std::string* error) {
    *error = "not from here";
    return false;
  }
  virtual bool DiagnosticDone(std::string* error) { return false; }
  // Help > Uninject Director: asks the plugin to cleanly unload itself from the running game.
  virtual bool CanUnload() const { return false; }
  virtual bool RequestUnload(std::string* error) {
    if (error) *error = "not from here";
    return false;
  }
  // An edition that comes without the launcher's scripts cannot make that zip: Help shows this folder with its logs
  // instead. Empty: it can. The same for as long as the editor is there.
  virtual std::string LogFolder() const { return {}; }
  // The scene's props (core/scene_props.h): objects of the game, made where the film has them for as long as they are in
  // it and shown. PropModels: what the picker offers; any other model can be asked for by its name. PropBoxOf: how big a
  // model is; false while the host does not know. PropInHand, every frame: the prop the pointer has (0: none), which is
  // no ground for what it is set down on.
  virtual bool CanProp() const { return false; }
  virtual PropListPtr PropModels() const { return nullptr; }
  virtual std::vector<std::string> VideoScreenModels() const { return {}; }
  virtual bool PropBoxOf(const std::string& model, PropBox* box) const { return false; }
  virtual FilmPropNow FilmProp(int item) const { return {}; }
  virtual void AskForPropAgain(int item) {}
  virtual void PropInHand(int item) {}
  // The film's vehicles (plugin/vehicles.h): a vehicle item (ItemKind::Vehicle) whose kit is a kind's path is
  // made by the game and held at its position, turned to its heading, for as long as the film has it
  // and it is not hidden. CanVehicle: the host makes them at all. VehicleKinds: what it can make.
  virtual bool CanVehicle() const { return false; }
  // What a game may not have for its vehicles yet: going along drives drawn in the picture, and
  // blowing up at a cue. The editor leaves out what it cannot have.
  virtual bool CanDrive() const { return true; }
  virtual void TestExhaust(int, CarTune) {}
  virtual void HideOutsideCar() {}
  virtual int HiddenCarResult() { return 0; }
  // Whether a vehicle of this kind (an item's kit) can be given a drive, in a game that has drives: one
  // whose drives are the game's own physics may have them for some ways of moving only.
  virtual bool CanDriveKind(const std::string& kit) const { return true; }
  // Whether the film's vehicles take their switches (headlights, doors, bonnet, boot, cabin light, siren, roof;
  // core/vehicle_switches.h): the Vehicle page's Lights and doors.
  virtual bool CanSwitchVehicles() const { return false; }
  // Whether a film vehicle's look can be customised (the Vehicle page's Customise): the host reads what the game's mod
  // shop offers the vehicle (core/vehicle_shop.h), and the film's look (Item::parts) is fitted on it whenever it is made.
  virtual bool CanCustomise() const { return false; }
  // What the game offers the film's vehicle `item`: ready once the host has read it, some frames after it is first
  // asked for and the vehicle is made. Asked every frame while the page shows it; null when the host has none.
  virtual VehicleShopPtr ShopOf(int item) const { return nullptr; }
  // C Actors (core/dress.h): actors dressed piece by piece. CanDress: the host dresses them at all. Wardrobe: what can
  // be worn (data/wardrobe.txt), any thread. WardrobeOf: what the actor `item` wears now, read from the game: null
  // when the host has none; ready some frames after it is first asked for and the ped is made. The film's list
  // (Item::dress, Item::undress) is the person's; the host puts it on the ped whenever it is made, over its look.
  virtual bool CanDress() const { return false; }
  virtual WardrobePtr Wardrobe() const { return nullptr; }
  virtual WardrobeNowPtr WardrobeOf(int item) const { return nullptr; }
  // The mouse rests on a piece the actor `item` may be given next: the host may load it now, so that it goes on at once.
  virtual void BringPiece(int item, const DressPiece& piece) {}
  // Brings the camera to show a part of the actor `item` as a store does (core/dress.h DressCameraFor), where its ped
  // stands now. False when there is no camera to move or no ped.
  virtual bool FrameDress(int item, DressView view, float across) { return false; }
  // Takes the actor `item` (its ped and the camera) to the store, or (go false) back to the set: the camera where it
  // was, the ped on its mark. The film does not change.
  virtual bool GoToStore(int item, bool go, std::string* error) {
    *error = "There is no store here";
    return false;
  }
  virtual StoreNow StoreState() const { return {}; }
  // The actor `item`'s list made what the character the person plays wears now (WardrobeNow::lead), one undo step:
  // the character's pieces the wardrobe knows go on, and the pieces of its own look that the copy does not wear come
  // off. False, with why, when there is nothing to copy.
  virtual bool DressLikeLead(int item, std::string* error) {
    *error = "There is no character to copy here";
    return false;
  }
  virtual bool CanBlowUp() const { return true; }
  virtual std::vector<VehicleKind> VehicleKinds() const { return {}; }
  virtual FilmVehicleNow FilmVehicle(int item) const { return {}; }
  // A new one of the same in the vehicle's place (a wreck replaced): the film does not change.
  virtual void RemakeVehicle(int item) {}
  // The film's drives baked into tracks (core/drive_plan.h): where each vehicle with drives is at each
  // frame, what held it up and which actors it passes through. The game's host bakes them with the
  // level's ground under each path and the person's soldier in the way; this one bakes them on flat
  // ground with nobody in the way, which is all the lab and the tests need. A bake that nothing changed
  // is not done again (DriveBakery), so asking every frame costs little.
  virtual std::shared_ptr<const DriveTracks> DriveTracksNow(const Document& doc) const {
    static DriveBakery bakery;
    static const DriveWorld world;
    return bakery.Get(doc, world);
  }
  // Where the film has an actor all along (core/performance_carry.h): on foot again after its rides, and after what carried
  // it. Only the game's host knows the performances and the ground; this one has the rides. `actor`: one of the document's
  // own, or a copy with changes.
  virtual std::shared_ptr<const ActorPlan> ActorPlanNow(const Document& doc, const Item& actor) const {
    ActorPlan plan;
    if (RestartOf(actor).frame >= 0) plan.restart = RideRestart(doc.shot(), actor, DriveTracksNow(doc).get());
    return std::make_shared<const ActorPlan>(std::move(plan));
  }
  // The stage: an actor's person moved and cued through the game's own code.
  virtual StageNow StageState() const { return {}; }
  // Ends what the soldier performs, a cue that loops included: he stands as he did.
  virtual void StageStop(uint64_t id) {}
  // Whether he performs a cue given here that was not stopped since.
  virtual bool Performing(uint64_t id) const { return false; }
  // The weapons an actor can be given: the paths of those the game has loaded (core/weapon_names.h).
  // The film keeps an actor's by its path (Item::weapon), and the host hands it to his soldier.
  virtual std::vector<std::string> Weapons() const { return {}; }
  // A soldier comes with a kit's weapons of its own, which "Kit's own" gives back. False for a game
  // whose people come with nothing: the Weapon row then offers the weapons and empty hands only, and
  // an actor nothing was chosen for reads "Unarmed".
  virtual bool HasKitWeapons() const { return true; }
  // The film's marks changed (an actor placed or moved, Item::marked): the host keeps the soldiers
  // on them from now on, rather than from its next look. The film says where; the host holds them.
  virtual void MarksChanged() {}
  // A still: the game's next frame, without the editor, written as a PNG to `path` as `settings`
  // say (core/still_settings.h: 8 or 16 bits a channel, drawn larger, made smaller). Only a
  // request: StillNow says how it went.
  virtual StillNow StillState() const { return {}; }
  virtual void ExportStill(const std::string& path, const StillSettings& settings) {}
  virtual void CancelStill() {}
  // A video of the film: the stretch, rate, size and file `settings` say (core/export_settings.h), frame by
  // frame, without the editor, written to `path` (an MP4, or a folder of PNG frames). Only a
  // request: it takes far longer than the film is, VideoNow says how far it is, and CancelVideo
  // ends it (what was written so far stays a film that plays).
  virtual VideoNow VideoState() const { return {}; }
  virtual void ExportVideo(const std::string& path, const ExportSettings& settings) {}
  virtual void CancelVideo() {}
  // The render queue: scenes that wait to be made into videos one after another. Null for a host that keeps none.
  // QueueOpenFilm adds the open film as it is now, through its camera in use; QueueFilms adds saved ones by their
  // files. Both say in `said` what was added, or why not. While the queue runs the film open is the scene being made;
  // the person's own is back, unsaved changes and all, when it ends.
  virtual std::shared_ptr<const QueueNow> Queue() const { return nullptr; }
  // Its window is opened: a list that could not be read before is looked at once more, now. False when it still cannot, with why
  // where that was not said yet.
  virtual bool QueueInHand(std::string* why) { return true; }
  virtual bool QueueOpenFilm(const ExportSettings& settings, std::string* said) { return false; }
  virtual bool QueueFilms(const std::vector<std::string>& paths, const ExportSettings& settings, std::string* said) { return false; }
  virtual bool QueueDo(QueueAct act, int id, std::string* error) { return false; }
  // All that wait as one video (core/render_queue.h OneVideo), and how a scene of it comes in after the one before it:
  // over so many seconds, 0 for a straight cut.
  virtual bool QueueOneVideo(bool on, const std::string& name) { return false; }
  virtual bool QueueCrossfade(int id, double seconds) { return false; }
  // The open film is about to be written to its file: what of it only the host knows goes into it (FilmLook).
  virtual void BeforeSaving() {}
  // It was written to `path`; `before` is the file it was before (another when it was saved as, empty for none).
  virtual void FilmSaved(const std::string& path, const std::string& before) {}
  // The moving preview of the film in that file (core/scene_preview.h), `since` seconds after the pointer came to it.
  virtual PreviewNow Preview(const std::string& film, double since) { return {}; }
  // How much of the open scene is there: its place, its people and their clothes, its vehicles (core/scene_arrival.h).
  virtual ArrivalNow Arrival() const { return {}; }
  // The film's picture for a list, small (core/scene_preview.h): asked for each frame that it is in sight.
  virtual SmallPicture FilmPicture(const std::string& film) { return {}; }
  // Does what no frame may wait for (the films' folders read, films moved) on a thread of its own, one after another. False when
  // it is not done any more: the host is closing. Here it is done at once.
  virtual bool InBackground(std::function<void()> work) {
    work();
    return true;
  }
  // Waits until all that the films saved so far have beside them is there. Called on the thread that moves them, before it does.
  virtual void FilmsSettle() {}
  // These films' files are somewhere else now, or deleted. The open film follows them already.
  virtual void FilmsMoved(const std::vector<FilmChange>& changes) {}
  // How a film is deleted: always so that the person can have it back. Called on that thread.
  virtual ToBin RecycleBin() const { return &ToRecycleBin; }
  // Asks in Windows' window for a file of scenes (ui/files.h PickScenesFile); empty when none was chosen.
  virtual std::future<std::string> AskScenesFile(const std::string& name) { return std::async(std::launch::async, PickScenesFile, name); }
  // The level's animation clips whose names match `filter`, at most `most` of them.
  virtual AnimListing Animations(const std::string& filter, size_t most) const { return {}; }
  // Finds the level's clips again (it takes a few seconds, away from the drawing).
  virtual void ReadAnimations() {}
  // What a clip must have to fit the soldier `id` (core/clip_fit.h): the rigs and DOF lists of the
  // clips his own cues play. Empty when the host cannot tell (every clip is then offered).
  virtual ActorRig RigOf(uint64_t id) const { return {}; }
  // Whether a clip takes the soldier who plays it somewhere (its root motion): 1 it does, 0 it plays
  // in place, -1 not known yet (asked again later), -2 it cannot be told (not loaded, not readable).
  virtual int ClipTravels(const std::string& path) const { return -1; }
  // The animation browser's folder of performances for the weapon of that path (GTA VI, core/game_performances.h):
  // empty where there are none.
  virtual int WeaponPerformanceRank(const std::string&, const std::string&) const { return 0; }
  virtual std::string PerformanceFolder(const std::string& weapon) const { return {}; }
  // The soldier plays the clip from its start, as the Actor page's Perform plays a cue: it goes on
  // from where the film has him, and he goes back to his mark when it is over.
  virtual void StagePlayClip(uint64_t id, const std::string& path) {}
  // Two actors together (duo_ui.cpp). The scenes for two (core/duo_list.h): pairs of scenes that are
  // two halves of one picture; none where the game has none.
  virtual std::vector<Duo> Duos() const { return {}; }
  // What two do with each other by the game's own behaviour (core/duo_acts.h: a fight, a chase).
  virtual bool CanDuoAct() const { return false; }
  // The actors `first` and `second` (the film's items) begin the act `id`; both leave what they did.
  virtual void StageDuoAct(int first, int second, const std::string& id) {}
  // The act the actor is in ("" for none), with the other's item and whether this one has its first
  // part.
  virtual std::string DuoActOf(int item, int* partner = nullptr, bool* leads = nullptr) const { return {}; }
  // Ends the act the actor is in: the two stand on their marks again.
  virtual void StageDuoStop(int item) {}
  // The person's settings (Settings: the keys, the editor's size). The host keeps them for the
  // next time and acts on the keys that are its own (the director's and the flight's). A host
  // that keeps none gives the defaults, and the editor keeps its changes until it closes.
  virtual Settings GetSettings() const { return Settings(); }
  virtual uint64_t SettingsRevision() const { return 0; }   // changes whenever GetSettings would
  // False, with a reason, when they could not be kept for the next time; they are used anyway.
  virtual bool SetSettings(const Settings& settings, std::string* error) { return true; }
  // The controller that flies the free camera (core/gamepad.h).
  virtual PadNow Pad() const { return {}; }
  // While Settings waits for a new key, polled every frame: the key pressed since the last
  // call, with the modifiers held then (core/chord_reader.h). False while there is none.
  virtual bool PressedChord(Chord* chord) { return false; }
};

struct FrameInput {
  bool effects_pending = false;
  bool steering = false;
  bool near_explosion = false;
  bool clearing_effects = false;
  bool* retain_picture = nullptr;
  PathPreview* path_frames = nullptr;
  ImTextureID path_sheet = nullptr;
  float width = 0;
  float height = 0;
  float scale = 1.0f;
  float dt = 0;                        // seconds since the previous frame
  ImTextureID picture = nullptr;       // the game's frame, or a stand-in
  float picture_aspect = 16.0f / 9.0f; // the frame's width over its height: the monitor's shape
  // The part of `picture` that is the frame, in texture coordinates: all of it from the game;
  // the lab crops its stand-in to the shape of its window.
  ImVec2 picture_uv0 = ImVec2(0, 0);
  ImVec2 picture_uv1 = ImVec2(1, 1);
  // The sheet of the soldiers' portraits (core/portrait.h), for the catalog's cards; null with none.
  ImTextureID portraits = nullptr;
  // The sheet of the vehicles' studio previews (core/portrait.h), for the vehicle picker; null with none.
  ImTextureID vehicle_previews = nullptr;
  // Draws the marks on the ground over the picture where it is called (its data: a MarksFrame); null: they are drawn
  // as triangles, and nothing in the picture hides them.
  ImDrawCallback marks_pass = nullptr;
  bool connected = false;             // true when the picture comes from the game
  std::string link;                    // one line for the status bar
  std::string play_waits;              // what a film that was played still waits for before it goes; empty for nothing
  bool own_clock = true;               // the editor moves a playing film on; false: the host does
  // A take is being recorded with the editor shown (Host::Record): the person plays, the editor only shows. It
  // hears no key and no click then (the host gives it none), and the picture is the game's as the person plays it.
  bool recording = false;
  double recording_seconds = 0;        // since the take began
  std::string recording_note;          // a line under its timer; empty: none
  std::string recording_stop;          // the key that ends it ("F6"), empty for none
  int recording_count = 0;             // the seconds still to go before it begins; 0 once it runs
};

// How a clip is performed, in a few words for the timeline: "0.5x, reversed", "frozen at 0.50 s";
// empty for one the game plays as it is (clip_timing.cpp).
std::string ClipTimingText(const Clip& clip);

// Where the rows of the picked clip's timing stood on the Actor page (DirectorUi::clip_timing).
struct ClipTimingBoxes {
  Rect ease_in;    // a scene's Ease in and Ease out switches
  Rect ease_out;
  Rect speed;
  Rect reverse;
  Rect in;
  Rect hold;
  Rect upper_body;
  Rect fit;
  Rect keep_pose;   // Keep pose: the moment at the playhead, kept on the browser's shelf
};

class DirectorUi {
 public:
  // In the order of the page tabs. Actor and Vehicle sit together at the right.
  enum class Page { Camera, Look, World, Light, Actor, Vehicle, Prop };

  DirectorUi(Document* document, Host* host);

  void SetFonts(const Fonts& fonts) { fonts_ = fonts; }
  void Frame(const FrameInput& input);
  void SamplePhoneTake();  // script tick before advancing the film

  PanelState& panels() { return panels_; }
  void ShowPage(Page page) { page_ = page; }
  void ShowLight(int item) { light_ = item; }   // on the Light page
  void ShowOverlay(int id) { TakeOverlay(id); }   // on the Look page
  int shown_overlay() const { return overlays_.shown; }
  void ShowPoseDots(bool on) { pose_dots_ = on; }   // the shown actor's joints in the picture
  Page page() const { return page_; }
  // The keys picked in the outliner or on the timeline: one camera's, by frame.
  const KeyPicks& key_picks() const { return key_picks_; }
  void OpenPalette(const std::string& query = {});
  void ShowShortcuts(bool show) { shortcuts_open_ = show; }
  bool shortcuts_open() const { return shortcuts_open_; }
  // What the keyboard shortcuts sheet lists: how the camera is flown first, then the actions that have a key,
  // each row with the keys the person has for it (Settings > Keys).
  struct SheetRow {
    std::string title;
    std::vector<std::string> keys;
  };
  struct SheetGroup {
    std::string title;
    std::vector<SheetRow> rows;
  };
  std::vector<SheetGroup> SheetGroups() const;
  // The picture on its own, over the whole window, or the panels back as they were. Never kept: the editor
  // starts with its panels. Outside the editor's frame too, to bring them back (no ImGui call then).
  void ShowOnlyPicture(bool only);
  // Nothing is waited for any more: the picture is shown as it is (arrival_ui.cpp).
  void DropArrival() { arrival_.Drop(); }
  int VideoFps() const { return settings_.video.fps; }   // of a video made now; 0: the film's own
  void Notify(const std::string& text, int level = 0);   // 0 note, 1 done, 2 problem
  // A note that replaces the last one while that is on the same topic (the fly speed, pressed again).
  void NotifyOf(const std::string& topic, const std::string& text, int level = 0);
  void SayWhatPlayWaitsFor();
  bool RunAction(const std::string& id);
  // Opens a film without the dialog, as `film open` does. It replaces the one that is open: the caller asks first.
  bool OpenFilmFile(const std::string& path) { return ReadFilm(path); }
  // The films' files, for the commands that move them: the window waits its turn, and is told when they have.
  std::shared_ptr<FilmFiles> film_files() { return std::shared_ptr<FilmFiles>(scenes_.disk, &scenes_.disk->files); }
  void FilesMoved() {
    if (film_dialog_ == FilmDialog::Open) ReadScenes();
  }
  const ScenesWindow& scenes_window() const { return scenes_; }
  bool films_open() const { return film_dialog_ == FilmDialog::Open; }
  // `film` is the open film, `path` its file, the camera at its scene.
  void ShowFilm(Film film, const std::string& path);
  // "add-actor-here:<n>" is one too: a new actor of the n-th kind in the middle of the picture. And
  // "remove-actor:<item>": that actor of the film goes, as Remove this actor (for a command).
  bool HasAction(const std::string& id) const {
    return FindAction(id) != nullptr || id.rfind("add-actor-here:", 0) == 0 || id.rfind("remove-actor:", 0) == 0;
  }
  // The animation browser: a window of its own over the workspace.
  bool browser_open() const { return browser_open_; }
  // Opens it at a folder ("" for every clip) with a clip chosen (0 for none), as a person
  // would have left it: for the lab's pictures.
  void OpenBrowser(const std::string& folder = {}, uint64_t clip = 0);
  // The settings of an effect (depth of field, bloom...): a window of its own, opened from the
  // button on the effect's row. The page keeps only the effect's switch.
  bool HasSettings(Knob knob) const;
  void OpenSettings(Knob knob);
  // The windows of their own that are open, the one in front last; Knob::Count is the
  // animation browser, kStoreWindow (one past it) the store of a C Actor.
  const std::vector<Knob>& popouts() const { return popouts_; }
  // File > Export video's and File > Export still's windows.
  bool export_open() const { return export_open_; }
  bool queue_open() const { return queue_open_; }
  bool still_open() const { return still_open_; }
  // camera_moves_ui.cpp: the window that makes a ready-made camera move of a kind (ReadyMoveKind; -1: the last one).
  void OpenMovePanel(int kind);
  bool move_panel_open() const { return move_panel_.open; }
  int move_panel_camera() const { return move_panel_.camera; }   // the camera its move is in; 0 while there is none
  // How far, in pixels, what each window of its own drew the last time it was drawn reached past
  // its content's left, right or bottom edge (0: nothing did), by the window's id without "##"
  // (regression, 2026-12-08: the export window's rows under the first fell off its left edge).
  struct Spill {
    float left = 0, right = 0, bottom = 0;
  };
  const std::map<std::string, Spill>& popout_spills() const { return spills_; }
  // Where the picture was drawn in the last frame.
  const Rect& monitor() const { return monitor_; }
  // True while a text field has the keyboard.
  bool typing() const { return typing_; }
  bool scrubbing() const { return scrubbing_; }
  bool clean() const { return panels_.clean; }
  // The catalog ("Select your actor"), which + opens, and the card chosen in it.
  bool catalog_open() const { return catalog_open_; }
  // Record's question, "Hide director / Show director" (record_question.cpp), while it is up.
  bool record_question_open() const { return record_question_.open; }
  // A take began some other way (a command, the Record key): Record's question, if up, has been answered.
  // Outside the editor's frame too (no ImGui call).
  void ForgetRecordQuestion() { record_question_ = RecordQuestion{}; }
  int catalog_index() const { return catalog_index_; }
  // The list Select your actor shows when there are too many kinds for cards (catalog.cpp DrawCatalogList):
  // how many rows its search leaves, as of the last frame, and what is typed into the search.
  int catalog_listed() const { return static_cast<int>(catalog_rows_.size()); }
  // Of kinds_, in the list's order (the starred first), and how many of them are starred.
  const std::vector<int>& catalog_rows() const { return catalog_rows_; }
  int catalog_starred() const { return catalog_starred_; }
  // Go to a place: open, its rows in order (of places()), the one chosen, and its World page button.
  bool places_open() const { return places_open_; }
  const std::vector<Place>& places() const { return places_; }
  const std::vector<int>& places_rows() const { return places_rows_; }
  int places_index() const { return places_index_; }
  const Rect& places_button() const { return places_button_; }
  const char* catalog_search() const { return catalog_filter_; }
  const std::string& catalog_group() const { return catalog_group_; }
  // The tape (colour) the Actor and Vehicle tabs are tinted with: the actor's and the vehicle's their pages show,
  // the last clicked; -1 for none.
  int TabTint(bool vehicle) const;
  const Rect& catalog_filter_rect() const { return catalog_filter_rect_; }
  // The catalog's list narrowed to a group of people ("" all of them, kStarredGroup the starred), as its filter
  // does; for the lab and commands.
  void FilterCatalog(const std::string& group) { catalog_group_ = group; }
  // Where the catalog stood in the last frame: the whole of it, the room its cards show in, and
  // the card of the one chosen as it is laid out (in that room when it is in view). Empty while
  // the catalog is closed.
  const Rect& catalog_rect() const { return catalog_rect_; }
  const Rect& catalog_cards() const { return catalog_cards_; }
  const Rect& catalog_chosen() const { return catalog_chosen_; }
  const Rect& mission_button() const { return mission_rect_; }
  // The outfit choice drawn last (the Actor page's, or the World page's for the person's own
  // character): its list, and the buttons that step back and forth. Empty when none was drawn.
  const Rect& outfit_list() const { return outfit_rect_; }
  // The rows of the picked clip's timing on the Actor page (DrawClipTiming), where they were drawn in
  // the last frame; empty when they were not.
  const ClipTimingBoxes& clip_timing() const { return clip_boxes_; }
  // Picks clip `index` of the actor `item_id`, as a click on it on the timeline does.
  void PickClip(int item_id, int index);
  // The Actor page's Record path button, where it was drawn in the last frame; empty when it was not.
  const Rect& record_take_button() const { return record_take_at_; }
  const Rect& perform_title() const { return perform_at_; }
  // The Camera page's Actor section, last frame: the well of its Mode choices, the box of its actor and
  // the list that box opens (empty while shut).
  const Rect& rig_mode_well() const { return rig_mode_at_; }
  const Rect& rig_actor_box() const { return rig_actor_at_; }
  const Rect& rig_actor_list() const { return rig_list_at_; }
  // What the editor said last in its notices; empty when it has said nothing that still shows.
  std::string last_notice() const { return toasts_.empty() ? std::string() : toasts_.back().text; }
  // The editor's regions as they were last laid out.
  const Layout& layout() const { return layout_; }
  // True from a kind's selection until the new actor is put down or given up.
  bool placing() const { return placing_; }
  // The vehicle picker (vehicles_ui.cpp), and a vehicle carried by the pointer until a click.
  bool vehicle_picker_open() const { return vehicle_picker_open_; }
  int placing_vehicle() const { return placing_vehicle_; }
  const Rect& vehicle_picker() const { return vehicle_picker_rect_; }
  void SearchProps(const std::string& text);   // as typed in the open Props picker
  int placing_prop() const { return props_.placing; }
  int props_found() const { return props_.picker_open ? static_cast<int>(props_.found.size()) : 0; }
  // For the lab and commands: the picker shows `tab` (a VehicleGroup), its `model` and `version`.
  void ChooseVehicle(int tab, int model, int version);
  // For the lab: opens the top-bar update details popover on the next frame.
  void OpenUpdatePopup() { open_update_popup_ = true; }
  // For the lab: opens the Scenes window directly on Story or Side missions, optionally expanding a mission.
  void OpenMissionsView(MissionKind kind, const std::string& expand_mission_id = {}, int pick_checkpoint = -1);
  // The model chosen in the picker (of its tab's), and its list of models as it stood in the last
  // frame and how far that list was scrolled; empty while the picker is closed.
  int vehicle_model() const { return vehicle_model_; }
  const char* vehicle_search() const { return vehicle_filter_; }
  const std::string& vehicle_category() const { return vehicle_category_; }
  void FilterVehicles(const std::string& category) { vehicle_category_ = category; }
  int vehicle_tab() const { return vehicle_tab_; }
  int vehicle_listed() const { return static_cast<int>(PickerModels().size()); }
  const Rect& vehicle_models() const { return vehicle_models_rect_; }
  float vehicle_models_scroll() const { return vehicle_models_scroll_; }
  // The vehicle the Vehicle page shows, and whether R turns it with the mouse.
  int shown_vehicle() const { return ShownVehicle(); }
  bool vehicle_following() const { return vehicle_following_; }
  // Where on the ground the last press on a vehicle in the picture took it, a turn's too (three floats).
  const float* vehicle_grab() const { return vehicle_drag_origin_; }
  // drive_tool.cpp: the vehicle the drive tool draws a drive for (0: the tool is off), and the drive
  // picked on the timeline or in the picture, with its vehicle (false and nothing written: none).
  int DriveToolItem() const;
  bool PickedDrive(int* item, int* index) const;
  // A vehicle's row in the outliner as it was laid out in the last frame; empty when it was not.
  Rect vehicle_row(int item_id) const;
  // The Settings window, a window of its own: the keys, each one changeable, and the editor.
  enum class SettingsPage { Keys, Flight, Playback, Editor };
  void OpenSettingsWindow(SettingsPage page);
  bool settings_window_open() const { return settings_window_open_; }
  // The binding Settings is waiting for a new key for; empty while none.
  const std::string& capturing_key() const { return capturing_key_; }
  // Starts waiting for a new key for a binding's slot, as a click on it does: for the lab.
  void CaptureKey(const std::string& id, int slot);
  // actor_menu.cpp, for the lab and for commands: an actor's own menu, as a right click on him opens
  // it; the actor it is open for (0: none) and where it stood in the last frame.
  void OpenActorMenu(int item_id, ImVec2 at);
  int actor_menu_item() const { return actor_menu_shown_; }
  const Rect& actor_menu_rect() const { return actor_menu_rect_; }
  // The performances copied (Ctrl+C) and not yet put anywhere else, and whose they were.
  size_t copied_performances() const { return copied_clips_.size(); }
  size_t copied_actors() const { return copied_actors_.actors.size(); }
  // The picked run of performances on the timeline: the actor, and its first and last block (the
  // same block for one; -1 for none).
  int picked_clip_item() const { return clip_item_; }
  int picked_clip_first() const;
  int picked_clip_last() const;
  // The small windows of an actor's menu: his performances moved in time, and a pose kept.
  void OpenActorTime(int item_id);
  bool actor_time_open() const { return time_open_; }
  void OpenKeepPose();
  bool keep_pose_open() const { return keep_pose_open_; }
  // Where the animation browser's shelf rows stood in the last frame (Favourites, Recent, Poses at
  // the top of its folders), and its first pose row; empty when not drawn.
  const Rect& shelf_rows() const { return shelf_rows_at_; }
  const Rect& first_pose_row() const { return first_pose_at_; }
  // Shows the browser's Favourites (0), Recent (1) or Poses (2), as a click on its row does.
  void ShowShelf(int which);
  // wardrobe_ui.cpp: the store, a window of its own where a C Actor is dressed piece by piece and its person chosen
  // (core/dress.h). Opened for the actor `item_id` (a C Actor, when the host dresses
  // people), from its Actor page's Dress button and when one is placed.
  void OpenWardrobe(int item_id);
  void CloseWardrobe();
  bool wardrobe_open() const { return wardrobe_open_; }
  int wardrobe_item() const { return wardrobe_open_ ? wardrobe_item_ : 0; }
  // What its list shows: "person", "wearing", "category:<n>" or "theme:<n>" (of WardrobeData's categories and
  // themes). ShowWardrobeView shows one of those, or a category by its key ("Hoodies"), as a click on its row does;
  // false for none of them.
  std::string wardrobe_view() const;
  bool ShowWardrobeView(const std::string& view);
  // As of the last frame: how many rows its list showed (garments, or people on the Person view), the garment
  // chosen (of WardrobeData::garments; -1 none) and what is typed into its search.
  int wardrobe_listed() const { return wardrobe_listed_; }
  int wardrobe_garment() const { return wardrobe_garment_; }
  const std::string& wardrobe_search() const { return wardrobe_search_; }
  // The sentence its footer showed in the last frame (what the host is doing, or why); "" for none.
  const std::string& wardrobe_note() const { return wardrobe_note_; }
  // Where some controls stood in the last frame, by a name of their own: the actor's menu rows
  // ("menu:duplicate"), its Recast as and Put a pose rows ("recast:0", "pose:0"), Played by and its
  // kinds ("played-by", "played-by-kind:0"), the Weapon row, its list's rows and a kind's weapons ("weapon",
  // "weapon:kit", "weapon:none", "weapon-group:3", "weapon-item:3:0"), Move in time's field and steps ("time:field",
  // "time:+1s"), Keep a pose's button ("keep-pose"), the star of the clip row under the pointer
  // ("star"), an actor's row of the outliner and the head of his track ("outliner:4", "track:4", by
  // his item's id). For the lab's checks, which click them.
  void SetRecordBoxes(bool on) {
    record_boxes_ = on;
    boxes_.enabled = on;
  }
  bool record_boxes() const { return record_boxes_; }
  const std::map<std::string, Rect>& boxes() const { return boxes_.map; }
  const MarksFrame& marks() const { return marks_; }   // of the last frame

 private:
  struct Action {
    std::string id;
    std::string title;
    std::string group;
    // Its keys, from the person's keymap (Settings > Keys) when it has a binding of the same
    // id; key 0 is none.
    Chord chords[2];
    bool repeat = false;
    std::function<void()> run;
  };
  struct Toast {
    std::string text;
    int level = 0;
    float age = 0;
    std::string topic;   // a newer note on the same topic replaces it (NotifyOf)
  };
  struct GroupButton {
    const char* action;
    Icon icon;
    bool on = false;                   // latched: the face stays lit
    bool enabled = true;
    bool toggle = false;               // shows or hides something: dimmed while off
    const char* label = nullptr;       // drawn in place of the icon when given
  };
  // The playback speeds offered on the timeline (Document::SetSpeed), as MGSV Director's render
  // speeds and Valorant Director's playback buttons are.
  struct SpeedChoice {
    const char* action;
    const char* title;
    const char* label;
    float speed;
  };
  static constexpr SpeedChoice kSpeeds[] = {
      {"speed-0.1", "Play at a tenth of the speed", "0.1\xC3\x97", 0.1f},
      {"speed-0.25", "Play at a quarter of the speed", "0.25\xC3\x97", 0.25f},
      {"speed-0.5", "Play at half the speed", "0.5\xC3\x97", 0.5f},
      {"speed-1", "Play at the film's own speed", "1\xC3\x97", 1.0f},
      {"speed-2", "Play at twice the speed", "2\xC3\x97", 2.0f},
  };

  void BuildActions();
  const Action* FindAction(const std::string& id) const;
  std::string ShortcutText(const Action& action) const;
  void HandleShortcuts();
  void Advance(float dt);
  void StopPlayback();
  // While only the picture is shown, whatever goes with the panels brings them back, for it could not be
  // seen: a page or a panel asked for (Search actions, Ctrl+1), a window of theirs or a tool that works in
  // the picture opened, a take that waits for its answer. The dialogs (Export video, Settings, the shortcuts
  // sheet, a card of an export under way) are drawn over the picture as they are.
  void FollowOnlyPicture();
  bool ToolInPicture() const;          // something is placed, drawn, turned or chosen in the picture
  int WindowsOfThePanels() const;      // how many windows drawn only with the panels are open
  bool ExportInTheWay();   // a still or a video has the film: said, and nothing plays
  const Item* Camera() const;          // the camera in use: the selected one, else the first
  // A camera picked by a click (the outliner, its track). A Player view is only ever looked through, so
  // picking one looks through it; picking another camera after it gives the view back as it was.
  void PickCamera(int item_id);
  void EndPlayerViewLook();
  // What the key button does now: 0 nothing to key, 1 add, 2 update, 3 already keyed.
  int KeyState() const;
  void KeyCamera();
  void RemoveKeyAtPlayhead();
  void RemoveCamera(int item_id);
  // The film's actors. + opens the catalog of the kinds of soldier the host can make. The one selected is made at
  // once
  // and is carried by the pointer over the picture, the actor himself and no stand-in for him: from the moment his
  // soldier is there he is an actor of the film whose mark is where
  // the pointer is on the ground, in one undo step that a click ends and Esc gives up (the film is
  // then as it was before him; his soldier waits out of the picture and is given again). Until he
  // is there his outline shows where the pointer is, and a click then is where he comes to. With a
  // host that makes none, and from "take-actor", the level's soldier in the middle of the picture
  // is taken. An actor can take another soldier the same way, and goes with an undo step.
  void AddActor();
  void AddActorHere(size_t kind_index);   // without the pointer: in the middle of the picture
  void BeginPlacing(uint64_t kind, const std::string& kind_name, const std::string& kit);
  // Asks the host for a soldier of the kind being placed, standing at `place` and facing the
  // camera. False, with a note, when it could not be asked for.
  bool RequestSoldier(const float place[3], bool grounded, const CameraView& view);
  // Where a new actor goes without the pointer's word: the ground a little under the middle of the
  // picture, else four metres ahead of the camera.
  void DefaultPlace(const CameraView& view, float place[3], bool* grounded) const;
  // Ends the placing. With `keep` the actor carried stays where he stands; without, the film is as
  // it was before him. One who is not there yet is not added when he comes.
  void EndPlacing(bool keep, bool dress = true);
  void TakeActorFromLevel();
  // place and degrees: where the actor was asked to stand and face, when it was made for it; kit:
  // the kind it was made of. A carried one is left in the step that adds it, for the pointer to
  // place (EndPlacing ends the step). `custom`: it is a C Actor (kCustomActorKind), named "C Actor N" and dressed in
  // the store, which opens for it once it is placed. Returns the actor's item.
  int AddActorWith(uint64_t soldier, const std::string& soldier_name, const float* place = nullptr,
                   const float* degrees = nullptr, const std::string& kit = {}, bool carried = false, bool custom = false);
  void FollowNewSoldier();
  bool makes_soldiers_ = false;        // the host can make soldiers (NewSoldierNow::can), as of this frame
  bool making_soldier_ = false;        // a soldier was asked for and is on its way
  uint64_t made_serial_ = 0;           // the host's serial when it was asked
  std::vector<SoldierKind> kinds_;     // as last read for the catalog
  double kinds_read_at_ = -1;
  uint64_t kinds_revision_ = 0;
  uint64_t kinds_doc_serial_ = 0;
  uint64_t kinds_doc_rev_ = ~0ull;
  int kinds_doc_shot_ = -1;
  bool kinds_can_dress_ = false;
  void ReadKinds();
  bool placing_ = false;               // a kind was selected: its actor is carried by the pointer until a click
  uint64_t placing_kind_ = 0;
  std::string placing_name_;
  std::string placing_kit_;            // the kind's kit, which the actor keeps (Item::kit)
  int carrying_ = 0;                   // the actor carried, once its soldier is there; 0 before
  bool given_up_ = false;              // the placing was given up before the soldier came: no actor is made of him
  float new_place_[3] = {};            // where the soldier on its way was asked to stand
  float new_degrees_ = 0;              // and face
  bool new_grounded_ = false;          // that place is on ground the host told of
  bool ask_when_free_ = false;         // the kind was selected while the host was busy: asked for once it is free
  bool place_chosen_ = false;          // a click chose his place before he was there
  // The floor under point: the first thing met going down from core/cast kFloorReach over it
  // (so the floor he stands on, not the one above). False when the host cannot tell.
  bool FloorUnder(const float point[3], float* height) const;
  // Where the pointer at (u, v) of the picture is on the ground: what the line of sight meets, and
  // the floor at the foot of it when that is a wall. With a host that cannot tell (grounded
  // false), the level plane guess metres up.
  bool PlaceAt(const CameraView& view, float aspect, float u, float v, float guess, float out[3], bool* grounded) const;
  // The height the editor guesses the ground at without the host's word: the nearest actor's feet.
  float GuessedGround(const CameraView& view) const;
  // The figure of a new actor at `feet`, and his ring.
  void DrawGhost(ImDrawList* list, const CameraView& view, float aspect, const float feet[3], float heading);
  void TakeSoldier(int item_id);
  void RemoveActor(int item_id);
  // What the host has of the actor `item_id` now: null when it has no soldier here.
  void RefreshActors();
  const ActorInfo* ActorInfoOf(int item_id) const;
  // The actors in the picture, as in a studio. A click on one picks it, Ctrl+click adds it to the picked ones or
  // takes it away, and
  // dragging moves every picked actor along the ground; each one moved gets a mark (Item::marked)
  // that the host keeps its soldier on. A new actor being placed goes where the pointer is on the
  // ground, and a click puts it down.
  void DrawActorsInPicture();
  void PickActor(int item_id, bool toggle);
  // Where the actor stands for the editor: its mark when it has one, else where its soldier is.
  bool ActorFeet(const Item& item, float out[3]) const;
  // Whether the film has the actor on its mark at the playhead: no walk, ride or performance has taken it off.
  bool OnItsMark(const Item& item) const;
  // marks_ui.cpp: what the picture on the screen shows of the film (Host::FilmInPicture), read once for a frame's marks.
  void ReadPicture();
  // Where the actor stands in that picture, or on his mark in the film while the pointer has him. `taken`: the host
  // has him somewhere; `faces`: `heading` is known.
  struct PictureStand {
    bool there = false, taken = false, faces = false;
    float place[3] = {0, 0, 0};
    float heading = 0;
    float tilt[2] = {0, 0};   // a prop's, degrees
  };
  PictureStand StandInPicture(const Item& item);
  // The same for a vehicle on its mark and for a prop. `held`: the pointer has it.
  PictureStand ThingInPicture(const Item& item, bool held);
  // Whether the pointer has the thing, or let go of it where the picture does not show it yet: it is drawn at its `mark` in
  // the film then, not where it `stands` in the picture.
  bool InHand(const Item& item, bool held, const PictureStand& stands, const PictureStand& mark);
  void HaveInHand(const Item& item);
  // Lays a mark on the ground under it, as far as that is known; `key`: the thing's (MarkGround).
  // `own`: a line down through it meets the thing itself (MarkGround::Under).
  GroundThere LayOnGround(int key, GroundMark* mark, bool own = false);
  // How big the film's shown vehicles are, and which of them stand inside another on their marks: made anew when the
  // film changes, not for every pair in every frame.
  struct VehicleGround {
    uint64_t serial = 0, revision = 0;
    int shot = -1;
    double read = -1;
    std::map<int, VehicleSize> sizes;
    std::set<int> inside;
  };
  const VehicleGround& GroundsOfVehicles();
  // The marks on the ground (core/ground_marks.h): laid down by whatever is in the picture between BeginMarks and
  // DrawMarks, and drawn on the picture under everything that was drawn in between.
  void BeginMarks(ImDrawList* list);
  GroundMark* LayMark(int item, GroundMark mark, MarkState state);
  void DrawMarks(ImDrawList* list);
  void CarryMarks();
  void PutMarkMesh(ImDrawList* list, ImVec2 from);   // mark_mesh_
  // What does not stand on the ground: the same line around a point of the picture, and a dot with the same shade.
  void RoundMark(ImDrawList* list, ImVec2 at, float radius, MarkState state, bool red = false);
  void MarkDot(ImDrawList* list, ImVec2 at, float radius, ImU32 colour);
  // Somebody who is not there yet, standing at `feet`.
  void DrawFigure(ImDrawList* list, const CameraView& view, float aspect, const float feet[3]);
  // The name of the thing `item`, its middle and its foot at `over`.
  Rect NameChip(ImDrawList* list, int item, ImVec2 over, const std::string& name);
  // Gives the actor a mark there (one undo step, or part of the gesture's).
  void MarkActor(int item_id, const float position[3], const char* label, const char* gesture = "");
  // Sets an actor's facing (degrees, Item::heading), which the host then keeps.
  void FaceActor(int item_id, float degrees, const char* label, const char* gesture = "");
  void DrawFacing(const Item& item, const std::string& name);
  // The heading an actor is drawn and kept with: its facing once set, else its soldier's. Radians.
  bool ActorHeading(const Item& item, float* out) const;
  // still_dialog.cpp: File > Export still, a small window of its own (core/still_settings.h).
  void OpenStillDialog();
  void DrawStillDialog();
  // `window`: "still" or "video", whose boxes (Box) it names after it.
  void WhoField(const char* window, std::vector<int>* who);
  void DepthEndField(LayerChoice* layers);
  bool OverlaysToExport() const;
  std::vector<Choice> LayerCells(const Choice (&all)[std::size(kLayers)], bool overlays, std::string* tip) const;
  void ForgetWhoOfAnotherFilm();
  void StartStill();                   // as the window's choices (settings_.still) say
  void PutDownForAnExport();
  void DrawVideoProgress();            // over the workspace while a video is written
  void DrawStillProgress();            // and while a still is taken, once that takes a moment
  bool ProgressCard(const char* id, const char* title, const std::string& line, float share, const char* end = "Cancel");   // true: Cancel
  // export_dialog.cpp: File > Export video, a small window of its own (core/export_settings.h).
  void OpenExportDialog();
  void TogglePhoneTake();
  PhoneTake phone_take_;
  bool export_phone_range_ = false;    // of a phone take the take is exported, whatever range the settings have
  bool range_sliding_ = false;         // From or To of the window is dragged: one step of undo
  void DrawExportDialog();
  void StartExport();                  // as the window's choices (settings_.video) say
  // The render queue (render_queue_ui.cpp).
  ExportSettings ExportAsked() const;
  int QueueWaiting() const;
  void OpenRenderQueue();
  void AddToQueue();
  void RunQueue();
  void DrawRenderQueue();
  // scene_hover.cpp: the pointer is over a scene of a list, in that row of that window.
  void HoverScene(const std::string& name, const std::string& film, const std::string& film_else, const Rect& row, const Rect& panel);
  void DrawScenePreview();
  void DrawQueueRow(const RenderJob& job, const RenderJob* first, int place, ImVec2 min, float width, float height);
  void DrawQueueJoin(const RenderJob& job, ImVec2 min, float width);
  void DrawOneVideo(const RenderQueue& queue, const Rect& row);
  bool DrawQueueProgress();
  ExportSource ExportSourceNow() const;
  uint64_t video_serial_ = 0;          // the last video whose outcome has been shown
  void SyncWorkspaceLoop();
  void RememberRange(std::string_view gesture = {});
  int marker_frame_ = -1;
  char marker_name_[96] = {};
  // The film cut to frames `first` to `last` (core/trim.h), one undo step: Trim film start/end to the playhead, Trim
  // film to work area.
  void TrimFilm(int first, int last);
  void SetWorkspaceIn(int frame);
  void SetWorkspaceOut(int frame);
  void ClearWorkspace();
  int workspace_drag_ = 0;             // 0 none, 1 left (In), 2 right (Out), 3 whole bar slide
  int workspace_drag_grab_ = 0;        // frame where bar slide started
  int workspace_drag_in_ = 0;          // initial In frame when drag began
  int workspace_drag_out_ = 0;         // initial Out frame when drag began

  // An actor's performances on the timeline (core/performance.h): a cue put there is a clip of the actor's
  // track, played when the film's time reaches it. A clip is picked by a click, moved by a drag,
  // made longer or shorter by its right edge, and removed with Delete.
  void AddClip(int item_id, const StageCue& cue, int start = -1);   // at the playhead with -1
  void RemovePickedClip();
  int clip_item_ = 0;                  // the actor whose clip is picked; 0 none
  int clip_index_ = -1;
  bool clip_focus_ = false;            // the last click picked a clip: Delete removes it
  int clip_drag_ = 0;                  // 0 none, 1 the clip is moved, 2 its end is
  float stretch_span_ = 0;  // Source frames at the beginning of a Shift-drag.
  int clip_grab_ = 0;                  // frames from the clip's start to where it was grabbed
  BarDrag<Clip> clip_held_;            // the actor's clips as they were then
  int snap_line_ = -1;                 // the frame a dragged clip or walk snapped to (-1: none)
  // clip_timing.cpp: how the picked clip is performed: its speed, its direction, where in its cue it begins
  // and a freeze frame, on the Actor page.
  void DrawClipTiming(int item_id, const std::string& name);
  // Stores clip `index` of the actor as `clip`, in the edit `label`, part of `gesture`'s step when it
  // has one.
  void StoreClip(int item_id, int index, const Clip& clip, const char* label, const char* gesture);
  // How long a cue plays once through, in 60ths: a level cue's as the stage says, an animation clip's
  // as the browser's list does; 0 when not known.
  int CueSixtiethsOf(const std::string& label);
  // What CueSixtiethsOf found, by label, and the ImGui time it asked (a length not known is asked
  // again a while later, never at every frame).
  std::map<std::string, std::pair<int, double>> cue_sixtieths_;
  bool clip_shaping_ = false;          // a slider of the picked clip is held: one undo step for the drag
  ClipTimingBoxes clip_boxes_;
  Rect field_box_;                     // the control of the last SliderField or ToggleField drawn
  Rect record_take_at_;                // the Actor page's Record path button, last frame
  Rect perform_at_;                    // its Perform section's title row, and its list of cues
  Rect rig_mode_at_;                   // the Camera page's Actor section (rig_mode_well and the rest)
  Rect rig_actor_at_;
  Rect rig_list_at_;
  Rect cues_at_;
  // Record mode for the actor `item_id`: the take is his (Host::RecordTake). Says why not when the
  // host cannot record.
  void StartActorTake(int item_id);
  // Every Record goes through here (record_question.cpp): `actor` 0 for the person's own recording, else the actor
  // whose take it is. Asks Hide or Show director first unless Settings remembers the answer.
  void AskToRecord(int actor);
  void Record(int actor, bool show_director);
  void DrawRecordQuestion();
  void AnswerRecordQuestion(bool show_director);
  std::string EndTakeText() const;     // "F2 ends the recording."
  // The take that came back, over the picture: Keep or Discard (record_question.cpp).
  float DrawTakeQuestion(ImDrawList* list, float y);
  void AnswerTake(bool keep);
  // While a take is recorded with the editor shown: its timer over the monitor, and a red edge round it.
  void DrawRecordingInPicture(ImDrawList* list);
  // The first frame of a take with the editor shown: a tool half used, a menu or a drag is let go of, as Esc
  // would, since the editor is given no pointer until the take ends.
  void LetGoForATake();
  // The actor the Actor page shows: the one chosen, else the film's first; 0 for none.
  int ShownActor() const;

  // walk_tool.cpp: an actor's walks (core/walk.h). As in a strategy game: with the tool on, each click on the ground
  // adds
  // a point to his walk, drawn on the floor as a line with dots; Esc, Enter or a right click ends it.
  // A point is dragged along the ground and removed with Delete; Walk or Run is chosen in a small
  // pop-up in the picture's corner. Each walk is a bar on his timeline track, as long as its path and
  // gait make it (core/walk_plan.h), moved by a drag.
  void StartWalkTool(int item_id);
  void ExtendWalk(int item_id, int walk_index);
  void EndWalkTool();
  // Draws every actor's walks on the ground, the picked ones' lit.
  std::vector<WalkPoint> OnTheGround(const std::vector<WalkPoint>& path, bool* all_known = nullptr);
  void DrawWalksInPicture(ImDrawList* list, const CameraView& view, float aspect);
  // fits_ui.cpp: around the one
  // picked actor, standing, an arrow on the ground to each wall, car, railing, table, ledge or curb within reach,
  // and a chip there with how many scenes fit it. The chip opens their list; one chosen moves and turns the actor
  // against the thing and puts the scene on its track at the playhead, in one undo step.
  void DrawFitsInPicture(ImDrawList* list, const CameraView& view, float aspect, const Item& actor, const float feet[3]);
  void DrawFitsList();
  // A limb of that actor that goes through something (Host::LimbsIn): a chip by the name, `name_min` to `name_max`, says
  // which, with a button that puts it right and a cross that puts the chip away for this actor.
  void DrawLimbNotice(ImDrawList* list, const Item& actor, ImVec2 name_min, ImVec2 name_max);
  void FitShownActor();   // the action: the actor shown onto what it sits or leans on
  void FitScene(int item_id, const Surround& thing, const float feet[3], const std::string& path);
  // The spots of the film's vehicle at `thing` that an actor leans on (core/car_perch.h), the nearest first.
  struct LeanSpot {
    int vehicle = 0;
    std::string key;
    float distance = 0;
  };
  std::vector<LeanSpot> LeanSpotsAt(const Surround& thing) const;
  // The scenes that fit a thing of `kinds` (core/surroundings.h KindsOf), best first, from every scene the host has.
  const std::vector<std::string>& ScenesFitting(const Surround& thing);
  // The picture's input for walks: a point added, picked or dragged. True when it took the click.
  bool WalkInput(ImDrawList* list, const CameraView& view, float aspect, float u, float v, bool hovered, bool flying);
  // The point of a walk at (u, v) of the picture that a click picks (a picked actor's walks, or the walk
  // tool's actor's), with the actor it is of (director_ui.cpp). The one place that decides it: WalkInput
  // picks with it, and the vehicles under such a point leave it the click.
  bool WalkPointUnder(const CameraView& view, float aspect, float u, float v, int* item_id = nullptr,
                      WalkPick* pick = nullptr) const;
  // The walk tool's pop-up in the picture's corner (Walk, Run, Done): before the picture's input, so
  // its buttons are under the pointer rather than the picture.
  void DrawWalkTool(ImDrawList* list);
  void DrawWalkSection(int item_id, const std::string& name);   // the Actor page
  bool DrawMovementSwitch(const Item& actor, const BodyUse& use, bool seated);
  // The timeline: the walks of `item` as bars in its lane (x of a frame: lane_x + lane_w * frame /
  // span). WalkBarInput comes before the clips' input; true while a bar has the lane's drag.
  bool WalkBarInput(const Item& item, bool clip_under, float lane_x, float lane_w, float span, bool hovered,
                    bool activated, bool active, bool deactivated);
  void DrawWalkBars(ImDrawList* rows, const Item& item, float top, float row, float lane_x, float lane_w, float span,
                    bool hovered, bool gait_row_open);
  void RemovePickedWalk();
  // Puts an actor's walks in order (SettleWalks), makes the shot long enough for them, and stores
  // them in the edit `label`, part of `gesture`'s step when it has one.
  // Not `grows`: the shot stays as long as it is, for a bar that is dragged (GrowTo once it is let go).
  void StoreWalks(int item_id, std::vector<Walk> walks, const char* label, const char* gesture, bool grows = true);
  // Where an actor's walks go on after it got out of a vehicle, or after a performance took it somewhere.
  WalkRestart RestartOfActor(const Item& item) const;
  // When and from where each of the actor's walks goes, as its plan has them (core/performance_carry.h BlocksByPlan).
  std::vector<WalkBlock> BlocksOfActor(const Item& item) const;
  PlanFor ActorPlansNow() const;
  // The walk being drawn, found again among his walks when the film changed under the tool (an undo,
  // a redo, a command): -1 when it is gone, and the next click starts a new one. Called before
  // anything reads walk_drawn_ (2026-12-08: Ctrl+Z while drawing read past the end of his walks).
  void FollowDrawnWalk();
  int walk_actor_ = 0;                 // the actor the tool draws a walk for; 0: the tool is off
  bool fit_arrows_ = true;             // fits_ui.cpp: the arrows to what a picked actor's scenes can use (View)
  std::vector<std::string> scene_paths_;   // every scene the host has, for the arrows' lists
  double scene_paths_at_ = -1;
  std::map<int, std::vector<std::string>> scenes_fitting_;   // by KindsOf and TopToRestOn, made from scene_paths_
  int fits_item_ = 0;                  // the actor whose list of scenes is open
  Surround fits_thing_;                // the thing it is for
  float fits_feet_[3] = {};            // where the actor stood when it was opened
  ImVec2 fits_at_;                     // the list's top left
  std::set<int> limbs_away_;           // the actors whose limbs the picture says nothing of, in the film limbs_film_
  uint64_t limbs_film_ = 0;
  int walk_drawn_ = -1;                // the walk it draws, once its first point is down
  Walk drawn_walk_;                    // that walk as the tool last saw it
  uint64_t walk_revision_ = 0;         // the film's revision when the tool last wrote it
  Gait walk_gait_ = Gait::Walk;        // what the walk drawn does
  int walk_item_ = 0;                  // the walk picked: its actor, the walk, and a point of it (-1 none)
  int walk_index_ = -1;
  int walk_point_ = -1;
  bool walk_focus_ = false;            // the last click picked a walk or a point of one: Delete removes it
  // The actors' tracks opened by the arrow on their name: a row under each for its walks' gait keys (walk_tool.cpp).
  std::set<int> open_tracks_;
  int monitor_path_ = 0;
  int previous_lens_ = 0;
  int seek_preview_ = -1;
  bool manual_view_ = false;
  int previous_frame_ = -1;
  bool camera_monitor_ = false;
  bool focus_monitor_ = false;
  void DrawCameraMonitor();
  // camera_moves_ui.cpp: two metres in or out along the lens on a camera of its own, at once.
  void QuickMove(bool out);
  // And the window of the ready-made moves. The move is in the film while the window is open (`step`).
  struct MovePanel {
    bool open = false;
    bool focus = false;
    bool asked = false;        // OpenMovePanel: it opens in the next frame, with `asked_kind`
    int asked_kind = -1;
    ReadyMove move;
    float amounts[kReadyMoveKinds] = {};   // the last amount chosen of each kind; 0: its usual one
    float seconds = 3.0f;      // the last length chosen
    int subject = 0;           // the actor or vehicle it is about; 0 none
    bool moves = false;        // who moves meanwhile
    std::vector<DropdownOption> subjects;   // those that have a place in the film at `first`; empty: not looked for yet
    int first = 0, length = 0; // frames
    int offered = 0, into = 0; // the camera in use, when it takes the keys; and whether it is to
    CameraView start;          // the view the move begins on
    // The film: whose document, its newest step before the window opened, the move's own step (0: no move can be
    // made), and the camera it is in.
    uint64_t document = 0, before = 0, step = 0;
    int camera = 0;
    float made = 0;
    std::string error;         // why there is no move
    int playhead = 0;          // the view before: the playhead, whether it was the film's camera's, and for what
    bool through = false, for_player_view = false;
  };
  MovePanel move_panel_;
  void StartMovePanel(int kind);
  void ChooseMoveKind(ReadyMoveKind kind);
  void ShowMove();
  void TakeMoveOut();
  void PutMoveViewBack();
  void EndMovePanel(bool apply);
  void FollowMovePanel();
  void DrawMovePanel();
  void ExportMotion(bool blender);
  char look_filter_[80] = {};
  void DrawMultiView();
  bool multi_view_ = false, focus_multi_ = false;
  int multi_page_ = 0;
  int survey_return_ = 0, survey_frame_ = -1, survey_wait_ = 0;
  uint64_t survey_serial_ = 0, survey_revision_ = 0;
  int survey_shot_ = -1;
  std::vector<int> survey_;
  int gait_key_item_ = 0;              // the gait key picked on such a row: its actor, walk and frame in it
  int gait_key_walk_ = -1;
  int gait_key_at_ = 0;
  bool gait_key_focus_ = false;        // the last click picked it: Delete removes it
  bool gait_key_dragging_ = false;
  void GaitKeyRow(ImDrawList* rows, const Item& item, float left, float header, float width, float row, float lane_x,
                  float lane_w, float span);
  void RemovePickedGaitKey();
  bool walk_dragging_ = false;         // a point of the picked walk follows the pointer
  bool walk_shaping_ = false;          // a walk's Curve or Pace slider is held: one undo step for the drag
  int walk_bar_item_ = 0;              // the actor whose walk bar is dragged on the timeline
  int walk_bar_grab_ = 0;              // frames from its start to where it was grabbed
  int walk_bar_end_ = 0;               // the end of a take's bar that is dragged: -1 its first, 1 its last, 0 all of it
  int walk_bar_cut_ = -1;              // the frame that end is held at, -1 before it moved
  BarDrag<Walk> walk_held_;            // the actor's walks as they were then
  // Cached walk polylines per actor (walk_tool.cpp), rebuilt only when the film or the actor's walk starts change.
  struct CachedWalkPath {
    WalkPoint from{};
    float from_heading = 0;
    std::vector<WalkPoint> path;
    std::vector<WalkPoint> grounded;
    double grounded_at = -1.0;
    bool grounded_complete = false;
  };
  std::unordered_map<int, std::vector<CachedWalkPath>> walk_path_cache_;
  uint64_t walk_path_doc_ = 0;
  uint64_t walk_path_rev_ = 0;
  int walk_path_shot_ = -1;
  int walk_path_fps_ = 0;

  // drive_tool.cpp: a vehicle's drives (core/drive.h). Draw a drive (a flight for the air's) on the Vehicle page:
  // each click on the ground is a point of a new drive from the playhead, a flight's that far over the
  // ground (the chip's - and + and the wheel change how far); Enter, a double click or a right click
  // ends it, Esc gives it up, Backspace takes the last point back. A point is dragged along the ground
  // and removed with Delete. Each drive is a bar in its vehicle's lane on the timeline: dragged to move
  // it, its end dragged for its speed. The vehicle is drawn where its track has it (core/drive_plan.h).
  void StartDriveTool(int item_id);
  void ExtendDrive(int item_id, int drive_index);
  // keep: the drive drawn so far stays; else it is given up whole (Esc).
  void EndDriveTool(bool keep);
  void DrawDrivesInPicture(ImDrawList* list, const CameraView& view, float aspect);
  // The picture's input for drives: a point added, picked or dragged. True when it took the click.
  bool DriveInput(ImDrawList* list, const CameraView& view, float aspect, float u, float v, bool hovered, bool flying);
  // The point of a drive at (u, v) of the picture that a click picks (the drives of the vehicle shown,
  // of the tool's and of the one picked; a flight's at its height or at its shadow), with its vehicle,
  // drive and point. The one place that decides it: DriveInput picks with it, and the vehicles under
  // such a point leave it the click.
  bool DrivePointUnder(const CameraView& view, float aspect, float u, float v, int* item_id = nullptr, int* drive = nullptr,
                       int* point = nullptr) const;
  // The ground under a point of a vehicle's drive (the host's, else the vehicle's mark's height).
  float GroundUnderDrivePoint(const Item& item, const WalkPoint& point) const;
  // The tool's pop-up in the picture's corner (a flight's height, Done): before the picture's input.
  void DrawDriveTool(ImDrawList* list);
  void DrawPerformance(const Item& vehicle);
  void DrawDriveSection(int item_id);   // the Vehicle page
  void DrawSwitchSection(const Item& item, const FilmVehicleNow& now);   // its Lights and doors
  // Its Customise (vehicle_shop_ui.cpp): the game's mod shop for it, group by group, a box a slot.
  void DrawCustomiseSection(const Item& item, const FilmVehicleNow& now);
  void DrawShopSlot(const Item& item, const ShopSlot& slot);
  void DrawShopList(const Item& item, const ShopSlot& slot, ImVec2 box_min, ImVec2 box_max);
  void ChooseShopPart(const Item& item, const ShopSlot& slot, uint32_t part, const char* gesture);
  // Each explosion is a point on its vehicle's lane.
  void DrawCueSection(int item_id);
  void DrawCueMarks(ImDrawList* rows, const Item& item, float top, float row, float lane_x, float lane_w, float span, bool hovered);
  // A cue's burst on the lane dragged to move it (snapping as drives and clips do, Alt held: where the pointer
  // says). True while one of this vehicle's has the lane's drag.
  bool CueMarkInput(const Item& item, float lane_x, float lane_w, float span, bool hovered, bool activated, bool active,
                    bool deactivated);
  void RemovePickedCue();
  int cue_item_ = 0;                   // the vehicle whose explosion marker is picked
  int cue_index_ = -1;                 // and which cue of it is picked
  bool cue_focus_ = false;             // Delete removes the picked explosion cue
  int cue_drag_item_ = 0;              // the vehicle whose explosion is dragged on the timeline
  int cue_drag_frame_ = 0;             // and the frame it is at now
  int cue_drag_grab_ = 0;              // offset from the centre of the marker in frames
  bool cue_dragged_ = false;           // a click seeks on release, a drag leaves the playhead alone
  // The timeline: the drives of `item` as bars in its lane (x of a frame: lane_x + lane_w * frame /
  // span). True while a bar has the lane's drag.
  bool DriveBarInput(const Item& item, float lane_x, float lane_w, float span, bool hovered, bool activated, bool active,
                     bool deactivated);
  void DrawDriveBars(ImDrawList* rows, const Item& item, float top, float row, float lane_x, float lane_w, float span,
                     bool hovered);
  void RemovePickedDrive();
  // Puts a vehicle's drives in order (SettleDrives), makes the shot long enough for them, and stores
  // them: in one undo step `gesture` makes, or one of its own when it is empty.
  void StoreDrives(int item_id, std::vector<Drive> drives, const char* label, const char* gesture, bool grows = true);
  // A bar that was dragged is let go: the shot is long enough for all it pushed along. Made longer under the pointer, the timeline
  // went on growing without end.
  void GrowTo(int end, const char* label, const char* gesture);
  // The drive being drawn, found again among the vehicle's when the film changed under the tool (an
  // undo, a drag of its bar), as FollowDrawnWalk does for walks.
  void FollowDrawnDrive();
  // Every point of a vehicle's drives moved by `by`: those on the ground onto the floor under where they
  // go, the others as much higher or lower as `by` says. `from`: the drives before the move.
  std::vector<Drive> DrivesMovedBy(const Item& item, const std::vector<Drive>& from, const float by[3]) const;
  int drive_vehicle_ = 0;              // the vehicle the tool draws a drive for; 0: the tool is off
  int drive_drawn_ = -1;               // the drive it draws, once its first point is down
  bool drive_extending_ = false;       // extending an existing drive: Esc undoes only added points
  Drive drawn_drive_;                  // that drive as the tool last saw it
  uint64_t drive_revision_ = 0;        // the film's revision when the tool last wrote it
  float drive_height_ = 30.0f;         // a flight's new points are this far over the ground
  SeenFilm seen_film_;
  struct Held {
    double at = 0;                     // when the pointer had it last
    float from[3] = {0, 0, 0};         // where the film had it then as its mark was laid
  };
  std::map<int, Held> in_hand_;        // what the pointer has or just let go of
  MarkGround mark_ground_;
  MarksFrame marks_;
  MarkMesh mark_mesh_;
  ImDrawListSplitter marks_split_;     // the marks, and what goes over them
  int mark_under_ = 0;                 // whose a click would take
  VehicleGround vehicle_ground_;
  struct ChipPlace {
    ImVec2 at, whole;                  // where it belongs, and the whole points nearest to that
    float still = 0;                   // seconds it has not moved
    double drawn = -1;
  };
  std::map<int, ChipPlace> name_chips_;
  // The ground under what is drawn in the picture (a walk's line, a flight's shadow), by its place and what it is: as last
  // told, asked again every `anew` seconds while the film stands. The drawing never waits for it (Host::GroundSoon);
  // picking, dragging and baking still ask the ground themselves.
  struct DrawnGround {
    float height = 0;
    bool known = false;
    double told = 0, used = 0;   // ImGui's seconds
  };
  std::map<std::array<float, 4>, DrawnGround> drawn_ground_;
  double drawn_ground_swept_ = 0;
  float GroundDrawn(const std::array<float, 4>& key, const float from[3], const float to[3], float otherwise,
                    double anew = 2.0, bool* known_out = nullptr);
  // Cached drive spline polylines indexed by vehicle item ID, rebuilt only when the film changes.
  struct CachedDriveCurve {
    int item = 0;
    size_t drive_index = 0;
    int start = 0;
    int frames = 0;
    WalkPoint from{};
    std::vector<WalkPoint> path;
  };
  std::unordered_map<int, std::vector<CachedDriveCurve>> drive_curve_cache_;
  uint64_t drive_curve_doc_ = 0;
  uint64_t drive_curve_rev_ = 0;
  int drive_curve_shot_ = -1;
  int drive_curve_fps_ = 0;
  KeptDriveBlocks kept_drive_blocks_;   // of the drives' bars and the Inspector, which ask several times a picture
  int drive_item_ = 0;                 // the drive picked: its vehicle, the drive, and a point of it (-1 none)
  int drive_index_ = -1;
  int drive_point_ = -1;
  bool drive_focus_ = false;           // the last click picked a drive or a point of one: Delete removes it
  bool drive_dragging_ = false;        // a point of the picked drive follows the pointer
  float drive_drag_over_ = 0;          // how far over the ground the dragged point of a flight is
  bool drive_drag_height_ = false;     // Shift+drag on a flight point adjusts altitude smoothly in 3D
  float drive_drag_start_y_ = 0;
  float drive_drag_start_h_ = 0;
  bool drive_shaping_ = false;         // a drive's slider is held: one undo step for the drag
  int drive_bar_item_ = 0;             // the vehicle whose drive bar is dragged on the timeline
  int drive_bar_grab_ = 0;             // frames from its start to where it was grabbed
  BarDrag<Drive> drive_held_;          // the vehicle's drives as they were then
  bool drive_bar_end_ = false;         // its end is dragged (its speed), not the whole bar
  std::vector<Drive> vehicle_drag_drives_;   // a vehicle's drives when a drag in the picture took it
  bool vehicle_drag_aloft_ = false;    // that drag took it up in the air on its flight: it moves at that height

  // catalog.cpp: the catalog, "Select your actor". The kinds of soldier as cards with their
  // portraits, the one chosen standing in the booth in the middle, what is known of him beside
  // it; Select goes on to placing him, Back gives up.
  void OpenCatalog();
  void CloseCatalog();
  void ChooseInCatalog(int index);
  void SelectFromCatalog();
  void DrawCatalog();
  void DrawCatalogList(bool first);
  // Starred people in Select your actor (core/stars.h): first in its list, the city's soldiers by default.
  bool CastStarred(const SoldierKind& kind) const;
  void ToggleCastStar(int index);
  // places_ui.cpp: Go to a place, opened from the World page.
  void OpenPlaces();
  void ClosePlaces();
  void DrawPlaces();
  void DrawGoToPlace();
  void WatchTravel();
  void GoToChosenPlace();
  bool PlaceStarred(const Place& place) const;
  void TogglePlaceStar(int index);
  std::vector<Place> places_;          // the host's, read when it first opens
  bool places_open_ = false;
  float places_age_ = 0;               // seconds since it opened
  char places_filter_[64] = {};        // what was typed into its search
  std::vector<int> places_rows_;       // of places_: the ones the search leaves, presets and starred first
  size_t places_cached_count_ = ~0ull;
  std::string places_cached_filter_;
  std::vector<std::string> places_cached_stars_;
  int places_index_ = -1;              // of places_: the one chosen
  int places_in_view_ = -1;            // the one last brought into view
  Rect places_rect_;                   // where it stood in the last frame; empty while closed
  Rect places_button_;                 // the World page's Go to a place, as drawn in the last frame
  uint64_t travel_seen_ = ~0ull;       // the trips ended when the editor last looked (~0: not looked yet)
  bool catalog_open_ = false;
  int catalog_index_ = 0;              // of kinds_: the card chosen
  float catalog_age_ = 0;              // seconds since it opened
  double catalog_wanted_until_ = -1;   // ImGui time until which it opens by itself once the soldiers are read
  // lights_ui.cpp: the film's lights (core/light_track.h).
  void StartPickingLight();
  void OpenLightPicker();
  void CloseLightPicker();
  void DrawLightPicker();
  bool light_picker_open_ = false;
  int light_picker_age_ = 0;
  // One of the film's own (Host::MakesLights), in front of the camera.
  void AddOwnLight(LightPreset preset);
  bool LightColourField(const char* label, uint32_t* rgb);
  // light_preset_ui.cpp: the rows a light of the film's own has in the game's photo mode, by its names and in its order;
  // the list of the six presets, in the menu a new light is chosen from and at the Preset row.
  void DrawLightRows(const Item& item);
  void LightPresetRow(const Item& item);
  void ChooseLightPreset(const Item& item, LightPreset preset);
  bool LightPresetList(LightPreset current, LightPreset* out);
  bool LightPresetPopup(const char* id, ImVec2 at, bool above, LightPreset current, LightPreset* out);
  void LightMenu(const char* id, ImVec2 at);
  bool HueField(const char* label, float* hue);
  void ShowLightAtPlayhead(const Item& item, bool on);
  // A value set by its row, as `to` has it: a key at the playhead where the light has keys of it, its own value where it
  // has none. And the diamond before the row.
  void StoreLight(const Item& item, LightValue which, const Item& to, const char* gesture);
  void LightKeyMark(const Item& item, LightValue which, const std::string& box);
  void DrawCameraLightSection();   // lights_ui.cpp: the light that moves with the lens
  // light_flight_ui.cpp: the shown light flown with the camera's controls, and back: at its key, by the page's switch, and
  // whenever it cannot be any more (gone, another page, a film opened or playing, an export).
  void LightActions(const std::function<void(const char*, const char*, const char*, std::function<void()>)>& add);
  const Item* OwnLightShown() const;
  std::string LightFlightRefused() const;   // why not now; empty: it can be
  void SwitchLightOrCamera();
  void EndLightFlight();
  void KeepLightFlight();
  std::string LightFlightHint() const;
  void DrawLightFlightChip(ImDrawList* list);
  void DrawLightControls(const Item& item);
  void SnapLightToCamera();
  void RestoreLight();
  void DrawLightButtons(const Item& item);
  int flown_light_ = 0;
  uint64_t flown_film_ = 0;
  // The film's own lights in the picture while the Light page shows: a click on a marker shows that
  // light, a drag moves it, as far in front of the camera as it was (core/own_light.h DragLight).
  bool OwnLightsInPicture(ImDrawList* list, const CameraView& view, float aspect, bool hovered, bool flying);
  void ToggleLightTurning();
  void EndLightFollowing(bool keep);
  void DrawLightList(ImDrawList* list, float width);
  void DrawLightPage();
  // light_shape_ui.cpp: what the editor has beyond the photo mode's rows: whom a light goes with, where it points, and more.
  void DrawLightShape(const Item& item);
  PlanSource LightPlans() const;
  LightAim LightAimOf(const Item& light) const;      // at the moment the film's people are at
  SubjectAt GoesWithAt(const Item& light) const;     // where the one it goes with is then
  // Markers over the level's lights while picking, and over the film's light shown on its page. True
  // when the click was taken (picking).
  bool LightsInPicture(ImDrawList* list, const CameraView& view, float aspect, bool hovered, bool flying);
  // pose_ui.cpp: the shown actor's joints as dots, to take hold of. True when the pointer is theirs.
  bool PoseInPicture(ImDrawList* list, const CameraView& view, float aspect, bool hovered, bool flying);
  bool pose_dots_ = false;               // the Pose section's switch: the joints show in the picture
  int pose_joint_ = 0;                   // the joint its values turn (core/pose_track.h PoseJoints)
  std::vector<JointTurn> copied_pose_;
  int pose_drag_ = -1;                   // the joint the pointer holds, and the body and pose as they were then
  int pose_drag_actor_ = 0;
  PosedBody pose_drag_body_;
  std::vector<PoseTrack> pose_drag_pose_;
  ImVec2 pose_drag_from_;
  float pose_drag_du_ = 0;
  float pose_drag_dv_ = 0;
  bool pose_drag_moved_ = false;         // a click alone only chooses the joint
  void KeyShownLight(bool on);           // at the playhead
  void RemoveLight(int item_id);
  int ShownLight() const;                // the light the Light page shows: the chosen one, else the first; 0 none
  bool lights_open_ = true;              // the outliner lists them
  int light_ = 0;                        // the light the Light page shows
  int light_drag_ = 0;                   // the film's own light the pointer holds in the picture
  float light_drag_du_ = 0;              // where it was taken hold of, from its marker's middle, of the picture
  float light_drag_dv_ = 0;
  bool light_drag_moved_ = false;
  int light_following_ = 0;              // the film's own light turned with R + mouse
  float light_follow_x_ = 0;
  float light_follow_y_ = 0;
  float light_follow_yaw_ = 0;
  float light_follow_pitch_ = 0;
  float light_follow_roll_ = 0;
  bool light_follow_moved_ = false;
  bool light_sliding_ = false;           // a slider of the Light page is dragged: one step of undo
  bool shake_sliding_ = false;           // a slider of the camera's Handheld section is dragged: one step of undo
  bool look_sliding_ = false;            // a keyed value's slider is dragged: its key is one step of undo
  // graph_ui.cpp: the timeline zoomed (the frames shown; both 0: all of them) and its graph.
  double time_from_ = 0, time_to_ = 0;
  double time_head_ = 0;                 // where the playhead was a frame ago
  double time_grab_ = -1, time_bar_grab_ = 0;
  uint64_t time_serial_ = 0;             // the document and shot it is about
  int time_shot_ = 0;
  bool graph_open_ = false;
  bool graph_fresh_ = false;             // just opened: fitted to its keys when it is drawn
  bool graph_chosen_ = false;
  GraphTrack graph_track_;               // the value whose curve is shown
  std::vector<int> graph_picks_;         // the frames of its picked keys
  bool graph_focus_ = false;             // the last click was in it: Delete removes the picked keys
  double graph_low_ = 0, graph_high_ = 0;   // the values at the plot's foot and roof
  enum class GraphDrag { None, Idle, Key, In, Out, Sweep } graph_drag_ = GraphDrag::None;
  bool graph_moved_ = false, graph_joined_ = false;
  float graph_press_[2] = {0, 0}, graph_grab_[2] = {0, 0};
  int graph_key_ = 0, graph_shifted_ = 0;   // the key held, and how many frames the drag has moved it
  uint64_t graph_step_ = 0;                 // the undo step the drag makes
  int graph_seen_ = 0;                      // the picture (ImGui's count) it was last drawn in
  std::vector<GraphValueAt> graph_start_;   // the picked keys as they were when the drag began
  std::vector<ImVec2> graph_line_;
  struct GraphLineCache {
    uint64_t doc_serial = 0;
    uint64_t doc_rev = ~0ull;
    int shot_index = -1;
    int fps = 0;
    GraphTrack track{};
    float lane_x = 0, lane_w = 0, length = 0;
    float plot_x = 0, plot_right = 0;
    float roof = 0, floor = 0, pace = 0;
    double low = 0, high = 0;
    bool valid = false;
  };
  GraphLineCache graph_line_cache_;
  int look_key_channel_ = -1;            // the value key held on the timeline: its row (ValueKeyRow's slot) and its frame
  int look_key_frame_ = 0;
  bool look_key_dragging_ = false;

  // vehicles_ui.cpp: the film's vehicles (plugin/vehicles.h). The Vehicles' + opens a small picker
  // beside the outliner, a tab for each kind: the tab's models, the
  // chosen one's versions, and Place. The vehicle placed is in the film at once and goes where the
  // pointer is on the ground until a click (Esc gives up, as for a new actor). In the picture each
  // vehicle has a ring and a tick the way it faces: a drag moves it along the ground, or turns it
  // while R turns things. Its page has its kind, X Y Z, its heading, Visible and Remove.
  void OpenVehiclePicker();
  void CloseVehiclePicker();
  void DrawVehiclePicker();
  void PlaceVehicle(const VehicleKind& kind);   // from the picker: added, carried by the pointer
  void EndPlacingVehicle(bool keep);
  void DrawVehicleList(ImDrawList* list, float width);
  void DrawVehiclePage();
  // A prop under the pointer (PropUnder).
  struct PropPointed {
    int id = 0;          // 0: none
    float along = 0;     // metres along the line of sight
    bool large = false;  // taken in the picture on the Prop page only
  };
  // Rings at the film's vehicles, the one carried, and the drags that move and turn them. True when
  // it took the click (`over_actor`: an actor is under the pointer, and the click is his;
  // `over_walk_point`: a point of a walk is, and the click is the walk's, as it is anywhere while a walk
  // is drawn; `prop`: the prop under it, which has the click where it stands before the vehicle).
  bool VehiclesInPicture(ImDrawList* list, const CameraView& view, float aspect, float u, float v, bool hovered,
                         bool flying, bool over_actor, bool over_walk_point, const PropPointed& prop);
  void MoveVehicle(int item_id, const float position[3], const char* label, const char* gesture);
  void TurnVehicle(int item_id, float degrees, const char* label, const char* gesture);
  void RemoveVehicle(int item_id);
  int ShownVehicle() const;              // the vehicle the Vehicle page shows: the chosen one, else the first; 0 none
  bool vehicles_open_ = true;            // the outliner lists them
  bool vehicle_picker_open_ = false;
  // Customise (vehicle_shop_ui.cpp): the groups unfolded (a bit a LookGroup; Paint at first), the slot whose list is
  // open, what its search holds, and the colour Match a colour has.
  uint32_t shop_groups_open_ = 0u;
  uint32_t shop_slot_ = 0;
  std::string shop_search_;
  float shop_match_[3] = {0.8f, 0.1f, 0.1f};
  float vehicle_picker_age_ = 0;         // seconds since it opened
  Rect vehicle_picker_rect_;             // where it stood in the last frame; empty while closed
  Rect vehicle_models_rect_;             // its list of models in the last frame; empty while closed
  float vehicle_models_scroll_ = 0;      // and how far that list was scrolled
  // Each smoothly scrolling list's (SmoothScrolling): where it is shown, where the wheel sends it, what it
  // was set to last, and the frame it was last drawn in.
  struct SmoothScroll {
    float shown = 0;
    float target = 0;
    float set = 0;
    int frame = 0;
  };
  std::unordered_map<ImGuiID, SmoothScroll> smooth_scrolls_;
  std::map<int, Rect> vehicle_rows_;     // the outliner's vehicle rows in the last frame, by item
  int vehicle_tab_ = 0;                  // a VehicleGroup
  int vehicle_model_ = 0;                // of the tab's models
  int vehicle_version_ = 0;              // of the model's versions
  bool vehicle_scroll_to_ = false;       // the model just chosen is brought into view in the list, once
  // A game with many models (the city's hundreds) has a search in the picker: what is typed there, and
  // the models the picker lists (the tab's, or with something typed every model with it in its name).
  char vehicle_filter_[48] = {};
  std::string vehicle_filter_was_;
  // The game's category the tab's list is narrowed to ("Sports", "SUVs & Pickups"; empty: all of the tab's).
  std::string vehicle_category_;
  bool vehicle_categories_open_ = false;
  const std::vector<VehicleModel>& PickerModels() const;
  VehicleShelf vehicle_shelf_;               // the kinds as last read for the picker
  double vehicle_kinds_at_ = -1;
  size_t vehicle_kinds_count_ = 0;
  uint64_t vehicle_kinds_hash_ = 0;
  uint64_t vehicle_shelf_rev_ = 0;
  void SetVehicleKinds(std::vector<VehicleKind> kinds);
  // Cached vehicle picker grouping, layout metrics and filtered list (vehicles_ui.cpp).
  struct VehiclePickerCache {
    uint64_t layout_shelf_rev = ~0ull;
    size_t layout_kinds_size = 0;
    float layout_scale = -1.0f;
    const ImFont* layout_font = nullptr;
    float layout_font_size = -1.0f;
    size_t total_models = 0;
    int most_models = 0;
    int most_lines = 1;
    uint64_t cat_shelf_rev = ~0ull;
    size_t cat_kinds_size = 0;
    int cat_tab = -1;
    bool cat_wide = false;
    int tab_models = 0;
    std::vector<std::pair<std::string, int>> categories;
    uint64_t models_shelf_rev = ~0ull;
    size_t models_kinds_size = 0;
    int models_tab = -1;
    std::string models_category;
    std::string models_filter;
    std::vector<VehicleModel> models;
  };
  mutable VehiclePickerCache vehicle_picker_cache_;
  int vehicle_ = 0;                      // the vehicle the Vehicle page shows
  int placing_vehicle_ = 0;              // the vehicle carried by the pointer; 0 while none
  int vehicle_dragged_ = 0;              // the vehicle a drag in the picture moves or turns
  float vehicle_drag_origin_[3] = {};    // where on the ground the drag took it
  float vehicle_drag_from_[3] = {};      // and where it stood then
  float vehicle_drag_degrees_ = 0;       // and the way it faced
  float vehicle_drag_x_ = 0;
  bool vehicle_drag_moved_ = false;
  bool vehicle_focus_ = false;           // the last click took a vehicle: Delete removes it, R turns it
  // R with turn_follows_mouse, a vehicle taken last: it turns as the pointer goes sideways, no button
  // held, until R or a click keeps the turn (Esc puts it back), as actors do. It is the vehicle it began
  // on that turns, and the turn ends (kept) when that one is gone or another is shown.
  bool vehicle_following_ = false;
  int vehicle_follow_id_ = 0;            // the vehicle that turns
  float vehicle_follow_last_x_ = 0;
  void ToggleVehicleTurning();
  void EndVehicleFollowing(bool keep);

  // props_ui.cpp: the scene's props (core/scene_props.h), any object of the game. The Props' + opens a picker beside the
  // outliner: a search through the game's objects, or one of their categories; a model's name typed whole is offered too.
  // The prop placed is in the film at once and goes where the pointer is until a click, as a vehicle does. In the picture
  // each has a box: a drag moves it along the ground, or turns it while R turns things. A large one (a wall) is taken there
  // only while the Prop page shows, so that a click past an actor does not move the set.
  void OpenPropPicker(int swap = 0);     // `swap`: the prop that gets the model chosen; 0: a new one
  void ClosePropPicker();
  void DrawPropPicker();
  void FindPropsAgain();                 // the picker's rows for its search and category
  void PlaceProp(const std::string& model);
  void EndPlacingProp(bool keep);
  void DrawPropList(ImDrawList* list, float width);
  void DrawPropPage();
  void DrawPropScreen(const Item& item, const FilmPropNow& now);
  bool PropField(const char* id, const char* name, ImU32 colour, float* value, float step, const char* format, ImVec2 min,
                 float width, const char* tip, bool* done);
  // Marks the ground a prop covers, and how high the lit one hangs over it.
  void MarkProp(ImDrawList* list, const CameraView& view, int item, const PictureStand& stand, const float corners[8][3],
                bool lit);
  // The marks of the props, the one carried, and the drags that move and turn them. True when it took the click. `blocked`:
  // the pointer is somebody else's; they are only drawn. `pointed`: what PropUnder said.
  bool PropsInPicture(ImDrawList* list, const CameraView& view, float aspect, float u, float v, bool hovered, bool flying,
                      bool blocked, const PropPointed& pointed);
  // The prop under the pointer, the nearest to the camera of several.
  PropPointed PropUnder(const CameraView& view, float aspect, float u, float v);
  void MoveProp(int item_id, const float position[3], const char* label, const char* gesture);
  void TurnProp(int item_id, float degrees, const char* label, const char* gesture);
  void RemoveProp(int item_id);
  void DuplicateProp();
  void CopyProp();
  void PasteProp();
  bool PutPropOnTheGround(int item_id);
  void TogglePropTurning();
  void EndPropFollowing(bool keep);
  // How far a prop is over the ground under it, with the ground's height; false with none under it.
  bool PropOverGround(const float position[3], float* over) const;
  PropBox BoxOfProp(const Item& item) const;   // the host's, else a small one
  const Item* PropItem(int item_id) const;
  int ShownProp() const;                 // the prop the Prop page shows: the chosen one, else the first; 0 none
  void TakeProp(int item_id);            // it is the one Delete, R, Ctrl+C and Ctrl+D are about
  struct PropsUi {
    bool list_open = true;               // the outliner lists them
    int shown = 0;
    bool focus = false;                  // the last click took a prop
    std::map<int, Rect> rows;            // the outliner's rows in the last frame, by item
    // The picker.
    bool picker_open = false;
    int swap = 0;
    float picker_age = 0;
    Rect picker_rect;
    char search[72] = {};
    int category = 0;
    std::string found_for = "\n";        // what `found` was looked for
    std::vector<int> found;              // of the host's list; -1: the model named in the search itself
    int chosen = 0;                      // of `found`
    bool scroll_to = false;
    bool categories_open = false;
    // In the picture.
    int placing = 0;                     // the prop carried by the pointer; 0 while none
    int dragged = 0;
    float drag_origin[3] = {};           // where on the ground the drag took it, where it stood and the way it faced
    float drag_from[3] = {};
    float drag_degrees = 0;
    bool drag_floor = false;             // whether there was ground under it, and how far over it it was
    float drag_over = 0;
    bool drag_low = false;               // taken near its foot; else at `drag_height`, which the pointer keeps to
    float drag_height = 0;
    float drag_x = 0;
    bool moved = false;
    int following = 0;                   // the prop that turns with the pointer (R with turn_follows_mouse)
    float follow_last_x = 0;
    // Copied, to be pasted in this film or another.
    std::vector<Item> copied;
    bool copied_last = false;            // Ctrl+V puts it down, not an actor or a performance
    // The screen's video on the Prop page: its field, and the files in the Screens folder as its list was opened last.
    int movie_for_item = 0;
    std::string movie_for_value;
    char movie_text[280] = {};
    bool movies_open = false;
    std::vector<std::string> custom_movies;  // "file:<name.bk2>"
    std::vector<std::string> movie_keys_cache;
    std::vector<DropdownOption> movie_options_cache;
    bool movie_cache_valid = false;
    std::string movie_cache_unknown;
  } props_;

  // overlays_ui.cpp: the film's overlays, on the Look page and in rows of their own on the timeline.
  struct OverlaysUi {
    int shown = 0;                       // the one the Look page shows; 0: the page's own values
    bool focus = false;                  // the last click took it: Delete, Ctrl+C and Ctrl+D are its
    bool open = true;                    // the page's list of them is unfolded
    bool ask_add = false;                // the + is to open with the next frame
    bool sliding = false;                // one of its values is dragged
    // Its bar held: which part of it (Drag, in the file), as it was then, and where.
    int drag = 0;
    Overlay grabbed;
    float press_x = 0;
    bool moved = false;
    std::vector<Overlay> copied;
    bool copied_last = false;            // Ctrl+V puts it down
    // The person's own looks, read when they are first asked for.
    std::vector<OwnOverlay> own;
    bool own_read = false;
    bool own_broken = false;             // the file is there and cannot be read
    bool keeping = false, keep_focus = false;   // the field for a look's name is up; it takes the keyboard
    char name[61] = {};
  } overlays_;
  const std::vector<OwnOverlay>& OwnOverlays();
  bool SaveOwnOverlays(std::vector<OwnOverlay> own);
  const Overlay* ShownOverlay() const;
  void TakeOverlay(int id);
  Overlay* EditOverlay(int id, const std::string& label, std::string_view gesture = {});
  void AddOverlayLook(const OverlayLook& look, float seconds, const std::string& ready, bool own);
  void RemoveShownOverlay();
  void CopyOverlay();
  void PutOverlayCopy(Overlay copy, int first, const char* label);
  void PasteOverlay();
  void DuplicateOverlay();
  void SplitShownOverlay();
  void ShuffleOverlay();
  void OverlayAddRows();
  bool BeginOverlayPopup(const char* id);
  void EndOverlayPopup();
  void DrawOverlayList();
  bool DrawOverlayPage();
  void DragOverlay(float lane_w, float span);
  void OverlayTrackRows(ImDrawList* rows, float left, float header, float width, float row, float lane_x, float lane_w, float span);

  // The World page's last row: the level's soldiers taken away, asked twice.
  void DrawLookCurves();
  // The focus view can be switched on: the lens blurs now. Asked of the lens itself, which keys alone turn on too.
  bool OffersFocusView() const { return host_->CanShowFocus() && host_->Get(Knob::LookDof) > 0.5f; }
  std::string FocusWords() const {   // the note under its switch, or empty
    std::string none = host_->NoFocus();
    return !none.empty() ? none : host_->FocusShown() ? host_->FocusNote() : std::string();
  }
  void DrawSpeedRamp();
  // hour_ui.cpp: the time of day, keyed at the playhead once it has keys, else the film's; `slides`: a slider is dragged.
  void SetHourHere(float hour, bool slides);
  void ClearHourKeys(float stays);
  void DrawDayMoments();
  void DrawGameSection();
  // world_cue_ui.cpp: explosions, lightning, and on-demand PTFX effects anywhere in the world or attached to
  // actors/vehicles/props (core/world_blasts.h, core/world_effects.h).
  void DrawWorldCueSection();
  void AddWorldCue(int kind);
  void AddWorldEffect(const std::string& preset_id);
  bool WhereTheCameraLooks(float at[3]);
  bool WorldCueRulerInput(float top, float height, float lane_x, float lane_w, float span);
  void DrawWorldCueMarks(ImDrawList* list, float top, float height, float lane_x, float lane_w, float span, int* near);
  void EffectsTrackRow(ImDrawList* rows, float left, float header, float width, float row, float lane_x, float lane_w, float span);
  void RemovePickedWorldCue();
  int world_blast_kind_ = 5;
  float world_blast_size_ = 1.0f;
  int world_effect_category_ = 0;            // EffectCategory::Fireworks by default
  std::string world_effect_preset_ = "firework_burst_boom";
  int world_effect_selected_ = 0;            // selected WorldEffect::id (0 = none / editing next-placement defaults)
  float world_effect_scale_ = 1.35f;
  float world_effect_intensity_ = 1.0f;
  float world_effect_duration_s_ = 0.0f;
  bool world_effect_tint_ = false;
  float world_effect_color_[3] = {1.0f, 0.82f, 0.30f};
  int world_effect_attach_item_ = 0;
  int world_effect_attach_bone_ = 0;
  bool world_effect_audible_ = true;
  // Draggable 3D viewport markers for placed effects, explosions & lightning (world_cue_ui.cpp).
  bool EffectsInPicture(ImDrawList* list, const CameraView& view, float aspect, bool hovered, bool flying);
  // Draggable timeline state for placed world blasts & effects.
  bool world_cue_focus_ = false;             // Delete removes picked world blast or effect
  int world_blast_picked_ = -1;              // picked index in shot.blasts (-1 = none)
  int world_blast_drag_index_ = -1;          // currently dragged index in shot.blasts (-1 = none)
  int world_blast_drag_grab_ = 0;
  bool world_blast_dragged_ = false;
  int world_effect_drag_id_ = 0;             // currently dragged WorldEffect::id (0 = none)
  int world_effect_drag_mode_ = 0;           // 1 = move start frame, 2 = resize right edge duration
  int world_effect_drag_grab_ = 0;
  bool world_effect_dragged_ = false;
  int world_fx_3d_drag_id_ = 0;              // WorldEffect::id being dragged in 3D viewport (0 = none)
  int world_blast_3d_drag_idx_ = -1;         // shot.blasts index being dragged in 3D viewport (-1 = none)
  float world_fx_3d_du_ = 0.0f;
  float world_fx_3d_dv_ = 0.0f;
  bool world_fx_3d_moved_ = false;
  void DrawMissionHold();
  void DrawStarsKept();
  void ToggleMissionHold();
  void DrawNoticeSwitch();
  // The chip over the picture while a notice of the game's is up (notice_ui.cpp; boxes "notice:chip",
  // "notice:button", and "notice:switch" for the World page's); returns where the next chip under it goes.
  float DrawNoticeChip(ImDrawList* list, float y, float chip_height);
  // An outfit choice: a list of them, and a step back and forth under it. True, with the choice,
  // when the person chose another. `who` names whose it is in the tips.
  bool OutfitRows(const char* id, const OutfitNow& now, int current, const std::string& who, int* chosen);
  void DrawOwnOutfit();
  Rect outfit_rect_;
  uint64_t notices_answered_ = 0;      // Host::NoticeState's count when last told of
  bool notices_counted_ = false;
  Rect mission_rect_;                  // World > Game's mission button in the last frame; empty when not drawn

  Rect catalog_rect_;                  // where it stood in the last frame; empty while closed
  Rect catalog_cards_;                 // the room its cards show in
  Rect catalog_chosen_;                // the chosen one's card, as laid out
  int catalog_in_view_ = -1;           // the card last brought into view: of kinds_, -1 for none yet
  // With more kinds than cards can show, the catalog is a list to search (catalog.cpp DrawCatalogList).
  char catalog_filter_[64] = {};       // what was typed into its search
  // The group the list is narrowed to (SoldierKind::group): empty for all, kStarredGroup for the starred.
  std::string catalog_group_;
  bool catalog_groups_open_ = false;   // the filter's list is open
  Rect catalog_filter_rect_;           // the filter's box in the last frame
  std::vector<int> catalog_rows_;      // of kinds_: the ones the search leaves, in their order, the starred first
  int catalog_starred_ = 0;            // how many of them are starred
  std::vector<std::pair<std::string, int>> catalog_groups_;
  std::vector<uint8_t> catalog_starred_flags_;
  int catalog_starred_all_ = 0;
  bool catalog_cache_dirty_ = true;
  bool catalog_cache_has_words_ = false;
  uint64_t catalog_cache_kinds_rev_ = ~0ull;
  size_t catalog_cache_kinds_size_ = 0;
  uint64_t catalog_cache_settings_rev_ = ~0ull;
  std::string catalog_cache_filter_;
  std::string catalog_cache_group_;

  // menus.cpp: the menus at the left of the top bar. DrawMenuBar returns where they end.
  float DrawMenuBar(ImVec2 pos, float height);
  void DrawMenu(int menu);
  // One action as a menu item: its title (or `label`) and its keys; runs it when chosen.
  bool MenuAction(const char* id, const char* label = nullptr, bool checked = false, bool enabled = true);
  // ImGui::MenuItem and ImGui::BeginMenu, with a row that cannot be chosen now greyed: the style
  // leaves dimming to the editor (ui_style.cpp DisabledAlpha), so a disabled row looked like any other
  // (regression, 2026-12-09).
  static bool MenuRow(const char* label, const char* keys = nullptr, bool checked = false, bool enabled = true);
  static bool BeginMenuRow(const char* label, bool enabled = true);

  // film_files.cpp: the film as a file.
  enum class FilmDialog { None, Open, SaveAs };
  enum class AfterSave { Nothing, NewFilm, OpenChosen };   // what a question about saving goes on to
  std::string FilmName() const;        // the film's title, or "Untitled film"
  void NewFilm();
  void OpenFilm();
  void SaveFilm();
  void SaveFilmAs(AfterSave then);
  void CloseFilmDialog();
  // When the film has changes that are not saved, asks first: save, drop them, or cancel.
  void AskToSave(AfterSave then);
  void Then(AfterSave then);
  // Never over a film that is not the open one, unless the person said so (`over`).
  bool WriteFilm(const std::string& path, bool over = false);
  bool FileTaken() const;              // its file is another now than the one it was opened from or saved to last
  void NoteFile();                     // this is that file
  bool FolderGone() const;             // the one it is in
  void CarryLut(const std::string& path);
  bool ReadFilm(const std::string& path);
  bool JumpToScene(bool notify = false);
  // diagnostic_ui.cpp: the Help menu's zip for a bug report.
  std::string DiagnosticsFolderOrSay();
  void SaveDiagnostic();
  void ShowDiagnostics();
  void ShowLogs();
  void ChooseDiagnosticsFolder();
  void FollowDiagnostics();
  // arrival_ui.cpp: what stands over the picture while a scene in another part of the map comes in (core/scene_arrival.h;
  // boxes "arrival" and "arrival:show"). To be told before the camera goes to the scene's first view.
  void BeginArrival(const CameraView& to);
  void FollowArrival();
  void DrawArrival(ImDrawList* list);
  void ShowFilmsFolder();
  void ShowProjectFolder(const std::string& project);
  std::string FilmsWhere() const;      // where the films are kept, in words
  void DrawSaveAs();
  void DrawFilmDialog();
  void DrawUnsavedQuestion();
  Rect BeginDialog(const char* id, float width, float height);
  bool DialogButton(const char* label, ImVec2 min, float width, int kind, bool enabled = true);
  float DialogButtonWidth(const char* label) const;
  bool ClickedBeside(const Rect& panel) const;   // the click that closes a dialog

  // scenes_ui.cpp: the saved scenes and their projects.
  void ReadScenes();
  // The open film follows what was moved. With `hold` nothing more is moved until that goes (FilmFiles::Take).
  void FollowFilms(std::unique_lock<std::mutex>* hold = nullptr);
  void DoScenes(std::function<ScenesDone(FilmFiles*)> work);
  void TakeScenes();                             // every frame: what the thread has read and done
  ScenesAt ScenesNow() const;
  void FindScenes();
  void ChooseScene(int row, bool add, bool through);
  void ShowScenesOf(const std::string& project);
  std::vector<std::string> ChosenScenes() const;   // in the order shown
  void AskScenes(ScenesWindow::Ask ask, std::vector<std::string> about, const std::string& project);
  void QueueScenes(std::vector<std::string> films);
  void OpenChosenScene();
  void DrawScenes();
  void DrawSceneProjects();
  void DrawSceneRow(int row, float width, float height, const Rect& panel, bool* open);
  void DrawMissionList(float width, const std::vector<MissionEntry>& missions, bool* start_mission);
  void StartChosenMission(const std::vector<MissionEntry>& missions);
  void DrawCinematicList(float width, const std::vector<CinematicEntry>& cinematics, bool* open_cinematic);
  void OpenChosenCinematic(const std::vector<CinematicEntry>& cinematics, bool rerecord);
  void DrawSceneMenus();
  void SceneMenuRows();
  void SceneProjectMenuRows();
  void DrawSceneQuestion();
  void AnswerScenes(const std::string& name);
  // share_ui.cpp: scenes to one file and out of one (core/share_scenes.h). First the file is asked for, then it is done on the
  // thread that does the rest.
  bool PickingFile() const { return export_folder_.valid() || diagnostics_pick_.valid() || lut_pick_.valid() || share_pick_.valid(); }   // one such window at a time
  void AskExport(std::vector<std::string> films, const std::string& project);
  void AskImport();
  void FollowSharing();                          // every frame
  std::string SharingNow() const;                // how far it is, in words; empty when nothing is done
  void SceneKeys(bool* open);
  bool ScenesEscape();                           // Esc closed its question or let go of the search, and not the window

  // settings_window.cpp: the Settings window.
  void DrawSettingsWindow();
  void DrawKeysPage(const Rect& area);
  void DrawPlaybackPage(const Rect& area);
  void DrawEditorPage(const Rect& area);
  void DrawFlightPage(const Rect& area);   // flight_page.cpp
  bool PadFlies() const;                   // a controller is there and flies the camera
  bool flight_held_ = false;               // one of its sliders is being dragged: what it has so far
  FlightSettings flight_live_;
  // One binding's row on the Keys page: its title and its two keys, each a button. True when
  // one of its keys was clicked.
  bool DrawKeyRow(const KeyBinding& binding, float width);
  // Takes the settings from the host when they changed there, and gives the actions their keys.
  void FollowSettings();
  void ApplyKeys();
  // Keeps a change: in the editor's copy, with the host, and in the actions' keys. `gesture`: of the undo step a changed
  // export range is.
  void ChangeSettings(const Settings& settings, std::string_view gesture = {});
  // While a binding waits for a new key: reads it, and gives it to the binding.
  void ReadCapturedKey();
  void StopCapture();

  // director_ui.cpp
  void DrawPicture();
  void DrawOverPicture(ImDrawList* list);
  void DrawTopBar();
  void DrawStatus();
  void DrawToasts();
  void DrawPalette();
  void DrawShortcutSheet();
  void DrawCloseQuestion();
  bool WindowButton(const char* action_id, Icon icon, ImVec2 pos, ImVec2 size, bool danger);
  // In the game the editor is the whole window: its sides and corners resize it.
  void DrawWindowEdges();
  void DrawWindowOutline();
  // The panels' inner edges (core/ui_layout.h SplitterBand): a drag sizes the panel, a double
  // click gives its size back to the layout. FollowSplitter runs before the layout, so a drag's
  // size is in the frame it is made in; HandleSplitters takes the presses, inside ##director and
  // before the picture, whose items would take them first; DrawSplitters lights the edge.
  void FollowSplitter();
  void HandleSplitters();
  void DrawSplitters();

  // director_panels.cpp
  void DrawOutliner();
  void DrawKeyList(ImDrawList* list, float width, int fps, const Item& camera);
  void DrawActorList(ImDrawList* list, float width);
  void DrawActorPage();
  void DrawAnimations();   // the Actor page's part: how many clips, and the way to the browser
  void DrawProperties();
  void DrawTimeline();
  // graph_ui.cpp: the stretch of the film the timeline shows, and its graph of the curves between the keys.
  bool TimeZoomed() const { return time_to_ > time_from_; }
  void ShowTime(double from, double to);             // frames; the whole film when it is that wide
  void ZoomTime(double around, double by);           // by less than 1: nearer
  void FitTime();
  void TimeWindow(const Rect& lanes, float ruler, float length, float* lane_x, float* lane_w);
  void DrawTimeBar(const Rect& bar);
  void GraphActions(const std::function<void(const char*, const char*, const char*, std::function<void()>)>& add);
  void GraphEaseButtons(float right, float y, float height, float least);
  void FollowGraphTrack(const std::vector<GraphTrack>& tracks);
  std::string GraphName(const GraphTrack& track) const;
  ImU32 GraphTint(const GraphTrack& track) const;
  void DrawGraphNames(const Rect& area, const std::vector<GraphTrack>& tracks);
  void DrawGraph(const Rect& area, float header, float lane_x, float lane_w, float length);
  void RemoveGraphPicks();
  void DrawPage(Page page);
  float PageStrip(ImVec2 pos, float width);

  // Building blocks.
  float px(float units) const;
  std::string FreeCamKey() const;
  // The editor's small motions (core/motion.h). The motion `id` eased toward `target` over about
  // `seconds`; the first time an id is asked for, it starts at its target, so nothing slides in
  // when it is first drawn. With the motions off (Settings > Editor), the target at once.
  float Eased(ImGuiID id, float target, float seconds = 0.12f);
  // The keys of one lane or graph as they are drawn in this frame: `where` it is, and which keys (core/key_watch.h).
  // `steady`: it was drawn in the frame before too, so what changes on it moves.
  struct KeyLane {
    ImGuiID id = 0;
    int keys = 0;
    bool steady = false;
  };
  KeyLane LaneOfKeys(const char* where, int keys);
  // How one of them is drawn. `at_once`: at its size without the way there, for one that is dragged from frame to frame.
  KeyLook LookOfKey(const KeyLane& lane, int frame, bool hovered, bool picked, bool at_once = false);
  // Called first thing in a list that scrolls (a child window made with ImGuiWindowFlags_NoScrollWithMouse,
  // so that ImGui leaves the wheel to it): the wheel sets where the list is going and it glides there over
  // kScrollSeconds, notches adding up. Its scroll bar, and a jump to a row, move it at once. With the motions off,
  // at once.
  void SmoothScrolling();
  void ForgetOldMotions();             // the motions no control has asked for in a while
  bool IconButton(const char* id, Icon icon, ImVec2 pos, float size, const std::string& tip,
                  const std::string& shortcut, bool active = false, ImU32 tint = 0);
  bool ActionButton(const char* action_id, Icon icon, ImVec2 pos, float size, bool active = false,
                    ImU32 tint = 0);
  // `shallow`: a short shadow, for a group inside the thin top bar, whose lower edge the usual
  // one would reach; its icons are drawn larger, as its cells are small.
  float ButtonGroup(ImVec2 pos, float cell, float height, const GroupButton* buttons, int count,
                    bool shallow = false);
  void RowPlate(ImDrawList* list, ImVec2 min, ImVec2 max, bool selected, bool hovered);
  void Tooltip(const std::string& text, const std::string& shortcut);
  // A key with `text` on it, its top left at `pos`; returns its width. A `low` key is shorter and
  // stands on a shallower skirt, for the top bar's search field, which a full key would fill.
  float KeyCap(ImDrawList* list, ImVec2 pos, const std::string& text, bool draw = true, bool low = false);
  // How high a key stands, its skirt included, so a caller can centre it.
  float KeyCapHeight(bool low = false) const;
  bool SectionHeader(const char* title, bool with_add, const char* add_tip);
  bool Section(const char* title, bool with_reset);
  bool FoldSection(const char* title, bool open, const std::string& aside, Rect* at);
  void RowLabel(const char* label);
  bool SliderField(const char* label, float* value, float low, float high, const std::string& text);
  bool ToggleField(const char* label, bool* value, bool closed = false);   // closed: cannot be had now, no click changes it
  // A row of buttons, one lit: the choice whose value `value` is. The choice clicked, or -1.
  // `well`, when given, is where its buttons were drawn.
  int ChoiceField(const char* label, const Choice* choices, int count, float value, Rect* well = nullptr);
  // The same row where any number of cells are lit, a bit of `lit` for each: gives the one clicked, to be turned over, or
  // -1. Those in `off` cannot be, and say `why_off`.
  int SeveralField(const char* label, const Choice* choices, int count, uint32_t lit, uint32_t off, const std::string& why_off,
                   Rect* well = nullptr);
  int CellsField(const char* label, const Choice* choices, int count, const float* value, uint32_t several, uint32_t off,
                 const std::string& why_off, Rect* well);
  // A recessed dropdown box matching Played by: shows the chosen option's full label and opens a
  // popup menu on click so long or variable-length item lists (Aim at, Auto-focus) never clip.
  bool DropdownField(const char* id, const char* label, const std::vector<DropdownOption>& options, int current,
                     const std::string& tip, int* out_value);
  // camera_moves_ui.cpp: a number in a well, dragged sideways or typed.
  bool NumberField(const char* label, const char* id, float* value, float a_pixel, float least, float most,
                   const char* format, const std::string& tip);
  void PushWellField();   // a drag field over a well drawn first (Mark, Facing)
  void PopWellField();
  // settings_window.cpp: the accent (core/accent.h). A swatch for each colour offered, set in one
  // well with the chosen one raised, as a row of choices is, and a field for a colour of one's
  // own as #RRGGBB, taken as soon as its six digits are there. True when the person chose a
  // colour other than *rgb; *rgb is it then.
  bool AccentField(const char* label, uint32_t* rgb);
  void ApplyPreset(LookPreset preset);
  void PresetRow();
  bool TextButton(const char* id, const char* label, ImVec2 min, ImVec2 max, const std::string& tip);
  void InfoRow(const char* label, const std::string& text);
  // A word in caption type that is a button, lit under the pointer; `right` is where it ends.
  bool CaptionButton(const char* id, const char* label, ImVec2 right_top, const std::string& tip);

  // popout.cpp: a window of its own over the workspace, like the controls of an effect in a
  // compositor: a raised panel with a title, a close button (which clears `open`) and a grip to
  // size it by, moved by dragging any empty part of it. `focus` brings it to the front. Draw
  // what it holds into `content` when Begin returns true; call End either way. With `anchor`,
  // it opens with its top right corner there; without, over the middle of the picture. Its
  // title strip is px(46) high; its close button takes the px(46) at the strip's right end.
  // A window whose smallest size is its first size has just that size, frame by frame: it has no
  // grip, and it goes back to its anchor when the anchor moves (the editor's size changed).
  // As it opens it pops out (core/motion.h OpeningAt): it grows out of the point of it nearest
  // `from`, the button that opened it, or out of its own middle without one, fading in. With the
  // motions off (Settings > Editor) it is there at once.
  bool BeginPopOut(const char* id, const char* title, ImVec2 first_size, ImVec2 smallest, bool* open, bool focus,
                   Rect* content, const ImVec2* anchor = nullptr, const ImVec2* from = nullptr);
  void EndPopOut();
  // Keeps `popouts_` in the order the windows were opened, without those that closed.
  void NotePopOut(Knob which, bool open);

  // director_panels.cpp: the settings windows of effects.
  // One row of a page, by its place in the table of rows; with `settings_button`, an effect's
  // row has the button that opens its settings at its right end.
  void DrawKnobRow(size_t row, bool settings_button);
  // A property's key diamond before its label, as After Effects has it: hollow with no key at the playhead, lit when
  // the property
  // has keys, filled on a key. True when clicked; `menu` when right-clicked. The label that follows
  // starts after it (label_indent_, which the caller puts back).
  bool KeyMark(const char* id, const std::string& box, int state, const std::string& tip, bool* menu = nullptr);
  float KeyGutter() const;
  // The look's keys on the timeline: a row for each value that has any, under the tracks.
  static const char* LookLabel(LookChannel channel);   // as its row of the Look page is called
  void LookKeyRows(ImDrawList* rows, float left, float header, float width, float row, float lane_x, float lane_w, float span);
  // One such row: the keys of a value at `frames`, each in its tint. What the pointer did to it is told,
  // and the caller changes the film: a key dragged from a frame to another (`ended` when it is let go),
  // one right-clicked away, the name clicked.
  struct KeyRowDid {
    bool head = false;
    int from = -1;
    int to = -1;
    int removed = -1;
    bool ended = false;
  };
  KeyRowDid ValueKeyRow(ImDrawList* rows, int slot, const std::string& row_box, const std::string& key_box, const char* label,
                        const std::vector<int>& frames, const std::vector<ImU32>& tints, float left, float header, float width,
                        float row, float lane_x, float lane_w, float span);
  // The keys of a light's brightness, reach and colour, under the light's track.
  void LightKeyRows(ImDrawList* rows, const Item& item, float left, float header, float width, float row, float lane_x,
                    float lane_w, float span);
  // The 6-DOF transform keyframes (X/Y/Z + heading/pitch/roll) under a vehicle or prop track.
  void TransformKeyRow(ImDrawList* rows, const Item& item, float left, float header, float width, float row, float lane_x,
                       float lane_w, float span);
  // Shared per-axis 6-DOF transform fields (X, Y, Z, Yaw, Pitch, Roll), each with its own keyframe diamond.
  void DrawTransformFields(const Item& item, bool is_prop, bool is_air, const char* gesture);
  // pose_ui.cpp: the keys of an actor's pose, under its track.
  void PoseKeyRow(ImDrawList* rows, int item_id, float left, float header, float width, float row, float lane_x, float lane_w,
                  float span);
  // underneath_ui.cpp: what an actor does under their clips (core/underneath.h), and its lane.
  void UnderneathRow(ImDrawList* rows, int item_id, float left, float header, float width, float row, float lane_x, float lane_w,
                     float span);
  void PutUnder(int item_id, const std::string& path);
  void MoveClipUnder(int item_id, int index);
  std::string NoRoomFor(const Item& actor, const std::string& label, int frame);
  // face_ui.cpp: the keys of an actor's face, under its track.
  void FaceKeyRow(ImDrawList* rows, int item_id, float left, float header, float width, float row, float lane_x, float lane_w,
                  float span);
  // Opens or closes an effect's settings, beside the point `anchor` (its top right corner);
  // (0, 0): beside the properties panel.
  void ToggleSettings(Knob knob, ImVec2 anchor);
  void DrawSettings();
  void DrawSettingsOf(Knob knob);

  // anim_browser.cpp
  void RefreshClips();                 // asks the host again when what it said is old
  std::string ClipStatus() const;      // "756 clips in this level", or how far the reading is
  void ReadClipsAgain();
  void DrawAnimBrowser();
  void PrepareBrowser();               // its tree and its rows, made again when what they show changed
  void DrawFolderTree(float width);
  void DrawClipRows(float width);
  void DrawChosenClip(ImVec2 min, ImVec2 max);
  float DrawFitChoice(ImVec2 min, float width);   // which clips it offers; returns its height
  float DrawChips(ImVec2 min, float width);       // the word chips; returns their height
  void ChooseClip(const AnimInfo& clip);
  // The actor the browser offers clips for, and puts them on: the one the Actor page shows, else the
  // film's first. `soldier`: his soldier, 0 when none of the level plays him.
  const Item* BrowserActor(uint64_t* soldier) const;
  void RefreshBrowserRig();            // asks the host again what fits him, when he or it changed
  ClipFit FitFor(const AnimInfo& clip) const;
  int TravelsOf(const std::string& path, bool ask);   // Host::ClipTravels, kept; asked only with `ask`
  void PutClipOnTimeline(const AnimInfo& clip, int start = -1);   // on the browser's actor's row
  // What a clip (by its path) or a cue of the level (by its name) is called wherever it is shown
  // (core/anim_names ClipTitles): from the last whole list of the host's clips and of the level's
  // cues, so that the browser, the Perform list and the timeline call it the same; ClipTitleAlone
  // for one in neither.
  std::string TitleOf(const std::string& label);

  Document* doc_;
  Host* host_;
  Fonts fonts_;
  PanelState panels_;
  PanelState panels_away_;             // while only the picture is shown: the panels as they were
  int windows_away_ = 0;               // and how many of their windows were open
  bool take_asking_ = false;           // a take waited for its answer in the last frame
  Layout layout_;
  Rect monitor_;
  const FrameInput* in_ = nullptr;
  float s_ = 1.0f;
  std::vector<Action> actions_;
  std::unordered_map<std::string, size_t> action_index_;
  std::vector<Toast> toasts_;
  Page page_ = Page::Camera;
  bool typing_ = false;
  bool scrubbing_ = false;

  struct Motion {
    float value = 0;
    int frame = 0;                     // the frame it was last asked for
  };
  std::unordered_map<ImGuiID, Motion> motions_;
  std::unordered_map<ImGuiID, Motion> key_sizes_;   // of the keys that are not at rest
  KeyWatch key_watch_;                 // the keys just added or updated
  int motion_frame_ = 0;
  Page shown_page_ = Page::Camera;     // the page the properties panel showed last
  float page_in_ = 1;                  // how far the page shown has come in since it was chosen, 0 to 1
  float page_from_ = 1;                // the side it comes in from: 1 the right, -1 the left
  int menu_shown_ = -1;                // the menu of the top bar that is fading in or open
  float menu_in_ = 1;                  // how far it has faded in, 0 to 1

  bool guides_ = true;
  int aspect_ = 0;

  bool palette_open_ = false;
  bool palette_focus_ = false;
  char palette_query_[96] = {};
  int palette_index_ = 0;
  bool shortcuts_open_ = false;
  bool close_question_ = false;        // "Close the game?" is up
  std::string update_dismissed_;       // version dismissed from the top bar for this session
  bool open_update_popup_ = false;     // opens the top-bar update details popup on the next frame
  // Record's question: up, for whom (0: the person's own recording), and whether its answer is to be remembered.
  struct RecordQuestion {
    bool open = false;
    int actor = 0;
    bool remember = false;
    // ImGui's frame it was asked in: the Enter or the click that asked (the palette's Enter, 2026-12-16) is not
    // also its answer.
    int asked_frame = 0;
  };
  RecordQuestion record_question_;
  bool was_recording_ = false;         // the last frame was a take's (FrameInput::recording)
  bool through_for_player_view_ = false;   // PickCamera began looking through, for a Player view
  int menu_open_ = -1;                 // the menu of the top bar that is open, -1 none
  int menu_closing_ = -1;              // the menu a press on its own name closed

  FilmDialog film_dialog_ = FilmDialog::None;
  bool film_dialog_focus_ = false;     // the dialog takes the keyboard in its next frame
  ScenesWindow scenes_;
  char save_name_[128] = {};
  std::string save_project_;           // Save as: the project it goes to, empty for none
  bool save_new_project_ = false;      // one that is not there yet, called:
  std::string save_project_name_;
  bool replace_armed_ = false;         // Save as: the name is taken, and the next press replaces it
  std::string file_known_;             // NoteFile: the open film's, and when that was written
  int64_t file_written_ = 0;
  AfterSave after_save_ = AfterSave::Nothing;
  bool unsaved_question_ = false;      // "Save the changes to ...?" is up
  int unsaved_frame_ = 0;              // since this frame of ImGui's
  AfterSave unsaved_then_ = AfterSave::Nothing;
  std::string open_path_;              // the film to open once the question is answered

  Settings settings_;                  // the person's, as the host last gave them
  bool custom_size_ = false, custom_rate_ = false;
  bool transpose_custom_size_ = false;  // fixed while editing either field
  std::future<std::string> export_folder_;
  // lut_ui.cpp: the film's LUT.
  void ChooseLut();
  void TakeChosenLut();
  void DrawLutFile();
  std::future<std::string> diagnostics_pick_;   // the folder being chosen for them
  std::string diagnostic_saving_;               // the zip on its way; empty: none
  std::future<std::string> share_pick_;         // the file of scenes being chosen,
  std::vector<std::string> share_films_;        // for these; none: one to import
  std::string share_project_;                   // the project they are, or the one the imported go to
  std::shared_ptr<ShareWork> sharing_;          // on its way; null: nothing is
  bool sharing_out_ = false;
  std::future<LutPicked> lut_pick_;   // the one being chosen, and for which film
  uint64_t lut_pick_film_ = 0;
  bool export_open_ = false;           // File > Export video's window
  // The saved scene the pointer is at, in whichever list it is, for the preview beside it (scene_hover.cpp).
  struct SceneHover {
    std::string name;
    std::string film, film_else;       // its file, and another to look for when that one has no preview
    Rect row, panel;                   // the row, and the window it is in
    bool here = false;                 // the pointer is there in this frame
    float since = 0;                   // seconds it has been there
    float away = 0;                    // or since it left
    float shown = 0;                   // how far the preview has come in, 0 to 1
  };
  SceneHover scene_hover_;
  SceneArrival arrival_;               // the opened scene, while it comes in
  ArrivalNow arrival_now_;             // what of it is there in this frame
  int arrival_frame_ = 0;              // the playhead as it was opened
  uint64_t arrival_film_ = 0;          // which film that was
  float arrival_to_[3] = {};           // where its first view is
  CameraArrives arrival_camera_;
  float arrival_bar_ = 0;              // how far its bar is drawn, 0 to 1

  bool queue_open_ = false;            // File > Render queue's window
  bool queue_focus_ = false;
  bool queue_picking_ = false;         // it shows the saved films, to be ticked
  std::vector<SavedFilm> queue_films_; // they are, by project and name
  uint64_t queue_films_read_ = 0;
  std::set<std::string> queue_picks_;  // the ticked ones' files
  std::string queue_name_;             // the one video's name while it is typed
  bool queue_naming_ = false;
  int queue_fade_ = 0;                 // the scene whose crossfade's length is being dragged
  float queue_fade_seconds_ = 0;
  uint64_t queue_runs_seen_ = 0;       // the last run whose outcome has been told
  bool export_focus_ = false;          // brought to the front on its next frame
  bool still_open_ = false;            // File > Export still's window
  bool still_focus_ = false;
  float still_below_ = 0;              // how much taller its rows are than one line each: cells under their label (CellsField)
  float export_below_ = 0;             // the same of Export video's
  uint64_t settings_revision_ = ~0ull; // the host's revision of them; ~0 before the first frame
  bool settings_window_open_ = false;
  bool settings_window_focus_ = false; // it comes to the front in its next frame
  SettingsPage settings_page_ = SettingsPage::Keys;
  std::string capturing_key_;          // the binding waiting for a new key; empty while none
  int capturing_slot_ = 0;
  int captured_vk_ = 0;                // the key just given to a binding, until it is let go of
  char keys_filter_[64] = {};          // the Keys page's search
  struct KeysPageCache {
    uint64_t settings_rev = ~0ull;
    uint64_t local_gen = 0;
    std::string filter;
    std::array<std::vector<size_t>, 3> scope_indices;
    bool valid = false;
  };
  KeysPageCache keys_page_cache_;
  struct CachedExportBand {
    uint64_t doc_serial = 0;
    uint64_t doc_rev = ~0ull;
    int shot_index = -1;
    int selected_id = -1;
    int fps = 0;
    float speed = 0;
    uint32_t pic_w = 0;
    uint32_t pic_h = 0;
    bool export_open = false;
    ExportRange range = ExportRange::CameraKeys;
    int in_frame = 0;
    int out_frame = 0;
    int video_w = 0;
    int video_h = 0;
    int video_fps = 0;
    ExportFormat format = ExportFormat::Mp4;
    ExportBand band{};
  };
  CachedExportBand export_band_cache_;
  std::vector<DropdownOption> outfit_options_cache_;
  int outfit_options_count_ = -1;
  bool outfit_options_own_ = false;
  std::string outfit_options_who_;
  std::vector<DropdownOption> weather_options_cache_;
  char accent_hex_[7] = {};            // the Editor page's field for an accent of one's own: RRGGBB
  char size_text_[8] = {};             // and its field for an editor size of one's own: a percentage
  std::string keys_note_;              // what the last change of a key did, under the list
  int keys_note_level_ = 0;            // 0 note, 1 done, 2 problem
  bool reset_keys_armed_ = false;      // "Reset every key" was pressed once; the next press does it
  int edge_held_ = 0;                  // the window's sides being dragged (window_edge bits)
  Splitter split_held_ = Splitter::None;   // the panel's edge being dragged
  Splitter split_hovered_ = Splitter::None;   // the one under the pointer this frame
  float split_grab_ = 0;               // from the edge to the pointer where it was taken hold of
  float split_press_ = 0;              // the pointer where it was taken hold of, across the edge
  bool split_moved_ = false;           // the drag has moved: its size is kept when it ends
  PanelSizes split_live_;              // the sizes while the edge is dragged; kept when it ends
  WindowNow window_;                   // as the host gave it for this frame

  char length_text_[32] = {};
  bool length_active_ = false;
  int drag_item_ = 0;                  // the track whose picked keys are being dragged, if any
  int drag_key_ = 0;                   // the frame the key that was grabbed is at now

  // The keys of a camera the person picked (core/key_picks.h). A click on a key, in the outliner
  // or on the timeline, picks it and leaves the playhead where it is; a double click goes to it. Ctrl and
  // Shift pick more, and so does a press on a key of the list dragged over its neighbours, or a
  // drag over a camera's track that starts on no key. The picked keys move together when one is dragged on the
  // timeline,
  // take the ease chosen on the Camera page, and go together with Delete.
  KeyPicks key_picks_;
  bool key_focus_ = false;             // the last click picked a key: Delete removes the picked ones
  bool keys_open_ = true;              // the outliner lists the keys of the camera in use
  int key_sweep_ = -1;                 // the frame of the key of the list a press began on; -1 none
  bool key_sweep_left_ = false;        // that press has been dragged onto another row since
  bool key_seek_ = false;              // a plain press can seek if released without dragging
  std::vector<int> sweep_beside_;      // what was picked when a sweep with Ctrl held began
  bool key_press_picked_ = false;      // the key pressed on the timeline was among the picked already
  bool key_press_moved_ = false;       // the press on a key has gone far enough to be a drag, not a click
  float key_press_x_ = 0;              // where that press began
  int key_press_grab_ = 0;             // how many frames past the key the pointer was then
  int lane_sweep_item_ = 0;            // the camera whose track a drag from an empty place sweeps; 0 none
  float lane_sweep_x_ = 0;             // where that drag began
  bool lane_sweep_moved_ = false;      // it has gone far enough to be a sweep, not a click
  void PickKey(int item_id, const std::vector<int>& keys, int frame, bool toggle, bool extend);
  void PickedAKey();                   // a key was picked: Delete is the keys' now
  void FollowKeyPicks();               // lets go of picks whose keys are gone from the film
  void RemovePickedKeys();
  // The keys the Camera page's ease is about: the picked ones of `camera`, else its key under
  // the playhead; none when there is neither.
  std::vector<int> KeysToEase(const Item& camera) const;
  // The keys the Camera page's field of view and roll are about: the picked ones of `camera`, ascending, while the
  // playhead stands on one of them and the film does not play. None: they are the flown camera's.
  std::vector<int> PickedKeysHere(const Item& camera) const;
  // Gives them that field of view or roll, in degrees, and changes nothing else of them. False when there are none.
  bool SetPickedKeys(Knob knob, float value, std::string_view gesture);
  // The camera's keys picked or let go of in the graph are so everywhere.
  void PickedInGraph();
  void DrawKeyEase(const Item& camera);
  // The Camera page's Actor section: the way the camera works with an actor, and whom
  // (core/camera_rig.h). SetRig makes it so, in one undo step.
  void DrawCameraRig(const Item& camera);
  // The camera held by hand (core/handheld.h): how much it shakes and how restless it is.
  void DrawHandheld(const Item& camera);
  void SetRig(int camera_id, CameraRig rig, int subject);
  // The plan of the camera's actor, as the host reads it (Host::CameraRigSource).
  SubjectPlan RigPlanOf(const Item& camera) const;
  // A section's header that folds what is under it away: an arrow, the title and, folded, how
  // much there is (`folded_note`). True when its + was clicked.
  bool FoldHeader(const char* title, bool* open, const std::string& folded_note, bool with_add, const char* add_tip);
  float row_width_ = 0;                // properties content width for the current frame
  float label_share_ = 0.42f;          // of a row's width, what its label takes
  float label_indent_ = 0;             // room kept before the next row's label (the Gait row's key diamond sits in it)

  std::vector<ActorInfo> actors_;      // as the host gave them for this frame
  std::unordered_map<int, size_t> actor_index_;   // O(1) item_id -> index in actors_
  int actor_ = 0;                      // the film's actor (an item) the actor page shows
  uint64_t stage_serial_ = 0;          // the stage's last outcome that has been shown
  void DrawStage(uint64_t soldier, const std::string& name);
  void DrawPlayedBy(int item_id, const std::string& name, const ActorInfo* here);
  void DrawWeapon(int item_id, const std::string& name);   // weapon_ui.cpp
  void DrawSeat(int item_id, const std::string& name);
  void DrawHands(int item_id, const std::string& name);   // hand_props_ui.cpp: what the hands hold, cash around
  void DrawFace(int item_id, const std::string& name);    // face_ui.cpp: what the face does from the playhead on
  void DrawPose(int item_id, const std::string& name);    // pose_ui.cpp: its joints turned by hand
  // Puts an actor on a spot of the film's vehicle (0: off it) and says so. False: as it was.
  bool PutOnSpot(int item_id, int vehicle, const std::string& key);
  void DrawPerch(int item_id, const std::string& name);   // seat_ui.cpp: on a vehicle's hood or roof     // seat_ui.cpp
  // duo_ui.cpp: two picked actors together. The Actor page's row, and the rows of its list, which
  // are the actor menu's "Together with" rows too.
  void DrawDuo(int item_id, const std::string& name);
  void DuoRows(int first, int second);
  int DuoOther(int item_id) const;
  void PutActOnTimeline(int first, int second, const std::string& id);   // duo_ui.cpp   // the other of two picked actors, 0 unless two are picked
  void PlayDuo(const Duo& duo, int first, int second);
  std::vector<Duo> duos_;            // the host's scenes for two, read when the list opens
  void DrawMark(int item_id, const std::string& name, const ActorInfo* here);
  bool actors_open_ = true;            // the outliner lists them
  std::set<int> picks_;                // the actors picked (in the picture or the outliner); actor_ among them
  // R: the picked actors turn with the mouse until R again (Settings turn_follows_mouse), or a drag
  // in the picture turns them instead of moving them.
  bool turning_ = false;
  bool following_ = false;             // turning with the mouse now: drag_from_ and drag_x_ hold the start
  float follow_last_x_ = 0;            // the pointer last frame, so a flight in between turns nobody
  bool actor_focus_ = false;           // the last click picked an actor: Delete removes the picked ones
  void ToggleTurning();
  void EndFollowing(bool keep);        // keep the turn, or put the actors back as they faced
  void RemovePickedActors();
  std::vector<SoldierKind> recast_kinds_; // and the kinds it offers to recast him as
  std::vector<std::string> weapons_;      // the Weapon list, as the host gave it when it opened

  // actor_menu.cpp: an actor's own menu, a right click on him in the picture or on his row, and what it offers beyond
  // the Actor page: a copy of him beside him with what he does, his performances copied and put on
  // another, all of them moved in time together, another kind of soldier for him, and a pose of the
  // shelf put on him (ideas 3, 9 and 18). Each is one undo step.
  void DrawActorMenu();
  // A copy of each picked actor (else of the one the Actor page shows) beside him: his kind, his
  // performances and walks (core/actor_copy.h). The copies are picked afterwards.
  void DuplicateActors();
  // The picked actors (else the one the Actor page shows) as they can be copied, each with a mark; `refused` says why
  // one cannot be.
  std::vector<Item> ActorsToCopy(std::string* refused) const;
  // They are kept whole, and put where the picture looks: in this shot, another one or another film opened since.
  void CopyActors();
  void PasteActors();
  void ShowMadeActors(const std::vector<int>& made);   // the cast is asked for them, and they are picked
  // Ctrl+C: the picked performances, else the picked actors. Ctrl+V: whichever was copied last.
  void CopyPicked();
  void PasteCopied();
  void ActorCopyRows();   // "Copy actor" and "Paste actor" in a menu
  // The picked run of performances (`all`: every one of the actor's) of `item_id` (0: the picked
  // run, else the shown actor's), kept to be put on an actor with Ctrl+V.
  void CopyPerformances(int item_id, bool all);
  // What was copied, on `item_id` (0: the picked actor, else the shown one) at the playhead.
  void PastePerformances(int item_id);
  // An actor's performances and walks moved `frames` later together; the shot grows to hold them.
  // Part of `gesture`'s step when it has one.
  void ShiftActor(int item_id, int frames, const char* gesture);
  // Another kind of soldier plays him; his mark, his performances and his walks stay his.
  void RecastActor(int item_id, const SoldierKind& kind);
  // A pose of the shelf on the actor (0: the browser's) at the playhead, as a freeze frame.
  void PutPose(const Pose& pose, int item_id);
  // Why a clip or a level's cue cannot be posed now ("Not in this level", ...); empty when it can.
  std::string ClipAbsence(const std::string& label);
  // The pose the picked performance shows at the playhead; false when none is picked.
  bool PoseAtPlayhead(Pose* pose) const;
  // A clip put on a track goes to the head of the browser's Recent.
  void NoteRecentClip(const std::string& label);
  void DrawActorTime();
  void DrawKeepPose();
  // anim_browser.cpp: the rows of the shelf's Favourites, Recent and Poses.
  void DrawShelfRows(float width);
  bool StarButton(const std::string& clip, ImVec2 centre, bool shown);   // true while the pointer is on it
  bool StarMark(ImVec2 centre, bool starred, bool shown, const char* tip, bool* clicked);
  int actor_menu_item_ = 0;            // the actor the menu is for
  int actor_menu_shown_ = 0;           // and while it is open, as of the last frame
  ImVec2 actor_menu_at_;               // where the right click was
  bool actor_menu_request_ = false;    // it opens in its next frame
  float actor_menu_in_ = 1;            // how far it has faded in
  Rect actor_menu_rect_;
  int right_press_actor_ = 0;          // the actor a right press in the picture began on
  double right_press_at_ = 0;          // and when
  std::vector<Clip> copied_clips_;     // Ctrl+C: starts counted from the first one's (CopyClips)
  std::string copied_from_;
  CopiedActors copied_actors_;
  bool actors_copied_last_ = false;    // Ctrl+V puts them down, not the performances
  int clip_last_ = -1;                 // the other end of a run of picked clips (Shift+click); -1: clip_index_ alone
  int time_item_ = 0;                  // the actor the Move in time window is for
  bool time_open_ = false;
  bool time_focus_ = false;
  bool time_dragging_ = false;         // its field is held: one undo step for the drag
  bool keep_pose_open_ = false;        // the Keep a pose window
  bool keep_pose_focus_ = false;
  std::string keep_pose_name_;
  Pose keep_pose_;
  int rename_actor_ = 0;               // the actor whose name field takes the keyboard in its next frame
  std::map<std::string, std::pair<std::string, double>> clip_absence_;   // ClipAbsence's answers, and when
  Rect shelf_rows_at_;
  Rect first_pose_at_;
  struct DragFrom {
    int id;
    float position[3];
    float degrees;                     // its facing when the drag started
    float mark[3];                     // its mark then (on a vehicle, `position` is where it sits)
    bool marked;
    bool perched;                      // on one of the film's vehicles (core/car_perch.h)
  };
  std::vector<DragFrom> drag_from_;    // the picked actors where a drag in the picture found them
  bool dragging_ = false;
  bool drag_moved_ = false;
  // The spot of a film vehicle one dragged actor is over (core/car_perch.h): it goes there when let go.
  int perch_vehicle_ = 0;
  std::string perch_spot_;
  std::string perch_spot_name_;
  // Draws the spots of the film's vehicles near `near` while an actor is dragged, the one under the pointer lit; true
  // with it in `vehicle` and `spot` when there is one.
  bool PerchSpotUnder(ImDrawList* list, const CameraView& view, float aspect, const float near[3], int* vehicle, std::string* spot,
                      std::string* name);
  float drag_origin_[3] = {};          // the point of the ground the drag started on
  float drag_x_ = 0;                   // where the pointer was when a turning drag started
  float still_busy_ = 0;               // seconds the still being taken has taken so far
  uint64_t still_serial_ = 0;          // the last still whose outcome has been shown
  uint64_t still_film_ = 0;            // the film whose people a still's or a video's layers were told to cut out (its serial)

  AnimListing anims_;                  // as the host last gave it: every clip while the browser is open
  bool anims_all_ = false;             // `anims_` holds every clip, not only how many there are
  double anims_at_ = -1;               // ImGui time `anims_` was asked for
  unsigned anims_version_ = 0;         // counts the times `anims_` was asked for
  bool anims_asked_ = false;           // the editor asked the host to read the clips once

  bool browser_open_ = false;
  bool browser_focus_ = false;         // the browser and its search take the keyboard in its next frame
  std::string anim_filter_;            // what the browser searches for
  // The section it shows (core/anim_names ClipSection); -1 every clip; the shelf's (core/pose_shelf.h)
  // below that: kShelfFavourites, kShelfRecent, kShelfPoses.
  static constexpr int kShelfFavourites = -2;
  static constexpr int kShelfRecent = -3;
  static constexpr int kShelfPoses = -4;
  int browser_section_ = -1;
  std::map<std::string, size_t> browser_index_;   // of anims_.shown, by path: for the shelf's clips
  unsigned browser_index_for_ = ~0u;   // the anims_version_ it was made for
  // One clip's row of the list, the cursor at its top left; `r` its place in the list (its id).
  void DrawClipRow(const AnimInfo& clip, size_t index, int r, float width, float height, bool* asked);
  bool browser_weapon_ = false;
  std::string browser_folder_;         // the folder of that section it shows; "" the whole section
  std::set<std::string> browser_unfolded_;   // sections and folders of the tree that show what is in them
  AnimInfo browser_chosen_;            // the clip chosen in it; id 0 while none is
  int browser_fit_ = 0;                // which clips it offers the actor: 0 those that fit him, 1 and partial ones, 2 every rig
  std::vector<std::string> browser_chips_;   // the word chips chosen (core/anim_names ClipChips)
  std::vector<std::vector<ClipFolderNode>> browser_trees_;   // by section: its folders
  unsigned browser_tree_for_ = ~0u;    // the version of `anims_` the trees were made from
  std::vector<std::vector<size_t>> browser_matches_;   // by section, by folder: clips the browser offers
  size_t browser_section_matches_[kClipSections] = {};
  size_t browser_matching_ = 0;        // of every clip, how many it offers
  ActorRig browser_rig_;               // what fits the actor it offers clips for (Host::RigOf)
  uint64_t browser_rig_soldier_ = 0;   // his soldier, when it was asked
  double browser_rig_at_ = -1;         // ImGui time it was asked
  unsigned browser_rig_version_ = 0;   // counts the times it changed
  std::map<std::string, int> browser_travels_;   // Host::ClipTravels, by path, asked once a clip
  std::map<std::string, std::string> clip_titles_;   // TitleOf: clips by path
  unsigned clip_titles_for_ = ~0u;                   // the anims_version_ they were made for
  std::vector<size_t> browser_rows_;   // of anims_.shown: the clips the list shows
  std::string browser_rows_for_;       // the search and folder those rows were found for
  unsigned browser_rows_version_ = ~0u;
  uint64_t browser_pending_clip_ = 0;  // OpenBrowser's clip, chosen once the clips are there

  // wardrobe_ui.cpp: the store (OpenWardrobe). Its left column chooses what its list shows: the person (its model and
  // look), what it wears, a category of clothes, hair and body, or a theme of the game's people's gear.
  enum class WardrobeView { Person, Wearing, Category, Theme };
  void DrawWardrobe();
  // Shows a view (`index`: its category or theme), as a click on its row does, and brings the camera to the part of
  // the actor it dresses.
  void ShowWardrobe(WardrobeView view, int index);
  // The rows of its list and the counts beside its views, found again when the wardrobe, the actor's body, the
  // source, the search or the view changed.
  void PrepareWardrobe(const WardrobeData& data, Sex sex);
  // `bare`: why the categories of covering clothes are dimmed (the actor's person has no body under its clothes);
  // "" when they are not.
  void DrawWardrobeViews(const WardrobeData& data, Sex sex, int wearing, const std::string& bare, float width);
  void DrawGarmentRows(const WardrobeData& data, const Item& actor, const WardrobeNow* now, Sex sex, float width);
  void DrawGarmentChips(const WardrobeData& data, const Item& actor, const WardrobeNow* now, ImVec2 min, ImVec2 max);
  void DrawWearingRows(const WardrobeData& data, const Item& actor, const WardrobeNowPtr& held, float width);
  void DrawPersonView(const Item& actor, const WardrobeNow* now, ImVec2 min, ImVec2 max);
  // `lead_row`: Dress like <lead> has a row of buttons of its own, above the others (they leave it no room).
  void DrawWardrobeFooter(const Item& actor, const WardrobeNow* now, ImVec2 min, ImVec2 max, bool lead_row);
  // The store's edits of the film's actor `item_id`, each one undo step named for it.
  void PutOnPiece(int item_id, const WardrobeData& data, const WardrobePiece& piece);
  void RestOnPiece(int item_id, const WardrobePiece& piece);
  DressPiece rested_on_;           // the piece under the mouse in the dressing window, whose it would be, since when
  int rested_for_ = 0;             // and when it was last seen there
  double rested_since_ = 0, rested_last_ = 0;
  bool rest_told_ = false;
  void TakeOffPiece(int item_id, const WardrobeData& data, const DressPiece& piece);
  void TakeOffOwn(int item_id, const WardrobeData& data, uint32_t item);
  void PutBackOwn(int item_id, const WardrobeData& data, uint32_t item);
  void ChangePerson(int item_id, const SoldierKind& kind);
  void ChangeLook(int item_id, int look);
  // The camera to a part of it (Host::FrameDress), and the actor to the store or back (Host::GoToStore).
  void FrameWardrobe(int item_id, DressView view, bool quiet);
  float WardrobeAcross() const;
  void StoreTrip(int item_id, bool go);
  // The actor's list made what the character the person plays wears now (Host::DressLikeLead), one undo step.
  void DressLikeTheLead(int item_id);
  // The C Actor the store's actions are for: the window's, else the picked or shown actor when it is one; 0 none.
  int WardrobeActor() const;
  // The body the store shows clothes for when the host has not said: by the model's name (a_f_..., Lucia).
  static Sex SexOfModel(const std::string& kit);
  // "C Actor N": the first such name no actor of the shot has, as a new C Actor and a copy of one are named.
  static std::string FreeCustomActorName(const Shot& shot);
  bool wardrobe_open_ = false;
  bool wardrobe_focus_ = false;        // it comes to the front in its next frame
  int wardrobe_item_ = 0;              // the actor it dresses
  WardrobeView wardrobe_view_ = WardrobeView::Wearing;
  int wardrobe_index_ = -1;            // the category or the theme it shows
  int wardrobe_source_ = 0;            // 0 the store's (the game's catalog), 1 gear (what the game's people wear), 2 both
  std::string wardrobe_search_;
  int wardrobe_garment_ = -1;          // of the data's garments: the one chosen, whose pieces the chips show
  float wardrobe_left_ = -1;           // the window's left edge as last drawn (-1: not drawn since it opened)
  int wardrobe_listed_ = 0;
  WardrobePtr wardrobe_data_;          // as the host last gave it: held, so that the rows found in it stay good
  std::vector<int> wardrobe_rows_;     // of the data's garments: those the list shows
  std::vector<int> wardrobe_counts_;   // by category: the garments the search leaves
  std::vector<int> wardrobe_present_;  // by category: the garments there are with no search (0: none for this body)
  std::vector<int> wardrobe_theme_counts_;
  std::vector<int> wardrobe_theme_present_;
  std::string wardrobe_rows_for_;      // the data, body, source, search and view the rows were found for
  std::string wardrobe_base_for_;      // the data, body and source the counts with no search were found for
  std::vector<SoldierKind> wardrobe_people_;   // the host's kinds, for the Person view; the C Actor's left out
  double wardrobe_people_at_ = -1;     // ImGui time they were read
  std::vector<int> wardrobe_people_rows_;      // of wardrobe_people_, as listed; kSuggestedRow and kEveryoneRow head the parts
  std::string wardrobe_people_rows_for_;       // the search those rows were found for; "" when the people changed
  std::string wardrobe_person_;        // the kit of the person chosen on the Person view
  std::string wardrobe_note_;          // wardrobe_note()
  struct WearingRow {
    enum class State { Worn, Coming, Refused, Own, Hair, TakenOff };
    uint32_t item = 0;
    uint32_t pack = kDefaultPack;
    std::string name;
    int category = -1;
    State state = State::Worn;
    bool listed = false;   // on the film's list (Item::dress): taking it off takes it off that list
  };
  struct WearingCache {
    uint64_t doc_serial = 0;
    uint64_t doc_rev = ~0ull;
    int shot_index = -1;
    int actor_id = 0;
    const WardrobeData* data = nullptr;
    WardrobeNowPtr now;
    int wearing_count = 0;
    std::vector<WearingRow> rows;
    bool valid = false;
  };
  WearingCache wearing_cache_;
  const std::vector<WearingRow>& CachedWearingRows(const WardrobeData& data, const Item& actor, const WardrobeNowPtr& held,
                                                   int* wearing_count = nullptr);

  std::vector<Knob> popouts_;          // open windows of their own, the front one last; Count: the browser
  // The store's place among them (wardrobe_ui.cpp), past the knobs and the browser: Esc closes the window opened last.
  static constexpr Knob kStoreWindow = static_cast<Knob>(static_cast<int>(Knob::Count) + 1);
  bool settings_open_[static_cast<size_t>(Knob::Count)] = {};
  ImVec2 settings_anchor_[static_cast<size_t>(Knob::Count)] = {};
  Knob settings_focus_ = Knob::Count;  // the settings window to bring to the front next frame
  // The middle of each effect's settings button on its page, and the frame (motion_frame_) it was
  // last seen in: the effect's window grows out of it as it opens.
  ImVec2 settings_button_[static_cast<size_t>(Knob::Count)] = {};
  int settings_button_frame_[static_cast<size_t>(Knob::Count)] = {};
  bool settings_from_button_[static_cast<size_t>(Knob::Count)] = {};   // its button opened it, last time

  // The windows of their own as they open, by Dear ImGui's id of each window.
  struct PopOutOpening {
    float seconds = kOpenSeconds;      // since it began to open (core/motion.h OpeningTime)
    bool from_button = false;          // it grows out of `from`, the button that opened it
    ImVec2 from;
    ImVec2 anchor;                     // where it was last told to open
    std::string name;                  // its id without "##"
    Rect content;                      // where its own rows go, this frame
    int first_vertex = 0;              // the first point it drew after its frame and title
  };
  struct BoxMap {
    std::map<std::string, Rect> map;
    bool enabled = false;
    Rect scenes_list{};
    Rect sink{};
    Rect& operator[](const std::string& key) {
      if (enabled) return map[key];
      return key == "scenes:list" ? scenes_list : sink;
    }
    Rect& operator[](const char* key) {
      if (enabled) return map[key];
      return key && std::strcmp(key, "scenes:list") == 0 ? scenes_list : sink;
    }
    void clear() {
      if (!map.empty()) map.clear();
      scenes_list = Rect{};
    }
  };
  struct UiUndoStep {
    bool playhead = false;
    int before = 0;
    int after = 0;
  };
  std::vector<UiUndoStep> ui_undo_;
  std::vector<UiUndoStep> ui_redo_;
  uint64_t ui_undo_film_ = 0;
  int ui_undo_shot_ = -1;
  uint64_t ui_undo_rev_ = 0;
  int ui_undo_playhead_ = 0;
  bool ui_undo_scrub_ = false;
  bool ui_undo_applying_ = false;
  void TrackPlayheadUndo();
  void SyncPlayheadUndo();
  bool CanUndoAny() const;
  bool CanRedoAny() const;
  std::string UndoLabelAny() const;
  std::string RedoLabelAny() const;

  bool record_boxes_ = false;
  std::unordered_map<ImGuiID, PopOutOpening> openings_;
  std::map<std::string, Spill> spills_;   // popout_spills()
  BoxMap boxes_;                          // boxes(): populated only when record_boxes_ is true
  // Notes where the last item drawn stood, under `name` (boxes()).
  void NoteBox(const std::string& name);
};

}  // namespace gta6d::ui
