#include "core/vegetation_track.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/film_io.h"
#include "core/trim.h"

namespace {

int g_failed = 0;
int g_checked = 0;

void Check(bool ok, const char* what) {
  ++g_checked;
  if (!ok) {
    ++g_failed;
    std::fprintf(stderr, "FAIL: %s\n", what);
  }
}

bool Near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

void MakeIdentJoint(float m[12]) {
  std::memset(m, 0, 12 * sizeof(float));
  m[0] = m[5] = m[10] = 1.0f;
}

void MakeYawJoint(float m[12], float yaw_rad, float tx = 0.0f, float ty = 0.0f, float tz = 0.0f) {
  std::memset(m, 0, 12 * sizeof(float));
  const float c = std::cos(yaw_rad);
  const float s = std::sin(yaw_rad);
  m[0] = c;
  m[1] = -s;
  m[2] = 0.0f;
  m[3] = tx;
  m[4] = s;
  m[5] = c;
  m[6] = 0.0f;
  m[7] = ty;
  m[8] = 0.0f;
  m[9] = 0.0f;
  m[10] = 1.0f;
  m[11] = tz;
}

}  // namespace

int main() {
  using namespace gta6d;

  // 1. Decompose / Compose roundtrip + rest detection + broken detection.
  {
    float m[12];
    MakeIdentJoint(m);
    VegBranchDelta d;
    bool rest = false;
    Check(DecomposeVegJoint(m, 0, &d, &rest), "identity decomposes");
    Check(rest, "identity detected as rest");
    Check(!d.broken, "identity not broken");

    MakeYawJoint(m, 0.5f, 0.12f, -0.08f, 0.03f);
    Check(DecomposeVegJoint(m, 3, &d, &rest), "yaw joint decomposes");
    Check(!rest, "yaw joint is non-rest");
    Check(d.bone == 3, "bone index preserved");
    Check(Near(d.shift[0], 0.12f) && Near(d.shift[1], -0.08f) && Near(d.shift[2], 0.03f), "shift preserved");
    float back[12];
    ComposeVegJoint(d, back);
    for (int i = 0; i < 12; ++i) Check(Near(m[i], back[i], 1e-4f), "compose matches original 3x4");

    std::memset(m, 0, sizeof m);
    Check(DecomposeVegJoint(m, 5, &d, &rest), "zeroed joint decomposes as broken");
    Check(d.broken && !rest, "zeroed joint marked broken");
    ComposeVegJoint(d, back);
    bool all_zero = true;
    for (float v : back) all_zero = all_zero && (v == 0.0f);
    Check(all_zero, "broken joint composes to zeros");
  }

  // 2. Selective recording: untouched plants are omitted; bent/damaged plants are recorded sparsely.
  {
    VegetationLog log;
    float rest_joints[4 * 12];
    for (int i = 0; i < 4; ++i) MakeIdentJoint(rest_joints + i * 12);

    VegLiveFrame untouched;
    untouched.id = 0x1111ull;
    untouched.model = 0xC5D4AFDB7A8C21F8ull;
    untouched.at[0] = 10.0f;
    untouched.at[1] = 2.0f;
    untouched.at[2] = 20.0f;
    untouched.joint_count = 4;
    untouched.joints_3x4 = rest_joints;

    for (int i = 0; i < 10; ++i) log.Look(i * 0.1, untouched);
    Check(log.Kept().empty(), "untouched plant is not emitted");

    VegLiveFrame bush;
    bush.id = 0;
    bush.model = 0xA2D37677C80FDCFEull;
    bush.at[0] = -1746.5f;
    bush.at[1] = 0.05f;
    bush.at[2] = 4348.6f;
    bush.joint_count = 4;
    bush.joints_3x4 = rest_joints;
    log.Look(0.5, bush);  // baseline at rest

    float bent_joints[4 * 12];
    for (int i = 0; i < 4; ++i) MakeIdentJoint(bent_joints + i * 12);
    MakeYawJoint(bent_joints + 2 * 12, 0.6f, 0.15f, 0.0f, 0.0f);
    bush.joints_3x4 = bent_joints;
    log.Look(1.0, bush);

    // Break branch 1 + object broken at t=1.5
    std::memset(bent_joints + 1 * 12, 0, 12 * sizeof(float));
    bush.broken = true;
    log.Look(1.5, bush);

    // Settle remaining intact branch back to rest at t=2.0 (branch 1 stays broken)
    MakeIdentJoint(bent_joints + 2 * 12);
    log.Look(2.0, bush);

    const std::vector<RecordedVegetation> kept = log.Kept();
    Check(kept.size() == 1, "only interacted plant kept");
    Check(kept[0].model == 0xA2D37677C80FDCFEull, "model preserved");
    Check(Near(kept[0].at[0], -1746.5f) && Near(kept[0].at[2], 4348.6f), "world position stored separately");
    Check(kept[0].damage.size() == 1, "single damage transition event");
    Check(kept[0].damage[0].broken && kept[0].damage[0].broken_mask == (1ull << 1), "damage flag and branch mask recorded");
    Check(kept[0].keys.size() >= 3, "anchor rest key + bent + broken keys recorded");
    Check(kept[0].keys[0].branches.empty(), "leading rest anchor is sparse empty");
  }

  // 3. Interpolation (SLERP/LERP) & backward/forward seek damage planning.
  {
    WorldVegetation veg;
    veg.id = 0xABCDEF0123456789ull;
    veg.model = 0xC5D4AFDB7A8C21F8ull;
    veg.at[0] = 5.0f;
    veg.at[1] = 1.0f;
    veg.at[2] = -3.0f;
    veg.joints = 6;
    veg.damage.push_back({60, true, (1ull << 3)});

    VegBranchKey k0;
    k0.frame = 0;
    VegBranchKey k1;
    k1.frame = 30;
    VegBranchDelta b2;
    b2.bone = 2;
    float m[12];
    MakeYawJoint(m, 0.8f, 0.20f, 0.0f, 0.0f);
    DecomposeVegJoint(m, 2, &b2);
    k1.branches.push_back(b2);

    VegBranchKey k2;
    k2.frame = 60;
    VegBranchDelta b3;
    b3.bone = 3;
    b3.broken = true;
    k2.branches.push_back(b2);
    k2.branches.push_back(b3);

    veg.keys = {k0, k1, k2};

    const VegPoseNow mid = VegetationAt(veg, 15.0);
    Check(mid.active && !mid.broken && mid.broken_mask == 0, "mid-bend active and intact");
    Check(mid.branches.size() == 1 && mid.branches[0].bone == 2, "only moving branch interpolated");
    Check(Near(mid.branches[0].shift[0], 0.10f, 1e-3f), "shift linearly interpolated at midpoint");
    // Midpoint rotation of 0.8 rad around Z is 0.4 rad -> qz = sin(0.2)
    Check(Near(std::fabs(mid.branches[0].turn[2]), std::sin(0.2f), 2e-3f), "quaternion SLERPed to half angle");

    const VegPoseNow damaged = VegetationAt(veg, 70.0);
    Check(damaged.broken && damaged.broken_mask == (1ull << 3), "damaged state active after frame 60");

    // Seek forward from intact -> damaged: ApplyDamage
    Check(PlanVegetationDamage(false, 0, damaged.broken, damaged.broken_mask) == VegDamageAction::ApplyDamage,
          "forward seek plans ApplyDamage");
    // Already matching: Hold
    Check(PlanVegetationDamage(true, (1ull << 3), damaged.broken, damaged.broken_mask) == VegDamageAction::Hold,
          "matching state plans Hold");
    // Seek backward from damaged -> intact: RestoreIntact
    Check(PlanVegetationDamage(true, (1ull << 3), mid.broken, mid.broken_mask) == VegDamageAction::RestoreIntact,
          "backward seek plans RestoreIntact");
    // Partial rewind (2 branches broken -> 1 branch broken): RestoreIntact first
    Check(PlanVegetationDamage(true, (1ull << 3) | (1ull << 4), true, (1ull << 3)) == VegDamageAction::RestoreIntact,
          "partial damage rewind plans RestoreIntact");
  }

  // 4. Film JSON roundtrip, backward compatibility, and TrimVegetation.
  {
    Film film = GameFilm();
    WorldVegetation veg;
    veg.id = 0x123456789ABCDEF0ull;
    veg.model = 0xA2D37677C80FDCFEull;
    veg.at[0] = -100.25f;
    veg.at[1] = 3.5f;
    veg.at[2] = 420.75f;
    veg.joints = 17;
    veg.damage.push_back({40, true, (1ull << 2)});
    VegBranchDelta d;
    d.bone = 4;
    float m[12];
    MakeYawJoint(m, 0.5f, 0.1f, 0.0f, -0.05f);
    DecomposeVegJoint(m, 4, &d);
    veg.keys.push_back({10, {}});
    veg.keys.push_back({30, {d}});
    veg.keys.push_back({50, {d}});
    film.shots[0].vegetation.push_back(veg);

    const std::string json = FilmToText(film);
    Check(json.find("\"world_vegetation\"") != std::string::npos, "JSON writes world_vegetation");

    Film loaded;
    std::string err;
    Check(FilmFromText(json, &loaded, &err), "JSON reads back cleanly");
    Check(SameFilm(film, loaded), "roundtrip SameFilm matches");
    Check(loaded.shots[0].vegetation.size() == 1, "one vegetation entry loaded");
    Check(loaded.shots[0].vegetation[0].id == veg.id && loaded.shots[0].vegetation[0].model == veg.model,
          "64-bit id and model survive JSON roundtrip");

    // Trim [20, 45): should carry interpolated branch pose at frame 20 and damage at frame 40 -> 20.
    TrimVegetation(&loaded.shots[0], 20, 45);
    Check(loaded.shots[0].vegetation.size() == 1, "trimmed vegetation retained");
    Check(loaded.shots[0].vegetation[0].damage.size() == 1 && loaded.shots[0].vegetation[0].damage[0].frame == 20,
          "damage event shifted by trim start");
    Check(!loaded.shots[0].vegetation[0].keys.empty() && loaded.shots[0].vegetation[0].keys[0].frame == 0,
          "boundary interpolated key created at trim start");

    // Legacy film with no world_vegetation loads fine with empty vegetation.
    Film legacy = GameFilm();
    const std::string legacy_json = FilmToText(legacy);
    Check(legacy_json.find("\"world_vegetation\"") == std::string::npos, "empty vegetation omitted from JSON");
    Film legacy_loaded;
    Check(FilmFromText(legacy_json, &legacy_loaded, &err) && legacy_loaded.shots[0].vegetation.empty(),
          "legacy JSON loads cleanly");
  }

  // 5. Retroactive buffer PruneBefore preserves active damage & recent poses.
  {
    VegetationLog log;
    float j[2 * 12];
    MakeIdentJoint(j);
    MakeYawJoint(j + 12, 0.7f, 0.1f, 0.0f, 0.0f);
    VegLiveFrame f;
    f.model = 0x1234ull;
    f.at[0] = 1.0f;
    f.joint_count = 2;
    f.joints_3x4 = j;
    log.Look(1.0, f);
    f.broken = true;
    std::memset(j + 12, 0, 12 * sizeof(float));
    log.Look(2.0, f);
    log.PruneBefore(5.0);
    const auto kept = log.Kept();
    Check(kept.size() == 1 && kept[0].damage.size() == 1 && Near(static_cast<float>(kept[0].damage[0].seconds), 5.0f),
          "PruneBefore carries active damage at cutoff");
  }

  std::printf("vegetation_track_tests: %d checks, %d failed\n", g_checked, g_failed);
  return g_failed ? 1 : 0;
}
