#include "core/overlay_kinds.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <set>
#include <string>

#include "check.h"

// The kinds of overlay: their table, the ready-made looks and the one place where values are clamped. What the
// shader draws from them is seen in the pictures (src/shaders/overlays.hlsli).

using namespace gta6d;

namespace {

bool Same(const OverlayLook& a, const OverlayLook& b) {
  if (a.kind != b.kind || a.blend != b.blend || a.speed != b.speed) return false;
  for (int i = 0; i < kOverlayValues; ++i) {
    if (a.value[i] != b.value[i]) return false;
  }
  return std::memcmp(a.colour, b.colour, sizeof(a.colour)) == 0;
}

// Every kind stands at its own number, and every id and name in it is there once.
void TheTableIsWhole() {
  std::set<std::string> kinds, labels;
  for (int k = 0; k < kOverlayKinds; ++k) {
    const OverlayKindInfo& info = OverlayInfo(static_cast<OverlayKind>(k));
    CHECK(static_cast<int>(info.kind) == k);
    CHECK(kinds.insert(info.id).second && labels.insert(info.label).second);
    CHECK(info.tip && *info.tip && info.seconds >= 0);
    CHECK(info.values > 0 && info.values <= kOverlayValues);
    std::set<std::string> ids, names;
    for (int i = 0; i < info.values; ++i) {
      const OverlayValue& value = info.value[i];
      CHECK(value.id && value.label && value.tip && value.unit);
      CHECK(ids.insert(value.id).second && names.insert(value.label).second);
      CHECK(value.low < value.high && value.start >= value.low && value.start <= value.high);
      CHECK(value.decimals >= 0 && value.decimals <= 3);
    }
    for (int c = 0; c < 2; ++c) {
      for (int i = 0; i < 3; ++i) CHECK(info.colour[c][i] >= 0 && info.colour[c][i] <= 1);
    }
    OverlayKind kind = OverlayKind::Scope;
    CHECK(OverlayKindFromId(info.id, kind) && kind == info.kind);
  }
  OverlayKind kind = OverlayKind::Ink;
  CHECK(!OverlayKindFromId("no-such-kind", kind) && kind == OverlayKind::Ink);
  CHECK(!OverlayKindFromId(nullptr, kind));
  // A number no kind has is read as one that is there.
  CHECK(OverlayInfo(static_cast<OverlayKind>(200)).id != nullptr);
}

void TheWaysToLayItOver() {
  for (int i = 0; i < kOverlayBlends; ++i) {
    const auto blend = static_cast<OverlayBlend>(i);
    OverlayBlend read = OverlayBlend::Add;
    CHECK(OverlayBlendFromId(OverlayBlendId(blend), read) && read == blend);
    CHECK(OverlayBlendLabel(blend)[0] != 0);
  }
  OverlayBlend blend = OverlayBlend::Cover;
  CHECK(!OverlayBlendFromId("burn", blend) && blend == OverlayBlend::Cover);
}

// Each kind has three to six ready-made looks, of its own kind, and none needs to be clamped.
void TheReadyMadeLooks() {
  for (int k = 0; k < kOverlayKinds; ++k) {
    const auto kind = static_cast<OverlayKind>(k);
    const ReadyOverlayList list = ReadyOverlays(kind);
    CHECK(list.count >= 3 && list.count <= 6);
    std::set<std::string> ids, labels;
    for (const ReadyOverlay& ready : list) {
      CHECK(ready.look.kind == kind);
      CHECK(ids.insert(ready.id).second && labels.insert(ready.label).second);
      CHECK(ready.seconds >= 0);
      OverlayLook look = ready.look;
      ClampOverlayLook(look);
      CHECK(Same(look, ready.look));
    }
  }
}

void ANewOneStartsAsItsTableSays() {
  for (int k = 0; k < kOverlayKinds; ++k) {
    const auto kind = static_cast<OverlayKind>(k);
    const OverlayKindInfo& info = OverlayInfo(kind);
    const OverlayLook look = StartOverlayLook(kind);
    CHECK(look.kind == kind && look.blend == info.blend && look.speed == 1.0f);
    for (int i = 0; i < kOverlayValues; ++i) CHECK(look.value[i] == (i < info.values ? info.value[i].start : 0.0f));
    OverlayLook clamped = look;
    ClampOverlayLook(clamped);
    CHECK(Same(clamped, look));
  }
}

// What a file holds may be anything: it comes out between the ends, and what is no number starts over.
void NothingGetsPastItsEnds() {
  const float nan = std::numeric_limits<float>::quiet_NaN(), endless = std::numeric_limits<float>::infinity();
  for (int k = 0; k < kOverlayKinds; ++k) {
    const auto kind = static_cast<OverlayKind>(k);
    const OverlayKindInfo& info = OverlayInfo(kind);
    for (const float wild : {-1.0e9f, 1.0e9f, nan, endless, -endless, 33.4f}) {
      OverlayLook look = StartOverlayLook(kind);
      for (float& value : look.value) value = wild;
      for (auto& colour : look.colour) {
        for (float& part : colour) part = wild;
      }
      look.speed = wild;
      look.blend = static_cast<OverlayBlend>(9);
      ClampOverlayLook(look);
      CHECK(look.blend == info.blend);
      CHECK(look.speed >= kOverlaySpeedLow && look.speed <= kOverlaySpeedHigh);
      for (int i = 0; i < kOverlayValues; ++i) {
        if (i >= info.values) {
          CHECK(look.value[i] == 0.0f);
          continue;
        }
        const OverlayValue& value = info.value[i];
        CHECK(look.value[i] >= value.low && look.value[i] <= value.high);
        if (value.decimals == 0) CHECK(look.value[i] == std::round(look.value[i]));
        if (!std::isfinite(wild)) CHECK(look.value[i] == value.start);
      }
      for (const auto& colour : look.colour) {
        for (const float part : colour) CHECK(part >= 0 && part <= 1);
      }
    }
  }
  OverlayLook look = StartOverlayLook(OverlayKind::Dust);
  look.kind = static_cast<OverlayKind>(77);
  ClampOverlayLook(look);
  CHECK(static_cast<int>(look.kind) < kOverlayKinds);
}

}  // namespace

int main() {
  TheTableIsWhole();
  TheWaysToLayItOver();
  TheReadyMadeLooks();
  ANewOneStartsAsItsTableSays();
  NothingGetsPastItsEnds();
  return test::Finish("overlay_kinds_tests");
}
