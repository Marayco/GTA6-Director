#pragma once

// The director in the game: the film being made, the editor that shows it, and what plays it.
//
// The film is one timeline with cameras and their keys (core/film.h). The camera in use flies
// through its keys (core/camera_track.h) whenever the playhead moves while the person looks through
// it, and while Play cinematic plays. The flight's step on the game's script thread (plugin/fly.h)
// moves a playing film on, so the camera moves as smoothly as it is flown.
//
// The film's actors are peds this director makes (plugin/actors.h), kept on the marks the film
// gives them.
//
// The editor (ui/director_ui.h) is drawn on the thread that presents the game's frames.
//
// Every function here may be called from any thread.

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/dress.h"
#include "core/drive.h"
#include "core/film.h"
#include "core/left_behind.h"
#include "core/path_preview.h"
#include "core/places.h"
#include "core/pose_track.h"
#include "core/sync_watch.h"
#include "core/walk_plan.h"
#include "core/wardrobe_data.h"
#include "plugin/record.h"
#include "ui/director_ui.h"

namespace gta6d::director {

// Once, before script_tick::Install: the film's steps join the game's frames.
void Init();
// Stops playing, takes the film's peds out of the game. Before script_tick::Remove.
void Shutdown();
// What this plugin could not take out of the game as it goes, written for the next one, which takes it out
// once its scripts run (core/left_behind.h). Nothing written when it is empty.
void LeaveBehind(const std::vector<LeftEntity>& left, const LeftGame& game = {});
// What the game still has of this plugin: nothing once Shutdown's and the flight's last jobs have run. Asked when no
// script is in the plugin any more (script_tick::Remove).
LeftGame StillHeld();
// --- record mode (plugin/free_camera.h StartRecording, StopRecording) ---
// The editor asked for a take (its Record button, an actor's Record path); true once for each ask, with
// whether the editor stays on screen through it (Show director) in `shown`.
bool TakeRecordRequest(bool* shown);
// The take that came back last waits for Keep or Discard (ui::Host::TakeState); `asking` false when none does.
ui::TakeNow TakeQuestion();
// Keep: the take stays as it is and the question goes. Discard: the film goes back to what it was before the
// take (core/film.h Retract), the playhead to where the take began. False, with why, when it cannot be done.
bool AnswerTake(bool keep, std::string* said);
// The next take, when it starts within a few seconds, is this actor's (an item of the film).
void RecordTakeFor(int item);
// A take starts: the film stops, and whose take it is and where on the timeline it begins are settled.
void RecordingStarted();
// The actor the take under way is for; 0 for a camera's take, or none.
int TakeActor();
// An actor's take is played from its place: the person's character is put where the actor stands, as
// it faces, and the actor's ped waits out of sight where the character stood. True, and nothing done,
// for a camera's take. False with the reason when it could not be done (the take is recorded all the same,
// from where the character is).
bool StepIntoTheActor(std::string* why);
// Whether the actor asked for, if any, can have a path recorded at the playhead (core/record_path.h WhyNoPath); else why not.
bool MayRecordPath(std::string* why);
// The count before an actor's path is over: whoever walked off meanwhile is put back where it begins, facing as they do.
void BackToTheActorsPlace();
// From here on the recorder runs; and the film's other people and vehicles play along, where that is allowed.
void PathRuns();
// Whether they do (`record along on|off`): off until it was seen in the game. `on`: 0 or 1 to say so, below 0 only asks.
bool PlayAlong(int on = -1);
// What the person is told on the screen as an actor's path is counted down to and in its first seconds; empty for nothing.
std::string PathNote(int count, double seconds);
// And back: the character where it stood, the actor's ped in its place and drawn as it was.
void StepOutOfTheActor();
// What was recorded goes onto the timeline. An actor's take: on its track from the frame the take began
// at, played by the game along the way the person's character went. Else the person played (the Record
// button): the vehicle they drove gets the drive, or, on foot all along, an actor in their place gets the
// walk; one bar, and the film is as long as the recording (core/recording.h). Returns the item it went
// to; 0 with the reason for none.
int AddTake(const record::Played& played, std::string* error);
// The keys of an actor's takes, in the order of its walks (walks drawn by hand left out): for `record keys`.
std::vector<std::vector<BodyKey>> TakesOf(int item);
// A take ended with nothing kept (the plugin goes).
void TakeDropped();

// A flight has started: the camera starts where it is, not where the film was left.
void FlightStarted();
// The free camera is left: the film stops, the world runs at its own speed, the player is drawn, and the
// police and the enemies are as before the camera (plugin/hunt.h).
void FlightEnded(bool for_a_recording = false);
// Called once the flight has ended and no tick of the director's comes any more: whoever stood still for one is let go.
void TicksEnded();
// The camera could not come back after a recording: the game has its clock and its police back as after any flight, with the
// next tick. One switched on later sets the film's clock again (FlightStarted).
void CameraStaysOff();

// A small copy of the picture, taken in passing: what a scene looks like as it plays, for its preview.
struct ScrubCaptureRequest {
  bool want = false;
  uint64_t doc_serial = 0;
  uint64_t doc_revision = 0;
  int camera_id = 0;
  int frame = -1;
  uint32_t width = 0;
  uint32_t height = 0;
  uint64_t pass_id = 0;
  int sweep_from = -1;
};

// One frame of the editor, inside a Dear ImGui frame on the presenting thread.
struct FrameArgs {
  bool* retain_picture = nullptr;
  PathPreview* path_frames = nullptr;
  ImTextureID path_sheet = nullptr;
  float width = 0;
  float height = 0;
  float scale = 1.0f;
  float dt = 0;
  ImTextureID picture = nullptr;
  float picture_aspect = 16.0f / 9.0f;
  ImTextureID portraits = nullptr;
  ImTextureID vehicle_previews = nullptr;
  ImTextureID ram_preview = nullptr;
  ImTextureID stills = nullptr;             // overlay::SetStillSheet
  ImDrawCallback marks_pass = nullptr;   // draws the MarksFrame it is given over the picture; null: the editor does
  ScrubCaptureRequest* scrub_capture = nullptr;
  // A take recorded with the editor shown (Show director): the editor is drawn over the game the person
  // plays, listens to nothing and changes nothing until the take ends.
  bool recording = false;
  double recording_seconds = 0;
  std::string recording_note;
  std::string recording_stop;   // the key that ends it
  int recording_count = 0;      // the seconds still to go before it begins; 0 once it runs
};
// A fault inside the editor (an access violation: a bug of its own) is caught below the director's
// lock, so the lock is let go. The editor that faulted is put aside, never touched again, and the
// next frame makes a new one on the same film. Returns the fault's code, 0 when the editor ran
// through; after a fault the Dear ImGui frame still has the editor's windows open.
uint32_t Frame(const ui::Fonts& fonts, const FrameArgs& args);
// For a test (`ui fault`): the editor's next frame faults inside a window of its own.
void FaultNextFrame();
// True while a text field of the editor has the keyboard: letters are letters then.
bool Typing();
// The editor asked for the camera to be flown again (its Fly button). Read once.
bool TakeFlyRequest();
// Where the editor showed the game's picture in the last frame.
void Monitor(float* x, float* y, float* w, float* h);
// The page the editor shows: "camera", "look", "world", "light", "actor" or "vehicle".
bool ShowPage(const std::string& name, std::string* error);
std::string PageName();
// Runs one of the editor's actions by its id (the command palette's), on its next frame.
bool RunAction(const std::string& id, std::string* error);
// What the editor said last in its notices.
std::string LastNotice();

// Keys the camera in use at the playhead with what the flown camera sees.
bool KeyHere(std::string* error);
// A video, the queue or a still is under way, and what of them: no take starts then.
bool ExportUnderWay(std::string* what);
// Said by the editor in its next frame.
void Tell(const std::string& text, int level);
bool UnkeyLast(std::string* error);
// Takes the film's last change back, whether the editor is shown or not; `what`: what it was called.
bool UndoHere(std::string* what, std::string* error);
// Sets the camera in use to "own", "watch", "follow", or "eyes" targeting `subject` (actor or vehicle item; 0 for none).
bool SetRig(const std::string& mode, int subject, std::string* error);
// Looks through the camera and plays its path once, first key to last.
bool PlayCinematic(std::string* error);
bool Stop();   // false while a still or a video is made: it is of the film as it was
// Plays, or pauses where it is. Returns whether the film plays now.
bool TogglePlay();
bool SetSpeed(float speed, std::string* error);
// The least the world moves in a frame while it stands (frozen, or a held moment), in seconds, from a ten-millionth
// to a thousandth, to measure what the game makes of it (film stand <seconds>). 0: as core/stand_step.h has it, which
// it is unless set by hand. False for a value out of that range.
bool SetStillStep(float seconds);
// Whether a playing film's world is told each of its steps, a frame before it makes it (`film steps on|off`).
void LeadTheCamera(bool on);
// The film's own explosions and lightning (core/world_blasts.h PlaceBlast): one put in, taken out, and all there are as text.
bool PlaceAFilmsBlast(int frame, int kind, const float at[3], float size, std::string* error);
bool RemoveAFilmsBlast(int index, std::string* error);
std::string FilmsBlasts();
bool PlaceAFilmsEffect(int frame, const std::string& preset, const float at[3], float scale, int duration, int attach_item, std::string* error);
bool RemoveAFilmsEffect(int effect_id, std::string* error);
std::string FilmsEffects();
void WatchFrames(int count);
void TellTheFrames(bool on);
float StillStep();
// How much of the world's time runs when the film makes a ped or vehicle while the world stands (so the game draws it):
// 0 to 5 seconds.
bool SetRevealSeconds(float seconds);
float RevealSeconds();
// film idle run|stand: whether the world runs while the film stands (core/world_time.h; it stands by default).
void SetIdleWorldRuns(bool runs);
bool IdleWorldRuns();
// film stands on|off: whether who only stands does so by the film's time (core/standing.h; on), or as the game has it.
void SetStandsByTheFilm(bool on);
bool StandsByTheFilm();
// Whether the world's time stood at the last tick, and how much of it the director has let run (milliseconds).
bool WorldStoodLast();
double WorldMs();
// What the game's process reads a second, more than how much of it is taken for the loading of a place, and for how many
// seconds it has been less (core/place_loading.h).
struct PlaceReads {
  double rate = 0, loads = 0, calm = 0;
};
PlaceReads PlaceReadsNow();
// The editor's knobs by name, for commands: what each is now, and whether the game can change it.
struct KnobNow {
  std::string name;
  bool has = false;
  float value = 0;
};
std::vector<KnobNow> Knobs();
// The doors that break in the film (core/world_doors.h DoorBreaks), and how each is now: for a trial.
std::string DoorBreaksNow();
bool SetKnob(const std::string& name, float value, std::string* error);
// A key of the shot's look at a frame ("dof-focus", "dof-blur", "exposure", "fade": core/look_track.h);
// no value takes the key at that frame away.
bool SetLookKey(const std::string& channel, int frame, const float* value, std::string* error);
// Whether the view is the film's camera while the film stands (Document::looking_through).
void SetLookingThrough(bool on);
// Takes the free camera to a place on the map (plugin/travel.h), stopping playback and detaching
// from the film camera first so the path cannot snap the camera back while the destination streams in.
bool GoToPlace(const Place& place, std::string* error);

struct State {
  int fps = 0;
  int length = 0;              // frames
  int playhead = 0;
  double time = 0;             // frames, with the part of one played
  bool playing = false;
  bool paused = false;
  bool cinematic = false;
  float speed = 1.0f;
  bool looking_through = false;
  int camera = 0;              // id of the camera in use
  std::string camera_name;
  int cameras = 0;
  int actors = 0;              // actors of the film
  int cast = 0;                // of them, those whose ped stands in the game
  std::vector<int> keys;       // of the camera in use
  float world_speed = 1.0f;
  double frozen_at = -1;       // the timeline's Freeze: the moment the scene stands at; negative: none
  bool held = false;           // paused or frozen at the moment the game played it to (core/held_moment.h)
  // Lines into the world (the pointer's ground): answered by the game, answered from what was kept,
  // not answered in time, and of those the ones answered from the last floor found.
  uint64_t rays_cast = 0, rays_kept = 0, rays_late = 0, rays_guessed = 0;
  uint64_t ticks = 0;          // steps of the film on the game's script thread
  uint64_t ticks_skipped = 0;  // ... that found the editor drawing and left their time to the next
  uint64_t placed = 0;         // times the film put the camera somewhere
};
State Get();
bool SetPlayhead(int frame, std::string* error);
// The timeline's Freeze at the playhead, or none (Document::Freeze).
void Freeze(bool on);
// Pauses a playing film; a standing one stays as it is (film pause).
void Pause();
bool Play(std::string* error);
bool Unkey(int frame, std::string* error);
bool SetLength(int frames, std::string* error);
// The saved films by their names (core/film_projects.h FindFilm): "Night watch", or "Military/Night watch" for one in a project.
// A copy of the open film under a new name. Its project is made when it is not there yet.
// When `overwrite` is true, replaces an existing file at that path; when `bind_open` is true,
// also marks the open document saved and binds its file path to the saved copy.
bool SaveSceneCopy(const std::string& name, std::string* path, std::string* error, bool overwrite = false,
                   bool bind_open = false);
// Builds and saves a self-contained replay film (`.gta6film` + `.g6move` + optional `.wav` sidecar)
// from a retroactive recording snapshot completely off-document so gameplay and any open film stay untouched.
bool SaveStandaloneTake(const record::Played& recorded, const std::string& name, const std::vector<int16_t>& stereo_pcm,
                        std::string* path, std::string* wav_path, std::string* error);
// One in place of the open film. Not over changes that are not saved.
bool OpenScene(const std::string& name, std::string* error);
// All of them, and the file of the open one.
FilmList SavedScenes(std::string* open);
// One to another project, which is made when it is not there yet; empty for none. `said`: what was done, or why not.
bool MoveScene(const std::string& name, const std::string& project, std::string* said);
bool SetBokeh(float radius, float highlights, float blades, std::string* error);
// A new, empty film; its peds go out of the game.
void Clear();

// The film's actors whose peds are in the game.
std::vector<ui::ActorInfo> Actors();
// Where the film has those of its people who are in the scene now, within `within` metres of a place: the middles of their bodies.
// And what its recordings kept of the insides of buildings (core/place_state.h).
void PeopleAround(const float place[3], float within, std::vector<std::array<float, 3>>* people, std::vector<WorldPlace>* recorded);
// By command: a new actor of the film, a ped of this model with its feet at `place` (the director's
// space), facing `degrees`. Returns the actor's item, 0 with the reason. The ped comes over the
// next frames.
int AddActor(const std::string& model, const float place[3], float degrees, std::string* error);
bool MoveActor(int item, const float place[3], const float* degrees, std::string* error);
// The Actor page's Aim at: another actor, a vehicle or a camera of the shot; 0 for none. One undo step.
bool SetAimTarget(int item, int target, std::string* error);
// The track's eye: an item hidden in the picture (it stays in the film). One undo step.
bool SetHidden(int item, bool hidden, std::string* error);
bool RemoveActor(int item, std::string* error);
// By command: the film's actor `item` gets a walk from `start` (a frame) through the points, as drawn
// with the walk tool; its walks are settled as the editor settles them. And all its walks go.
bool AddWalk(int item, const Walk& walk, std::string* error);
bool ClearWalks(int item, std::string* error);
// By command: a vehicle of the film's (a model of data/vehicles.txt, its plain version) on the ground at
// `place`, facing `degrees`; its item, 0 with the reason. The film's vehicle `item` gets a drive through
// the points, as drawn with the drive tool, settled among its drives; all its drives go; it goes itself.
int AddVehicle(const std::string& model, const float place[3], float degrees, std::string* error);
// The film's vehicles as they stand in the shot, for `film state`: each with its drives.
struct FilmDrive {
  std::string name;
  int start = 0;      // frames
  int frames = 0;
  double metres = 0;
  bool take = false;  // a recording, not a drawn one
};
struct FilmVehicle {
  int item = 0;
  std::string name;
  uint64_t vehicle = 0;   // the fleet's id (`car list`); 0 while the game makes it
  float position[3] = {};
  float heading = 0;      // degrees
  std::vector<FilmDrive> drives;
  std::vector<int> explodes;   // the frames of its Explode cues
  bool wrecked = false;        // blown up now
};
std::vector<FilmVehicle> FilmVehicles();
// A vehicle's Explode cue at `frame` (core/vehicle_cue.h), added or taken away, each one undo step; the
// editor edits them in the film itself.
bool AddVehicleCue(int item, int frame, std::string* error);
// A vehicle's switches set by words (core/vehicle_switches.h SwitchByWords), as one undo step.
bool SwitchVehicle(int item, const std::vector<std::string>& words, std::string* error);
// Customise (core/vehicle_shop.h): what the game's mod shop offers the film's vehicle `item` (the first ask starts the
// read; ready some ticks later) and its look; and one part of its look changed, one undo step (`part` 0: the slot
// left empty). Not before its look has been read from the game.
VehicleShopPtr ShopFor(int item, std::vector<VehiclePart>* look);
// A new one of the film's vehicle `item` in its place, or asked for again when the game did not make it (Refresh).
bool RefreshVehicle(int item, std::string* error);
bool CustomiseVehicle(int item, uint32_t slot, uint32_t part, std::string* error);
bool RemoveVehicleCue(int item, int frame, std::string* error);
// A drawn drive for a vehicle of the film, one undo step. `rolling`: the drive is at speed where it begins (1),
// where it ends (2), both (3) or neither (0); -1 for what its kind's new drives have (a plane's both, as the
// editor draws them).
bool AddDrive(int item, const Drive& drive, int rolling, std::string* error);
// By command: the film's actor `actor` on a seat of the film's vehicle `vehicle` (core/ride.h: 0 the
// driver's) from frame `from` on, until frame `until` (below 0: to the end); a vehicle of 0 puts it on foot.
// And who rides where, for the film's state.
bool SeatActorBy(int actor, int vehicle, int seat, int from, int until, std::string* error);
// One more ride after the actor's last (core/ride.h RideAgain).
bool RideAgainBy(int actor, int vehicle, int seat, int from, int until, std::string* error);
// By command: the film's actor `actor` on a spot of the film's vehicle `vehicle` (core/car_perch.h: "hood", "roof"...);
// a vehicle of 0 takes it off. And the spots a vehicle has now, as JSON, for `perch spots`.
bool PerchActorBy(int actor, int vehicle, const std::string& spot, std::string* error);
// What an actor does under their clips for the whole film (core/underneath.h), empty for nothing; and whether the clip that begins
// at `start` plays on the upper body alone.
bool UnderBy(int actor, const std::string& path, std::string* error);
bool ClipOverBy(int actor, int start, bool upper_body, std::string* error);
// An actor posed by hand (core/pose_track.h) at the playhead: "turn" a joint (3 numbers, 6 with the hips' move), "drag" one
// to a place, "key", "unkey", "mirror" the whole pose, "off" for a joint or all of it.
bool PoseBy(int actor, const std::string& what, const std::string& joint, const float* numbers, int count, std::string* error);
// Where its joints are now; asked for the first time, they are read in the next tick.
bool JointsBy(int actor, PosedBody* body, std::string* error);
// An actor at the playhead brought onto what it sits or leans on (core/seat_fit.h), or one limb of it out of what it goes
// through ("right shin"). Begun here; FitAnswer says so once it is done, with what the editor says of it.
bool FitBy(int actor, const std::string& limb, uint64_t* fit, std::string* error);
bool FitAnswer(uint64_t fit, std::string* said, bool* good);
// The limbs of an actor that go through something now, and in `unseen` a prop under it without collision, which no line can
// find (empty: none). Waits for the game's lines, a few a tick.
struct LimbSeen {
  std::string limb, into;
  float depth = 0;   // metres
  float at[3] = {};
};
bool LimbsBy(int actor, std::vector<LimbSeen>* limbs, std::string* unseen, std::string* error);
std::vector<int> ActorsInShot();
// A prop in an actor's hand (core/hand_props.h; an empty key: nothing), and cash on the floor around it.
bool HoldBy(int actor, bool left, const std::string& key, std::string* error);
bool CashBy(int actor, int count, std::string* error);
// A hand's fit for a prop tried in the game until the plugin goes (an empty bone: the list's own again).
void TryFit(const std::string& key, bool left, const std::string& bone, const float offset[3], const float rotation[3]);
std::string PerchState(int vehicle);
// By command: a prop of the scene (core/scene_props.h), any object of the game by its model's name, its foot at `place`;
// its item, 0 with the reason. One changed, and one removed, each one undo step.
int AddProp(const std::string& model, const float place[3], float degrees, std::string* error);
bool ChangeProp(int item, const char* label, const std::function<void(Item*)>& change, std::string* error);
bool RemoveProp(int item, std::string* error);
// By command: the film's overlays (core/overlays.h). As they are, with the playhead's frame, how many are drawn there and
// what keeps them from it; a new one, its first frame below 0 for the playhead's and its frames 0 for as long as its look
// is; one as it is now to be, and one removed, each one undo step.
struct FilmOverlays {
  std::vector<Overlay> overlays;
  double frame = 0;
  int drawn = 0;
  std::string problem;
};
FilmOverlays Overlays();
int AddOverlay(const ReadyOverlay& ready, int first, int frames, std::string* error);
bool PutOverlay(const char* label, const Overlay& overlay, std::string* error);
bool RemoveOverlay(int item, std::string* error);
struct FilmRide {
  int actor = 0;
  int vehicle = 0;        // the vehicle's item
  int seat = 0;
  int from = 0;
  int until = -1;         // the frame it gets out at; -1: it rides to the end
  std::string state;      // "on foot" (before its frame, or its vehicle is not there), "waiting", "getting in", "in",
                          // "finding the seats", "getting out"
  std::string problem;    // why it is not in a seat the film gives it
};
std::vector<FilmRide> FilmRides();
// The actors with a recording's gun or a death (core/gunplay.h), for the film's state: what they do now.
struct FilmGun {
  int actor = 0;
  int aims = 0;
  int shots = 0;
  uint32_t holds = 0;     // what the gun has in its hand at the playhead (0: nothing)
  int dies_at = -1;
  int killed_by = 0;
  bool fighting = false;  // in an aim that is the game's own fight
  bool aiming = false;    // in one that is held
  bool dead = false;
  std::string fall;       // of one who is dead: "recorded", "kept" from an earlier pass, or "game"
};
std::vector<FilmGun> FilmGuns();
// Whether an aim the film is played into is the game's own fight, or held on its target like the others, with the person's
// shots as bullets at their frames (core/gunplay.h AimToPlay): to compare the two in the game.
void AimsFight(bool on);
// An actor's gun and death edited by hand, one undo step (film gun ...): `what` is held (from `frame` it holds
// `weapon`), aim (from `frame` to `until` at the actor `target`), shot (at `frame`, at `target`), dies (at
// `frame`, shot by `target`), lives, or off (no gun).
bool EditGun(int item, const std::string& what, int frame, int until, int target, uint32_t weapon, std::string* error);
// How many seats the cabin of each vehicle model has, as far as it was found out (KeepSeats).
std::vector<std::pair<std::string, int>> CabinSeatsFound();
bool ClearDrives(int item, std::string* error);
bool RemoveVehicle(int item, std::string* error);
// By command: a light of the film's own (core/own_light.h) at `place`, or in front of the camera for
// none; its item, 0 with `error`. And what one is like: `what` is "on" or "off" (a key at the
// playhead), "move" (three numbers), "colour" (a name or six hex digits), "bright" (0 to 100),
// "reach" (metres), "follow" (an actor or a vehicle, or "none"), "shape" ("point", "spot" or "softbox"),
// "aim" (an actor or a vehicle, or two angles), "cone", "edge", "size", "shadows" or "remove"; and by the names of the Light
// page's rows: "preset" (a word of core/light_preset.h), "intensity" and "range" (percent), "hue", "saturation", "inner",
// "outer", "rotate", "size" (one side), "snap" (to the camera) and "default". A new light has a preset, or without one is a
// point light.
int AddLight(const float* place, LightPreset preset, std::string* error);
std::vector<Item> FilmLights();   // the film's own, as they are without their keys
bool SetLight(int item, const std::string& what, const std::vector<std::string>& values, std::string* error);
// The film's LUT (core/cube_lut.h) from a .cube file, or none for an empty path.
bool SetLut(const std::string& file, std::string* error);
// By command: the film's actor `item` plays a scene now, as from the animation browser. `words` are
// its scenario ("0x77D283F2"), its path, or words of its name; "off" has the actor stand again.
bool PlayScene(int item, const std::string& words, std::string* error);
// film scene <item> clip <start> <frames> <words...>: a scene clip on the actor's track.
bool AddSceneClip(int item, int start, int frames, const std::string& words, std::string* error);
// film scene <item> unclip <start>: the scene clip of the actor that begins at that frame goes (one undo step).
bool RemoveSceneClip(int item, int start, std::string* error);
// The ease in (way_in) or out of an actor's scene clip that begins at `start` (core/scene_ease.h), as an edit of the film.
bool SetSceneEase(int item, int start, bool way_in, bool on, std::string* error);
// Two of the film's actors begin an act with each other (core/duo_acts.h: "fight", "chase"), the
// first with its first part; and the act an actor is in ends, for both. False, with the reason.
bool PlayAct(int first, int second, const std::string& id, std::string* error);
bool StopAct(int item, std::string* error);
// What each of the film's actors was told to play, and how the game took it.
struct SceneNow {
  int item = 0;
  uint32_t scene = 0;      // 0: none
  std::string name;
  const char* way = "";    // "place", "seat", or "" while it is on its way in or was refused
  bool plays = false;      // the game took it
  bool refused = false;    // the game took the last one asked neither way
  std::string act;         // the act with another it is in ("" for none), the other's item, and
  int act_with = 0;        // whether its ped was told its part
  bool act_told = false;
  int held = -1;           // what the game held of it at the last look: -1 not asked, 0 nothing, 1 its task, 2 in it
  int tells = 0;           // tells of it so far
  double since_tell_ms = 0;   // the world's time since the last tell
};
std::vector<SceneNow> SceneStates();

// --- C Actors (core/dress.h): actors dressed piece by piece, in the store or by command ---
// What can be worn (data/wardrobe.txt, read once when the plugin came); null when the plugin carries none.
WardrobePtr Wardrobe();
// Whether the film's C Actors are dressed here: the wardrobe was read and the game's routines are where it knows
// them. False, with why, when not.
bool CanDress(std::string* why);
// A C Actor as the film has it and as its ped wears it now (`dress <item> state`).
struct DressNow {
  std::string name;
  bool custom = false;
  std::string kit;              // its person: the model whose look (`outfit`) it wears under the list
  int outfit = 0;
  std::vector<DressPiece> dress;
  std::vector<uint32_t> undress;
  ui::WardrobeNowPtr now;       // as the store's window is shown it; null while the director has nothing to show
};
bool DressOf(int item, DressNow* out, std::string* error);
// Edits of a C Actor's list, each one undo step, as the store's window makes them: a piece put on (`pack` 0: the
// item's first piece; core/dress.h WithPiece); an item taken off (a piece of the list off it, or one of its person's
// own look into Item::undress; hair is never just taken off); one taken off put back on; both lists emptied; and
// whether the actor is a C Actor at all (off empties the lists: an ordinary actor wears its look).
bool WearPiece(int item, uint32_t piece_item, uint32_t pack, std::string* error);
bool TakeOffPiece(int item, uint32_t piece_item, std::string* error);
bool PutBackPiece(int item, uint32_t piece_item, std::string* error);
bool ClearDress(int item, std::string* error);
bool SetCustom(int item, bool custom, std::string* error);
// The list made what the character the person plays wears now (ui::Host::DressLikeLead), one undo step: the game's own
// shops and closets dress only the character, so what is chosen there comes onto a C Actor this way.
bool DressLikeLead(int item, std::string* error);
// What the character wears, as last read (while the film has a C Actor): each piece, and whether the wardrobe knows it.
struct LeadNow {
  std::string name;             // "Lucia", "Jason", "the character"; empty when not read
  int male = -1;
  struct Piece {
    uint32_t item = 0;
    bool known = false;         // the wardrobe has it: `piece` goes on a C Actor
    bool hair = false;          // hair stays the actor's own person's
    DressPiece piece;
    std::string name;
  };
  std::vector<Piece> pieces;
};
LeadNow LeadWears();
// The camera shows a part of the actor as a store does (core/dress.h DressCameraFor), where its ped stands now.
bool FrameDress(int item, DressView view, std::string* error);
// The store (ui::Host::GoToStore): the actor's ped there and the camera with it, or (go false) the ped back on its
// mark and the camera where it was. The film does not change.
bool GoToStore(int item, bool go, std::string* error);
ui::StoreNow StoreState();
// By command: a new C Actor whose person is a ped of this model, its feet at `place` (the director's space), facing
// `degrees`, named "C Actor N". Returns its item, 0 with the reason. Its ped comes over the next frames.
int AddCustomActor(const std::string& model, const float place[3], float degrees, std::string* error);

// File > Export video and Export still, for commands (the editor asks its host). An empty path is a
// file named by the clock in Documents\GTA6 Director. False, with the reason, when one is under way.
bool ExportVideo(const std::string& path, const ExportSettings& settings, std::string* error);

// The render queue (core/render_queue.h): the open film or saved films (by name, as above) added, the list, and what
// is done with it. The stretch each is made of is its own.
std::shared_ptr<const ui::QueueNow> Queue();
bool QueueOpenFilm(const ExportSettings& settings, std::string* said);
bool QueueFilms(const std::vector<std::string>& names, const ExportSettings& settings, std::string* said);
bool QueueDo(ui::QueueAct act, int id, std::string* error);
bool QueueOneVideo(bool on, const std::string& name);
bool QueueCrossfade(int id, double seconds);
ui::VideoNow VideoState();
void CancelVideo();
// `video warm <seconds>`: how long the world runs right before a video's first picture, 0 for not at all (to compare).
void VideoWarm(float seconds);
float VideoWarm();
// How many milliseconds earlier than it was recorded a video has the game's sound.
void VideoSoundLead(float ms);
float VideoSoundLead();
// `video steps on|off`: whether the world makes one exact step to each of a video's pictures (core/exact_step.h), or runs
// on slowly from one to the next as it did until 2026-12-22 (to compare the two).
void VideoBySteps(bool on);
bool VideoBySteps();
// `sync start|stop|state|save`: how far each of the film's people, vehicles and clips is from where the film has it, tick
// by tick while it runs (core/sync_watch.h).
struct SyncNow {
  struct One {
    int item;
    char kind;
    SyncOff off;
  };
  bool on = false;
  size_t rows = 0;
  std::vector<One> offs;
};
void SyncWatchOn(bool on);
SyncNow SyncState();
std::string SyncCsv(bool pictures);
// `movement`: which of the film's actors have recorded movement (core/body_play.h) and how it plays now.
struct MovementNow {
  struct One {
    int item = 0;
    std::string name, file, state;   // of the file: "there", "loading", "missing"
    int track = 0;
    bool on = false;                 // switched to it
    bool now = false, placed = false, waits = false;
    bool limp = false;               // the game's physics have it though it is held, how often that began, and how often
    int limp_times = 0, limp_asks = 0;   // the game was asked to end it
    double seconds = 0;              // of its track
    float body = 0, upper = 0, face = 0;
    std::string why;                 // why it walks again all the same
  };
  std::vector<One> actors;
  uint64_t pictures_late = 0;        // a video's, made without the bodies' poses of their moment
};
MovementNow MovementState();
// Whether the street's people of a recording push what stands loose in their way as they are put along it. Off at first.
void SolidBodies(bool on);
// How many bodies there may be beside everybody's first, for those who change their clothes (core/dress_times.h); below 0: as many as
// the PC's memory lets.
void FurtherBodies(int most);
bool UseMovement(int item, bool on, std::string* error);
void CancelStill();
bool ExportStill(const std::string& path, const StillSettings& settings, std::string* error);
ui::StillNow StillState();

// The World page as it is, from any thread but the script's. False when the film was in use for all of `longest_ms`.
struct WorldNow {
  float hour = 0;
  bool clock_runs = true;
  float wetness = 0;
  std::string weather;   // the page's name for it
};
bool World(WorldNow* now, uint32_t longest_ms);

}  // namespace gta6d::director
