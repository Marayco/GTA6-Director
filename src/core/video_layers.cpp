#include "core/video_layers.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "core/over_rows.h"
#include "core/overlay_tracks.h"
#include "core/still_settings.h"

namespace gta6d {

namespace {

constexpr uint32_t kKeptMark = 0x314C5647;   // "GVL1"
constexpr uint32_t kMostAcross = 1u << 15, kMostPlaces = 4096, kMostKeptSamples = 64;
constexpr float kReachMore = 0.05f;          // metres: CutOut asks again, by its own sum

bool HasEnd(const std::string& path, const char* end) {
  const std::string last = path.size() > 4 ? path.substr(path.size() - 4) : std::string();
  return std::equal(last.begin(), last.end(), end, end + 4, [](char a, char b) { return a == b || (a >= 'A' && a <= 'Z' && a + 32 == b); });
}

// The stretches of `mask` that are not 0, none longer than its row.
std::vector<Stretch> StretchesOf(const std::vector<uint8_t>& mask, uint32_t width, uint32_t height, size_t* count) {
  std::vector<Stretch> out;
  *count = 0;
  for (uint32_t y = 0; y < height; ++y) {
    const uint8_t* row = mask.data() + static_cast<size_t>(y) * width;
    for (uint32_t x = 0; x < width;) {
      if (!row[x]) {
        ++x;
        continue;
      }
      const uint32_t first = x;
      while (x < width && row[x]) ++x;
      out.push_back({y * width + first, x - first});
      *count += x - first;
    }
  }
  return out;
}

bool StretchesFit(const std::vector<Stretch>& where, uint32_t width, uint32_t height, size_t values, size_t each) {
  if (!width || !height || width > kMostAcross || height > kMostAcross) return where.empty() && values == 0;
  const uint64_t all = static_cast<uint64_t>(width) * height;
  uint64_t sum = 0;
  for (const Stretch& one : where) {
    if (static_cast<uint64_t>(one.first) + one.count > all) return false;
    sum += one.count;
  }
  return sum * each == values;
}

class Writer {
 public:
  explicit Writer(std::ofstream* out) : out_(out) {}
  template <typename T>
  void One(const T& value) {
    out_->write(reinterpret_cast<const char*>(&value), sizeof(T));
  }
  template <typename T>
  void All(const std::vector<T>& values) {
    One(static_cast<uint32_t>(values.size()));
    out_->write(reinterpret_cast<const char*>(values.data()), static_cast<std::streamsize>(values.size() * sizeof(T)));
  }

 private:
  std::ofstream* out_;
};

class Reader {
 public:
  Reader(std::ifstream* in, uint64_t size) : in_(in), left_(size) {}
  template <typename T>
  bool One(T* value) {
    return Take(value, sizeof(T));
  }
  // Never more than the file has left, whatever it says.
  template <typename T>
  bool All(std::vector<T>* values) {
    uint32_t count = 0;
    if (!One(&count) || count * static_cast<uint64_t>(sizeof(T)) > left_) return false;
    values->resize(count);
    return Take(values->data(), count * sizeof(T));
  }

 private:
  bool Take(void* to, uint64_t bytes) {
    if (bytes > left_) return false;
    left_ -= bytes;
    return bytes == 0 || in_->read(static_cast<char*>(to), static_cast<std::streamsize>(bytes)).good();
  }
  std::ifstream* in_;
  uint64_t left_;
};

std::string WithoutEnd(const std::string& video) { return HasEnd(video, ".mp4") ? video.substr(0, video.size() - 4) : video; }

}  // namespace

TrackKind KindOf(Layer layer) {
  return layer == Layer::Depth ? TrackKind::FineValues : layer == Layer::Matte ? TrackKind::Values : TrackKind::Picture;
}

std::string InItsFolder(const std::string& video) {
  std::string path = video;
  while (!path.empty() && (path.back() == '\\' || path.back() == '/')) path.pop_back();
  const size_t slash = path.find_last_of("\\/");
  return WithoutEnd(path) + "\\" + (slash == std::string::npos ? path : path.substr(slash + 1));
}

std::string TrackPath(const std::string& video, const std::string& word, TrackKind kind) {
  const bool frames = kind == TrackKind::Cut || kind == TrackKind::FineValues || !HasEnd(video, ".mp4");
  return WithoutEnd(video) + " - " + word + (frames ? "" : video.substr(video.size() - 4));
}

namespace {

// As a script has it in quotes, whatever alphabet it is in: a script's file does not say which code page it is of.
std::string Quoted(const std::string& text) {
  std::string out = "\"";
  for (const wchar_t c : std::filesystem::u8path(text).wstring()) {
    if (c >= 0x20 && c < 0x7F && c != L'"' && c != L'\\') {
      out += static_cast<char>(c);
      continue;
    }
    char code[8];
    std::snprintf(code, sizeof(code), "\\u%04X", static_cast<unsigned>(c) & 0xFFFFu);
    out += code;
  }
  return out + "\"";
}

}  // namespace

std::string LayersScript(const std::string& name, uint32_t width, uint32_t height, int fps, int frames, const std::vector<TrackFile>& files) {
  if (!width || !height || fps <= 0 || frames <= 0 || files.empty()) return {};
  std::string out = "// Run it in After Effects: File > Scripts > Run Script File. It finds the files beside it.\n(function () {\n  var name = " + Quoted(name) +
                    ", width = " + std::to_string(width) + ", height = " + std::to_string(height) + ", fps = " + std::to_string(fps) +
                    ", frames = " + std::to_string(frames) + ";\n  var files = [";
  for (size_t i = 0; i < files.size(); ++i) {
    out += std::string(i ? "," : "") + "\n    [" + Quoted(files[i].name) + ", " + Quoted(files[i].file) + ", " + (files[i].frames ? "true" : "false") + ", " + Quoted(files[i].blend) + "]";
  }
  return out + R"(
  ];
  var here = new File($.fileName).parent.fsName, missing = [];
  app.beginUndoGroup("Import layers");
  try {
    if (!app.project) app.newProject();
    var folder = app.project.items.addFolder(name);
    var comp = app.project.items.addComp(name, width, height, 1, frames / fps, fps);
    comp.parentFolder = folder;
    for (var i = files.length - 1; i >= 0; --i) {
      var file = new File(here + "/" + files[i][1]);
      if (!file.exists) {
        missing.push(files[i][1]);
        continue;
      }
      var options = new ImportOptions(file);
      options.sequence = files[i][2];
      var item = app.project.importFile(options);
      item.name = files[i][0];
      item.parentFolder = folder;
      if (files[i][2]) item.mainSource.conformFrameRate = fps;
      if (item.mainSource.hasAlpha) item.mainSource.alphaMode = AlphaMode.STRAIGHT;
      var layer = comp.layers.add(item);
      layer.name = files[i][0];
      if (files[i][3]) layer.blendingMode = BlendingMode[files[i][3]];
    }
    comp.openInViewer();
  } finally {
    app.endUndoGroup();
  }
  if (missing.length) alert("Not beside this script any more:\n" + missing.join("\n"));
})();
)";
}

std::string KeptLayersFolder(const std::string& video) { return WithoutEnd(video) + " (for its layers)"; }

bool MadeWith(const std::string& name, const std::string& file) {
  const auto low = [](std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
  };
  const std::string is = low(file);
  if (is == "timing.json" || is == "frame.wav") return true;
  // " 000001.png" and on, after the video's name or "frame".
  const auto numbered = [](const std::string& rest) {
    return rest.size() >= 11 && rest[0] == ' ' && HasEnd(rest, ".png") && rest.find_first_not_of("0123456789", 1) == rest.size() - 4;
  };
  if (is.rfind("frame", 0) == 0 && numbered(is.substr(5))) return true;
  if (is.rfind(low(name), 0) != 0) return false;
  const std::string rest = is.substr(name.size());
  if (rest.empty() || rest == ".mp4" || rest == ".wav" || rest == low(kScriptsEnd) || numbered(rest)) return true;
  for (const Layer layer : kLayers) {
    const std::string word = low(std::string(" - ") + LayerFileWord(layer));
    if (rest == word || rest == word + ".mp4") return true;
  }
  return rest.rfind(" - ", 0) == 0 && IsOverlayWord(WithoutEnd(rest.substr(3)));
}

bool FitsWindows(const std::string& path) { return std::filesystem::u8path(path).wstring().size() < 260; }   // its own limit, with the end
std::string FramesName(const std::string& folder, const std::string& name) {
  return FitsWindows(folder + "\\" + name + " 000001.png") ? name : "frame";
}
std::string FramesSound(const std::string& folder, const std::string& name) { return FramesName(folder, name) + ".wav"; }

bool ReadsDepthOf(int sample, int samples) {
  if (sample < 0 || sample >= samples) return false;
  if (samples <= kLeastLayerSamples) return true;
  // Of each eighth of them the first and the last by turns: every second one of SampleOffset's lies to one side.
  const auto eighth = [&](int one) { return one * kLeastLayerSamples / samples; };
  const int mine = eighth(sample);
  return mine % 2 == 0 ? sample == 0 || eighth(sample - 1) != mine : sample == samples - 1 || eighth(sample + 1) != mine;
}

bool KeepNear(const DepthFrame& depth, const CutView& view, NearDepth* out) {
  const uint32_t w = depth.width, h = depth.height;
  if (!w || !h || depth.near_weight.size() != static_cast<size_t>(w) * h || !depth.range.Valid()) return false;
  float axes[16] = {};
  WriteFlyMatrix(view.pose, axes);
  const float tall = std::tan(view.fov * 3.14159265f / 360.0f), wide = tall * static_cast<float>(w) / static_cast<float>(h);
  std::vector<uint8_t> mask(depth.near_weight.size(), 0);
  OverRows(h, [&](uint32_t first, uint32_t last) {
    for (uint32_t y = first; y < last; ++y) {
      for (uint32_t x = 0; x < w; ++x) {
        const size_t i = static_cast<size_t>(y) * w + x;
        if (!depth.near_weight[i]) continue;
        const float metres = depth.Metres(i);
        const float across = ((x + 0.5f) / w * 2 - 1) * wide * metres, up = (1 - (y + 0.5f) / h * 2) * tall * metres;
        float at[3];
        for (int c = 0; c < 3; ++c) at[c] = view.pose.position[c] + axes[c] * across + axes[4 + c] * up - axes[8 + c] * metres;
        for (const CutPlace& place : view.places) {
          float apart = 0;
          for (int c = 0; c < 3; ++c) apart += (at[c] - place.at[c]) * (at[c] - place.at[c]);
          const float reach = place.reach + kReachMore;
          if (apart > reach * reach) continue;
          mask[i] = 1;
          break;
        }
      }
    }
  });
  size_t count = 0;
  out->width = w;
  out->height = h;
  out->range = depth.range;
  out->where = StretchesOf(mask, w, h, &count);
  out->near_weight.clear();
  out->near_weight.reserve(count);
  for (const Stretch& one : out->where) {
    const auto from = depth.near_weight.begin() + one.first;
    out->near_weight.insert(out->near_weight.end(), from, from + one.count);
  }
  return true;
}

bool SpreadNear(const NearDepth& near_depth, DepthFrame* out) {
  if (!near_depth.width || !near_depth.height || !near_depth.range.Valid() ||
      !StretchesFit(near_depth.where, near_depth.width, near_depth.height, near_depth.near_weight.size(), 1)) {
    return false;
  }
  out->width = near_depth.width;
  out->height = near_depth.height;
  out->range = near_depth.range;
  out->near_weight.assign(static_cast<size_t>(near_depth.width) * near_depth.height, 0);
  size_t at = 0;
  for (const Stretch& one : near_depth.where) {
    std::copy_n(near_depth.near_weight.begin() + static_cast<ptrdiff_t>(at), one.count, out->near_weight.begin() + one.first);
    at += one.count;
  }
  return true;
}

void NearMask(const std::vector<NearDepth>& depths, uint32_t width, uint32_t height, int beyond, std::vector<uint8_t>* mask) {
  mask->assign(static_cast<size_t>(width) * height, 0);
  if (!width || !height) return;
  for (const NearDepth& depth : depths) {
    if (!depth.width || !depth.height) continue;
    const double across = static_cast<double>(width) / depth.width, down = static_cast<double>(height) / depth.height;
    for (const Stretch& one : depth.where) {
      const uint32_t y = one.first / depth.width, x = one.first % depth.width;
      const int left = std::max(0, static_cast<int>(std::floor(x * across)) - beyond);
      const int right = std::min(static_cast<int>(width), static_cast<int>(std::ceil((x + one.count) * across)) + beyond);
      const int top = std::max(0, static_cast<int>(std::floor(y * down)) - beyond);
      const int bottom = std::min(static_cast<int>(height), static_cast<int>(std::ceil((y + 1) * down)) + beyond);
      for (int row = top; row < bottom; ++row) {
        std::fill(mask->begin() + static_cast<ptrdiff_t>(static_cast<size_t>(row) * width + left),
                  mask->begin() + static_cast<ptrdiff_t>(static_cast<size_t>(row) * width + right), static_cast<uint8_t>(1));
      }
    }
  }
}

bool KeepNear(const Picture16& picture, const std::vector<uint8_t>& mask, NearPicture* out) {
  const size_t count = static_cast<size_t>(picture.width) * picture.height;
  if (!count || picture.rgb.size() != count * 3 || mask.size() != count) return false;
  size_t kept = 0;
  out->width = picture.width;
  out->height = picture.height;
  out->where = StretchesOf(mask, picture.width, picture.height, &kept);
  out->rgb.clear();
  out->rgb.reserve(kept * 3);
  for (const Stretch& one : out->where) {
    const auto from = picture.rgb.begin() + static_cast<ptrdiff_t>(static_cast<size_t>(one.first) * 3);
    out->rgb.insert(out->rgb.end(), from, from + static_cast<ptrdiff_t>(static_cast<size_t>(one.count) * 3));
  }
  return true;
}

bool LayOver(const NearPicture& kept, Picture16* picture) {
  if (kept.width != picture->width || kept.height != picture->height ||
      picture->rgb.size() != static_cast<size_t>(kept.width) * kept.height * 3 ||
      !StretchesFit(kept.where, kept.width, kept.height, kept.rgb.size(), 3)) {
    return false;
  }
  size_t at = 0;
  for (const Stretch& one : kept.where) {
    const size_t values = static_cast<size_t>(one.count) * 3;
    std::copy_n(kept.rgb.begin() + static_cast<ptrdiff_t>(at), values, picture->rgb.begin() + static_cast<ptrdiff_t>(static_cast<size_t>(one.first) * 3));
    at += values;
  }
  return true;
}

void LightOf(const Picture16& picture, const std::vector<uint8_t>* mask, LightField* out) {
  out->light.assign(static_cast<size_t>(LightField::kAcross) * LightField::kDown, -1.0f);
  const uint32_t w = picture.width, h = picture.height;
  if (w < LightField::kAcross || h < LightField::kDown || picture.rgb.size() != static_cast<size_t>(w) * h * 3) return;
  if (mask && mask->size() != static_cast<size_t>(w) * h) return;
  Linear16(0);   // its table is made before the threads ask for it
  constexpr uint32_t kEvery = 3;   // pixels: a field has thousands
  OverRows(LightField::kDown * 8, [&](uint32_t first, uint32_t last) {
    for (uint32_t part = first; part < last; ++part) {
      if (part % 8) continue;   // a field's rows are one thread's
      const uint32_t down = part / 8;
      for (uint32_t across = 0; across < LightField::kAcross; ++across) {
        const uint32_t x0 = w * across / LightField::kAcross, x1 = w * (across + 1) / LightField::kAcross;
        const uint32_t y0 = h * down / LightField::kDown, y1 = h * (down + 1) / LightField::kDown;
        double sum = 0;
        uint32_t count = 0;
        bool theirs = false;
        for (uint32_t y = y0; y < y1 && !theirs; y += kEvery) {
          for (uint32_t x = x0; x < x1; x += kEvery) {
            const size_t i = static_cast<size_t>(y) * w + x;
            if (mask && (*mask)[i]) {
              theirs = true;
              break;
            }
            const uint16_t* p = &picture.rgb[i * 3];
            sum += 0.2126f * Linear16(p[0]) + 0.7152f * Linear16(p[1]) + 0.0722f * Linear16(p[2]);
            ++count;
          }
        }
        if (!theirs && count) out->light[static_cast<size_t>(down) * LightField::kAcross + across] = static_cast<float>(sum / count);
      }
    }
  });
}

float PlateGain(const LightField& picture, const LightField& clean) {
  constexpr float kDark = 0.0005f;   // darker fields are noise
  constexpr float kMost = 2.0f, kAlike = 1.05f;
  constexpr size_t kFewest = 12;
  if (picture.light.size() != clean.light.size()) return 1;
  std::vector<float> ratios;
  for (size_t i = 0; i < picture.light.size(); ++i) {
    if (!(picture.light[i] > kDark && clean.light[i] > kDark)) continue;
    const float ratio = picture.light[i] / clean.light[i];
    if (ratio >= 1 / kMost && ratio <= kMost) ratios.push_back(ratio);
  }
  std::sort(ratios.begin(), ratios.end());
  size_t agree = 0, from = 0;
  for (size_t first = 0, end = 0; first < ratios.size(); ++first) {
    while (end < ratios.size() && ratios[end] <= ratios[first] * kAlike) ++end;
    if (end - first > agree) {
      agree = end - first;
      from = first;
    }
  }
  return agree < std::max(kFewest, ratios.size() / 8) ? 1.0f : ratios[from + agree / 2];
}

void Lighten(float gain, Picture16* picture) {
  if (!(gain > 0) || std::fabs(gain - 1) < 0.002f) return;
  std::vector<uint16_t> to(65536);
  for (uint32_t i = 0; i < 65536; ++i) to[i] = Coded16(std::min(1.0f, Linear16(static_cast<uint16_t>(i)) * gain));
  OverRows(picture->height, [&](uint32_t first, uint32_t last) {
    for (size_t i = static_cast<size_t>(first) * picture->width * 3, end = static_cast<size_t>(last) * picture->width * 3; i < end; ++i) {
      picture->rgb[i] = to[picture->rgb[i]];
    }
  });
}

bool WriteKeptFrame(const std::string& file, const KeptFrame& frame, std::string* error) {
  std::ofstream out(std::filesystem::u8path(file), std::ios::binary | std::ios::trunc);
  Writer to(&out);
  to.One(kKeptMark);
  to.One(static_cast<uint32_t>(frame.samples.size()));
  for (const KeptSample& sample : frame.samples) {
    to.One(sample.view.pose);
    to.One(sample.view.fov);
    to.All(sample.view.places);
    to.One(sample.depth.width);
    to.One(sample.depth.height);
    to.One(sample.depth.range);
    to.All(sample.depth.where);
    to.All(sample.depth.near_weight);
  }
  to.One(frame.picture.width);
  to.One(frame.picture.height);
  to.All(frame.picture.where);
  to.All(frame.picture.rgb);
  to.All(frame.light.light);
  out.flush();
  if (out.good()) return true;
  *error = "what its layers are made from could not be kept: the disk may be full";
  return false;
}

bool ReadKeptFrame(const std::string& file, KeptFrame* frame, std::string* error) {
  *error = "what its layers are made from could not be read again";
  std::error_code code;
  const uint64_t size = std::filesystem::file_size(std::filesystem::u8path(file), code);
  std::ifstream in(std::filesystem::u8path(file), std::ios::binary);
  if (code || !in) return false;
  Reader from(&in, size);
  uint32_t mark = 0, samples = 0;
  if (!from.One(&mark) || mark != kKeptMark || !from.One(&samples) || samples > kMostKeptSamples) return false;
  KeptFrame read;
  read.samples.resize(samples);
  for (KeptSample& sample : read.samples) {
    NearDepth& depth = sample.depth;
    if (!from.One(&sample.view.pose) || !from.One(&sample.view.fov) || !from.All(&sample.view.places) || sample.view.places.size() > kMostPlaces ||
        !from.One(&depth.width) || !from.One(&depth.height) || !from.One(&depth.range) || !from.All(&depth.where) ||
        !from.All(&depth.near_weight) || !StretchesFit(depth.where, depth.width, depth.height, depth.near_weight.size(), 1)) {
      return false;
    }
  }
  NearPicture& picture = read.picture;
  if (!from.One(&picture.width) || !from.One(&picture.height) || !from.All(&picture.where) || !from.All(&picture.rgb) ||
      !from.All(&read.light.light) || !StretchesFit(picture.where, picture.width, picture.height, picture.rgb.size(), 3)) {
    return false;
  }
  *frame = std::move(read);
  error->clear();
  return true;
}

}  // namespace gta6d
