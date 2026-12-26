#include "core/overlay_tracks.h"

#include <algorithm>
#include <cctype>

#include "core/file_names.h"
#include "core/film.h"
#include "core/over_rows.h"

namespace gta6d {

namespace {

constexpr size_t kLongestTitle = 32;   // bytes of a title in a file's name

// The places of values in the shader's order (core/overlay_kinds.cpp).
constexpr int kDustFlicker = 6, kWavesFollow = 7, kPaperTorn = 4, kPaperCopy = 5, kScopeAround = 4, kScopeGlass = 6, kScopeZoom = 7;

// A title as it is in a file's name: no dot, so that an end like .mp4 is never a part of it.
std::string InAName(const std::string& title) {
  std::string name = SafeFileName(title);
  std::replace(name.begin(), name.end(), '.', ' ');
  if (name.size() > kLongestTitle) {
    size_t end = kLongestTitle;
    while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) --end;   // never within a letter
    name.resize(end);
  }
  while (!name.empty() && name.back() == ' ') name.pop_back();
  return name;
}

bool Shows(const Shot& shot, int id, double frame) {
  int below = 0;
  for (const Overlay& overlay : shot.overlays) {
    if (OverlayStrengthAt(overlay, frame) <= 0) continue;
    if (below++ == kOverlaysAtOnce) return false;
    if (overlay.id == id) return true;
  }
  return false;
}

}  // namespace

OverlayGround GroundOf(const OverlayLook& look, std::string* says) {
  says->clear();
  // One that lays a single colour over each place.
  const OverlayGround plain = look.blend == OverlayBlend::Cover ? OverlayGround::Cut
                              : look.blend == OverlayBlend::Multiply ? OverlayGround::White : OverlayGround::Black;
  switch (look.kind) {
    case OverlayKind::FilmBurn:
    case OverlayKind::LightLeak:
    case OverlayKind::Ink:
      return plain;
    case OverlayKind::Waves:
      if (look.value[kWavesFollow] <= 0) return plain;
      *says = "its lines follow the picture under it (Follow picture)";
      return OverlayGround::None;
    case OverlayKind::Dust:
      if (look.value[kDustFlicker] > 0) *says = "the flicker of the picture";
      return OverlayGround::Cut;
    case OverlayKind::Tape:
      *says = "what it does to the picture itself: its wobble, softness and running colours";
      return OverlayGround::Cut;
    case OverlayKind::Glitch:
      *says = "it tears the picture itself";
      return OverlayGround::None;
    case OverlayKind::Paper:
      if (look.blend == OverlayBlend::Multiply && look.value[kPaperCopy] > 0) {
        *says = "it makes the picture itself a photocopy";
        return OverlayGround::None;
      }
      if (look.blend == OverlayBlend::Multiply) *says = "a little of the paper's tint";   // it leaves more of red than of blue
      return look.value[kPaperTorn] > 0 || look.blend == OverlayBlend::Multiply ? OverlayGround::Cut : plain;
    case OverlayKind::Scope:
      if (look.value[kScopeGlass] > 0 || look.value[kScopeZoom] > 1) *says = "the bend and the magnifying of its glass";
      if (look.value[kScopeAround] > 0) *says += says->empty() ? "the blur beside it" : ", and the blur beside it";
      return OverlayGround::Cut;
  }
  return OverlayGround::None;
}

std::vector<OverlayTrack> OverlayTracksOf(const Shot& shot, int first, int last) {
  std::vector<OverlayTrack> tracks;
  size_t files = 0;
  for (const Overlay& overlay : shot.overlays) {
    bool shows = false;
    const int from = std::max(first, overlay.first), end = std::min(last, overlay.first + overlay.length - 1);
    for (int frame = from; frame <= end && !shows; ++frame) shows = Shows(shot, overlay.id, frame);
    if (!shows) continue;
    OverlayTrack track;
    track.overlay = overlay;
    track.title = OverlayTitle(overlay);
    OverlayLook& look = track.overlay.look;
    ClampOverlayLook(look);
    track.ground = GroundOf(look, &track.says);
    if (track.ground != OverlayGround::None && files == kMostOverlayTracks) {
      track.ground = OverlayGround::None;
      track.says = "only " + std::to_string(kMostOverlayTracks) + " overlays get one";
    }
    if (track.ground != OverlayGround::None) {
      ++files;
      if (look.kind == OverlayKind::Dust) look.value[kDustFlicker] = 0;   // brighter than it was is nothing a file can say
      const std::string name = InAName(track.title);
      track.word = "overlay " + std::to_string(files) + (name.empty() ? "" : " " + name);
      if (track.ground != OverlayGround::Cut) track.word += std::string(" (") + OverlayBlendLabel(look.blend) + ")";
    }
    tracks.push_back(std::move(track));
  }
  return tracks;
}

OverlayLayers OverlayTrackAt(const Shot& shot, const OverlayTrack& track, double frame, int fps, float dark) {
  if (track.ground == OverlayGround::None || !Shows(shot, track.overlay.id, frame)) return {};
  Shot alone;
  alone.overlays.push_back(track.overlay);
  return OverlayLayersAt(alone, frame, fps, dark);
}

const char* BlendOf(const OverlayTrack& track) {
  if (track.ground == OverlayGround::White) return "MULTIPLY";
  if (track.ground != OverlayGround::Black) return "";
  return track.overlay.look.blend == OverlayBlend::Add ? "ADD" : "SCREEN";
}

std::string OverlayTracksNote(const std::vector<OverlayTrack>& tracks, bool without) {
  std::string note;
  for (const OverlayTrack& track : tracks) {
    if (track.says.empty() || (track.ground == OverlayGround::None) != without) continue;
    if (without) note += (note.empty() ? "" : "; ") + track.title + " has no layer, " + track.says;
    else note += (note.empty() ? "" : " ") + std::string("The layer of ") + track.title + " is without " + track.says + ".";
  }
  return note;
}

bool IsOverlayWord(const std::string& word) {
  std::string low = word;
  for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (low == kBareWord) return true;
  constexpr std::string_view kBegins = "overlay ";
  if (low.rfind(kBegins, 0) != 0 || low.find('.') != std::string::npos) return false;
  size_t at = kBegins.size();
  while (at < low.size() && low[at] >= '0' && low[at] <= '9') ++at;
  return at > kBegins.size() && (at == low.size() || low[at] == ' ');
}

std::string OverlayStillPath(const std::string& still, const std::string& word) {
  const std::string path = WithPng(still);
  return path.substr(0, path.size() - 4) + " " + word + path.substr(path.size() - 4);
}

bool CutOfOverlay(Picture16* black, const Picture16& white, Plane* cover) {
  const size_t count = static_cast<size_t>(black->width) * black->height;
  if (!count || black->width != white.width || black->height != white.height || black->rgb.size() != count * 3 || white.rgb.size() != count * 3) return false;
  cover->width = black->width;
  cover->height = black->height;
  cover->value.resize(count);
  OverRows(black->height, [&](uint32_t first, uint32_t last) {
    for (size_t i = static_cast<size_t>(first) * black->width, end = static_cast<size_t>(last) * black->width; i < end; ++i) {
      uint16_t* over_black = &black->rgb[i * 3];
      const uint16_t* over_white = &white.rgb[i * 3];
      int left = 65535;   // the least it leaves of a colour
      for (int c = 0; c < 3; ++c) left = std::min(left, std::max(0, over_white[c] - over_black[c]));
      const int covers = 65535 - left;
      cover->value[i] = static_cast<float>(covers) / 65535.0f;
      for (int c = 0; c < 3; ++c) {
        // On a middle grey it makes the middle of the two.
        const double colour = covers ? (static_cast<double>(over_black[c]) + over_white[c] - left) * 0.5 / covers : 0;
        over_black[c] = static_cast<uint16_t>(std::clamp(colour, 0.0, 1.0) * 65535.0 + 0.5);
      }
    }
  });
  return true;
}

}  // namespace gta6d
