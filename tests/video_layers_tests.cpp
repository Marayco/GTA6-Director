// What a video's layers are made of between the two times through its film (core/video_layers.h): their names, the depth
// and the picture round those cut out kept and put together again, the light of the plate, and the file of a frame.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "check.h"
#include "core/layers.h"
#include "core/render_samples.h"
#include "core/still_settings.h"
#include "core/video_layers.h"

#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) <= (eps))
#define CHECK_EQ(a, b) CHECK((a) == std::string(b))

using namespace gta6d;

namespace {

const DepthRange kGames{0.15f, 10000.0f, 1};
constexpr uint32_t kW = 384, kH = 216, kDepthW = 256, kDepthH = 144;

// Someone 6 m before a camera that looks along -z from the origin, in front of a wall 20 m away with a post in it that
// stands nearer in one reading than in the other (a leaf). At any size.
struct Box {
  float left, top, right, bottom;   // of the picture, 0 to 1
};
constexpr Box kSomeone{0.40f, 0.30f, 0.52f, 0.90f}, kLeaf{0.80f, 0.10f, 0.84f, 0.30f};
bool In(const Box& box, float x, float y) { return x >= box.left && x < box.right && y >= box.top && y < box.bottom; }

DepthFrame Depth(bool someone) {
  std::vector<float> raw(static_cast<size_t>(kDepthW) * kDepthH);
  for (uint32_t y = 0; y < kDepthH; ++y) {
    for (uint32_t x = 0; x < kDepthW; ++x) {
      const float u = (x + 0.5f) / kDepthW, v = (y + 0.5f) / kDepthH;
      const float metres = someone && In(kSomeone, u, v) ? 6.0f : someone && In(kLeaf, u, v) ? 18.0f : 20.0f;
      raw[static_cast<size_t>(y) * kDepthW + x] = static_cast<float>((1 / metres - 1 / kGames.far_plane) / (1 / kGames.near_plane - 1 / kGames.far_plane));
    }
  }
  DepthFrame out;
  CHECK(PackDepth(raw, kDepthW, kDepthH, kGames, &out));
  return out;
}

CutView TheView() {
  CutView view;
  view.fov = 45;
  // Their middle, 6 m ahead: across and up of it by where the box is in the picture.
  const float tall = std::tan(22.5f * 3.14159265f / 180.0f), wide = tall * 16 / 9;
  CutPlace place;
  place.at[0] = ((kSomeone.left + kSomeone.right) - 1) * wide * 6;
  place.at[1] = (1 - (kSomeone.top + kSomeone.bottom)) * tall * 6;
  place.at[2] = -6;
  place.reach = kPersonReach;
  view.places.push_back(place);
  return view;
}

// A street with a slope of light across it, `gain` times as light; the person in front of it is red.
Picture16 Picture(bool someone, float gain) {
  Picture16 out;
  out.width = kW;
  out.height = kH;
  out.rgb.resize(static_cast<size_t>(kW) * kH * 3);
  for (uint32_t y = 0; y < kH; ++y) {
    for (uint32_t x = 0; x < kW; ++x) {
      uint16_t* p = &out.rgb[(static_cast<size_t>(y) * kW + x) * 3];
      const float light = (0.05f + 0.4f * x / kW + 0.1f * y / kH) * gain;
      for (int c = 0; c < 3; ++c) p[c] = Coded16(light * (1 - 0.2f * c));
      if (someone && In(kSomeone, (x + 0.5f) / kW, (y + 0.5f) / kH)) {
        p[0] = Coded16(0.5f);
        p[1] = p[2] = Coded16(0.05f);
      }
    }
  }
  return out;
}

void TheirNames() {
  const auto path = [](const char* video, Layer layer) { return TrackPath(video, LayerFileWord(layer), KindOf(layer)); };
  CHECK_EQ(path("C:\\x\\Shot.mp4", Layer::Matte), "C:\\x\\Shot - matte.mp4");
  CHECK_EQ(path("C:\\x\\Shot.mp4", Layer::Clean), "C:\\x\\Shot - clean plate.mp4");
  CHECK_EQ(path("C:\\x\\Shot.MP4", Layer::Green), "C:\\x\\Shot - green screen.MP4");
  CHECK_EQ(path("C:\\x\\Shot.mp4", Layer::Depth), "C:\\x\\Shot - depth");   // 16 bits: always pictures
  CHECK_EQ(path("C:\\x\\Shot.MP4", Layer::Depth), "C:\\x\\Shot - depth");
  CHECK_EQ(path("C:\\x\\Shot 1.5", Layer::Depth), "C:\\x\\Shot 1.5 - depth");
  CHECK_EQ(path("C:\\x\\Shot 1.5", Layer::Matte), "C:\\x\\Shot 1.5 - matte");
  CHECK_EQ(TrackPath("C:\\x\\Shot.mp4", "vignette", TrackKind::Cut), "C:\\x\\Shot - vignette");   // no MP4 has what it covers
  CHECK_EQ(TrackPath("C:\\x\\Shot.mp4", "dust", TrackKind::Picture), "C:\\x\\Shot - dust.mp4");
  // All of them in one folder, which has the video's name.
  CHECK_EQ(InItsFolder("C:\\x\\Shot.mp4"), "C:\\x\\Shot\\Shot.mp4");
  CHECK_EQ(InItsFolder("C:/x/Night v1.2.MP4"), "C:/x/Night v1.2\\Night v1.2.MP4");
  CHECK_EQ(InItsFolder("C:\\x\\Shot 1.5"), "C:\\x\\Shot 1.5\\Shot 1.5");
  CHECK_EQ(InItsFolder("C:\\x\\Shot\\"), "C:\\x\\Shot\\Shot");
  CHECK_EQ(InItsFolder("Shot.mp4"), "Shot\\Shot.mp4");
  CHECK_EQ(KeptLayersFolder("C:\\x\\Shot.mp4"), "C:\\x\\Shot (for its layers)");
  CHECK_EQ(KeptLayersFolder("C:\\x\\Shot"), "C:\\x\\Shot (for its layers)");
  // What lies in its folder is its own, or the person's.
  for (const char* own : {"Miami.mp4", "miami.MP4", "Miami", "Miami 000012.png", "Miami - depth", "Miami - matte.mp4", "Miami - green screen",
                          "Miami - open in After Effects.jsx", "timing.json", "Miami.wav", "frame.wav", "frame 000001.png", "frame 100000.png"}) {
    CHECK(MadeWith("Miami", own));
  }
  for (const char* theirs : {"Miami.aep", "Miami footage", "Miami final.mp4", "Miami - final.mp4", "Miami 2.mp4", "Miami 20261225.mp4",
                             "Miami 20261225", "Miami.png", "Miami - matte.png", "frames.png", "song.wav", "Auto-Save", ""}) {
    CHECK(!MadeWith("Miami", theirs));
  }
  // A long name, which is in the path twice or three times, costs a file its name before it costs the file.
  const std::string deep = "C:\\" + std::string(200, 'a');
  CHECK_EQ(FramesName("C:\\x\\Shot", "Shot"), "Shot");
  CHECK_EQ(FramesName(deep, std::string(41, 'b')), std::string(41, 'b'));   // 203 + 1 + 41 + 11 = 256
  CHECK_EQ(FramesName(deep, std::string(45, 'b')), "frame");                  // and 260
  CHECK_EQ(FramesSound("C:\\x\\Shot", "Shot"), "Shot.wav");
  CHECK_EQ(FramesSound(deep, std::string(45, 'b')), "frame.wav");
  CHECK(FitsWindows(std::string(259, 'a')) && !FitsWindows(std::string(260, 'a')));
  std::string wide;   // counted in Windows' letters, not in bytes
  for (int i = 0; i < 200; ++i) wide += "\xC3\xBC";
  CHECK(FitsWindows(wide));
}

// Names of any alphabet and with quotes in them are text in the script, never a part of it; and nothing makes no script.
void TheScriptBesideThem() {
  const std::vector<TrackFile> files = {{"video", "K\xC3\xBCste \"1\".mp4", false}, {"depth", "K\xC3\xBCste \"1\" - depth/K\xC3\xBCste \"1\" - depth 000001.png", true}};
  const std::string script = LayersScript("K\xC3\xBCste \"1\"", 1920, 1080, 24, 60, files);
  CHECK(script.find("name = \"K\\u00FCste \\u00221\\u0022\", width = 1920, height = 1080, fps = 24, frames = 60;") != std::string::npos);
  CHECK(script.find("[\"depth\", \"K\\u00FCste \\u00221\\u0022 - depth/K\\u00FCste \\u00221\\u0022 - depth 000001.png\", true, \"\"]") != std::string::npos);
  CHECK(std::all_of(script.begin(), script.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; }));
  // One that is laid over the others in a way of its own says so.
  const std::string laid = LayersScript("a", 1920, 1080, 24, 60, {{"overlay 1 Low sun (Screen)", "a.mp4", false, "SCREEN"}});
  CHECK(laid.find("[\"overlay 1 Low sun (Screen)\", \"a.mp4\", false, \"SCREEN\"]") != std::string::npos && laid.find("BlendingMode[files[i][3]]") != std::string::npos);
  CHECK(LayersScript("a", 0, 1080, 24, 60, files).empty() && LayersScript("a", 1920, 1080, 24, 0, files).empty() && LayersScript("a", 1920, 1080, 24, 60, {}).empty());
}

// However many frames there are, the depth of eight is read, from the first on and evenly, and what they are of lies where
// the picture has it: every second one of a picture's places alone is a fifth of a pixel off.
void WhoseDepthIsRead() {
  for (int samples = 1; samples <= 64; ++samples) {
    int read = 0, last = -1, widest = 0;
    for (int i = 0; i < samples; ++i) {
      if (!ReadsDepthOf(i, samples)) continue;
      if (last >= 0) widest = std::max(widest, i - last);
      last = i;
      ++read;
    }
    CHECK(read == std::min(samples, kLeastLayerSamples));
    CHECK(ReadsDepthOf(0, samples));
    CHECK(widest <= std::max(1, 2 * samples / kLeastLayerSamples));
  }
  for (const int samples : {8, 16, 24, 32}) {
    double all[3] = {}, read[3] = {};
    for (int i = 0; i < samples; ++i) {
      float across = 0, down = 0;
      SampleOffset(i, &across, &down);
      const double one[3] = {across, down, (i + 0.5) / samples};
      for (int c = 0; c < 3; ++c) {
        all[c] += one[c] / samples;
        if (ReadsDepthOf(i, samples)) read[c] += one[c] / kLeastLayerSamples;
      }
    }
    CHECK(std::fabs(all[0] - read[0]) < 0.1 && std::fabs(all[1] - read[1]) < 0.1 && std::fabs(all[2] - read[2]) < 0.01);
  }
  CHECK(!ReadsDepthOf(-1, 8) && !ReadsDepthOf(8, 8) && !ReadsDepthOf(16, 16));
}

// Kept only by them, the depth cuts out the very same.
void TheDepthByThem() {
  const DepthFrame with = Depth(true), without = Depth(false);
  const CutView view = TheView();
  NearDepth kept;
  CHECK(KeepNear(with, view, &kept));
  CHECK(!kept.near_weight.empty() && kept.near_weight.size() < with.near_weight.size() / 4);
  DepthFrame again;
  CHECK(SpreadNear(kept, &again));
  std::vector<uint8_t> first, second, all;
  CHECK(CutOut(with, without, &first, &view) && CutOut(again, without, &second, &view) && first == second);
  CHECK(CutOut(with, without, &all) && std::count(all.begin(), all.end(), uint8_t{255}) > std::count(first.begin(), first.end(), uint8_t{255}));
  CHECK(std::count(first.begin(), first.end(), uint8_t{255}) > 1500);
  // Nobody there: nothing is kept, and that is nothing again.
  CutView nobody = view;
  nobody.places.clear();
  CHECK(KeepNear(with, nobody, &kept) && kept.near_weight.empty() && SpreadNear(kept, &again));
  CHECK(std::count(again.near_weight.begin(), again.near_weight.end(), uint16_t{0}) == static_cast<ptrdiff_t>(again.near_weight.size()));
  // What does not fit together is refused.
  CHECK(!KeepNear(DepthFrame{}, view, &kept) && !SpreadNear(NearDepth{}, &again));
  CHECK(KeepNear(with, view, &kept));
  kept.near_weight.pop_back();
  CHECK(!SpreadNear(kept, &again));
  CHECK(KeepNear(with, view, &kept));
  kept.where.back().first = kDepthW * kDepthH;
  CHECK(!SpreadNear(kept, &again));
}

std::vector<uint8_t> MaskOf(int beyond) {
  NearDepth kept;
  CHECK(KeepNear(Depth(true), TheView(), &kept));
  std::vector<uint8_t> mask;
  NearMask({kept}, kW, kH, beyond, &mask);
  return mask;
}

// The green screen of the picture kept only round them is the green screen of all of it.
void ThePictureByThem() {
  const std::vector<uint8_t> tight = MaskOf(0), mask = MaskOf(6);
  size_t someone = 0, missed = 0;
  for (uint32_t y = 0; y < kH; ++y) {
    for (uint32_t x = 0; x < kW; ++x) {
      const size_t i = static_cast<size_t>(y) * kW + x;
      if (In(kSomeone, (x + 0.5f) / kW, (y + 0.5f) / kH)) ++someone, missed += tight[i] ? 0 : 1;
      if (tight[i]) CHECK(mask[i]);
    }
  }
  CHECK(someone > 5000 && missed == 0);
  CHECK(std::count(mask.begin(), mask.end(), uint8_t{1}) < static_cast<ptrdiff_t>(mask.size() / 3));

  const Picture16 picture = Picture(true, 1), clean = Picture(false, 1);
  NearPicture kept;
  CHECK(KeepNear(picture, mask, &kept) && kept.rgb.size() < picture.rgb.size() / 3);
  Picture16 whole = clean;
  CHECK(LayOver(kept, &whole) && whole.rgb == picture.rgb);   // the street is the same in the two
  CoverMean mean;
  std::vector<uint8_t> covers;
  const CutView view = TheView();
  CHECK(CutOut(Depth(true), Depth(false), &covers, &view) && mean.Add(covers, kDepthW, kDepthH, kW, kH));
  Plane matte;
  CHECK(mean.Mean(&matte));
  Picture16 one, two;
  CHECK(OffThePlate(whole, clean, matte, &one) && OffThePlate(picture, clean, matte, &two) && one.rgb == two.rgb);

  Picture16 smaller;
  smaller.width = kW / 2;
  smaller.height = kH / 2;
  smaller.rgb.resize(static_cast<size_t>(kW / 2) * (kH / 2) * 3);
  CHECK(!LayOver(kept, &smaller) && !KeepNear(smaller, mask, &kept));
}

// The plate is made as light as the video is there, whoever stands in it.
void TheLightOfThePlate() {
  const std::vector<uint8_t> mask = MaskOf(6);
  for (const float gain : {0.8f, 1.0f, 1.15f}) {
    const Picture16 picture = Picture(true, gain);
    Picture16 clean = Picture(false, 1);
    LightField with, without;
    LightOf(picture, &mask, &with);
    LightOf(clean, &mask, &without);
    CHECK(with.light.size() == static_cast<size_t>(LightField::kAcross) * LightField::kDown);
    const auto left_out = std::count_if(with.light.begin(), with.light.end(), [](float light) { return light < 0; });
    CHECK(left_out > 20 && left_out < static_cast<ptrdiff_t>(with.light.size() / 2));
    CHECK_NEAR(PlateGain(with, without), gain, 0.003f);
    Lighten(PlateGain(with, without), &clean);
    const Picture16 wanted = Picture(false, gain);
    int worst = 0;
    for (size_t i = 0; i < clean.rgb.size(); ++i) worst = std::max(worst, std::abs(static_cast<int>(clean.rgb[i]) - wanted.rgb[i]));
    CHECK(worst < 200);   // less than one step of 8 bits
    // Without a mask, for a plate alone, the many fields of the street still say it.
    LightOf(picture, nullptr, &with);
    LightOf(Picture(false, 1), nullptr, &without);
    CHECK_NEAR(PlateGain(with, without), gain, 0.02f);
  }
  // Somebody close to the camera, over most of the picture, whose every field says something else: the street still says it.
  for (const float gain : {0.85f, 1.2f}) {
    LightField with, without;
    LightOf(Picture(false, gain), nullptr, &with);
    LightOf(Picture(false, 1), nullptr, &without);
    for (size_t i = 0; i < with.light.size() * 3 / 4; ++i) with.light[i] = without.light[i] * (0.02f + 0.004f * static_cast<float>(i % 97));
    CHECK_NEAR(PlateGain(with, without), gain, 0.02f);
    for (size_t i = 0; i < with.light.size(); ++i) with.light[i] = without.light[i] * (0.1f + 0.01f * static_cast<float>(i % 700));
    CHECK(PlateGain(with, without) == 1);   // over all of it: nothing says it
  }
  LightField none;
  CHECK(PlateGain(none, none) == 1);
  Picture16 tiny;
  LightOf(tiny, nullptr, &none);
  CHECK(PlateGain(none, none) == 1);
}

void TheFileOfAFrame() {
  const std::filesystem::path folder = std::filesystem::temp_directory_path() / "gta6d video layers tests";
  std::error_code ignored;
  std::filesystem::create_directories(folder, ignored);
  const std::string file = (folder / "000001.kept").u8string();
  const std::vector<uint8_t> mask = MaskOf(6);
  KeptFrame frame;
  for (int i = 0; i < 2; ++i) {
    KeptSample sample;
    sample.view = TheView();
    sample.view.pose.yaw = 0.25f * i;
    CHECK(KeepNear(Depth(true), TheView(), &sample.depth));
    frame.samples.push_back(sample);
  }
  const Picture16 picture = Picture(true, 1);
  CHECK(KeepNear(picture, mask, &frame.picture));
  LightOf(picture, &mask, &frame.light);
  std::string error;
  CHECK(WriteKeptFrame(file, frame, &error) && error.empty());
  KeptFrame back;
  CHECK(ReadKeptFrame(file, &back, &error));
  CHECK(back.samples.size() == 2 && back.samples[1].view.pose.yaw == 0.25f && back.samples[1].view.fov == 45 && back.samples[1].view.places.size() == 1);
  CHECK(back.samples[1].view.places[0].reach == kPersonReach && back.samples[0].depth.near_weight == frame.samples[0].depth.near_weight);
  CHECK(back.samples[0].depth.range.near_plane == kGames.near_plane && back.samples[0].depth.where.size() == frame.samples[0].depth.where.size());
  CHECK(back.picture.rgb == frame.picture.rgb && back.picture.where.size() == frame.picture.where.size() && back.light.light == frame.light.light);
  // A frame without a green screen, and one of a plate alone.
  CHECK(WriteKeptFrame(file, KeptFrame{}, &error) && ReadKeptFrame(file, &back, &error) && back.samples.empty() && back.picture.rgb.empty());

  // Cut off anywhere, or something else altogether: said, not taken in.
  CHECK(WriteKeptFrame(file, frame, &error));
  std::ifstream in(std::filesystem::u8path(file), std::ios::binary);
  const std::string whole((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  in.close();
  for (const double share : {0.0, 0.0001, 0.3, 0.7, 0.999}) {
    std::ofstream(std::filesystem::u8path(file), std::ios::binary | std::ios::trunc)
        .write(whole.data(), static_cast<std::streamsize>(static_cast<double>(whole.size()) * share));
    error.clear();
    CHECK(!ReadKeptFrame(file, &back, &error) && !error.empty());
  }
  std::string broken = whole;
  broken[4] = broken[5] = broken[6] = static_cast<char>(0xFF);
  std::ofstream(std::filesystem::u8path(file), std::ios::binary | std::ios::trunc).write(broken.data(), static_cast<std::streamsize>(broken.size()));
  CHECK(!ReadKeptFrame(file, &back, &error));
  CHECK(!ReadKeptFrame((folder / "none.kept").u8string(), &back, &error));
  CHECK(!WriteKeptFrame((folder / "no such folder" / "1.kept").u8string(), frame, &error));
  std::filesystem::remove_all(folder, ignored);
}

}  // namespace

int main() {
  TheirNames();
  TheScriptBesideThem();
  WhoseDepthIsRead();
  TheDepthByThem();
  ThePictureByThem();
  TheLightOfThePlate();
  TheFileOfAFrame();
  return test::Finish("video_layers");
}
