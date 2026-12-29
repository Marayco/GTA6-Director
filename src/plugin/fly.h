#pragma once

// The fly camera's hands: takes the mouse and the keyboard for the plugin and steers the
// director's camera with them.
//
// While it flies, the host's own windows receive no raw mouse or keyboard input: the
// process's raw-input registration for both is pointed at a window of the plugin, and put
// back as the host last asked for it when flying stops. For a game that reads its input that
// way, this is what holds the player still while the camera moves. The host's own
// registrations of the mouse and the keyboard meanwhile are kept as its wish instead of
// carried out (plugin/game_input.h routes them here, KeepHostWish). The game's other ways in
// (the cursor, the key state) are closed by plugin/game_input.h.
//
// Keys, by default the same as in MGSV Director (the person can change them in Settings > Keys,
// plugin/keys.h; core/flight_keys.h reads them): the camera flies while the right mouse button
// is held, and the cursor stands still meanwhile (plugin/game_input.h, Lock). Then W A S D fly,
// Space or E rise, Ctrl or Q sink, Z and C roll, R levels the camera, Shift fast, Alt slow, the
// mouse looks, the wheel zooms, minus and plus change the flight speed. With the button up
// and the editor up (Hold), the mouse is the editor's (its pointer is the system cursor) and
// so is the wheel; with the editor down, the wheel and the speed keys still work. Input
// counts only while a window of this process is in front (core/fly_camera.h, RouteFlyInput).
//
// A controller, when there is one, flies the same camera at any time (plugin/gamepad.h). How fast the camera flies, how
// the mouse turns it and whether it starts and stops softly are the person's settings (core/flight_settings.h).

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "core/key_taps.h"

namespace gta6d::fly {

struct State {
  bool flying = false;
  bool input = false;          // the mouse and keyboard are with the plugin
  uintptr_t matrix = 0;        // unused in this game: the camera is the game's script camera
  float position[3] = {};
  float yaw = 0;
  float pitch = 0;
  float roll = 0;
  float fov = 0;               // degrees; 0 when the flight has no field of view to change
  float speed = 0;             // metres a second
  uint64_t cuts = 0;           // how many of the views it was given in this flight were cut to, this one among them (Place)
  uint64_t mouse_events = 0;
  uint64_t key_events = 0;
  uint32_t restored = 0;       // the host's wishes for its raw input, carried out when flying stops
  bool held = false;           // the editor is up: without the right button, the mouse is its
  bool steering = false;       // the right mouse button is held: the hands fly the camera
  bool by_pad = false;         // a controller moves the camera this moment (plugin/gamepad.h)
  uint32_t buttons = 0;        // the buttons down as the raw input reports them: 1 left, 2 right, 4 middle
  uint64_t retakes = 0;        // times the raw input had to be taken back from the host, over all flights
};

// What the process has registered for raw input now, and how much of it reached the flight.
struct RawState {
  struct Device {
    uint16_t page = 0;
    uint16_t usage = 0;
    uint32_t flags = 0;
    uintptr_t window = 0;
    uint32_t thread = 0;
    std::string window_class;
  };
  std::vector<Device> devices;
  uint64_t messages = 0;     // WM_INPUT messages the flight's window got
  uint64_t unread = 0;       // ... whose data was gone when it asked
  uint64_t registered = 0;   // times the flight registered its raw input
};
RawState Raw();

// Once, before script_tick::Install: the flight's step joins the game's frames.
void Init();
// Starts flying: the view the game draws now becomes the director's camera (a script camera of
// the game's, plugin/game.h), placed every frame of the game on its script thread, and the mouse
// and the keys are the flight's. False, with the reason, when the game made no camera or its
// scripts do not run.
bool Start(std::string* error);
// Stops and gives the input back. Safe to call when not flying.
void Stop();
State Get();
// The same as the flight's next step will have it: with what waits for that step (a place of the film's, a move by command, a
// lens), and where the camera is while nothing does. Of the director's tick, which that step follows.
State Coming();
bool CameraOn();   // the game draws from the director's camera
// The pose of the picture being presented: the one given in the game's frame that is in it (the game draws a
// frame while its scripts make the next; overlay::MomentInPicture), or between two of them for a generated picture. The
// editor draws its marks over the picture with it. `without_phone`: for a key, of a whole frame.
State Seen(bool without_phone = false);
double SeenMoment();    // ... and that moment, in the game's frames
uint64_t SeenFrame();   // ... and its whole frame
// Called by the film tick on the flight thread before the camera step.
// Negative stride selects live movement, including while recording a phone take.
void PhoneWalk(float pace, uint32_t seed, double film_seconds, float stride, bool phone, float rattle = 0.0f);
// Reported by vehicles on the script thread when exhaust flames pop or tires burn out nearby. A pop is at the film's moment
// PhoneWalk was last given: the timeline's, which goes on through a freeze of the shot.
void PulseExhaust(const float position[3], float strength);
void ReportBurnout(const float position[3], float slip_strength);
// Current distance-attenuated exhaust flash pulse (0..1) and nearby burnout intensity (0..1)
// at the camera, for phone auto-focus and auto-exposure breathing.
void OpticsStimulus(float* flash_pulse, float* smoke_near);
void SetSeenLag(int frames);   // for tests: 0..8 frames behind the newest pose; -1 is the one in the picture
int SeenLag();
// For tests: frames added to the moment in the picture, below 0 for older (core/shown_frame.h kGeneratedShift); kNoShift: none
// but that.
inline constexpr float kNoShift = 1000.0f;
void SetSeenShift(float frames);
float SeenShift();
// The poses given last, the newest first, for a measurement of what is seen (frame_burst.h).
struct GivenPose {
  float yaw = 0;
  double ms = 0;            // the performance counter's time
  uint64_t frame = 0;       // the game's frame
};
int GivenLately(GivenPose* out, int most);
// The camera turns at a steady rate for a while (a test of the lag above; `fly sweep`).
void Sweep(float degrees_a_second, float seconds);
void SetSpeed(float metres_per_second);
// How many times minus and plus have changed the speed, and the speed now: the editor says it.
uint32_t SpeedKeyed();
float Speed();
// As so many presses of plus (negative: of minus), and as the level key: a controller's buttons.
void StepSpeed(int steps);
void Level();
// The editor is up, or down again: while it is up and the right mouse button is not held,
// the mouse moves its pointer and the wheel is its own. A move by command still
// takes the camera. Ends with the flight.
void Hold(bool hold);
// The right mouse button is held over the game and the hands fly the camera.
bool Steering();
// A mouse button (0 left, 1 right, 2 middle) is down, as the flight's raw input reports it.
// False when not flying.
bool ButtonDown(int button);

// For plugin/game_input.h, which routes the host's RegisterRawInputDevices calls here. Under
// RegistrationLock, HoldsInput says exactly whether the flight holds the raw mouse and
// keyboard, and nothing changes that until the lock is let go; while it does, KeepHostWish
// keeps what the host asked for one of them (usage 2 the mouse, 6 the keyboard; RIDEV_REMOVE
// in `flags` for none), to be carried out when the flight gives the input back. Neither waits
// for anything but the lock, whose holders never wait for a window's thread.
std::mutex& RegistrationLock();
bool HoldsInput();
void KeepHostWish(uint16_t usage, uint32_t flags, uintptr_t window);

// Whether the game's windows get legacy mouse messages (WM_MOUSEMOVE, button messages)
// while flying. On by default: without them a click on the game's window does not bring it
// to the front, nor drag, size or close it. The soldier does not turn or fire from them; the
// game's own reads of the mouse are held back (plugin/game_input.h).
// A flight under way registers its mouse again at once; true when it has. Otherwise the
// setting is for the next flight.
bool SetLegacy(bool legacy);
bool Legacy();
// Whether the game's windows get key messages (WM_KEYDOWN and the like) while flying. Off by
// default: under Vodka those messages are how the game reads the keyboard. As SetLegacy otherwise.
bool SetKeyMessages(bool legacy);
bool KeyMessages();
// Zooms to this field of view. False when not flying, or flying without one.
bool SetFov(float degrees);
// Rolls the camera to this, in radians, where it is or where a Place still to come puts it. Ignored when not flying.
void SetRoll(float radians);
// Puts the camera somewhere. `angles` is its heading, pitch and roll in radians, or null to
// keep the way it faces. Returns once the flight has taken it. False when not flying.
bool MoveTo(const float position[3], const float* angles, std::string* error);

// Puts the camera at a pose, and the lens at `fov` degrees (0 keeps it; below 0 it is left to what waits for that step
// already), on the next step, and returns at once. The mouse and keys do not steer on that step: a caller that places
// the camera every step (a timeline being played) flies it alone. Ignored when not flying.
// `cuts`: the view is put there and does not go on from the last one, which the game is told (core/cut_told.h). A move by
// command (MoveTo) is one by itself. Never for the views one picture is made of. `opens`: it is the first view of a video's
// picture, which may have a light of its own where its camera flies through a freeze.
void Place(const float position[3], const float angles[3], float fov, bool cuts = false, bool opens = false);

// Called by the flight at the start of every step, on its own thread, with the seconds since
// the last one; null for none. It must not wait for anything that waits for the flight.
using Tick = void (*)(float seconds);
void SetTick(Tick tick);
// Said by the film's tick: the film plays, and a camera flown by hand goes by the game's own seconds, as the film and its
// people do (plugin/game_clock.h): what it shows of them, and a phone take's path over the film's frames, stay even in a
// slow frame. Else by the clock on the wall.
void GoesWithTheFilm(bool on);
// ... and whether the world stands: the light does not follow a flight then. It is begun anew on the way, and once the camera
// rests (core/cut_told.h). `ran`: the seconds the world went on by all the same since the last tick. `taken`: a picture is
// being taken, and none is begun between its views.
void WorldStands(bool on, float ran, bool taken);
// What the camera sees is another than it was, though the world stands: its place has come in. Its light is begun anew.
void ViewChanged();
// Whether that is done here, so that the world need not run for it.
bool BeginsLight();
// On the script thread: it begins anew now, by the game's own order (plugin/exposure.h). False where that cannot be given.
bool BeginLight();
// The seconds since it last was, or a cut was told: the picture may still be on its way to it (core/light_rest.h).
double LightAge();
// Whether the game is told of cuts, how many it was told of, and how often it was to begin the light anew without one, over
// all flights: to measure what that does (`fly cuts`).
void TellCuts(bool on);
bool TellsCuts();
uint64_t CutsToldSoFar();
uint64_t LightsBegunSoFar();

// The wheel turned while the editor has it, in notches, since the last call.
float TakeWheel();
// The keys and left clicks that went down and up while the flight has the raw input, since the last call: a frame that
// took longer than the press never saw it.
std::vector<KeyTap> TakeTaps();
// The keys that went down since the right button last did, but not while it steered, and are down still.
std::vector<int> FreshKeys();

}  // namespace gta6d::fly
