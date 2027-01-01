#include "plugin/game_window.h"
#include "plugin/free_camera.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>
#include <vector>

#include "core/director_keys.h"
#include "core/guarded_work.h"
#include "core/keymap.h"
#include "core/recording.h"
#include "core/recorded_scene.h"
#include "plugin/director.h"
#include "plugin/fly.h"
#include "plugin/game_input.h"
#include "plugin/games_cars.h"
#include "plugin/gamepad.h"
#include "plugin/keys.h"
#include "plugin/log.h"
#include "plugin/overlay.h"
#include "plugin/record.h"
#include "plugin/retro_record.h"
#include "plugin/reshade.h"
#include "plugin/script_tick.h"
#include "plugin/vehicles.h"

namespace gta6d::free_camera {
namespace {

std::mutex g_mutex;   // Enter and Leave, one at a time
bool g_supported = false;
std::atomic<bool> g_on{false};
std::atomic<bool> g_recording{false};   // record mode: the person plays while a take is recorded (changed under g_mutex)
uint64_t g_recording_since = 0;         // when it was started (GetTickCount64, under g_mutex)
// An actor's path begins after a count, in which the person stands in the actor's place already and looks round: when it is
// over (GetTickCount64, changed under g_mutex), 0 when none runs.
std::atomic<uint64_t> g_count_until{0};
constexpr int kCount = 3;   // seconds
std::atomic<uint64_t> g_presses{0};
std::atomic<uint64_t> g_open_at{0};     // the tick from which OpenOnceRunning opens it; 0: not asked
std::atomic<uint64_t> g_open_by{0};     // when that is forgotten (GetTickCount64)
constexpr uint64_t kTicksToOpen = 10;   // a few, so that the menu is gone
constexpr uint64_t kOpenWithinMs = 30000;
std::mutex g_text;
std::string g_last;
std::atomic<bool> g_leave_request{false};
HANDLE g_stop = nullptr;
std::thread g_watcher;

void Say(const std::string& text) {
  log::Line("key: %s", text.c_str());
  std::lock_guard<std::mutex> lock(g_text);
  g_last = text;
}

bool InFront() { return game_window::HasInputFocus(); }

bool Down(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

bool EnterLocked(std::string* error) {
  if (!g_supported) {
    *error = "the free camera needs the supported game build";
    return false;
  }
  retro_record::PauseForDirector();
  // The game's script function was not to be had when the plugin came: it may be by now.
  if (!script_tick::Get().hooked && !script_tick::Install(error)) return false;
  // Install the D3D12/Streamline/barrier hooks BEFORE taking input or waking director::Tick so
  // KinHook thread suspension and device probing never race with spawning, population hiding, or
  // raw-input hooks on the very first F2 open.
  std::string editor_error;
  const bool prepared = overlay::Prepare(&editor_error);
  fly::Stop();
  vehicles::PersonPlays(false);   // before the film's first tick has the one they drove back
  if (!fly::Start(error)) {
    vehicles::PersonPlays(true);
    return false;
  }
  // The flight has the raw input; the game's other ways to the mouse and the keys close now, and
  // its hold on the cursor is let go of.
  game_input::Block(true);
  g_on.store(true);
  director::FlightStarted();
  log::Line("free camera on");
  // The editor and its pointer come up with the free camera, and the right mouse button flies.
  const bool shown = prepared && overlay::Show(true, &editor_error);
  fly::Hold(shown);
  if (!shown) log::Line("free camera on without the editor: %s", editor_error.c_str());
  return true;
}

void LeaveLocked() {
  director::FlightEnded();
  fly::Stop();
  director::TicksEnded();
  overlay::DepthLens({});   // the director's lens goes with its camera
  game_input::Block(false);
  g_on.store(false);
  vehicles::PersonPlays(true);
  // The editor goes down with the free camera: outside it the keys are the game's.
  std::string editor_error;
  overlay::Show(false, &editor_error);
  log::Line("free camera off");
}

// The recorder's part of a recording: from here on what the person does is in it. With g_mutex held.
void BeginRecorded() {
  record::Begin();
  g_recording_since = GetTickCount64();
}

// The count before an actor's path is over.
void EndCount() {
  std::lock_guard<std::mutex> lock(g_mutex);
  const uint64_t until = g_count_until.load();
  if (until == 0 || GetTickCount64() < until || !g_recording.load()) return;
  director::BackToTheActorsPlace();
  BeginRecorded();
  g_count_until.store(0);
  director::PathRuns();
  log::Line("take: the count is over, it is recorded");
}

// One press of a director key. Everything but the free camera's own toggle and Record's key belongs to the
// free camera and does nothing while it is off: the game has those keys then. `shown` is for a take the
// editor asked for: 1 with the editor shown through it, 0 hidden; -1 (a key) as Settings says.
void Act(DirectorAction action, int shown = -1) {
  std::string error;
  if (action == DirectorAction::SaveRecent) {
    std::string queued;
    const bool done = retro_record::SaveAsync("", &queued, &error);
    Say(done ? ("saving recent replay clip: " + queued) : ("save recent clip failed: " + error));
    if (!done) director::Tell("Replay buffer: " + error + ".", 2);
    g_presses.fetch_add(1);
    return;
  }
  // Record starts a take from the flight and ends the one under way; the free camera's own key ends
  // one too (the person has the game's keys then, and that one is in their fingers).
  if (action == DirectorAction::Record || (action == DirectorAction::ToggleFreeCamera && g_recording.load())) {
    const bool stop = g_recording.load();
    bool from_the_game = false;
    if (!stop && shown < 0) {
      // Record's own key: Settings, Editor, While recording; Ask puts the editor's question up when the
      // editor is on screen, and records with it hidden when it is not.
      const RecordPress press = OnRecordKey(g_on.load(), overlay::Get().visible, keys::Get().record_director);
      if (press.ask) {
        const bool asked = director::RunAction("record", &error);
        Say(asked ? std::string("record: the editor asks Hide or Show director") : "record not asked: " + error);
        g_presses.fetch_add(1);
        return;
      }
      from_the_game = press.open;
      shown = press.shown ? 1 : 0;
    } else if (!stop && !g_on.load()) {
      return;
    }
    if (from_the_game) g_open_at.store(0);   // it would open the editor in the middle of the take
    const bool done = stop ? StopRecording(&error) : StartRecording(shown > 0, &error, from_the_game);
    Say(std::string(stop ? "take ended" : from_the_game ? "take started from the game" : "take started") + (done ? "" : " failed: " + error));
    // With the editor down it is on the screen as soon as that is up.
    if (!done && !stop && (from_the_game || overlay::Get().visible)) director::Tell("Not recording: " + error + ".", 2);
    g_presses.fetch_add(1);
    return;
  }
  if (action == DirectorAction::ToggleFreeCamera) {
    g_open_at.store(0);
    const bool on = g_on.load();
    const bool done = on ? Leave(&error) : Enter(&error);
    Say(std::string("free camera ") + (on ? "off" : "on") + (done ? "" : " failed: " + error));
    g_presses.fetch_add(1);
    return;
  }
  if (!g_on.load()) return;
  // Over the editor, the keys it uses itself are its own, and a key is placed only with the right
  // mouse button held (core/director_keys.h).
  const bool editor = overlay::Get().visible;
  const bool right = Down(VK_RBUTTON) || fly::Steering();
  if (!DirectorKeyActs(action, editor, editor && director::Typing(), right)) return;
  bool done = true;
  switch (action) {
    case DirectorAction::PlayPause:
      Say(director::TogglePlay() ? "film playing" : "film paused");
      break;
    case DirectorAction::PlaceKey:
      done = director::KeyHere(&error);
      if (done) Say("keyed the camera; " + std::to_string(director::Get().keys.size()) + " keys");
      break;
    case DirectorAction::RemoveKey:
      done = director::UnkeyLast(&error);
      if (done) Say("took the camera's last key away; " + std::to_string(director::Get().keys.size()) + " left");
      break;
    case DirectorAction::PlayPath:
      done = director::PlayCinematic(&error);
      if (done) Say("playing the cinematic, first key to last");
      break;
    case DirectorAction::StopPath:
      done = director::Stop();
      if (done) Say("film stopped");
      else error = "a still or a video is being made";
      break;
    case DirectorAction::ToggleEditor: {
      // The tools and the pointer go away, and come back; either way the right mouse button flies.
      const bool show = !overlay::Get().visible;
      done = overlay::Show(show, &error);
      if (done) fly::Hold(show);
      if (done) Say(show ? "tools shown" : "tools hidden");
      break;
    }
    case DirectorAction::FreezeWorld:
      // The editor's own action, so that its World page and its notice follow.
      done = director::RunAction("freeze", &error);
      if (done) Say("world frozen or running again");
      break;
    default:
      // Slower and faster have the World page.
      return;
  }
  g_presses.fetch_add(1);
  if (!done) Say("not done: " + error);
}

// One press of a key some binding of the keymap may have: the binding it is where it was pressed
// (core/director_keys.h BindingForPress), with the modifiers held at that moment.
void Press(const Keymap& keymap, int key) {
  Chord chord;
  chord.key = key;
  chord.ctrl = Down(VK_CONTROL);
  chord.shift = Down(VK_SHIFT);
  chord.alt = Down(VK_MENU);
  const bool editor = overlay::Get().visible;
  // A key that types into the editor's text field is the field's while one has the keyboard.
  if (editor && TextFieldKey(key) && director::Typing()) return;
  const bool flying = Down(VK_RBUTTON) || fly::Steering();
  Act(DirectorActionForChord(keymap, chord, flying, editor));
}

// A press of a controller's button while the free camera is on.
void Press(PadPress press) {
  std::string error;
  std::string what;
  bool done = true;
  switch (press) {
    case PadPress::Faster:
      fly::StepSpeed(1);
      return;
    case PadPress::Slower:
      fly::StepSpeed(-1);
      return;
    case PadPress::Level:
      fly::Level();
      return;
    case PadPress::KeyHere:
      done = director::KeyHere(&error);
      if (done) Say("keyed the camera; " + std::to_string(director::Get().keys.size()) + " keys");
      break;
    case PadPress::PlayPause:
      Say(director::TogglePlay() ? "film playing" : "film paused");
      break;
    case PadPress::Undo:
      done = director::UndoHere(&what, &error);
      if (done) Say("undone: " + what);
      break;
    case PadPress::LightOrCamera:   // the editor's own action, as its key runs it
      if (!overlay::Get().visible) return;
      done = director::RunAction("light-camera", &error);
      break;
  }
  g_presses.fetch_add(1);
  if (!done) Say("not done: " + error);
}

// The speed the camera flies at is the person's: once it has stood for a second as plus, minus, a controller or the
// editor left it, it goes into their settings.
void KeepSpeed(float kept) {
  static float last = kept;
  static uint64_t since = 0;
  const float now = fly::Speed();
  if (now != last) {
    last = now;
    since = GetTickCount64();
  }
  if (now == kept || GetTickCount64() < since + 1000) return;
  std::string error;
  if (!keys::KeepFlySpeed(now, &error)) log::Line("fly: the speed is not kept for next time: %s", error.c_str());
}

void Watch() {
  // The keys the person chose (Settings > Keys), taken again whenever they change.
  Keymap keymap;
  float fly_speed = fly::Speed();
  uint64_t revision = ~keys::Revision();   // none yet
  std::vector<int> watched;
  bool was_down[256] = {};
  char why[kWhyRoom] = "";
  // What a key asked for may find no memory: that press is lost, the keys are not.
  while (!RunWork([&] {
  while (WaitForSingleObject(g_stop, 10) == WAIT_TIMEOUT) {
    // A flight that ended by itself ends the mode.
    if (g_on.load() && !fly::Get().flying) {
      std::lock_guard<std::mutex> lock(g_mutex);
      if (g_on.load() && !fly::Get().flying) {
        LeaveLocked();
        log::Line("free camera: the flight ended by itself");
      }
    }
    if (const uint64_t until = g_count_until.load(); until != 0 && GetTickCount64() >= until) EndCount();
    // The editor's Fly button: the tools go down, done here and not in the drawing call that asked.
    if (director::TakeFlyRequest() && g_on.load() && overlay::Get().visible) Act(DirectorAction::ToggleEditor);
    // Asynchronous leave (e.g., launching a story mission from the Scenes window).
    if (g_leave_request.exchange(false) && g_on.load()) {
      std::string err;
      Leave(&err);
    }
    // The editor's Record button and an actor's Record path, the same way.
    bool shown = false;
    if (director::TakeRecordRequest(&shown) && (g_on.load() || g_recording.load())) {
      Act(DirectorAction::Record, shown ? 1 : 0);
    }
    if (const uint64_t at = g_open_at.load(); at != 0) {
      // With the script function not to be had, at once: that tries again and says why.
      const script_tick::State tick = script_tick::Get();
      const bool late = GetTickCount64() > g_open_by.load();
      const bool now = !late && (tick.ticks >= at || !tick.hooked);
      if (late || now) g_open_at.store(0);
      if (now && !g_on.load() && !g_recording.load()) Act(DirectorAction::ToggleFreeCamera);
    }
    if (const uint64_t latest = keys::Revision(); latest != revision) {
      const Settings settings = keys::Get();
      keymap = settings.keys;
      fly_speed = settings.flight.speed;
      // Down already as it is first watched: no press, at the start as with a key just given to a binding.
      for (const int key : keymap.PressedKeys()) {
        if (key > 0 && key < 256 && std::find(watched.begin(), watched.end(), key) == watched.end()) was_down[key] = Down(key);
      }
      watched = keymap.PressedKeys();
      revision = latest;
    }
    KeepSpeed(fly_speed);
    for (const PadPress press : gamepad::Watch(g_on.load())) Press(press);
    const bool front = InFront();
    // While Settings > Keys waits for a new key, the press is that wait's; and with ReShade's menu open, the menu's.
    const bool resting = keys::Capturing() || reshade::MenuOpen();
    for (const int key : watched) {
      if (key <= 0 || key > 255) continue;
      // Known with another window in front too: held, or taken for held, it is no press as the game comes back.
      const bool down = Down(key);
      const bool pressed = front && down && !was_down[key] && !resting;
      was_down[key] = down;
      if (pressed) Press(keymap, key);
    }
  }
  }, why)) {
    log::Line("free camera: a key did nothing: %s", why);
    Sleep(100);
  }
}

}  // namespace

void OpenOnceRunning() {
  if (!g_supported) return;
  g_open_by.store(GetTickCount64() + kOpenWithinMs);
  g_open_at.store(script_tick::Get().ticks + kTicksToOpen);
}

void Init(bool supported_build) {
  g_supported = supported_build;
  if (!supported_build) return;
  g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  char why[kWhyRoom] = "";
  if (g_stop && !RunWork([] { g_watcher = std::thread(Watch); }, why)) log::Line("free camera: its keys do nothing: %s", why);
}

void Shutdown() {
  if (g_watcher.joinable()) {
    SetEvent(g_stop);
    g_watcher.join();
  }
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    // A take under way is dropped: nothing of it goes into the film.
    if (g_recording.exchange(false)) {
      if (g_count_until.exchange(0) == 0) record::End();
      overlay::SetRecording(false);
      director::TakeDropped();
      std::string ignored;
      overlay::Show(false, &ignored);
      log::Line("take dropped: the plugin goes");
    }
    if (g_on.load()) LeaveLocked();
  }
  fly::Stop();
  // Whatever happened above, the game has its input and its cursor back.
  game_input::Block(false);
}

bool Enter(std::string* error) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_on.load()) return true;
  if (g_recording.load()) {
    *error = "a take is being recorded: end it first (record stop)";
    return false;
  }
  return EnterLocked(error);
}

bool Leave(std::string* error) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_supported) {
    *error = "the free camera needs the supported game build";
    return false;
  }
  if (g_recording.load()) {
    *error = "a take is being recorded: end it first (record stop)";
    return false;
  }
  if (!g_on.load()) return true;
  LeaveLocked();
  return true;
}

void RequestLeave() { g_leave_request.store(true); }

bool StartRecording(bool editor_shown, std::string* error, bool from_the_game, int count) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_recording.load()) return true;
  from_the_game = from_the_game && !g_on.load();
  if (!g_on.load() && !from_the_game) {
    *error = "a take starts from the free camera";
    return false;
  }
  // It would leave the free camera, and end what is being made.
  if (director::ExportUnderWay(error)) return false;
  if (!from_the_game && !director::MayRecordPath(error)) return false;
  // Record's key in the game: begin directly without turning the free camera on, so neither the
  // sky nor the city's traffic and people are touched before the take starts.
  if (from_the_game) {
    if (!g_supported) {
      *error = "the free camera needs the supported game build";
      return false;
    }
    retro_record::PauseForDirector();
    if (!script_tick::Get().hooked && !script_tick::Install(error)) return false;
    std::string editor_error;
    if (!overlay::Prepare(&editor_error)) log::Line("take: the editor cannot be prepared: %s", editor_error.c_str());
  } else {
    // The film stops, the world runs at its own speed and the person's character is drawn again; the
    // flight gives the input back, and the game has its own camera and the player again.
    director::FlightEnded(true);
    fly::Stop();
    director::TicksEnded();
    overlay::DepthLens({});   // the focus view stayed over the game's own picture with the editor shown
    game_input::Block(false);
    g_on.store(false);
  }
  director::RecordingStarted();
  // An actor's take: the person's character is put in its place first.
  std::string stand_in_error;
  if (!director::StepIntoTheActor(&stand_in_error)) log::Line("take: not in the actor's place: %s", stand_in_error.c_str());
  // The editor gives way to the take's timer, or stays on screen with the game in its picture.
  if (editor_shown && !overlay::Get().visible) {
    std::string shown_error;
    if (!overlay::Show(true, &shown_error)) {
      editor_shown = false;
      log::Line("take: the editor cannot be shown: %s", shown_error.c_str());
    }
  }
  if (count < 0) count = director::TakeActor() != 0 ? kCount : 0;
  if (count > 0) g_count_until.store(GetTickCount64() + static_cast<uint64_t>(count) * 1000);
  overlay::SetRecording(true, editor_shown);
  // Only now, so that the editor is not seen for a moment: the take's timer and the key that ends it.
  if (std::string timer_error; from_the_game && !overlay::Get().visible && !overlay::Show(true, &timer_error)) {
    log::Line("take: its timer cannot be shown: %s", timer_error.c_str());
  }
  if (count == 0) BeginRecorded();
  g_recording.store(true);
  if (count == 0) director::PathRuns();
  log::Line(editor_shown ? "take started, the editor shown" : "take started");
  return true;
}

// The game's scripts may need this long for their first tick of a take.
constexpr uint64_t kShortestTakeMs = 500;

bool StopRecording(std::string* error) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_recording.load()) {
    *error = "no take is being recorded";
    return false;
  }
  // Stopped before the count was over: nothing was recorded, and nothing goes into the film.
  if (g_count_until.exchange(0) != 0) {
    g_recording.store(false);
    overlay::SetRecording(false);
    director::StepOutOfTheActor();
    const bool back = EnterLocked(error);
    if (!back) {
      vehicles::PersonPlays(true);
      director::CameraStaysOff();
      std::string ignored;
      overlay::Show(false, &ignored);
    }
    director::TakeDropped();
    director::Tell("Stopped before the count was over: nothing was recorded.", 1);
    log::Line("take: called off before the count was over");
    return back;
  }
  // By the machine's clock: the recorder's goes on with the game's scripts only, and stands while they do.
  const uint64_t took_ms = GetTickCount64() - g_recording_since;
  const record::State taken = record::Get();
  const record::Played played = record::End();
  if (taken.ticks != 0) games_cars::SeeThem(played);
  g_recording.store(false);
  overlay::SetRecording(false);
  // The person's character goes back where it stood and the actor is drawn again, before the camera
  // flies: the flight starts from the view the game has then.
  director::StepOutOfTheActor();
  const bool entered = EnterLocked(error);
  if (!entered) {
    vehicles::PersonPlays(true);
    director::CameraStaysOff();
    std::string ignored;
    overlay::Show(false, &ignored);
  }
  std::string take_error;
  int take = 0;
  if (taken.ticks == 0) {
    // There is no take to add, and the film has to hear of its end all the same: until then it takes one to
    // be under way, makes no new actors and opens no other film.
    director::TakeDropped();
    // Nothing was read at all: Record was pressed twice in a row, or the game's scripts stood still from Record
    // to the stop, which is what a full-screen notice of the game's does (an autosave notice came up after a
    // drive, 2026-12-16).
    take_error = took_ms < kShortestTakeMs
                     ? "the recording was stopped before it began. Press Record again to start a new one"
                     : "the game stood still while you recorded: it shows a notice of its own. Answer it in the game, then record again";
  } else {
    take = director::AddTake(played, &take_error);
  }
  // Said on the screen: the editor came back without a take and without a word. Here, for the camera alone may have failed to come back,
  // and once.
  if (!take) director::Tell(NotInTheFilmText(taken.ticks != 0, take_error), 2);
  log::Line("take ended: %.1f s, %llu ticks, %zu of the character, %zu of a vehicle, %zu others around; %s", played.seconds,
            static_cast<unsigned long long>(taken.ticks), played.body.size(), played.car.size(), played.others.size(),
            take ? "on the timeline" : take_error.c_str());
  const auto opened = std::count_if(played.doors.begin(), played.doors.end(), [](const record::VehicleDoors& one) {
    return std::any_of(one.log.samples().begin(), one.log.samples().end(), [](const DoorSample& sample) { return !sample.doors.AllShut(); });
  });
  log::Line("take: the doors of %zu vehicles were read, %td had one open", played.doors.size(), opened);
  if (played.missed_vehicles || played.missed_people) {
    log::Line("take: %zu vehicles and %zu people around were not followed: at most %zu and %zu are at a time", played.missed_vehicles, played.missed_people,
              record::kMostVehicles, record::kMostPeople);
  }
  // Those of a mission, up to a hundred, and twenty others.
  const auto of_a_mission = std::count_if(played.unfollowed.begin(), played.unfollowed.end(), [](const auto& one) { return one.story > kOfTheStreet; });
  const size_t kMostUnfollowedSaid = 20 + std::min(static_cast<size_t>(of_a_mission), size_t{100});
  for (size_t i = 0; i < std::min(played.unfollowed.size(), kMostUnfollowedSaid); ++i) {
    const record::Played::Unfollowed& one = played.unfollowed[i];
    log::Line("  not followed: 0x%016llX%s, %.1f m off at %.1f s, at %.1f %.1f %.1f: %zu others had the places",
              static_cast<unsigned long long>(one.model), one.story > kOfTheStreet ? " of a mission" : "", one.away,
              one.seconds - played.began, one.at[0], one.at[1], one.at[2],
              record::kMostPeople);
  }
  if (played.unfollowed.size() > kMostUnfollowedSaid) {
    log::Line("  and %zu more of a mission or within %.0f m", played.unfollowed.size() - kMostUnfollowedSaid, kToldWithin);
  }
  if (played.full_from >= 0) {
    log::Line("take: from %.1f s on it was full (%zu samples): %zu vehicles and people were not followed, only the police, those who fought the person and those of the story",
              played.full_from - played.began, record::kMostSamples, played.full_missed);
  }
  if (played.gave_way) {
    log::Line("take: %zu people and %zu vehicles far off were followed no more, for one much nearer", played.gave_way - played.gave_way_vehicles, played.gave_way_vehicles);
  }
  if (played.nobody_in) {
    log::Line("take: %zu vehicles near had nobody at the wheel and were not followed; police stood by %zu of them, %zu of those without a running engine",
              played.nobody_in, played.police_by, played.police_by_off);
  }
  if (!played.car.empty()) {
    size_t valid = 0;
    float peak = 0;
    for (const auto& sample : played.car) if (sample.wheels.valid) {
      ++valid;
      for (float omega : sample.wheels.omega) peak = std::max(peak, std::abs(omega));
    }
    log::Line("wheels: %zu of %zu samples, peak %.2f rad/s", valid, played.car.size(), peak);
  }
  for (size_t i = 0; i < played.spells.size() && played.characters.size() > 1; ++i) {
    log::Line("  the person played 0x%016llX from %.1f s on",
              static_cast<unsigned long long>(played.characters[static_cast<size_t>(played.spells[i].who)].model), played.spells[i].from - played.began);
  }
  // Of all those around the first two hundred: the story's before the others, then whom a script of the game has.
  std::vector<const record::Other*> others;
  for (const record::Other& other : played.others) {
    if (!other.samples.empty()) others.push_back(&other);
  }
  std::stable_sort(others.begin(), others.end(), [](const record::Other* a, const record::Other* b) {
    return a->whose.level != b->whose.level ? a->whose.level > b->whose.level : a->whose.script != 0 && b->whose.script == 0;
  });
  size_t said = 0;
  for (const record::Other* const one : others) {
    if (++said > 200) continue;
    const record::Other& other = *one;
    double metres = 0;
    for (size_t i = 1; i < other.samples.size(); ++i) {
      const float* a = other.samples[i - 1].place;
      const float* b = other.samples[i].place;
      metres += std::hypot(b[0] - a[0], b[2] - a[2]);
    }
    const char* why = !other.vehicle ? (other.with ? " who goes with the person" : "") : other.driver ? " with a driver" : other.left ? " its people had left running"
                      : other.stood ? " somebody got into" : "";
    const char* belongs = other.whose.level >= kOfTheStory ? ", of the story" : other.whose.level > kOfTheStreet ? ", of a mission" : "";
    char whose[64] = "";
    if (other.whose.population != 0) std::snprintf(whose, sizeof whose, ", population %u, script 0x%08X", other.whose.population, other.whose.script);
    log::Line("  %s 0x%016llX%s%s%s%s: %zu samples from %.1f s to %.1f s, %.1f m", other.vehicle ? "vehicle" : "person",
              static_cast<unsigned long long>(other.model), why, other.police ? ", police" : "", belongs, whose, other.samples.size(),
              other.samples.front().seconds - played.began, other.samples.back().seconds - played.began, metres);
  }
  if (said > 200) log::Line("  and %zu more", said - 200);
  if (!take && entered) {
    *error = take_error;
    return false;
  }
  return entered;
}

bool Recording() { return g_recording.load(); }

int CountLeft() {
  const uint64_t until = g_count_until.load(), now = GetTickCount64();
  return until == 0 ? 0 : until <= now ? 1 : static_cast<int>((until - now + 999) / 1000);
}

State Get() {
  State state;
  state.supported = g_supported;
  state.on = g_on.load();
  state.recording = g_recording.load();
  state.presses = g_presses.load();
  std::lock_guard<std::mutex> lock(g_text);
  state.last = g_last;
  return state;
}

}  // namespace gta6d::free_camera
