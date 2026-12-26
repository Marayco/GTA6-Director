// The layers of a film's overlays (core/overlay_tracks.h): what they are called, which overlays give one, and what a file
// says of one that covers. What they are laid over a picture is held against the overlay itself in overlay_pass_tests.cpp.

#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/overlay_tracks.h"

using namespace gta6d;

namespace {

int Add(Shot* shot, OverlayKind kind, int first, int length) {
  Overlay overlay = NewOverlay(*shot, 60, StartOverlayLook(kind), 0, first);
  overlay.fade_in = overlay.fade_out = 0;
  const int id = AddOverlay(shot, overlay);
  SetOverlaySpan(OverlayOf(shot, id), first, first + length);
  return id;
}

int ValueAt(OverlayKind kind, const char* id) {
  const OverlayKindInfo& info = OverlayInfo(kind);
  for (int v = 0; v < info.values; ++v) {
    if (std::string(info.value[v].id) == id) return v;
  }
  return -1;
}

void WhichGiveALayer() {
  std::string says;
  const auto ground = [&](OverlayKind kind, OverlayBlend blend, const char* id = nullptr, float value = 0) {
    OverlayLook look = StartOverlayLook(kind);
    look.blend = blend;
    if (id) {
      CHECK(ValueAt(kind, id) >= 0);
      look.value[ValueAt(kind, id)] = value;
    }
    return GroundOf(look, &says);
  };
  // Those of light alone are laid as they were, over black; one that only takes away over white; the rest say how much they cover.
  for (const OverlayKind kind : {OverlayKind::FilmBurn, OverlayKind::LightLeak, OverlayKind::Ink}) {
    CHECK(ground(kind, OverlayBlend::Add) == OverlayGround::Black && says.empty());
    CHECK(ground(kind, OverlayBlend::Screen) == OverlayGround::Black && says.empty());
    CHECK(ground(kind, OverlayBlend::Multiply) == OverlayGround::White && says.empty());
    CHECK(ground(kind, OverlayBlend::Cover) == OverlayGround::Cut && says.empty());
  }
  for (const OverlayKind kind : {OverlayKind::Dust, OverlayKind::Tape, OverlayKind::Scope}) {
    CHECK(ground(kind, OverlayInfo(kind).blend) == OverlayGround::Cut);
  }
  // A scope's says what it does to the picture itself: in its glass, and beside it where the scene is seen there.
  const auto scope = [&](float glass, float zoom, float around) {
    OverlayLook look = StartOverlayLook(OverlayKind::Scope);
    look.value[ValueAt(OverlayKind::Scope, "glass")] = glass;
    look.value[ValueAt(OverlayKind::Scope, "zoom")] = zoom;
    look.value[ValueAt(OverlayKind::Scope, "around")] = around;
    CHECK(GroundOf(look, &says) == OverlayGround::Cut);
    return says;
  };
  CHECK(scope(40, 1.5f, 70) == "the bend and the magnifying of its glass, and the blur beside it");
  CHECK(scope(0, 1, 70) == "the blur beside it");
  CHECK(scope(40, 1, 0) == "the bend and the magnifying of its glass");
  CHECK(scope(0, 1, 0) == "");
  // Those that move the picture have none, and say why.
  CHECK(ground(OverlayKind::Glitch, OverlayBlend::Cover) == OverlayGround::None && !says.empty());
  CHECK(ground(OverlayKind::Glitch, OverlayBlend::Screen) == OverlayGround::None && !says.empty());
}

void Names() {
  Shot shot;
  shot.length = 600;
  const int leak = Add(&shot, OverlayKind::LightLeak, 0, 100);
  const int glitch = Add(&shot, OverlayKind::Glitch, 50, 100);
  const int dust = Add(&shot, OverlayKind::Dust, 200, 100);
  OverlayOf(&shot, leak)->look.blend = OverlayBlend::Screen;
  Overlay* own = OverlayOf(&shot, dust);
  own->ready = "Old \"8 mm\" v1.2: cut";
  own->ready_own = true;
  own->look.value[ValueAt(OverlayKind::Dust, "flicker")] = 0.5f;
  const std::vector<OverlayTrack> tracks = OverlayTracksOf(shot, 0, 599);
  CHECK(tracks.size() == 3);
  if (tracks.size() != 3) return;
  CHECK(tracks[0].overlay.id == leak && tracks[0].word == "overlay 1 " + OverlayTitle(shot.overlays[0]) + " (Screen)" && std::string(BlendOf(tracks[0])) == "SCREEN");
  CHECK(tracks[1].overlay.id == glitch && tracks[1].word.empty() && tracks[1].ground == OverlayGround::None);
  CHECK(tracks[2].overlay.id == dust && tracks[2].word.rfind("overlay 2 Old", 0) == 0 && std::string(BlendOf(tracks[2])).empty());
  // No sign that Windows refuses, no dot that would be taken for an end; and each is known again as a video's own.
  for (const OverlayTrack& one : tracks) {
    CHECK(one.word.find_first_of("\\/:*?\"<>|.") == std::string::npos);
    CHECK(one.word.empty() || (IsOverlayWord(one.word) && MadeWith("Miami", "Miami - " + one.word) && MadeWith("Miami", "Miami - " + one.word + ".mp4")));
  }
  CHECK(IsOverlayWord(kBareWord) && MadeWith("Miami", "Miami - without overlays.mp4"));
  for (const char* other : {"overlay", "overlay x", "overlay 1x", "overlays", "my overlay 1", "overlay 1 a.png", ""}) CHECK(!IsOverlayWord(other));
  CHECK(!MadeWith("Miami", "Miami - overlay.mp4") && !MadeWith("Miami", "Miami overlay 1.mp4"));
  CHECK(OverlayStillPath("C:\\x\\Shot.png", kBareWord) == "C:\\x\\Shot without overlays.png");
  CHECK(OverlayStillPath("C:\\x\\Shot", "overlay 1") == "C:\\x\\Shot overlay 1.png");
  // A long title is cut between two letters.
  own = OverlayOf(&shot, dust);
  own->ready = std::string(31, 'a') + "\xC3\xA9\xC3\xA9";
  CHECK(OverlayTracksOf(shot, 0, 599)[2].word == "overlay 2 " + std::string(31, 'a'));

  // What is said of them: the one without a layer, and what a layer lacks.
  const std::string none = OverlayTracksNote(tracks, true), less = OverlayTracksNote(tracks, false);
  CHECK(none == tracks[1].title + " has no layer, it tears the picture itself");
  CHECK(less == "The layer of " + tracks[2].title + " is without the flicker of the picture.");
  CHECK(OverlayTracksNote({tracks[0]}, true).empty() && OverlayTracksNote({tracks[0]}, false).empty());
}

void WhenTheyShow() {
  Shot shot;
  shot.length = 600;
  const int early = Add(&shot, OverlayKind::LightLeak, 0, 100);
  const int late = Add(&shot, OverlayKind::FilmBurn, 300, 100);
  CHECK(OverlayTracksOf(shot, 100, 299).empty());
  std::vector<OverlayTrack> tracks = OverlayTracksOf(shot, 50, 299);
  CHECK(tracks.size() == 1 && tracks[0].overlay.id == early);
  tracks = OverlayTracksOf(shot, 0, 300);
  CHECK(tracks.size() == 2 && tracks[1].overlay.id == late);
  // Its file has a frame for each of the video's, with nothing in it where the overlay is not there.
  CHECK(OverlayTrackAt(shot, tracks[1], 299, 60, 0).count == 0 && OverlayTrackAt(shot, tracks[1], 300, 60, 0).count == 1);
  const OverlayLayers whole = OverlayLayersAt(shot, 340, 60, 0), alone = OverlayTrackAt(shot, tracks[1], 340, 60, 0);
  CHECK(whole.count == 1 && alone.count == 1);
  for (int i = 0; i < 32; ++i) CHECK(whole.layer[0][i] == alone.layer[0][i]);
  // One that the film does not show, there being four under it, is in no layer either.
  Shot many;
  many.length = 100;
  for (int i = 0; i < 5; ++i) Add(&many, OverlayKind::LightLeak, 0, i == 0 ? 50 : 100);
  tracks = OverlayTracksOf(many, 0, 49);
  CHECK(tracks.size() == 4);
  tracks = OverlayTracksOf(many, 0, 99);
  CHECK(tracks.size() == 5 && OverlayTrackAt(many, tracks[4], 20, 60, 0).count == 0 && OverlayTrackAt(many, tracks[4], 60, 60, 0).count == 1);
  // And of many no more than can be written side by side.
  Shot long_one;
  long_one.length = 1000;
  for (int i = 0; i < 12; ++i) Add(&long_one, OverlayKind::LightLeak, i * 50, 50);
  tracks = OverlayTracksOf(long_one, 0, 999);
  size_t files = 0;
  std::set<std::string> words;
  for (const OverlayTrack& one : tracks) {
    if (one.ground == OverlayGround::None) continue;
    ++files;
    words.insert(one.word);
  }
  CHECK(tracks.size() == 12 && files == kMostOverlayTracks && words.size() == files && !OverlayTracksNote(tracks, true).empty());
}

void Cut() {
  // A half red veil, a solid grey, nothing, and one that takes blue away.
  const double under[4][3] = {{.2, .4, .6}, {.9, .1, .5}, {.3, .3, .3}, {.5, .5, .5}};
  const double colour[4][3] = {{1, 0, 0}, {.5, .5, .5}, {0, 0, 0}, {0, 0, 0}};
  const double left[4][3] = {{.5, .5, .5}, {0, 0, 0}, {1, 1, 1}, {1, 1, .8}};
  Picture16 black, white;
  black.width = white.width = 4;
  black.height = white.height = 1;
  for (int i = 0; i < 4; ++i) {
    for (int c = 0; c < 3; ++c) {
      const double added = colour[i][c] * (1 - left[i][c]);
      black.rgb.push_back(static_cast<uint16_t>(std::lround(added * 65535)));
      white.rgb.push_back(static_cast<uint16_t>(std::lround((added + left[i][c]) * 65535)));
    }
  }
  Plane cover;
  Picture16 cut = black;
  CHECK(CutOfOverlay(&cut, white, &cover) && cover.value.size() == 4);
  for (int i = 0; i < 4; ++i) {
    for (int c = 0; c < 3; ++c) {
      const double wanted = black.rgb[i * 3 + c] / 65535.0 + under[i][c] * left[i][c];
      const double got = cut.rgb[i * 3 + c] / 65535.0 * cover.value[i] + under[i][c] * (1 - cover.value[i]);
      CHECK(std::fabs(got - wanted) < .0001);   // the last lies on the middle grey, where it is right too
    }
  }
  CHECK(cover.value[2] == 0 && std::fabs(cover.value[0] - .5) < .0001 && cover.value[1] == 1);
  white.width = 2;
  CHECK(!CutOfOverlay(&cut, white, &cover));
}

}  // namespace

int main() {
  WhichGiveALayer();
  Names();
  WhenTheyShow();
  Cut();
  return test::Finish("overlay_tracks_tests");
}
