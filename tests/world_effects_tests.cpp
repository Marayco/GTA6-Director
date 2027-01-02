#include "core/film.h"
#include "core/film_io.h"
#include "core/trim.h"
#include "core/world_effects.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

namespace {

int g_failed = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failed;
  }
}

void CatalogIntegrity() {
  const auto& cat = gta6d::EffectCatalog();
  Check(cat.size() >= 75, "catalog has rich verified preset coverage");
  std::set<std::string> ids;
  int per_cat[gta6d::kEffectCategoryCount] = {};
  for (const gta6d::EffectPreset& p : cat) {
    Check(p.id && p.id[0] != '\0', "preset has non-empty id");
    Check(ids.insert(p.id).second, "preset id is unique");
    Check(p.title && p.title[0] != '\0', "preset has non-empty title");
    Check(p.asset && p.asset[0] != '\0', "preset has asset name");
    if (p.kind == gta6d::EffectKind::PtfxLooped || p.kind == gta6d::EffectKind::PtfxOnce) {
      Check(p.rule && p.rule[0] != '\0', "PTFX preset has exact rule name");
    }
    const int ci = static_cast<int>(p.category);
    Check(ci >= 0 && ci < gta6d::kEffectCategoryCount, "preset category in range");
    ++per_cat[ci];
  }
  for (int i = 0; i < gta6d::kEffectCategoryCount; ++i) {
    Check(per_cat[i] >= 8, "every requested effect category has >= 8 verified presets");
  }
  Check(per_cat[static_cast<int>(gta6d::EffectCategory::Fireworks)] >= 14, "Fireworks category is prominently populated");
  const gta6d::EffectPreset* fw = gta6d::FindEffectPreset("firework_burst_boom");
  Check(fw && fw->kind == gta6d::EffectKind::PtfxOnce && fw->explosion_tag == 21 && fw->firework_audio,
        "resident firework burst uses PtfxOnce + tag 21 audio");
  const gta6d::EffectPreset* show = gta6d::FindEffectPreset("firework_show_launch");
  Check(show && show->kind == gta6d::EffectKind::PtfxLooped && !show->resident,
        "launch firework show uses PtfxLooped + on-demand scr_csc_psp");
}

void PlaceMoveResizeTrimAndBursts() {
  std::vector<gta6d::WorldEffect> list;
  const float pos_a[3] = {10.0f, 2.5f, -4.0f};
  const float pos_b[3] = {20.0f, 3.0f, 8.0f};
  auto a = gta6d::MakeWorldEffect("firework_barrage", 120, pos_a, 60);
  auto b = gta6d::MakeWorldEffect("smoke_grenade", 60, pos_b, 60);
  const int idx_a = gta6d::PlaceEffect(&list, a);
  const int idx_b = gta6d::PlaceEffect(&list, b);
  Check(idx_a == 0 && idx_b == 0 && list.size() == 2, "PlaceEffect keeps list sorted by frame");
  Check(list[0].preset == "smoke_grenade" && list[1].preset == "firework_barrage", "sorted order correct");

  const int smoke_id = list[0].id;
  const int moved = gta6d::MoveEffect(&list, smoke_id, 200);
  Check(moved == 1 && list[1].id == smoke_id && list[1].frame == 200, "MoveEffect re-sorts and preserves id");
  Check(gta6d::ResizeEffect(&list, smoke_id, 180) && list[1].duration == 180, "ResizeEffect updates duration");

  const auto active_150 = gta6d::ActiveEffectsAt(list, 150.0);
  Check(active_150.size() == 1 && list[active_150[0]].preset == "firework_barrage", "ActiveEffectsAt finds spanning barrage");
  const auto active_250 = gta6d::ActiveEffectsAt(list, 250.0);
  Check(active_250.size() == 2, "ActiveEffectsAt finds both overlapping effects");

  int burst_idx = -1;
  Check(gta6d::EffectBurstTriggered(list[0], 119.0, 120.5, 60, &burst_idx) && burst_idx == 0,
        "multi-burst barrage triggers initial burst at start frame");
  Check(!gta6d::EffectBurstTriggered(list[0], 121.0, 122.0, 60, &burst_idx),
        "multi-burst barrage waits between staggered bursts");
  Check(gta6d::EffectBurstTriggered(list[0], 162.0, 165.0, 60, &burst_idx) && burst_idx == 1,
        "multi-burst barrage triggers second burst on cadence");
  Check(!gta6d::EffectBurstTriggered(list[0], 165.0, 120.0, 60, &burst_idx),
        "backward scrub never triggers one-shot burst");

  float rgb0[3] = {}, rgb1[3] = {};
  gta6d::FireworkCycleColor(0, rgb0);
  gta6d::FireworkCycleColor(1, rgb1);
  Check(rgb0[0] != rgb1[0] || rgb0[1] != rgb1[1] || rgb0[2] != rgb1[2], "firework cycle colors vary");

  gta6d::TrimEffects(&list, 150, 300);
  Check(list.size() == 2, "TrimEffects crops overlapping spans");
  Check(list[0].frame == 0 && list[0].duration == 150, "first overlapping span cropped to [0, 150]");
  Check(list[1].frame == 50 && list[1].duration == 100, "second overlapping span cropped to [50, 150]");

  Check(gta6d::RemoveEffect(&list, smoke_id) && list.size() == 1, "RemoveEffect removes by id");
}

void FilmIoRoundTrip() {
  gta6d::Film film = gta6d::GameFilm();
  gta6d::Shot& shot = film.shots[0];
  gta6d::Item actor;
  actor.id = 10;
  actor.kind = gta6d::ItemKind::Actor;
  actor.name = "Lucia";
  shot.items.push_back(actor);

  const float offset[3] = {0.15f, 0.25f, -0.05f};
  auto fx = gta6d::MakeWorldEffect("firework_sparkler", 45, offset, 60);
  fx.duration = 240;
  fx.scale = 1.75f;
  fx.intensity = 1.4f;
  fx.tint = true;
  fx.color[0] = 255;
  fx.color[1] = 80;
  fx.color[2] = 200;
  fx.attach_item = 10;
  fx.attach_bone = gta6d::EffectAttachBone::RightHandOrExhaust;
  fx.audible = false;
  fx.shake = 0.25f;
  gta6d::PlaceEffect(&shot.effects, fx);

  const std::string text = gta6d::FilmToText(film);
  gta6d::Film loaded;
  std::string err;
  Check(gta6d::FilmFromText(text, &loaded, &err), "FilmFromText succeeds with world_effects");
  Check(loaded.shots.size() == 1 && loaded.shots[0].effects.size() == 1, "world_effects roundtripped");
  if (!loaded.shots.empty() && !loaded.shots[0].effects.empty()) {
    const gta6d::WorldEffect& out = loaded.shots[0].effects[0];
    Check(out.preset == "firework_sparkler", "preset preserved");
    Check(out.frame == 45 && out.duration == 240, "frame and duration preserved");
    Check(std::fabs(out.scale - 1.75f) < 1e-3f && std::fabs(out.intensity - 1.4f) < 1e-3f, "scale & intensity preserved");
    Check(out.tint && out.color[0] == 255 && out.color[1] == 80 && out.color[2] == 200, "tint RGB preserved");
    Check(out.attach_item == 10 && out.attach_bone == gta6d::EffectAttachBone::RightHandOrExhaust, "attachment preserved");
    Check(!out.audible && std::fabs(out.shake - 0.25f) < 1e-3f, "audible & shake preserved");
  }
}

}  // namespace

int main() {
  CatalogIntegrity();
  PlaceMoveResizeTrimAndBursts();
  FilmIoRoundTrip();
  if (g_failed == 0) std::printf("world_effects_tests: ok\n");
  return g_failed == 0 ? 0 : 1;
}
