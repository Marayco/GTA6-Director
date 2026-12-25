#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/film_carry.h"
#include "core/film_io.h"
#include "core/overlays.h"
#include "core/performance.h"

using namespace gta6d;

namespace {

constexpr int kFps = 24;

Film Empty(int length = 240) {
  Film film;
  film.fps = kFps;
  Shot shot;
  shot.id = 1;
  shot.length = length;
  film.shots = {shot};
  return film;
}

int Add(Shot* shot, OverlayKind kind, int first, float seconds) {
  return AddOverlay(shot, NewOverlay(*shot, kFps, ReadyOverlays(kind).first->look, seconds, first));
}

bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
bool Same(const OverlayLayers& a, const OverlayLayers& b) {
  if (a.count != b.count) return false;
  for (int i = 0; i < a.count; ++i) {
    for (int f = 0; f < 32; ++f) {
      if (!Near(a.layer[i][f], b.layer[i][f])) return false;
    }
  }
  return true;
}

void TestANewOne() {
  Film film = Empty();
  Shot& shot = film.shots[0];
  const int burn = Add(&shot, OverlayKind::FilmBurn, 30, 1.0f);
  CHECK(burn == 1 && OverlayOf(shot, burn)->first == 30 && OverlayOf(shot, burn)->length == 24 && !OverlayOf(shot, burn)->to_end);
  const int dust = Add(&shot, OverlayKind::Dust, 100, 0);
  CHECK(OverlayOf(shot, dust)->to_end && OverlayOf(shot, dust)->length == 140);
  // No longer than there is room for.
  CHECK(OverlayOf(shot, Add(&shot, OverlayKind::Ink, 230, 5))->length == 10);
  CHECK(OverlayOf(shot, Add(&shot, OverlayKind::Ink, 900, 5))->first == 239);
  std::set<int> variations;
  for (const Overlay& one : shot.overlays) CHECK(variations.insert(one.variation).second);
  while (AddOverlay(&shot, Overlay{})) {}
  CHECK(shot.overlays.size() == kMostOverlays);
  CHECK(FilmWorthCarrying(film) && !FilmWorthCarrying(Empty()));
}

void TestShuffled() {
  std::set<int> seen;
  int variation = 5;
  for (int i = 0; i < 65536; ++i) {
    variation = NextVariation(variation);
    CHECK(variation >= 0 && variation < 65536);
    seen.insert(variation);
  }
  CHECK(seen.size() == 65536);
}

void TestWhatShows() {
  Film film = Empty();
  Shot& shot = film.shots[0];
  CHECK(OverlayLayersAt(shot, 10, kFps, 0).count == 0);
  Overlay& burn = *OverlayOf(&shot, Add(&shot, OverlayKind::FilmBurn, 48, 2.0f));
  CHECK(OverlayLayersAt(shot, 47.99, kFps, 0).count == 0 && OverlayLayersAt(shot, 96, kFps, 0).count == 0);
  burn.look.speed = 0.5f;
  burn.mirror_x = burn.mirror_y = true;
  burn.variation = 40000;
  burn.amount = 80;
  const OverlayLayers layers = OverlayLayersAt(shot, 72, kFps, 0.25f);
  const float* f = layers.layer[0];
  CHECK(layers.count == 1 && f[0] == 0 && Near(f[1], 0.8f) && Near(f[2], 0.5f) && Near(f[3], 24.0f / 47.0f) && f[4] == 40000);
  CHECK(f[5] == static_cast<float>(static_cast<int>(burn.look.blend)) && f[6] == 3 && f[7] == 0.25f);
  for (int i = 0; i < kOverlayValues; ++i) CHECK(f[8 + i] == burn.look.value[i]);
  for (int i = 0; i < 3; ++i) CHECK(f[16 + i] == burn.look.colour[0][i] && f[20 + i] == burn.look.colour[1][i]);
  CHECK(OverlayLayersAt(shot, 95, kFps, 0).layer[0][3] == 1);
  // The film's moment decides, whatever was asked before.
  const OverlayLayers again = OverlayLayersAt(shot, 72, kFps, 0.25f);
  CHECK(Same(again, layers));

  SetOverlayFades(&burn, 12, 24);
  CHECK(Near(OverlayStrengthAt(burn, 48), 0.8f * 0.5f / 12) && Near(OverlayStrengthAt(burn, 53.5), 0.4f) && Near(OverlayStrengthAt(burn, 65), 0.8f));
  CHECK(Near(OverlayStrengthAt(burn, 95), 0.8f * 0.5f / 24) && Near(OverlayStrengthAt(burn, 83.5), 0.4f));
  SetLookKey(&burn.amount_keys, 60, 0);
  SetLookKey(&burn.amount_keys, 70, 100);
  CHECK(OverlayStrengthAt(burn, 60) == 0 && OverlayLayersAt(shot, 60, kFps, 0).count == 0 && Near(OverlayStrengthAt(burn, 70), 1));
}

// Ink moves only in that it grows: its speed is how fast.
void TestInkGrowsAsFastAsAsked() {
  Film film = Empty();
  Shot& shot = film.shots[0];
  Add(&shot, OverlayKind::Ink, 0, 2);
  const double last = shot.overlays[0].length - 1;
  const auto grown = [&](float speed, double frame) {
    shot.overlays[0].look.speed = speed;
    return OverlayLayersAt(shot, frame, kFps, 0).layer[0][3];
  };
  SetOverlayFades(&shot.overlays[0], 0, 0);
  CHECK(Near(grown(1, last), 1) && Near(grown(1, last / 2), 0.5f) && Near(grown(2, last / 4), 0.5f) && Near(grown(2, last), 1));
  CHECK(Near(grown(0.5f, last), 0.5f) && Near(grown(0, last), 0));
}

// The last key taken away leaves the amount as it was there.
void TestTheLastKeyLeavesItsAmount() {
  Overlay one;
  one.length = 100;
  SetLookKey(&one.amount_keys, 10, 30);
  SetLookKey(&one.amount_keys, 50, 70);
  CHECK(!RemoveOverlayKey(&one, 11) && RemoveOverlayKey(&one, 10) && one.amount == 100 && OverlayAmountAt(one, 10) == 70);
  CHECK(RemoveOverlayKey(&one, 50) && one.amount_keys.empty() && one.amount == 70);
}

void TestFourAtOnce() {
  Film film = Empty();
  Shot& shot = film.shots[0];
  for (int i = 0; i < 6; ++i) Add(&shot, static_cast<OverlayKind>(i), 0, 0);
  for (Overlay& one : shot.overlays) SetOverlayFades(&one, 0, 0);
  OverlayLayers layers = OverlayLayersAt(shot, 10, kFps, 0);
  CHECK(layers.count == 4 && layers.layer[3][0] == 3);
  CHECK(!OverlayWaits(shot, 4, 10) && OverlayWaits(shot, 5, 10) && OverlayWaits(shot, 6, 10));
  // One that shows nothing takes no place.
  shot.overlays[1].amount = 0;
  layers = OverlayLayersAt(shot, 10, kFps, 0);
  CHECK(layers.count == 4 && layers.layer[1][0] == 2 && !OverlayWaits(shot, 5, 10) && !OverlayWaits(shot, 2, 10));
  CHECK((OverlayRows(shot) == std::vector<int>{0, 1, 2, 3, 4, 5}));
  CHECK(RaiseOverlay(&shot, 6, -1) && shot.overlays[4].id == 6 && RaiseOverlay(&shot, 6, 1) && !RaiseOverlay(&shot, 6, 1));
  shot.overlays.clear();
  const int a = Add(&shot, OverlayKind::Ink, 0, 1), b = Add(&shot, OverlayKind::Ink, 24, 1), c = Add(&shot, OverlayKind::Ink, 12, 1);
  CHECK((OverlayRows(shot) == std::vector<int>{0, 0, 1}));
  CHECK(!RaiseOverlay(&shot, a, -1) && RaiseOverlay(&shot, a, 1) && shot.overlays[2].id == a && shot.overlays[0].id == b && shot.overlays[1].id == c);
}

void TestMovedAndPulled() {
  Film film = Empty();
  Shot& shot = film.shots[0];
  Overlay& one = *OverlayOf(&shot, Add(&shot, OverlayKind::Ink, 48, 2));
  SetLookKey(&one.amount_keys, 50, 20);
  SetLookKey(&one.amount_keys, 90, 60);
  const float then = OverlayAmountAt(one, 60);
  MoveOverlay(&one, 148);
  CHECK(one.first == 148 && one.length == 48 && one.amount_keys[0].frame == 150 && OverlayAmountAt(one, 160) == then);
  MoveOverlay(&one, -5);
  CHECK(one.first == 0 && one.amount_keys[0].frame == 2);
  SetOverlaySpan(&one, 40, 60);
  CHECK(one.first == 40 && one.length == 20 && one.whole == 0 && OverlayRun(one) == 20);
  // A key before its first frame is not lost by a move, unless the film begins after it.
  MoveOverlay(&one, 30);
  CHECK(one.amount_keys.size() == 2 && one.amount_keys[0].frame == 0);
  SetOverlayFades(&one, 15, 10);
  CHECK(one.fade_in + one.fade_out == 20 && one.fade_out == 10);
  SetOverlayFades(&one, 10, 18);
  CHECK(one.fade_in == 10 && one.fade_out == 10);
  SetOverlaySpan(&one, 30, 30);
  CHECK(one.length == 1 && one.fade_in + one.fade_out <= 1);
}

void TestSplit() {
  Film film = Empty();
  Shot& shot = film.shots[0];
  Overlay one = NewOverlay(shot, kFps, ReadyOverlays(OverlayKind::LightLeak).first->look, 5, 24);
  SetLookKey(&one.amount_keys, 30, 20);
  SetLookKey(&one.amount_keys, 90, 100);
  const int id = AddOverlay(&shot, one);
  const Shot whole = shot;
  CHECK(!SplitOverlay(&shot, id, 24) && !SplitOverlay(&shot, id, 144) && !SplitOverlay(&shot, 9, 60));
  const int rest = SplitOverlay(&shot, id, 60);
  const int last = SplitOverlay(&shot, rest, 100);
  CHECK(rest == 2 && last == 3 && shot.overlays.size() == 3 && OverlayOf(shot, last)->skip == 76);
  for (double frame = 20; frame < 150; frame += 0.75) CHECK(Same(OverlayLayersAt(shot, frame, kFps, 0), OverlayLayersAt(whole, frame, kFps, 0)));
  // Pulled out again to where it was cut, it is the whole one.
  RemoveOverlay(&shot, rest);
  RemoveOverlay(&shot, last);
  SetOverlaySpan(OverlayOf(&shot, id), 24, 144);
  CHECK(OverlayOf(shot, id)->whole == 0 && Same(OverlayLayersAt(shot, 130, kFps, 0), OverlayLayersAt(whole, 130, kFps, 0)));
}

void TestToTheEnd() {
  Film film = Empty();
  Shot& shot = film.shots[0];
  Overlay& dust = *OverlayOf(&shot, Add(&shot, OverlayKind::Dust, 40, 0));
  const int second = SplitOverlay(&shot, 1, 100);
  (void)dust;
  CHECK(!OverlayOf(shot, 1)->to_end && OverlayOf(shot, second)->to_end && !KeepClipsToTheEnd(&shot));
  shot.length = 300;
  CHECK(KeepClipsToTheEnd(&shot) && OverlayOf(shot, second)->length == 200 && OverlayOf(shot, second)->skip == 60 && !KeepClipsToTheEnd(&shot));
  CHECK(OverlayOf(shot, 1)->length == 60);
  shot.length = 80;
  CHECK(KeepClipsToTheEnd(&shot) && OverlayOf(shot, second)->length == 1);
}

void TestSaved() {
  Film film = Empty();
  const std::string without = FilmToText(film);
  CHECK(without.find("overlays") == std::string::npos);
  Shot& shot = film.shots[0];
  for (int i = 0; i < kOverlayKinds; ++i) {
    Overlay one = NewOverlay(shot, kFps, ReadyOverlays(static_cast<OverlayKind>(i)).first[1].look, 1.5f, i * 10);
    one.ready = ReadyOverlays(static_cast<OverlayKind>(i)).first[1].id;
    one.look.speed = 1.25f;
    one.mirror_x = i % 2 == 0;
    one.amount = 33.3f;
    if (i == 3) SetLookKey(&one.amount_keys, 50, 70, KeyEase::Hold);
    AddOverlay(&shot, one);
  }
  shot.overlays[2].ready = "My \"dust\"";
  shot.overlays[2].ready_own = true;
  SplitOverlay(&shot, 5, 60);
  const std::string text = FilmToText(film);
  Film read;
  std::string error;
  bool newer = true;
  CHECK(FilmFromText(text, &read, &error, nullptr, &newer) && !newer);
  CHECK(FilmToText(read) == text);
  for (int frame = 0; frame < 240; ++frame) {
    CHECK(Same(OverlayLayersAt(read.shots[0], frame, kFps, 0), OverlayLayersAt(shot, frame, kFps, 0)));
  }
  CHECK(OverlayTitle(read.shots[0].overlays[2]) == "My \"dust\"" && OverlayTitle(read.shots[0].overlays[0]) == "From the left");
  read.shots[0].overlays.clear();
  CHECK(FilmToText(read) == without);

  // One of a kind there is not yet is passed over, a value that is none is as the kind begins, and an id is one overlay's.
  const std::string odd =
      R"({"format": "gta6d-film", "version": 1, "shots": [{"id": 1, "length": 100, "overlays": [{"kind": "lava"}, 7,
          {"id": 2, "kind": "ink", "first": -5, "length": 0, "amount": 900, "values": {"size": "big", "drops": 1e30, "soft": 40},
           "colour": [2, "x", 0.5], "speed": -3, "variation": 70000, "whole": 3, "skip": 9,
           "amount_keys": [{"frame": 500, "value": 200}]},
          {"id": 2, "kind": "scope"}]}]})";
  Film strange;
  const std::string format = text.substr(text.find("\"format\""), text.find('\n', text.find("\"format\"")) - text.find("\"format\""));
  std::string fixed = odd;
  fixed.replace(fixed.find("\"format\": \"gta6d-film\","), 23, format);
  CHECK(FilmFromText(fixed, &strange, &error));
  const std::vector<Overlay>& kept = strange.shots.at(0).overlays;
  CHECK(kept.size() == 2 && kept[0].id == 2 && kept[1].id == 1 && strange.shots[0].length == 100);
  const Overlay& ink = kept.at(0);
  CHECK(ink.first == 0 && ink.length == 1 && ink.amount == 100 && ink.whole == 0 && ink.skip == 0 && ink.look.speed == 0);
  CHECK(ink.look.value[1] == StartOverlayLook(OverlayKind::Ink).value[1] && ink.look.value[4] == 9 && ink.look.value[7] == 40);
  CHECK(ink.look.colour[0][0] == 1 && ink.look.colour[0][2] == 0.5f && ink.amount_keys.size() == 1 && ink.amount_keys[0].value == 100);
  CHECK(ink.variation >= 0 && ink.variation < 65536);
}

void TestOwnLooks() {
  std::vector<OwnOverlay> own;
  OwnOverlay mine;
  mine.name = "  Night glow ";
  mine.look = ReadyOverlays(OverlayKind::LightLeak).first[2].look;
  mine.look.value[0] = 12;
  mine.seconds = 2.5f;
  CHECK(KeepOwnOverlay(&own, mine) && own.size() == 1 && own[0].name == "Night glow");
  mine.look.value[0] = 13;
  CHECK(KeepOwnOverlay(&own, mine) && own.size() == 1 && own[0].look.value[0] == 13);
  mine.name = " \t";
  CHECK(!KeepOwnOverlay(&own, mine));
  mine.name = std::string(59, 'a') + "\xC3\xA9";   // no half a letter
  CHECK(KeepOwnOverlay(&own, mine) && own[1].name == std::string(59, 'a'));
  std::vector<OwnOverlay> read;
  const std::string text = OwnOverlaysToText(own);
  CHECK(OwnOverlaysFromText(text, &read) && OwnOverlaysToText(read) == text && read[0].seconds == 2.5f);
  Overlay overlay;
  overlay.look = mine.look;
  overlay.ready = "Night glow";
  overlay.ready_own = true;
  CHECK(OverlayTitle(overlay) == "Night glow" && ReadyLookOf(overlay, read).value[0] == 13);
  CHECK(ReadyLookOf(overlay, {}).value[0] == ReadyOverlays(OverlayKind::LightLeak).first->look.value[0]);
  // A file cut short, or another one, is none; one with a broken entry keeps the rest.
  for (const std::string& broken : {std::string(), text.substr(0, text.size() / 2), std::string("[]"), std::string("{\"format\": \"x\"}")}) {
    std::vector<OwnOverlay> none = own;
    CHECK(!OwnOverlaysFromText(broken, &none) && none.size() == own.size());
  }
  CHECK(OwnOverlaysFromText(R"({"format": "gta6d-overlays", "overlays": [5, {"name": "A"}, {"name": "", "kind": "ink"},
                               {"name": "B", "kind": "ink"}, {"name": "B", "kind": "dust"}]})", &read));
  CHECK(read.size() == 1 && read[0].name == "B" && read[0].look.kind == OverlayKind::Ink);
}

}  // namespace

int main() {
  TestANewOne();
  TestShuffled();
  TestWhatShows();
  TestFourAtOnce();
  TestInkGrowsAsFastAsAsked();
  TestTheLastKeyLeavesItsAmount();
  TestMovedAndPulled();
  TestSplit();
  TestToTheEnd();
  TestSaved();
  TestOwnLooks();
  return test::Finish("overlays_tests");
}
