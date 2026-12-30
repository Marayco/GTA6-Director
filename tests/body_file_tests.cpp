#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "core/body_channels.h"
#include "core/body_file.h"
#include "core/body_track.h"

using namespace gta6d;
namespace fs = std::filesystem;

namespace {

fs::path Fresh(const char* name) {
  const fs::path folder = fs::temp_directory_path() / "gta6d-body-file-tests" / name;
  std::error_code code;
  fs::remove_all(folder, code);
  fs::create_directories(folder, code);
  return folder;
}

std::string ReadBytes(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}

void WriteBytes(const fs::path& path, const std::string& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

uint32_t FileVersion(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  char head[12] = {};
  in.read(head, sizeof(head));
  uint32_t ver = 0;
  std::memcpy(&ver, head + 8, 4);
  return ver;
}

void AboutAxis(float ax, float ay, float az, float degrees, float turn[4]) {
  const float len = std::sqrt(ax * ax + ay * ay + az * az);
  const float half = degrees * 0.00872664626f;
  const float s = std::sin(half) / len;
  turn[0] = ax * s;
  turn[1] = ay * s;
  turn[2] = az * s;
  turn[3] = std::cos(half);
}

// Realistic multi-group human rig (Group 0: body; Group 1+2: hair & cloth) with both moving and quiet bones,
// wide & small places, low-LOD frames, layout change, held spans, and back guns.
BodyFile MakeRichRecording(int samples = 360, size_t body_bones = 90, size_t hair_bones = 40, size_t cloth_bones = 40,
                           bool with_held = true) {
  BodyFile file;
  file.tracks.resize(3);
  const BodyLayout layout_a{{{101, static_cast<uint16_t>(body_bones)},
                             {202, static_cast<uint16_t>(hair_bones)},
                             {303, static_cast<uint16_t>(cloth_bones)}}};
  const BodyLayout layout_b{{{101, static_cast<uint16_t>(body_bones)},
                             {202, static_cast<uint16_t>(hair_bones)},
                             {404, static_cast<uint16_t>(cloth_bones + 8)}}};
  for (size_t ti = 0; ti < file.tracks.size(); ++ti) {
    BodyTrack& track = file.tracks[ti];
    track.model = 0x100000ull + ti;
    track.feet_below = 0.96f;
    BodyWriter writer(&track);
    double t = 0.1 * static_cast<double>(ti);
    for (int i = 0; i < samples; ++i) {
      t += (i == samples / 2) ? 0.75 : (1.0 / 36.0);
      const BodyLayout& lay = (ti == 0 && i >= samples / 2) ? layout_b : layout_a;
      const size_t total = lay.bones();
      std::vector<BodyBone> bones(total);
      for (size_t b = 0; b < total; ++b) {
        BodyBone& bone = bones[b];
        if (b < 24) {
          const float deg = static_cast<float>(30.0 * std::sin(t * (1.5 + 0.1 * static_cast<double>(b)) + static_cast<double>(ti)));
          AboutAxis(0.2f, 1.0f, 0.1f, deg, bone.turn);
          bone.turn_is = BodyIs::Value;
          if (b % 6 == 0) {
            bone.place[0] = static_cast<float>(0.05 * std::sin(t * 2.0 + static_cast<double>(b)));
            bone.place[1] = static_cast<float>(0.02 * std::cos(t * 2.5));
            bone.place_is = BodyIs::Value;
          }
        } else if (b < body_bones) {
          // Mostly quiet structural body bones (typical of real skeletons).
          AboutAxis(0.0f, 1.0f, 0.0f, static_cast<float>(b % 37), bone.turn);
          bone.turn_is = BodyIs::Value;
        } else {
          // Hair & cloth bones with faster secondary motion.
          const float deg = static_cast<float>(12.0 * std::sin(t * 5.0 + static_cast<double>(b) * 0.25));
          AboutAxis(1.0f, 0.3f, 0.0f, deg, bone.turn);
          bone.turn_is = BodyIs::Value;
        }
      }
      BodyBone body;
      AboutAxis(0, 1, 0, static_cast<float>(std::fmod(t * 20.0 + static_cast<double>(ti) * 45.0, 360.0) - 180.0), body.turn);
      body.turn_is = BodyIs::Value;
      body.place[0] = -1200.0f + static_cast<float>(t * 1.8) + static_cast<float>(ti) * 3.0f;
      body.place[1] = 15.2f + 0.04f * static_cast<float>(std::sin(t * 4.0));
      body.place[2] = 420.0f - static_cast<float>(t * 0.6);
      body.place_is = BodyIs::Value;
      CHECK(writer.Add(t, lay, body, bones.data(), bones.size()));
    }
    writer.Finish();
  }
  SayWhoIsSeenToTheEnd(&file.tracks);
  if (with_held) {
    HeldSpan phone;
    phone.thing.model = 0xCAFEBABE1234ull;
    phone.thing.bone = 0x5555u;
    phone.thing.left = true;
    phone.from = 0.5;
    phone.until = 5.0;
    file.tracks[0].held.push_back(phone);

    BackGunSpan rifle;
    rifle.gun.weapon = 0x83BF0278u;
    rifle.gun.bone = 0x60F1u;
    rifle.gun.shown = true;
    rifle.gun.offset[0] = 0.1f;
    rifle.from = 1.0;
    rifle.until = 8.0;
    file.tracks[1].back.push_back(rifle);
  }
  return file;
}

void CheckPosesBitExact(const BodyFile& expected, const BodyFile& actual) {
  CHECK(expected.tracks.size() == actual.tracks.size());
  for (size_t ti = 0; ti < expected.tracks.size() && ti < actual.tracks.size(); ++ti) {
    const BodyTrack& a = expected.tracks[ti];
    const BodyTrack& b = actual.tracks[ti];
    CHECK(a.model == b.model && a.feet_below == b.feet_below);
    CHECK(a.layouts == b.layouts);
    CHECK(a.blocks.size() == b.blocks.size());
    CHECK(a.seen.size() == b.seen.size());
    CHECK(a.leaps.size() == b.leaps.size());
    CHECK(a.falls.size() == b.falls.size());
    CHECK(a.ends == b.ends && a.to_the_end == b.to_the_end && a.lies_down == b.lies_down);
    CHECK(a.held.size() == b.held.size() && a.back.size() == b.back.size());

    // RootsOf must match bit-for-bit.
    const std::vector<BodyRoot> ra = RootsOf(a), rb = RootsOf(b);
    CHECK(ra.size() == rb.size());
    if (ra.size() == rb.size()) {
      CHECK(std::memcmp(ra.data(), rb.data(), ra.size() * sizeof(BodyRoot)) == 0);
    }

    // At, AtKept, BodyAt, and RootAt must all match bit-for-bit.
    BodyReader r_a, r_b, r_kept;
    const double start = a.first() - 0.05;
    const double stop = a.last() + 0.05;
    for (int s = 0; s <= 120; ++s) {
      const double t = start + (stop - start) * static_cast<double>(s) / 120.0;
      BodyPose pa, pb, pk;
      BodyBone ba, bb, root_a, root_b;
      CHECK(r_a.At(a, t, &pa) && r_b.At(b, t, &pb) && r_kept.AtKept(b, t, &pk));
      CHECK(r_a.BodyAt(a, t, &ba) && r_b.BodyAt(b, t, &bb));
      CHECK(r_a.RootAt(a, t, &ba, &root_a) && r_b.RootAt(b, t, &bb, &root_b));
      CHECK(pa.layout == pb.layout && pa.layout == pk.layout);
      CHECK(pa.bones.size() == pb.bones.size() && pa.bones.size() == pk.bones.size());
      CHECK(std::memcmp(&pa.body, &pb.body, sizeof(BodyBone)) == 0);
      CHECK(std::memcmp(&pa.body, &pk.body, sizeof(BodyBone)) == 0);
      CHECK(std::memcmp(&ba, &bb, sizeof(BodyBone)) == 0);
      CHECK(std::memcmp(&root_a, &root_b, sizeof(BodyBone)) == 0);
      CHECK(std::memcmp(pa.bones.data(), pb.bones.data(), pa.bones.size() * sizeof(BodyBone)) == 0);
      CHECK(std::memcmp(pa.bones.data(), pk.bones.data(), pa.bones.size() * sizeof(BodyBone)) == 0);
    }
  }
}

void TestV3RoundTripAndBitExactPlayback() {
  const fs::path folder = Fresh("v3-roundtrip");
  const BodyFile orig = MakeRichRecording();
  std::string id, error;
  CHECK(WriteBodyFile(folder, orig, &id, &error));
  CHECK(IsBodyId(id) && id == BodyIdOf(orig));
  const fs::path path = BodyPathIn(folder, id);
  CHECK(FileVersion(path) == 3);

  // CheckBodyFile validates the on-disk v3 file and recovers the exact same ID.
  const std::string bytes = ReadBytes(path);
  size_t at = 0;
  std::string checked_id;
  CHECK(CheckBodyFile(bytes.size(), [&](void* to, size_t n) {
    if (n > bytes.size() - at) return false;
    std::memcpy(to, bytes.data() + at, n);
    at += n;
    return true;
  }, &checked_id, &error));
  CHECK(checked_id == id);

  BodyFile back;
  CHECK(ReadBodyFile(path, &back, &error));
  CHECK(back.pager != nullptr);
  // Zero chunks decoded on load; block.data stays empty.
  CHECK(back.pager->CacheHits() == 0 && back.pager->CacheMisses() == 0 && back.pager->CacheBytes() == 0);
  for (const BodyTrack& tr : back.tracks) {
    for (const BodyBlock& blk : tr.blocks) CHECK(blk.data.empty());
  }

  // BodyAt and RootsOf are served from resident root summary with ZERO chunk cache misses.
  {
    BodyReader reader;
    BodyBone body, root;
    for (const BodyTrack& tr : back.tracks) {
      CHECK(RootsOf(tr).size() > 100);
      CHECK(reader.BodyAt(tr, (tr.first() + tr.last()) * 0.5, &body));
      CHECK(reader.RootAt(tr, tr.last(), &body, &root));
    }
    CHECK(back.pager->CacheMisses() == 0 && back.pager->CacheBytes() == 0);
  }

  CheckPosesBitExact(orig, back);
  CHECK(back.pager->CacheMisses() > 0 && back.pager->CacheHits() > 0);
  // Re-hashing the loaded v3 file reproduces the exact same content ID.
  CHECK(BodyIdOf(back) == id);
}

void TestV1AndV2BackwardCompatibility() {
  const fs::path folder = Fresh("legacy-compat");
  // Large (> 4 KB) files written explicitly as v1 (no held) and v2 (with held & back guns) must load identically.
  const BodyFile plain = MakeRichRecording(220, 60, 20, 20, false);
  const BodyFile held = MakeRichRecording(220, 60, 20, 20, true);
  std::string id1, id2, error;
  CHECK(WriteBodyFile(folder, plain, BodyFileFormat::LegacyV1V2, {}, &id1, &error));
  CHECK(WriteBodyFile(folder, held, BodyFileFormat::LegacyV1V2, {}, &id2, &error));
  CHECK(FileVersion(BodyPathIn(folder, id1)) == 1);
  CHECK(FileVersion(BodyPathIn(folder, id2)) == 2);

  BodyFile back1, back2;
  CHECK(ReadBodyFile(BodyPathIn(folder, id1), &back1, &error));
  CHECK(ReadBodyFile(BodyPathIn(folder, id2), &back2, &error));
  CHECK(back1.pager == nullptr && back2.pager == nullptr);
  CheckPosesBitExact(plain, back1);
  CheckPosesBitExact(held, back2);
  CHECK(back2.tracks[0].held.size() == 1 && back2.tracks[0].held[0].thing.model == 0xCAFEBABE1234ull);
  CHECK(back2.tracks[1].back.size() == 1 && back2.tracks[1].back[0].gun.weapon == 0x83BF0278u);
}

void TestDemandPagedLruCacheAndConcurrency() {
  const fs::path folder = Fresh("lru-paging");
  const BodyFile orig = MakeRichRecording(420, 110, 40, 40, false);
  std::string id, error;
  CHECK(WriteBodyFile(folder, orig, &id, &error));
  const fs::path path = BodyPathIn(folder, id);

  // Open with a deliberately tight 24 KB LRU cache cap so evictions definitely occur across chunks.
  constexpr size_t kTightCap = 24 * 1024;
  BodyFile paged;
  CHECK(ReadBodyFile(path, &paged, kTightCap, &error));
  CHECK(paged.pager != nullptr && paged.pager->CacheLimit() == kTightCap);
  // Resident RAM (metadata + times + root_data) is much smaller than uncompressed original.
  CHECK(paged.bytes() < orig.bytes() / 4);

  // Scan all tracks and all timestamps twice to exercise misses, evictions, and re-fetching evicted chunks.
  for (int pass = 0; pass < 2; ++pass) {
    for (size_t ti = 0; ti < paged.tracks.size(); ++ti) {
      BodyReader r_orig, r_paged;
      const BodyTrack& tr_orig = orig.tracks[ti];
      const BodyTrack& tr_paged = paged.tracks[ti];
      for (int s = 0; s < 50; ++s) {
        const double t = tr_orig.first() + (tr_orig.last() - tr_orig.first()) * static_cast<double>(s) / 49.0;
        BodyPose po, pp;
        CHECK(r_orig.At(tr_orig, t, &po) && r_paged.AtKept(tr_paged, t, &pp));
        CHECK(po.bones.size() == pp.bones.size() &&
              std::memcmp(po.bones.data(), pp.bones.data(), po.bones.size() * sizeof(BodyBone)) == 0);
      }
    }
  }
  CHECK(paged.pager->CacheEvictions() > 0);
  CHECK(paged.pager->CacheBytes() <= kTightCap || paged.pager->CacheMisses() > 0);

  // Multi-threaded concurrent reads with At and AtKept under active LRU eviction.
  std::atomic<int> failures{0};
  std::vector<std::thread> threads;
  for (int tid = 0; tid < 4; ++tid) {
    threads.emplace_back([&, tid] {
      BodyReader r_orig, r_paged;
      for (int iter = 0; iter < 120; ++iter) {
        const size_t ti = static_cast<size_t>((iter + tid) % static_cast<int>(paged.tracks.size()));
        const BodyTrack& tr_orig = orig.tracks[ti];
        const BodyTrack& tr_paged = paged.tracks[ti];
        const double frac = static_cast<double>((iter * 37 + tid * 19) % 100) / 99.0;
        const double t = tr_orig.first() + (tr_orig.last() - tr_orig.first()) * frac;
        BodyPose po, pp;
        const bool ok = r_orig.At(tr_orig, t, &po) &&
                        ((tid & 1) ? r_paged.AtKept(tr_paged, t, &pp) : r_paged.At(tr_paged, t, &pp));
        if (!ok || po.bones.size() != pp.bones.size() ||
            std::memcmp(po.bones.data(), pp.bones.data(), po.bones.size() * sizeof(BodyBone)) != 0) {
          failures.fetch_add(1, std::memory_order_relaxed);
        }
      }
    });
  }
  for (std::thread& th : threads) th.join();
  CHECK(failures.load() == 0);
}

void TestV3DamageAndCorruptionRejected() {
  const fs::path folder = Fresh("v3-damaged");
  const BodyFile orig = MakeRichRecording(180, 60, 20, 20, true);
  std::string id, error;
  CHECK(WriteBodyFile(folder, orig, &id, &error));
  const fs::path path = BodyPathIn(folder, id);
  const std::string good = ReadBytes(path);
  CHECK(FileVersion(path) == 3);

  BodyFile back;
  // Newer version rejected with upgrade message.
  {
    std::string newer = good;
    newer[8] = static_cast<char>(kBodyFileVersion + 1);
    WriteBytes(path, newer);
    CHECK(!ReadBodyFile(path, &back, &error) && error == "a newer GTA6 Director made it");
  }
  // Truncation rejected.
  {
    WriteBytes(path, good.substr(0, good.size() - 8));
    CHECK(!ReadBodyFile(path, &back, &error) && back.tracks.empty());
  }
  // Byte flips across header, track table, root summary, chunk payloads, directory, and footer all caught.
  for (size_t pos = 0; pos < good.size(); pos += std::max<size_t>(1, good.size() / 97)) {
    std::string bad = good;
    bad[pos] = static_cast<char>(bad[pos] ^ 0x5A);
    WriteBytes(path, bad);
    CHECK(!ReadBodyFile(path, &back, &error) && back.tracks.empty() && !back.pager);
  }
  // Restoring original bytes succeeds again.
  WriteBytes(path, good);
  CHECK(ReadBodyFile(path, &back, &error) && back.tracks.size() == orig.tracks.size());
}

void TestOptionAVsOptionBCompressionAndAccuracy() {
  const fs::path folder = Fresh("option-ab");
  // Realistic 10-second scene: 1 Lead (75 Hz) + 2 near NPCs (36 Hz) + 3 far NPCs (> 20 m: 36 Hz in A, 18 Hz in B).
  // Skeleton: 200 Group 0 body bones + 160 Group 1+ cloth/hair bones = 360 bones each (Size channel already dropped).
  constexpr size_t kBody = 200, kHair = 80, kCloth = 80, kTotal = kBody + kHair + kCloth;
  const BodyLayout full_rig{{{11, static_cast<uint16_t>(kBody)},
                             {22, static_cast<uint16_t>(kHair)},
                             {33, static_cast<uint16_t>(kCloth)}}};

  const auto sample_pose = [&](size_t actor, double t, std::vector<BodyBone>* bones, BodyBone* body) {
    *body = BodyBone{};
    AboutAxis(0, 1, 0, static_cast<float>(std::sin(t * 0.5 + static_cast<double>(actor)) * 60.0), body->turn);
    body->turn_is = BodyIs::Value;
    body->place[0] = static_cast<float>(t * 1.4 + static_cast<double>(actor) * 6.0);
    body->place[1] = 1.0f + 0.03f * static_cast<float>(std::sin(t * 4.5));
    body->place[2] = static_cast<float>(actor) * 5.0f;
    body->place_is = BodyIs::Value;

    bones->assign(kTotal, BodyBone{});
    for (size_t b = 0; b < kTotal; ++b) {
      BodyBone& bone = (*bones)[b];
      if (b < 45) {
        // Actively animated limbs, spine, head, hands.
        const float deg = static_cast<float>(25.0 * std::sin(t * (1.8 + 0.07 * static_cast<double>(b)) + static_cast<double>(actor)));
        AboutAxis(0.3f, 1.0f, 0.2f, deg, bone.turn);
        bone.turn_is = BodyIs::Value;
        if (b < 10) {
          bone.place[0] = static_cast<float>(0.015 * std::sin(t * 2.2 + static_cast<double>(b)));
          bone.place_is = BodyIs::Value;
        }
      } else if (b < kBody) {
        // Static / subtly breathing structural bones (typical of 75% of Group 0).
        const float deg = static_cast<float>((b % 41) + 0.1 * std::sin(t * 1.1 + static_cast<double>(b)));
        AboutAxis(0.0f, 1.0f, 0.0f, deg, bone.turn);
        bone.turn_is = BodyIs::Value;
      } else {
        // Group 1+ secondary cloth & hair bones fluttering continuously.
        const float deg = static_cast<float>(16.0 * std::sin(t * 4.5 + static_cast<double>(b) * 0.35 + static_cast<double>(actor)));
        AboutAxis(1.0f, 0.2f, 0.4f, deg, bone.turn);
        bone.turn_is = BodyIs::Value;
      }
      bone.size_is = BodyIs::Rest;   // Size channel dropped as in body_capture.cpp MeaningNoSize
    }
  };

  BodyFile opt_a, opt_b;
  opt_a.tracks.resize(6);
  opt_b.tracks.resize(6);
  std::vector<BodyBone> bones;
  BodyBone body;

  for (size_t a = 0; a < 6; ++a) {
    const bool is_lead = a == 0;
    const bool is_far_npc = a >= 3;
    const double hz_a = is_lead ? 75.0 : 36.0;
    const double hz_b = is_lead ? 75.0 : (is_far_npc ? 18.0 : 36.0);
    opt_a.tracks[a].model = opt_b.tracks[a].model = 9000 + a;
    opt_a.tracks[a].feet_below = opt_b.tracks[a].feet_below = 0.98f;

    BodyWriter wa(&opt_a.tracks[a], kBodyProfileLossless);
    for (int i = 0; i < static_cast<int>(10.0 * hz_a); ++i) {
      const double t = static_cast<double>(i) / hz_a;
      sample_pose(a, t, &bones, &body);
      wa.Add(t, full_rig, body, bones.data(), bones.size());
    }
    wa.Finish();

    BodyWriter wb(&opt_b.tracks[a], is_lead ? kBodyProfileCompactLead : kBodyProfileCompactNpc);
    for (int i = 0; i < static_cast<int>(10.0 * hz_b); ++i) {
      const double t = static_cast<double>(i) / hz_b;
      sample_pose(a, t, &bones, &body);
      wb.Add(t, full_rig, body, bones.data(), bones.size());
    }
    wb.Finish();
  }
  SayWhoIsSeenToTheEnd(&opt_a.tracks);
  SayWhoIsSeenToTheEnd(&opt_b.tracks);

  std::string id_v2, id_a, id_b, error;
  CHECK(WriteBodyFile(folder, opt_a, BodyFileFormat::LegacyV1V2, {}, &id_v2, &error));
  CHECK(WriteBodyFile(folder, opt_a, BodyFileFormat::V3, {}, &id_a, &error));
  CHECK(WriteBodyFile(folder, opt_b, BodyFileFormat::V3, {}, &id_b, &error));

  const uint64_t bytes_v2 = fs::file_size(BodyPathIn(folder, id_v2));
  const uint64_t bytes_a = fs::file_size(BodyPathIn(folder, id_a));
  const uint64_t bytes_b = fs::file_size(BodyPathIn(folder, id_b));
  const double ratio_a = static_cast<double>(bytes_v2) / static_cast<double>(bytes_a);
  const double ratio_b = static_cast<double>(bytes_v2) / static_cast<double>(bytes_b);
  std::printf("  [ratio] v2=%llu B, Option A v3=%llu B (%.2fx smaller), Option B v3=%llu B (%.2fx smaller)\n",
              static_cast<unsigned long long>(bytes_v2), static_cast<unsigned long long>(bytes_a), ratio_a,
              static_cast<unsigned long long>(bytes_b), ratio_b);

  CHECK(ratio_a >= 2.0);
  CHECK(ratio_b >= 5.0);

  // Option A v3 loads bit-identically to opt_a (100% playback-lossless).
  BodyFile loaded_a, loaded_b;
  CHECK(ReadBodyFile(BodyPathIn(folder, id_a), &loaded_a, &error));
  CHECK(ReadBodyFile(BodyPathIn(folder, id_b), &loaded_b, &error));
  CheckPosesBitExact(opt_a, loaded_a);

  // Option B: Lead keeps all 3 groups with tight accuracy; NPCs keep Group 0 only (Group 1+ -> BodyIs::Live via MatchGroups).
  CHECK(loaded_b.tracks[0].layouts[0].groups.size() == 3);
  for (size_t a = 1; a < 6; ++a) {
    CHECK(loaded_b.tracks[a].layouts[0].groups.size() == 1);
    const std::vector<int> match = MatchGroups(loaded_b.tracks[a].layouts[0], full_rig);
    CHECK(match.size() == 3 && match[0] == 0 && match[1] == -1 && match[2] == -1);
  }

  BodyReader r_a, r_b;
  BodyPose pa, pb;
  float lead_g0_max = 0, lead_g1_max = 0, npc_near_max = 0;
  for (int i = 0; i < 100; ++i) {
    const double t = 0.05 + i * 0.095;
    CHECK(r_a.At(loaded_a.tracks[0], t, &pa) && r_b.At(loaded_b.tracks[0], t, &pb));
    for (size_t b = 0; b < kBody; ++b) lead_g0_max = std::max(lead_g0_max, DegreesApart(pa.bones[b].turn, pb.bones[b].turn));
    for (size_t b = kBody; b < kTotal; ++b) lead_g1_max = std::max(lead_g1_max, DegreesApart(pa.bones[b].turn, pb.bones[b].turn));

    CHECK(r_a.At(loaded_a.tracks[1], t, &pa) && r_b.At(loaded_b.tracks[1], t, &pb));
    for (size_t b = 0; b < kBody; ++b) npc_near_max = std::max(npc_near_max, DegreesApart(pa.bones[b].turn, pb.bones[b].turn));
  }
  CHECK(lead_g0_max < 0.14f);
  CHECK(lead_g1_max < 0.35f);
  CHECK(npc_near_max < 0.45f);
}

void TestPropSkeletonTrackRoundTrip() {
  const fs::path folder = Fresh("prop-skeleton");
  BodyLayout bag_rig;
  bag_rig.groups.push_back({0xBA600186u, 186});

  BodyFile original;
  original.tracks.resize(1);
  BodyTrack& tr = original.tracks[0];
  tr.model = 0xB0AD09C94AAE77B6ull;
  tr.feet_below = kPropTrackFeet;
  CHECK(tr.is_prop());

  BodyWriter writer(&tr, kBodyProfileLossless);
  std::vector<BodyBone> bones(186);
  for (int i = 0; i < 40; ++i) {
    const double t = i * 0.05;
    BodyBone root;
    root.place[0] = -974.0f + static_cast<float>(i) * 0.02f;
    root.place[1] = 9.0f;
    root.place[2] = 1235.0f;
    root.place_is = BodyIs::Value;
    root.turn_is = BodyIs::Rest;
    for (size_t b = 0; b < 186; ++b) {
      bones[b] = BodyBone{};
      if (b < 24) {
        const float a = static_cast<float>(0.15 * std::sin(t * 2.0 + static_cast<double>(b) * 0.2));
        bones[b].turn[0] = std::sin(a * 0.5f);
        bones[b].turn[3] = std::cos(a * 0.5f);
        bones[b].turn_is = BodyIs::Value;
        bones[b].place[0] = 0.04f * std::sin(a);
        bones[b].place[1] = 0.03f * std::cos(a);
        bones[b].place[2] = 0.02f;
        bones[b].place_is = BodyIs::Value;
        bones[b].size[0] = 1.15f;
        bones[b].size[1] = 1.20f;
        bones[b].size[2] = 1.10f;
        bones[b].size_is = BodyIs::Value;
      }
    }
    CHECK(writer.Add(t, bag_rig, root, bones.data(), bones.size()));
  }
  writer.Finish();
  SayWhoIsSeenToTheEnd(&original.tracks);

  std::string id_v2, id_v3, err;
  CHECK(WriteBodyFile(folder, original, BodyFileFormat::LegacyV1V2, {}, &id_v2, &err));
  CHECK(WriteBodyFile(folder, original, BodyFileFormat::V3, {}, &id_v3, &err));

  for (const std::string& id : {id_v2, id_v3}) {
    BodyFile loaded;
    CHECK(ReadBodyFile(BodyPathIn(folder, id), &loaded, &err));
    CHECK(loaded.tracks.size() == 1);
    CHECK(loaded.tracks[0].is_prop());
    CHECK(loaded.tracks[0].model == 0xB0AD09C94AAE77B6ull);
    CheckPosesBitExact(original, loaded);
    BodyReader reader;
    BodyPose pose;
    CHECK(reader.AtKept(loaded.tracks[0], 0.5, &pose));
    CHECK(pose.bones.size() == 186);
    CHECK(pose.bones[0].size_is == BodyIs::Value);
    CHECK(std::fabs(pose.bones[0].size[1] - 1.20f) < 0.02f);
  }
}

}  // namespace

int main() {
  TestV3RoundTripAndBitExactPlayback();
  TestV1AndV2BackwardCompatibility();
  TestDemandPagedLruCacheAndConcurrency();
  TestV3DamageAndCorruptionRejected();
  TestOptionAVsOptionBCompressionAndAccuracy();
  TestPropSkeletonTrackRoundTrip();
  std::error_code code;
  fs::remove_all(fs::temp_directory_path() / "gta6d-body-file-tests", code);
  return test::Finish("body_file_tests");
}
