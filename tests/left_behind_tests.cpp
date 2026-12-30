// What a plugin could not take out of the game as it went, for the next one (core/left_behind.h).

#include "core/left_behind.h"

#include <cmath>

#include "check.h"

#define CHECK_EQ(a, b) CHECK((a) == (b))

using namespace gta6d;

int main() {
  CHECK(LeftBehindName(36216) == "left-behind-36216.txt");
  // The world's doors the film had: how each was before, and one line for each.
  LeftGame doors;
  doors.doors = {{0x0123456789ABCDEFull, -0.25f, LeftDoor::kLocked | LeftDoor::kUnlocked | LeftDoor::kWiped, 0}, {7, 1, LeftDoor::kSaid, 0xFFFFFFFFu}};
  const LeftGame theirs = ReadLeftGame(LeftGameText(doors) + "door 0x7 0 0 0\ndoor 0x0 0 0 0\ndoor 0x8 2 0 0\ndoor 0x9 nan 0 0\ndoor 0xA 0 32 0\ndoor 0xB 0 0\n");
  CHECK(theirs.doors.size() == 2);
  if (theirs.doors.size() != 2) return test::Finish("left_behind_tests");
  CHECK(theirs.doors[0].id == 0x0123456789ABCDEFull && theirs.doors[0].open == -0.25f && theirs.doors[1].script == 0xFFFFFFFFu);
  CHECK(theirs.doors[0].how == (LeftDoor::kLocked | LeftDoor::kUnlocked | LeftDoor::kWiped) && theirs.doors[1].how == LeftDoor::kSaid && theirs.doors[1].open == 1);
  // The insides of buildings the film kept, each with the script that keeps it: once, however many plugins wrote it down.
  LeftGame rooms;
  rooms.insides = {{2, 571137}, {101, 472065}};
  CHECK(LeftGameText(rooms) == "inside 2 571137\ninside 101 472065\n");
  const LeftGame kept = ReadLeftGame(LeftGameText(rooms) + "inside 2 571137\ninside\ninside 2\ninside 2 0\ninside 2 x\ninside -1 5\n" +
                                     "inside 2 4294967297\n");
  CHECK(kept.insides.size() == 2 && kept.insides[0].script == 2 && kept.insides[0].number == 571137 && kept.insides[1].script == 101);
  CHECK(kept.doors.empty() && ReadLeftText(LeftGameText(rooms)).empty());
  // The lamps and the furniture the film had switched, and how they were.
  LeftGame rooms_lit;
  rooms_lit.lamps = {{0xFEDCBA98, 7, false, true}, {0x11, 0xFFFFFFFF, true, false}};
  rooms_lit.furniture = {{571137, 0xC5A40B64, true, 2}, {571137, 9, false, 0}};
  rooms_lit.map_groups = {{0xA38F943FD77DB1C4ull, true, false}, {0x3967B9F248BA17B7ull, false, true}};
  const LeftGame read_lit = ReadLeftGame(LeftGameText(rooms_lit) + "lamps 0x11 0xFFFFFFFF 0 1\nlamps 0x12 7 1\nlamps 0x0 7 1 0\nlamps 0x12 7 2 0\nlamps 0x12 7 0 2\n" +
                                     "lamps 0x1FFFFFFFF 7 0 1\nfurniture 571137 9 1 1\nfurniture 0 9 1 1\nfurniture 5 0 1 1\nfurniture 5 9 1 256\nfurniture 5 9 1 1 1\n" +
                                     "mapgroup 0xA38F943FD77DB1C4 0 1\nmapgroup 0x0 1 0\nmapgroup 0x123 2 0\nmapgroup 0x123 0\n");
  CHECK(read_lit.lamps.size() == 2 && read_lit.furniture.size() == 2 && read_lit.map_groups.size() == 2 && LeftGameText(read_lit) == LeftGameText(rooms_lit) && ReadLeftText(LeftGameText(rooms_lit)).empty());
  // The Como and two people of the swap of 2026-12-16 come back as they went.
  std::vector<LeftEntity> left(3);
  left[0].vehicle = true;
  left[0].a = 0xAA3E91E8F9A73287ull;
  left[0].b = 0x203AB6B22FEEDull;
  left[0].model = 0xCA0D7CD291657C2Aull;
  left[1].a = 0xAA3E91E8F9A73287ull;
  left[1].b = 0x200FB6B22FC45ull;
  left[1].model = 0x09BA59DF13C72376ull;
  left[2] = left[1];
  left[2].b = 0x200FC6B22FC45ull;
  const std::vector<LeftEntity> read = ReadLeftText(LeftText(left));
  CHECK_EQ(read.size(), 3u);
  CHECK(read[0].vehicle && read[0].a == left[0].a && read[0].b == left[0].b && read[0].model == left[0].model);
  CHECK(!read[1].vehicle && read[1].b == left[1].b && read[1].model == left[1].model);
  CHECK(!read[2].vehicle && read[2].b == left[2].b);
  // Lines that are not such, a word too few, no entity, no model, Windows line ends and no last end.
  const std::vector<LeftEntity> mixed = ReadLeftText(
      "written 1797\r\n"
      "vehicle 0x1 0x2\r\n"
      "boat 0x1 0x2 0x3\n"
      "person 0x0 0x0 0x5\n"
      "vehicle 0x1 0x2 0x0\n"
      "vehicle 0x1 zz 0x3\n"
      "vehicle 0xA 0xB 0xC\r\n"
      "person 0x7 0x8 0x9");
  CHECK_EQ(mixed.size(), 2u);
  CHECK(mixed[0].vehicle && mixed[0].a == 0xA && mixed[0].b == 0xB && mixed[0].model == 0xC);
  CHECK(!mixed[1].vehicle && mixed[1].model == 0x9);
  // A prop (core/hand_props.h): neither a vehicle nor a person, and back as one.
  std::vector<LeftEntity> prop(1);
  prop[0].object = true;
  prop[0].a = 0x4A372BED82D73857ull;
  prop[0].b = 0x200F36B2571EEull;
  prop[0].model = 0xEFFFD54F1D2716A5ull;
  CHECK(LeftText(prop).rfind("object ", 0) == 0);
  const std::vector<LeftEntity> back = ReadLeftText(LeftText(prop));
  CHECK_EQ(back.size(), 1u);
  CHECK(back[0].object && !back[0].vehicle && back[0].b == prop[0].b && back[0].model == prop[0].model);
  // Vehicles that stay: neither is one to take out.
  std::vector<LeftEntity> stays(4, left[0]);
  for (LeftEntity& one : stays) one.vehicle = false;
  stays[0].tyres = stays[1].tyres = stays[1].shield = stays[2].shield = stays[3].siren = true;
  const std::vector<LeftEntity> stayed = ReadLeftText(LeftText(stays));
  CHECK_EQ(stayed.size(), 4u);
  CHECK(stayed[3].siren && !stayed[3].vehicle && !stayed[3].tyres && !stayed[3].shield && !stayed[0].siren);
  CHECK(stayed[0].tyres && !stayed[0].shield && !stayed[0].vehicle && stayed[0].b == left[0].b);
  CHECK(stayed[1].tyres && stayed[1].shield && !stayed[1].vehicle && !stayed[2].tyres && stayed[2].shield);
  CHECK(ReadLeftText("").empty());
  CHECK(LeftText({}).empty());
  // The game's own things in one file with the rest: each comes back as it went, and only what is named.
  LeftGame game;
  game.cameras = {{517, {-233.5306f, 3.857f, 230.4508f}}, {0, {1, 2, 3}}};
  game.speed = game.clock = game.wet = game.hidden = game.weather = true;
  game.weather_before = 0x97AA0A79u;
  game.wanted_cap = 3;
  game.unhurt_a = 0xAA3E91E8F9A73287ull;
  game.unhurt_b = 0x200FB6B22FC45ull;
  const std::string both = LeftText(prop) + LeftGameText(game);
  const LeftGame again = ReadLeftGame(both);
  CHECK_EQ(again.cameras.size(), 2u);
  CHECK(again.cameras[0].handle == 517 && std::fabs(again.cameras[0].at[0] + 233.5306f) < 0.001f && again.cameras[1].at[2] == 3);
  CHECK(again.speed && again.clock && again.wet && again.hidden && again.weather && again.weather_before == 0x97AA0A79u && again.wanted_cap == 3);
  CHECK(again.unhurt_a == game.unhurt_a && again.unhurt_b == game.unhurt_b);
  CHECK_EQ(ReadLeftText(both).size(), 1u);
  CHECK(LeftGameText({}).empty());
  CHECK(LeftGameText(ReadLeftGame(LeftText(prop))).empty());
  CHECK(LeftGameText(ReadLeftGame("clock\r\n")) == "clock\n");
  // A second plugin that leaves before the first one's things were given back: what the game had of its own is the first's.
  const LeftGame two = ReadLeftGame(both + "weather 7\npolice 0\ncamera 518 4 5 6\n");
  CHECK(two.weather_before == 0x97AA0A79u && two.wanted_cap == 3 && two.cameras.size() == 3);
  CHECK(LeftGameText(ReadLeftGame("camera\ncamera 5\ncamera x 1 2 3\ncamera 5 1 2 z\ncamera 5 1 2 nan\nclock 1\nweather\npolice 9\npolice -1\n")).empty());
  // The character given back, and not to be hurt yet, by itself: nothing else of the game's was held as that plugin went, and the
  // next is told of it all the same (LeaveBehind writes nothing for an empty text).
  LeftGame unhurt;
  unhurt.unhurt_a = 0xAA3E91E8F9A73287ull;
  unhurt.unhurt_b = 0x200FB6B22FC45ull;
  CHECK(LeftGameText(unhurt) == "unhurt 0xAA3E91E8F9A73287 0x200FB6B22FC45\n");
  const LeftGame whom = ReadLeftGame(LeftGameText(unhurt) + "unhurt 0x1 0x2\n");
  CHECK(whom.unhurt_a == unhurt.unhurt_a && whom.unhurt_b == unhurt.unhurt_b && !whom.hidden && ReadLeftText(LeftGameText(unhurt)).empty());
  CHECK(LeftGameText(ReadLeftGame("unhurt\nunhurt 0x1\nunhurt 0x1 x\nunhurt 0x1 0x2 0x3\nunhurt 0x0 0x0\n")).empty());
  // A car of the game's that the film had: the first plugin knew where it was before.
  LeftGame car;
  LeftHome home;
  home.a = 0x11;
  home.b = 0x22;
  home.model = 0xFFFD54F1D2716A5ull;
  home.script = 312;
  home.how = LeftHome::kEngine | LeftHome::kPutOut;
  home.seat = 0;
  home.over = 22.5f;
  const float numbers[4][3] = {{-1072.81f, 2.125f, 2692.94f}, {0.01f, -0.02f, 3.1f}, {12.5f, 0, -7.25f}, {-1042.1f, 2.08f, 2682}};
  for (int i = 0; i < 3; ++i) {
    home.at[i] = numbers[0][i];
    home.turn[i] = numbers[1][i];
    home.velocity[i] = numbers[2][i];
    home.since[i] = numbers[3][i];
  }
  car.homes = {home};
  std::string moved = LeftGameText(car);
  moved.replace(moved.find("-1072.8"), 7, "-1000.0");
  const LeftGame cars = ReadLeftGame(LeftGameText(car) + moved);
  CHECK_EQ(cars.homes.size(), 1u);
  const LeftHome first = cars.homes.empty() ? LeftHome{} : cars.homes.front();
  CHECK(first.a == 0x11 && first.b == 0x22 && first.model == home.model && first.script == 312 && first.how == home.how && first.seat == 0 &&
        first.over == 22.5f);
  for (int i = 0; i < 3; ++i) {
    CHECK(std::fabs(first.at[i] - home.at[i]) < 0.01f && std::fabs(first.turn[i] - home.turn[i]) < 0.0001f);
    CHECK(std::fabs(first.velocity[i] - home.velocity[i]) < 0.001f && std::fabs(first.since[i] - home.since[i]) < 0.01f);
  }
  CHECK(ReadLeftText(LeftGameText(car)).empty());   // not one to take out
  CHECK_EQ(ReadLeftGame("home 0x1 0x2 0x3 0 0 0 1 2 3 0 0 0 0 0 0 1 2 3 -1\n").homes.size(), 1u);
  CHECK(ReadLeftGame("home 0x1 0x2 0x3 0 0 0 1 2 3 0 0 0 0 0 0 1 2 nan -1\nhome 0x1 0x2 0x0 0 0 0 1 2 3 0 0 0 0 0 0 1 2 3 -1\n"
                     "home 0x1 0x2 0x3 0 0 0 1 2 3 0 0 0 0 0 0 1 2 3\nhome 0x1 0x2 0x3\n").homes.empty());
  // The game's own cap of stars as it starts, which the next plugin gives back too.
  LeftGame six;
  six.wanted_cap = 6;
  CHECK(LeftGameText(six) == "police 6\n" && ReadLeftGame("police 6\n").wanted_cap == 6);
  // How bright a screen was by itself: with two plugins in one file the first one's counts here too.
  LeftGame bright;
  bright.screens = {{0xEFFFD54F1D2716A5ull, 3, 2.5f}, {0x9ull, 0, 0.0f}};
  CHECK(LeftGameText(bright) == "screen 0xEFFFD54F1D2716A5 3 2.5\nscreen 0x9 0 0\n");
  const LeftGame shades = ReadLeftGame(LeftGameText(bright) + "screen 0x9 0 50\nscreen 0x9 1 7\n");
  CHECK(shades.screens.size() == 3 && shades.screens[0].model == 0xEFFFD54F1D2716A5ull && shades.screens[0].shader == 3 &&
        shades.screens[0].original == 2.5f && shades.screens[1].original == 0.0f && shades.screens[2].shader == 1);
  CHECK(ReadLeftGame("screen 0x9 1\nscreen 0x0 1 2\nscreen 0x9 70000 2\nscreen 0x9 1 nan\nscreen 0x9 1 2x\n").screens.empty());
  CHECK(ReadLeftText(LeftGameText(bright)).empty());
  // The stars from before, with their place, and that people ignore the character.
  LeftGame hunted;
  hunted.stars = 3;
  hunted.stars_at[0] = -233.5f;
  hunted.stars_at[2] = 12.25f;
  hunted.ignored = true;
  CHECK(LeftGameText(hunted) == "stars 3 -233.500 0.000 12.250\nignored\n");
  const LeftGame wanted = ReadLeftGame(LeftGameText(hunted) + "stars 5 1 2 3\n");
  CHECK(wanted.stars == 3 && wanted.stars_at[0] == -233.5f && wanted.stars_at[2] == 12.25f && wanted.ignored && wanted.cameras.empty());
  CHECK(LeftGameText(ReadLeftGame("stars\nstars 3\nstars 0 1 2 3\nstars 7 1 2 3\nstars 3 1 2 x\nignored 1\n")).empty());
  // The game's studio lights and the hour it had: only where the film had them.
  LeftGame lit;
  lit.studio = true;
  lit.studio_lights = {0, 3};
  lit.hour = 66600;
  CHECK(LeftGameText(lit) == "hour 66600\nstudio 0 3\n");
  const LeftGame dark = ReadLeftGame(LeftGameText(lit) + "hour 5\nstudio 3 1 x -2\n");
  CHECK(dark.studio && dark.studio_lights == (std::vector<int>{0, 3, 1}) && dark.hour == 66600 && !dark.clock);
  CHECK(ReadLeftGame("studio\n").studio && ReadLeftGame("studio\n").studio_lights.empty());
  CHECK(ReadLeftGame("hour 86400\nhour\nhour x\n").hour == -1 && again.hour == -1 && !again.studio);
  // The sky the game had before that of the film's recording, and a weather a script of its own had kept it on.
  LeftGame sky;
  sky.weather = sky.sky = true;
  sky.weather_before = 7;
  sky.weather_kept = 8;
  sky.weather_pages = 9;
  sky.sky_from = 0x9A3F11C7u;
  sky.sky_to = 5;
  sky.sky_blend = 0.25f;
  CHECK(LeftGameText(sky) == "weather 7\nweather-kept 8 9\nsky 2587824583 5 0.25\n");
  const LeftGame clouds = ReadLeftGame(LeftGameText(sky) + "sky 1 2 0.5\nweather-kept 1 2\n");
  CHECK(clouds.sky && clouds.sky_from == 0x9A3F11C7u && clouds.sky_to == 5 && clouds.sky_blend == 0.25f && clouds.weather_kept == 8 &&
        clouds.weather_pages == 9 && clouds.weather_before == 7 && clouds.cameras.empty());
  CHECK(LeftGameText(ReadLeftGame("sky\nsky 1 2\nsky 0 2 0\nsky 1 2 1.5\nsky 1 2 x\nsky 1 99999999999 0\nweather-kept 1\nweather-kept 0 1\n")).empty());
  // The city's own that were hidden: each as it is to be given back.
  LeftGame hidden;
  hidden.city = {{0xAA3E91E8F9A73287ull, 0x203AB6B22FEEDull, 0xCA0D7CD291657C2Aull,
                  LeftHidden::kVehicle | LeftHidden::kHeld | LeftHidden::kEngine | LeftHidden::kScripts | LeftHidden::kFixed | LeftHidden::kRadio},
                 {0x7, 0x8, 0x9, 0},
                 {0xA, 0xB, 0xC, LeftHidden::kHeld | LeftHidden::kQuiet}};
  const LeftGame shown = ReadLeftGame(LeftText(prop) + LeftGameText(hidden) + "city 0x0 0x0 0x9 1\ncity 1 2 0 1\ncity 1 2 3\ncity 1 2 3 512\n");
  CHECK_EQ(shown.city.size(), 3u);
  if (shown.city.size() != 3) return test::Finish("left_behind_tests");
  CHECK(shown.city[0].a == hidden.city[0].a && shown.city[0].b == hidden.city[0].b && shown.city[0].model == hidden.city[0].model);
  CHECK(shown.city[0].how == hidden.city[0].how && shown.city[1].model == 9 && shown.city[1].how == 0 &&
        shown.city[2].how == hidden.city[2].how);
  CHECK(shown.cameras.empty() && ReadLeftText(LeftGameText(hidden)).empty());
  return test::Finish("left_behind_tests");
}
