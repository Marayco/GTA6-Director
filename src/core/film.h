#pragma once

// The editor's document: a film is a list of shots, a shot holds what is in front of the
// camera and the cameras themselves. Nothing here knows about the game or about drawing.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/car_tune.h"
#include "core/cow_vec.h"
#include "core/drive.h"
#include "core/gunplay.h"
#include "core/key_bend.h"
#include "core/key_ease.h"
#include "core/look_track.h"
#include "core/overlays.h"
#include "core/scene_clock.h"
#include "core/thing_ways.h"
#include "core/transform_track.h"
#include "core/vehicle_cue.h"
#include "core/vehicle_switches.h"
#include "core/walk.h"
#include "core/world_effects.h"

namespace gta6d {

enum class ItemKind { Actor, Vehicle, Camera, World, Light, Prop };

// The kinds of light a level has (measured 2026-12-09): a
// lamp (the game's light fixture: a ceiling tube, a lantern; it may fade on and off) and the four
// kinds of light the engine draws by themselves (spot, sphere, rectangle and tube).
// Own is none of the level's: a light of the film's own, which the host draws where the film has it
// (core/own_light.h), in a game whose scripts can ask for a light at a place.
enum class LightKind : uint8_t { Lamp, Spot, Sphere, Panel, Tube, Own };
// What one of the film's own lights shines as: every way from its place and through everything, or, by the game's own studio
// lights (core/studio_light.h), as a spot's cone or a softbox's soft sheet of light, both with shadows.
enum class LightShape : uint8_t { Point, Spot, Soft };
// Which of the six lights of the game's own photo mode it was made as (core/light_preset.h); None is one of an older film,
// which is only its shape.
enum class LightPreset : uint8_t { None, Stage, Reflector, Flash, Ring, Softbox, Bulb };
// What it shines on. The editor offers it only where the host can do it (StudioLightsNow::modes).
enum class LightMode : uint8_t { Everything, Characters, Surroundings };

// What a camera sees from: where it is, the way it faces, and its lens. The angles are the
// fly camera's (core/fly_camera.h), in radians; the field of view is in degrees. As a key of a
// camera it also says how the camera comes to this view and leaves it (`ease`), which is the
// key's own: seeing the key anew keeps it.
struct CameraView {
  float position[3] = {0, 0, 0};
  float yaw = 0;
  float pitch = 0;
  float roll = 0;
  float fov = 55.0f;
  KeyEase ease = KeyEase::Smooth;
  // As a key: the handles of each of its values (ViewValue's order), slopes a frame, in metres, radians
  // and degrees of lens.
  KeyBend bends[kViewValueCount];
  // As a key of a camera that watches or rides an actor (Item::rig, Item::subject): where that actor
  // stood when the key was set, his feet and the way he faced (radians, core/cast.h). The camera keeps
  // the framing it had of him then, wherever the film has him later (core/camera_rig.h). A key without
  // one takes where the film has him at the key's own time. Not part of the picture: SameView leaves it
  // out.
  bool anchored = false;
  float anchor[3] = {0, 0, 0};
  float anchor_heading = 0;
  // The lens the picture seen through it is bent by (core/grade.h FisheyeWarp), 0 to 1, and whether that is a phone's
  // upright picture: for what is drawn over that picture and pointed at in it (core/cast.h). No part of a key.
  float fisheye = 0;
  bool upright = false;
};

// A moment of the player's view (Item::played): where the game's own camera was while the person played a
// recording, which way it looked and its lens, on the film's clock.
struct PlayedView {
  double frame = 0;
  float position[3] = {0, 0, 0};
  float yaw = 0;      // radians, as CameraView's
  float pitch = 0;
  float roll = 0;
  float fov = 50.0f;  // degrees, vertical
};

// What a camera does about one of the film's actors or vehicles (core/camera_rig.h):
//   Own    free camera, flies its keys as they are
//   Watch  "Look": stays in place (or on its keys) and aims at the subject
//   Follow "Attach": rigidly mounted to the subject (moves and turns with it)
//   Eyes   "POV": eye or roof/hood first-person view, turned with the subject
//   Track  "Follow": moves with the subject's position in world space without turning with it
//   Orbit  "Orbit": circles smoothly around the subject while aiming at it
enum class CameraRig : uint8_t { Own, Watch, Follow, Eyes, Track, Orbit };
inline constexpr int kCameraRigCount = 6;

// True when two views are the same picture: less than a millimetre and a hundredth of a
// degree apart.
bool SameView(const CameraView& a, const CameraView& b);

// Transient sample of the stride fading out while the next gait takes over.
// Both cycles share the same phase, even when their lengths differ.
struct StrideFade {
  std::string cue;
  double phase = 0;
};

// Something an item does for a stretch of the shot: an animation, a move, a cue.
struct Clip {
  int start = 0;
  int length = 0;
  std::string label;
  // How much of the clip a 60th of the film shows: 1 as the game plays it. Below 1 only for the
  // stride of a walk at a gentler pace (core/walk_plan.h WithStrides); never saved.
  float rate = 1.0f;
  // The moment of the clip (60ths at its own speed) to pose now, whatever the film's time says: the
  // stride of a walk, locked to the ground he has covered (WithStrides). Negative: by the time. Never
  // saved.
  double moment = -1.0;
  // How the actor performs it, saved with the film. core/performance.h ClipMoment says what moment
  // of its cue they show at a time of the film.
  float speed = 1.0f;     // of the cue's own time a frame of the film shows (ClipSpeed): 0.5 half as fast
  bool reverse = false;   // it plays backward: from where it would end to where it begins
  int in = 0;             // where in its cue it begins, in 60ths of the cue's own time
  bool hold = false;      // a freeze frame: it shows the moment it begins at (`in`) all through
  // It lasts until the actor's next clip or the film's end, and grows with the film (KeepClipsToTheEnd): a scene
  // put on the timeline. Saved as "to_end".
  bool to_end = false;
  // A scene's ease (core/scene_ease.h): its way in played before the clip and its way out after it, rather than a
  // cut into the pose and out of it. Saved as "ease_in", "ease_out".
  bool ease_in = false;
  bool ease_out = false;
  // Layered onto the actor's upper body only (secondary scripted anim task + upper-body bone mask), so the actor
  // keeps walking or stays seated in a vehicle while performing the gesture/dance/pose. Saved as "upper_body".
  bool upper_body = false;
  StrideFade fade;       // generated by WithStrides, never saved
};

// The slowest and fastest a clip is played at.
inline constexpr float kSlowestClipSpeed = 0.1f;
inline constexpr float kFastestClipSpeed = 4.0f;
// A clip's speed as it is used: one that is no number or no speed is 1, one past the ends is held
// to them.
float ClipSpeed(float speed);

// A part of a vehicle's look in GTA VI (core/vehicle_parts.h): the game's mod item in one of its slots.
struct VehiclePart {
  uint32_t slot = 0;
  uint32_t item = 0;
  bool operator==(const VehiclePart& other) const { return slot == other.slot && item == other.item; }
};

// A piece of clothing (or hair, make-up, a tattoo...) a C Actor wears in GTA VI (core/dress.h): the game's item and
// the pack it comes in (its colour or style for NPC gear; kDefaultPack for the catalog's own pieces).
inline constexpr uint32_t kDefaultPack = 0x44E21C90u;   // joaat("base")
struct DressPiece {
  uint32_t item = 0;
  uint32_t pack = kDefaultPack;
  bool operator==(const DressPiece& other) const { return item == other.item && pack == other.pack; }
  bool operator!=(const DressPiece& other) const { return !(*this == other); }
};
// A MetaPed category a worn item is in (Item::dress_parts).
struct DressPart {
  uint32_t item = 0;
  uint32_t category = 0;
  bool operator==(const DressPart& other) const { return item == other.item && category == other.category; }
};

// Another set of clothes an actor of a recording has on for a part of the film (Item::dress_sets): what the fields of the same
// names say of an actor (Item::outfit and those after it).
struct DressSet {
  int outfit = 0;
  int outfit_given = 0;
  std::vector<DressPiece> dress;
  std::vector<uint32_t> undress;
  std::vector<DressPart> dress_parts;
};
// From the frame `frame` on an actor has the set `set` on (Item::dress_at). A fraction of one, as the player view's are: rounded,
// they would have the wrong clothes on beside the cut they change at.
struct DressTime {
  double frame = 0;
  int set = 0;   // 0: the item's own clothes; n: `dress_sets[n - 1]`
};
// Such a change with what it goes along with as the film is edited (core/dress_times.h). Of two of one frame the later kind counts.
enum class DressTie { Start, Between, AfterTake, BeforeTake, Take, Ride };
struct DressTied {
  double frame = 0;
  int set = 0;
  DressTie to = DressTie::Between;
};

// Another time an actor rides (core/ride.h; Item::later_rides): in the film's vehicle `vehicle` (its item), on
// `seat`, from the frame `from` until the frame `until` he is out again from (-1: to the film's end).
struct Ride {
  int vehicle = 0;
  int seat = 0;
  int from = 0;
  int until = -1;
};

// A place on a vehicle in its own axes (core/vehicle_place.h): metres to its right, ahead of its middle and, for somebody's
// feet, over the ground under it; and radians to the left of the way it points.
struct VehiclePlace {
  float across = 0;
  float along = 0;
  float up = 0;
  float turn = 0;
};
// Where somebody sat on one of a vehicle's seats in a recording (Item::seat_places).
struct SeatPlace {
  int seat = 0;
  VehiclePlace at;
};

// The frames from `from` up to `until` in which nobody saw an actor of a recording, between two of their takes and rides
// (core/away.h; Item::away).
struct Away {
  int from = 0;
  int until = 0;
  bool after_ride = false;    // it begins as a ride ends
  bool before_ride = false;   // it lasts until a ride begins
};

// An actor's face from a frame on (core/face_track.h).
struct FaceKey {
  int frame = 0;
  std::string face;   // "Faces/<folder>/<title>"; empty: the face the game gives it
  int in = 0;         // where in its clip it begins, in 60ths of a second
  float pace = 1;     // how fast it goes on from there; 0 holds that moment
  float amount = 1;   // how much of it shows, 0 to 1
  bool operator==(const FaceKey& other) const {
    return frame == other.frame && face == other.face && in == other.in && pace == other.pace && amount == other.amount;
  }
};

// One joint of an actor turned by hand at a frame (core/pose_track.h): an axis times an angle, in degrees, in the joint's
// own directions, and for the hips how far they are moved, in metres.
struct PoseKey {
  int frame = 0;
  float turn[3] = {0, 0, 0};
  float move[3] = {0, 0, 0};
  KeyEase ease = KeyEase::Smooth;
  KeyBend bends[6];   // the handles of the three turns, then of the three moves
  bool operator==(const PoseKey& other) const {
    for (int i = 0; i < 3; ++i) {
      if (turn[i] != other.turn[i] || move[i] != other.move[i]) return false;
    }
    for (int i = 0; i < 6; ++i) {
      if (bends[i] != other.bends[i]) return false;
    }
    return frame == other.frame && ease == other.ease;
  }
};
struct PoseTrack {
  std::string joint;   // "l-forearm" (core/pose_track.h PoseJoints)
  std::vector<PoseKey> keys;
  bool operator==(const PoseTrack& other) const { return joint == other.joint && keys == other.keys; }
};

struct Item {
  int id = 0;
  ItemKind kind = ItemKind::Actor;
  std::string name;
  std::string detail;        // one short line: role, vehicle type, lens
  int tape = 0;              // mark-tape colour, the same in the list, the picture and the timeline
  bool hidden = false;
  bool locked = false;
  // One of the people or the traffic around the person while they recorded (core/recorded_scene.h): an
  // actor or a vehicle that is in the scene only while one of its walks or drives plays. It came into the
  // recording after it began or left it before it ended, and is nowhere outside its take. An actor riding
  // a vehicle is in the scene while that vehicle is.
  bool passing = false;
  // Of such an actor who rode in a vehicle, or dies: when nobody saw them, between two of their takes. They are out of the scene
  // then, but while one of their walks plays or they sit in a vehicle that is in it. Of a vehicle: when the game had it not
  // (core/vehicle_there.h). It is out of the scene then, whatever its drives do, and so is who sits in it.
  std::vector<Away> away;
  // An actor a recording made to play the person's character: when what they were in is recorded again, whoever plays the
  // person then is them, and they do not stay behind without a seat (core/recording.h).
  bool stands_in = false;
  std::vector<Clip> clips;
  std::vector<int> keys;     // keyed frames, ascending, no duplicates
  std::vector<CameraView> views;   // a camera's view at each of its keys, in the order of `keys`

  // Actor and vehicle.
  float position[3] = {0, 0, 0};
  // An actor's position is its mark: the host keeps its soldier standing there. Until it is placed, an actor has
  // none.
  bool marked = false;
  float heading = 0;         // degrees; an actor's facing, kept by the host once `faced`, as its mark is
  bool faced = false;
  // Dynamic look-at / aim target for an actor (0 = none; >0 = item id of another Actor, Vehicle,
  // or Camera in the shot). Or a fixed world spot when `aim_has_point` is true.
  int aim_target = 0;
  bool aim_has_point = false;
  float aim_point[3] = {0, 0, 0};
  // An actor's outfit: which of the whole outfits its model has it wears, counted from 1; 0 leaves it
  // as the game dressed it. Only a game whose people have outfits to choose from uses it (GTA VI:
  // a model's looks, plugin/looks.h).
  int outfit = 0;
  // The last one the film gave it by itself (core/first_look.h GiveLook): while `outfit` is that one, nobody chose it.
  int outfit_given = 0;
  // A C Actor (Custom Actor): an actor dressed piece by piece in the store (core/dress.h). Its person (face, skin,
  // body, hair)
  // is its model's look `outfit`; over it it wears `dress`, in that order (a later piece takes the place of an earlier
  // one it covers), and the pieces of that look in `undress` are taken off. Saved as "custom", "dress" and
  // "undress". Only a game whose people are dressed so has them (Host::CanDress; GTA VI).
  bool custom = false;
  std::vector<DressPiece> dress;
  std::vector<uint32_t> undress;
  // Of the pieces of `dress` that the wardrobe does not list, which parts a recording saw them worn in (core/clothes_cover.h).
  std::vector<DressPart> dress_parts;
  // What an actor of a recording has on besides, for a part of the film each, and from when they have which on, in the order of
  // the frames; before the first the clothes above, which are those they had on longest. Both empty: these all along. A C Actor
  // has neither (core/dress_times.h).
  std::vector<DressSet> dress_sets;
  std::vector<DressTime> dress_at;
  // Those of each take, of each ride and of what is between them, for as long as `dress_at` says the same: moved over one another and
  // apart again, they have on what they had on. Not saved.
  std::vector<DressTied> dress_tied;
  // The vehicle of the film an actor rides in (an item of his shot; 0: none), on which of its seats
  // (core/ride.h: 0 the driver's), the frame he is in it from (before that he is where his mark and his
  // walks have him) and the frame he is out of it again from (-1: he rides to the film's end; after it he
  // stands beside its door, and walks on from there). Only a game whose people can be seated uses it
  // (Host::CanSeat; GTA VI).
  int rides = 0;
  int seat = 0;
  int rides_from = 0;
  int rides_until = -1;
  // The times he rides again after that one, in the order of their frames, each from after the one before
  // is over and all but the last with an end: a recording where the person got out and in again, or into
  // another vehicle (core/recording.h). Only with a first ride that ends.
  std::vector<Ride> later_rides;
  // The real movement of a recording while he sits in a vehicle (core/body_play.h): the track's second `from` is at the
  // frame `seat_body_at`, and it goes on from there through all his rides.
  BodyUse seat_body;
  int seat_body_at = 0;
  // The film's vehicle an actor is on (an item of the shot; 0: none), and where on it (core/car_perch.h: "hood",
  // "roof", "roof-left"...): fastened to it there in the game's own pose for the spot, for the whole film. Not with
  // `rides`. Only a game whose people can be put on a vehicle uses it (Host::CanPerch; GTA VI).
  int perch = 0;
  std::string perch_spot;
  // What it does under its clips for the whole film, over and over: a performance's path (core/underneath.h); empty: it
  // stands, or has the pose of its spot on a vehicle.
  std::string under;
  // What an actor holds in its right and left hands (core/hand_props.h keys: "cash-stack", "cigar"...; empty:
  // nothing), and how many bills and stacks lie on the floor around its mark (0..kMostFloorCash), for the whole
  // film. Only a game that makes props uses them (Host::MakesProps; GTA VI).
  std::string hold_right, hold_left;
  int floor_cash = 0;
  // Its face over the film, in the order of the keys' frames (core/face_track.h). Only a game whose people can be given a
  // face uses it (Host::Faces; GTA VI).
  std::vector<FaceKey> faces;
  // Its joints as the person turned them, over whatever clip it plays (core/pose_track.h). Only a game whose people can be
  // posed uses it (Host::Poses; GTA VI).
  std::vector<PoseTrack> pose;
  // The kind of soldier an actor is: the path of the kit the game dresses and arms him by
  // ("Game/GlacierSP/Kits/Mission01/Gameplay/PDAISC_Squad_Assault_M01"). The host makes a soldier
  // of that kind for an actor that has none, so a film brings its actors.
  // Empty for one of the level's own soldiers taken into the film: he is never made.
  std::string kit;
  // The weapon an actor is given: the path of the game's own record of it ("Common/Hardware/Weapons/
  // MG/M250/M250_Ability", core/weapon_names.h). The host hands it to his soldier in place of what
  // his kit gave him, again whenever the soldier is made anew (plugin/weapons.h). Empty: his kit's.
  std::string weapon;
  // What an actor that plays the person's character did with a weapon in a recording (core/gunplay.h): what it
  // held from which frame, when it aimed and at whom, its shots. With a weapon in it, it holds that in place of
  // `weapon`. Only a game whose people carry weapons uses it (GTA VI).
  Gunplay gun;
  // The frame an actor is shot dead at (one of the people the person killed in a recording), and the actor who
  // shot it (an item of the shot; 0: nobody known). Below 0: it lives. Dead it lies where it fell, to the end.
  int dies_at = -1;
  int killed_by = 0;
  // An actor's walks, in the order of their starts and never overlapping (core/walk_plan.h
  // SettleWalks). Where he stands at any time follows from them and his mark (StandAt).
  std::vector<Walk> walks;
  // A vehicle's drives, in the order of their starts and never overlapping (core/drive_plan.h
  // SettleDrives). Where it is at any time follows from them and its mark (core/drive_plan.h
  // DriveTrack). Only a vehicle has any.
  std::vector<Drive> drives;
  // Extra tire smoke during slides, shared by this vehicle's drives.
  CarTune tune;
  int burnout_start = -1;      // scene frame, -1 disables the manual burnout
  float burnout_seconds = 4.5f;
  int tire_smoke = 100;        // percent, 0 disables the effect
  float smoke_linger = 1.8f;   // seconds of scene time
  // A vehicle's cues (core/vehicle_cue.h): an Explode wrecks it at its frame. In the order of their frames.
  std::vector<VehicleCue> cues;
  // A vehicle's look as the game first made it, or as it was when it was recorded (core/vehicle_parts.h:
  // its paint, livery, roof, wheels...): fitted each time it is made, so it keeps its colours. Empty: as the
  // game makes it. Only a game whose vehicles are dressed so has them (GTA VI).
  std::vector<VehiclePart> parts;
  // Where people sat in it in a recording, by seat, but at its wheel (core/vehicle_place.h): on a seat the game takes nobody
  // on they are fastened to it there.
  std::vector<SeatPlace> seat_places;
  // A vehicle's engine (core/vehicle_engine.h): on, a helicopter's rotors turn; off, they run down and
  // stand. Only a helicopter (or a drone) shows it.
  bool engine = true;
  // Its headlights, doors, bonnet and boot, cabin light, siren and roof (core/vehicle_switches.h).
  VehicleSwitches vehicle_switches;
  int spin_out = -1;  // Helicopter loss of control, in shot frames. Negative leaves the flight alone.
  std::string animation;
  float speed = 1.0f;

  // Prop (core/scene_props.h): an object of the game, the model's name in `kit`. `position` is where its foot is, and it
  // stays there. Tilted after its heading, in degrees: up at its front, and over to its side.
  // Also used by vehicles for static pitch/roll when tilted on their mark.
  float tilt[2] = {0, 0};
  // Keyframed 6-DOF transform (X, Y, Z, heading, pitch, roll) for vehicles and props (core/transform_track.h).
  std::vector<TransformKey> transform_keys;
  bool solid = true;         // people and vehicles run into it; else they go through
  std::string screen_movie;        // Bink movie path under movies/ (no .bk2), 0x<hex32>, or file:<name.bk2> in the Screens folder
  float screen_brightness = 1.0f;  // emissive shader brightness multiplier (0..100x; 1 = model default)

  // Camera.
  CameraRig rig = CameraRig::Own;
  int camera_bone = 0;   // 0 planned, 1 face, 2 chest, 3 left hand, 4 right hand, 5 pelvis
  int subject = 0;           // the actor or vehicle it rigs to (an item of the shot); 0 for none
  // Live 0-key rig mount (Look, Attach, Follow, Orbit): captured when switching modes or flying
  // the camera with 0 keyframes so rigs work immediately in playback, scrubbing, save, and export.
  bool has_rig_view = false;
  CameraView rig_view;
  double rig_frame = 0.0;
  float orbit_speed = 25.0f;  // degrees per second for CameraRig::Orbit (signed)
  float focal_mm = 35.0f;
  float aperture = 2.8f;
  float focus_m = 5.0f;
  // Held by hand (core/handheld.h): how much the camera shakes, 0 for none to 1, and how restless it is, 1 as a
  // person holds a camera.
  float shake = 0.0f;
  float shake_pace = 1.0f;
  float smooth = 0.0f;       // 0..1: zero-phase path smoothing for recorded cameras
  float rattle = 0.0f;       // 0..1: distance-based exhaust/burnout shockwave rattle
  float phone_flash = 0.0f;  // 0..1: camera-mounted phone LED flashlight
  bool af_breathe = false;   // phone auto-focus & auto-exposure breathing
  bool phone_walk = false;
  bool phone_overlay = false;
  bool phone_portrait = false;
  float phone_pace = 1.0f;
  int phone_seed = 0;  // recorded phone take, keeps the source camera's stride
  // A player view: what the game showed while the person played a recording, in the order of their frames
  // (PlayedView). A camera with these has no keys and takes none; it plays them as its path.
  CowVec<PlayedView> played;

  // Light: one of the level's lights, found
  // again by its kind and its place (`position`, metres), switched on and off at its keys. Before its
  // first key it is as the level has it (core/light_track.h LightAt).
  LightKind light = LightKind::Lamp;
  std::vector<uint8_t> switches;   // at each of its keys, in the order of `keys`: 1 on, 0 off
  // A light of the film's own (LightKind::Own, core/own_light.h): at `position`, on before its first
  // key. Its colour (0xRRGGBB), how bright it is (0, a glow at night, to 1, which shows by day) and
  // how far it reaches, metres.
  uint32_t light_colour = 0xFFD6A5;
  // The hue (degrees) and saturation (0 to 1) its colour was chosen as, below 0 for none: they count as long as they make
  // the colour it has (core/light_preset.h LightHueSat).
  float light_hue = -1;
  float light_saturation = 0;
  float light_bright = 0.3f;
  float light_reach = 10.0f;
  bool light_camera = false;   // Follows the filming lens. Off until its first switch.
  // What it shines as: every way, or in one direction with shadows (core/studio_light.h).
  LightShape light_shape = LightShape::Point;
  LightPreset light_preset = LightPreset::None;
  LightMode light_mode = LightMode::Everything;
  // An actor or a vehicle of the shot it goes with (core/light_place.h), 0 for none; whether it turns with it; and how far
  // from it it is, metres: to its right, above it and ahead of it when it turns with it, else along the world's axes.
  int light_follow = 0;
  bool light_turns = true;
  float light_offset[3] = {0, 0, 0};
  // Which way it shines: at an actor or a vehicle of the shot, or with 0 its own direction, in degrees as a camera's (of
  // the one it goes with, when it turns with it).
  int light_target = 0;
  float light_yaw = 0;
  float light_pitch = -30;
  float light_cone = 50;       // a spot's whole angle, degrees
  float light_edge = 0.5f;     // how much of the cone is its soft edge, 0 to 1
  float light_width = 1.0f;    // a softbox's sides, metres
  float light_height = 1.0f;
  float light_roll = 0;        // the sheet turned about the way it shines, degrees
  bool light_shadows = true;
  // What of it changes over the film (core/own_light.h, LightKeysOf): with keys, the value above is only
  // what it was before them. A colour key's value is 0xRRGGBB as a number.
  std::vector<LookKey> light_bright_keys;
  std::vector<LookKey> light_reach_keys;
  std::vector<LookKey> light_colour_keys;

  // World.
  float time_of_day = 12.0f;  // hours
  float fog = 0.0f;           // 0..1
  float time_scale = 1.0f;
  bool hud = false;
};

// An explosion of a recording that nobody in the film sets off: a petrol pump, a tank, a bomb that was placed (core/world_blasts.h).
struct WorldBlast {
  int frame = 0;     // of the scene, as a shot's of a gun
  int kind = 0;      // the game's number for it
  float at[3] = {};
  float size = 1;
  int by = 0;        // the actor whose take brought it: gone with that one, moved in time with the take; 0 for nobody's
  int ride = 0;      // as WorldDoor::ride
};

// A chair, a bin, a cone or another thing of the map that is no door, as a recording had it (core/world_things.h).
struct ThingPose {
  float at[3] = {};
  float turn[4] = {0, 0, 0, 1};   // x y z w: of its own right, forward and up along the game's axes (core/turn_quat.h)
};
struct WorldThingKey {
  int frame = 0;     // of the scene
  ThingPose pose;
  bool gone = false;  // from here to the next key it was hidden, or taken away: the film shows none there
};
struct WorldThing {
  uint64_t id = 0;       // the map's own number for it
  uint64_t model = 0;
  ThingPose home;        // where it was when it was first seen
  bool stood = false;    // it did not move: one key, of how it stood as a lead came near
  bool ends = false;     // it broke or was picked up after its last key: from there on the film does not hold it
  int by = 0;            // as WorldBlast::by
  int ride = 0;          // of the time that actor rode in this vehicle: it goes with the drive then, not with the actor; 0: on foot
  std::vector<WorldThingKey> keys;   // in the order of their frames; as the first before it, and as the last after that
};

// A door, gate, shutter or barrier of the world as a recording had it (core/world_doors.h).
struct WorldDoorKey {
  int frame = 0;     // of the scene
  float open = 0;    // 0 shut, 1 wide open, below 0 to its other side
};
struct WorldDoor {
  uint64_t id = 0;   // the game's own number for it
  int type = 0;      // ... and kind
  float at[3] = {};
  bool stood = false;   // it was only passed, and so it stood
  bool broke = false;   // it broke off at its last key: after it nobody holds it there
  int by = 0;        // as WorldBlast::by
  int ride = 0;      // of the time that actor rode in this vehicle: it goes with the drive then, not with a walk; 0: on foot
  std::vector<WorldDoorKey> keys;   // in the order of their frames; as the first before it, and as the last after that
};

// The hour and the weather a recording was made in (core/recorded_sky.h). Two keys on one frame: it was as the first until there,
// and as the second from there on.
struct SkyHour {
  int frame = 0;     // of the scene
  float hour = 0;    // counted on past midnight, 25 is one at night; between two keys it goes straight
};
struct SkyWeather {
  int frame = 0;
  uint32_t from = 0, to = 0;   // the game's hashes of the two kinds the sky is between,
  float blend = 0;             // and how far, 0..1; straight to the next key of the same two
  float rain = -1;             // how much it rained, 0..1; below 0: not known
};
struct WorldSky {
  int by = 0;        // the actor who played the person of the recording, or whose take it is; 0, or one who is gone, for nobody's
  bool take = false; // of a take on that actor's track: it goes along with it. That of a whole recording is over everybody in it and stays
  std::vector<SkyHour> hours;
  std::vector<SkyWeather> weather;
};

// Actual recorded world wind & moving gust-field state (core/recorded_wind.h).
struct WindKey {
  int frame = 0;
  float time = 0.0f;
  float speed = 0.0f;
  float strength = 0.0f;
  float base_dir[3] = {0, 0, 0};
  float base_vel[3] = {0, 0, 0};
  float gust_vel[3] = {0, 0, 0};
  float smooth_vel[3] = {0, 0, 0};
  float field_pos[3] = {0, 0, 0};
  float gust_wave[4] = {0, 0, 0, 0};
};
struct WorldWind {
  int by = 0;        // as WorldSky::by
  bool take = false; // as WorldSky::take
  std::vector<WindKey> keys;
};

// Recorded interactive vegetation (core/vegetation_track.h): branch-bone deltas stored separately
// from world position and damage state so backward seeks restore intact foliage and forward seeks
// reconstruct damage while interpolating branch movement smoothly.
struct VegBranchDelta {
  uint16_t bone = 0;
  float turn[4] = {0, 0, 0, 1};  // local/delta unit quaternion (x, y, z, w)
  float shift[3] = {0, 0, 0};    // local/delta shift in metres
  bool broken = false;           // branch detached / zeroed joint
};
struct VegDamageEvent {
  int frame = 0;
  bool broken = false;           // object-level broken state (kBroken)
  uint64_t broken_mask = 0;      // per-branch broken bitmask
};
struct VegBranchKey {
  int frame = 0;
  std::vector<VegBranchDelta> branches;  // sparse non-rest branch deltas
};
struct WorldVegetation {
  uint64_t id = 0;               // persistent 64-bit map id when known, else 0
  uint64_t model = 0;            // 64-bit model hash
  float at[3] = {};              // world position (director axes), stored separately
  uint16_t joints = 0;           // joint count
  int by = 0;                    // as WorldSky::by
  bool take = false;             // as WorldSky::take
  std::vector<VegDamageEvent> damage;
  std::vector<VegBranchKey> keys;
};

// Surface-specific wheel FX, skid marks, ped stains (wetness/sweat/blood/mud), and vehicle dirt (core/wheel_fx.h).
enum class WheelSurface : uint8_t { Asphalt = 0, Dirt = 1, Sand = 2, Grass = 3, Wet = 4 };
struct WheelFxEvent {
  int frame = 0;
  uint8_t wheel = 0;
  WheelSurface surface = WheelSurface::Asphalt;
  float at[3] = {};
  float heading = 0.0f;
  float slip = 0.0f;
  float scale = 1.0f;
  float skid_width = 0.28f;
  float skid_alpha = 0.0f;
  uint8_t color[3] = {235, 235, 235};
  bool burnout = false;
  bool wet = false;
};
struct WorldWheelFx {
  int item = 0;
  int by = 0;
  bool take = false;
  std::vector<WheelFxEvent> events;
};
struct PedStainKey {
  int frame = 0;
  float wetness = 0.0f;
  float wet_height = 0.0f;
  float sweat = 0.0f;
  float blood = 0.0f;
  float dirt = 0.0f;
  uint32_t zone_mask = 0;
};
struct WorldPedStains {
  int item = 0;
  int by = 0;
  bool take = false;
  std::vector<PedStainKey> keys;
};
struct VehicleDirtKey {
  int frame = 0;
  float dirt = 0.0f;
  float mud = 0.0f;
  float blood = 0.0f;
};
struct WorldVehicleDirt {
  int item = 0;
  int by = 0;
  bool take = false;
  std::vector<VehicleDirtKey> keys;
};

// Which of the game's map pieces and insides of buildings were switched on while it was recorded (core/place_state.h), and which
// of the insides' lamps. What the film has the game switch by it: core/film_rooms.h.
struct PlaceRecord;
struct WorldPlace {
  int by = 0;        // as WorldSky::by
  bool take = false; // as WorldSky::take
  int from = 0;      // the frame of the scene it begins at: that of its take
  std::shared_ptr<const PlaceRecord> kept;
};

struct Shot {
  int id = 0;
  std::string name;
  int length = 240;          // frames
  std::string note;
  std::vector<Item> items;
  // Keyframeable Look & Speed-Ramp curves (core/look_track.h).
  std::vector<LookKey> dof_focus_keys;
  std::vector<LookKey> dof_blur_keys;
  std::vector<LookKey> exposure_keys;
  std::vector<LookKey> fade_keys;
  std::vector<LookKey> brightness_keys;
  std::vector<LookKey> sharpness_keys;
  std::vector<LookKey> vignette_keys;
  std::vector<LookKey> grain_keys;
  std::vector<LookKey> contrast_keys, saturation_keys, temperature_keys, halation_keys, chromatic_keys, fisheye_keys;
  std::vector<LookKey> shadow_tint_keys, highlight_tint_keys, matte_keys, flare_keys, streak_keys, lut_keys, motion_blur_keys;
  std::vector<LookKey> hour_keys;   // the time of day (core/day_time.h)
  std::vector<SpeedKey> speed_keys;
  std::vector<Overlay> overlays;    // laid over the finished picture, the lowest first (core/overlays.h)
  std::vector<WorldBlast> blasts;   // in the order of their frames
  std::vector<WorldEffect> effects; // on-demand PTFX/fireworks/fire/water/cash cues (core/world_effects.h)
  std::vector<WorldThing> things;   // one for each take that has the thing
  std::vector<ThingWay> thing_ways; // loose mission/script props and elevator cabs (core/thing_ways.h)
  std::vector<WorldDoor> doors;     // one for each take that has the door
  std::vector<WorldSky> skies;      // one for each take that has its own
  std::vector<WorldWind> winds;     // recorded world wind & moving gust-field state
  std::vector<WorldVegetation> vegetation;  // recorded interactive vegetation interactions & damage
  std::vector<WorldWheelFx> wheel_fx;       // recorded surface-specific wheel particles & skid marks
  std::vector<WorldPedStains> ped_stains;   // recorded ped wetness, sweat, blood & dirt/mud
  std::vector<WorldVehicleDirt> vehicle_dirt;  // recorded vehicle dirt, mud & blood state
  std::vector<WorldPlace> places;   // the same
  std::vector<ClockTick> scene_clock;   // where the game's scenes went by a clock of their own: what the bodies' tracks go by
  std::map<int, std::string> markers;
  std::map<int, int> freezes;  // disjoint [first, end) intervals in camera frames
  int capture_in = -1, capture_out = -1;
  bool capture_whole = false;
  double SceneAt(double frame) const;
  // The other way round: the first of the camera's frames that shows the scene's. A film that ends with the scene's frame `n` is
  // CameraAt(n) long.
  double CameraAt(double scene) const;
  bool FrozenAt(double frame) const;
  double ThawsAt(double frame) const;   // the end of the freeze `frame` is in; below 0 in none
  void HoldSpan(int first, int end);
  // The same as the person does it (Freeze scene): the film gets longer by as much, so that all of the scene is still in it.
  void FreezeSpan(int first, int end);
  int dof_focus_actor = 0;   // existing file key. Positive IDs follow actors or cars, -1 follows the pin.
  float focus_seconds = 0.32f, focus_offset = 0.0f;
  float focus_u = 0.5f, focus_v = 0.5f;
  bool dof_enabled = false, dof_bypass = false;
  bool optical_pull = true;   // interpolate manual focus in dioptres
  float focus_metres = 5.0f, blur_amount = 0.5f;
  float bokeh_radius = 0.0f;   // 0 keeps the native lens, otherwise maximum radius at 1080p
  float bokeh_highlights = 0.35f;
  int bokeh_blades = 0;        // round
};

// The keys of one of a shot's look channels.
inline std::vector<LookKey>& LookKeysOf(Shot& shot, LookChannel channel) {
  switch (channel) {
    case LookChannel::DofFocus: return shot.dof_focus_keys;
    case LookChannel::DofBlur: return shot.dof_blur_keys;
    case LookChannel::Exposure: return shot.exposure_keys;
    case LookChannel::Fade: return shot.fade_keys;
    case LookChannel::Brightness: return shot.brightness_keys;
    case LookChannel::Sharpness: return shot.sharpness_keys;
    case LookChannel::Vignette: return shot.vignette_keys;
    case LookChannel::Contrast: return shot.contrast_keys;
    case LookChannel::Saturation: return shot.saturation_keys;
    case LookChannel::Temperature: return shot.temperature_keys;
    case LookChannel::Halation: return shot.halation_keys;
    case LookChannel::Chromatic: return shot.chromatic_keys;
    case LookChannel::Fisheye: return shot.fisheye_keys;
    case LookChannel::ShadowTint: return shot.shadow_tint_keys;
    case LookChannel::HighlightTint: return shot.highlight_tint_keys;
    case LookChannel::Matte: return shot.matte_keys;
    case LookChannel::Flare: return shot.flare_keys;
    case LookChannel::Streak: return shot.streak_keys;
    case LookChannel::Lut: return shot.lut_keys;
    case LookChannel::Hour: return shot.hour_keys;
    case LookChannel::Grain: return shot.grain_keys;
    case LookChannel::MotionBlur: return shot.motion_blur_keys;
  }
  return shot.dof_focus_keys;
}
inline const std::vector<LookKey>& LookKeysOf(const Shot& shot, LookChannel channel) {
  return LookKeysOf(const_cast<Shot&>(shot), channel);
}

// The world a film was set up in, as the World page has it: what the person set of it while the film was open, and
// nothing they did not. Opened, the film brings it back, so a shot can be made again as it was.
struct FilmWorld {
  float hour = -1.0f;      // 0 to 24; below 0: not set
  int clock_runs = -1;     // 1 it runs, 0 it stands at the hour; below 0: not set
  std::string weather;     // core/weather_kinds.h's id, "own" for the game's own; empty: not set
  float wetness = -1.0f;   // 0..1; below 0: not set
  int people = -1;         // the city's own people and traffic: 1 there, 0 held back; below 0: not set
  int parked = -1;         // the city's own parked cars: 1 there, 0 cleared away; below 0: not set
  bool empty() const { return hour < 0 && clock_runs < 0 && weather.empty() && wetness < 0 && people < 0 && parked < 0; }
  bool operator==(const FilmWorld& other) const {
    return hour == other.hour && clock_runs == other.clock_runs && weather == other.weather && wetness == other.wetness &&
           people == other.people && parked == other.parked;
  }
};
// Whether a street just recorded into the film has the city's own people and traffic held back: they would run into it. Not
// when the person has them in this film.
inline bool RecordedStreetHoldsTheCity(const FilmWorld& world, size_t recorded) { return recorded > 0 && world.people != 1; }

// The Look page's values that are not keyed (a key holds its own, LookKeysOf): what the person set there was the
// director's alone, so a film opened the next day, or after another in the render queue, had lost its look.
struct FilmLook {
  bool kept = false;                  // it was saved with its look: a value not in `set` is as the page begins
  std::map<std::string, float> set;   // the others, by the page's own names and in its own units
  std::string lut;                    // its LUT, a file's name in the LUTs folder beside the film (ui/luts.h); empty: none
  bool operator==(const FilmLook& other) const { return kept == other.kept && set == other.set && lut == other.lut; }
};

struct Film {
  std::string title;
  int fps = 24;
  FilmWorld world;
  FilmLook look;
  std::vector<Shot> shots;
};

// About how much memory a film takes: its recordings are nearly all of it.
size_t FilmBytes(const Film& film);
// Undo keeps the film whole at each step: so many steps at most, and no more of the oldest than fit in this much
// memory, but for the last few, which are always there. (An evening's edits of ten minutes of driving were 1 GB.)
inline constexpr size_t kUndoSteps = 200;
inline constexpr size_t kUndoStepsLeast = 10;
inline constexpr size_t kUndoBytes = size_t{256} << 20;
// How many of the oldest steps go: `sizes`, the bytes of each, the oldest first.
size_t UndoStepsToDrop(const std::vector<size_t>& sizes);

// The film the editor starts with in the game: one timeline of ten seconds at sixty frames
// a second, and one camera with no keys yet.
Film GameFilm();

// The camera the picture is seen through: `preferred_id` when that is a camera of the shot
// and not hidden, else the first camera that is not hidden, else none (the game's own).
const Item* ViewCamera(const Shot& shot, int preferred_id);

// A camera's path is a cinematic to play from this many keys on: two, the shortest move there is
// (the first milestone of this director is "a two-key camera move from the timeline").
constexpr size_t kCinematicKeys = 2;

// The camera a cinematic plays: one with kCinematicKeys keys or more that is not hidden. The
// selection when it is one, else the camera the picture is seen through, else the first in
// the shot. None when no camera has that many.
const Item* CinematicCamera(const Shot& shot, int selected_id);
// Whether a camera is a player view (Item::played): it has two moments of it or more.
bool IsPlayerView(const Item& camera);
// Whether it is one recorded with a phone (core/phone_take.h).
inline bool IsPhoneTake(const Item& camera) { return camera.phone_seed > 0 && IsPlayerView(camera); }
inline bool EmptyPhone(const Item& camera) {
  return camera.kind == ItemKind::Camera && camera.keys.empty() && camera.played.empty() &&
         (camera.phone_overlay || camera.phone_walk);
}
// Where to place the camera when a film is opened so the user lands right at their scene instead of
// staying wherever the game spawned. Prefers the preferred (or any) camera's first key or recorded
// frame; if no camera is keyed yet, frames the first placed actor, vehicle or light. Writes the world
// point to stream collision around into `focus`, and sets `lock_camera` true when the preferred camera
// itself supplied the opening view (so looking_through can be enabled).
bool OpeningViewOf(const Shot& shot, int preferred_camera_id, CameraView* view, float focus[3],
                   bool* lock_camera = nullptr);
// The frames a camera's path goes from and to: its first and last key, or a player view's first and last
// moment. False for no camera, or one with nothing to play.
bool CameraSpan(const Item& camera, int* first, int* last);

// Nobody of the shot is named any more who is not in it: an aim or a shot at one goes to its place instead, a death is nobody's, an
// act with one is off the track and the focus on one is let go. For everything that takes an actor out, in the same step, and for a
// film that is opened: the editor, the file and the queue play the same.
void NobodyNamedWhoIsGone(Shot* shot);

// A film being edited: current shot, selection, playhead, and undo.
class Document {
 public:
  explicit Document(Film film);

  const Film& film() const { return state_.film; }
  const Shot& shot() const { return state_.film.shots[static_cast<size_t>(state_.shot)]; }
  int shot_index() const { return state_.shot; }
  int selected_id() const { return state_.selected; }   // 0: nothing
  const Item* selected() const;
  int playhead() const { return playhead_; }

  // Looking around. None of these is an edit.
  void SelectShot(int index);
  void Select(int item_id);
  void SetPlayhead(int frame);
  // The playhead with a part of a frame, for a film that is stepped by a clock other than its
  // own (a video export). Kept inside the shot.
  void SetTime(double frames);
  bool NextKey(int* frame) const;   // keys of the selection, or of the whole shot
  bool PrevKey(int* frame) const;

  // Edits. Each records one undo step. Consecutive edits that pass the same non-empty
  // `gesture` share a step until EndGesture(), so dragging a slider undoes in one go.
  Item* EditItem(int item_id, std::string_view label, std::string_view gesture = {});
  Shot* EditShot(std::string_view label, std::string_view gesture = {});
  Film* EditFilm(std::string_view label, std::string_view gesture = {});
  void EndGesture();
  // The shot as it was before all that `gesture` has changed so far; as it is while that has no step of its own under way.
  const Shot& ShotBefore(std::string_view gesture) const;
  // Something the game found out about an item, not the person's edit (a vehicle's look as the game made
  // it): `amend` is given the item as the film has it and as each step to undo and redo has it, so no undo
  // brings back a film without it, and no undo step is made. The film counts as changed (it is saved with
  // it). False for no such item.
  bool AmendItem(int item_id, const std::function<void(Item*)>& amend);
  // What became of the film's file (it is called something else, its LUT is), in the same way.
  void AmendFilm(const std::function<void(Film*)>& amend);
  // The world the film is set up in, as it is now: the World page's own controls have no undo, so this is no undo step
  // either, and no undo brings back what it changes; what it leaves (the hour, which has its undo) each step keeps. The
  // film counts as changed. False when it is so already.
  bool SetWorld(const FilmWorld& world);
  // The time of day the film is set at, as an edit with its undo step. `now`: the hour it is in the game, which Undo goes
  // back to when the film had set none.
  void SetHour(float hour, float now, std::string_view gesture = {});
  // The film's own hour goes, and it is in that of its recording again (core/recorded_sky.h): a step, undone it has its own. False
  // where it has none of its own, or no recording to say one.
  bool ClearHour(std::string_view label, std::string_view gesture = {});
  // The Look page's values as they are now: the same way as SetWorld. The film's LUT is an edit of its own (EditFilm), and
  // stays as each step has it.
  bool SetLook(const FilmLook& look);
  // The keys of these look channels of the shot, and with `lut` the film's LUT, taken away as one undo step. False, and no
  // step, when there is none of it.
  bool ClearLook(const std::vector<LookChannel>& channels, bool lut, std::string_view label, std::string_view gesture = {});
  // Clips and overlays lasting to the end (Clip::to_end, Overlay::to_end) made as long as the film has room for, in the film as it is now: no
  // undo step (each step was kept so when it was the film). True when one changed.
  bool KeepClipsToTheEnd();
  // Gives up the step the gesture `gesture` is making: the film is as it was before the step, and
  // what there was to redo then is there to redo again (the step's first edit had ended it). Of a
  // gesture another edit split, only the step made since that edit is given up, and what that edit
  // ended stays ended. Of one an undo or a redo cut short and the UI went on writing, the step made
  // since is given up and nothing comes back to redo (it would be the gesture's own step). False, and
  // nothing else changes, when that gesture is not under way; either way a cut of that gesture ends,
  // so the UI calls this whenever it gives a gesture up, even one an undo took away.
  bool AbandonGesture(std::string_view gesture);

  // Returns its id and selects it. With a gesture, later edits of the same gesture join its
  // undo step. Without `select` the selection stays where it was (selecting ends a gesture, so an
  // item that is to be placed in the same step as it is added is added so).
  int AddItem(ItemKind kind, std::string name, std::string_view gesture = {}, bool select = true);
  // Adds `item` as it is but for an id of its own and a tape colour no other item of the shot has,
  // before the world entry, and picks it: one undo step called `label`. Returns its id. Without `select`
  // the selection stays where it was: an actor duplicated or pasted (core/actor_copy.h) leaves the camera
  // in use the one it was.
  int AddCopy(Item item, std::string_view label, std::string_view gesture = {}, bool select = true);
  bool RemoveSelected();
  // Takes the item out of the shot, in the step of the gesture; false when there is none.
  bool RemoveItem(int id, std::string_view label, std::string_view gesture = {});
  // Keys a camera at the playhead with what it sees: a new key, or the key there seen anew.
  bool KeyCamera(int item_id, const CameraView& view, std::string_view gesture = {});
  // The view of a camera's key at `frame`, or null when there is no such key.
  const CameraView* KeyView(int item_id, int frame) const;
  // Keys a light at the playhead on or off: a new key, or the key there switched. False, and no undo
  // step, for an item that is no light or a key that already says so. On shows one of the film's own that is hidden.
  bool KeyLight(int item_id, bool on, std::string_view gesture = {});
  bool RemoveKey(int item_id, int frame);
  // Moves a key to another frame of the shot; a camera's key keeps its view. False when
  // there is no key at `from`, when another key is at `to`, or when it would not move.
  bool MoveKey(int item_id, int from, int to, std::string_view gesture = {});
  // Moves the keys at `frames` by `delta` frames together, each keeping its view; frames without
  // a key are skipped. They go as far as the shot lets all of them go. Returns the frames they
  // moved by: 0 when they would not move, or when one would land on a key that stays behind.
  int MoveKeys(int item_id, const std::vector<int>& frames, int delta, std::string_view gesture = {});
  // Takes the keys at `frames` away in one step. Returns how many there were.
  int RemoveKeys(int item_id, const std::vector<int>& frames);
  // How a camera comes to its keys at `frames` and leaves them. False when nothing changes: no
  // camera, no key at any of the frames, or every one eased that way already.
  bool SetKeyEase(int item_id, const std::vector<int>& frames, KeyEase ease, std::string_view gesture = {});

  // Playing. None of these is an edit. A playing film moves on by the seconds it is given
  // and stops on its last frame; playing from there starts over.
  bool playing() const { return playing_; }
  void Play();
  // Plays from `first` and stops on `last` (or on the shot's last frame, if sooner). Moving
  // the playhead past `last` while it plays lets it run on to the end of the shot.
  void PlayRange(int first, int last);
  // The cinematic: looks through CinematicCamera and plays its path once, from its first key
  // to its last. False, and nothing changes, when there is no such camera.
  enum class Preview { Full, FromHere, Segment };
  bool PlayCinematic(Preview range = Preview::Full, const std::vector<int>& picked = {});
  // Whether the film plays, or stands paused, as the cinematic: the view flies its camera's path
  // while it plays, whichever view the person looks through. Over when it ends, is stopped, or a
  // plain Play takes its place.
  bool cinematic() const { return cinematic_; }
  // Stopped by TogglePlay, to go on from there.
  bool paused() const { return paused_; }
  // The pause key (N) and the Play/Pause button: a playing film pauses where it is; a paused one
  // goes on from there as it was playing (a cinematic as the cinematic); one stopped plays (Play).
  // Never an edit, and never anything to the world.
  void TogglePlay();
  void Stop();
  // Moves the film on by `seconds` of the clock, times the playback speed; and by `seconds` of its own.
  void Advance(float seconds);
  void AdvanceFilm(double seconds);
  // The frame a film that plays ends on, when it is there after `frames` more of its own; -1: it is not, or it goes round.
  int EndsWithin(double frames) const;
  // Of `seconds` in which its world was told to stand, those the film may go on by: to the end of the freeze it is in
  // and no further, for what comes after it is its world's to make.
  double ToThaw(double seconds) const;
  // The film's seconds until the shot's scene next comes to a stand in a freeze; below 0 when it does not.
  double ToFreeze() const;
  // The same, or until it comes to its end, whichever is first: its world stands there too. Below 0 when it goes round.
  double ToAStand() const;
  // Paused just now, on by the step its world still makes: the game had been told to go before the pause was pressed.
  void RunOn(double seconds);
  // Workspace loop range: when set (`first >= 0 && last > first`), plain playback reaching `last`
  // automatically wraps back to `first` (wherever the workspace In marker sits on the timeline).
  void SetLoopRange(int first, int last);
  void ClearLoopRange();
  void SetLoopEnabled(bool on) { loop_enabled_ = on; }
  bool loop_enabled() const { return loop_enabled_; }
  int loop_first() const { return loop_in_; }   // below 0: none
  int loop_last() const { return loop_out_; }   // below 0: none
  // Whether a film that plays goes round from where it is, and from which frame to which.
  bool GoesRound(int* from, int* to) const;
  // The playback speed, as host_timescale is: the film's clock runs at it, and everything the film carries
  // with it (the camera's path, the actors, the world). Not an edit and not saved.
  static constexpr float kSlowest = 0.05f;
  static constexpr float kFastest = 4.0f;
  float speed() const { return speed_; }
  float PlaybackRate(float seconds) const;
  void SetSpeed(float speed);
  // Whether the view is the film's camera: while it is, the view follows the camera's path at the
  // playhead, standing or playing; while it is not, the director's own camera stays where it is
  // put and only a playing film carries it along. Not saved.
  bool looking_through() const { return looking_through_; }
  void SetLookingThrough(bool on) { looking_through_ = on; }
  // The playhead in frames, with the part of a frame played since.
  double time() const { return static_cast<double>(playhead_) + fraction_; }
  // The Tracks' Freeze: while frozen, everything of the film
  // but its cameras stands as it is at the moment it was frozen at (its people, vehicles and lights, and the
  // world's own time), and the playhead moves only the cameras along their paths. Not an edit and not saved.
  bool frozen() const { return frozen_at_ >= 0; }
  double frozen_at() const { return frozen_at_; }
  void Freeze(bool on) { frozen_at_ = on ? time() : -1.0; }
  // FAF as the Tracks' button does it: frozen at the playhead's moment, a playing film paused, and the
  // playhead on the shot's first frame, from where the cameras play their paths over the frozen moment.
  void FreezeAtFrame();
  // FAF let go: the playhead on the frozen frame, the film paused there.
  void LetGoOfFrame();
  // The moment the film's people, vehicles and lights are where the film has them: the playhead's, or the frozen one.
  double scene_time() const { return shot().SceneAt(frozen() ? frozen_at_ : time()); }
  int scene_frame() const { return static_cast<int>(scene_time()); }
  // The moment the time of day is at: the playhead's, as the look's keys, or the frozen one.
  double hour_time() const { return frozen() ? frozen_at_ : time(); }

  bool CanUndo() const { return !undo_.empty(); }
  bool CanRedo() const { return !redo_.empty(); }
  const std::string& UndoLabel() const;
  const std::string& RedoLabel() const;
  bool Undo();
  bool Redo();
  // The step Undo would take back, by a number of its own that an undo and a redo carry with it (an amend
  // keeps it too); 0 with nothing to undo.
  uint64_t last_step() const { return undo_.empty() ? 0 : undo_.back().id; }
  // Takes back the step `step` for good, as if it had never been made: only while it is the newest, and
  // with nothing left to redo (a take thrown away must not come back by Redo). False, and nothing changes, otherwise.
  bool Retract(uint64_t step);
  // An item changed once more as part of the step `step`, so that one Undo takes back both. Null while that is not the
  // newest step, or with anything left to redo.
  Item* EditInStep(uint64_t step, int item_id);
  // Updates a camera's live 0-key rig mount pose without adding an undo step (bumps revision).
  bool SetRigView(int item_id, const CameraView& view, double frame);

  bool dirty() const { return state_.revision != saved_revision_; }
  // Changes with every edit, undo and redo of the film (not with the playhead).
  uint64_t revision() const { return state_.revision; }
  void MarkSaved() { saved_revision_ = state_.revision; }
  // A document owns the Save destination, independently of editor lifetime and undo.
  const std::string& file_path() const { return file_path_; }
  void SetFilePath(const std::string& path) { file_path_ = path; }
  // That file was written later than this film, which came back after a crash: Save asks before it replaces it.
  bool file_newer() const { return file_newer_; }
  void MarkFileNewer(bool newer) { file_newer_ = newer; }
  void MarkRecovered() { saved_revision_ = ~uint64_t{0}; }

  // Different for every document made, and kept through its edits: a document that takes the
  // place of another in the same object (a new film, an opened one) is told apart by it. Never 0.
  uint64_t serial() const { return serial_; }

 private:
  struct State {
    Film film;
    int shot = 0;
    int selected = 0;
    uint64_t revision = 0;
  };
  struct Step {
    State state;
    std::string label;
    uint64_t id = 0;      // the step's own number (last_step)
    size_t bytes = 0;     // cached FilmBytes(state.film), 0 when invalidated
  };

  void BeginEdit(std::string_view label, std::string_view gesture);
  // Ends the gesture under way for an undo or a redo, which the UI may go on writing (see cut_gesture_).
  void CutGesture();
  Item* FindItem(int item_id);
  void ClampView();

  State state_;
  int playhead_ = 0;
  void ComeTo(double now);   // the playhead to a moment it plays to
  int LastFrame() const;   // where it ends from here
  double fraction_ = 0;
  bool playing_ = false;
  bool paused_ = false;      // stopped by TogglePlay: it goes on as it was
  bool cinematic_ = false;
  int stop_at_ = -1;         // PlayRange's last frame; -1: the shot's
  int loop_in_ = -1;         // workspace In frame; -1: none
  int loop_out_ = -1;        // workspace Out frame; -1: none
  bool loop_enabled_ = true; // whether plain playback auto-loops inside [loop_in_, loop_out_]
  float speed_ = 1.0f;
  double frozen_at_ = -1.0;  // the moment the Freeze holds the scene at; negative: none
  bool looking_through_ = false;
  int next_id_ = 1;
  uint64_t next_revision_ = 0;
  uint64_t next_step_ = 0;
  std::string file_path_;
  bool file_newer_ = false;
  uint64_t saved_revision_ = 0;
  std::deque<Step> undo_;
  std::deque<Step> redo_;
  std::string gesture_;
  // What there was to redo when the step of the gesture under way was opened: AbandonGesture gives it
  // back. Empty while no gesture is under way.
  std::deque<Step> gesture_redo_;
  // The gesture an undo or a redo cut short. The UI goes on writing it (a vehicle turned with R is turned
  // every frame, one dragged is moved every frame), and the step it opens then finds that gesture's own
  // step to redo: that step keeps nothing for AbandonGesture to give back. Cleared by the next step of any
  // other gesture or of none, by EndGesture (Select too) and by AbandonGesture of that gesture, refused or
  // not; kept through more undos and redos.
  std::string cut_gesture_;
  uint64_t serial_ = 0;
};

}  // namespace gta6d
