#include "core/scene_props.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>

#include "check.h"
#include "core/film_carry.h"
#include "core/film_io.h"
#include "core/model_key.h"
#include "core/prop_list.h"
#include "core/trim.h"

using namespace gta6d;

namespace {

bool Near(float a, float b, float off = 1e-3f) { return std::fabs(a - b) <= off; }

const Item* ById(const Film& film, int id) {
  for (const Item& item : film.shots[0].items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

void TestTitles() {
  CHECK(PropTitle("prop_am_chair_wood_08a") == "Chair wood 8");
  CHECK(PropTitle("prop_am_streetlight_02b") == "Street light 2b");
  CHECK(PropTitle("prop_am_tv_greenscreen_01a") == "Tv green screen 1");
  CHECK(PropTitle("prop_box_dumpster_02") == "Box dumpster 2");
  CHECK(PropTitle("prop_am_table_10a") == "Table 10");
  CHECK(PropTitle("something") == "Something");
  CHECK(PropTitle("0x77cac227b9f81819") == "0x77cac227b9f81819");
  CHECK(PropTitle("prop_am_") == "Am");
}

void TestTypedNames() {
  std::string model, error;
  CHECK(PropModelFromText("  Prop_AM_Chair_Wood_08a ", &model, &error) && model == "prop_am_chair_wood_08a");
  CHECK(PropModelFromText("0x77CAC227B9F81819", &model, &error) && model == "0x77cac227b9f81819");
  model = "kept";
  for (const char* no : {"", "   ", "prop am chair", "prop-am", "../x", "0x12", "0x77CAC227B9F8181Z"}) {
    error.clear();
    CHECK(!PropModelFromText(no, &model, &error) && !error.empty() && model == "kept");
  }
  CHECK(!PropModelFromText(std::string(65, 'a'), &model, nullptr));
}

void TestTheListIsRead() {
  const PropList list = ReadPropList(
      "# a remark\r\nSeats|prop_am_chair_01a\r\nSeats|prop_am_chair_01a\r\nno bar\r\n|prop_x\r\nSeats|no model\r\n"
      "Set|prop_am_chair_01a\nSet|prop_am_light_studio_softbox_01a");
  CHECK(list.categories.size() == 2 && list.categories[0] == "Seats" && list.categories[1] == "Set");
  CHECK(list.props.size() == 3);
  CHECK(FindProps(list, "", -1).size() == 2);   // the chair is in both, and shown once
  CHECK(FindProps(list, "", 1).size() == 2);
  CHECK(FindProps(list, "Studio SOFT", -1) == std::vector<int>{2});
  CHECK(FindProps(list, "seats", -1) == std::vector<int>{0});
  CHECK(FindProps(list, "chair studio", -1).empty());
}

// The list the plugin carries (data/props.txt; the tests run in the project's folder).
void TestTheListItCarries() {
  std::ifstream file("data/props.txt", std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  const PropList list = ReadPropList(text);
  CHECK(list.categories.size() >= 15 && list.categories.size() <= 24);
  CHECK(list.props.size() > 5000 && list.props.size() < 9000);
  CHECK(!list.categories.empty() && list.categories.front() == "Film set");
  size_t lines = 0;
  const std::string_view all(text);
  for (size_t pos = 0; pos < all.size();) {
    const size_t nl = all.find('\n', pos);
    const std::string_view line = all.substr(pos, nl == std::string_view::npos ? std::string_view::npos : nl - pos);
    pos = nl == std::string_view::npos ? all.size() : nl + 1;
    if (!line.empty() && line.front() != '#' && line.find('|') != std::string_view::npos) ++lines;
  }
  CHECK(lines == list.props.size());   // none is left out in the reading
  for (const PropModel& prop : list.props) {
    // Neither what the game shows a "pick it up" mark by, nor a far-away version.
    CHECK(prop.model.find("_cash_") == std::string::npos && prop.model.find("lod") == std::string::npos);
  }
  CHECK(FindProps(list, "chair", -1).size() > 50);
  const std::vector<int> lights = FindProps(list, "street light", -1);
  CHECK(!lights.empty() && list.props[static_cast<size_t>(lights.front())].model.find("streetlight") != std::string::npos);
  CHECK(!FindProps(list, "traffic cone", -1).empty() && !FindProps(list, "backdrop", 0).empty());
  CHECK(!FindProps(list, "prop_am_excon_outdoor_movie_screen_01a", 0).empty());
  CHECK(!FindProps(list, "prop_am_scaffold_screen_01a", 0).empty());
  CHECK(!FindProps(list, "le_screen_b_club_large_a_01", -1).empty());
  CHECK(!FindProps(list, "le_z_dn02b_clb_1_screen_01", -1).empty());
  CHECK(FindProps(list, "ds_01b_stunt_party_led_net_01", -1).empty());   // the game never makes this one
  size_t with_video = 0;
  for (const PropModel& prop : list.props) with_video += ShowsVideo(prop.model);
  CHECK(with_video >= 40);   // every one of them can be picked
}

void TestTheBox() {
  const PropBox box{{-0.5f, -1.0f, 0.0f}, {0.5f, 1.0f, 2.0f}};
  CHECK(UsableBox(box));
  CHECK(!UsableBox(PropBox{}));
  CHECK(!UsableBox(PropBox{{0, 0, 0}, {1, -1, 1}}) && !UsableBox(PropBox{{0, 0, 0}, {1, NAN, 1}}));
  CHECK(PropSizeText(PropBox{{0, 0, 0}, {0.95f, 2.4f, 12.3f}}) == "0.95 x 2.4 m, 12 m high");
  CHECK(PropSizeText(PropBox{{-70, 0, 0}, {70, 99.6f, 0.004f}}) == "140 x 100 m, 0.00 m high");
  const float none[2] = {0, 0}, back[2] = {90, 0}, side[2] = {0, 90};
  CHECK(Near(FootBelowOrigin(box, none), 0));
  CHECK(Near(FootBelowOrigin(box, back), 1.0f));   // on its back: its front stands up, its length is its height
  CHECK(Near(FootBelowOrigin(box, side), 0.5f));
  const float at[3] = {10, 5, 20};
  float corners[8][3];
  // However it is tilted and turned, its lowest corner is at the height of its place.
  const float tilts[4][2] = {{0, 0}, {30, 0}, {-45, 20}, {90, 90}};
  for (const auto& tilt : tilts) {
    PropCorners(box, at, 77, tilt, corners);
    float lowest = 1e9f;
    for (const auto& corner : corners) lowest = std::fmin(lowest, corner[1]);
    CHECK(Near(lowest, 5));
  }
  // Turned a quarter, what was along north is along west: the game's heading goes against the clock.
  PropCorners(box, at, 90, none, corners);
  CHECK(Near(corners[2][0], 10 - 1.0f) && Near(corners[2][2], 20 - 0.5f));
}

void TestALineMeetsIt() {
  const PropBox box{{-0.5f, -1.0f, 0.0f}, {0.5f, 1.0f, 2.0f}};
  const float none[2] = {0, 0}, at[3] = {0, 0, 0};
  const float from[3] = {-10, 1, 0}, east[3] = {1, 0, 0}, up[3] = {0, 1, 0};
  CHECK(Near(PropHit(box, at, 0, none, from, east, 0), 9.5f));
  CHECK(Near(PropHit(box, at, 90, none, from, east, 0), 9.0f));   // it is longer that way
  CHECK(PropHit(box, at, 0, none, from, up, 0) < 0);
  const float over[3] = {-10, 2.1f, 0};
  CHECK(PropHit(box, at, 0, none, over, east, 0) < 0 && PropHit(box, at, 0, none, over, east, 0.2f) > 0);
  const float past[3] = {10, 1, 0};
  CHECK(PropHit(box, at, 0, none, past, east, 0) < 0);   // behind where the line begins
}

// A press where a prop and a vehicle are both under the pointer takes the one that stands before the other.
void TestAPressTakesWhatStandsBefore() {
  const PropBox armchair{{-0.45f, -0.45f, 0.0f}, {0.45f, 0.45f, 1.0f}};
  const VehicleSize truck{7.0f, 2.5f}, motorcycle{2.2f, 0.8f};
  const float none[2] = {0, 0}, eye[3] = {0, 1.6f, 0}, parked[3] = {0, 0, -14};   // its side to the camera
  const float side_on = 1.5707964f;
  // The press at a point of the picture: whether it takes the vehicle.
  const auto takes_vehicle = [&](VehicleSize size, const float chair[3], float height) {
    float to[3] = {chair[0] - eye[0], height - eye[1], chair[2] - eye[2]};
    const float length = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    for (float& axis : to) axis /= length;
    const float vehicle = VehicleHit(size, parked, side_on, eye, to);
    const float prop = PropHit(armchair, chair, 0, none, eye, to, 0.05f);
    CHECK(vehicle > 0 && prop > 0);   // it means both
    return VehicleBeforeProp(size, parked, side_on, eye, to, vehicle, prop);
  };
  // An armchair 3 m before a truck, at its foot, its seat and the top of its back.
  const float before[3] = {0.6f, 0, -9.5f};
  for (const float height : {0.1f, 0.5f, 0.95f}) CHECK(!takes_vehicle(truck, before, height));
  // One the truck hides is not taken through it.
  const float behind[3] = {0.6f, 0, -17.0f};
  CHECK(takes_vehicle(truck, behind, 0.6f));
  // One beside a motorcycle, a little farther off than its middle, is in full view.
  const float beside[3] = {1.8f, 0, -14.6f};
  CHECK(!takes_vehicle(motorcycle, beside, 0.5f));
}

void TestAPropInAFilm() {
  Document doc(GameFilm());
  CHECK(PropsIn(doc.shot()) == 0 && !FilmWorthCarrying(doc.film()));
  const int chair = doc.AddItem(ItemKind::Prop, "Chair", "place", false);
  CHECK(doc.UndoLabel() == "Add prop" && FilmWorthCarrying(doc.film()));
  if (Item* item = doc.EditItem(chair, "Add prop", "place")) {
    item->kit = "prop_am_chair_wood_08a";
    item->position[0] = 12.5f;
    item->marked = true;
    item->heading = 30;
    item->tilt[0] = -12;
    item->solid = false;
    item->screen_movie = "set_dressing/dn02b_clb_1_loop";
    item->screen_brightness = 25.0f;
  }
  doc.EndGesture();
  const float beside[3] = {1, 0, 0};
  Item copy = CopyOfProp(*ById(doc.film(), chair), beside);
  copy.name = FreePropName(doc.shot(), "Chair");
  CHECK(copy.name == "Chair (2)" && FreePropName(doc.shot(), "Table") == "Table");
  CHECK(IsGivenPropName("Chair", "Chair") && IsGivenPropName(copy.name, "Chair") && IsGivenPropName("Prop (12)", ""));
  for (const char* own : {"Chair left", "Chair (left)", "Chair ()", "Chair (2) b", "Chairs", "My chair", ""}) CHECK(!IsGivenPropName(own, "Chair"));
  CHECK(!IsGivenPropName("Anything", ""));
  const int second = doc.AddCopy(copy, "Duplicate prop", "duplicate");
  doc.EndGesture();
  CHECK(PropsIn(doc.shot()) == 2 && ById(doc.film(), second)->position[0] == 13.5f && ById(doc.film(), second)->tilt[0] == -12);
  CHECK(doc.Undo() && PropsIn(doc.shot()) == 1);
  CHECK(doc.Undo() && PropsIn(doc.shot()) == 0);   // the add and its place are one step
  CHECK(doc.Redo() && doc.Redo() && PropsIn(doc.shot()) == 2);

  const std::string text = FilmToText(doc.film());
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error));
  const Item* again = ById(read, chair);
  CHECK(again && again->kind == ItemKind::Prop && again->kit == "prop_am_chair_wood_08a" && again->heading == 30);
  CHECK(again && again->tilt[0] == -12 && again->tilt[1] == 0 && !again->solid && again->marked);
  CHECK(again && again->screen_movie == "set_dressing/dn02b_clb_1_loop" && Near(again->screen_brightness, 25.0f));
  CHECK(ById(read, second) && ById(read, second)->screen_movie == "set_dressing/dn02b_clb_1_loop" &&
        Near(ById(read, second)->screen_brightness, 25.0f));

  // The opening view of a film with nobody in it looks at its first prop.
  CameraView view;
  float focus[3];
  CHECK(OpeningViewOf(read.shots[0], 0, &view, focus) && focus[0] == 12.5f);

  // Cut out of the scene, the piece keeps its props where they are.
  Shot piece = read.shots[0];
  piece.length = 200;
  CHECK(TrimShot(&piece, 20, 100, 60, GaitTable{}) && PropsIn(piece) == 2 && piece.items[1].position[0] == read.shots[0].items[1].position[0]);
}

void TestWhatAFileMayNotSay() {
  Document doc(GameFilm());
  const int id = doc.AddItem(ItemKind::Prop, "Box");
  if (Item* item = doc.EditItem(id, "Edit", "edit")) {
    item->kit = "no model at all!";
    item->tilt[0] = 9000;
  }
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error));
  const Item* box = ById(read, id);
  CHECK(box && box->kit.empty() && box->tilt[0] == 180 && box->solid);
  // A video that is no plain name does not come into the film, and a brightness stays within its limits.
  const auto with = [](const std::string& fields) {
    Document one(GameFilm());
    one.AddItem(ItemKind::Prop, "Screen");
    std::string file = FilmToText(one.film()), why;
    const std::string kind = "\"kind\": \"prop\",";
    CHECK(file.find(kind) != std::string::npos);
    file.insert(file.find(kind) + kind.size(), " " + fields + ",");
    Film out;
    CHECK(FilmFromText(file, &out, &why));
    for (const Item& item : out.shots[0].items) {
      if (item.kind == ItemKind::Prop) return item;
    }
    return Item{};
  };
  CHECK(with("\"screen_movie\": \"file:mine.bk2\"").screen_movie == "file:mine.bk2");
  CHECK(with("\"screen_movie\": \"file://server/share/x.bk2\"").screen_movie.empty());
  CHECK(with("\"screen_movie\": \"file:C:/Users/someone/x.bk2\"").screen_movie.empty());
  CHECK(with("\"screen_movie\": 7, \"screen_brightness\": \"far\"").screen_brightness == 1.0f);
  CHECK(with("\"screen_brightness\": 1e30").screen_brightness == 100.0f && with("\"screen_brightness\": -3").screen_brightness == 0.0f);
  // One as it is put down first says nothing of its own.
  Document plain(GameFilm());
  plain.AddItem(ItemKind::Prop, "Box");
  const std::string text = FilmToText(plain.film());
  CHECK(text.find("\"tilt\"") == std::string::npos && text.find("\"solid\"") == std::string::npos &&
        text.find("\"screen_movie\"") == std::string::npos && text.find("\"screen_brightness\"") == std::string::npos);
  CHECK(ClampScreenBrightness(-5.0f) == 0.0f && ClampScreenBrightness(500.0f) == 100.0f && ClampScreenBrightness(1.0f) == 1.0f);
  CHECK(ScreenLight(1.0f, 1.0f) == kScreenLight && ScreenLight(0.0f, 1.0f) == kScreenLight && ScreenLight(1500.0f, 1.0f) == 1500.0f);
  CHECK(ScreenLight(1.0f, 100.0f) == kScreenLight * 100.0f && ScreenLight(1500.0f, 0.5f) == 750.0f && ScreenLight(1500.0f, 0.0f) == 0.0f);
  CHECK(ScreenLight(std::nanf(""), 1.0f) == kScreenLight && ScreenLight(1.0f, std::nanf("")) == kScreenLight);
}

void TestVideoPace() {
  // 30 pictures a second of a video with 30: one frame each, however many ticks a picture takes.
  VideoPace pace;
  uint32_t frame = 358;   // near its end: it goes on over it
  int shown = 0;
  for (int picture = 0; picture < 40; ++picture) {
    for (int tick = 0; tick < 12; ++tick) {
      if (!pace.Runs(frame, 360, 30.0f, 5.0 + picture / 30.0)) continue;
      frame = frame % 360 + 1;   // the game plays it for a tick
      ++shown;
    }
    CHECK(shown == picture);
  }
  // Too far by a frame, it waits for the film.
  frame = frame % 360 + 1;
  CHECK(!pace.Runs(frame, 360, 30.0f, 5.0 + 40 / 30.0) && pace.Runs(frame, 360, 30.0f, 5.0 + 41 / 30.0));
  // The film goes back, for its sound or its layers: from where the video is now.
  CHECK(!pace.Runs(frame, 360, 30.0f, 5.0) && pace.Runs(frame, 360, 30.0f, 5.0 + 1 / 30.0));
  // Another rate than the film's, and no video at all.
  VideoPace fast;
  CHECK(!fast.Runs(1, 100, 60.0f, 0) && fast.Runs(2, 100, 60.0f, 1 / 30.0) && !fast.Runs(3, 100, 60.0f, 1 / 30.0));
  VideoPace none;
  CHECK(!none.Runs(0, 0, 30.0f, 0) && !none.Runs(1, 1, 30.0f, 1) && !none.Runs(1, 50, 0.0f, 2));
}

// An LED wall that lies on its back in its own file. Fails if it is not on its lower edge when it is put down, with its picture
// where the front of another prop is.
void TestAWallThatLiesIsStoodUp() {
  const auto put = [](const char* model, float heading) {
    Item item;
    item.kind = ItemKind::Prop;
    item.kit = model;
    item.heading = heading;
    StandNewProp(&item);
    return item;
  };
  const Item box = put("prop_am_tv_01a", 30);
  CHECK(box.tilt[0] == 0 && box.tilt[1] == 0 && box.heading == 30);
  const PropBox lying{{-2, -1, 0}, {2, 1, 0.1f}};   // four metres wide, two high once it stands, its picture on top
  const Item wall = put("le_screen_b_club_large_b_01", 350);
  CHECK(wall.heading == 170);
  float corners[8][3];
  PropCorners(lying, wall.position, wall.heading, wall.tilt, corners);
  float low = 1e9f, high = -1e9f;
  for (const auto& corner : corners) {
    low = std::min(low, corner[1]);
    high = std::max(high, corner[1]);
  }
  CHECK(std::fabs(low) < 1e-4f && std::fabs(high - 2) < 1e-4f);
  // The front of a prop that faces 350 looks along (-sin, -cos) of it: the four corners of the picture are on that side.
  const float to[2] = {-std::sin(350 * 3.14159265f / 180), -std::cos(350 * 3.14159265f / 180)};
  for (int i = 0; i < 4; ++i) {
    CHECK((corners[i + 4][0] - corners[i][0]) * to[0] + (corners[i + 4][2] - corners[i][2]) * to[1] > 0.09f);
  }
  for (const char* model : {"le_screen_b_sb_13_bld2_structure1a", "le_screen_b_sb_40_tower2_01", "le_z_sb01_screen_vip_01"}) {
    const Item turned = put(model, 30);
    CHECK(IsLedScreenModel(model) && turned.heading == 210 && turned.tilt[0] == 0 && turned.tilt[1] == 0);
  }
  for (const char* model : {"le_z_dn02b_clb_1_screen_01", "le_screen_diodes_large_01a", "le_screen_b_megamundo_02a",
                            "le_screen_b_ocean_view_hotel_04a"}) {
    CHECK(IsLedScreenModel(model) && put(model, 0).tilt[0] == wall.tilt[0]);
  }
  CHECK(put("le_screen_b_club_nine1nine_16x9_01", 0).tilt[0] == wall.tilt[0]);   // an object without a video
  CHECK(PropStandOf("le_screen_b_club_large_a_01").tilt == 0 && PropStandOf("le_screen_b_club_small_a_01").turn == 0);
}

void TestScreenMovies() {
  CHECK(IsLedScreenModel("le_screen_b_club_large_a_01") && !IsLedScreenModel("le_screen_b_club_large_a_02"));
  CHECK(!IsLedScreenModel("prop_am_tv_01a") && !IsLedScreenModel(""));
  CHECK(ShowsVideo("le_screen_b_club_large_a_01") && ShowsVideo("prop_am_tv_01a") && ShowsVideo("prop_am_smartphone_01a"));
  CHECK(!ShowsVideo("prop_am_tv_04a") && !ShowsVideo("prop_am_scaffold_screen_01a") && !ShowsVideo("prop_am_tv") && !ShowsVideo(""));
  CHECK(!ScreenMoviePresets().empty());
  std::string out, error;
  CHECK(ScreenMovieFromText("  $(common)/movies/set_dressing/DN02B_CLB_1_LOOP.bk2 ", &out, &error) &&
        out == "set_dressing/dn02b_clb_1_loop");
  CHECK(ScreenMovieFromText("common:/movies/set_dressing\\DN03B_CLB_1_MAIN.BK2", &out, &error) &&
        out == "set_dressing/dn03b_clb_1_main");
  CHECK(ScreenMovieFromText("set_dressing/sb13_bar_1_dj", &out, &error) && out == "set_dressing/sb13_bar_1_dj");
  CHECK(ScreenMovieFromText("0xDEADBEEF", &out, &error) && out == "0xdeadbeef" && ScreenMovieHash(out) == 0xDEADBEEFu);
  CHECK(ScreenMovieHash("set_dressing/dn02b_clb_1_loop") != 0 &&
        ScreenMovieHash("set_dressing/DN02B_CLB_1_LOOP.bk2") == ScreenMovieHash("set_dressing/dn02b_clb_1_loop"));
  CHECK(ScreenMovieTitle("") == "Off" && ScreenMovieTitle("set_dressing/dn02b_clb_1_loop") == "Nine1Nine club loop" &&
        ScreenMovieTitle("tv/ad_leo") == "ad_leo");
  CHECK(ScreenMovieFromText("file:stage_loop.bk2", &out, &error) && out == "file:stage_loop.bk2" &&
        IsCustomScreenMovie(out) && CustomScreenMovieFile(out) == "stage_loop.bk2" &&
        ScreenMovieTitle(out) == "stage_loop.bk2" && ScreenMovieHash(out) != 0);
  // The name alone, as it is in the folder, also with two dots or a space in it.
  CHECK(ScreenMovieFromText("\"Main Stage.BK2\"", &out, &error) && out == "file:Main Stage.BK2" &&
        ScreenMovieTitle(out) == "Main Stage.BK2");
  CHECK(ScreenMovieFromText("FILE: take..2.bk2", &out, &error) && out == "file:take..2.bk2");
  CHECK(ScreenMovieHash("file:Stage.bk2") == ScreenMovieHash("file:stage.BK2"));
  // The game's own number for a name.
  CHECK(ScreenMovieHash("tv/brnd_vl_idnt_cltr") == Joaat("tv/brnd_vl_idnt_cltr") && Joaat("a") == 0xCA2E9442u);
  for (const char* bad : {"", "   ", "../evil", "bad space", "0x1234", "0xGGGGGGGG", "clip.mp4", "file:clip.mp4", "clip.bik",
                          "file:", "file:.bk2", "file:nul.bk2", "Com1.x.bk2", "file:a?.bk2", "file:a\tb.bk2", "common:movies"}) {
    CHECK(!ScreenMovieFromText(bad, &out, &error) && !error.empty() && ScreenMovieHash(bad) == 0);
  }
  CHECK(!ScreenMovieFromText("file:" + std::string(300, 'a') + ".bk2", &out, &error));
  // Neither a path nor another computer, however it is written.
  for (const char* path : {"C:\\Videos\\clip.bk2", "C:clip.bk2", "file:C:/Users/someone/clip.bk2", "file:\\\\server\\share\\x.bk2",
                           "\\\\server\\share\\x.bk2", "//server/share/x.bk2", "\\\\?\\C:\\x.bk2", "http://server/x.bk2",
                           "file:../escape.bk2", "file:sub\\x.bk2", "file:x.bk2:other.bk2"}) {
    error.clear();
    CHECK(!ScreenMovieFromText(path, &out, &error) && error.find("Screens folder") != std::string::npos);
  }
}

}  // namespace

int main() {
  TestTitles();
  TestTypedNames();
  TestTheListIsRead();
  TestTheListItCarries();
  TestTheBox();
  TestALineMeetsIt();
  TestAPressTakesWhatStandsBefore();
  TestAPropInAFilm();
  TestWhatAFileMayNotSay();
  TestVideoPace();
  TestAWallThatLiesIsStoodUp();
  TestScreenMovies();
  return test::Finish("scene_props_tests");
}
