#pragma once

// What a plugin could not take out of the game as it went. Its people and vehicles stay when the game's
// scripts stand at that moment (a notice up, a load): on 2026-12-16 a swap during an autosave notice left the
// film's three vehicles and eleven people in the game, and the next plugin made them all again beside them, a
// Como afloat on its own mark among them. The plugin that goes writes them in Documents\GTA6 Director, named
// after the game's process; the next takes them out once its scripts run. Nothing here touches a file.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

struct LeftEntity {
  bool vehicle = false;   // else a person
  bool object = false;    // a prop (core/hand_props.h): neither
  // A vehicle that stays in the game: only its tyres can burst again, and the shield of one the director made is back.
  bool tyres = false, shield = false;
  bool siren = false;     // one that stays, and its siren, its radio and its horn are off again (a line of its own)
  uint64_t a = 0, b = 0;  // the game's two cells for it
  uint64_t model = 0;     // its model's key: one that is no longer of this model is not the plugin's any more
};

// A script camera, and where it was last told to be: another one with its number by now is not the plugin's.
struct LeftCamera {
  int handle = -1;
  float at[3] = {};   // the director's space
};

// One of the city's own that was hidden (plugin/population.h), and what is to be undone.
struct LeftHidden {
  static constexpr uint32_t kVehicle = 1;   // else a person
  static constexpr uint32_t kHeld = 2;      // hidden whole (game::Ghost), else only not drawn
  static constexpr uint32_t kRides = 4;     // in a vehicle that is hidden: not drawn and not to be hurt
  static constexpr uint32_t kNotSolid = 8;  // nothing ran into it before either
  static constexpr uint32_t kEngine = 16;   // its engine ran
  static constexpr uint32_t kQuiet = 32;    // a person who takes no notice of what goes on
  static constexpr uint32_t kScripts = 64;  // a vehicle a script of the game has: whether it can be hurt was left alone,
  static constexpr uint32_t kFixed = 128;   // and it was held in place before that by itself
  static constexpr uint32_t kRadio = 256;   // a hidden vehicle whose radio was playing and muted while hidden
  uint64_t a = 0, b = 0;
  uint64_t model = 0;
  uint32_t how = 0;
};

// A screen of a model the film made brighter or darker (plugin/scene_props.h), and how bright it was by itself: the next
// plugin would take what it finds for that.
struct LeftScreen {
  uint64_t model = 0;
  int shader = 0;         // its place in the model
  float original = 1;
};

// A thing of the map the film had moved (core/world_things.h), and how it was before that. Its number may be another's by now, and it
// may be gone for the moment: then the next plugin waits for it.
struct LeftThing {
  static constexpr uint32_t kHeld = 1;       // the film held it: frozen, or let go but for the second step
  static constexpr uint32_t kFixed = 2;      // it was held in place before that by itself,
  static constexpr uint32_t kNotSolid = 4;   // nothing ran into it,
  static constexpr uint32_t kHidden = 8;     // and it was not shown
  uint32_t number = 0;
  uint64_t id = 0, model = 0;
  float at[3] = {};                 // the director's space
  float turn[4] = {0, 0, 0, 1};     // as ThingPose has it (core/film.h)
  uint32_t how = 0;
};

// A door of the world the film had opened, shut or unlocked (core/world_doors.h), and how it was before that.
struct LeftDoor {
  static constexpr uint32_t kLocked = 1;
  static constexpr uint32_t kSaid = 2;       // a script had said whether it is locked,
  static constexpr uint32_t kSaidLocked = 4; // and that it is
  static constexpr uint32_t kUnlocked = 8;   // the film took the lock off,
  static constexpr uint32_t kWiped = 16;     // and with that one that was said elsewhere
  uint64_t id = 0;
  float open = 0;
  uint32_t how = 0;
  uint32_t script = 0;    // the one that had said something of it
};

// The inside of a building the film kept (core/film_insides.h). Only the script that keeps one can let go of it.
struct LeftInside {
  int64_t script = 0;
  int number = 0;
};

// One of the game's own vehicles that the film had taken over, and how it was before that (core/games_car.h).
struct LeftHome {
  static constexpr uint32_t kEngine = 1;    // it ran
  static constexpr uint32_t kPutOut = 2;    // the film stood the person's character beside it, at `since`
  static constexpr uint32_t kPersons = 4;   // it was let go for the person, at `since`
  uint64_t a = 0, b = 0, model = 0;
  int32_t script = 0;     // the game's thread it is claimed in, 0 for none
  uint32_t how = 0;
  int seat = -1;          // the character's in it, -1 for none
  float at[3] = {}, turn[3] = {}, velocity[3] = {}, since[3] = {};   // the director's space
  float over = -1;        // how far over the ground, below 0 for none under it
};

// The lamps of one kind in one place, and a set of furniture of an inside, that the film had switched (core/film_rooms.h), and how
// they were before that.
struct LeftLamps {
  uint32_t place = 0, kind = 0;   // the hashes of their names
  bool was = true, told = true;
};
struct LeftFurniture {
  int inside = 0;
  uint32_t set = 0;
  bool was = false;
  uint8_t how = 0;                // of one that was on: as it was told to be
};
struct LeftMapGroup {
  uint64_t key = 0;
  bool was = false;
  bool told = false;
};

// What of the game itself was not given back: the camera it draws from, and what the film had told it.
struct LeftGame {
  std::vector<LeftCamera> cameras;
  bool speed = false;            // the world's own
  bool clock = false;            // stopped
  int hour = -1;                 // the second of the day it had before the film's keys of the time of day; else -1
  bool studio = false;           // its studio lights switched on, and the numbers of the film's among them:
  std::vector<int> studio_lights;
  bool weather = false;          // set; the game's own before it:
  uint32_t weather_before = 0;
  uint32_t weather_kept = 0;     // ... kept on it, by a script of the game's: 0 for none; and what the World page had it kept on:
  uint32_t weather_pages = 0;
  bool sky = false;              // the weather of the film's recording told (core/recorded_sky.h), and what the sky was before it:
  uint32_t sky_from = 0, sky_to = 0;
  float sky_blend = 0;
  bool wet = false;              // the streets' wetness set
  std::vector<LeftHidden> city;  // "city 0x<a> 0x<b> 0x<model> <how>" each
  bool hidden = false;           // the person's character
  // The character given back since, not to be hurt for a while after the film's last throw or blast (core/own_character.h): the
  // game's two cells for it, 0 for none. Not always the one the person has by now.
  uint64_t unhurt_a = 0, unhurt_b = 0;
  int wanted_cap = -1;           // the game's own, where it was lowered; else -1
  int stars = 0;                 // the character's from before (core/kept_hunt.h), and where it had them:
  float stars_at[3] = {};
  bool ignored = false;          // people were told to ignore the character
  std::vector<LeftScreen> screens;
  std::vector<LeftThing> things;  // "thing 0x<number> 0x<id> 0x<model> <x> <y> <z> <turn x y z w> <how>" each
  std::vector<LeftDoor> doors;   // "door 0x<id> <open> <how> <script>" each
  std::vector<LeftInside> insides;   // "inside <script> <number>" each
  std::vector<LeftHome> homes;   // "home 0x<a> 0x<b> 0x<model> <script> <how> <seat + 1> <at> <turn> <velocity> <since> <over>" each
  std::vector<LeftLamps> lamps;      // "lamps 0x<place> 0x<kind> <was> <told>" each
  std::vector<LeftFurniture> furniture;   // "furniture <inside> 0x<set> <was> <how>" each
  std::vector<LeftMapGroup> map_groups;   // "mapgroup 0x<key> <was> <told>" each
};

// "left-behind-1234.txt" for the game's process 1234.
std::string LeftBehindName(uint32_t pid);
// A line each: "vehicle 0x<a> 0x<b> 0x<model>", "person ...", "object ...", "tyres ...", "shield ..."
// "tyres-and-shield ..." or "siren ...".
std::string LeftText(const std::vector<LeftEntity>& left);
// What a file says; a line that cannot be read, or names no entity or no model, is passed over.
std::vector<LeftEntity> ReadLeftText(std::string_view text);
// The same file's lines for the game: "camera <handle> <x> <y> <z>", "speed", "clock", "hour <second>", "studio <light>...",
// "weather <before>", "weather-kept <before> <the page's>", "sky <from> <to> <blend>", "wet", "hidden", "unhurt 0x<a> 0x<b>",
// "police <cap>", "stars <how many> <x> <y> <z>",
// "ignored" and "screen 0x<model> <shader> <original>". Of two plugins in one file the first knew what the game had of its own.
std::string LeftGameText(const LeftGame& left);
LeftGame ReadLeftGame(std::string_view text);

}  // namespace gta6d
