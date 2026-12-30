#include "core/layers.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/export_settings.h"
#include "core/grade.h"
#include "core/over_rows.h"

namespace gta6d {

namespace {

// A depth's 16 bits: 0 is nothing there, else the bits of a float between 2^-17 and 1 without its last 12 (11 of its
// fraction are left). The far plane's own distance is below that.
constexpr uint32_t kLeastBits = 110u << 23;

uint16_t Pack(float near_weight) {
  uint32_t bits = 0;
  std::memcpy(&bits, &near_weight, 4);
  if (!(near_weight > 0) || bits < kLeastBits) return 0;
  return static_cast<uint16_t>(std::min(((bits - kLeastBits) >> 12) + 1u, 65535u));
}

float Unpack(uint16_t code) {
  if (code == 0) return 0;
  const uint32_t bits = kLeastBits + ((code - 1u) << 12) + 0x800u;
  float near_weight = 0;
  std::memcpy(&near_weight, &bits, 4);
  return std::min(near_weight, 1.0f);
}

bool Fits(const Plane& plane) {
  return plane.width && plane.height && plane.value.size() == static_cast<size_t>(plane.width) * plane.height;
}

bool Fits(const Picture16& picture, const Plane& plane) {
  return Fits(plane) && picture.width == plane.width && picture.height == plane.height &&
         picture.rgb.size() == static_cast<size_t>(plane.width) * plane.height * 3;
}

// `end` with small letters; a name is more than its end.
bool EndsWith(const std::string& path, std::string_view end) {
  return path.size() > end.size() && std::equal(end.begin(), end.end(), path.end() - static_cast<ptrdiff_t>(end.size()),
                                                [](char a, char b) { return a == (b >= 'A' && b <= 'Z' ? static_cast<char>(b + 32) : b); });
}

constexpr float kNone = 0.004f, kWhole = 0.996f;   // of the matte: a 255th from its ends is at them
constexpr int kBeyondTheEdge = 3;                  // pixels: a sharpened picture reads one, a bent one two

}  // namespace

bool LayerChoice::Has(Layer layer) const {
  return layer == Layer::Depth ? depth : layer == Layer::Green ? green : layer == Layer::Matte ? matte : layer == Layer::Clean ? clean : overlays;
}

void LayerChoice::Set(Layer layer, bool on) {
  (layer == Layer::Depth ? depth : layer == Layer::Green ? green : layer == Layer::Matte ? matte : layer == Layer::Clean ? clean : overlays) = on;
}

const char* LayerName(Layer layer) {
  return layer == Layer::Depth ? "depth" : layer == Layer::Green ? "green" : layer == Layer::Matte ? "matte" : layer == Layer::Clean ? "clean" : "overlays";
}

const char* LayerFileWord(Layer layer) {
  return layer == Layer::Depth ? "depth" : layer == Layer::Green ? "green screen" : layer == Layer::Matte ? "matte" : layer == Layer::Clean ? "clean plate" : "overlays";
}

bool ParseLayers(std::string_view text, LayerChoice* out) {
  LayerChoice read = *out;
  for (const Layer layer : kLayers) read.Set(layer, text == "all");
  while (text != "all" && text != "none") {
    const size_t comma = text.find(',');
    const std::string_view word = text.substr(0, comma);
    bool known = false;
    for (const Layer layer : kLayers) {
      if (word != LayerName(layer)) continue;
      read.Set(layer, true);
      known = true;
    }
    if (!known) return false;
    if (comma == std::string_view::npos) break;
    text.remove_prefix(comma + 1);
    if (text == "all" || text == "none") return false;
  }
  *out = read;
  return true;
}

std::string LayersText(const LayerChoice& layers) {
  std::string out;
  for (const Layer layer : kLayers) {
    if (layers.Has(layer)) out += (out.empty() ? "" : ",") + std::string(LayerName(layer));
  }
  return out.empty() ? "none" : out;
}

std::string LayersWords(const LayerChoice& layers) {
  std::string out;
  int left = 0;
  for (const Layer layer : kLayers) left += layers.Has(layer) ? 1 : 0;
  for (const Layer layer : kLayers) {
    if (!layers.Has(layer)) continue;
    --left;
    out += (out.empty() ? "" : left == 0 ? " and " : ", ") + std::string(LayerFileWord(layer));
  }
  return out;
}

bool ParseLayerWho(std::string_view text, LayerChoice* out) {
  std::vector<int> who;
  while (text != "all") {
    const size_t comma = text.find(',');
    const std::string_view word = text.substr(0, comma);
    int item = 0;
    const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), item);
    if (word.empty() || error != std::errc() || end != word.data() + word.size() || item <= 0) return false;
    if (std::find(who.begin(), who.end(), item) == who.end()) who.push_back(item);
    if (comma == std::string_view::npos) break;
    text.remove_prefix(comma + 1);
    if (text == "all") return false;
  }
  out->who = std::move(who);
  return true;
}

std::string LayerPath(const std::string& picture, Layer layer) {
  const std::string word = std::string(" ") + LayerFileWord(layer);
  if (EndsWith(picture, ".png") || EndsWith(picture, ".mp4")) {
    return picture.substr(0, picture.size() - 4) + word + picture.substr(picture.size() - 4);
  }
  return picture + word;
}

std::string LayerNotePath(const std::string& file) {
  return (EndsWith(file, ".png") ? file.substr(0, file.size() - 4) : file) + ".txt";
}

std::string WithPng(const std::string& path) { return EndsWith(path, ".png") ? path : path + ".png"; }

std::string DepthNote(const std::string& file, float far_metres) {
  char text[500];
  std::snprintf(text, sizeof(text),
                "\r\nNear (black): 0 m, at the camera.\r\nFar (white): %g m, and everything beyond it.\r\n"
                "Metres = value / 65535 x %g, along the camera's axis, in even steps.\r\n"
                "16 bits, no gamma: read it as raw data, not as a picture.\r\n",
                far_metres, far_metres);
  return file + text;
}

void CodePlane(const Plane& plane, float full, Plane16* out) {
  out->width = plane.width;
  out->height = plane.height;
  out->value.resize(plane.value.size());
  const float scale = 65535.0f / std::max(full, 1e-6f);
  OverRows(plane.height, [&](uint32_t first, uint32_t last) {
    for (size_t i = static_cast<size_t>(first) * plane.width, end = static_cast<size_t>(last) * plane.width; i < end; ++i) {
      const float v = plane.value[i] * scale;
      const float clamped = v > 0.0f ? (v < 65535.0f ? v : 65535.0f) : 0.0f;
      out->value[i] = static_cast<uint16_t>(clamped + 0.5f);
    }
  });
}

float DepthFrame::Metres(size_t at) const {
  const float near_part = Unpack(near_weight[at]);
  return 1.0f / (near_part / range.near_plane + (1.0f - near_part) / range.far_plane);
}

bool PackDepth(const std::vector<float>& raw, uint32_t width, uint32_t height, const DepthRange& range, DepthFrame* out) {
  if (!range.Valid() || !width || !height || raw.size() != static_cast<size_t>(width) * height) return false;
  out->width = width;
  out->height = height;
  out->range = range;
  out->near_weight.resize(raw.size());
  OverRows(height, [&](uint32_t first, uint32_t last) {
    for (size_t i = static_cast<size_t>(first) * width, end = static_cast<size_t>(last) * width; i < end; ++i) {
      out->near_weight[i] = Pack(range.inverted ? raw[i] : 1.0f - raw[i]);
    }
  });
  return true;
}

float VehicleReach(float length, float width) {
  return 0.5f * std::sqrt(length * length + width * width) + 2.5f;
}

bool CutOut(const DepthFrame& with, const DepthFrame& without, std::vector<uint8_t>* covers, const CutView* view) {
  const size_t count = static_cast<size_t>(with.width) * with.height;
  if (!count || with.width != without.width || with.height != without.height || with.near_weight.size() != count ||
      without.near_weight.size() != count) {
    return false;
  }
  const int w = static_cast<int>(with.width), h = static_cast<int>(with.height);
  covers->assign(count, 0);
  float axes[16] = {};
  float tall = 0, wide = 0;   // half the view at one metre
  if (view) {
    WriteFlyMatrix(view->pose, axes);
    tall = std::tan(view->fov * 3.14159265f / 360.0f);
    wide = tall * static_cast<float>(w) / static_cast<float>(h);
  }
  const auto within_reach = [&](int x, int y, float metres) {
    const float across = ((x + 0.5f) / w * 2 - 1) * wide * metres, up = (1 - (y + 0.5f) / h * 2) * tall * metres;
    float at[3];   // from the camera
    for (int i = 0; i < 3; ++i) at[i] = axes[i] * across + axes[4 + i] * up - axes[8 + i] * metres;
    for (const CutPlace& place : view->places) {
      float apart = 0;
      for (int i = 0; i < 3; ++i) {
        const float off = view->pose.position[i] + at[i] - place.at[i];
        apart += off * off;
      }
      if (apart <= place.reach * place.reach) return true;
    }
    return false;
  };
  // Of the street at a place beside the picture's edge as much more than at the edge as it is there more than within: the
  // ground at the picture's foot comes nearer with each row, and the next row is not there.
  const auto beyond = [&](size_t edge, size_t within) {
    constexpr int kGently = 150;   // 5 % of the distance: more is not the same ground
    const int there = without.near_weight[edge], more = there - without.near_weight[within];
    return static_cast<uint16_t>(more > 0 && more < kGently ? std::min(there + more, 65535) : there);
  };
  OverRows(with.height, [&](uint32_t first, uint32_t last) {
    for (int y = static_cast<int>(first); y < static_cast<int>(last); ++y) {
      for (int x = 0; x < w; ++x) {
        const size_t i = static_cast<size_t>(y) * w + x;
        if (with.near_weight[i] <= without.near_weight[i]) continue;
        uint16_t nearest = 0;
        for (int dy = -1; dy <= 1; ++dy) {
          const size_t row = static_cast<size_t>(std::clamp(y + dy, 0, h - 1)) * w;
          for (int dx = -1; dx <= 1; ++dx) nearest = std::max(nearest, without.near_weight[row + std::clamp(x + dx, 0, w - 1)]);
        }
        if (h > 1 && (y == 0 || y == h - 1)) nearest = std::max(nearest, beyond(i, y == 0 ? i + w : i - w));
        if (w > 1 && (x == 0 || x == w - 1)) nearest = std::max(nearest, beyond(i, x == 0 ? i + 1 : i - 1));
        if (with.near_weight[i] <= nearest) continue;
        const float here = with.Metres(i), near_part = Unpack(nearest);
        const float there = 1.0f / (near_part / without.range.near_plane + (1.0f - near_part) / without.range.far_plane);
        // Small enough for a shoe's sole on the ground, more than one reading differs from the next by.
        if (here + here * 0.003f + 0.002f < there && (!view || within_reach(x, y, here))) (*covers)[i] = 255;
      }
    }
  });
  return true;
}

void CoverMean::Clear() {
  sum_.clear();
  width_ = height_ = 0;
  count_ = 0;
}

bool CoverMean::Add(const std::vector<uint8_t>& covers, uint32_t from_width, uint32_t from_height, uint32_t width, uint32_t height) {
  if (!from_width || !from_height || !width || !height || covers.size() != static_cast<size_t>(from_width) * from_height) return false;
  if (count_ == 0) {
    width_ = width;
    height_ = height;
    sum_.assign(static_cast<size_t>(width) * height, 0.0f);
  } else if (width != width_ || height != height_) {
    return false;
  }
  const float across = static_cast<float>(from_width) / width, down = static_cast<float>(from_height) / height;
  const int most_x = static_cast<int>(from_width) - 1, most_y = static_cast<int>(from_height) - 1;
  OverRows(height, [&](uint32_t first, uint32_t last) {
    for (uint32_t y = first; y < last; ++y) {
      const float fy = std::clamp((y + 0.5f) * down - 0.5f, 0.0f, static_cast<float>(most_y));
      const int y0 = static_cast<int>(fy), y1 = std::min(y0 + 1, most_y);
      const float ty = fy - y0;
      const uint8_t* above = covers.data() + static_cast<size_t>(y0) * from_width;
      const uint8_t* below = covers.data() + static_cast<size_t>(y1) * from_width;
      float* to = sum_.data() + static_cast<size_t>(y) * width;
      for (uint32_t x = 0; x < width; ++x) {
        const float fx = std::clamp((x + 0.5f) * across - 0.5f, 0.0f, static_cast<float>(most_x));
        const int x0 = static_cast<int>(fx), x1 = std::min(x0 + 1, most_x);
        const float tx = fx - x0;
        const float top = above[x0] * (1 - tx) + above[x1] * tx, bottom = below[x0] * (1 - tx) + below[x1] * tx;
        to[x] += (top * (1 - ty) + bottom * ty) / 255.0f;
      }
    }
  });
  ++count_;
  return true;
}

bool CoverMean::Mean(Plane* out) const {
  if (count_ == 0) return false;
  out->width = width_;
  out->height = height_;
  out->value = sum_;
  for (float& value : out->value) value /= static_cast<float>(count_);
  return true;
}

void DropSpecks(uint32_t least, Plane* matte) {
  if (!Fits(*matte) || least < 2) return;
  const int w = static_cast<int>(matte->width), h = static_cast<int>(matte->height);
  std::vector<uint8_t> seen(matte->value.size(), 0);
  std::vector<uint32_t> piece;
  for (size_t start = 0; start < seen.size(); ++start) {
    if (seen[start] || !(matte->value[start] > 0)) continue;
    piece.assign(1, static_cast<uint32_t>(start));
    seen[start] = 1;
    for (size_t next = 0; next < piece.size(); ++next) {
      const int x = static_cast<int>(piece[next] % static_cast<uint32_t>(w)), y = static_cast<int>(piece[next] / static_cast<uint32_t>(w));
      for (int ny = std::max(0, y - 1); ny <= std::min(h - 1, y + 1); ++ny) {
        for (int nx = std::max(0, x - 1); nx <= std::min(w - 1, x + 1); ++nx) {
          const size_t at = static_cast<size_t>(ny) * w + nx;
          if (seen[at] || !(matte->value[at] > 0)) continue;
          seen[at] = 1;
          piece.push_back(static_cast<uint32_t>(at));
        }
      }
    }
    if (piece.size() < least) {
      for (const uint32_t at : piece) matte->value[at] = 0;
    }
  }
}

bool DepthPlane(const std::vector<DepthFrame>& frames, uint32_t width, uint32_t height, Plane* out) {
  constexpr size_t kMost = 32;
  if (frames.empty() || !width || !height) return false;
  const size_t count = std::min(frames.size(), kMost);
  for (size_t i = 0; i < count; ++i) {
    if (!frames[i].width || !frames[i].height || !frames[i].range.Valid() ||
        frames[i].near_weight.size() != static_cast<size_t>(frames[i].width) * frames[i].height) {
      return false;
    }
  }
  out->width = width;
  out->height = height;
  out->value.resize(static_cast<size_t>(width) * height);
  OverRows(height, [&](uint32_t first, uint32_t last) {
    for (uint32_t y = first; y < last; ++y) {
      for (uint32_t x = 0; x < width; ++x) {
        float metres[kMost];
        for (size_t i = 0; i < count; ++i) {
          const DepthFrame& from = frames[i];
          const size_t sx = static_cast<size_t>((x + 0.5) * from.width / width), sy = static_cast<size_t>((y + 0.5) * from.height / height);
          metres[i] = from.Metres(std::min<size_t>(sy, from.height - 1) * from.width + std::min<size_t>(sx, from.width - 1));
        }
        // Of an even number the nearer of the two in the middle: one that is there.
        std::nth_element(metres, metres + (count - 1) / 2, metres + count);
        out->value[static_cast<size_t>(y) * width + x] = metres[(count - 1) / 2];
      }
    }
  });
  return true;
}

bool OffThePlate(const Picture16& picture, const Picture16& clean, const Plane& matte, Picture16* alone) {
  if (!Fits(picture, matte) || !Fits(clean, matte)) return false;
  const int w = static_cast<int>(matte.width), h = static_cast<int>(matte.height);
  const float* linear16 = Linear16Table();
  const uint16_t* srgb16 = Coded16Table();
  *alone = picture;
  std::vector<uint8_t> theirs(matte.value.size(), 0);
  OverRows(matte.height, [&](uint32_t first, uint32_t last) {
    for (size_t i = static_cast<size_t>(first) * w, end = static_cast<size_t>(last) * w; i < end; ++i) {
      const float there = matte.value[i];
      if (there > kNone) theirs[i] = 1;
      if (there <= kNone || there >= kWhole) continue;
      const float inv_there = 1.0f / there;
      for (int c = 0; c < 3; ++c) {
        // Never less than nothing of them: their shadow makes the street darker here than the clean plate has it.
        const float light = linear16[picture.rgb[i * 3 + c]] - (1.0f - there) * linear16[clean.rgb[i * 3 + c]];
        alone->rgb[i * 3 + c] = LinearToSrgb16(std::max(0.0f, light) * inv_there, srgb16);
      }
    }
  });
  for (int ring = 0; ring < kBeyondTheEdge; ++ring) {
    const std::vector<uint8_t> before = theirs;
    OverRows(matte.height, [&](uint32_t first, uint32_t last) {
      for (int y = static_cast<int>(first); y < static_cast<int>(last); ++y) {
        for (int x = 0; x < w; ++x) {
          const size_t i = static_cast<size_t>(y) * w + x;
          if (before[i]) continue;
          uint32_t sum[3] = {0, 0, 0}, n = 0;
          for (int ny = std::max(0, y - 1); ny <= std::min(h - 1, y + 1); ++ny) {
            for (int nx = std::max(0, x - 1); nx <= std::min(w - 1, x + 1); ++nx) {
              const size_t at = static_cast<size_t>(ny) * w + nx;
              if (!before[at]) continue;
              for (int c = 0; c < 3; ++c) sum[c] += alone->rgb[at * 3 + c];
              ++n;
            }
          }
          if (!n) continue;
          for (int c = 0; c < 3; ++c) alone->rgb[i * 3 + c] = static_cast<uint16_t>(sum[c] / n);
          theirs[i] = 1;
        }
      }
    });
  }
  return true;
}

bool LayOnGreen(const Plane& matte, Picture16* alone) {
  if (!Fits(*alone, matte)) return false;
  const float* linear16 = Linear16Table();
  const uint16_t* srgb16 = Coded16Table();
  uint16_t green[3];
  float light[3];
  for (int c = 0; c < 3; ++c) {
    green[c] = static_cast<uint16_t>(kGreenScreen[c] * 257);
    light[c] = linear16[green[c]];
  }
  OverRows(matte.height, [&](uint32_t first, uint32_t last) {
    for (size_t i = static_cast<size_t>(first) * matte.width, end = static_cast<size_t>(last) * matte.width; i < end; ++i) {
      const float there = matte.value[i];
      uint16_t* to = &alone->rgb[i * 3];
      if (there >= kWhole) continue;
      if (there <= kNone) {
        to[0] = green[0];
        to[1] = green[1];
        to[2] = green[2];
      } else {
        for (int c = 0; c < 3; ++c) to[c] = LinearToSrgb16(there * linear16[to[c]] + (1.0f - there) * light[c], srgb16);
      }
    }
  });
  return true;
}

double MovedApart(double seconds, double crept) {
  const double moved = seconds - crept;
  return moved > 0.004 ? moved : 0;
}

void BendPlane(float fisheye, bool portrait, bool nearest, Plane* plane) {
  fisheye = std::clamp(fisheye, 0.0f, 1.0f);
  if (fisheye <= 0.001f || !Fits(*plane)) return;
  const uint32_t w = plane->width, h = plane->height;
  // As GradePicture has it.
  const float ratio = portrait ? (static_cast<float>(w) / h) * (16.0f / 9.0f) : 1.0f;
  const float scale_x = std::max(ratio, 1.0f), scale_y = std::max(1.0f / ratio, 1.0f);
  const float aspect = portrait ? (9.0f / 16.0f) : std::max(0.1f, static_cast<float>(w) / static_cast<float>(h));
  const Plane source = *plane;
  OverRows(h, [&](uint32_t first, uint32_t last) {
    for (uint32_t y = first; y < last; ++y) {
      for (uint32_t x = 0; x < w; ++x) {
        const float u = ((x + 0.5f) / w - 0.5f) * scale_x + 0.5f, v = ((y + 0.5f) / h - 0.5f) * scale_y + 0.5f;
        float wu = u, wv = v;
        FisheyeWarp(u, v, fisheye, aspect, &wu, &wv);
        const double px = ((wu - 0.5f) / scale_x + 0.5) * w, py = ((wv - 0.5f) / scale_y + 0.5) * h;
        float& to = plane->value[static_cast<size_t>(y) * w + x];
        if (nearest) {
          to = source.value[static_cast<size_t>(std::clamp(py, 0.0, h - 1.0)) * w + static_cast<size_t>(std::clamp(px, 0.0, w - 1.0))];
        } else {
          to = PlaneAt(source, px, py);
        }
      }
    }
  });
}

void ShrinkPlane(const Plane& plane, uint32_t out_width, uint32_t out_height, bool nearest, Plane* out) {
  out->width = out_width;
  out->height = out_height;
  out->value.assign(static_cast<size_t>(out_width) * out_height, 0.0f);
  if (!Fits(plane) || !out_width || !out_height) return;
  const double scale = std::min(double(plane.width) / out_width, double(plane.height) / out_height);
  const std::vector<Cover> across = Covers(plane.width, out_width, scale), down = Covers(plane.height, out_height, scale);
  OverRows(out_height, [&](uint32_t first, uint32_t last) {
    for (uint32_t oy = first; oy < last; ++oy) {
      const Cover& cy = down[oy];
      for (uint32_t ox = 0; ox < out_width; ++ox) {
        const Cover& cx = across[ox];
        float& to = out->value[static_cast<size_t>(oy) * out_width + ox];
        if (nearest) {
          const size_t y = std::min<size_t>(cy.first + cy.weights.size() / 2, plane.height - 1);
          to = plane.value[y * plane.width + std::min<size_t>(cx.first + cx.weights.size() / 2, plane.width - 1)];
          continue;
        }
        double sum = 0, total = 0;
        for (size_t j = 0; j < cy.weights.size(); ++j) {
          const float* line = plane.value.data() + (cy.first + j) * plane.width + cx.first;
          for (size_t i = 0; i < cx.weights.size(); ++i) {
            sum += cy.weights[j] * cx.weights[i] * line[i];
            total += cy.weights[j] * cx.weights[i];
          }
        }
        if (total > 0) to = static_cast<float>(sum / total);
      }
    }
  });
}

}  // namespace gta6d
