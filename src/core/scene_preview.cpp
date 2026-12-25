#include "core/scene_preview.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

#include "core/export_settings.h"
#include "core/ram_preview.h"

namespace gta6d {
namespace {

constexpr char kMagic[8] = {'G', '6', 'P', 'V', 'I', 'E', 'W', '1'};

struct Header {
  char magic[8];
  uint32_t width;
  uint32_t height;
  uint32_t frames;
  uint32_t milliseconds;
};
static_assert(sizeof(Header) == kPreviewHeader, "it is a file's");

}  // namespace

void PreviewSize(uint32_t picture_width, uint32_t picture_height, uint32_t* width, uint32_t* height) {
  const double aspect = picture_height ? static_cast<double>(picture_width) / picture_height : 16.0 / 9.0;
  // Upright pictures (a phone's) are kept no higher than wide ones, and none wider than four screens side by side.
  *height = kPreviewHeight;
  *width = 4 * std::clamp<uint32_t>(static_cast<uint32_t>(std::lround(kPreviewHeight * aspect / 4)), 1, kPreviewHeight * 2);
}

int PreviewGap(int length, double fps) {
  const int by_rate = static_cast<int>(std::lround(fps / kPreviewRate));
  const int by_room = (std::max(1, length) + kPreviewFramesMost - 1) / kPreviewFramesMost;
  return std::max({1, by_rate, by_room});
}

int PreviewFrameAt(const ScenePreview& preview, double since) {
  const int count = static_cast<int>(preview.frames.size());
  if (count < 2 || !(since > 0)) return count ? 0 : -1;
  // As fast as the scene is, a long one sooner; never so slow that it looks like stills.
  const double plays = std::clamp(preview.seconds, count / 24.0, kPreviewPlaysMost);
  const double at = std::fmod(since, plays + 0.5);
  return std::min(count - 1, static_cast<int>(at / plays * count));
}

std::string PreviewBytes(const ScenePreview& preview) {
  const size_t each = Bc1ByteSize(preview.width, preview.height);
  std::string bytes;
  if (!each) return bytes;
  Header header{};
  std::memcpy(header.magic, kMagic, sizeof(kMagic));
  header.width = preview.width;
  header.height = preview.height;
  header.milliseconds = static_cast<uint32_t>(std::lround(std::clamp(preview.seconds, 0.0, 1e6) * 1000));
  for (const Bc1Frame& frame : preview.frames) header.frames += frame && frame->size() == each;
  bytes.reserve(sizeof(header) + each * header.frames);
  bytes.append(reinterpret_cast<const char*>(&header), sizeof(header));
  for (const Bc1Frame& frame : preview.frames) {
    if (frame && frame->size() == each) bytes.append(reinterpret_cast<const char*>(frame->data()), each);
  }
  return bytes;
}

bool ReadPreview(std::string_view bytes, ScenePreview* preview, std::string* error) {
  Header header{};
  if (bytes.size() < sizeof(header) || std::memcmp(bytes.data(), kMagic, sizeof(kMagic)) != 0) {
    *error = "it is no preview";
    return false;
  }
  std::memcpy(&header, bytes.data(), sizeof(header));
  const size_t each = header.width <= 4096 && header.height <= 4096 ? Bc1ByteSize(header.width, header.height) : 0;
  if (!each || header.frames == 0 || header.frames > 1024 || bytes.size() != sizeof(header) + each * header.frames) {
    *error = "it is not whole";
    return false;
  }
  ScenePreview read;
  read.width = header.width;
  read.height = header.height;
  read.seconds = header.milliseconds / 1000.0;
  const uint8_t* from = reinterpret_cast<const uint8_t*>(bytes.data()) + sizeof(header);
  for (uint32_t i = 0; i < header.frames; ++i, from += each) {
    read.frames.push_back(std::make_shared<const std::vector<uint8_t>>(from, from + each));
  }
  *preview = std::move(read);
  return true;
}

bool FindStill(std::string_view header_bytes, StillPlace* place) {
  Header header{};
  if (header_bytes.size() < sizeof(header) || std::memcmp(header_bytes.data(), kMagic, sizeof(kMagic)) != 0) return false;
  std::memcpy(&header, header_bytes.data(), sizeof(header));
  const size_t each = header.width <= 4096 && header.height <= 4096 ? Bc1ByteSize(header.width, header.height) : 0;
  if (!each || header.frames == 0 || header.frames > 1024) return false;
  *place = StillPlace{sizeof(header) + static_cast<uint64_t>(each) * (header.frames / 2), each, header.width, header.height};
  return true;
}

std::vector<uint8_t> StillOf(const std::string& frame, uint32_t width, uint32_t height) {
  std::vector<uint8_t> rgba, rgb, still;
  if (!DecodeBc1ToRgba(reinterpret_cast<const uint8_t*>(frame.data()), frame.size(), width, height, &rgba)) return still;
  rgb.resize(rgba.size() / 4 * 3);
  for (size_t i = 0, n = rgba.size() / 4; i < n; ++i) std::memcpy(&rgb[i * 3], &rgba[i * 4], 3);
  std::vector<uint8_t> small;
  ShrinkRgb(rgb.data(), width, height, width, kStillWidth, kStillHeight, &small);
  rgba.assign(static_cast<size_t>(kStillWidth) * kStillHeight * 4, 255);
  for (size_t i = 0, n = rgba.size() / 4; i < n; ++i) std::memcpy(&rgba[i * 4], &small[i * 3], 3);
  if (!EncodeBc1FromSurface(rgba.data(), kStillWidth * 4, kStillWidth, kStillHeight, kDxgiFormatR8G8B8A8Unorm, &still)) still.clear();
  return still;
}

void PutStill(const std::vector<uint8_t>& still, int place, std::vector<uint8_t>* sheet) {
  constexpr size_t kBlock = 8, kRow = kStillWidth / 4 * kBlock, kSheetRow = kStillSheetWidth / 4 * kBlock, kRows = kStillHeight / 4;
  sheet->resize(Bc1ByteSize(kStillSheetWidth, kStillSheetHeight));
  if (place < 0 || place >= kStills || still.size() != kRow * kRows) return;
  uint8_t* to = sheet->data() + (place / kStillsAcross) * kRows * kSheetRow + (place % kStillsAcross) * kRow;
  for (size_t row = 0; row < kRows; ++row) std::memcpy(to + row * kSheetRow, still.data() + row * kRow, kRow);
}

void StillUv(int place, float from[2], float to[2]) {
  const float x = static_cast<float>(place % kStillsAcross * kStillWidth), y = static_cast<float>(place / kStillsAcross * kStillHeight);
  from[0] = (x + 0.5f) / kStillSheetWidth;
  from[1] = (y + 0.5f) / kStillSheetHeight;
  to[0] = (x + kStillWidth - 0.5f) / kStillSheetWidth;
  to[1] = (y + kStillHeight - 0.5f) / kStillSheetHeight;
}

std::string PreviewPathOf(const std::string& film_path) {
  if (film_path.empty()) return {};
  const std::filesystem::path film = std::filesystem::u8path(film_path);
  return film.parent_path().u8string() + "\\Previews\\" + film.stem().u8string() + ".preview";
}

void PreviewReel::Begin(uint64_t document, int shot, int gap) {
  if (document == document_ && shot == shot_ && gap == gap_) return;
  document_ = document;
  shot_ = shot;
  gap_ = gap;
  last_slot_ = -1;
  frames_.clear();
}

bool PreviewReel::Wants(uint64_t document, int shot, int frame, int gap, int* slot) {
  if (frame < 0 || gap < 1) return false;
  Begin(document, shot, gap);
  *slot = frame / gap;
  if (*slot == last_slot_) return false;
  last_slot_ = *slot;
  return true;
}

void PreviewReel::Take(uint64_t document, int shot, int gap, int slot, uint32_t width, uint32_t height, Bc1Frame bc1) {
  // It comes some frames after it was asked for: another film may be open by then.
  if (document != document_ || shot != shot_ || gap != gap_ || !bc1 || bc1->size() != Bc1ByteSize(width, height)) return;
  if (width != width_ || height != height_) frames_.clear();   // the window has another shape now
  width_ = width;
  height_ = height;
  frames_[slot] = std::move(bc1);
}

ScenePreview PreviewReel::Of(uint64_t document, int shot, int first, int last, double fps) const {
  ScenePreview out;
  if (document != document_ || shot != shot_ || gap_ < 1 || last < first) return out;
  for (auto at = frames_.lower_bound(first / gap_); at != frames_.end() && at->first <= last / gap_; ++at) out.frames.push_back(at->second);
  if (out.frames.empty()) return out;
  out.width = width_;
  out.height = height_;
  // Played only partly: as long as that part.
  const int slots = last / gap_ - first / gap_ + 1;
  out.seconds = fps > 0 ? (last - first + 1) / fps * static_cast<double>(out.frames.size()) / slots : 0;
  return out;
}

void PreviewReel::Fill(uint64_t document, int shot, int first, int gap, const ScenePreview& preview) {
  if (gap < 1 || preview.frames.empty()) return;
  Begin(document, shot, gap);
  frames_.clear();
  width_ = preview.width;
  height_ = preview.height;
  for (size_t i = 0; i < preview.frames.size(); ++i) frames_[first / gap + static_cast<int>(i)] = preview.frames[i];
}

void PreviewTaker::Take(const uint8_t* rgb, const uint16_t* deep, uint32_t width, uint32_t height, uint32_t stride) {
  uint32_t w = 0, h = 0;
  if ((!rgb && !deep) || !width || !height) return;
  PreviewSize(width, height, &w, &h);
  if (w > width || h > height) return;   // smaller than a preview: nobody makes such a video
  if (!frames_.empty() && (w != width_ || h != height_)) return;
  width_ = w;
  height_ = h;
  std::vector<uint8_t> small;
  if (rgb) {
    ShrinkRgb(rgb, width, height, stride, w, h, &small);
  } else {
    std::vector<uint16_t> small_deep;
    ShrinkRgb16(deep, width, height, stride, w, h, &small_deep);
    small.resize(small_deep.size());
    for (size_t i = 0; i < small.size(); ++i) small[i] = static_cast<uint8_t>((small_deep[i] * 255u + 32767u) / 65535u);
  }
  if (small.size() != static_cast<size_t>(w) * h * 3) return;
  std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4, 255);
  for (size_t i = 0, n = static_cast<size_t>(w) * h; i < n; ++i) std::memcpy(&rgba[i * 4], &small[i * 3], 3);
  auto bc1 = std::make_shared<std::vector<uint8_t>>();
  if (EncodeBc1FromSurface(rgba.data(), static_cast<size_t>(w) * 4, w, h, kDxgiFormatR8G8B8A8Unorm, bc1.get())) frames_.push_back(std::move(bc1));
}

ScenePreview PreviewTaker::Made() const {
  ScenePreview out;
  out.width = width_;
  out.height = height_;
  out.seconds = seconds_;
  out.frames = frames_;
  return out;
}

}  // namespace gta6d
