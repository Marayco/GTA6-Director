#pragma once

// What a video export makes: which stretch of the film, at what rate and size,
// into what kind of file and how clean. A preset sets them all; the person may change any one after.
// Nothing here knows the game or a file: plugin/director.cpp makes the video, ui/export_dialog.cpp
// shows these.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/blur_plan.h"
#include "core/json.h"
#include "core/layers.h"
#include "core/look_track.h"

namespace gta6d {

enum class ExportRange {
  CameraKeys,   // the camera's path, its first key to its last
  WholeFilm,    // frame 0 to the film's last
  Custom,       // from `in` to `out`, frames of the film
};
enum class ExportFormat {
  Mp4,             // H.264 in an MP4: plays anywhere
  PngSequence,     // a folder of numbered pictures, without loss, for an editing program
  Png16Sequence,   // the same at 16 bits a channel: every shade the game drew (it draws 10)
  Sound,           // no picture: the film's sound alone, a WAV as long as the video of the same stretch
  HevcMp4,         // H.265 / HEVC in an MP4: high efficiency and 4K/8K support
  ProRes422HQ,     // Apple ProRes 422 HQ 10-bit in a MOV: high-bit-depth editing master
  Vp9WebM,         // VP9 + Opus in a WebM: open high-efficiency web video
  Gif,             // Animated GIF with optimized two-pass palette and dithering (silent)
};
enum class GifDither {
  Sierra2,         // sierra2_4a (balanced smooth gradients)
  FloydSteinberg,  // floyd_steinberg (crisp fine detail)
  Bayer,           // bayer (ordered retro pattern, compact file)
  None,            // none (flat palette quantization, no grain)
};
enum class ExportQuality { Good, High, Best };
enum class ExportPreset { Quick, Best, Editing };

inline LayerChoice EveryLayer() {
  LayerChoice all;
  for (const Layer layer : kLayers) all.Set(layer, true);
  return all;
}

struct ExportSettings {
  ExportRange range = ExportRange::CameraKeys;
  int in = 0;              // Custom: the first frame of the film
  int out = 0;             //         and the last
  int width = 0;           // Explicit dimensions when positive. Zero keeps legacy height-only exports.
  std::string folder;
  int fps = 0;             // the video's frames a second; 0: the film's own
  int height = 0;          // the video's height in pixels; 0: the picture's own (never larger than it)
  ExportFormat format = ExportFormat::Mp4;
  ExportQuality quality = ExportQuality::High;
  GifDither gif_dither = GifDither::Sierra2;
  bool hide_interface = true;   // the game's HUD off while it is made, put back after
  int settle_ms = 75;           // how long the game has to draw a frame once it is placed
  float supersample = 1.0f;     // the game draws at this many times the picture's size: 1, 1.5 or 2
  bool game_audio = true;       // in an MP4; beside the frames of a sequence, a WAV
  // Finer than the game draws it (core/render_samples.h): each frame the mean of `samples` of the game's frames,
  // the camera moved by less than a pixel between them, spread over `shutter` of the frame's time (0: none, 0.5:
  // a film camera's 180 degrees, 1: all of it), which is motion blur. kSamplesFitted: each frame of as many as what moves in it
  // asks for (core/blur_plan.h), and of one without a shutter.
  int samples = 0;
  float shutter = 0.5f;
  MotionBlurQuality blur_quality = MotionBlurQuality::High;
  bool from_look = true;   // the shutter is what the Look page's motion blur says at each frame, as the window shows it, and `shutter` is not used
  bool streaks = true;   // a light smeared by the shutter is as bright a line as on film (core/render_samples.h StreakLight)
  // Deprecated legacy field kept only for settings/CLI compatibility; fast wheels now blur naturally through the main motion blur pipeline.
  bool wheels = false;
  // Through a real lens (core/real_lens.h): each frame the mean of this many of the game's, taken from as many points of
  // the glass; 0 is the editor's own blur. They stand in for `samples` and are spread over the shutter as those are, and
  // leave the layers out: a layer is cut out by one frame's depth, which a blurred edge has none of.
  int lens = 0;
  bool separate = false;        // its layers are files of their own, in one folder with it (core/video_layers.h), with any preset
  LayerChoice layers = EveryLayer();   // which of them, while `separate`

  bool operator==(const ExportSettings& other) const {
    return range == other.range && in == other.in && out == other.out && fps == other.fps && width == other.width && folder == other.folder && height == other.height &&
           game_audio == other.game_audio && format == other.format && quality == other.quality && gif_dither == other.gif_dither && hide_interface == other.hide_interface &&
           settle_ms == other.settle_ms && supersample == other.supersample && samples == other.samples &&
           shutter == other.shutter && blur_quality == other.blur_quality && from_look == other.from_look && streaks == other.streaks && lens == other.lens && separate == other.separate && layers == other.layers;
  }
  bool operator!=(const ExportSettings& other) const { return !(*this == other); }
};

// Whether layers are made with it at all.
inline bool Separate(const ExportSettings& s) { return s.separate && s.layers.Any() && s.lens == 0 && s.format != ExportFormat::Sound; }
// Whether it is a folder of pictures, and not one file.
inline bool InFrames(const ExportSettings& s) { return s.format == ExportFormat::PngSequence || s.format == ExportFormat::Png16Sequence; }
// Whether this format preserves the 16-bit high-bit-depth rendering path (16-bit PNGs or 10-bit ProRes 422 HQ).
inline bool IsDeepFormat(const ExportSettings& s) { return s.format == ExportFormat::Png16Sequence || s.format == ExportFormat::ProRes422HQ; }
// Whether this format writes a single video/animation file through VideoWriter.
inline bool IsVideoFile(const ExportSettings& s) {
  return s.format == ExportFormat::Mp4 || s.format == ExportFormat::HevcMp4 || s.format == ExportFormat::ProRes422HQ ||
         s.format == ExportFormat::Vp9WebM || s.format == ExportFormat::Gif;
}
// Whether the codec requires even width and height (4:2:0 / 4:2:2 YUV video codecs).
inline bool NeedsEvenSize(const ExportSettings& s) {
  return s.format == ExportFormat::Mp4 || s.format == ExportFormat::HevcMp4 || s.format == ExportFormat::ProRes422HQ ||
         s.format == ExportFormat::Vp9WebM;
}
// Whether the format exposes the Good / High / Best video quality control.
inline bool HasVideoQuality(const ExportSettings& s) {
  return s.format == ExportFormat::Mp4 || s.format == ExportFormat::HevcMp4 || s.format == ExportFormat::ProRes422HQ ||
         s.format == ExportFormat::Vp9WebM;
}
// Whether the format carries an audio track (animated GIF is silent).
inline bool SupportsAudio(const ExportSettings& s) { return s.format != ExportFormat::Gif; }
// Its file's end: ".mp4", ".mov", ".webm", ".gif", ".wav"; "" for a folder of pictures.
inline const char* ExportEnd(const ExportSettings& s) {
  switch (s.format) {
    case ExportFormat::PngSequence:
    case ExportFormat::Png16Sequence: return "";
    case ExportFormat::Sound: return ".wav";
    case ExportFormat::ProRes422HQ: return ".mov";
    case ExportFormat::Vp9WebM: return ".webm";
    case ExportFormat::Gif: return ".gif";
    case ExportFormat::Mp4:
    case ExportFormat::HevcMp4:
    default: return ".mp4";
  }
}
// Whether the film is played through for its sound (core/sound_way.h).
inline bool TakesSound(const ExportSettings& s) { return (s.game_audio && SupportsAudio(s)) || s.format == ExportFormat::Sound; }

// The choices a dialog offers, best first where it matters.
inline constexpr int kExportRates[] = {24, 25, 30, 50, 60};
inline constexpr int kExportHeights[] = {720, 1080, 1440, 2160};
inline constexpr int kExportFpsLeast = 1;
inline constexpr int kExportFpsMost = 240;
inline constexpr int kExportSettleLeast = 40;
inline constexpr int kExportSettleMost = 1000;

// Supersampling: the game draws its picture at this many times its size and makes it
// smaller itself (Render.ResolutionScale, +0xF8 of the settings group, the game's own 1.0). Measured
// live 2026-12-08 at 1920 x 1030: the picture's fine detail (overlay `frame stats`) rose from
// 0.0212-0.0229 to 0.0257 at 1.5x and to 0.0288-0.0298 at 2x, foliage visibly crisper; the game drew
// about 50 frames a second at 1x, 11 at 1.5x and 5 at 2x while it lasted.
inline constexpr float kSupersamples[] = {1.0f, 1.5f, 2.0f};
// The supersample offered nearest `value`.
float NearestSupersample(float value);
// One of those offered, from "1", "1.5", "2" (or with an x after it). False for anything else.
bool ParseSupersample(std::string_view text, float* out);
// Frames a second the game draws at a supersample, for estimates only. GTA VI draws 30 at its own
// size (measured 2026-12-15 under Vodka: 29.7 to 30.0) and is not drawn larger yet; the figures above
// 1x are the ones measured where the editor came from.
double ExpectedPresentRate(float supersample);
// The rate an estimate counts on: `expected`, or what the game does at this moment (0 when it is not known) where that is
// slower, as on a PC that has other work. Never faster: a menu's rate is not that of a full street.
double SlowerRate(double expected, double now);
// Seconds a frame takes to be read once it is drawn. The next is often waited for, to see that its light stands still.
double ReadingSeconds(double rate);
// Frames the game is given to draw after the supersample changes before a frame is taken: it makes
// its buffers again (the first frame came 1-2.5 s later) and its anti-aliasing gathers a history.
inline constexpr int kSupersampleSettleFrames = 10;
// Frames the game draws for each frame of a video, at least, after the camera was placed: so that a
// slow picture (5 frames a second at 2x) is never taken before it shows the new place.
inline constexpr int kExportFramesEach = 3;

// A frame made of several (ExportSettings::samples): what each takes. The game's picture is about three presents
// behind the camera it is given, so a sample waits for kSampleFrames of them; before
// the first, the world is moved on to the frame's moment and the camera put there, kOpeningFrames.
inline constexpr int kSamplesFitted = 0;
inline constexpr int kSampleChoices[] = {kSamplesFitted, 4, 8, 16};
inline constexpr int kMostVideoSamples = 32;
inline constexpr int kSampleFrames = 3;
inline constexpr int kOpeningFrames = 4;
// About so many a frame has where they are fitted to what moves, for the time it takes: where nothing drives, and where something does
// (a car beside the camera has 5 to 15). The video's own numbers are not known before it is made.
inline constexpr int kFittedUsual = 4;
inline constexpr int kFittedDriving = 9;
// The shutter Export video's window offers: a film camera's, and one that never closes.
inline constexpr int kFilmDegrees = 180;
inline constexpr int kStrongDegrees = 360;
// The shutter as degrees of a film camera's (180: half the frame's time), and back.
inline float ShutterOfDegrees(int degrees) { return static_cast<float>(degrees < 0 ? 0 : degrees > 360 ? 360 : degrees) / 360.0f; }
inline int DegreesOfShutter(float shutter) { return static_cast<int>(shutter * 360.0f + 0.5f); }
// The shutter of a shot with fast wheels (ExportSettings::wheels): open for half of the frame's time.
inline constexpr float kWheelShutter = 0.5f;
// The Look page's motion blur is a part of a frame's time (0..1), as the shutter is: 50 % is a film camera's 180 degrees. The most a
// shot asks for: `still` without keys of it.
float MostLookBlur(float still, const std::vector<LookKey>& keys);
// With the shutter that Look's motion blur (`most` of it, MostLookBlur) stands for in place of `from_look`. Everything below is asked
// of settings that have been through this.
inline ExportSettings WithLook(ExportSettings s, float most) {
  if (s.from_look) s.shutter = most;
  s.from_look = false;
  return s;
}
// Whether a frame is smeared by an open shutter: one of the game's alone is a moment.
inline bool Blurred(const ExportSettings& s) { return s.shutter > 0.0f && (s.samples != 1 || s.lens > 0 || Separate(s)); }
// Whether the frames are made of several: without that each is the game's frame as it is.
inline bool Sampled(const ExportSettings& s) { return s.samples > 1 || Blurred(s) || s.lens > 0 || Separate(s); }
// Whether each frame has its own number of them. With layers all have the same: what is cut out is kept by the sample.
inline bool Fitted(const ExportSettings& s) { return s.samples == kSamplesFitted && Blurred(s) && s.lens == 0 && !Separate(s); }
// Fast wheels now receive motion blur naturally through the unified motion blur pipeline when enabled.
inline bool OpensForWheels(const ExportSettings&) { return false; }
// The game's frames in each of the video's: with layers no fewer than their edges are made of, so that the two are one. Where they
// are Fitted, about so many: `drives` as in ExportSource.
int VideoSamples(const ExportSettings& settings, bool drives = false);

// A preset sets the file, its quality, how long each frame settles and the interface; the stretch,
// the rate and the size stay the person's.
void ApplyPreset(ExportPreset preset, ExportSettings* settings);
// An end of one's own stretch moved to `frame`, in a film whose last frame is `last`: the other end goes before it, so that
// there is always a frame or more between them.
void MoveCustomIn(ExportSettings* settings, int frame, int last);
void MoveCustomOut(ExportSettings* settings, int frame, int last);
// Whether H.264 has room for a picture of this size: 36,864 blocks of 16 x 16 (level 5.2), as 4096 x 2304 or 5120 x 1440.
// Windows' encoders refuse more.
bool FitsH264(uint32_t width, uint32_t height);
// The preset these settings are, or false when they are one's own.
bool PresetOf(const ExportSettings& settings, ExportPreset* out);

const char* ExportPresetName(ExportPreset preset);     // "Quick", "Best", "For editing"
const char* ExportRangeName(ExportRange range);        // "camera", "film", "custom": as commands and files say
const char* ExportFormatName(ExportFormat format);     // "mp4", "h265", "prores", "webm", "gif", "png", "png16", "wav"
const char* ExportFormatLabel(ExportFormat format);    // human-readable label for queue/status
const char* ExportQualityName(ExportQuality quality);  // "good", "high", "best"
const char* GifDitherName(GifDither dither);           // "sierra", "floyd", "bayer", "none"

// What the film is, for a plan.
struct ExportSource {
  int film_fps = 60;
  double film_speed = 1.0;           // the film's speed: 0.25 makes a video four times as long
  int film_length = 0;               // frames
  std::vector<int> camera_keys;      // the camera in use's keys, ascending
  std::vector<SpeedKey> speed_keys;  // the shot's speed ramp, for how many frames the video has; empty for none
  uint32_t picture_width = 0;        // the game's picture, 0 when it is not known
  uint32_t picture_height = 0;
  bool portrait = false;            // the selected camera uses a 9:16 viewfinder
  bool viewfinder = false;          // and a phone's viewfinder is drawn over it: not taken through a real lens
  float look_blur = 0;              // the most the shot asks for of the Look page's motion blur (MostLookBlur)
  bool drives = false;              // a vehicle drives in it: its pictures are made of more of the game's frames
  double rate = 0;                  // frames a second the game draws at this moment, 0 when it is not known: for the time it takes
};

// What will be made.
struct ExportPlan {
  bool ok = false;
  std::string problem;     // why not, in words a person can act on, when !ok
  int first = 0;           // the film's frames the video goes from
  int last = 0;            // and to
  int fps = 0;             // the video's rate
  double step = 1.0;       // frames of the film between two frames of the video
  int frames = 0;          // of the video
  uint32_t width = 0;      // the video's size (even for an MP4), 0 when the picture is not known
  uint32_t height = 0;
  double seconds = 0;      // the video's length
  double estimate = 0;     // seconds it should take to make
  std::string layers;      // the files beside it: "depth and matte"; empty without
  bool lens = false;       // its frames are taken through a real lens
  bool sound = false;      // it is the film's sound alone
};
ExportPlan PlanExport(const ExportSettings& settings, const ExportSource& source);

// The band along the timeline's ruler that shows the stretch an export makes:
// shown while the export window is open and whenever the range is one's own; its frames inside the
// film; `ok` when the plan can be made.
struct ExportBand {
  bool shown = false;
  bool ok = false;
  int first = 0;
  int last = 0;
};
ExportBand BandOf(const ExportSettings& settings, const ExportPlan& plan, int film_length, bool window_open);

// "1920 x 1080, 30 fps, 4.1 s, 124 frames: about 15 s to make", or the problem.
std::string ExportSummary(const ExportPlan& plan);

// One option of `video export key=value ...`: range=camera|film|custom, in=<frame>, out=<frame>,
// fps=<1-240|film>, height=<pixels|picture>, format=mp4|png|png16, quality=good|high|best,
// interface=hide|show, settle=<ms>, supersample=1|1.5|2, samples=auto|<1-32>, lens=off|<32-256>,
// blur=look|off|<degrees of a film camera's shutter, 0-360>, streaks=on|off, wheels=on|off,
// layers=none|all|<some of depth,green,matte,clean,overlays> (none: `separate` off), depth-far=<metres>, who=all|<items>,
// preset=quick|best|editing (sets them all, so it comes first).
// False with a reason when the key or the value is not one.
bool ApplyExportOption(std::string_view key, std::string_view value, ExportSettings* settings, std::string* error);

// The settings as the editor keeps them in settings.json ("export"), and read back: what the value
// does not say, or says wrongly, stays as it was.
json::Value ExportSettingsValue(const ExportSettings& settings);
void ReadExportSettings(const json::Value& value, ExportSettings* settings);
// The editor's own, read from a file written before a video had its blur without being asked: what was the default then, and what the
// better presets had, is the default now. What somebody chose themselves stays. (Not for a video that waits in the queue.)
void TakeUpTheBlur(const json::Value& value, ExportSettings* settings);

// The size of a frame of `width` x `height` made `height_wanted` high (0: as it is), never larger
// than it is, the width kept in proportion; both even when `even`.
void ExportSize(uint32_t width, uint32_t height, int height_wanted, bool even, uint32_t* out_width, uint32_t* out_height);

// For each pixel of a new row (or column) of `to`, the old ones of `from` it covers and how much of each; `scale` old
// pixels to a new one, the same middle.
struct Cover {
  uint32_t first = 0;
  std::vector<double> weights;
};
std::vector<Cover> Covers(uint32_t from, uint32_t to, double scale);

// A picture (red, green, blue, 8 bits each, rows top to bottom, `stride` pixels to a row) made
// smaller: each pixel of the new one is the mean of the part of the old one it covers, taken in
// linear light (so that a fine pattern of light and dark keeps its brightness).
void ShrinkRgb(const uint8_t* rgb, uint32_t width, uint32_t height, uint32_t stride, uint32_t out_width, uint32_t out_height,
               std::vector<uint8_t>* out);

// The same at 16 bits a channel.
void ShrinkRgb16(const uint16_t* rgb, uint32_t width, uint32_t height, uint32_t stride, uint32_t out_width,
                 uint32_t out_height, std::vector<uint16_t>* out);

// A channel of the game's picture as 16 bits: 10 bits (its R10G10B10A2 buffer) or 8, black 0 and
// white 65535, each shade on its own value (narrowed to 10 bits again it is what it was).
inline uint16_t Widen10(uint32_t value) {
  return static_cast<uint16_t>(((value & 1023u) * 65535u + 511u) / 1023u);
}
inline uint16_t Widen8(uint8_t value) { return static_cast<uint16_t>(value * 257u); }

// A 16-bit picture (`stride` pixels to a row) as 8 bits a channel, rounded, `width` pixels to a row.
void NarrowRgb16(const uint16_t* rgb, uint32_t width, uint32_t height, uint32_t stride, std::vector<uint8_t>* out);

// Where a saved file or folder of frames went, for its note: "in <shown>" when it lies right in
// `folder` (the editor's own, e.g. Documents\GTA6 Director\Stills; case and slashes ignored) or is a
// bare name, "in <shown>\Shot" in a folder in there, otherwise "in " + the folder that holds it.
std::string SavedWhere(const std::string& path, const std::string& folder, const std::string& shown);

// What is said of a video that failed (`why`) after `written` of its `frames`. `finished`: what was written plays, or is
// a folder of pictures; an MP4 that could not be finished plays nowhere and is not kept. `file`: its name, empty when it
// is not the person's to look for (a queue's, which is made again).
std::string FailedVideoNote(bool png, int written, int frames, const std::string& why, const std::string& file, bool finished);

}  // namespace gta6d
