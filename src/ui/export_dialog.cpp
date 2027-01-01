// Video delivery settings. The output dimensions are independent of the editor window.
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iterator>
#include <string>
#include <vector>

#include "core/export_settings.h"
#include "core/camera_transfer.h"
#include "core/handheld.h"
#include "core/layers.h"
#include "core/file_names.h"
#include "core/still_settings.h"
#include "core/video_writer.h"
#include "ui/director_ui.h"
#include "ui/files.h"

namespace gta6d::ui {

namespace {

// Motion blur temporal sampling quality (Export) and preview tap budget (Look).
constexpr Choice kBlurQualities[] = {
    {0.0f, "Low", "Fast export with lighter temporal sampling (up to 8 samples/frame)"},
    {1.0f, "Medium", "Balanced speed and smoothness (up to 16 samples/frame)"},
    {2.0f, "High", "Cinematic adaptive sampling for camera, actors and fast wheels (up to 32 samples/frame)"},
    {3.0f, "Maximum", "Highest temporal sampling accuracy for close-up spoked wheels, burnouts and fast pans"},
};
// In core/layers.h kLayers' order.
constexpr Choice kVideoLayers[] = {
    {0, "Depth", "How far everything is, a folder of 16-bit PNGs: black at the camera and white at the distance chosen below, which a "
                 "text file in it says. Glass, smoke, rain and fine hair are not in it"},
    {1, "Green screen", "The people and vehicles alone, cut out on green. The edges are sharp: for a clean cut turn depth of field "
                        "off, or focus on them. The film is gone through once more for it"},
    {2, "Matte", "White where the people and vehicles are, black elsewhere. Its edges are sharp, and glass, smoke, rain and fine "
                 "hair are not in it. The film is gone through once more for it"},
    {3, "Clean plate", "The video without the people and vehicles, and without their shadows. Smoke stays. The film is gone through "
                       "once more for it"},
    {4, "Overlays", "Each of the film's overlays alone, and the video without them. One that ends in (Screen), (Add) or (Multiply) is laid "
                    "over that video in this way; any other is a folder of PNGs that are see-through where it covers nothing."},
};
static_assert(std::size(kVideoLayers) == std::size(kLayers));
constexpr Choice kLensFrames[] = {
    {0, "Off", "The editor's own blur, made of each picture and its depth"},
    {32, "32", "The blur of a real lens: each frame of the video is made of 32 of the game's, taken from as many points of its "
               "glass. What is behind a blurred edge shows through it, as in a camera. For a light blur"},
    {64, "64", "Of 64 of the game's frames: smoother, twice as slow"},
    {128, "128", "Of 128 of the game's frames: for a very wide blur"},
};
constexpr Choice kNoLens[] = {{0, "Off", "Not with the phone's viewfinder: it is drawn into every frame, and the lens would blur it"}};
constexpr Choice kRanges[] = {
    {0, "Camera keys", "The camera's path, from its first key to its last"},
    {1, "Whole film", "From the film's first frame to its last"},
    {2, "Custom", "From one frame to another of your own"},
};
const std::vector<DropdownOption> kFormatOptions = {
    {static_cast<int>(ExportFormat::Mp4), "H.264 MP4", "Plays anywhere"},
    {static_cast<int>(ExportFormat::HevcMp4), "H.265 MP4 (HEVC)", "Smaller files, 4K/8K"},
    {static_cast<int>(ExportFormat::ProRes422HQ), "ProRes 422 HQ (MOV)", "10-bit editing master"},
    {static_cast<int>(ExportFormat::Vp9WebM), "VP9 (WebM)", "Web video + Opus audio"},
    {static_cast<int>(ExportFormat::Gif), "Animated GIF", "Optimized palette, silent"},
    {static_cast<int>(ExportFormat::PngSequence), "PNG frames", "Lossless 8-bit sequence"},
    {static_cast<int>(ExportFormat::Png16Sequence), "PNG 16-bit", "Lossless 16-bit for grading"},
    {static_cast<int>(ExportFormat::Sound), "Sound (WAV)", "48 kHz stereo audio only"},
};
constexpr Choice kQualities[] = {
    {0, "Good", "A small file"},
    {1, "High", "Film grain and fine ground keep their detail"},
    {2, "Best", "As clean as the encoder gets it: a large file"},
};
constexpr Choice kGifDithers[] = {
    {0, "Sierra", "Smooth balanced gradients (sierra2_4a)"},
    {1, "Floyd", "Crisp fine detail (Floyd-Steinberg)"},
    {2, "Bayer", "Ordered pattern, compact file"},
    {3, "None", "Flat quantized palette, zero grain"},
};
const std::vector<DropdownOption> kSizes = {
    {720, "1280 x 720", "HD"}, {1080, "1920 x 1080", "Full HD"},
    {1440, "2560 x 1440", "QHD"}, {2160, "3840 x 2160", "4K UHD"}, {-1, "Custom", "Width and height"}};
const std::vector<DropdownOption> kPortraitSizes = {
    {720, "720 x 1280", "HD"}, {1080, "1080 x 1920", "Full HD"},
    {1440, "1440 x 2560", "QHD"}, {2160, "2160 x 3840", "4K UHD"}, {-1, "Custom", "9:16 dimensions"}};
int StandardHeight(int w, int h) {
  for (int height : kExportHeights) if (height == h && w == h * 16 / 9) return h;
  return -1;
}

ExportRange RangeOf(float value) {
  return value > 1.5f ? ExportRange::Custom : value > 0.5f ? ExportRange::WholeFilm : ExportRange::CameraKeys;
}
float ValueOf(ExportRange range) {
  return range == ExportRange::Custom ? 2.0f : range == ExportRange::WholeFilm ? 1.0f : 0.0f;
}

// The layers `settings` asks for that can be made here now, `overlays`: the film has some. The others stay chosen, and the
// video's own answer says what is missing.
LayerChoice LayersOf(const VideoNow& video, const ExportSource& source, bool overlays, ExportSettings settings) {
  if (source.viewfinder) settings.lens = 0;
  if (!Separate(settings) || !video.can_layer || !video.finer) return {};
  LayerChoice layers = settings.layers;
  if (!video.no_depth.empty()) layers.depth = layers.green = layers.matte = false;
  if (!overlays) layers.overlays = false;
  return layers;
}

}  // namespace

void DirectorUi::OpenExportDialog() {
  if (phone_take_.active()) {
    doc_->Stop();  // the next editor frame finishes the take before opening export
    return;
  }
  if (phone_take_.armed()) phone_take_.Cancel();
  const VideoNow video = host_->VideoState();
  if (!video.can) {
    Notify("A video cannot be made here yet.", 2);
    return;
  }
  if (video.busy) return;
  if (export_open_) {   // the menu or the action again closes it, as the browser's does
    export_open_ = false;
    return;
  }
  custom_size_ = settings_.video.width > 0 && StandardHeight(settings_.video.width, settings_.video.height) < 0;
  transpose_custom_size_ = settings_.video.width >= settings_.video.height;
  const int fps = settings_.video.fps;
  custom_rate_ = fps != 0 && fps != 24 && fps != 25 && fps != 30 && fps != 50 && fps != 60 && fps != 120 && fps != 240;
  const Item* camera = Camera();
  export_phone_range_ = camera && IsPhoneTake(*camera);
  export_open_ = true;
  export_focus_ = true;
}

ExportSource DirectorUi::ExportSourceNow() const {
  ExportSource source;
  source.film_fps = std::max(1, doc_->film().fps);
  source.film_speed = doc_->speed();
  source.film_length = doc_->shot().length;
  source.speed_keys = doc_->shot().speed_keys;
  const bool look_blur_on = host_->Has(Knob::LookMotionBlurOn) ? host_->Get(Knob::LookMotionBlurOn) > 0.5f : true;
  source.look_blur = look_blur_on
                         ? MostLookBlur(host_->Has(Knob::LookMotionBlur) ? host_->Get(Knob::LookMotionBlur) / 100.0f : 0.0f,
                                        doc_->shot().motion_blur_keys)
                         : 0.0f;
  source.drives = std::any_of(doc_->shot().items.begin(), doc_->shot().items.end(),
                              [](const Item& item) { return item.kind == ItemKind::Vehicle && !item.drives.empty(); });
  if (const Item* camera = Camera()) {
    source.portrait = camera->phone_portrait;
    source.viewfinder = camera->phone_overlay;
    source.camera_keys = camera->keys;
    // A player view goes from its first moment to its last.
    if (int first = 0, last = 0; IsPlayerView(*camera) && CameraSpan(*camera, &first, &last)) source.camera_keys = {first, last};
  }
  source.picture_width = static_cast<uint32_t>(std::round(in_->height * in_->picture_aspect));
  source.picture_height = static_cast<uint32_t>(std::max(0.0f, in_->height));
  source.rate = ImGui::GetIO().Framerate;   // the editor is drawn once with each of the game's frames
  return source;
}

void DirectorUi::ExportMotion(bool blender) {
  const Item* camera = Camera();
  if (!camera) { Notify("Choose a camera first."); return; }
  if (camera->camera_bone && (camera->rig == CameraRig::Watch || camera->rig == CameraRig::Eyes)) {
    Notify("Live bones need the game. Choose Planned to export camera keys.", 2);
    return;
  }
  const ExportSource source = ExportSourceNow();
  ExportPlan plan = PlanExport(settings_.video, source);
  if (!plan.ok) {   // what an MP4 has no room for is no matter here: no picture is made
    ExportSettings any_size = settings_.video;
    any_size.format = ExportFormat::PngSequence;
    plan = PlanExport(any_size, source);
  }
  if (!plan.ok) { Notify(plan.problem, 2); return; }
  if (!blender && plan.fps > 99) { Notify("Set the video rate below 100 fps for After Effects."); return; }
  const Shot& shot = doc_->shot();
  const int fps = std::max(1, doc_->film().fps);
  const CameraPath path = PathOf(*camera, fps);
  const SubjectPlan subject = RigPlanOf(*camera);
  std::vector<double> times;
  if (!shot.speed_keys.empty())
    times = BuildRampedFrames(plan.first, plan.last, fps, plan.fps, doc_->speed(), shot.speed_keys);
  const int count = times.empty() ? plan.frames : static_cast<int>(times.size());
  std::vector<CameraView> samples;
  samples.reserve(count);
  for (int i = 0; i < count; ++i) {
    const double frame = times.empty() ? plan.first + i * plan.step : times[i];
    FlyPose pose;
    float fov = 0;
    if (!IsPlayerView(*camera) && RigsSubject(*camera)) {
      CameraView view;
      if (!CameraViewAt(*camera, frame, fps, subject, &view)) { Notify("No camera view for this range."); return; }
      pose = PoseOf(view);
      fov = view.fov;
    } else if (!path.Sample(static_cast<float>(frame / fps), &pose, &fov)) {
      Notify("Add camera keys before exporting motion.");
      return;
    }
    pose = WithHandheld(pose, HandheldAt(camera->shake, camera->shake_pace, frame / fps, static_cast<uint32_t>(camera->id)));
    if (camera->phone_walk) {   // as the flight adds it to the film's view (plugin/fly.cpp)
      const int seed = camera->phone_seed > 0 ? camera->phone_seed : camera->id;
      pose = WithHandheld(pose, PhoneHeldAt(path, frame / fps, camera->phone_pace, fov, static_cast<uint32_t>(seed)));
    }
    samples.push_back(ViewOf(pose, fov));
  }
  const std::string folder = settings_.video.folder.empty() ? VideosFolder() : settings_.video.folder;
  const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::system_clock::now().time_since_epoch()).count();
  const std::string target = folder + "\\Camera " + std::to_string(stamp) + (blender ? ".py" : ".jsx");
  const std::string script = CameraScript(samples, plan.width, plan.height, plan.fps, blender);
  if (folder.empty() || script.empty()) { Notify("Check the export folder, image size and camera lens.", 2); return; }
  std::string error;
  if (!WriteText(target, script, &error)) { Notify(error, 2); return; }
  Notify("Saved " + std::to_string(count) + " camera frames in " + target);
}

void DirectorUi::DrawExportDialog() {
  // From or To was dragged: the stretch is one step of undo, ended when the button is let go.
  if (range_sliding_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    doc_->EndGesture();
    range_sliding_ = false;
  }
  if (!export_open_) return;
  const VideoNow video = host_->VideoState();
  if (video.busy) {
    export_open_ = false;
    return;
  }
  ForgetWhoOfAnotherFilm();
  ExportSettings chosen = settings_.video;
  // Only while the camera chosen is a phone take: another one may be chosen with the window open, and the take again.
  const auto takes_own_range = [&] {
    const Item* camera = Camera();
    return export_phone_range_ && camera && IsPhoneTake(*camera);
  };
  if (takes_own_range()) chosen.range = ExportRange::CameraKeys;
  const ExportSource source = ExportSourceNow();
  if (chosen.width == 0) {
    if (chosen.height <= 0) chosen.height = 1080;
    chosen.width = chosen.height * 16 / 9;
  }
  if (export_folder_.valid() && export_folder_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    const auto path = export_folder_.get();
    if (!path.empty()) chosen.folder = path;
  }
  const bool mp4 = chosen.format == ExportFormat::Mp4;
  const bool has_quality = HasVideoQuality(chosen);
  const bool is_gif = chosen.format == ExportFormat::Gif;
  const bool has_audio_toggle = chosen.format != ExportFormat::Sound && SupportsAudio(chosen);
  const bool pictures = chosen.format != ExportFormat::Sound;   // what is of the picture is not asked for the sound alone
  const bool custom = chosen.range == ExportRange::Custom;
  const bool blasted = video.level_blasted;
  static bool advanced = chosen.lens > 0;   // kept from the last time: what makes an export many times as long is in sight
  const bool through_glass = video.finer && chosen.lens > 0 && !source.viewfinder;   // it has no layers, and its frames are the smoothing too
  const bool can_separate = video.can_layer && video.finer;
  const bool has_blur_keys = !doc_->shot().motion_blur_keys.empty();
  const bool look_blur_on = host_->Has(Knob::LookMotionBlurOn) ? host_->Get(Knob::LookMotionBlurOn) > 0.5f : source.look_blur > 0.0f;
  const float look_blur_val = host_->Has(Knob::LookMotionBlur) ? host_->Get(Knob::LookMotionBlur) / 100.0f : 0.0f;
  const bool blur_enabled = chosen.from_look ? (look_blur_on && (source.look_blur > 0.0f || look_blur_val > 0.0f || has_blur_keys))
                                             : (chosen.shutter > 0.0f && chosen.samples != 1);
  const int blur_rows = pictures && video.finer ? (blur_enabled ? 3 : 1) + (advanced ? 2 : 1) : 0;
  const int rows = 3 + (pictures ? 2 : 0) + (can_separate ? 1 : 0) + (video.hides_interface && pictures ? 1 : 0) +
                   (custom_size_ && pictures ? 1 : 0) + (custom_rate_ && pictures ? 1 : 0) + (custom ? 2 : 0) +
                   (has_quality ? 1 : 0) + (is_gif ? 1 : 0) + (has_audio_toggle ? 1 : 0) + blur_rows;
  LayerChoice& layers = chosen.layers;
  const bool overlays = OverlaysToExport();   // theirs is not offered in a film that has none
  const bool no_depth = !video.no_depth.empty();   // those that need it stay chosen, for when there is one again
  const bool layers_row = can_separate && chosen.separate && !through_glass;
  const bool depth_row = layers_row && layers.depth && !no_depth;
  const bool who_row = layers_row && (layers.clean || (layers.Cuts() && !no_depth));
  const int layer_rows = (layers_row ? 1 : 0) + (depth_row ? 1 : 0) + (who_row ? 1 : 0);
  const float strip = px(46);
  const float width = px(520);
  const float blast_extra = blasted ? px(34) : 0.0f;
  // The rows, and under them what will be made and the buttons. On a low screen the rows scroll, and those stay.
  const float all_rows = px(34) * static_cast<float>(rows + layer_rows) + export_below_ + px(2);
  const float foot = px(8) + blast_extra + px(44) + px(32) + px(16);
  const float height = std::min(strip + px(10) + all_rows + foot, in_->height);
  const float rows_high = height - strip - px(10) - foot;
  const bool scrolls = rows_high < all_rows - 1.0f;
  // Beside the outliner, over the top of the picture, as the other small windows are.
  const ImVec2 anchor((layout_.left.w > 0 ? layout_.left.right() : 0.0f) + px(10) + width, layout_.picture.y + px(10));
  Rect content;
  const bool focus = export_focus_;
  export_focus_ = false;
  bool start = false, queue = false;
  if (BeginPopOut("##export", "Export video", ImVec2(width, height), ImVec2(width, height), &export_open_, focus, &content,
                  &anchor)) {
    const float page_width = row_width_;
    const float page_share = label_share_;
    row_width_ = content.w;
    label_share_ = 0.29f;
    const float beside = px(8);   // what a row draws around itself is not cut off
    ImGui::SetCursorScreenPos(ImVec2(content.x - beside, content.y));
    ImGui::BeginChild("##rows", ImVec2(content.w + beside + px(13), rows_high), false,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | (scrolls ? 0 : ImGuiWindowFlags_NoScrollbar));
    SmoothScrolling();
    ImGui::SetCursorScreenPos(ImVec2(content.x, ImGui::GetCursorScreenPos().y));
    // Each row from the content's left edge: the window has no padding of its own, so a new line
    // would start at its very edge (regression, 2026-12-08: every row under the first fell off it).
    const auto row = [&] { ImGui::SetCursorScreenPos(ImVec2(content.x, ImGui::GetCursorScreenPos().y)); };

    constexpr Choice phone_ranges[] = {{0, "Phone take", "Just the recorded camera movement"}, kRanges[1], kRanges[2]};
    const Item* active_camera = Camera();
    const bool phone = active_camera && IsPhoneTake(*active_camera);
    const int range = ChoiceField("Range", phone ? phone_ranges : kRanges, 3, ValueOf(chosen.range));
    if (range >= 0) {
      export_phone_range_ = phone && range == 0;
      chosen.range = RangeOf(kRanges[range].value);
      // A stretch of one's own starts as the camera's path, or the whole film without one.
      if (chosen.range == ExportRange::Custom && chosen.out <= chosen.in) {
        const bool path = source.camera_keys.size() >= 2;
        chosen.in = path ? source.camera_keys.front() : 0;
        chosen.out = path ? source.camera_keys.back() : std::max(0, source.film_length - 1);
      }
    }
    if (chosen.range == ExportRange::Custom) {
      const int last_frame = std::max(1, source.film_length - 1);
      const float last = static_cast<float>(last_frame);
      float in = static_cast<float>(chosen.in);
      float out = static_cast<float>(chosen.out);
      const auto at = [&](float frame) {
        char text[48];
        std::snprintf(text, sizeof(text), "%.2f s (frame %d)", frame / source.film_fps, static_cast<int>(std::lround(frame)));
        return std::string(text);
      };
      row();
      if (SliderField("From", &in, 0, last, at(in))) {
        MoveCustomIn(&chosen, static_cast<int>(std::lround(in)), last_frame);
        range_sliding_ = true;
      }
      boxes_["video:from"] = field_box_;
      row();
      if (SliderField("To", &out, 0, last, at(out))) {
        MoveCustomOut(&chosen, static_cast<int>(std::lround(out)), last_frame);
        range_sliding_ = true;
      }
      boxes_["video:to"] = field_box_;
    }

    if (pictures) {   // down to the format
    row();
    int resolution = custom_size_ ? -1 : StandardHeight(chosen.width, chosen.height);
    if (DropdownField("resolution", "Resolution", source.portrait ? kPortraitSizes : kSizes, resolution,
                      source.portrait ? "Vertical phone video (9:16)" : "Output dimensions in pixels", &resolution)) {
      custom_size_ = resolution < 0;
      if (!custom_size_) {
        chosen.height = resolution;
        chosen.width = resolution * 16 / 9;
        transpose_custom_size_ = true;
      }
    }
    if (custom_size_) {
      row();
      const ImVec2 at = ImGui::GetCursorScreenPos();
      RowLabel("Width / height");
      const float half = (row_width_ * (1 - label_share_) - px(12)) / 2;
      ImGui::SetNextItemWidth(half);
      const bool transpose = source.portrait && transpose_custom_size_;
      ImGui::InputInt("##width", transpose ? &chosen.height : &chosen.width, 0, 0);
      ImGui::SameLine(0, px(12));
      ImGui::SetNextItemWidth(half);
      ImGui::InputInt("##height", transpose ? &chosen.width : &chosen.height, 0, 0);
      chosen.width = std::clamp(chosen.width, 1, 99999);
      chosen.height = std::clamp(chosen.height, 1, 99999);
      ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
      ImGui::Dummy(ImVec2(row_width_, 0));
    }
    row();
    std::vector<DropdownOption> rates{{0, "Match timeline (" + std::to_string(source.film_fps) + " fps)", ""}};
    for (int fps : {24, 25, 30, 50, 60, 120, 240}) rates.push_back({fps, std::to_string(fps) + " fps", ""});
    rates.push_back({-1, "Custom", "1 to 240 fps"});
    int rate = custom_rate_ ? -1 : chosen.fps;
    if (DropdownField("export-fps", "Frame rate", rates, rate, "Output frames per second. Duration stays the same.", &rate)) {
      custom_rate_ = rate < 0;
      if (!custom_rate_) chosen.fps = rate;
      else if (!chosen.fps) chosen.fps = source.film_fps;
    }
    if (custom_rate_) {
      row();
      const ImVec2 at = ImGui::GetCursorScreenPos();
      RowLabel("FPS");
      ImGui::SetNextItemWidth(row_width_ * (1 - label_share_));
      if (ImGui::InputInt("##fps", &chosen.fps, 0, 0)) chosen.fps = std::clamp(chosen.fps, 1, 240);
      ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
      ImGui::Dummy(ImVec2(row_width_, 0));
    }
    chosen.supersample = 1.0f;
    if (video.finer) {
      row();
      bool blur_on = blur_enabled;
      if (ToggleField("Motion blur", &blur_on)) {
        if (blur_on) {
          if (look_blur_on && (source.look_blur > 0.0f || has_blur_keys)) {
            chosen.from_look = true;
          } else {
            chosen.from_look = false;
            chosen.shutter = chosen.shutter > 0.0f ? chosen.shutter : 0.5f;
            if (!has_blur_keys && host_->Has(Knob::LookMotionBlurOn)) {
              host_->Set(Knob::LookMotionBlurOn, 1.0f);
              if (host_->Has(Knob::LookMotionBlur)) host_->Set(Knob::LookMotionBlur, chosen.shutter * 100.0f);
              chosen.from_look = true;
            }
          }
          chosen.samples = kSamplesFitted;
        } else {
          chosen.from_look = false;
          chosen.shutter = 0.0f;
          chosen.samples = kSamplesFitted;
        }
      }
      boxes_["video:blur"] = field_box_;
      if (blur_on) {
        row();
        float keyed_pct = look_blur_val * 100.0f;
        if (chosen.from_look && has_blur_keys) {
          SampleLookCurve(doc_->shot().motion_blur_keys, doc_->time(), &keyed_pct);
        }
        float intensity_pct = chosen.from_look ? keyed_pct : chosen.shutter * 100.0f;
        char intensity_text[48];
        if (chosen.from_look && has_blur_keys) {
          std::snprintf(intensity_text, sizeof(intensity_text), "%.0f%% (keyed)", intensity_pct);
        } else {
          std::snprintf(intensity_text, sizeof(intensity_text), "%.0f%%", intensity_pct);
        }
        if (SliderField("Intensity", &intensity_pct, 0.0f, 100.0f, intensity_text)) {
          intensity_pct = std::clamp(std::round(intensity_pct), 0.0f, 100.0f);
          chosen.shutter = intensity_pct / 100.0f;
          chosen.samples = kSamplesFitted;
          if (!has_blur_keys && host_->Has(Knob::LookMotionBlur)) {
            host_->Set(Knob::LookMotionBlur, intensity_pct);
            if (host_->Has(Knob::LookMotionBlurOn)) host_->Set(Knob::LookMotionBlurOn, intensity_pct > 0.5f ? 1.0f : 0.0f);
            chosen.from_look = true;
          } else {
            chosen.from_look = false;
          }
        }
        boxes_["video:blur-intensity"] = field_box_;
        row();
        ImGui::PushID("motion-blur-quality");
        const int bq = ChoiceField("Quality", kBlurQualities, 4, static_cast<float>(static_cast<int>(chosen.blur_quality)));
        ImGui::PopID();
        boxes_["video:blur-quality"] = field_box_;
        if (bq >= 0) {
          chosen.blur_quality = static_cast<MotionBlurQuality>(bq);
          if (chosen.samples == 1) chosen.samples = kSamplesFitted;
          if (host_->Has(Knob::LookMotionBlurQuality)) host_->Set(Knob::LookMotionBlurQuality, static_cast<float>(bq));
        }
      }
      row();
      ToggleField("Advanced", &advanced);
      boxes_["video:advanced"] = field_box_;
    }
    if (video.finer && advanced) {
      // The frames through the glass smooth the picture too: they stand in for the samples.
      row();
      const int lens = ChoiceField("Real lens", source.viewfinder ? kNoLens : kLensFrames, source.viewfinder ? 1 : 4,
                                   source.viewfinder ? 0.0f : static_cast<float>(chosen.lens));
      if (lens >= 0 && !source.viewfinder) chosen.lens = static_cast<int>(kLensFrames[lens].value);
    }
    }
    row();
    int fmt = static_cast<int>(chosen.format);
    if (DropdownField("export-format", "Format", kFormatOptions, fmt,
                      "Output container and codec (H.265, ProRes 422 HQ, VP9, and GIF use FFmpeg when needed)", &fmt)) {
      chosen.format = static_cast<ExportFormat>(fmt);
    }
    boxes_["video:format"] = field_box_;
    if (has_quality) {
      row();
      const int quality = ChoiceField("Video quality", kQualities, 3, static_cast<float>(static_cast<int>(chosen.quality)));
      if (quality >= 0) chosen.quality = static_cast<ExportQuality>(quality);
    }
    if (is_gif) {
      row();
      const int dither = ChoiceField("GIF dithering", kGifDithers, 4, static_cast<float>(static_cast<int>(chosen.gif_dither)));
      if (dither >= 0) chosen.gif_dither = static_cast<GifDither>(dither);
      boxes_["video:gif-dither"] = field_box_;
    }
    if (has_audio_toggle) {
      row();
      ToggleField("Game audio", &chosen.game_audio);
      boxes_["video:sound"] = field_box_;
      if (ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y),
                                     ImVec2(field_box_.x + field_box_.w, field_box_.y + field_box_.h))) {
        Tooltip(std::string("Guns, blasts, engines, steps, voices and the street, as the game plays them") +
                    (IsVideoFile(chosen) ? "" : ", as a WAV beside the frames") + ". The film is played through once for them, before its pictures are made", {});
      }
    }
    // A file for each, in one folder with the video. A row that comes with this click is there from the next frame on, as
    // the window's size is.
    if (can_separate) {
      row();
      bool none = false;   // the tick stays as it was chosen, for when the lens is off again
      if (ToggleField("Separate layers", through_glass ? &none : &chosen.separate, through_glass) && chosen.separate && !LayersOf(video, source, overlays, chosen).Any()) layers.clean = true;
      boxes_["video:separate"] = field_box_;
      if (ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y), ImVec2(field_box_.right(), field_box_.y + field_box_.h))) {
        Tooltip(through_glass ? "A video through the real lens has no layers: they are cut out along one frame's edges. Put the lens off first, under Advanced"
                              : "The video as ever, and each layer as a file of its own beside it: the same size, frame rate and length, to lie on "
                                "tracks of their own in an editing program. All of them in one folder, with a script that puts them so in After Effects", {});
      }
    }
    if (layers_row) {
      row();
      const float line = ImGui::GetCursorScreenPos().y;
      uint32_t shown_lit = 0, off = 0;
      for (size_t i = 0; i < std::size(kLayers); ++i) {
        if (layers.Has(kLayers[i])) shown_lit |= 1u << i;
        if (no_depth && kLayers[i] != Layer::Clean && kLayers[i] != Layer::Overlays) off |= 1u << i;
      }
      std::string tip;
      const std::vector<Choice> choices = LayerCells(kVideoLayers, overlays, &tip);
      const int layer = SeveralField("Layers", choices.data(), static_cast<int>(choices.size()), shown_lit, off,
                                     "Depth, green screen and matte: " + video.no_depth);
      if (depth_row) {
        row();
        DepthEndField(&layers);
      }
      if (who_row) {
        row();
        WhoField("video", &layers.who);
      }
      export_below_ = std::max(0.0f, ImGui::GetCursorScreenPos().y - line - px(34) * static_cast<float>(layer_rows));
      if (layer >= 0) {
        layers.Set(kLayers[layer], !layers.Has(kLayers[layer]));
        LayerChoice seen = layers;
        seen.overlays = layers.overlays && overlays;
        if (!seen.Any()) {   // the last one out: a tick for nothing is none
          chosen.separate = false;
          for (const Layer each : kLayers) layers.Set(each, true);
        }
      }
    } else {
      export_below_ = 0;
    }
    // What this host cannot do is not offered.
    if (video.hides_interface && pictures) {
      row();
      ToggleField("Hide the HUD", &chosen.hide_interface);
      if (ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y), ImVec2(field_box_.right(), field_box_.bottom()))) {
        Tooltip("Leaves out what the game draws over its picture: map, messages, ammo, crosshair, subtitles", {});
      }
    }
    row();
    const std::string destination = chosen.folder.empty() ? VideosFolder() : chosen.folder;
    RowLabel("Output folder");
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float browse = DialogButtonWidth("Browse...");
    DrawTextFit(ImGui::GetWindowDrawList(), fonts_.body, ImVec2(pos.x, pos.y + px(6)),
                content.right() - pos.x - browse - px(10), color::kTextDim, destination);
    if (DialogButton("Browse...", ImVec2(content.right() - browse, pos.y), browse, 0, !PickingFile()))
      export_folder_ = std::async(std::launch::async, PickVideoFolder);
    ImGui::SetCursorScreenPos(ImVec2(content.x, pos.y + px(36)));
    ImGui::Dummy(ImVec2(content.w, 0));
    ImGui::EndChild();
    ExportSettings shown = chosen;
    shown.layers = LayersOf(video, source, overlays, chosen);
    const ExportPlan plan = PlanExport(shown, source);
    row_width_ = page_width;
    label_share_ = page_share;

    // What will be made, or why not; blast warning when prior explosions damaged walls; then Export.
    ImDrawList* list = ImGui::GetWindowDrawList();
    float y = content.y + rows_high + px(8);
    if (blasted) {
      list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(content.x, y), color::Accent(),
                    "Level has blast damage: reload checkpoint for pristine walls before final export.", nullptr, content.w);
      y += px(34);
    }
    std::string line = ExportSummary(plan);
    if (!plan.ok && chosen.range == ExportRange::CameraKeys && source.camera_keys.size() < 2) {
      line += " — or switch Range to Whole film.";
    }
    if (plan.ok && mp4) {
      const auto bitrate = VideoBitrate(plan.width, plan.height, static_cast<uint32_t>(plan.fps), static_cast<int>(chosen.quality));
      line += "  /  " + std::to_string((bitrate + 500000u) / 1000000u) + " Mbps";
    } else if (plan.ok && chosen.format == ExportFormat::HevcMp4) {
      const auto bitrate = VideoBitrate(plan.width, plan.height, static_cast<uint32_t>(plan.fps), static_cast<int>(chosen.quality)) * 7u / 10u;
      line += "  /  H.265 ~" + std::to_string((bitrate + 500000u) / 1000000u) + " Mbps";
    } else if (plan.ok && chosen.format == ExportFormat::ProRes422HQ) {
      line += "  /  ProRes 422 HQ 10-bit";
    } else if (plan.ok && chosen.format == ExportFormat::Vp9WebM) {
      line += "  /  VP9 + Opus";
    } else if (plan.ok && chosen.format == ExportFormat::Gif) {
      line += "  /  GIF palette (" + std::string(GifDitherName(chosen.gif_dither)) + ")";
    }
    if (plan.ok && (plan.width > source.picture_width || plan.height > source.picture_height)) line += "  /  Upscaled";
    if (plan.ok && plan.width * source.picture_height != plan.height * source.picture_width) line += "  /  Center crop";
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(content.x, y), plan.ok ? color::kTextDim : color::kRecord,
                  line.c_str(), nullptr, content.w);
    const float button = std::max(px(110), DialogButtonWidth("Export"));
    const ImVec2 at(content.right() - button, y + px(44));
    start = DialogButton("Export", at, button, 1, plan.ok && !export_folder_.valid());
    boxes_["video:start"] = Rect{at.x, at.y, button, px(32)};
    float left = at.x - px(10);
    if (host_->Queue()) {
      const float wide = DialogButtonWidth("Add to queue");
      left -= wide;
      queue = DialogButton("Add to queue", ImVec2(left, at.y), wide, 0, plan.ok && !export_folder_.valid());
      if (ImGui::IsItemHovered()) Tooltip("Keeps the scene as it is now, to be made with others later: File > Render queue", {});
      left -= px(10);
    }
    if (CaptionButton("##show-videos", "Show the folder", ImVec2(left - px(2), at.y + px(6)), destination.c_str())) {
      const std::string folder = destination;
      std::string error;
      if (folder.empty() || !ShowFolder(folder, &error)) Notify("The videos folder cannot be shown: " + error, 2);
    }
  }
  EndPopOut();
  if (takes_own_range()) chosen.range = settings_.video.range;
  if (chosen != settings_.video) {
    Settings next = settings_;
    next.video = chosen;
    ChangeSettings(next, range_sliding_ ? "capture-range" : "");
  }
  if (queue) {
    AddToQueue();
    export_open_ = false;
  }
  if (start) {
    export_open_ = false;
    StartExport();
  }
}

// The video as the window says, into Documents\GTA6 Director\Videos: "<film> <time>.mp4", or a
// folder of that name for PNG frames, or a WAV.
void DirectorUi::StartExport() {
  const VideoNow video = host_->VideoState();
  if (!video.can || video.busy) return;
  const ExportSettings settings = ExportAsked();
  const ExportPlan plan = PlanExport(settings, ExportSourceNow());
  if (!plan.ok) {
    Notify(plan.problem, 2);
    return;
  }
  const std::string& folder = settings.folder;
  if (folder.empty()) {
    Notify("Windows did not say where Documents is: the video has nowhere to go.", 2);
    return;
  }
  const std::time_t seconds = std::time(nullptr);
  std::tm now = {};
  localtime_s(&now, &seconds);
  char stamp[32];
  std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H-%M-%S", &now);
  const std::string name = SafeFileName(FilmName());
  StopPlayback();
  if (catalog_open_) CloseCatalog();
  PutDownForAnExport();
  EndPlacing(true);   // one not there yet is not added
  host_->ExportVideo(folder + "\\" + (name.empty() ? std::string("Video") : name) + " " + stamp + ExportEnd(settings), settings);
}

}  // namespace gta6d::ui
