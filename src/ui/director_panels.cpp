// The three panels around the picture: the outliner, the properties, the timeline.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/anim_names.h"
#include "core/cast.h"
#include "core/day_time.h"
#include "core/dress_times.h"
#include "core/drive_plan.h"
#include "core/handheld.h"
#include "core/lens.h"
#include "core/motion.h"
#include "core/act_clips.h"
#include "core/own_light.h"
#include "core/performance.h"
#include "core/scene_ease.h"
#include "core/scene_props.h"
#include "core/timecode.h"
#include "core/timeline_snap.h"
#include "core/weapon_moves.h"
#include "core/weapon_names.h"
#include "imgui_internal.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

using Page = DirectorUi::Page;

ImVec2 Min(const Rect& r) { return ImVec2(r.x, r.y); }
ImVec2 Max(const Rect& r) { return ImVec2(r.right(), r.bottom()); }

// A panel body: shaded from the top, with a seam along the side that faces the picture.
void PanelBody(ImDrawList* list, const Rect& panel, bool seam_right) {
  FillV(list, Min(panel), Max(panel), color::kPanelTop, color::kPanelBottom);
  const float seam = Pixel();
  if (seam_right) {
    VLine(list, panel.right() - seam, panel.y, panel.bottom(), color::kSeam);
    VLine(list, panel.right() - seam * 2, panel.y, panel.bottom(), Hex(0xFFFFFF, 9));
  } else {
    VLine(list, panel.x, panel.y, panel.bottom(), color::kSeam);
    VLine(list, panel.x + seam, panel.y, panel.bottom(), Hex(0xFFFFFF, 9));
  }
}

std::string KeyCount(size_t keys) {
  if (keys == 0) return "No keys";
  return keys == 1 ? "1 key" : std::to_string(keys) + " keys";
}

// A camera's line: its keys, or for a player view its recording and how long it is ("Recording 1, 31.5 s").
std::string CameraCaption(const Item& camera, int fps) {
  int first = 0, last = 0;
  if (EmptyPhone(camera)) return "Ready to record";
  if (!IsPlayerView(camera) || !CameraSpan(camera, &first, &last)) return KeyCount(camera.keys.size());
  char seconds[32];
  std::snprintf(seconds, sizeof(seconds), "%.1f s", static_cast<double>(last - first) / std::max(1, fps));
  return (camera.detail.empty() ? std::string("Player view") : camera.detail) + ", " + seconds;
}

// How the camera comes to a key and leaves it, in the order of KeyEase.
const Choice kEases[] = {
    {0.0f, "Smooth", "Through the key at speed"},
    {1.0f, "Ease", "Slows to rest on the key, and leaves it from rest"},
    {2.0f, "In", "Ease in: slows to rest on the key, leaves it at speed"},
    {3.0f, "Out", "Ease out: comes to the key at speed, leaves it from rest"},
    {4.0f, "Linear", "Straight to the key and straight on, at a steady speed"},
    {5.0f, "Hold", "The view stays on the key until the next one, then cuts to it"},
};
constexpr int kEaseChoices = sizeof(kEases) / sizeof(kEases[0]);
static_assert(kEaseChoices == kKeyEaseCount, "one choice for each ease");

// What a camera does about an actor or vehicle (core/camera_rig.h).
const Choice kRigs[] = {
    {static_cast<float>(CameraRig::Own), "Free", "Normal free camera. Move freely or fly keyframes."},
    {static_cast<float>(CameraRig::Watch), "Look", "Stays in place and always aims at the subject."},
    {static_cast<float>(CameraRig::Follow), "Attach", "Rigidly attached to the subject: moves and turns with it (roof, hood, fender, chase)."},
    {static_cast<float>(CameraRig::Track), "Follow", "Moves with the subject's position without turning when it steers."},
    {static_cast<float>(CameraRig::Orbit), "Orbit", "Smoothly orbits around the subject while aiming at it."},
    {static_cast<float>(CameraRig::Eyes), "POV", "First-person view from eye or roof/hood height."},
};
constexpr int kRigChoices = sizeof(kRigs) / sizeof(kRigs[0]);

static_assert(kRigChoices == kCameraRigCount, "one choice for each rig");

const char* EaseLabel(KeyEase ease) {
  const int index = static_cast<int>(ease);
  return index >= 0 && index < kEaseChoices ? kEases[index].label : "";
}

// What each page shows. A row appears only when the host can reach its value; a row that
// `needs` a switch is dimmed while that switch is off.
struct KnobRow {
  Page page;
  const char* section;
  Knob knob;
  const char* label;
  float low;
  float high;
  const char* format;   // null: a switch
  Knob needs;
};

constexpr Knob kNone = Knob::Count;
// A slider whose host reads below its low end shows this instead of a number: the value is
// the level's own and not known to the editor.
constexpr char kLevelsOwn[] = "The level's own";
const KnobRow kRows[] = {
    {Page::Camera, "Lens", Knob::CameraFov, "Field of view", kLongestLens, kWidestLens, "%.0f\xC2\xB0", kNone},
    {Page::Camera, "Lens", Knob::CameraRoll, "Roll", -180.0f, 180.0f, "%.1f\xC2\xB0", kNone},
    {Page::Camera, "Flight", Knob::FlySpeed, "Fly speed", 0.5f, 50.0f, "%.1f m/s", kNone},
    {Page::Look, "Picture", Knob::LookContrast, "Contrast", -100.0f, 100.0f, "%+.0f%%", kNone},
    {Page::Look, "Picture", Knob::LookSaturation, "Saturation", -100.0f, 100.0f, "%+.0f%%", kNone},
    {Page::Look, "Picture", Knob::LookTemperature, "Temperature", -100.0f, 100.0f, "%+.0f%%", kNone},
    {Page::Look, "Picture", Knob::LookShadowTint, "Shadow colour", -100.0f, 100.0f, "%+.0f%%", kNone},
    {Page::Look, "Picture", Knob::LookHighlightTint, "Highlight colour", -100.0f, 100.0f, "%+.0f%%", kNone},
    {Page::Look, "Picture", Knob::LookMatte, "Faded film", 0.0f, 100.0f, "%.0f%%", kNone},
    {Page::Look, "Picture", Knob::LookBrightness, "Brightness", -1.0f, 1.0f, "%+.2f", kNone},
    {Page::Look, "Picture", Knob::LookSharpness, "Sharpness", 0.0f, 3.0f, "%.2f", kNone},
    {Page::Look, "Picture", Knob::LookFade, "Fade to black", 0.0f, 1.0f, "%.2f", kNone},
    {Page::Look, "Picture", Knob::LookLut, "LUT strength", 0.0f, 100.0f, "%.0f%%", kNone},   // with a LUT only
    {Page::Look, "Exposure", Knob::LookExposureShift, "Exposure shift", -3.0f, 3.0f, "%+.1f EV", kNone},
    {Page::Look, "Depth of field", Knob::LookDof, "Depth of field", 0, 0, nullptr, kNone},
    {Page::Look, "Depth of field", Knob::LookDofFocus, "Focus distance", 0.1f, 500.0f, "%.2f m", Knob::LookDof},
    {Page::Look, "Depth of field", Knob::LookDofBlur, "Blur", 0.0f, 2.0f, "%.2f", Knob::LookDof},
    {Page::Look, "Lens effects", Knob::LookVignette, "Vignette", 0, 0, nullptr, kNone},
    {Page::Look, "Lens effects", Knob::LookVignetteAmount, "Vignette amount", 0.0f, 2.0f, "%.2f", Knob::LookVignette},
    {Page::Look, "Lens effects", Knob::LookGrain, "Film grain", 0, 0, nullptr, kNone},
    {Page::Look, "Lens effects", Knob::LookGrainAmount, "Grain amount", 0.0f, 12.0f, "%.1f", Knob::LookGrain},
    {Page::Look, "Lens effects", Knob::LookGrainSize, "Grain size", 0.5f, 8.0f, "%.1f\xC3\x97", Knob::LookGrain},
    {Page::Look, "Lens effects", Knob::LookGrainSaturation, "Grain saturation", 0.0f, 100.0f, "%.0f%%", Knob::LookGrain},
    {Page::Look, "Lens effects", Knob::LookGrainHue, "Grain colour", 0.0f, 360.0f, "%.0f\xC2\xB0", Knob::LookGrain},
    {Page::Look, "Lens effects", Knob::LookGrainMoving, "Moving grain", 0, 0, nullptr, Knob::LookGrain},
    {Page::Look, "Lens effects", Knob::LookGrainSoft, "Soft grain", 0, 0, nullptr, Knob::LookGrain},
    {Page::Look, "Lens effects", Knob::LookMotionBlurOn, "Motion blur", 0, 0, nullptr, kNone},
    {Page::Look, "Lens effects", Knob::LookMotionBlur, "Intensity", 0.0f, 100.0f, "%.0f%%", Knob::LookMotionBlurOn},
    {Page::Look, "Lens effects", Knob::LookMotionBlurQuality, "Quality", 0, 0, nullptr, Knob::LookMotionBlurOn},
    {Page::Look, "Lens effects", Knob::LookFlare, "Lens flare", 0.0f, 100.0f, "%.0f%%", kNone},
    {Page::Look, "Lens effects", Knob::LookStreak, "Light streaks", 0.0f, 100.0f, "%.0f%%", kNone},
    {Page::Look, "Lens effects", Knob::LookHalation, "Halation", 0.0f, 100.0f, "%.0f%%", kNone},
    {Page::Look, "Lens effects", Knob::LookChromatic, "Chromatic aberration", 0.0f, 100.0f, "%.0f%%", kNone},
    {Page::Look, "Lens effects", Knob::LookFisheye, "Fisheye", 0.0f, 100.0f, "%.0f%%", kNone},
    {Page::World, "Time", Knob::WorldFrozen, "Frozen", 0, 0, nullptr, kNone},
    {Page::World, "Time", Knob::WorldSpeed, "Speed", 0.05f, 1.0f, "%.2f\xC3\x97", kNone},
    {Page::World, "Sky", Knob::WorldHour, "Time of day", 0.0f, 24.0f, "%.2f", kNone},   // shown as a clock
    {Page::World, "Sky", Knob::WorldClock, "Clock runs", 0, 0, nullptr, kNone},
    {Page::World, "Sky", Knob::WorldWeather, "Weather", 0, 0, nullptr, kNone},   // a choice: Host::Weathers
    {Page::World, "Sky", Knob::WorldWetness, "Wet tarmac", 0.0f, 100.0f, "%.0f%%", kNone},
    {Page::World, "Scene", Knob::WorldOwnSoldier, "Your character", 0, 0, nullptr, kNone},
    {Page::World, "Scene", Knob::WorldSoldiers, "Game people", 0, 0, nullptr, kNone},
    {Page::World, "Scene", Knob::WorldParked, "Parked cars", 0, 0, nullptr, kNone},
};
constexpr size_t kRowCount = sizeof(kRows) / sizeof(kRows[0]);

// The values with a key diamond before their name: each is one of the shot's look channels
// (core/look_track.h). Those `of_the_pass` are keyed only where the look is the editor's own pass over
// the picture (Host::GradesItself): there the film's keys are all it takes to change them.
struct KeyedKnob {
  Knob knob;
  LookChannel channel;
  bool of_the_pass;
};
const KeyedKnob kKeyed[] = {
    {Knob::LookDofFocus, LookChannel::DofFocus, false},     {Knob::LookDofBlur, LookChannel::DofBlur, false},
    {Knob::LookExposureShift, LookChannel::Exposure, false}, {Knob::LookFade, LookChannel::Fade, false},
    {Knob::LookContrast, LookChannel::Contrast, true},
    {Knob::LookSaturation, LookChannel::Saturation, true},
    {Knob::LookTemperature, LookChannel::Temperature, true},
    {Knob::LookShadowTint, LookChannel::ShadowTint, true},
    {Knob::LookHighlightTint, LookChannel::HighlightTint, true},
    {Knob::LookMatte, LookChannel::Matte, true},
    {Knob::LookHalation, LookChannel::Halation, true},
    {Knob::LookChromatic, LookChannel::Chromatic, true},
    {Knob::LookFisheye, LookChannel::Fisheye, true},
    {Knob::LookMotionBlur, LookChannel::MotionBlur, true},
    {Knob::LookFlare, LookChannel::Flare, true},           {Knob::LookStreak, LookChannel::Streak, true},
    {Knob::LookBrightness, LookChannel::Brightness, true},  {Knob::LookSharpness, LookChannel::Sharpness, true},
    {Knob::LookVignetteAmount, LookChannel::Vignette, true}, {Knob::LookGrainAmount, LookChannel::Grain, true},
    {Knob::LookLut, LookChannel::Lut, true},                {Knob::WorldHour, LookChannel::Hour, false},
};
const KeyedKnob* KeyedOf(Knob knob) {
  for (const KeyedKnob& keyed : kKeyed) {
    if (keyed.knob == knob) return &keyed;
  }
  return nullptr;
}

// The look channels of these knobs that can be keyed here, for a Reset or a preset: a key left behind would go on giving
// the value it had. The time of day is none of them (its Reset leaves the hour as it is).
std::vector<LookChannel> ChannelsOf(const Host& host, const std::vector<Knob>& knobs) {
  std::vector<LookChannel> channels;
  for (const Knob knob : knobs) {
    const KeyedKnob* keyed = KeyedOf(knob);
    if (!keyed || keyed->channel == LookChannel::Hour || !host.Has(knob)) continue;
    if (!keyed->of_the_pass || host.GradesItself()) channels.push_back(keyed->channel);
  }
  return channels;
}

// The field of view or the roll of a key, in degrees as the sliders have them.
float KeyKnob(const CameraView& view, Knob knob) {
  if (knob != Knob::CameraRoll) return ShownLens(view.fov);
  const double roll = view.roll * 57.29577951308232;
  // A camera rolled on past half a turn; a key at half a turn itself keeps its side.
  return static_cast<float>(std::fabs(roll) > 180.01 ? std::remainder(roll, 360.0) : roll);
}

const char* KnobTip(Knob knob, bool phone_zoom) {
  switch (knob) {
    case Knob::CameraFov: return phone_zoom ? "Phone optical/digital zoom factor (scroll wheel also zooms)"
                                            : "Vertical field of view: smaller is zoomed in, larger is wide angle";
    case Knob::CameraRoll: return "Dutch tilt / roll angle in degrees (Z and C roll smoothly while flying)";
    case Knob::FlySpeed: return "Free-camera flight speed (Shift flies faster, Alt flies slower)";
    case Knob::LookBrightness: return "Overall picture lift/brightness";
    case Knob::LookShadowTint: return "The colour of the dark parts: left is teal, right is amber";
    case Knob::LookHighlightTint: return "The colour of the bright parts: left is blue, right is cream";
    case Knob::LookMatte: return "Lifts the blacks and softens the whites, like faded film";
    case Knob::LookSharpness: return "Post-process edge sharpening (1.00 is neutral)";
    case Knob::LookFade: return "Fade the picture smoothly to black (keyframeable for fade-ins and outs)";
    case Knob::LookExposureShift: return "Exposure offset in stops (EV)";
    case Knob::LookDof: return "Shallow depth-of-field background blur";
    case Knob::LookDofFocus: return "Distance from the camera to the sharp focal plane";
    case Knob::LookDofBlur: return "Strength of out-of-focus background blur";
    case Knob::LookVignette: return "Darkens the corners of the frame like a real lens";
    case Knob::LookVignetteAmount: return "Strength of corner darkening";
    case Knob::LookGrain: return "Adds film grain texture over the image (click the sliders icon for fine tuning)";
    case Knob::LookGrainAmount: return "Intensity of the film grain";
    case Knob::LookHalation: return "Warm red/amber glow around bright taillights, headlights, and exhaust flames";
    case Knob::LookChromatic: return "Subtle color fringing near the edges of the frame";
    case Knob::LookFisheye: return "Wide-angle barrel / fisheye lens warp (keeps corners filled, leaves phone HUD crisp)";
    case Knob::LookFlare: return "Ghosts, a ring and rays from the brightest lights in the picture: the sun, headlights, stage lights";
    case Knob::LookLut: return "How much of the LUT shows";
    case Knob::LookStreak: return "A thin line of light across the picture through each bright light, like an anamorphic lens";
    case Knob::LookMotionBlurOn: return "Turns real-time and exported motion blur on or off (includes fast-spinning wheels naturally)";
    case Knob::LookMotionBlur: return "Motion blur intensity (0-100%, keyframeable). 50% matches a 180-degree film shutter in both preview and export";
    case Knob::LookMotionBlurQuality: return "Motion blur sampling quality: Low, Medium, High or Maximum (controls preview smoothness and export temporal sampling)";
    case Knob::WorldFrozen: return "Freezes world simulation, vehicles, and physics while keeping the camera free";
    case Knob::WorldSpeed: return "World simulation timescale (slow motion)";
    case Knob::WorldHour: return "Time of day (00:00 midnight to 23:59). With keys it goes forward from each to the next: an earlier "
                                 "hour is on the next day";
    case Knob::WorldClock: return "Whether the in-game sun and clock advance automatically";
    case Knob::WorldWetness: return "Wet tarmac & puddle reflections (great for night shots and taillights)";
    case Knob::WorldOwnSoldier: return "Show or hide your own player character in the shot";
    case Knob::WorldSoldiers: return "Show or clear ambient street traffic and pedestrians";
    case Knob::WorldParked: return "Show or clear the city's own parked cars and bikes around your set. Yours stay";
    default: return nullptr;
  }
}

// The look's knobs a preset sets. Depth of field belongs to the shot, not to the look, and
// is left as it is.
const Knob kLookKnobs[] = {
    Knob::LookContrast,    Knob::LookSaturation, Knob::LookTemperature,
    Knob::LookShadowTint,  Knob::LookHighlightTint, Knob::LookMatte,
    Knob::LookBrightness,  Knob::LookSharpness,  Knob::LookFade,
    Knob::LookExposureShift, Knob::LookVignette, Knob::LookVignetteAmount, Knob::LookGrain,
    Knob::LookGrainAmount, Knob::LookGrainSize,  Knob::LookGrainSaturation, Knob::LookGrainHue,
    Knob::LookGrainMoving, Knob::LookGrainSoft,  Knob::LookHalation,       Knob::LookChromatic,
    Knob::LookFisheye,     Knob::LookMotionBlurOn, Knob::LookMotionBlur, Knob::LookMotionBlurQuality,
    Knob::LookFlare,       Knob::LookStreak,         Knob::LookLut,
};

struct PresetValue {
  Knob knob;
  float value;
};
// What the editor's own grade pass adds for each preset (core/grade.h).
const PresetValue kNaturalOwn[] = {
    {Knob::LookVignette, 1.0f}, {Knob::LookVignetteAmount, 0.5f},
};
const PresetValue kFilmOwn[] = {
    {Knob::LookVignette, 1.0f},    {Knob::LookVignetteAmount, 0.9f}, {Knob::LookGrain, 1.0f},
    {Knob::LookGrainAmount, 3.0f}, {Knob::LookGrainSize, 1.5f},      {Knob::LookSharpness, 0.8f},
};

std::string Distance(float metres) {
  if (metres < 0) return {};
  return metres < 10.0f ? Format("%.1f m", metres) : Format("%.0f m", metres);
}

}  // namespace

namespace {

// How long a cue plays: "1.6 s", or "loops 3.2 s" for one that starts over; nothing when not known.
std::string CueLength(const StageCue& cue) {
  if (!(cue.seconds > 0)) return cue.loops ? std::string("loops") : std::string();
  return (cue.loops ? "loops " : "") + Format("%.1f s", cue.seconds);
}

bool SameClips(const std::vector<Clip>& a, const std::vector<Clip>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i].start != b[i].start || a[i].length != b[i].length || a[i].label != b[i].label ||
        a[i].speed != b[i].speed || a[i].reverse != b[i].reverse || a[i].in != b[i].in || a[i].hold != b[i].hold ||
        a[i].to_end != b[i].to_end || a[i].ease_in != b[i].ease_in || a[i].ease_out != b[i].ease_out ||
        a[i].upper_body != b[i].upper_body) {
      return false;
    }
  }
  return true;
}

}  // namespace

// --- left: the outliner ----------------------------------------------------------------------

bool DirectorUi::SectionHeader(const char* title, bool with_add, const char* add_tip) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float width = ImGui::GetContentRegionAvail().x;
  const float height = px(34);
  ImDrawList* list = ImGui::GetWindowDrawList();
  DrawTextFit(list, fonts_.caption, ImVec2(at.x + px(14), at.y + px(13)), width - px(52), color::kTextFaint, title);
  bool clicked = false;
  if (with_add) {
    clicked = IconButton(title, Icon::Plus, ImVec2(at.x + width - px(34), at.y + px(6)), px(24), add_tip, {});
  }
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
  ImGui::Dummy(ImVec2(width, 0));
  return clicked;
}

void DirectorUi::DrawOutliner() {
  const Rect& panel = layout_.left;
  if (panel.w <= 0 || panel.h <= 0) return;
  PanelBody(ImGui::GetWindowDrawList(), panel, true);

  ImGui::SetCursorScreenPos(Min(panel));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
  ImGui::BeginChild("##outliner", ImVec2(panel.w - Pixel(), panel.h), false, ImGuiWindowFlags_NoScrollWithMouse);   // clear of the seam
  SmoothScrolling();
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const int fps = std::max(1, doc_->film().fps);
  // Cameras.
  if (SectionHeader("Cameras", true, "Choose camera type")) ImGui::OpenPopup("##camera-types");
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(8), px(8)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  const bool types_shown = ImGui::BeginPopup("##camera-types");
  ImGui::PopStyleVar(2);
  if (types_shown) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
    ImGui::PushFont(fonts_.body);
    const char* types[] = {"Standard", "Handheld", "Phone (vertical)", "Phone (horizontal)", "Vertical (clean)"};
    const char* hints[] = {"Keyframed 16:9", "Keyframed + shake", "9:16 + phone UI", "16:9 + phone UI", "Keyframed 9:16"};
    for (int type = 0; type < 5; ++type) {
      if (!MenuRow(types[type], hints[type])) continue;
      int number = 1;
      for (const Item& item : doc_->shot().items) if (item.kind == ItemKind::Camera) ++number;
      const std::string name = type == 0 ? "Camera" : types[type];
      const int id = doc_->AddItem(ItemKind::Camera, name + " " + std::to_string(number), "camera-type");
      if (Item* camera = doc_->EditItem(id, "Add camera", "camera-type")) {
        camera->shake = type == 1 ? 0.55f : 0.0f;
        camera->phone_walk = camera->phone_overlay = type == 2 || type == 3;
        camera->phone_portrait = type == 2 || type == 4;
        if (type == 2 || type == 3) {
          camera->rattle = 0.65f;
          camera->af_breathe = true;
        }
      }
      doc_->EndGesture();
      PickCamera(id);
      page_ = Page::Camera;
      if (type == 2 || type == 3) TogglePhoneTake();
    }
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::EndPopup();
  }
  const Item* in_use = Camera();
  int cameras = 0;
  for (const Item& item : doc_->shot().items) cameras += item.kind == ItemKind::Camera ? 1 : 0;
  int remove = 0;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Camera) continue;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float height = px(42);
    ImGui::PushID(item.id);
    if (ImGui::InvisibleButton("##camera", ImVec2(width, height))) {
      PickCamera(item.id);
      page_ = Page::Camera;
    }
    if (record_boxes_) boxes_["outliner-camera:" + std::to_string(item.id)] = Rect{at.x, at.y, width, height};
    ImGui::SetItemAllowOverlap();
    const bool hovered = ImGui::IsMouseHoveringRect(at, ImVec2(at.x + width, at.y + height));
    const bool current = in_use && item.id == in_use->id;
    RowPlate(list, ImVec2(at.x + px(6), at.y + px(1)), ImVec2(at.x + width - px(6), at.y + height - px(1)), current, hovered);
    TapeStrip(list, ImVec2(at.x + px(14), at.y + px(10)), ImVec2(at.x + px(19), at.y + height - px(10)), Tape(item.tape),
              px(1.5f));
    DrawIcon(list, Icon::Camera, ImVec2(at.x + px(36), at.y + height * 0.5f), px(17), current ? color::kText : color::kTextDim);
    const float text_x = at.x + px(54);
    // A camera that watches, rides or sees through the eyes of an actor says whom, and a small mark
    // at the row's end says it works with someone (core/camera_rig.h).
    const Item* subject = RigSubject(doc_->shot(), item);
    const bool removable = cameras > 1 || IsPhoneTake(item) || EmptyPhone(item) || IsPlayerView(item) ||
                           item.phone_seed > 0 || item.phone_walk || item.phone_overlay || item.phone_portrait ||
                           item.detail == "Phone";
    const bool marked = subject && !(hovered && removable);
    const float room = width - (text_x - at.x) - (hovered && removable ? px(40) : marked ? px(34) : px(12));
    DrawTextFit(list, fonts_.body, ImVec2(text_x, at.y + px(5)), room, current ? color::kText : Hex(0xD0D0D0), item.name);
    std::string caption = CameraCaption(item, doc_->film().fps);
    if (subject) caption += " \xC2\xB7 " + RigCaption(item.rig, subject->name);
    DrawTextFit(list, fonts_.caption, ImVec2(text_x, at.y + px(6) + fonts_.body->FontSize + px(1)), room, color::kTextFaint,
                caption);
    if (marked) {
      DrawIcon(list, item.rig == CameraRig::Follow ? Icon::Actor : Icon::Eye,
               ImVec2(at.x + width - px(22), at.y + height * 0.5f), px(14), current ? color::kTextDim : color::kTextFaint);
    }
    if (hovered && removable) {
      if (IconButton("remove", Icon::Close, ImVec2(at.x + width - px(36), at.y + std::round((height - px(24)) * 0.5f)), px(24),
                     "Remove " + item.name, {})) {
        remove = item.id;
      }
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
    ImGui::Dummy(ImVec2(width, 0));
  }
  if (remove) RemoveCamera(remove);

  // The keys of the camera in use.
  ImGui::Dummy(ImVec2(width, px(8)));
  {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    EtchH(list, at.x + px(14), at.x + width - px(14), at.y);
  }
  in_use = Camera();
  if (in_use && !EmptyPhone(*in_use) && !in_use->phone_seed) DrawKeyList(list, width, fps, *in_use);   // removes a key only once its list is drawn
  DrawActorList(list, width);
  DrawLightList(list, width);   // lights_ui.cpp
  DrawVehicleList(list, width);   // vehicles_ui.cpp
  DrawPropList(list, width);   // props_ui.cpp
  ImGui::Dummy(ImVec2(width, px(12)));
  ImGui::EndChild();
  ImGui::PopStyleVar();
}

// A section's header that folds the list under it away: an arrow that turns, the
// title and, while folded, how much is in the list.
bool DirectorUi::FoldHeader(const char* title, bool* open, const std::string& folded_note, bool with_add,
                            const char* add_tip) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float width = ImGui::GetContentRegionAvail().x;
  const float height = px(34);
  ImDrawList* list = ImGui::GetWindowDrawList();
  // The whole header folds, but for its +.
  const ImVec2 fold_min(at.x + px(6), at.y + px(6));
  const ImVec2 fold_max(at.x + width - (with_add ? px(40) : px(6)), at.y + px(30));
  ImGui::PushID(title);
  ImGui::SetCursorScreenPos(fold_min);
  if (ImGui::InvisibleButton("##fold", ImVec2(std::max(1.0f, fold_max.x - fold_min.x), fold_max.y - fold_min.y))) *open = !*open;
  const bool hovered = ImGui::IsItemHovered();
  const float turned = Eased(ImGui::GetItemID(), *open ? 1.0f : 0.0f, 0.12f);
  ImGui::PopID();
  if (hovered) {
    list->AddRectFilled(fold_min, fold_max, color::kRaised, px(5));
    Tooltip(*open ? "Fold this list away" : "Show this list", {});
  }
  // The arrow: to the right while folded, down while open.
  const ImVec2 centre(at.x + px(18), at.y + px(13) + std::round(fonts_.caption->FontSize * 0.5f));
  const float reach = px(3.5f);
  const float angle = turned * 1.5707963f;
  const float cs = std::cos(angle);
  const float sn = std::sin(angle);
  const auto turn = [&](float x, float y) { return ImVec2(centre.x + x * cs - y * sn, centre.y + x * sn + y * cs); };
  const ImVec2 arrow[3] = {turn(-reach * 0.5f, -reach), turn(reach * 0.7f, 0), turn(-reach * 0.5f, reach)};
  list->AddPolyline(arrow, 3, hovered ? color::kText : color::kTextFaint, 0, std::max(1.0f, px(1.4f)));
  const float text_x = at.x + px(28);
  float room = fold_max.x - px(8) - text_x;
  if (!*open && !folded_note.empty()) {
    const float note_width = TextWidth(fonts_.caption, folded_note);
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(fold_max.x - px(8) - note_width, at.y + px(13)),
                  color::kTextFaint, folded_note.c_str());
    room -= note_width + px(8);
  }
  DrawTextFit(list, fonts_.caption, ImVec2(text_x, at.y + px(13)), room, hovered ? color::kTextDim : color::kTextFaint, title);
  bool clicked = false;
  if (with_add) clicked = IconButton(title, Icon::Plus, ImVec2(at.x + width - px(34), at.y + px(6)), px(24), add_tip, {});
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
  ImGui::Dummy(ImVec2(width, 0));
  return clicked;
}

// Plain clicks seek on release. Sweeps and modified clicks only change the selection.
void DirectorUi::DrawKeyList(ImDrawList* list, float width, int fps, const Item& camera) {
  const std::string heading = "Keys of " + camera.name;
  FoldHeader(heading.c_str(), &keys_open_, KeyCount(camera.keys.size()), false, nullptr);
  if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseReleased(ImGuiMouseButton_Left)) key_sweep_ = -1;
  if (!keys_open_) return;
  const ImGuiIO& io = ImGui::GetIO();
  int remove_key = -1;
  int go_to = -1;
  const int listed = TrackKeyList(camera.id);
  if (!camera.keys.empty()) {
    const float height = px(30);
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(camera.keys.size()), height);
    while (clipper.Step()) {
      for (int row_i = clipper.DisplayStart; row_i < clipper.DisplayEnd; ++row_i) {
        const size_t i = static_cast<size_t>(row_i);
        const int frame = camera.keys[i];
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::PushID(frame);
        ImGui::InvisibleButton("##key", ImVec2(width, height));
        ImGui::SetItemAllowOverlap();
        const bool hovered = ImGui::IsMouseHoveringRect(at, ImVec2(at.x + width, at.y + height));
        // The row's own button, which removes: a press on it is not a pick.
        const ImVec2 remove_min(at.x + width - px(34), at.y + std::round((height - px(22)) * 0.5f));
        const bool on_remove = key_sweep_ < 0 && ImGui::IsMouseHoveringRect(remove_min, ImVec2(remove_min.x + px(22), remove_min.y + px(22)));
        if (ImGui::IsItemActivated() && !on_remove) {
          const bool was_picked = Picked(key_picks_, camera.id, frame);
          sweep_beside_ = io.KeyCtrl && key_picks_.item == camera.id ? key_picks_.frames : std::vector<int>();
          PickKey(camera.id, camera.keys, frame, io.KeyCtrl, io.KeyShift);
          // A sweep starts here, unless the press let a key go or picked a run already.
          key_sweep_ = (io.KeyCtrl && was_picked) || io.KeyShift ? -1 : frame;
          key_seek_ = !io.KeyCtrl && !io.KeyShift;
          key_sweep_left_ = false;
        }
        if (ImGui::IsItemDeactivated() && hovered && key_sweep_ == frame && !key_sweep_left_ &&
            key_seek_ && !io.KeyCtrl && !io.KeyShift && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) go_to = frame;
        if (key_sweep_ >= 0 && hovered && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
          if (frame != key_sweep_) key_sweep_left_ = true;
          if (key_sweep_left_) {
            SweepKeys(&key_picks_, camera.id, camera.keys, key_sweep_, frame, sweep_beside_);
            PickedAKey();
          }
        }
        const bool here = frame == doc_->playhead();
        const bool picked = Picked(key_picks_, camera.id, frame);
        const ImVec2 plate_min(at.x + px(6), at.y + px(1)), plate_max(at.x + width - px(6), at.y + height - px(1));
        RowPlate(list, plate_min, plate_max, picked, hovered);
        if (picked) list->AddRectFilled(plate_min, plate_max, WithAlpha(color::Accent(), 46), px(5));
        // Just added or updated: the row flashes with its key on the timeline.
        if (const float lit = settings_.motion ? KeyRowFlashAt(key_watch_.Since(listed, frame)) : 0.0f; lit > 0) {
          list->AddRectFilled(plate_min, plate_max, WithAlpha(color::Accent(), static_cast<uint32_t>(lit * 255.0f)), px(5));
        }
        if (here) {
          // Where the playhead is: a bar in the accent colour.
          list->AddRectFilled(ImVec2(at.x + px(6), at.y + px(8)), ImVec2(at.x + px(9), at.y + height - px(8)), color::Accent(),
                              px(1.5f));
        }
        KeyDiamond(list, ImVec2(at.x + px(24), at.y + height * 0.5f), px(5), Tape(camera.tape));
        const std::string number = std::to_string(i + 1);
        list->AddText(fonts_.caption, fonts_.caption->FontSize,
                      ImVec2(at.x + px(36), at.y + std::round((height - fonts_.caption->FontSize) * 0.5f)), color::kTextFaint,
                      number.c_str());
        list->AddText(fonts_.body, fonts_.body->FontSize,
                      ImVec2(at.x + px(54), at.y + std::round((height - fonts_.body->FontSize) * 0.5f)),
                      here || picked ? color::kText : Hex(0xD0D0D0), FormatTimecode(frame, fps).c_str());
        if (hovered && key_sweep_ < 0) {
          const bool with_others = picked && key_picks_.frames.size() > 1;
          if (IconButton("remove", Icon::Close, remove_min, px(22), with_others ? "Remove the picked keys" : "Remove this key", "Del")) {
            remove_key = frame;
          }
          if (!ImGui::IsItemHovered()) {
            Tooltip("Click to go to this key. Ctrl or Shift picks more, or drag over the list.", {});
          }
        } else if (i < camera.views.size()) {
          // How it is come to and left when that is not at speed, else its lens.
          const KeyEase ease = camera.views[i].ease;
          const std::string tag =
              ease == KeyEase::Smooth ? Format("%.0f\xC2\xB0", ShownLens(camera.views[i].fov)) : std::string(EaseLabel(ease));
          list->AddText(fonts_.caption, fonts_.caption->FontSize,
                        ImVec2(at.x + width - px(16) - TextWidth(fonts_.caption, tag),
                               at.y + std::round((height - fonts_.caption->FontSize) * 0.5f)),
                        ease == KeyEase::Smooth ? color::kTextFaint : color::kTextDim, tag.c_str());
        }
        ImGui::PopID();
        ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
        ImGui::Dummy(ImVec2(width, 0));
      }
    }
  }
  if (IsPlayerView(camera)) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const std::string note = "What the game showed while you played " +
                             (camera.detail.empty() ? std::string("the recording") : camera.detail) +
                             ": it has no keys and takes none. Look through it (V) or Play Cine to see it, and export it as it is.";
    Note(fonts_.caption, at.x + px(14), at.y + px(2), width - px(28), note.c_str());
    ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y));
  } else if (camera.keys.empty()) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, at.x + px(14), at.y + px(2), width - px(28),
         "No keys yet. Fly with the right mouse button held and click the middle button to key the view. K keys "
         "it too.");
    ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y));
  }
  // Last: `camera` lies in the document, which removing a key changes.
  if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) key_sweep_ = -1;
  if (go_to >= 0) {
    StopPlayback();
    doc_->SetPlayhead(go_to);
  }
  if (remove_key >= 0) {
    if (Picked(key_picks_, camera.id, remove_key) && key_picks_.frames.size() > 1) {
      RemovePickedKeys();
    } else if (doc_->RemoveKey(camera.id, remove_key)) {
      Notify("Key removed. Ctrl+Z brings it back.", 1);
    }
  }
}

// The film's actors: each one a soldier of the level the director took into the film with +.
// A click shows one on the actor page; a double click also brings the camera to it.
void DirectorUi::DrawActorList(ImDrawList* list, float width) {
  ImGui::Dummy(ImVec2(width, px(8)));
  {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    EtchH(list, at.x + px(14), at.x + width - px(14), at.y);
  }
  int actors = 0;
  for (const Item& item : doc_->shot().items) actors += item.kind == ItemKind::Actor ? 1 : 0;
  const std::string count = actors == 0 ? "None" : actors == 1 ? "1 actor" : std::to_string(actors) + " actors";
  if (FoldHeader("Actors", &actors_open_, count, true,
                 makes_soldiers_ ? "Add an actor: select your actor, then click the ground to place it"
                                 : "Add the person in the middle of the picture")) {
    actors_open_ = true;   // the one added is to be seen
    RunAction("add-actor");
  }
  if (!actors_open_) return;
  int remove = 0;
  uint64_t framed_soldier = 0;
  std::string framed_name;
  bool any = false;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Actor) continue;
    any = true;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float height = px(42);
    if (!ImGui::IsRectVisible(at, ImVec2(at.x + width, at.y + height))) {
      ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
      ImGui::Dummy(ImVec2(width, 0));
      continue;
    }
    const ActorInfo* info = ActorInfoOf(item.id);
    ImGui::PushID(item.id);
    if (ImGui::InvisibleButton("##actor", ImVec2(width, height))) PickActor(item.id, ImGui::GetIO().KeyCtrl);
    ImGui::SetItemAllowOverlap();
    if (record_boxes_) NoteBox("outliner:" + std::to_string(item.id));
    const bool framed = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    // A right click opens his menu (actor_menu.cpp), as on him in the picture.
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) OpenActorMenu(item.id, ImGui::GetIO().MousePos);
    const bool hovered = ImGui::IsMouseHoveringRect(at, ImVec2(at.x + width, at.y + height));
    const bool current = picks_.count(item.id) > 0;
    RowPlate(list, ImVec2(at.x + px(6), at.y + px(1)), ImVec2(at.x + width - px(6), at.y + height - px(1)), current, hovered);
    TapeStrip(list, ImVec2(at.x + px(14), at.y + px(10)), ImVec2(at.x + px(19), at.y + height - px(10)), Tape(item.tape),
              px(1.5f));
    // An actor that is not in the picture (hidden, or with no soldier here) is listed faintly.
    const bool drawn = info && info->visible && !item.hidden;
    const ImU32 icon_colour = current ? color::kText : color::kTextDim;
    DrawIcon(list, Icon::Actor, ImVec2(at.x + px(36), at.y + height * 0.5f), px(17),
             drawn ? icon_colour : WithAlpha(icon_colour, 90));
    const std::string distance = info && !hovered ? Distance(info->distance) : std::string();
    const float distance_width = distance.empty() ? 0.0f : TextWidth(fonts_.caption, distance) + px(8);
    const float text_x = at.x + px(54);
    const float room = width - (text_x - at.x) - (hovered ? px(40) : px(14)) - distance_width;
    const ImU32 name_colour = !drawn ? color::kTextFaint : current ? color::kText : Hex(0xD0D0D0);
    DrawTextFit(list, fonts_.body, ImVec2(text_x, at.y + px(5)), room, name_colour, item.name);
    std::string caption = info ? info->name : std::string("No person here");
    if (info && info->made) caption += ", new";
    if (info && item.hidden) caption += ", hidden";
    DrawTextFit(list, fonts_.caption, ImVec2(text_x, at.y + px(6) + fonts_.body->FontSize + px(1)), room,
                color::kTextFaint, caption);
    if (!distance.empty()) {
      list->AddText(fonts_.caption, fonts_.caption->FontSize,
                    ImVec2(at.x + width - px(14) - TextWidth(fonts_.caption, distance),
                           at.y + std::round((height - fonts_.caption->FontSize) * 0.5f)),
                    color::kTextFaint, distance.c_str());
    }
    if (hovered) {
      if (IconButton("remove", Icon::Close, ImVec2(at.x + width - px(36), at.y + std::round((height - px(24)) * 0.5f)), px(24),
                     "Remove " + item.name + " from the film", {})) {
        remove = item.id;
      }
      if (!ImGui::IsItemHovered() && info) {
        Tooltip(item.name + ": click to pick it, Ctrl+click to pick more, double-click to bring the camera to it, "
                            "right-click for " + item.name + "'s menu",
                {});
      }
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
    ImGui::Dummy(ImVec2(width, 0));
    if (framed && info) {
      framed_soldier = info->id;
      framed_name = item.name;
    }
  }
  if (!any) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, at.x + px(14), at.y + px(2), width - px(28),
         makes_soldiers_ ? "No actors yet. Click +, select your actor, then click the ground in the picture."
                         : "No actors yet. Turn the camera to a person and click + to take it into the film.");
    ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y));
  }
  // Last: both change what the rows were drawn from.
  if (framed_soldier && !host_->FrameActor(framed_soldier)) {
    Notify("The camera cannot be brought to " + framed_name + " now.", 2);
  }
  if (remove) RemoveActor(remove);
}

// --- right: properties -----------------------------------------------------------------------

int DirectorUi::TabTint(bool vehicle) const {
  const int id = vehicle ? ShownVehicle() : ShownActor();
  if (id == 0) return -1;
  for (const Item& item : doc_->shot().items) {
    if (item.id == id && item.kind == (vehicle ? ItemKind::Vehicle : ItemKind::Actor)) return item.tape;
  }
  return -1;
}

float DirectorUi::PageStrip(ImVec2 pos, float width) {
  struct Tab {
    Page page;
    const char* label;
  };
  static const Tab tabs[] = {{Page::Camera, "Camera"}, {Page::Look, "Look"},   {Page::World, "World"},
                             {Page::Light, "Light"},   {Page::Actor, "Actor"}, {Page::Vehicle, "Vehicle"},
                             {Page::Prop, "Prop"}};
  constexpr int kMost = static_cast<int>(sizeof(tabs) / sizeof(tabs[0]));
  // The last one is there only with a prop in the scene, or while its page shows.
  const int kTabs = page_ == Page::Prop || PropsIn(doc_->shot()) > 0 ? kMost : kMost - 1;
  const float height = px(32);
  // Words only, the page shown in amber. Each tab is as wide as its word needs with room
  // either side inside its box, and the strip's width is shared out so the tabs are even when
  // it is wide; narrower, every tab shrinks alike (TabCells, core/ui_layout.h). No word
  // touches the edge of the box around it.
  float words[kMost] = {};
  ImFont* font = fonts_.body;
  for (int i = 0; i < kTabs; ++i) words[i] = TextWidth(font, tabs[i].label);
  if (CellsNeed(words, kTabs, px(kCellRoomLeast)) > width) {   // a small window: the smaller letters, whole words
    font = fonts_.caption;
    for (int i = 0; i < kTabs; ++i) words[i] = TextWidth(font, tabs[i].label);
  }
  // Seven words do not fit the narrowest strip: the last is its icon there.
  const bool tight = kTabs == kMost && CellsNeed(words, kTabs, px(4)) > width;
  if (tight) words[kMost - 1] = px(14);
  const std::vector<float> cells = TabCells(words, kTabs, width, px(kCellRoomMost), px(kCellRoomLeast));
  ImDrawList* list = ImGui::GetWindowDrawList();
  Recessed(list, pos, ImVec2(pos.x + width, pos.y + height), px(7), color::kInset);
  // The face of the page shown sits this far inside its cell: the box's inset and its seam.
  const float inset = px(2) + Pixel();
  // The buttons first, so that a click moves the raised face from this frame on.
  float lefts[kMost] = {};
  float hover[kMost] = {};
  float x0 = pos.x;
  for (int i = 0; i < kTabs; ++i) {
    lefts[i] = x0;
    const float cell = cells[static_cast<size_t>(i)];
    x0 += cell;
    ImGui::SetCursorScreenPos(ImVec2(lefts[i], pos.y));
    ImGui::PushID(i);
    if (ImGui::InvisibleButton("##page", ImVec2(std::max(1.0f, cell), height))) {
      page_ = tabs[i].page;
      if (page_ == Page::Look) overlays_.shown = 0;   // back from an overlay to the page itself
    }
    hover[i] = Eased(ImGui::GetItemID(), ImGui::IsItemHovered() ? 1.0f : 0.0f, 0.1f);
    ImGui::PopID();
  }
  int current = 0;
  for (int i = 0; i < kTabs; ++i) {
    if (tabs[i].page == page_) current = i;
  }
  // The raised face slides from the page left to the page chosen, and the amber of the word
  // goes with it.
  const float at = Eased(ImGui::GetID("##page-face"), static_cast<float>(current), 0.16f);
  const int from = std::max(0, std::min(kTabs - 1, static_cast<int>(std::floor(at))));
  const int to = std::min(kTabs - 1, from + 1);
  const float part = std::max(0.0f, std::min(1.0f, at - static_cast<float>(from)));
  const float face_left = lefts[from] + (lefts[to] - lefts[from]) * part;
  const float face_right = lefts[from] + cells[static_cast<size_t>(from)] +
                           (lefts[to] + cells[static_cast<size_t>(to)] - lefts[from] - cells[static_cast<size_t>(from)]) * part;
  const ImVec2 thumb_min(std::round(face_left + px(2)), pos.y + px(2));
  const ImVec2 thumb_max(std::round(face_right - px(2)), pos.y + height - px(2));
  SoftShadow(list, thumb_min, thumb_max, px(5), px(2.5f), 90);
  Raised(list, thumb_min, thumb_max, px(5), Hex(0x505050), Hex(0x3E3E3E));
  for (int i = 0; i < kTabs; ++i) {
    const float cell = cells[static_cast<size_t>(i)];
    const float lit = std::max(0.0f, 1.0f - std::fabs(at - static_cast<float>(i)));
    ImU32 colour = Blend(Blend(color::kTextDim, color::kText, hover[i]), color::Accent(), lit);
    // The words Actor and Vehicle in the colour of the actor and the vehicle last picked (TabTint), fuller when
    // hovered or shown.
    if (tabs[i].page == Page::Actor || tabs[i].page == Page::Vehicle) {
      if (const int tape = TabTint(tabs[i].page == Page::Vehicle); tape >= 0) {
        // Toward a grey as light, so the word is tinted rather than coloured.
        colour = Blend(Tape(tape, static_cast<uint32_t>(std::lround(190.0f + 65.0f * std::max(hover[i], lit)))), Hex(0xB4B4B4), 0.45f);
      }
    }
    // Centred in its cell. A strip narrower than its words cuts them short rather than letting
    // them out of the box.
    if (tight && i == kMost - 1) {
      DrawIcon(list, Icon::Prop, ImVec2(std::round(lefts[i] + cell * 0.5f), pos.y + height * 0.5f), px(14), colour);
      if (hover[i] > 0) Tooltip(tabs[i].label, {});
      continue;
    }
    const float room = std::max(0.0f, cell - (tight ? px(1) : inset * 2));
    const float shown = std::min(words[i], room);
    DrawTextFit(list, font, ImVec2(std::round(lefts[i] + (cell - shown) * 0.5f), pos.y + std::round((height - font->FontSize) * 0.5f)),
                room, colour, tabs[i].label);
  }
  return height;
}

// A section of a page: a groove, its title, and a reset that puts the game's own values back.
bool DirectorUi::Section(const char* title, bool with_reset) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImDrawList* list = ImGui::GetWindowDrawList();
  EtchH(list, at.x, at.x + row_width_, at.y + px(10));
  list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(at.x, at.y + px(20)), color::kTextFaint, title);
  bool clicked = false;
  if (with_reset) {
    const char* label = "Reset";
    const float width = TextWidth(fonts_.caption, label) + px(12);
    const ImVec2 min(at.x + row_width_ - width, at.y + px(16));
    ImGui::SetCursorScreenPos(min);
    ImGui::PushID(title);
    clicked = ImGui::InvisibleButton("##reset", ImVec2(width, fonts_.caption->FontSize + px(8)));
    const bool hovered = ImGui::IsItemHovered();
    if (record_boxes_) NoteBox(std::string("section-reset:") + title);
    ImGui::PopID();
    if (hovered) list->AddRectFilled(min, ImVec2(min.x + width, min.y + fonts_.caption->FontSize + px(8)), color::kRaised, px(4));
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(min.x + px(6), min.y + px(4)),
                  hovered ? color::kText : color::kTextFaint, label);
    if (hovered) Tooltip(std::string("Put the game's own ") + title + " back", {});
  }
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(44)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  return clicked;
}

// A section that folds away to its title: a click on its title row folds or unfolds
// it. `aside` is said faintly at the row's right end. True when clicked; `*at` is the title row.
bool DirectorUi::FoldSection(const char* title, bool open, const std::string& aside, Rect* at_out) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImDrawList* list = ImGui::GetWindowDrawList();
  EtchH(list, at.x, at.x + row_width_, at.y + px(10));
  const float height = fonts_.caption->FontSize + px(12);
  const ImVec2 min(at.x, at.y + px(14));
  ImGui::SetCursorScreenPos(min);
  ImGui::PushID(title);
  const bool clicked = ImGui::InvisibleButton("##fold", ImVec2(row_width_, height));
  const bool hovered = ImGui::IsItemHovered();
  ImGui::PopID();
  if (at_out) *at_out = Rect{min.x, min.y, row_width_, height};
  const ImU32 ink = hovered ? color::kText : color::kTextFaint;
  // A small triangle: pointing right while folded, down while open.
  const float s = px(4);
  const ImVec2 c(min.x + s, min.y + px(6) + fonts_.caption->FontSize * 0.5f);
  if (open) {
    list->AddTriangleFilled(ImVec2(c.x - s, c.y - s * 0.6f), ImVec2(c.x + s, c.y - s * 0.6f), ImVec2(c.x, c.y + s * 0.7f), ink);
  } else {
    list->AddTriangleFilled(ImVec2(c.x - s * 0.6f, c.y - s), ImVec2(c.x - s * 0.6f, c.y + s), ImVec2(c.x + s * 0.7f, c.y), ink);
  }
  list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(min.x + s * 2 + px(6), min.y + px(6)), ink, title);
  if (!aside.empty()) {
    list->AddText(fonts_.caption, fonts_.caption->FontSize,
                  ImVec2(min.x + row_width_ - TextWidth(fonts_.caption, aside), min.y + px(6)), color::kTextFaint, aside.c_str());
  }
  if (hovered) Tooltip(open ? std::string("Fold ") + title + " away" : std::string("Show ") + title, {});
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(44)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  return clicked;
}

// Draws the label and leaves the cursor at the control, with the control's width set.
void DirectorUi::RowLabel(const char* label) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float label_width = std::round(row_width_ * label_share_);
  DrawTextFit(ImGui::GetWindowDrawList(), fonts_.body,
              ImVec2(at.x + label_indent_, at.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
              label_width - px(8) - label_indent_, color::kTextDim, label);
  ImGui::SetCursorScreenPos(ImVec2(at.x + label_width, at.y));
  ImGui::SetNextItemWidth(row_width_ - label_width);
}

float DirectorUi::KeyGutter() const { return px(24); }

bool DirectorUi::KeyMark(const char* id, const std::string& box, int state, const std::string& tip, bool* menu) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float size = px(20);
  const ImVec2 min(at.x, at.y + std::round((px(28) - size) * 0.5f));
  ImGui::SetCursorScreenPos(min);
  const bool hit = ImGui::InvisibleButton(id, ImVec2(size, size));
  const bool hovered = ImGui::IsItemHovered();
  if (menu) *menu = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right);
  if (record_boxes_) NoteBox(box);
  ImDrawList* list = ImGui::GetWindowDrawList();
  const ImVec2 c(min.x + size * 0.5f, min.y + size * 0.5f);
  const float r = px(hovered ? 6.5f : 5.5f);
  const ImU32 tint = state == 2 ? color::Accent() : state == 1 ? WithAlpha(color::Accent(), 200) : hovered ? color::kText : color::kTextDim;
  const ImVec2 points[4] = {ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y)};
  if (state == 2) {
    list->AddConvexPolyFilled(points, 4, tint);
  } else {
    list->AddPolyline(points, 4, tint, ImDrawFlags_Closed, std::max(1.0f, px(1.4f)));
  }
  if (hovered && !tip.empty()) Tooltip(tip, {});
  ImGui::SetCursorScreenPos(at);
  label_indent_ = KeyGutter();
  return hit;
}

bool DirectorUi::SliderField(const char* label, float* value, float low, float high, const std::string& text) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  RowLabel(label);
  const ImVec2 box_min = ImGui::GetCursorScreenPos();
  const float width = row_width_ - (box_min.x - at.x);
  const ImVec2 box_max(box_min.x + width, box_min.y + px(28));
  ImGui::PushID(label);
  ImGui::InvisibleButton("##slider", ImVec2(width, px(28)));
  field_box_ = Rect{box_min.x, box_min.y, width, px(28)};
  const bool active = ImGui::IsItemActive();
  const bool hovered = ImGui::IsItemHovered();
  bool changed = false;
  if (active) {
    const float t = std::max(0.0f, std::min(1.0f, (ImGui::GetIO().MousePos.x - box_min.x) / std::max(1.0f, width)));
    const float next = low + (high - low) * t;
    if (next != *value) {
      *value = next;
      changed = true;
    }
  }
  ImGui::PopID();
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float t = std::max(0.0f, std::min(1.0f, (*value - low) / (high - low)));
  // The value is read as text. How far along its range it is shows as a lit line in a groove
  // along the bottom of the well, where it can never run through the digits.
  Recessed(list, box_min, box_max, px(5), hovered || active ? color::kInsetHover : color::kInset);
  const float inset = px(6);
  const float groove_y = box_max.y - px(6);
  const float groove_h = std::max(2.0f, px(2));
  const ImVec2 groove_min(box_min.x + inset, groove_y);
  const ImVec2 groove_max(box_max.x - inset, groove_y + groove_h);
  list->AddRectFilled(groove_min, groove_max, color::kSeam, groove_h * 0.5f);
  if (t > 0) {
    const ImVec2 lit_max(groove_min.x + std::max(groove_h, (groove_max.x - groove_min.x) * t), groove_max.y);
    const ImU32 lit = active ? color::Accent() : hovered ? color::kText : color::kTextDim;
    list->AddRectFilled(groove_min, lit_max, lit, groove_h * 0.5f);
  }
  list->AddText(fonts_.body, fonts_.body->FontSize,
                ImVec2(box_min.x + px(8), box_min.y + std::round((px(28) - px(6) - fonts_.body->FontSize) * 0.5f)), color::kText,
                text.c_str());
  if (hovered || active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  return changed;
}

bool DirectorUi::ToggleField(const char* label, bool* value, bool closed) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  RowLabel(label);
  const ImVec2 box_min = ImGui::GetCursorScreenPos();
  ImGui::PushID(label);
  const float width = px(40);
  const float height = px(22);
  const ImVec2 sw_min(box_min.x, box_min.y + px(3));
  const ImVec2 sw_max(sw_min.x + width, sw_min.y + height);
  ImGui::SetCursorScreenPos(sw_min);
  const bool clicked = ImGui::InvisibleButton("##toggle", ImVec2(width, height)) && !closed;
  field_box_ = Rect{sw_min.x, sw_min.y, width, height};
  const bool hovered = ImGui::IsItemHovered();
  if (clicked) *value = !*value;
  // The knob slides across and the slot lights as it goes.
  const float on = Eased(ImGui::GetItemID(), *value ? 1.0f : 0.0f, 0.14f);
  ImGui::PopID();
  ImDrawList* list = ImGui::GetWindowDrawList();
  // A slot with a knob in it. On, the slot is lit; no halo around it, and no shine on the knob.
  Recessed(list, sw_min, sw_max, height * 0.5f, Blend(color::kInset, Shade(color::Accent(), 0.78f), on));
  const float radius = height * 0.5f - px(3);
  const ImVec2 knob(sw_min.x + height * 0.5f + (sw_max.x - sw_min.x - height) * on, sw_min.y + height * 0.5f);
  list->AddCircleFilled(knob, radius + Pixel(), Hex(0x000000, 90), 24);
  list->AddCircleFilled(knob, radius, closed ? Hex(0x5C5C5C) : Blend(hovered ? Hex(0xC4C4C4) : Hex(0xA6A6A6), Hex(0xF4F4F4), on), 24);
  list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(sw_max.x + px(10), box_min.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
                closed ? color::kTextFaint : color::kTextDim, *value ? "On" : "Off");
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  return clicked;
}

// A row of buttons set in one well, the chosen one raised and lit. Each is as wide as its word
// needs with room either side inside its box, as the page tabs are (TabCells,
// core/ui_layout.h). When even the least room does not fit beside the label, the well takes a
// line of its own under it.
int DirectorUi::ChoiceField(const char* label, const Choice* choices, int count, float value, Rect* well) {
  return CellsField(label, choices, count, &value, 0, 0, {}, well);
}

int DirectorUi::SeveralField(const char* label, const Choice* choices, int count, uint32_t lit, uint32_t off, const std::string& why_off,
                             Rect* well) {
  return CellsField(label, choices, count, nullptr, lit, off, why_off, well);
}

// ChoiceField's and SeveralField's row: with `value` one cell is lit, else those of `several`.
int DirectorUi::CellsField(const char* label, const Choice* choices, int count, const float* value, uint32_t several, uint32_t off,
                           const std::string& why_off, Rect* well) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float height = px(28);
  std::vector<float> words(static_cast<size_t>(std::max(0, count)));
  for (size_t i = 0; i < words.size(); ++i) words[i] = TextWidth(fonts_.body, choices[i].label);
  RowLabel(label);
  ImVec2 box_min = ImGui::GetCursorScreenPos();
  float width = row_width_ - (box_min.x - at.x);
  float below = 0;   // how much lower the row ends with the well on a line of its own
  if (count > 0 && CellsNeed(words.data(), count, px(kCellRoomLeast)) > width) {
    box_min = ImVec2(at.x, at.y + height + px(4));
    width = row_width_;
    below = height + px(4);
  }
  ImDrawList* list = ImGui::GetWindowDrawList();
  Recessed(list, box_min, ImVec2(box_min.x + width, box_min.y + height), px(5), color::kInset);
  if (well) *well = Rect{box_min.x, box_min.y, width, height};
  const std::vector<float> cells = TabCells(words.data(), count, width, px(kCellRoomMost), px(kCellRoomLeast));
  // The face of the chosen one sits this far inside its cell: the box's inset and its seam.
  const float inset = px(2) + Pixel();
  int clicked = -1;
  ImGui::PushID(label);
  // The cells and their buttons first; then the raised face, under the words.
  std::vector<ImVec2> mins(words.size());
  std::vector<ImVec2> maxs(words.size());
  std::vector<float> hover(words.size());
  std::vector<float> values(words.size());
  float x0 = box_min.x;
  for (int i = 0; i < count; ++i) {
    const size_t n = static_cast<size_t>(i);
    mins[n] = ImVec2(x0, box_min.y);
    x0 += cells[n];
    maxs[n] = ImVec2(i == count - 1 ? box_min.x + width : x0, box_min.y + height);
    values[n] = choices[i].value;
    ImGui::SetCursorScreenPos(mins[n]);
    ImGui::PushID(i);
    const bool closed = (off >> i & 1u) != 0;
    if (record_boxes_) boxes_[std::string("cell:") + label + ":" + choices[i].label] = Rect{mins[n].x, mins[n].y, maxs[n].x - mins[n].x, height};
    if (ImGui::InvisibleButton("##choice", ImVec2(std::max(1.0f, maxs[n].x - mins[n].x), maxs[n].y - mins[n].y)) &&
        (!closed || (several >> i & 1u) != 0)) {
      clicked = i;   // one that cannot be had can still be put out
    }
    const bool hovered = ImGui::IsItemHovered();
    hover[n] = Eased(ImGui::GetItemID(), hovered && !closed ? 1.0f : 0.0f, 0.1f);
    ImGui::PopID();
    if (hovered && closed) Tooltip(why_off, {});
    else if (hovered && choices[i].tip) Tooltip(choices[i].tip, {});
  }
  const auto face = [&](float left, float right) {
    const ImVec2 thumb_min(std::round(left + px(2)), box_min.y + px(2));
    const ImVec2 thumb_max(std::round(right - px(2)), box_min.y + height - px(2));
    SoftShadow(list, thumb_min, thumb_max, px(4), px(2.5f), 86);
    Raised(list, thumb_min, thumb_max, px(4), Hex(0x505050), Hex(0x3E3E3E));
  };
  // One is lit: the nearest to the value (core/ui_layout.h NearestChoice). Its face slides
  // from the one chosen before.
  const int chosen = value ? NearestChoice(values.data(), count, *value) : -1;
  const float face_at = chosen >= 0 ? Eased(ImGui::GetID("##face"), static_cast<float>(chosen), 0.16f) : -2.0f;
  if (chosen >= 0) {
    const int from = std::max(0, std::min(count - 1, static_cast<int>(std::floor(face_at))));
    const int to = std::min(count - 1, from + 1);
    const float part = std::max(0.0f, std::min(1.0f, face_at - static_cast<float>(from)));
    const size_t a = static_cast<size_t>(from);
    const size_t b = static_cast<size_t>(to);
    face(mins[a].x + (mins[b].x - mins[a].x) * part, maxs[a].x + (maxs[b].x - maxs[a].x) * part);
  }
  for (int i = 0; i < count && !value; ++i) {
    if (several >> i & 1u) face(mins[static_cast<size_t>(i)].x, maxs[static_cast<size_t>(i)].x);
  }
  for (int i = 0; i < count; ++i) {
    const size_t n = static_cast<size_t>(i);
    const bool closed = (off >> i & 1u) != 0;
    const float lit = !value ? (several >> i & 1u ? 1.0f : 0.0f) : std::max(0.0f, 1.0f - std::fabs(face_at - static_cast<float>(i)));
    const float room = std::max(0.0f, maxs[n].x - mins[n].x - inset * 2);
    const float text_width = std::min(room, words[n]);
    DrawTextFit(list, fonts_.body,
                ImVec2(std::round((mins[n].x + maxs[n].x - text_width) * 0.5f),
                       std::round(mins[n].y + (height - fonts_.body->FontSize) * 0.5f)),
                room, closed ? color::kTextFaint : Blend(Blend(color::kTextDim, color::kText, hover[n]), color::Accent(), lit),
                choices[i].label);
  }
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34) + below));
  ImGui::Dummy(ImVec2(row_width_, 0));
  return clicked;
}

bool DirectorUi::DropdownField(const char* id, const char* label, const std::vector<DropdownOption>& options,
                               int current, const std::string& tip, int* out_value) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  RowLabel(label);
  const ImVec2 box_min = ImGui::GetCursorScreenPos();
  const ImVec2 box_max(at.x + row_width_, box_min.y + px(28));
  ImGui::PushID(id);
  const bool clicked = ImGui::InvisibleButton("##box", ImVec2(std::max(1.0f, box_max.x - box_min.x), px(28)));
  const bool hovered = ImGui::IsItemHovered();
  if (record_boxes_) NoteBox(id);
  ImDrawList* list = ImGui::GetWindowDrawList();
  const bool open = ImGui::IsPopupOpen("##dropdown-list");
  Recessed(list, box_min, box_max, px(5), hovered || open ? color::kInsetHover : color::kInset);
  std::string shown = options.empty() ? std::string("None") : options.front().label;
  bool active = false;
  for (const DropdownOption& opt : options) {
    if (opt.value == current) {
      shown = opt.label;
      active = current != 0;
      break;
    }
  }
  DrawTextFit(list, fonts_.body,
              ImVec2(box_min.x + px(8), box_min.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
              std::max(0.0f, box_max.x - box_min.x - px(30)), active ? color::kText : color::kTextDim, shown);
  const ImVec2 chevron(box_max.x - px(13), box_min.y + px(14));
  list->AddTriangleFilled(ImVec2(chevron.x - px(4), chevron.y - px(2)), ImVec2(chevron.x + px(4), chevron.y - px(2)),
                          ImVec2(chevron.x, chevron.y + px(3)), hovered || open ? color::kText : color::kTextDim);
  if (hovered && !open && !tip.empty()) Tooltip(tip, {});
  if (clicked) ImGui::OpenPopup("##dropdown-list");
  bool changed = false;
  const float below = ImGui::GetIO().DisplaySize.y - box_max.y;
  const bool above = below < std::min(px(340), px(12 + 32 * static_cast<float>(options.size()))) && box_min.y > below;
  ImGui::SetNextWindowPos(ImVec2(box_min.x, above ? box_min.y - px(4) : box_max.y + px(4)),
                          ImGuiCond_Always, ImVec2(0, above ? 1.0f : 0.0f));
  ImGui::SetNextWindowSizeConstraints(ImVec2(box_max.x - box_min.x, 0), ImVec2(px(360), px(340)));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  const bool popup = ImGui::BeginPopup("##dropdown-list");
  ImGui::PopStyleVar(2);
  if (popup) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
    ImGui::PushFont(fonts_.body);
    for (size_t i = 0; i < options.size(); ++i) {
      const DropdownOption& opt = options[i];
      ImGui::PushID(static_cast<int>(i));
      const bool chosen = opt.value == current;
      if (MenuRow(opt.label.c_str(), opt.detail.empty() ? nullptr : opt.detail.c_str(), chosen, true) && !chosen) {
        if (out_value) *out_value = opt.value;
        changed = true;
      }
      if (record_boxes_) NoteBox(std::string(id) + ":" + std::to_string(i));
      ImGui::PopID();
    }
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::EndPopup();
  }
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  return changed;
}

static void ResetLens(Shot* shot) {
  const Shot defaults;
  shot->dof_focus_keys.clear();
  shot->dof_blur_keys.clear();
  shot->dof_focus_actor = 0;
  shot->focus_seconds = defaults.focus_seconds;
  shot->focus_offset = defaults.focus_offset;
  shot->focus_u = shot->focus_v = 0.5f;
  shot->focus_metres = defaults.focus_metres;
  shot->blur_amount = defaults.blur_amount;
  shot->bokeh_radius = defaults.bokeh_radius;
  shot->bokeh_highlights = defaults.bokeh_highlights;
  shot->bokeh_blades = 0;
  shot->dof_enabled = false;
  shot->optical_pull = true;
  shot->dof_bypass = true;
}

void DirectorUi::DrawPage(Page page) {
  ImDrawList* list = ImGui::GetWindowDrawList();
  outfit_rect_ = Rect{};

  // Labels take the room the longest one on the page needs, within limits: the controls keep
  // more than half of the row.
  label_share_ = 0.42f;
  if (row_width_ > 0) {
    float widest = 0;
    for (const KnobRow& row : kRows) {
      if (row.page == page && host_->Has(row.knob)) widest = std::max(widest, TextWidth(fonts_.body, row.label));
    }
    // The Look page's names start after the column of their key diamonds.
    const float gutter = page == Page::Look ? KeyGutter() : 0.0f;
    label_share_ = std::min(page == Page::Look ? 0.54f : 0.5f, std::max(0.42f, (widest + px(12) + gutter) / row_width_));
  }

  if (page == Page::Actor) {
    DrawActorPage();
    return;
  }
  if (page == Page::Light) {
    DrawLightPage();   // lights_ui.cpp
    return;
  }
  if (page == Page::Vehicle) {
    DrawVehiclePage();   // vehicles_ui.cpp
    return;
  }
  if (page == Page::Prop) {
    DrawPropPage();   // props_ui.cpp
    return;
  }
  if (page == Page::Look && overlays_.shown && DrawOverlayPage()) return;   // overlays_ui.cpp: the one picked
  if (page == Page::Look && host_->Has(Knob::LookVignette)) PresetRow();
  if (page == Page::World && host_->TravelState().can) {
    Section("Location", false);
    DrawGoToPlace();
  }

  if (page == Page::Camera) {
    const Item* camera = Camera();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    if (!camera) {
      Note(fonts_.body, at.x, at.y, row_width_, "No camera. Add one with the plus in the outliner.");
      return;
    }
    // Header: tape and name, then how many keys it has.
    TapeStrip(list, ImVec2(at.x, at.y + px(4)), ImVec2(at.x + px(5), at.y + px(46)), Tape(camera->tape), px(1.5f));
    ImGui::PushFont(fonts_.title);
    std::string name = camera->name;
    const int id = camera->id;
    const std::string old_name = camera->name;
    if (TitleField("##name", &name, ImVec2(at.x + px(12), at.y + px(1)), row_width_ - px(12), px(30), px(6), px(5)) &&
        !name.empty()) {
      if (Item* item = doc_->EditItem(id, "Rename " + old_name, "name")) item->name = name;
    }
    if (ImGui::IsItemDeactivated()) doc_->EndGesture();
    ImGui::PopFont();
    if (const Item* now = Camera()) {
      list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(at.x + px(18), at.y + px(32)), color::kTextFaint,
                    CameraCaption(*now, doc_->film().fps).c_str());
    }
    float after = at.y + px(52);
    const Item* selected = Camera();
    if (phone_take_.armed() || phone_take_.active() || (selected && (selected->phone_walk || selected->phone_portrait || selected->phone_overlay || selected->phone_seed))) {
      const bool taking = phone_take_.active();
      const bool armed = phone_take_.armed();
      const float end = at.x + row_width_ - (armed ? px(88) : 0);
      if (TextButton("##phone-take", taking ? "Stop & export phone take" : armed ? "Start recording  (Space)" : "Record phone take",
                     ImVec2(at.x, after), ImVec2(end, after + px(30)),
                     taking ? "Space also stops recording and opens export"
                            : armed ? "Use this angle as the opening frame and start playback"
                                    : "Pause to frame your first shot. Space starts and stops recording.")) {
        TogglePhoneTake();
      }
      if (record_boxes_) NoteBox("camera:phone-take");
      if (armed && TextButton("##cancel-phone", "Cancel", ImVec2(end + px(6), after),
                              ImVec2(at.x + row_width_, after + px(30)), "Leave setup without recording")) {
        phone_take_.Cancel();
      }
      after += px(36);
    }
    ImGui::SetCursorScreenPos(ImVec2(at.x, after));
    ImGui::Dummy(ImVec2(row_width_, 0));
  }

  bool any = false;
  if (page == Page::Look) {
    ImGui::SetNextItemWidth(row_width_);
    ImGui::InputTextWithHint("##find-look", "Search effects", look_filter_, sizeof(look_filter_));
    bool overlays = !look_filter_[0] || ImStristr("Overlays", nullptr, look_filter_, nullptr);
    for (int i = 0; i < kOverlayKinds; ++i) overlays = overlays || ImStristr(OverlayInfo(static_cast<OverlayKind>(i)).label, nullptr, look_filter_, nullptr);
    if (overlays) DrawOverlayList();
    any = overlays;
  }
  const char* section = nullptr;
  for (size_t i = 0; i < kRowCount; ++i) {
    const KnobRow& row = kRows[i];
    if (row.page != page || !host_->Has(row.knob)) continue;
    // Keys of the time of day stop the game's clock.
    if (row.knob == Knob::WorldClock && !doc_->shot().hour_keys.empty()) continue;
    if (page == Page::Look && look_filter_[0] && !ImStristr(row.label, nullptr, look_filter_, nullptr) &&
        !ImStristr(row.section, nullptr, look_filter_, nullptr) &&
        !(std::strcmp(row.section, "Depth of field") == 0 &&
          ImStristr("dof focus distance auto-focus pin track aperture f-stop blur smoothing offset bokeh shape blades highlights", nullptr, look_filter_, nullptr))) continue;
    // Show primary strength & quality controls inline when their effect is switched on so users see them right away.
    const bool inline_strength = (row.knob == Knob::LookVignetteAmount || row.knob == Knob::LookGrainAmount ||
                                  row.knob == Knob::LookMotionBlur || row.knob == Knob::LookMotionBlurQuality) &&
                                 row.needs != kNone && host_->Has(row.needs) && host_->Get(row.needs) > 0.5f;
    if (row.needs != kNone && row.needs != Knob::LookDof && !inline_strength && host_->Has(row.needs)) continue;
    if (!section || std::strcmp(section, row.section) != 0) {
      section = row.section;
      if (Section(section, true)) {
        if (page == Page::Look && std::strcmp(section, "Depth of field") == 0) {
          ResetLens(doc_->EditShot("Reset depth of field"));
        }
        std::vector<Knob> knobs;
        for (const KnobRow& other : kRows) {
          if (other.page == page && std::strcmp(other.section, section) == 0 && host_->Has(other.knob)) knobs.push_back(other.knob);
        }
        doc_->ClearLook(ChannelsOf(*host_, knobs), page == Page::Look && std::strcmp(section, "Picture") == 0,
                        std::string("Reset ") + section, "look-reset");   // one step with what the host resets as an edit
        for (const Knob knob : knobs) {
          // The picked keys' too, as with the sliders, in one step of undo.
          if (knob == Knob::CameraFov) SetPickedKeys(knob, host_->GameFov(), "key-lens-reset");
          if (knob == Knob::CameraRoll) SetPickedKeys(knob, 0.0f, "key-lens-reset");
          host_->Reset(knob);
        }
        doc_->EndGesture();
      }
    }
    any = true;
    if (row.knob == Knob::LookLut) {
      DrawLutFile();   // lut_ui.cpp
      if (doc_->film().look.lut.empty()) continue;
    }
    DrawKnobRow(i, row.knob != Knob::LookDof && row.knob != Knob::LookVignette && row.knob != Knob::LookMotionBlurOn);
    if (row.knob == Knob::WorldHour) DrawDayMoments();   // hour_ui.cpp
    // Keep the keyable focus and blur controls above the optional lens settings.
    if (row.knob == Knob::LookDofBlur || (row.knob == Knob::LookDof && !host_->Has(Knob::LookDofBlur)))
      DrawLookCurves();
    if (row.knob == Knob::WorldOwnSoldier) DrawOwnOutfit();
  }
  // The camera page ends with its path (how the camera comes to a key and leaves it) and the actor it
  // works with, below it so that the path's controls stay where they were.
  if (page == Page::Camera) {
    // A player view has no path of keys and works with no actor: what the game showed is all it is.
    if (const Item* camera = Camera(); camera && !IsPlayerView(*camera) && !EmptyPhone(*camera)) DrawKeyEase(*camera);
    if (const Item* camera = Camera(); camera && !IsPlayerView(*camera) && !EmptyPhone(*camera)) DrawCameraRig(*camera);
    if (const Item* camera = Camera()) DrawHandheld(*camera);
  }
  if (!any && page != Page::Camera) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.body, at.x, at.y + px(6), row_width_,
         page == Page::Look ? (look_filter_[0] ? "No matching effects." : "No picture controls available.")
                            : "None of the world's settings can be reached yet.");
  }
  // The look page ends with the DoF auto-focus; the world page keeps Calm stage
  // above the fold and, for a film that has one, its speed ramp right below it.

  if (page == Page::World) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    RowLabel("Aimed car");
    const ImVec2 btn = ImGui::GetCursorScreenPos();
    const float btn_w = std::max(px(76), TextWidth(fonts_.body, "Hide") + px(28));
    if (TextButton("##hide-outside", "Hide", ImVec2(btn.x, btn.y + px(1)), ImVec2(btn.x + btn_w, btn.y + px(27)),
                   "Aim at an empty street or leftover car outside your film to hide it. Move closer if it is too far away.")) {
      host_->HideOutsideCar();
    }
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
    ImGui::Dummy(ImVec2(row_width_, 0));
    const int result = host_->HiddenCarResult();
    if (result) Notify(result > 0 ? "Vehicle hidden." : "Aim at an empty car outside the film.", result > 0 ? 1 : 0);
    DrawWorldCueSection();
    DrawGameSection();
    DrawSpeedRamp();
  }
}

void DirectorUi::DrawLookCurves() {
  if (!host_->Has(Knob::LookDofFocus)) return;
  const Shot& shot = doc_->shot();
  const int target = shot.dof_focus_actor;
  const float left = ImGui::GetCursorScreenPos().x;
  const auto next = [&] { ImGui::SetCursorScreenPos(ImVec2(left, ImGui::GetCursorScreenPos().y)); };
  std::vector<DropdownOption> targets{{0, "Manual", "Fixed or keyed"}, {-1, "Follow pin", "Scene surface"}};
  for (const Item& item : shot.items) {
    if (item.kind == ItemKind::Actor || item.kind == ItemKind::Vehicle)
      targets.push_back({item.id, item.name, item.kind == ItemKind::Vehicle ? "Vehicle" : "Face"});
  }
  label_indent_ = KeyGutter();
  int chosen = target;
  if (DropdownField("auto-focus", "Focus on", targets, target,
                    "Follow a face, vehicle or surface under the pin. Missing targets hold the last distance.", &chosen)) {
    if (chosen && !shot.dof_focus_keys.empty()) {
      Notify("Focus keys control this shot. Remove them before tracking.", 1);
    } else {
      const float distance = host_->Get(Knob::LookDofFocus);
      Shot* edit = doc_->EditShot("Change focus target");
      edit->dof_focus_actor = chosen;
      edit->focus_metres = std::clamp(distance, 0.1f, 500.0f);
      edit->dof_enabled = true;
      edit->dof_bypass = false;
      host_->Set(Knob::LookDof, 1.0f);
    }
  }
  if (!shot.dof_focus_keys.empty()) {
    next();
    int optical = shot.optical_pull;
    if (DropdownField("lens-pull", "Focus pull", {{1, "Optical", "Even blur"}, {0, "Metres", "Even distance"}},
                      optical, "Optical eases through lens power. Metres uses the original focus curve.", &optical))
      doc_->EditShot("Change focus pull")->optical_pull = optical != 0;
  }
  if (target && shot.dof_focus_keys.empty()) {
    const auto adjust = [&](const char* name, float Shot::*member, float low, float high, const std::string& text) {
      next();
      float value = shot.*member;
      if (SliderField(name, &value, low, high, text)) {
        doc_->EditShot(name, "focus-control")->*member = value;
        look_sliding_ = true;
      }
    };
    if (target == -1) {
      adjust("Pin X", &Shot::focus_u, 0, 1, Format("%.1f%%", shot.focus_u * 100));
      adjust("Pin Y", &Shot::focus_v, 0, 1, Format("%.1f%%", shot.focus_v * 100));
    }
    adjust("Smoothing", &Shot::focus_seconds, 0, 3, shot.focus_seconds == 0 ? "Instant" : Format("%.2f s", shot.focus_seconds));
    adjust("Focus offset", &Shot::focus_offset, -5, 5, Format("%+.2f m", shot.focus_offset));
  }
  if (host_->Has(Knob::LookDofBlur)) {
    float blur = host_->Get(Knob::LookDofBlur);
    const bool animated = SampleLookCurve(shot.dof_blur_keys, doc_->time(), &blur);
    // Along the slider a stop is always as far as the next one, the most Blur there is at the left. The same number as Blur,
    // told as a lens.
    const float aperture = FNumberOfBlur(blur);
    constexpr float kSmallest = 22.0f;
    float stop = std::log2(aperture);
    next();
    const bool moved = SliderField("Aperture", &stop, std::log2(kWidestFNumber), std::log2(kSmallest),
                                   aperture == kSharpFNumber ? "Sharp" : Format("f/%.1f", aperture));
    if (record_boxes_) boxes_["lens-stop"] = field_box_;
    if (ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y), ImVec2(field_box_.x + field_box_.w, field_box_.y + field_box_.h)) &&
        !ImGui::IsAnyItemActive())
      Tooltip("Lower f-numbers give more blur. Uses the same keys as Blur.", {});
    if (moved) {
      const float value = ClampLookValue(LookChannel::DofBlur, kBlurOfFNumber / std::exp2(stop));
      Shot* edit = doc_->EditShot("Set aperture", "look-key");
      edit->dof_enabled = true;
      edit->dof_bypass = false;
      if (animated) SetLookKey(&edit->dof_blur_keys, doc_->playhead(), value);
      else edit->blur_amount = value;
      look_sliding_ = true;
      host_->Set(Knob::LookDofBlur, value);
      host_->Set(Knob::LookDof, 1.0f);
    }
  }
  if (OffersFocusView()) {
    next();
    const bool closed = !host_->NoFocus().empty();
    bool shown = host_->FocusShown() && !closed;
    const bool changed = ToggleField("Show focus", &shown, closed);
    if (record_boxes_) boxes_["look:show-focus"] = field_box_;
    if (ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y), ImVec2(field_box_.x + field_box_.w, field_box_.y + field_box_.h)))
      Tooltip("What is sharp keeps its colour. Warm is nearer than the focus, cool is farther. Never in a still or a video", {});
    if (changed) host_->ShowFocus(shown);
    if (const std::string why = FocusWords(); !why.empty()) {
      next();
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + row_width_);
      ImGui::TextDisabled("%s", why.c_str());
      ImGui::PopTextWrapPos();
      ImGui::Dummy(ImVec2(0, px(5)));
    }
  }
  if (host_->GradesItself()) {
    next();
    bool bokeh = shot.bokeh_radius > 0;
    const bool switched = ToggleField("Depth bokeh", &bokeh);
    if (record_boxes_) boxes_["look:depth-bokeh"] = field_box_;
    if (switched) {
      Shot* edit = doc_->EditShot("Switch depth bokeh");
      edit->bokeh_radius = bokeh ? 12.f : 0.f;
      if (bokeh) {
        edit->dof_enabled = true;
        edit->dof_bypass = false;
        host_->Set(Knob::LookDof, 1);
      }
    }
    if (bokeh) {
      next();
      float radius = shot.bokeh_radius, gain = shot.bokeh_highlights;
      if (SliderField("Max radius", &radius, 1, 24, Format("%.1f px", radius))) {
        doc_->EditShot("Bokeh radius", "bokeh-radius")->bokeh_radius = radius;
        look_sliding_ = true;
      }
      next();
      int shape = shot.bokeh_blades;
      if (DropdownField("bokeh-shape", "Shape", {{0,"Round",""}, {3,"Triangle",""}, {4,"Square",""}, {5,"Pentagon",""},
                        {6,"Hexagon",""}, {7,"Heptagon",""}, {8,"Octagon",""}, {9,"Nonagon",""}}, shape,
                        "The outline of defocused lights", &shape))
        doc_->EditShot("Aperture shape")->bokeh_blades = shape;
      next();
      if (SliderField("Highlights", &gain, 0, 1, Format("%.0f%%", gain * 100))) {
        doc_->EditShot("Bokeh highlights", "bokeh-gain")->bokeh_highlights = gain;
        look_sliding_ = true;
      }
      next();
      ImGui::TextDisabled("%s", host_->DepthLensReady() ? "Scene depth active" : "Using the game lens");
      ImGui::Dummy(ImVec2(0, px(5)));
    }
  }
  label_indent_ = 0;
}

// A row of a value's keys on the timeline, as a property with keyframes shows them under its layer: a
// diamond at each. A click on one goes there, a drag moves it in time, a right-click takes it away.
DirectorUi::KeyRowDid DirectorUi::ValueKeyRow(ImDrawList* rows, int slot, const std::string& row_box, const std::string& key_box,
                                              const char* label, const std::vector<int>& frames, const std::vector<ImU32>& tints,
                                              float left, float header, float width, float row, float lane_x, float lane_w,
                                              float span) {
  KeyRowDid did;
  const float height = std::round(row * 0.8f);
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const bool mine = look_key_channel_ == slot;
  const float win_y = ImGui::GetWindowPos().y;
  const float win_h = ImGui::GetWindowHeight();
  if (!mine && !record_boxes_ && (at.y + height < win_y - height * 1.5f || at.y > win_y + win_h + height * 1.5f)) {
    ImGui::Dummy(ImVec2(width, height));
    return did;
  }
  const ImVec2 m = ImGui::GetIO().MousePos;
  const auto x_of = [&](double frame) { return std::round(lane_x + lane_w * static_cast<float>(frame) / span); };
  const auto frame_of = [&](float x) { return static_cast<int>(std::round((x - lane_x) / lane_w * span)); };
  const float cy = std::round(at.y + height * 0.5f);
  ImGui::PushID("value-keys");
  ImGui::PushID(slot);
  did.head = ImGui::InvisibleButton("##head", ImVec2(header, height));
  const bool head_hovered = ImGui::IsItemHovered();
  ImGui::SameLine(0, 0);
  ImGui::InvisibleButton("##lane", ImVec2(std::max(1.0f, width - header), height));
  const bool hovered = ImGui::IsItemHovered();
  const bool activated = ImGui::IsItemActivated();
  const bool active = ImGui::IsItemActive();
  const bool deactivated = ImGui::IsItemDeactivated();
  const bool right_clicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);
  if (head_hovered) Tooltip(std::string("The keys of ") + label, {});

  // The key under the pointer (frames is ascending).
  int under = -1;
  if (hovered && std::fabs(m.y - cy) <= px(9) && !frames.empty()) {
    float nearest = px(7);
    const float inv_w = span / std::max(1.0f, lane_w);
    const float hit_frames = (px(8) + 1.0f) * inv_w;
    const float center_f = (m.x - lane_x) * inv_w;
    const int f0 = static_cast<int>(std::floor(center_f - hit_frames)) - 1;
    const int f1 = static_cast<int>(std::ceil(center_f + hit_frames)) + 1;
    const auto it0 = std::lower_bound(frames.begin(), frames.end(), f0);
    const auto it1 = std::upper_bound(it0, frames.end(), f1);
    for (auto it = it0; it != it1; ++it) {
      const float distance = std::fabs(m.x - x_of(*it));
      if (distance <= nearest) {
        nearest = distance;
        under = *it;
      }
    }
  }
  if (activated) {
    if (under >= 0) {
      StopPlayback();
      look_key_channel_ = slot;
      look_key_frame_ = under;
      look_key_dragging_ = false;
    } else {
      look_key_channel_ = -1;
    }
  }
  const bool mine_now = look_key_channel_ == slot;
  if (active && mine_now && ImGui::IsMouseDragging(ImGuiMouseButton_Left, px(3))) {
    look_key_dragging_ = true;
    // Moved in time: within the film, never onto another key of the same value.
    const int wanted = std::clamp(frame_of(m.x), 0, std::max(0, doc_->shot().length - 1));
    if (wanted != look_key_frame_ && !std::binary_search(frames.begin(), frames.end(), wanted)) {
      did.from = look_key_frame_;
      did.to = wanted;
      look_key_frame_ = wanted;
    }
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
  }
  if (deactivated && mine_now) {
    if (look_key_dragging_) {
      did.ended = true;
    } else {
      doc_->SetPlayhead(look_key_frame_);
    }
    look_key_dragging_ = false;
    look_key_channel_ = -1;
  }
  if (right_clicked && under >= 0) {
    did.removed = under;
    under = -1;
  }
  if (hovered && under >= 0 && !active) {
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    Tooltip("Click to go to this key, drag to move it, right-click to take it away", {});
  }

  // The name plate, indented under the tracks, and the lane with its keys.
  const ImVec2 lane_min(left + header + Pixel(), at.y);
  const ImVec2 lane_max(left + width, at.y + height);
  rows->AddRectFilled(lane_min, lane_max, Hex(0x141414));
  HLine(rows, lane_min.x, lane_max.x, at.y + height - Pixel(), Hex(0x0B0B0B));
  KeyDiamond(rows, ImVec2(left + px(34), cy), px(4), head_hovered ? color::kText : color::kTextDim);
  DrawTextFit(rows, fonts_.caption, ImVec2(left + px(50), std::round(cy - fonts_.caption->FontSize * 0.5f)), header - px(60),
              head_hovered ? color::kText : color::kTextDim, label);
  if (record_boxes_) boxes_[row_box] = Rect{left, at.y, width, height};
  rows->PushClipRect(lane_min, lane_max, true);
  if (frames.size() > 1) {
    // From its first key to its last the value is on its way.
    rows->AddLine(ImVec2(x_of(frames.front()), cy), ImVec2(x_of(frames.back()), cy), Hex(0x3A3A3A), std::max(1.0f, Pixel()));
  }
  const int playhead = doc_->playhead();
  const KeyLane lane = LaneOfKeys("timeline", slot);
  KeyPile pile(rows);
  // The one held: where it is drawn, as the caller moves it only after this.
  const int held_at = did.to >= 0 ? did.from : look_key_frame_;
  const float inv_w = span / std::max(1.0f, lane_w);
  const int min_f = static_cast<int>(std::floor((lane_min.x - px(40) - lane_x) * inv_w)) - 1;
  const int max_f = static_cast<int>(std::ceil((lane_max.x + px(40) - lane_x) * inv_w)) + 1;
  const auto vis_begin = std::lower_bound(frames.begin(), frames.end(), min_f);
  const auto vis_end = std::upper_bound(vis_begin, frames.end(), max_f);
  for (auto it = vis_begin; it != vis_end; ++it) {
    const size_t k = static_cast<size_t>(it - frames.begin());
    const int frame = *it;
    const float x = x_of(frame);
    if (x < lane_min.x - px(40) || x > lane_max.x + px(40)) continue;
    const bool held = mine_now && frame == held_at;
    const bool over = under == frame;
    // A colour's key keeps its own colour.
    const ImU32 tint = k < tints.size() ? tints[k] : color::Accent();
    const bool white = k >= tints.size() && !held && (frame == playhead || over);
    const float r = pile.Put(ImVec2(x, cy), px(5.0f), white ? color::kText : tint,
                             LookOfKey(lane, frame, over, held, held && look_key_dragging_));
    if (record_boxes_) boxes_[key_box + ":" + std::to_string(k)] = Rect{x - r, cy - r, r * 2, r * 2};
  }
  pile.Finish();
  rows->PopClipRect();
  ImGui::PopID();
  ImGui::PopID();
  return did;
}

namespace {

// A key of a list moved from a frame to another, the list kept in the order of its frames.
void MoveKey(std::vector<LookKey>* keys, int from, int to) {
  for (LookKey& key : *keys) {
    if (key.frame == from) key.frame = to;
  }
  std::sort(keys->begin(), keys->end(), [](const LookKey& a, const LookKey& b) { return a.frame < b.frame; });
}

std::vector<int> FramesOf(const std::vector<LookKey>& keys) {
  std::vector<int> frames;
  for (const LookKey& key : keys) frames.push_back(key.frame);
  return frames;
}

}  // namespace

const char* DirectorUi::LookLabel(LookChannel channel) {
  for (const KeyedKnob& keyed : kKeyed) {
    if (keyed.channel != channel) continue;
    for (const KnobRow& row : kRows) {
      if (row.knob == keyed.knob) return row.label;
    }
  }
  return LookChannelName(channel);
}

// The look's keys on the timeline: a row for each value of the Look page that has keys, and for the time of day, under the
// cameras' tracks. A click on a row's name shows its page.
void DirectorUi::LookKeyRows(ImDrawList* rows, float left, float header, float width, float row, float lane_x, float lane_w,
                             float span) {
  for (const KeyedKnob& keyed : kKeyed) {
    const LookChannel channel = keyed.channel;
    const std::vector<LookKey>& keys = LookKeysOf(doc_->shot(), channel);
    if (keys.empty()) continue;
    const std::vector<int> frames = FramesOf(keys);
    const char* name = LookChannelName(channel);
    const char* label = LookLabel(channel);
    const std::string row_box = record_boxes_ ? std::string("look-keys:") + name : std::string();
    const std::string key_box = record_boxes_ ? std::string("look-key:") + name : std::string();
    const KeyRowDid did = ValueKeyRow(rows, LookKeyList(channel), row_box, key_box,
                                      label, frames, {}, left, header, width, row, lane_x, lane_w, span);
    if (did.head) {
      page_ = channel == LookChannel::Hour ? Page::World : Page::Look;
      overlays_.shown = 0;
      panels_.right = true;
    }
    if (did.to >= 0) MoveKey(&LookKeysOf(*doc_->EditShot(std::string("Move key of ") + label, "drag-value-key"), channel), did.from, did.to);
    if (did.ended) doc_->EndGesture();
    if (did.removed >= 0) {
      RemoveLookKey(&LookKeysOf(*doc_->EditShot(std::string("Remove key of ") + label), channel), did.removed);
      Notify("Key removed. Ctrl+Z brings it back.", 1);
    }
  }
}

// The keys of a light's brightness, reach and colour: a row for each that has keys, under the light's
// track. A colour's keys are diamonds in their colours. A click on a row's name shows the light.
void DirectorUi::LightKeyRows(ImDrawList* rows, const Item& item, float left, float header, float width, float row, float lane_x,
                              float lane_w, float span) {
  const int item_id = item.id;
  const Item* light = &item;
  uint64_t rev = doc_->revision();
  for (int i = 0; i < kLightValueCount; ++i) {
    const LightValue value = static_cast<LightValue>(i);
    if (doc_->revision() != rev) {   // re-find only if a prior row mutated the document
      rev = doc_->revision();
      light = nullptr;
      for (const Item& one : doc_->shot().items) {
        if (one.id == item_id) {
          light = &one;
          break;
        }
      }
    }
    if (!light || LightKeysOf(*light, value).empty()) continue;
    const std::vector<LookKey>& keys = LightKeysOf(*light, value);
    std::vector<ImU32> tints;
    if (value == LightValue::Colour) {
      tints.reserve(keys.size());
      for (const LookKey& key : keys) {
        const uint32_t rgb = static_cast<uint32_t>(ClampLightValue(value, key.value));
        tints.push_back(IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 255));
      }
    }
    const std::string tail = record_boxes_ ? std::to_string(item_id) + ":" + LightValueName(value) : std::string();
    const std::string row_box = record_boxes_ ? "light-keys:" + tail : std::string();
    const std::string key_box = record_boxes_ ? "light-key:" + tail : std::string();
    const std::string title = LightValueTitle(value);
    const KeyRowDid did = ValueKeyRow(rows, LightKeyList(item_id, value), row_box, key_box, title.c_str(),
                                      FramesOf(keys), tints, left, header, width, row, lane_x, lane_w, span);
    if (did.head) {
      light_ = item_id;
      page_ = Page::Light;
      panels_.right = true;
    }
    if (did.to >= 0) {
      if (Item* edit = doc_->EditItem(item_id, "Move key of the light's " + title, "drag-value-key")) {
        MoveKey(&LightKeysOf(*edit, value), did.from, did.to);
      }
    }
    if (did.ended) doc_->EndGesture();
    if (did.removed >= 0) {
      if (Item* edit = doc_->EditItem(item_id, "Remove key of the light's " + title)) RemoveLookKey(&LightKeysOf(*edit, value), did.removed);
      Notify("Key removed. Ctrl+Z brings it back.", 1);
    }
  }
}

void DirectorUi::DrawTransformFields(const Item& item, bool is_prop, bool is_air, const char* gesture) {
  ImGui::PushID(item.id);
  ImGui::PushID("tfields");
  const int playhead = doc_->playhead();
  const bool has_tkeys = !item.transform_keys.empty();

  TransformSample base;
  for (int i = 0; i < 3; ++i) base.position[i] = item.position[i];
  float wrapped_heading = std::fmod(item.heading, 360.0f);
  if (wrapped_heading < 0.0f) wrapped_heading += 360.0f;
  base.heading = is_prop ? item.heading : wrapped_heading;
  base.pitch = item.tilt[0];
  base.roll = item.tilt[1];

  TransformSample cur = base;
  if (has_tkeys) SampleTransformTrack(item.transform_keys, doc_->scene_time(), &cur, &base);

  float vals[6] = {cur.position[0], cur.position[1], cur.position[2], cur.heading, cur.pitch, cur.roll};
  static const char* const kLabels[6] = {"X", "Y", "Z", "Yaw", "Pitch", "Roll"};
  static const char* const kBoxIds[6] = {"transform:x", "transform:y", "transform:z",
                                         "transform:yaw", "transform:pitch", "transform:roll"};
  static const char* const kDragIds[6] = {"##tf-x", "##tf-y", "##tf-z", "##tf-yaw", "##tf-pitch", "##tf-roll"};
  static const char* const kTips[6] = {
      "World X position in metres",
      "World height (Y) in metres",
      "World Z position in metres",
      "Heading / yaw in degrees (supports >360 when keyed)",
      "Pitch in degrees (nose up/down)",
      "Roll / bank in degrees (barrel rolls supported when keyed)"};
  const float steps[6] = {0.05f, is_prop ? 0.01f : 0.05f, 0.05f, 0.5f, 0.5f, 0.5f};

  int edited_axis = -1;
  bool done = false;
  for (int ax = 0; ax < 6; ++ax) {
    const bool animated = HasAxisKeys(item.transform_keys, ax);
    const bool at_head = HasAxisKeyAt(item.transform_keys, playhead, ax);
    const std::string tip = at_head
                                ? std::string("Key on ") + kLabels[ax] + " here: click to remove. Right-click for options"
                                : animated ? std::string("Key ") + kLabels[ax] + " at playhead. Right-click for options"
                                           : std::string("Key ") + kLabels[ax] + " at playhead";
    bool open_menu = false;
    ImGui::PushID(ax);
    const bool mark_hit = KeyMark("##ax-key", record_boxes_ ? std::string(kBoxIds[ax]) : std::string(),
                                  at_head ? 2 : animated ? 1 : 0, tip, &open_menu);
    if (mark_hit) {
      if (Item* edit = doc_->EditItem(item.id, at_head ? std::string("Remove ") + kLabels[ax] + " key"
                                                       : std::string("Key ") + kLabels[ax])) {
        if (at_head) {
          RemoveTransformAxisKey(&edit->transform_keys, playhead, ax);
        } else {
          SetTransformAxisKey(&edit->transform_keys, playhead, ax, vals[ax], cur);
        }
        doc_->EndGesture();
      }
    }
    const char* popup_id = "##ax-key-menu";
    if (open_menu) ImGui::OpenPopup(popup_id);
    if (ImGui::BeginPopup(popup_id)) {
      const int prev = PrevTransformAxisKey(item.transform_keys, playhead, ax);
      const int next = NextTransformAxisKey(item.transform_keys, playhead, ax);
      if (ImGui::MenuItem("Previous key", nullptr, false, prev >= 0)) {
        StopPlayback();
        doc_->SetPlayhead(prev);
      }
      if (ImGui::MenuItem("Next key", nullptr, false, next >= 0)) {
        StopPlayback();
        doc_->SetPlayhead(next);
      }
      if (at_head) {
        if (const TransformKey* k = FindTransformKey(item.transform_keys, playhead)) {
          ImGui::Separator();
          static const struct { KeyEase ease; const char* name; } kAxisEases[] = {
              {KeyEase::Smooth, "Smooth"}, {KeyEase::Linear, "Linear"}, {KeyEase::Ease, "Ease"},
              {KeyEase::EaseIn, "Ease in"}, {KeyEase::EaseOut, "Ease out"}, {KeyEase::Hold, "Hold"}};
          for (const auto& e : kAxisEases) {
            if (ImGui::MenuItem(e.name, nullptr, k->ease == e.ease)) {
              if (Item* edit = doc_->EditItem(item.id, "Change transform key ease")) {
                if (auto* ek = const_cast<TransformKey*>(FindTransformKey(edit->transform_keys, playhead))) {
                  ek->ease = e.ease;
                }
                doc_->EndGesture();
              }
            }
          }
        }
      }
      if (animated) {
        ImGui::Separator();
        if (ImGui::MenuItem((std::string("Clear ") + kLabels[ax] + " keys").c_str())) {
          if (Item* edit = doc_->EditItem(item.id, std::string("Clear ") + kLabels[ax] + " keys")) {
            ClearTransformAxisKeys(&edit->transform_keys, ax);
            doc_->EndGesture();
          }
        }
      }
      ImGui::EndPopup();
    }

    const float lo = ax < 3 ? -100000.0f : -36000.0f;
    const float hi = ax < 3 ? 100000.0f : 36000.0f;
    const char* fmt = ax < 3 ? "%.2f" : "%.0f\xC2\xB0";
    if (NumberField(kLabels[ax], kDragIds[ax], &vals[ax], steps[ax], lo, hi, fmt, kTips[ax])) {
      edited_axis = ax;
    }
    done = ImGui::IsItemDeactivatedAfterEdit() || done;
    ImGui::PopID();
  }

  if (edited_axis >= 0) {
    if (HasAxisKeys(item.transform_keys, edited_axis)) {
      if (Item* edit = doc_->EditItem(item.id, std::string("Edit ") + kLabels[edited_axis] + " key", gesture)) {
        SetTransformAxisKey(&edit->transform_keys, playhead, edited_axis, vals[edited_axis], cur);
      }
    } else if (is_prop) {
      if (edited_axis < 3) {
        float place[3] = {vals[0], vals[1], vals[2]};
        if (edited_axis != 1) {
          host_->PropInHand(item.id);
          float over = 0, floor = 0;
          if (PropOverGround(item.position, &over)) {
            const float foot[3] = {place[0], place[1] - over, place[2]};
            if (FloorUnder(foot, &floor)) place[1] = floor + over;
          }
        }
        MoveProp(item.id, place, "Move prop", gesture);
      } else if (edited_axis == 3) {
        TurnProp(item.id, vals[3], "Turn prop", gesture);
      } else if (Item* edit = doc_->EditItem(item.id, "Tilt prop", gesture)) {
        edit->tilt[0] = ClampTilt(vals[4]);
        edit->tilt[1] = ClampTilt(vals[5]);
      }
    } else {
      if (edited_axis < 3) {
        float pos[3] = {vals[0], vals[1], vals[2]};
        float floor = 0;
        if (edited_axis != 1 && !is_air && FloorUnder(pos, &floor)) pos[1] = floor;
        MoveVehicle(item.id, pos, "Move vehicle", gesture);
      } else if (edited_axis == 3) {
        TurnVehicle(item.id, vals[3], "Turn vehicle", gesture);
      } else if (Item* edit = doc_->EditItem(item.id, "Rotate vehicle", gesture)) {
        edit->tilt[0] = vals[4];
        edit->tilt[1] = vals[5];
      }
    }
  }
  if (done) doc_->EndGesture();
  ImGui::PopID();
  ImGui::PopID();
}

void DirectorUi::TransformKeyRow(ImDrawList* rows, const Item& item, float left, float header, float width, float row,
                                 float lane_x, float lane_w, float span) {
  if (item.transform_keys.empty()) return;
  const int item_id = item.id;
  const ItemKind kind = item.kind;
  std::vector<int> frames;
  frames.reserve(item.transform_keys.size());
  for (const TransformKey& key : item.transform_keys) frames.push_back(key.frame);
  const std::string tail = record_boxes_ ? std::to_string(item_id) : std::string();
  const KeyRowDid did = ValueKeyRow(rows, TransformKeyList(item_id),
                                    record_boxes_ ? "transform-keys:" + tail : std::string(),
                                    record_boxes_ ? "transform-key:" + tail : std::string(),
                                    kind == ItemKind::Prop ? (item.name + " Transform").c_str() : "Transform",
                                    frames, {}, left, header, width, row, lane_x, lane_w, span);
  if (did.head) {
    if (kind == ItemKind::Vehicle) {
      vehicle_ = item_id;
      page_ = Page::Vehicle;
    } else if (kind == ItemKind::Prop) {
      props_.shown = item_id;
      page_ = Page::Prop;
    }
    panels_.right = true;
  }
  if (did.to >= 0) {
    if (Item* edit = doc_->EditItem(item_id, "Move transform key", "drag-value-key")) {
      MoveTransformKey(&edit->transform_keys, did.from, did.to);
    }
  }
  if (did.ended) doc_->EndGesture();
  if (did.removed >= 0) {
    if (Item* edit = doc_->EditItem(item_id, "Remove transform key")) {
      RemoveTransformKey(&edit->transform_keys, did.removed);
    }
    Notify("Transform key removed. Ctrl+Z brings it back.", 1);
  }
}

// A film's speed ramp, where it has one (a film made before 2026-12-15, when the row that keyed it was
// taken out): what it is now, and
// the way to take its keys out.
void DirectorUi::DrawSpeedRamp() {
  const Shot& shot = doc_->shot();
  if (shot.speed_keys.empty()) return;
  const int f = doc_->playhead();
  const float now_ramp = SampleSpeedRamp(shot.speed_keys, doc_->time());
  Section("Speed ramp", false);
  const auto it = std::find_if(shot.speed_keys.begin(), shot.speed_keys.end(), [f](const SpeedKey& k) { return k.frame == f; });
  const bool keyed = it != shot.speed_keys.end();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  char info[96];
  std::snprintf(info, sizeof(info), "Now %.2fx  (%zu keys)", now_ramp, shot.speed_keys.size());
  if (!shot.speed_keys.empty()) {
    const float half = (row_width_ - px(6)) * 0.5f;
    if (keyed && TextButton("##unkey-ramp", "Remove key", ImVec2(at.x, at.y + px(2)), ImVec2(at.x + half, at.y + px(28)),
                            "Remove the speed ramp key at this frame")) {
      RemoveSpeedKey(&doc_->EditShot("Remove speed ramp key")->speed_keys, f);
    }
    if (TextButton("##clear-ramp", "Clear ramp", ImVec2(at.x + (keyed ? half + px(6) : 0.0f), at.y + px(2)),
                   ImVec2(at.x + row_width_, at.y + px(28)), "Remove all speed ramp keys from this shot")) {
      doc_->EditShot("Clear speed ramp")->speed_keys.clear();
    }
    if (record_boxes_) NoteBox("speed-ramp:clear");
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  }
  Note(fonts_.caption, at.x, ImGui::GetCursorScreenPos().y, row_width_, info);
  ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y + px(4)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

// The game's own state while the editor is open: kept wanted stars, mission hold, and full-screen notices.
void DirectorUi::DrawGameSection() {
  if (host_->MissionState().can || host_->NoticeState().can || host_->StarsKept() > 0) {
    Section("Game", false);
    DrawStarsKept();
    DrawMissionHold();
    DrawNoticeSwitch();
  }
}

// The stars from before the editor, which come back with a recording or as it closes, and the button that has them forgotten.
void DirectorUi::DrawStarsKept() {
  const int stars = host_->StarsKept();
  if (stars <= 0) return;
  const ImVec2 at = ImGui::GetCursorScreenPos();
  RowLabel("Wanted level");
  const ImVec2 btn = ImGui::GetCursorScreenPos();
  const std::string label = "Clear (" + std::to_string(stars) + (stars == 1 ? " star)" : " stars)");
  const float btn_w = std::min(at.x + row_width_ - btn.x, std::max(px(96), TextWidth(fonts_.body, label) + px(24)));
  if (TextButton("##stars-kept", label.c_str(), ImVec2(btn.x, btn.y + px(1)), ImVec2(btn.x + btn_w, btn.y + px(27)),
                 "The police leave you alone while the editor is open. Your stars come back when you record or close the "
                 "editor, unless you clear them here")) {
    host_->ForgetStars();
    Notify("Your wanted level is cleared.", 1);
  }
  if (record_boxes_) NoteBox("world:stars-kept");
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

// The mission held: the mission's script
// stopped while the director works, on unless the person lets it run. The setting is theirs and kept.
void DirectorUi::DrawMissionHold() {
  mission_rect_ = Rect{};
  const MissionNow mission = host_->MissionState();
  if (!mission.can) return;
  bool wish = mission.wish;
  const bool set = ToggleField("Hold mission", &wish);
  mission_rect_ = field_box_;
  const char* tip = mission.wish ? "The mission that had your character was ended, and the game is kept from starting it "
                                   "again: no cutscene, objective or failure of it goes on while you direct. Switch off "
                                   "to stop holding it: the mission comes back when you load your save"
                                 : "Ends the mission that has your character and keeps the game from starting it again: "
                                   "no cutscene, objective or failure of it goes on while you direct. The game carries "
                                   "on in free play, at the place the mission starts from. To play the mission "
                                   "again, switch off and load your save";
  if (ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y), ImVec2(field_box_.right(), field_box_.bottom()))) {
    Tooltip(tip, {});
  }
  if (set) ToggleMissionHold();
}

// The same from the search (Ctrl+K), where the button may be out of sight.
void DirectorUi::ToggleMissionHold() {
  const MissionNow mission = host_->MissionState();
  if (!mission.can) {
    Notify("There is no mission to hold here.", 2);
    return;
  }
  Settings next = settings_;
  next.hold_mission = !mission.wish;
  ChangeSettings(next);
  Notify(next.hold_mission ? "The mission is held: it ends, and the game does not start it again."
                           : "The mission is no longer held: load your save to play it.",
         1);
}

// An outfit has no name in the game, only its place among its model's: the list counts them (seen
// in GTA VI, 2026-12-15: 272 on one model). The Previous and Next buttons that stepped through them
// under the list are gone.
bool DirectorUi::OutfitRows(const char* id, const OutfitNow& now, int current, const std::string& who, int* chosen) {
  const bool offer_own = current <= 0;
  if (outfit_options_count_ != now.count || outfit_options_own_ != offer_own || outfit_options_who_ != who) {
    outfit_options_cache_.clear();
    outfit_options_cache_.reserve(static_cast<size_t>(std::max(0, now.count)) + (offer_own ? 1u : 0u));
    // Nothing brings the game's own choice back once another is worn, so it is offered only until then.
    if (offer_own) outfit_options_cache_.push_back({0, "The game's own", "As the game dressed " + who});
    for (int i = 1; i <= now.count; ++i) outfit_options_cache_.push_back({i, "Outfit " + std::to_string(i), ""});
    outfit_options_count_ = now.count;
    outfit_options_own_ = offer_own;
    outfit_options_who_ = who;
  }
  int next = current;
  bool changed = false;
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float label_width = std::round(row_width_ * label_share_);
  outfit_rect_ = Rect{at.x + label_width, at.y, row_width_ - label_width, px(28)};
  if (DropdownField(id, "Outfit", outfit_options_cache_, current,
                    "The whole outfit of " + who + ": one of the " + std::to_string(now.count) + " its model has in the game", &next)) {
    changed = true;
  }
  if (!now.note.empty()) {
    const ImVec2 note_at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, note_at.x, note_at.y, row_width_, now.note.c_str());
    ImGui::Dummy(ImVec2(row_width_, px(6)));
  }
  if (changed && chosen) *chosen = next;
  return changed && next != current;
}

// The person's own character's outfit and position controls, under its switch on the World page.
void DirectorUi::DrawOwnOutfit() {
  const OutfitNow now = host_->Outfit(0);
  if (now.count > 0) {
    int chosen = now.worn;
    if (OutfitRows("own-outfit", now, now.worn, "your character", &chosen)) {
      host_->SetOwnOutfit(chosen);
      Notify("Your character changes into outfit " + std::to_string(chosen) + ".", 1);
    }
  }
  if (!host_->Has(Knob::WorldOwnSoldier) || host_->Get(Knob::WorldOwnSoldier) <= 0.5f) return;
  float pos[3] = {};
  float heading_rad = 0.0f;
  if (!host_->OwnCharacterPose(pos, &heading_rad)) return;

  ImGui::PushID("own-place");
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float gap = px(5);
  const float half = std::floor((row_width_ - gap) * 0.5f);
  if (TextButton("##own-aim", "Move to crosshair", ImVec2(at.x, at.y + px(2)), ImVec2(at.x + half, at.y + px(28)),
                 "Move your character onto the ground where the camera crosshair points")) {
    float hit[3] = {};
    if (WhereTheCameraLooks(hit)) {
      host_->MoveOwnCharacter(hit, heading_rad, true);
    } else {
      Notify("Point the crosshair at the ground first.");
    }
  }
  if (TextButton("##own-ground", "Drop to ground", ImVec2(at.x + half + gap, at.y + px(2)),
                 ImVec2(at.x + row_width_, at.y + px(28)),
                 "Snap your character cleanly onto the ground beneath them")) {
    host_->MoveOwnCharacter(pos, heading_rad, true);
  }
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));

  float deg = std::fmod(heading_rad * 57.29577951308232f, 360.0f);
  if (deg < 0.0f) deg += 360.0f;
  bool moved = false;
  bool y_moved = false;
  moved |= NumberField("Char X", "##own-x", &pos[0], 0.05f, -100000.0f, 100000.0f, "%.2f", "Your character X position");
  if (NumberField("Char Y", "##own-y", &pos[1], 0.02f, -100000.0f, 100000.0f, "%.2f", "Your character height (Y)")) {
    moved = true;
    y_moved = true;
  }
  moved |= NumberField("Char Z", "##own-z", &pos[2], 0.05f, -100000.0f, 100000.0f, "%.2f", "Your character Z position");
  moved |= NumberField("Char Turn", "##own-turn", &deg, 1.0f, -3600.0f, 3600.0f, "%.0f\xC2\xB0", "Your character heading");
  if (moved) {
    host_->MoveOwnCharacter(pos, static_cast<float>(deg * (3.14159265358979323846 / 180.0)), !y_moved);
  }
  ImGui::PopID();
}

void DirectorUi::DrawKnobRow(size_t index, bool settings_button) {
  KnobRow row = kRows[index];
  const Item* camera = row.knob == Knob::CameraFov || row.knob == Knob::CameraRoll ? Camera() : nullptr;
  const Item* lens = row.knob == Knob::CameraFov ? camera : nullptr;
  const bool phone_zoom = lens && (lens->phone_overlay || lens->phone_walk || lens->phone_portrait);
  if (phone_zoom) {
    row.label = "Phone zoom";
    row.low = 0.5f;
    row.high = 8.0f;
  }
  ImDrawList* list = ImGui::GetWindowDrawList();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const bool live = row.needs == kNone || (host_->Has(row.needs) && host_->Get(row.needs) > 0.5f);
  const int first = list->VtxBuffer.Size;
  // A keyed value's slider was dragged: its key is one step of undo, ended when the button is let go.
  if (look_sliding_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    doc_->EndGesture();
    look_sliding_ = false;
  }
  ImGui::BeginDisabled(!live);
  // The key diamond before the name. A value with keys shows what they make of it at the playhead,
  // and set there it is keyed there, as a property with keyframes takes a value at the time it is set.
  const KeyedKnob* keyed = KeyedOf(row.knob);
  if (keyed && keyed->of_the_pass && !host_->GradesItself()) keyed = nullptr;
  bool animated = false;
  bool key_here = false;
  bool mark_hit = false;
  bool mark_menu = false;
  size_t key_count = 0;
  float key_value = 0;
  if (keyed) {
    const std::vector<LookKey>& keys = LookKeysOf(doc_->shot(), keyed->channel);
    const int frame = doc_->playhead();
    key_count = keys.size();
    animated = keyed->channel == LookChannel::Hour ? SampleHour(keys, doc_->time(), &key_value)
               : keyed->channel == LookChannel::DofFocus
                   ? SampleFocusCurve(keys, doc_->time(), doc_->shot().optical_pull, &key_value)
                   : SampleLookCurve(keys, doc_->time(), &key_value);
    key_here = std::any_of(keys.begin(), keys.end(), [frame](const LookKey& key) { return key.frame == frame; });
    const std::string tip =
        key_here   ? "A key is here: click to take it away. Right-click for its other keys"
        : animated ? std::string("Key ") + row.label + " here. Right-click for its keys"
                   : std::string("Key ") + row.label + " at the playhead: it then changes over the film from key to key";
    ImGui::PushID(row.label);
    mark_hit = KeyMark("##key", record_boxes_ ? std::string("look:key:") + LookChannelName(keyed->channel) : std::string(),
                       key_here ? 2 : animated ? 1 : 0, tip, &mark_menu);
    ImGui::PopID();
  }
  // Every row of the Look page starts after the diamonds' column, so the names stand in one line; those of the sky too.
  if (row.page == Page::Look || std::strcmp(row.section, "Sky") == 0) label_indent_ = KeyGutter();
  if (row.knob == Knob::LookMotionBlurQuality) {
    static constexpr Choice kBlurQualityChoices[] = {
        {0.0f, "Low", "Fast preview and lighter export sampling (up to 8 samples/frame)"},
        {1.0f, "Medium", "Balanced preview and export sampling (up to 16 samples/frame)"},
        {2.0f, "High", "Smooth cinematic motion blur (up to 32 samples/frame)"},
        {3.0f, "Maximum", "Highest temporal sampling density for close-up fast wheels, burnouts and pans"},
    };
    const int current = std::clamp(static_cast<int>(std::lround(host_->Get(row.knob))), 0, 3);
    const int picked = ChoiceField(row.label, kBlurQualityChoices, 4, static_cast<float>(current));
    if (record_boxes_) boxes_["look:motion-blur-quality"] = field_box_;
    if (picked >= 0) {
      host_->Set(row.knob, static_cast<float>(picked));
      Settings next = settings_;
      next.video.blur_quality = static_cast<MotionBlurQuality>(picked);
      next.video.from_look = true;
      next.video.samples = kSamplesFitted;
      if (next.video != settings_.video) ChangeSettings(next, "");
    }
  } else if (row.knob == Knob::WorldWeather) {
    const int current = static_cast<int>(std::lround(host_->Get(row.knob)));
    ImGui::PushID("weather");
    const bool weather_open = ImGui::IsPopupOpen("##dropdown-list");
    ImGui::PopID();
    bool has_current = false;
    for (const DropdownOption& option : weather_options_cache_) {
      if (option.value == current) {
        has_current = true;
        break;
      }
    }
    if (weather_options_cache_.size() <= 1 || weather_open || !has_current) {
      weather_options_cache_.clear();
      weather_options_cache_.push_back({-1, "The game's own", "Changes as the game has it"});
      for (DropdownOption& option : host_->Weathers()) weather_options_cache_.push_back(std::move(option));
    }
    int chosen = current;
    if (DropdownField("weather", row.label, weather_options_cache_, current,
                      "The weather, set at once and kept until you choose another or give it back to the game", &chosen)) {
      host_->Set(row.knob, static_cast<float>(chosen));
    }
  } else if (row.knob == Knob::WorldHour) {
    float value = animated ? key_value : host_->Get(row.knob);
    if (SliderField(row.label, &value, row.low, row.high, HourText(value))) SetHourHere(value, true);
    if (record_boxes_) boxes_["world:hour"] = field_box_;
  } else if (row.format) {
    // With the playhead on a picked key of the camera the field of view and the roll are the picked keys': the first one's
    // is shown, and all of them take what is set.
    const std::vector<int> camera_keys = camera ? PickedKeysHere(*camera) : std::vector<int>();
    const CameraView* first_key = camera_keys.empty() ? nullptr : doc_->KeyView(camera->id, camera_keys.front());
    const bool of_keys = first_key != nullptr;
    float value = animated ? key_value : of_keys ? KeyKnob(*first_key, row.knob) : host_->Get(row.knob);
    const bool levels_own = value < row.low;
    const bool focus = row.knob == Knob::LookDofFocus;
    float position = phone_zoom ? PhoneZoom(value) : focus ? std::log(std::max(row.low, value)) : value;
    if (SliderField(row.label, &position, focus ? std::log(row.low) : row.low, focus ? std::log(row.high) : row.high,
                    phone_zoom ? Format("%.1fx", PhoneZoom(value)) :
                    row.knob == Knob::CameraFov && value > 0
                        ? Format(row.format, value) + Format("   %.1f mm", 12.0 / std::tan(value * 0.00872664626))
                        : levels_own ? std::string(kLevelsOwn) : Format(row.format, value))) {
      value = phone_zoom ? PhoneFov(position) : focus ? std::exp(position) : position;
      if (!animated && (focus || row.knob == Knob::LookDofBlur)) {
        Shot* edit = doc_->EditShot(focus ? "Focus distance" : "Lens blur", "look-key");
        if (focus) {
          edit->dof_focus_actor = 0;
          edit->focus_metres = std::clamp(value, row.low, row.high);
        } else edit->blur_amount = value;
        look_sliding_ = true;
      }
      if (of_keys) {
        SetPickedKeys(row.knob, value, row.knob == Knob::CameraRoll ? "key-roll" : "key-fov");
        look_sliding_ = true;
      }
      // Looked through, the view takes the changed key by itself, with the hands' shake in its roll.
      if (!of_keys || !doc_->looking_through()) host_->Set(row.knob, value);
      if (row.knob == Knob::LookMotionBlur) {
        if (value > 0.5f && host_->Has(Knob::LookMotionBlurOn) && host_->Get(Knob::LookMotionBlurOn) <= 0.5f) {
          host_->Set(Knob::LookMotionBlurOn, 1.0f);
        }
        if (!settings_.video.from_look || settings_.video.samples == 1) {
          Settings next = settings_;
          next.video.from_look = true;
          next.video.samples = kSamplesFitted;
          ChangeSettings(next, "");
        }
      }
      if (animated) {
        Shot* edit = doc_->EditShot(std::string("Key ") + row.label, "look-key");
        SetLookKey(&LookKeysOf(*edit, keyed->channel), doc_->playhead(), ClampLookValue(keyed->channel, value));
        look_sliding_ = true;
      }
    }
    if (record_boxes_) {
      if (row.knob == Knob::CameraFov) boxes_["camera:fov"] = field_box_;
      if (row.knob == Knob::CameraRoll) boxes_["camera:roll"] = field_box_;
      if (keyed) boxes_[std::string("look:value:") + LookChannelName(keyed->channel)] = field_box_;
    }
    // The grain's colour: a swatch of the hue at full strength, at the right end of its well.
    if (row.knob == Knob::LookGrainHue) {
      float r = 0;
      float g = 0;
      float b = 0;
      ImGui::ColorConvertHSVtoRGB(std::fmod(std::max(0.0f, value), 360.0f) / 360.0f, 1.0f, 1.0f, r, g, b);
      const auto channel = [](float c, int shift) { return static_cast<uint32_t>(std::lround(c * 255.0f)) << shift; };
      const float half = px(6);
      Swatch(list, ImVec2(at.x + row_width_ - px(8) - half, at.y + std::round((px(28) - px(6)) * 0.5f)), half,
             channel(r, 16) | channel(g, 8) | channel(b, 0));
    }
  } else {
    bool on = host_->Get(row.knob) > 0.5f;
    if (ToggleField(row.label, &on)) {
      if (row.knob == Knob::LookDof) {
        Shot* edit = doc_->EditShot("Toggle depth of field");
        edit->dof_enabled = on;
        edit->dof_bypass = !on;
      }
      host_->Set(row.knob, on ? 1.0f : 0.0f);
      if (row.knob == Knob::LookMotionBlurOn) {
        if (on && host_->Has(Knob::LookMotionBlur) && host_->Get(Knob::LookMotionBlur) < 0.5f &&
            doc_->shot().motion_blur_keys.empty()) {
          host_->Set(Knob::LookMotionBlur, 50.0f);   // default 50% (180-degree shutter) on first enable
        }
        Settings next = settings_;
        next.video.from_look = true;
        next.video.samples = kSamplesFitted;
        if (host_->Has(Knob::LookMotionBlurQuality)) {
          next.video.blur_quality = static_cast<MotionBlurQuality>(
              std::clamp(static_cast<int>(std::lround(host_->Get(Knob::LookMotionBlurQuality))), 0, 3));
        }
        if (next.video != settings_.video) ChangeSettings(next, "");
      }
    }
    if (record_boxes_ && row.knob == Knob::LookMotionBlurOn) boxes_["look:motion-blur-on"] = field_box_;
  }
  if (const char* tip = KnobTip(row.knob, phone_zoom);
      tip && !ImGui::IsAnyItemActive() &&
      ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y),
                                 ImVec2(field_box_.x + field_box_.w, field_box_.y + field_box_.h))) {
    Tooltip(tip, {});
  }
  label_indent_ = 0;
  ImGui::EndDisabled();
  if (!live) Fade(list, first, 0.4f);

  if (keyed) {
    const LookChannel channel = keyed->channel;
    const int frame = doc_->playhead();
    const char* name = LookChannelName(channel);
    if (mark_hit && key_here) {
      RemoveLookKey(&LookKeysOf(*doc_->EditShot(std::string("Remove key of ") + row.label), channel), frame);
    } else if (mark_hit) {
      const float value = ClampLookValue(channel, animated ? key_value : host_->Get(row.knob));
      Shot* edit = doc_->EditShot(std::string("Key ") + row.label);
      if (channel == LookChannel::DofFocus) edit->dof_focus_actor = 0;
      std::vector<LookKey>* keys = &LookKeysOf(*edit, channel);
      if (BentAt(*keys, frame)) {   // its curve runs on as it did
        if (channel == LookChannel::Hour) InsertHourKey(keys, frame);
        else InsertLookKey(keys, frame, channel == LookChannel::DofFocus && edit->optical_pull);
      }
      SetLookKey(keys, frame, value);
    }
    // Right-click: to the key before or after the playhead, and all of them away.
    ImGui::PushID(row.label);
    if (mark_menu && animated) ImGui::OpenPopup("##key-menu");
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
    const bool popup = ImGui::BeginPopup("##key-menu");
    ImGui::PopStyleVar(2);
    if (popup) {
      const std::vector<LookKey>& keys = LookKeysOf(doc_->shot(), channel);
      int before = -1;
      int after = -1;
      for (const LookKey& key : keys) {
        if (key.frame < frame) before = key.frame;
        if (key.frame > frame && after < 0) after = key.frame;
      }
      int go_to = -1;
      bool clear = false;
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
      ImGui::PushFont(fonts_.body);
      const int fps = std::max(1, doc_->film().fps);
      if (MenuRow("Go to the key before", before >= 0 ? FormatTimecode(before, fps).c_str() : nullptr, false, before >= 0)) go_to = before;
      if (record_boxes_) NoteBox(std::string("look:key-menu:before:") + name);
      if (MenuRow("Go to the key after", after >= 0 ? FormatTimecode(after, fps).c_str() : nullptr, false, after >= 0)) go_to = after;
      if (record_boxes_) NoteBox(std::string("look:key-menu:after:") + name);
      const std::string all = key_count == 1 ? std::string("Remove its key") : "Remove all " + std::to_string(key_count) + " keys";
      if (MenuRow(all.c_str(), nullptr, false, true)) clear = true;
      if (record_boxes_) NoteBox(std::string("look:key-menu:clear:") + name);
      ImGui::PopFont();
      ImGui::PopStyleVar();
      ImGui::EndPopup();
      if (go_to >= 0) {
        StopPlayback();
        doc_->SetPlayhead(go_to);
      }
      if (clear) {
        // The value stays what the keys made of it here.
        if (channel == LookChannel::Hour) {
          ClearHourKeys(key_value);
        } else {
          host_->Set(row.knob, key_value);
          LookKeysOf(*doc_->EditShot(std::string("Remove the keys of ") + row.label), channel).clear();
        }
        Notify(std::string(row.label) + " has no keys now. Ctrl+Z brings them back.", 1);
      }
    }
    ImGui::PopID();
  }

  // An effect with settings: the button that opens them, at the right end of its switch's row.
  if (!settings_button || row.format || row.knob == Knob::WorldWeather || !HasSettings(row.knob)) return;
  const ImVec2 after = ImGui::GetCursorScreenPos();
  const float size = px(26);
  const ImVec2 pos(at.x + row_width_ - size, at.y + std::round((px(28) - size) * 0.5f));
  const size_t k = static_cast<size_t>(row.knob);
  // Where it is while it can be seen: the effect's window grows out of it as it opens.
  if (ImGui::IsRectVisible(pos, ImVec2(pos.x + size, pos.y + size))) {
    settings_button_[k] = ImVec2(pos.x + size * 0.5f, pos.y + size * 0.5f);
    settings_button_frame_[k] = motion_frame_;
  }
  ImGui::PushID(static_cast<int>(index));
  if (IconButton("##settings", Icon::Sliders, pos, size, std::string(row.label) + " settings", {}, settings_open_[k])) {
    // Beside the properties panel, its first row level with this one.
    ToggleSettings(row.knob, ImVec2(layout_.right.x - px(10), at.y - px(56)));
    // Opened by this button, it grows out of it (DrawSettingsOf).
    settings_from_button_[k] = settings_open_[k];
  }
  ImGui::PopID();
  ImGui::SetCursorScreenPos(after);
}

// How the camera comes to a key and leaves it. It is about the picked keys, or else the key the playhead stands on;
// with
// neither, the row waits dimmed and says what it needs.
void DirectorUi::DrawKeyEase(const Item& camera) {
  Section("Path", false);
  const int camera_id = camera.id;
  const std::vector<int> frames = KeysToEase(camera);
  // What those keys share: nothing is lit when they differ.
  float shared = NAN;
  bool first = true;
  for (size_t i = 0; i < camera.keys.size() && i < camera.views.size(); ++i) {
    if (std::find(frames.begin(), frames.end(), camera.keys[i]) == frames.end()) continue;
    const float ease = static_cast<float>(static_cast<int>(camera.views[i].ease));
    if (first) {
      shared = ease;
      first = false;
    } else if (ease != shared) {
      shared = NAN;
      break;
    }
  }
  ImDrawList* list = ImGui::GetWindowDrawList();
  const int first_vertex = list->VtxBuffer.Size;
  ImGui::BeginDisabled(frames.empty());
  const int chosen = ChoiceField("Ease", kEases, kEaseChoices, shared);
  ImGui::EndDisabled();
  if (frames.empty()) Fade(list, first_vertex, 0.4f);
  std::string about = "Pick a key, or stand on one, to choose how the camera comes to it and leaves it.";
  if (frames.size() == 1) {
    about = "The key at " + FormatTimecode(frames.front(), std::max(1, doc_->film().fps));
  } else if (frames.size() > 1) {
    about = std::to_string(frames.size()) + " picked keys";
  }
  const ImVec2 at = ImGui::GetCursorScreenPos();
  Note(fonts_.caption, at.x, at.y, row_width_, about.c_str());
  ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y + px(6)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  // Last: `camera` lies in the document, which this changes.
  if (chosen >= 0 && !frames.empty()) doc_->SetKeyEase(camera_id, frames, static_cast<KeyEase>(static_cast<int>(kEases[chosen].value)));
}

// The camera held by hand: Shake from none to strong, and its Pace. The same
// shake at the same moment of the film while looking through, played and in a video.
void DirectorUi::DrawHandheld(const Item& camera) {
  Section("Handheld", false);
  const auto tip_field = [&](const char* text) {
    if (!ImGui::IsAnyItemActive() &&
        ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y),
                                   ImVec2(field_box_.x + field_box_.w, field_box_.y + field_box_.h))) {
      Tooltip(text, {});
    }
  };
  const int camera_id = camera.id;
  const bool has_smooth = IsPlayerView(camera) || EmptyPhone(camera);
  float smooth = camera.smooth * 100.0f;
  const bool smooth_set = has_smooth && SliderField("Smooth", &smooth, 0.0f, 100.0f,
                                                    smooth < 0.5f ? std::string("Off") : Format("%.0f%%", smooth));
  if (has_smooth) {
    if (record_boxes_) boxes_["camera:smooth"] = field_box_;
    tip_field("Smooths sharp mouse flicks on recorded phone/player takes");
  }
  float amount = camera.shake * 100.0f;
  const bool amount_set = SliderField("Shake", &amount, 0.0f, kShakeMost * 100.0f, amount < 0.5f ? std::string("Off") : Format("%.0f%%", amount));
  if (record_boxes_) boxes_["camera:shake"] = field_box_;
  tip_field("Organic handheld sway & breathing (deterministic across playback and export)");
  float pace = camera.shake_pace;
  const bool shake_on = camera.shake > 0.005f;
  ImDrawList* list = ImGui::GetWindowDrawList();
  const int pace_vtx = list->VtxBuffer.Size;
  ImGui::BeginDisabled(!shake_on);
  const bool pace_set = SliderField("Pace", &pace, kShakePaceLeast, kShakePaceMost, Format("%.2fx", pace));
  ImGui::EndDisabled();
  if (!shake_on) Fade(list, pace_vtx, 0.4f);
  if (record_boxes_) boxes_["camera:shake-pace"] = field_box_;
  tip_field(shake_on ? "Speed of the handheld shake motion" : "Turn Shake above 0% to adjust its pace");
  float rattle = camera.rattle * 100.0f;
  const bool rattle_set = SliderField("Shockwave rattle", &rattle, 0.0f, 100.0f,
                                      rattle < 0.5f ? std::string("Off") : Format("%.0f%%", rattle));
  if (record_boxes_) boxes_["camera:rattle"] = field_box_;
  tip_field("Subtle bass micro-jolt when nearby cars launch, burnout, or shoot exhaust flames");
  float flash = camera.phone_flash * 100.0f;
  const bool flash_set = SliderField("Phone flash", &flash, 0.0f, 100.0f,
                                     flash < 0.5f ? std::string("Off") : Format("%.0f%%", flash));
  if (record_boxes_) boxes_["camera:phone-flash"] = field_box_;
  tip_field("Camera-mounted phone LED flashlight to catch paint, carbon, and tire smoke at night");
  bool walk = camera.phone_walk, overlay = camera.phone_overlay;
  const bool walk_set = ToggleField("Phone walk", &walk);
  if (record_boxes_) boxes_["camera:phone-walk"] = field_box_;
  tip_field("Walk at eye level with WASD + natural footstep bob while recording a phone take");
  float stride = camera.phone_pace;
  const bool stride_set = walk && SliderField("Walk pace", &stride, 0.5f, 1.6f, Format("%.2fx", stride));
  if (walk) {
    if (record_boxes_) boxes_["camera:phone-pace"] = field_box_;
    tip_field("Step cadence and walking speed in Phone walk mode");
  }
  bool breathe = camera.af_breathe;
  const bool breathe_set = ToggleField("AF & AE breathe", &breathe);
  if (record_boxes_) boxes_["camera:af-breathe"] = field_box_;
  tip_field("Real phone exposure dip and tiny autofocus hunt when bright flames or smoke pass the lens");
  const bool overlay_set = ToggleField("Phone overlay", &overlay);
  if (record_boxes_) boxes_["camera:phone-overlay"] = field_box_;
  tip_field("Draws the phone camera HUD and live recording timer in viewport and export");
  bool portrait = camera.phone_portrait;
  const bool portrait_set = ToggleField("Vertical 9:16", &portrait);
  if (record_boxes_) boxes_["camera:phone-portrait"] = field_box_;
  tip_field("Crops viewport and export to vertical 9:16 framing (TikTok / Reels / Shorts)");
  const ImVec2 at = ImGui::GetCursorScreenPos();
  Note(fonts_.caption, at.x, at.y, row_width_,
       portrait ? "Only the center 9:16 frame is exported. Widen the field of view to fit more in the shot."
       : walk ? "Walk at a level height with WASD. Footsteps follow playback and export. The overlay appears in the video when on."
       : overlay ? "The phone controls and recording timer appear in the picture and the exported video."
       : camera.shake > 0 ? "Sways and steadies like a camera in someone's hands, the same at each moment of the film."
                        : "Off: the camera flies its keys steadily. Shake moves it like a camera held by hand.");
  ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y + px(6)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  // Last: `camera` lies in the document, which this changes. A drag is one step of undo.
  if (walk_set || overlay_set || stride_set || portrait_set || breathe_set) {
    if (Item* edit = doc_->EditItem(
            camera_id,
            breathe_set ? "AF & AE breathe"
            : portrait_set ? "Vertical 9:16"
            : walk_set ? "Phone walk"
            : overlay_set ? "Phone overlay" : "Walk pace",
            stride_set ? "camera-phone-pace" : "")) {
      if (walk_set) edit->phone_walk = walk;
      if (overlay_set) edit->phone_overlay = overlay;
      if (portrait_set) edit->phone_portrait = portrait;
      if (stride_set) edit->phone_pace = std::round(stride * 20.0f) / 20.0f;
      if (breathe_set) edit->af_breathe = breathe;
    }
    if (stride_set) shake_sliding_ = true;
  } else if (smooth_set || rattle_set || flash_set) {
    if (Item* edit = doc_->EditItem(
            camera_id,
            smooth_set ? "Camera smooth" : rattle_set ? "Shockwave rattle" : "Phone flash",
            smooth_set ? "camera-smooth" : rattle_set ? "camera-rattle" : "camera-phone-flash")) {
      if (smooth_set) edit->smooth = std::clamp(std::round(smooth) / 100.0f, 0.0f, 1.0f);
      if (rattle_set) edit->rattle = std::clamp(std::round(rattle) / 100.0f, 0.0f, 1.0f);
      if (flash_set) edit->phone_flash = std::clamp(std::round(flash) / 100.0f, 0.0f, 1.0f);
    }
    shake_sliding_ = true;
  } else if (amount_set || pace_set) {
    if (Item* edit = doc_->EditItem(camera_id, amount_set ? "Camera shake" : "Camera shake pace", amount_set ? "camera-shake" : "camera-shake-pace")) {
      if (amount_set) edit->shake = std::clamp(std::round(amount) / 100.0f, 0.0f, kShakeMost);
      if (pace_set) edit->shake_pace = std::clamp(std::round(pace * 20.0f) / 20.0f, kShakePaceLeast, kShakePaceMost);
    }
    shake_sliding_ = true;
  }
  if (shake_sliding_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    doc_->EndGesture();
    shake_sliding_ = false;
  }
}

// A camera that watches, rides/mounts to, or sees through an actor or vehicle (core/camera_rig.h):
// the way it works with it, and which subject. Dimmed while the film has neither an actor nor a vehicle.
void DirectorUi::DrawCameraRig(const Item& camera) {
  Section("Camera mode", false);
  const int camera_id = camera.id;
  const CameraRig rig = camera.rig;
  std::vector<const Item*> subjects;
  const Item* subject = nullptr;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Actor && item.kind != ItemKind::Vehicle) continue;
    subjects.push_back(&item);
    if (item.id == camera.subject) subject = &item;
  }
  const CameraRig shown = subject ? rig : CameraRig::Own;
  ImDrawList* list = ImGui::GetWindowDrawList();
  const int first_vertex = list->VtxBuffer.Size;
  ImGui::BeginDisabled(subjects.empty());
  rig_list_at_ = Rect{};
  const int chosen = ChoiceField("Mode", kRigs, kRigChoices, static_cast<float>(static_cast<int>(shown)), &rig_mode_at_);

  // Whom: the film's actors and vehicles, in a list under the box.
  int picked = -1;   // an actor's or vehicle's id, 0 for none
  {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    RowLabel("Subject");
    const ImVec2 box_min = ImGui::GetCursorScreenPos();
    const ImVec2 box_max(at.x + row_width_, box_min.y + px(28));
    rig_actor_at_ = Rect{box_min.x, box_min.y, box_max.x - box_min.x, box_max.y - box_min.y};
    ImGui::PushID("rig-actor");
    const bool clicked = ImGui::InvisibleButton("##box", ImVec2(std::max(1.0f, box_max.x - box_min.x), px(28)));
    const bool hovered = ImGui::IsItemHovered();
    const bool open = ImGui::IsPopupOpen("##rig-actors");
    Recessed(list, box_min, box_max, px(5), hovered || open ? color::kInsetHover : color::kInset);
    const std::string label = subject ? subject->name : std::string(subjects.empty() ? "No actors or vehicles" : "Choose actor or vehicle");
    DrawTextFit(list, fonts_.body, ImVec2(box_min.x + px(8), box_min.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
                box_max.x - box_min.x - px(30), subject ? color::kText : color::kTextDim, label);
    const ImVec2 tip(box_max.x - px(13), box_min.y + px(14));
    list->AddTriangleFilled(ImVec2(tip.x - px(4), tip.y - px(2)), ImVec2(tip.x + px(4), tip.y - px(2)), ImVec2(tip.x, tip.y + px(3)),
                            hovered || open ? color::kText : color::kTextDim);
    if (hovered && !open) Tooltip("The actor or vehicle " + camera.name + " watches, mounts to, or rides with", {});
    if (clicked) ImGui::OpenPopup("##rig-actors");
    ImGui::SetNextWindowPos(ImVec2(box_min.x, box_max.y + px(4)));
    ImGui::SetNextWindowSizeConstraints(ImVec2(box_max.x - box_min.x, 0), ImVec2(px(420), px(420)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
    const bool shown_list = ImGui::BeginPopup("##rig-actors");
    ImGui::PopStyleVar(2);
    if (shown_list) {
      const ImVec2 list_at = ImGui::GetWindowPos();
      const ImVec2 list_size = ImGui::GetWindowSize();
      rig_list_at_ = Rect{list_at.x, list_at.y, list_size.x, list_size.y};
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
      ImGui::PushFont(fonts_.body);
      if (ImGui::MenuItem("None", nullptr, subject == nullptr) && subject) picked = 0;
      for (const Item* one : subjects) {
        ImGui::PushID(one->id);
        const bool mine = subject && subject->id == one->id;
        const char* hint = !one->marked ? "no mark" : one->kind == ItemKind::Vehicle ? "vehicle" : nullptr;
        if (ImGui::MenuItem(one->name.c_str(), hint, mine) && !mine) picked = one->id;
        ImGui::PopID();
      }
      ImGui::PopFont();
      ImGui::PopStyleVar();
      ImGui::EndPopup();
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
    ImGui::Dummy(ImVec2(row_width_, 0));
  }
  ImGui::EndDisabled();
  if (subject && subject->kind == ItemKind::Actor && (shown == CameraRig::Watch || shown == CameraRig::Eyes)) {
    const std::vector<DropdownOption> targets = {{0, "Planned", "Use the keyed rig"}, {1, "Face", "Eyes or head"},
        {2, "Chest", "Upper spine"}, {3, "Left hand", ""}, {4, "Right hand", ""}, {5, "Pelvis", ""}};
    int next = 0;
    if (DropdownField("rig-bone", shown == CameraRig::Watch ? "Aim at" : "Mount on", targets, camera.camera_bone,
                      "Follow a live bone. Falls back to the planned rig if unavailable.", &next)) {
      if (Item* edit = doc_->EditItem(camera_id, "Change camera bone")) edit->camera_bone = next;
    }
  }
  if (subject && shown == CameraRig::Orbit) {
    float orbit_speed = camera.orbit_speed;
    if (SliderField("Orbit speed", &orbit_speed, -120.0f, 120.0f, Format("%+.0f\xC2\xB0/s", orbit_speed))) {
      if (Item* edit = doc_->EditItem(camera_id, "Orbit speed", "camera-orbit-speed")) {
        edit->orbit_speed = std::round(orbit_speed);
      }
      shake_sliding_ = true;
    }
    if (ImGui::IsItemHovered()) Tooltip("Degrees per second around the subject. Negative reverses direction.", {});
  }
  if (subjects.empty()) Fade(list, first_vertex, 0.4f);

  // What it does, in a line.
  std::string about;
  const bool live_rig = camera.keys.empty();
  if (subjects.empty()) {
    about = "Add an actor or vehicle to the film for the camera to look at, attach to, follow, or orbit.";
  } else if (!subject || shown == CameraRig::Own) {
    about = "Free camera: move freely or fly its keyframes.";
  } else if (!subject->marked && shown == CameraRig::Eyes) {
    about = "First-person POV over " + subject->name + ".";
  } else if (subject->kind == ItemKind::Actor && camera.camera_bone && shown == CameraRig::Watch) {
    about = "Stays where placed and keeps the chosen bone centered.";
  } else if (subject->kind == ItemKind::Actor && camera.camera_bone && shown == CameraRig::Eyes) {
    about = "Mounts ahead of this bone. Keys control the view direction.";
  } else if (shown == CameraRig::Watch) {
    about = live_rig ? "Stays in place and always looks at " + subject->name + ". Right-click + WASD moves the camera."
                     : "Flies its keys while turning to keep " + subject->name + " framed.";
  } else if (shown == CameraRig::Follow) {
    about = live_rig ? "Rigidly attached to " + subject->name + " — moves and turns with it. Right-click + WASD places it anywhere (roof, hood, fender, chase)."
                     : "Rigidly attached to " + subject->name + ": keys move and turn with it.";
  } else if (shown == CameraRig::Track) {
    about = live_rig ? "Follows " + subject->name + "'s position without spinning when it turns. Right-click + WASD adjusts position."
                     : "Follows " + subject->name + "'s position in world space without turning with it.";
  } else if (shown == CameraRig::Orbit) {
    about = live_rig ? "Orbits smoothly around " + subject->name + " while looking at it. Right-click + WASD adjusts distance or height."
                     : "Orbits around " + subject->name + " along its keys while keeping it centered.";
  } else {
    about = subject->kind == ItemKind::Vehicle
                ? "Roof/hood POV over " + subject->name + ", turned with its heading."
                : "First-person POV from " + subject->name + "'s eyes, turned with them.";
  }
  const ImVec2 at = ImGui::GetCursorScreenPos();
  Note(fonts_.caption, at.x, at.y, row_width_, about.c_str());
  ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y + px(6)));
  ImGui::Dummy(ImVec2(row_width_, 0));

  // Last: `camera` lies in the document, which these change. A way chosen without a subject takes the
  // first with a mark; a subject chosen for a free camera picks Attach for vehicles or Look for actors.
  if (chosen >= 0 && chosen < kRigChoices) {
    const CameraRig want = static_cast<CameraRig>(static_cast<int>(kRigs[chosen].value));
    if (want != shown) {
      int who = subject ? subject->id : 0;
      if (want != CameraRig::Own && who == 0) {
        for (const Item* one : subjects) {
          if (one->marked) {
            who = one->id;
            break;
          }
        }
        if (who == 0 && !subjects.empty()) who = subjects.front()->id;
      }
      SetRig(camera_id, want, want == CameraRig::Own ? camera.subject : who);
    }
  } else if (picked == 0) {
    SetRig(camera_id, CameraRig::Own, 0);
  } else if (picked > 0) {
    CameraRig want = shown;
    if (want == CameraRig::Own) {
      const Item* chosen_item = nullptr;
      for (const Item* one : subjects) {
        if (one->id == picked) chosen_item = one;
      }
      want = chosen_item && chosen_item->kind == ItemKind::Vehicle ? CameraRig::Follow : CameraRig::Watch;
    }
    SetRig(camera_id, want, picked);
  }
}

SubjectPlan DirectorUi::RigPlanOf(const Item& camera) const {
  PlanSource source = host_->CameraRigSource();
  source.fps = std::max(1, doc_->film().fps);
  return PlanOf(doc_->shot(), camera.subject, source);
}

void DirectorUi::SetRig(int camera_id, CameraRig rig, int subject) {
  PlanSource source = host_->CameraRigSource();
  source.fps = std::max(1, doc_->film().fps);
  CameraView now;
  const bool has_now = host_->KeyView(&now);
  if (SetCameraRig(doc_, camera_id, rig, subject, source, has_now ? &now : nullptr, doc_->time()) &&
      rig != CameraRig::Own && subject != 0) {
    doc_->SetLookingThrough(true);
  }
}

bool DirectorUi::HasSettings(Knob knob) const {
  if (knob == Knob::LookMotionBlurOn || !host_->Has(knob)) return false;
  for (const KnobRow& row : kRows) {
    if (row.needs == knob && host_->Has(row.knob)) return true;
  }
  return false;
}

void DirectorUi::ToggleSettings(Knob knob, ImVec2 anchor) {
  const size_t k = static_cast<size_t>(knob);
  if (k >= static_cast<size_t>(Knob::Count)) return;
  settings_open_[k] = !settings_open_[k];
  settings_anchor_[k] = anchor;
  settings_from_button_[k] = false;   // DrawKnobRow says so when its button did it
  NotePopOut(knob, settings_open_[k]);
  if (settings_open_[k]) settings_focus_ = knob;
}

void DirectorUi::OpenSettings(Knob knob) {
  const size_t k = static_cast<size_t>(knob);
  if (k >= static_cast<size_t>(Knob::Count) || settings_open_[k]) return;
  ToggleSettings(knob, ImVec2(0, 0));
}

void DirectorUi::DrawSettings() {
  const std::vector<Knob> open = popouts_;   // a window may close itself while drawn
  for (const Knob knob : open) {
    // Knob::Count is the browser and kStoreWindow the store: windows of their own, drawn by their own code.
    if (static_cast<size_t>(knob) < static_cast<size_t>(Knob::Count)) DrawSettingsOf(knob);
  }
}

// An effect's own window: its switch, then its settings, dimmed while it is off. Reset puts
// the game's own back, as the section's Reset on the page does.
void DirectorUi::DrawSettingsOf(Knob knob) {
  const size_t k = static_cast<size_t>(knob);
  size_t own = kRowCount;
  std::vector<size_t> rows;
  for (size_t i = 0; i < kRowCount; ++i) {
    if (kRows[i].knob == knob && kRows[i].needs == kNone) own = i;
    if (kRows[i].needs == knob && host_->Has(kRows[i].knob)) rows.push_back(i);
  }
  if (own == kRowCount || rows.empty() || !host_->Has(knob)) {
    settings_open_[k] = false;
    NotePopOut(knob, false);
    return;
  }
  const KnobRow& effect = kRows[own];
  const float strip = px(46);
  const int target = doc_->shot().dof_focus_actor;
  int extra = knob != Knob::LookDof ? 0 : !doc_->shot().dof_focus_keys.empty() ? 3 : !target ? 2 : target == -1 ? 6 : 4;
  if (knob == Knob::LookDof && host_->GradesItself()) extra += doc_->shot().bokeh_radius > 0 ? 5 : 1;
  if (knob == Knob::LookDof && OffersFocusView()) extra += !FocusWords().empty() ? 3 : 1;
  const float height = strip + px(10) + px(34) * static_cast<float>(1 + rows.size() + extra) + px(14);
  ImVec2 anchor = settings_anchor_[k];
  if (anchor.x <= 0 && anchor.y <= 0) {
    // Opened without a row to stand beside (from the palette): beside the properties panel,
    // each one a little lower than the one opened before it.
    const auto place = std::find(popouts_.begin(), popouts_.end(), knob);
    const float step = place == popouts_.end() ? 0.0f : static_cast<float>(place - popouts_.begin());
    anchor = ImVec2(layout_.right.x - px(10), layout_.right.y + px(40) + px(28) * step);
  }
  char id[40];
  std::snprintf(id, sizeof(id), "##settings%d", static_cast<int>(k));
  const bool focus = settings_focus_ == knob;
  if (focus) settings_focus_ = Knob::Count;
  // It opens out of its button on the page when that button opened it and the page shows it
  // (DrawKnobRow, earlier in this frame). Opened from the palette or a menu, it opens out of its
  // own middle: nothing on the page was pressed.
  const ImVec2* from =
      settings_from_button_[k] && settings_button_frame_[k] == motion_frame_ ? &settings_button_[k] : nullptr;
  bool open = true;
  Rect content;
  if (BeginPopOut(id, effect.label, ImVec2(px(380), height), ImVec2(px(300), height), &open, focus, &content, &anchor,
                  from)) {
    const ImVec2 window = ImGui::GetWindowPos();
    const float window_width = ImGui::GetWindowSize().x;
    if (record_boxes_) boxes_[std::string("effect-window:") + effect.label] = Rect{window.x, window.y, window_width, ImGui::GetWindowSize().y};
    const float reset_height = fonts_.caption->FontSize + px(8);
    if (CaptionButton("##reset", "Reset", ImVec2(window.x + window_width - px(46), window.y + std::round((strip - reset_height) * 0.5f)),
                      std::string("Put the game's own ") + effect.label + " back")) {
      if (knob == Knob::LookDof) ResetLens(doc_->EditShot("Reset depth of field"));
      std::vector<Knob> knobs{knob};
      for (const size_t i : rows) knobs.push_back(kRows[i].knob);
      doc_->ClearLook(ChannelsOf(*host_, knobs), false, std::string("Reset ") + effect.label);
      for (const Knob one : knobs) host_->Reset(one);
    }
    if (record_boxes_) NoteBox(std::string("effect-reset:") + effect.label);
    const float page_width = row_width_;
    const float page_share = label_share_;
    row_width_ = content.w;
    float widest = TextWidth(fonts_.body, effect.label);
    for (const size_t i : rows) widest = std::max(widest, TextWidth(fonts_.body, kRows[i].label));
    label_share_ = std::min(0.54f, std::max(0.38f, (widest + px(12) + KeyGutter()) / std::max(1.0f, row_width_)));
    // Each row from the content's left edge: the window has no padding of its own to start
    // a new line at.
    float y = content.y;
    std::vector<size_t> shown{own};
    shown.insert(shown.end(), rows.begin(), rows.end());
    for (const size_t i : shown) {
      ImGui::SetCursorScreenPos(ImVec2(content.x, y));
      DrawKnobRow(i, false);
      y = ImGui::GetCursorScreenPos().y;
      if (i == shown.back() && knob == Knob::LookDof) {
        ImGui::SetCursorScreenPos(ImVec2(content.x, y));
        DrawLookCurves();
        y = ImGui::GetCursorScreenPos().y;
      }
    }
    row_width_ = page_width;
    label_share_ = page_share;
  }
  EndPopOut();
  if (!open) {
    settings_open_[k] = false;
    NotePopOut(knob, false);
  }
}

// A raised button with a word on it.
bool DirectorUi::TextButton(const char* id, const char* label, ImVec2 min, ImVec2 max, const std::string& tip) {
  ImGui::SetCursorScreenPos(min);
  const bool clicked = ImGui::InvisibleButton(id, ImVec2(std::max(1.0f, max.x - min.x), std::max(1.0f, max.y - min.y)));
  const bool hovered = ImGui::IsItemHovered();
  const bool held = ImGui::IsItemActive();
  const float lit = Eased(ImGui::GetItemID(), hovered || held ? 1.0f : 0.0f, 0.1f);
  ImDrawList* list = ImGui::GetWindowDrawList();
  if (held) {
    ButtonFace(list, min, max, px(5), Face::Held);
  } else {
    ButtonFaceLit(list, min, max, px(5), lit);
  }
  // The word keeps px(5) either side, the face's seam included: at every scale that leaves it
  // at least max(2, px(3)) clear of the seam, cut short if it must be.
  const float room = std::max(0.0f, max.x - min.x - px(10));
  const float width = std::min(room, TextWidth(fonts_.body, label));
  DrawTextFit(list, fonts_.body,
              ImVec2(std::round((min.x + max.x - width) * 0.5f), std::round((min.y + max.y - fonts_.body->FontSize) * 0.5f)),
              room, Blend(color::kTextDim, color::kText, lit), label);
  if (hovered && !tip.empty()) Tooltip(tip, {});
  return clicked;
}

bool DirectorUi::CaptionButton(const char* id, const char* label, ImVec2 right_top, const std::string& tip) {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float width = TextWidth(fonts_.caption, label) + px(12);
  const ImVec2 min(right_top.x - width, right_top.y);
  const ImVec2 max(right_top.x, min.y + fonts_.caption->FontSize + px(8));
  ImGui::SetCursorScreenPos(min);
  const bool clicked = ImGui::InvisibleButton(id, ImVec2(width, max.y - min.y));
  const bool hovered = ImGui::IsItemHovered();
  if (hovered) list->AddRectFilled(min, max, color::kRaised, px(4));
  list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(min.x + px(6), min.y + px(4)),
                hovered ? color::kText : color::kTextFaint, label);
  if (hovered && !tip.empty()) Tooltip(tip, {});
  return clicked;
}

// A label and a value that is only read.
void DirectorUi::InfoRow(const char* label, const std::string& text) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  RowLabel(label);
  // The value where a field's text starts in the rows around it (8 points into the well).
  const ImVec2 value_at = ImGui::GetCursorScreenPos();
  DrawTextFit(ImGui::GetWindowDrawList(), fonts_.body,
              ImVec2(value_at.x + px(8), value_at.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
              row_width_ - (value_at.x - at.x) - px(8), color::kText, text);
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(30)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

// Three looks at the top of the look page. Each starts from the game's own.
void DirectorUi::PresetRow() {
  struct PresetChoice {
    LookPreset preset;
    const char* label;
    const char* tip;
  };
  static const PresetChoice choices[] = {
      {LookPreset::Game, "Game", "The game's picture as it is: nothing added"},
      {LookPreset::Natural, "Natural", "A light vignette, nothing else"},
      {LookPreset::Film, "Film", "Fine grain, a vignette, a little softer"},
  };
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float height = px(28);
  const float gap = px(6);
  // Even when the row is wide; narrower, each as wide as its word needs, as the page tabs.
  float words[3] = {};
  for (int i = 0; i < 3; ++i) words[i] = TextWidth(fonts_.body, choices[i].label);
  const std::vector<float> cells = TabCells(words, 3, std::max(0.0f, row_width_ - gap * 2.0f), px(kCellRoomMost),
                                            px(kCellRoomLeast));
  float x = at.x;
  for (int i = 0; i < 3; ++i) {
    const float cell = cells[static_cast<size_t>(i)];
    const ImVec2 min(x, at.y + px(4));
    x += cell + gap;
    ImGui::PushID(i);
    const bool clicked = TextButton("##preset", choices[i].label, min, ImVec2(min.x + cell, min.y + height), choices[i].tip);
    if (record_boxes_) NoteBox(std::string("look:preset:") + choices[i].label);
    if (clicked) {
      ApplyPreset(choices[i].preset);
    }
    ImGui::PopID();
  }
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(4) + height + px(2)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

void DirectorUi::ApplyPreset(LookPreset preset) {
  for (const Knob knob : kLookKnobs) {
    if (host_->Has(knob)) host_->Reset(knob);
  }
  doc_->ClearLook(ChannelsOf(*host_, {std::begin(kLookKnobs), std::end(kLookKnobs)}), true, "Look preset");
  const auto apply = [this](const PresetValue* values, size_t count) {
    for (size_t i = 0; i < count; ++i) {
      if (host_->Has(values[i].knob)) host_->Set(values[i].knob, values[i].value);
    }
  };
  switch (preset) {
    case LookPreset::Game:
      Notify("The game's own look is back.");
      return;
    case LookPreset::Natural:
      apply(kNaturalOwn, sizeof(kNaturalOwn) / sizeof(kNaturalOwn[0]));
      Notify("Look: Natural.");
      return;
    case LookPreset::Film:
      apply(kFilmOwn, sizeof(kFilmOwn) / sizeof(kFilmOwn[0]));
      Notify("Look: Film.");
      return;
  }
}

// The actor chosen in the outliner (the first, if none is): whether it is drawn, where its
// soldier is, and the soldier it is played by.
void DirectorUi::DrawActorPage() {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const Item* chosen = nullptr;
  const Item* first = nullptr;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Actor) continue;
    if (!first) first = &item;
    if (item.id == actor_) chosen = &item;
  }
  if (!chosen) chosen = first;
  if (!chosen) {
    Note(fonts_.body, at.x, at.y, row_width_,
         makes_soldiers_
             ? "No actors yet. Add one: choose a person, click the ground in the picture, and the game makes a new "
               "person there. It is drawn in the film whatever the World page does with the game's people."
             : "No actors yet. Turn the camera to a person of the level and add it: it is drawn in the film from then "
               "on, whatever the World page does with the others.");
    const ImVec2 button_at = ImGui::GetCursorScreenPos();
    if (TextButton("##add", makes_soldiers_ ? "Add an actor" : "Add the person in the middle",
                   ImVec2(button_at.x, button_at.y + px(8)), ImVec2(button_at.x + row_width_, button_at.y + px(38)),
                   makes_soldiers_ ? "Choose a person, then click the ground in the picture: a new one is made there"
                                   : "Takes the person nearest the middle of the picture into the film as an actor")) {
      AddActor();
    }
    ImGui::SetCursorScreenPos(ImVec2(button_at.x, button_at.y + px(46)));
    ImGui::Dummy(ImVec2(row_width_, 0));
    return;
  }
  // Copies: the edits below change the document the item lies in.
  const int id = chosen->id;
  const std::string name = chosen->name;
  const bool hidden = chosen->hidden;
  const bool custom = chosen->custom;
  actor_ = id;
  const ActorInfo* found = ActorInfoOf(id);
  const bool here = found != nullptr;
  const ActorInfo shown = here ? *found : ActorInfo();

  // His tape and his name, typed over as a camera's is (a click on it, or Rename in his menu).
  TapeStrip(list, ImVec2(at.x, at.y + px(4)), ImVec2(at.x + px(5), at.y + px(46)), Tape(chosen->tape), px(1.5f));
  {
    ImGui::PushFont(fonts_.title);
    std::string typed = name;
    if (rename_actor_ == id) {
      rename_actor_ = 0;
      ImGui::SetKeyboardFocusHere();
    }
    if (TitleField("##actor-name", &typed, ImVec2(at.x + px(12), at.y + px(1)), row_width_ - px(12), px(30), px(6), px(5)) &&
        !typed.empty()) {
      if (Item* item = doc_->EditItem(id, "Rename " + name, "name")) item->name = typed;
    }
    if (ImGui::IsItemDeactivated()) doc_->EndGesture();
    ImGui::PopFont();
  }
  const std::string caption = !here         ? "No person of this level plays " + name
                              : shown.made ? "Played by " + shown.name + ", made for the film"
                                           : "Played by " + shown.name + " of the level";
  DrawTextFit(list, fonts_.caption, ImVec2(at.x + px(18), at.y + px(32)), row_width_ - px(18), color::kTextFaint, caption);
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(52)));
  ImGui::Dummy(ImVec2(row_width_, 0));

  bool visible = !hidden;
  if (ToggleField("Visible", &visible)) {
    if (Item* item = doc_->EditItem(id, visible ? "Show actor" : "Hide actor")) item->hidden = !visible;
    host_->Recast();
  }
  DrawPlayedBy(id, name, here ? &shown : nullptr);
  if (host_->CanArm()) DrawWeapon(id, name);   // weapon_ui.cpp

  // Which of its model's outfits the actor wears: the film's, so it comes back with the film.
  if (here) {
    const OutfitNow outfit = host_->Outfit(id);
    if (outfit.count > 0) {
      const int current = std::min(chosen->outfit, outfit.count);
      int next = current;
      if (OutfitRows("actor-outfit", outfit, current, name, &next)) {
        if (Item* item = doc_->EditItem(id, "Change " + name + "'s outfit")) {
          item->outfit = next;
          if (!item->custom) {   // a recording's clothes were over the last one
            item->dress.clear();
            item->undress.clear();
            item->dress_parts.clear();
            ForgetDress(item);
          }
        }
      }
    }
  }
  // A C Actor is dressed piece by piece in the store, its window (wardrobe_ui.cpp).
  if (custom && host_->CanDress()) {
    const ImVec2 button_at = ImGui::GetCursorScreenPos();
    if (TextButton("##dress", "Dress\xE2\x80\xA6", ImVec2(button_at.x, button_at.y + px(2)),
                   ImVec2(button_at.x + row_width_, button_at.y + px(32)),
                   "Opens the store: what " + name + " wears, and the person it is")) {
      OpenWardrobe(id);
    }
    if (record_boxes_) NoteBox("actor-dress");
    ImGui::SetCursorScreenPos(ImVec2(button_at.x, button_at.y + px(40)));
    ImGui::Dummy(ImVec2(row_width_, 0));
  }

  if (picks_.size() > 1) {
    const ImVec2 note_at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, note_at.x, note_at.y + px(4), row_width_,
         (std::to_string(picks_.size()) + " actors picked: drag one of them in the picture to move them all. This page shows " +
             name + ".").c_str());
    ImGui::Dummy(ImVec2(row_width_, px(6)));
  }
  DrawDuo(id, name);   // duo_ui.cpp: two picked actors together

  // Performance, clip timing & walking near the top — where directors spend most of their time.
  DrawAnimations();
  DrawClipTiming(id, name);   // clip_timing.cpp
  if (here) DrawStage(shown.id, name);
  if (host_->CanWalk()) DrawWalkSection(id, name);   // walk_tool.cpp

  // Aim target, weapon stances, and hand/floor props grouped cleanly together.
  const Item* aim_item = nullptr;
  for (const Item& one : doc_->shot().items) {
    if (one.id == id) aim_item = &one;
  }
  const bool has_aim = aim_item && aim_item->marked && doc_->shot().items.size() > 1;
  const bool armed_now = aim_item && !aim_item->weapon.empty() && aim_item->weapon != kUnarmed;
  if (has_aim || armed_now || host_->MakesProps()) {
    Section("Props & aim", false);
    if (aim_item && aim_item->marked) {
      std::vector<DropdownOption> aim_options{{0, "None", "Static facing"}};
      for (const Item& other : doc_->shot().items) {
        if (other.id == id) continue;
        if (other.kind == ItemKind::Camera) {
          aim_options.push_back({other.id, other.name, "Camera"});
        } else if (other.kind == ItemKind::Vehicle) {
          aim_options.push_back({other.id, other.name, "Vehicle"});
        } else if (other.kind == ItemKind::Actor) {
          aim_options.push_back({other.id, other.name, "Actor"});
        }
      }
      if (aim_options.size() > 1) {
        int chosen_target = aim_item->aim_target;
        if (DropdownField("aim-at", "Aim at", aim_options, aim_item->aim_target,
                          "Turn " + name + " to face the chosen camera, vehicle, or actor. With a weapon in hand, its Aim clips point "
                              "the weapon at them",
                          &chosen_target)) {
          Item* edit = doc_->EditItem(id, "Aim actor");
          edit->aim_target = chosen_target;
          edit->aim_has_point = false;
          host_->MarksChanged();
        }
      }
      if (armed_now) {
        const std::vector<WeaponMoveInfo>& moves = WeaponMoves();
        std::vector<Choice> choices;
        for (size_t i = 0; i < moves.size(); ++i) choices.push_back({static_cast<float>(i), moves[i].title, moves[i].about});
        const int move_at = WeaponMoveAt(aim_item->clips, doc_->playhead());
        const WeaponMove now = move_at >= 0 ? WeaponMoveOf(aim_item->clips[static_cast<size_t>(move_at)].label) : WeaponMove::None;
        float move_shown = -1.0f;
        for (size_t i = 0; i < moves.size(); ++i) {
          if (moves[i].move == now) move_shown = static_cast<float>(i);
        }
        const int picked = ChoiceField("Weapon move", choices.data(), static_cast<int>(choices.size()), move_shown);
        if (picked >= 0 && picked < static_cast<int>(moves.size())) {
          const WeaponMoveInfo& move = moves[static_cast<size_t>(picked)];
          if (move_at >= 0) {
            if (move.move != now) {
              if (Item* edit = doc_->EditItem(id, "Weapon move")) edit->clips[static_cast<size_t>(move_at)].label = WeaponMovePath(move.move);
            }
          } else {
            StageCue cue;
            cue.name = WeaponMovePath(move.move);
            cue.seconds = move.seconds;
            cue.loops = false;
            AddClip(id, cue);
          }
        }
        const ImVec2 note_at = ImGui::GetCursorScreenPos();
        const std::string note = move_at >= 0 ? "The playhead is in " + name + "'s " + WeaponMoveInfoOf(now)->title +
                                               " clip: another choice changes it. Move and trim it on the timeline."
                                         : "A choice puts it on " + name + "'s track at the playhead, as a clip to move and trim. " +
                                               "Aim at says what an aim points at.";
        Note(fonts_.caption, note_at.x, note_at.y + px(2), row_width_, note.c_str());
        ImGui::Dummy(ImVec2(row_width_, px(6)));
        const std::string folder = host_->PerformanceFolder(aim_item->weapon);
        if (!folder.empty()) {
          const ImVec2 button_at = ImGui::GetCursorScreenPos();
          if (TextButton("##weapon-performances", "Performances with this weapon", button_at,
                         ImVec2(button_at.x + row_width_, button_at.y + px(30)),
                         "Opens the animation browser at the game's own clips for " + name + "'s weapon: inspecting it, "
                         "posing and showing it off, to preview and put on the timeline")) {
            if (aim_item->id != actor_) PickActor(aim_item->id, false);
            OpenBrowser(folder);
            browser_weapon_ = true;
            browser_chosen_ = {};
            anim_filter_.clear();
            browser_chips_.clear();
          }
          ImGui::SetCursorScreenPos(ImVec2(button_at.x, button_at.y + px(38)));
          ImGui::Dummy(ImVec2(row_width_, 0));
        }
      }
    }
    DrawHands(id, name);  // hand_props_ui.cpp: cash in a hand, cash on the floor
  }
  DrawFace(id, name);  // face_ui.cpp
  DrawPose(id, name);  // pose_ui.cpp

  // Vehicle seat & hood/roof perch (only shown when the film has at least one vehicle).
  bool any_vehicle = false;
  for (const Item& one : doc_->shot().items) {
    if (one.kind == ItemKind::Vehicle) {
      any_vehicle = true;
      break;
    }
  }
  if (any_vehicle && (host_->CanSeat() || host_->CanPerch())) {
    Section("Vehicle", false);
    DrawSeat(id, name);   // seat_ui.cpp: on a seat of one of the film's vehicles
    DrawPerch(id, name);  // seat_ui.cpp: on its hood, its roof...
  }

  DrawMark(id, name, here ? &shown : nullptr);
}

// Who plays the actor: any soldier of the level but the person's own, chosen from a list, nearest
// the camera first.
void DirectorUi::DrawPlayedBy(int item_id, const std::string& name, const ActorInfo* here) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  RowLabel("Played by");
  const ImVec2 box_min = ImGui::GetCursorScreenPos();
  const ImVec2 box_max(at.x + row_width_, box_min.y + px(28));
  ImGui::PushID("played-by");
  const bool clicked = ImGui::InvisibleButton("##box", ImVec2(std::max(1.0f, box_max.x - box_min.x), px(28)));
  const bool hovered = ImGui::IsItemHovered();
  if (record_boxes_) NoteBox("played-by");
  ImDrawList* list = ImGui::GetWindowDrawList();
  const bool open = ImGui::IsPopupOpen("##cast-list");
  Recessed(list, box_min, box_max, px(5), hovered || open ? color::kInsetHover : color::kInset);
  const std::string label = here ? here->name : std::string("Nobody here: choose one");
  DrawTextFit(list, fonts_.body, ImVec2(box_min.x + px(8), box_min.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
              box_max.x - box_min.x - px(30), here ? color::kText : color::kTextDim, label);
  const ImVec2 tip(box_max.x - px(13), box_min.y + px(14));
  list->AddTriangleFilled(ImVec2(tip.x - px(4), tip.y - px(2)), ImVec2(tip.x + px(4), tip.y - px(2)), ImVec2(tip.x, tip.y + px(3)),
                          hovered || open ? color::kText : color::kTextDim);
  if (hovered && !open) Tooltip("Who plays " + name + ": choose another kind of person", {});
  if (clicked) {
    recast_kinds_ = host_->SoldierKinds();
    ImGui::OpenPopup("##cast-list");
  }
  ImGui::SetNextWindowPos(ImVec2(box_min.x, box_max.y + px(4)));
  ImGui::SetNextWindowSizeConstraints(ImVec2(box_max.x - box_min.x, 0), ImVec2(px(420), px(420)));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  const bool shown = ImGui::BeginPopup("##cast-list");
  ImGui::PopStyleVar(2);
  if (shown) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
    ImGui::PushFont(fonts_.body);
    if (recast_kinds_.empty()) MenuRow("No people to choose from", nullptr, false, false);
    // A new person of a kind, made on his mark (actor_menu.cpp RecastActor): his performances and walks stay his.
    if (!recast_kinds_.empty()) {
      std::string kit;
      bool custom = false;
      for (const Item& item : doc_->shot().items) {
        if (item.id != item_id) continue;
        kit = item.kit;
        custom = item.custom;
      }
      MenuRow("A new person of a kind", nullptr, false, false);
      for (size_t i = 0; i < recast_kinds_.size(); ++i) {
        const SoldierKind kind = recast_kinds_[i];
        // The C Actor's kind is a plain person's model too: the actor's own only while it is a C Actor (wardrobe_ui.cpp).
        const bool his = !kit.empty() && kind.kit == kit && (kind.id == kCustomActorKind) == custom;
        ImGui::PushID(static_cast<int>(i) + 0x10000);
        if (MenuRow(kind.name.c_str(), nullptr, his, kind.ready || his) && !his) RecastActor(item_id, kind);
        if (record_boxes_) NoteBox("played-by-kind:" + std::to_string(i));
        ImGui::PopID();
      }
    }
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::EndPopup();
  }
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

// Where the actor stands: its mark, kept by the host, set by clicking in the picture or by its
// numbers.
void DirectorUi::DrawMark(int item_id, const std::string& name, const ActorInfo* here) {
  const Item* item = nullptr;
  for (const Item& one : doc_->shot().items) {
    if (one.id == item_id) item = &one;
  }
  if (!item) return;
  // An actor holds its mark from the moment it is added; an actor of an older film without one
  // shows where its soldier stands, and gets a mark at the first change.
  const bool marked = item->marked;
  float position[3] = {item->position[0], item->position[1], item->position[2]};
  if (!marked && here) {
    for (int i = 0; i < 3; ++i) position[i] = here->position[i];
  }
  Section("Mark", false);
  {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const std::string text = "Drag " + name + " in the picture to move it; R switches the drag to turning. It stays where it is put.";
    Note(fonts_.caption, at.x, at.y, row_width_, text.c_str());
    ImGui::Dummy(ImVec2(row_width_, px(6)));
  }
  if (marked || here) {
    // X, Y and Z, each a field dragged sideways to change it, or double-clicked to type. They are wells
    // like the page's other fields, the axis a small letter at the left in its own colour.
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float gap = px(6);
    const float width = std::floor((row_width_ - gap * 2) / 3);
    const float height = px(28);
    static const char* const kAxes[3] = {"X", "Y", "Z"};
    static const ImU32 kAxisColours[3] = {Hex(0xD9665B), Hex(0x86BF5A), Hex(0x5E9AE0)};
    ImDrawList* list = ImGui::GetWindowDrawList();
    PushWellField();
    bool changed = false;
    bool done = false;
    bool height_changed = false;
    for (int i = 0; i < 3; ++i) {
      const ImVec2 min(at.x + (width + gap) * static_cast<float>(i), at.y);
      const ImVec2 max(min.x + width, min.y + height);
      Recessed(list, min, max, px(5), color::kInset);
      ImGui::SetCursorScreenPos(min);
      ImGui::SetNextItemWidth(width);
      ImGui::PushID(i);
      const bool one = ImGui::DragFloat("##axis", &position[i], 0.02f, 0.0f, 0.0f, "%.2f");
      changed = one || changed;
      height_changed = (one && i == 1) || height_changed;
      done = ImGui::IsItemDeactivatedAfterEdit() || done;
      if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) {
        Tooltip(i == 1 ? "The floor it stands on. Drag sideways for another floor, or double-click to type"
                       : "Drag sideways, or double-click to type",
                {});
      }
      if (!ImGui::IsItemActive() || !ImGui::GetIO().WantTextInput) {
        list->AddText(fonts_.caption, fonts_.caption->FontSize,
                      ImVec2(min.x + px(8), min.y + std::round((height - fonts_.caption->FontSize) * 0.5f)), kAxisColours[i],
                      kAxes[i]);
      }
      ImGui::PopID();
    }
    PopWellField();
    char gesture[32];
    std::snprintf(gesture, sizeof(gesture), "mark-%d", item_id);
    // Moved along the ground, it stands on the floor under where it goes; a height given by hand
    // is kept while it is being dragged, and becomes the floor under it when let go of.
    float floor = 0;
    if (changed && !height_changed && FloorUnder(position, &floor)) position[1] = floor;
    if (changed) MarkActor(item_id, position, "Move actor", gesture);
    if (done) {
      if (FloorUnder(position, &floor) && std::fabs(floor - position[1]) > 0.001f) {
        position[1] = floor;
        MarkActor(item_id, position, "Move actor", gesture);
      }
      doc_->EndGesture();
    }
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
    ImGui::Dummy(ImVec2(row_width_, 0));
    DrawFacing(*item, name);
  }
  if (here) InfoRow("Distance", here->distance < 0 ? std::string("-") : Distance(here->distance));
}
// An ImGui drag field drawn over a well (Recessed) the caller has drawn: its own face clear, a faint
// light over it when hovered, the text in the body font.
void DirectorUi::PushWellField() {
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, px(5));
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(px(8), std::round((px(28) - fonts_.body->FontSize) * 0.5f)));
  ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(255, 255, 255, 10));
  ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(255, 255, 255, 14));
  ImGui::PushFont(fonts_.body);
}

void DirectorUi::PopWellField() {
  ImGui::PopFont();
  ImGui::PopStyleColor(3);
  ImGui::PopStyleVar(2);
}

// The actor's facing: a field of degrees dragged sideways, or typed. R turns actors in the picture.
void DirectorUi::DrawFacing(const Item& item, const std::string& name) {
  float radians = 0;
  if (!ActorHeading(item, &radians)) return;
  float degrees = std::fmod(radians * 180.0f / 3.14159265f, 360.0f);
  if (degrees < 0) degrees += 360.0f;
  // A row of the page's grid, as Curve and Pace are: the label at the left, the degrees in a well.
  const ImVec2 at = ImGui::GetCursorScreenPos();
  RowLabel("Facing");
  const ImVec2 min = ImGui::GetCursorScreenPos();
  const float width = row_width_ - (min.x - at.x);
  Recessed(ImGui::GetWindowDrawList(), min, ImVec2(min.x + width, min.y + px(28)), px(5), color::kInset);
  PushWellField();
  ImGui::SetCursorScreenPos(min);
  ImGui::SetNextItemWidth(width);
  // Its value at the left of the well, as Curve's, Pace's and Distance's are: ImGui centres a drag
  // field's text, so the field's own is clear and the value is drawn here (while typed, ImGui's shows).
  const bool typing = ImGui::GetActiveID() == ImGui::GetID("##facing") && ImGui::GetIO().WantTextInput;
  if (!typing) ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
  const bool changed = ImGui::DragFloat("##facing", &degrees, 0.5f, 0.0f, 0.0f, "%.0f\xC2\xB0");
  if (!typing) ImGui::PopStyleColor();
  const bool done = ImGui::IsItemDeactivatedAfterEdit();
  if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) Tooltip("Drag sideways to turn " + name + ", or double-click to type", {});
  if (!typing) {
    char shown[32];
    std::snprintf(shown, sizeof(shown), "%.0f\xC2\xB0", degrees);
    ImGui::GetWindowDrawList()->AddText(fonts_.body, fonts_.body->FontSize,
                                        ImVec2(min.x + px(8), min.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
                                        color::kText, shown);
  }
  PopWellField();
  char gesture[32];
  std::snprintf(gesture, sizeof(gesture), "face-%d", item.id);
  if (changed) FaceActor(item.id, degrees, "Turn actor", gesture);
  if (done) doc_->EndGesture();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

// The stage, on the Actor page: ends what the actor is currently performing.
void DirectorUi::DrawStage(uint64_t soldier, const std::string& name) {
  const StageNow stage = host_->StageState();
  if (!stage.can) return;
  if (stage.serial != stage_serial_) {
    stage_serial_ = stage.serial;
    if (!stage.note.empty()) Notify(stage.note, stage.failed ? 2 : 1);
  }
  perform_at_ = Rect{};
  if (!host_->Performing(soldier)) return;
  const ImVec2 at = ImGui::GetCursorScreenPos();
  perform_at_ = Rect{at.x, at.y + px(4), row_width_, px(28)};
  if (TextButton("##stop-cue", "Stop performing", ImVec2(at.x, at.y + px(4)), ImVec2(at.x + row_width_, at.y + px(32)),
                 "Ends what " + name + " is performing: " + name + " stands as before") &&
      !stage.busy) {
    host_->StageStop(soldier);
  }
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(40)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

// The level's animation clips, on the Actor page: how many there are and the way to the browser,
// where they are searched, chosen, played on the actor and put on his track.
void DirectorUi::DrawAnimations() {
  RefreshClips();
  if (!anims_.can_read) return;
  ImDrawList* list = ImGui::GetWindowDrawList();
  Section("Animations", false);
  const ImVec2 at = ImGui::GetCursorScreenPos();
  list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(at.x, at.y + px(2)), color::kTextFaint, ClipStatus().c_str());
  if (anims_.read && !anims_.reading && !anims_.scenes &&
      CaptionButton("##find-again", "Find again", ImVec2(at.x + row_width_, at.y - px(2)),
                    "Reads the level's clips again, after the level changed")) {
    ReadClipsAgain();
  }
  const float button_y = at.y + px(24);
  const Action* browse = FindAction("animations");
  if (TextButton("##browse", browser_open_ ? "Close the animation browser" : "Open the animation browser",
                 ImVec2(at.x, button_y), ImVec2(at.x + row_width_, button_y + px(30)),
                 browse ? browse->title : std::string())) {
    RunAction("animations");
  }
  ImGui::SetCursorScreenPos(ImVec2(at.x, button_y + px(38)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  if (browser_chosen_.id != 0) {
    InfoRow("Chosen clip", TitleOf(browser_chosen_.name));
    std::string length = ClipLengthText(browser_chosen_.sixtieths);
    if (length.empty()) length = ClipLength(browser_chosen_.frames, browser_chosen_.fps);
    if (!length.empty()) InfoRow("Length", length);
  }
}

void DirectorUi::DrawProperties() {
  const Rect& panel = layout_.right;
  if (panel.w <= 0 || panel.h <= 0) return;
  PanelBody(ImGui::GetWindowDrawList(), panel, false);

  // The page strip stays put; the page under it scrolls.
  const float pad = px(14);
  const float strip_y = panel.y + px(12);
  const float strip = PageStrip(ImVec2(panel.x + pad, strip_y), panel.w - pad * 2);
  const float top = strip_y + strip + px(4);
  if (panel.bottom() - top < px(40)) return;

  // A page just chosen comes in from the side of its tab, fading up, over a fifth of a second.
  if (page_ != shown_page_) {
    page_from_ = static_cast<int>(page_) > static_cast<int>(shown_page_) ? 1.0f : -1.0f;
    shown_page_ = page_;
    page_in_ = settings_.motion ? 0.0f : 1.0f;
  }
  page_in_ = std::min(1.0f, page_in_ + std::max(0.0f, in_->dt) / 0.2f);

  ImGui::SetCursorScreenPos(ImVec2(panel.x + Pixel(), top));   // clear of the seam
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
  ImGui::BeginChild("##properties", ImVec2(panel.w - Pixel(), panel.bottom() - top), false, ImGuiWindowFlags_NoScrollWithMouse);
  SmoothScrolling();
  ImDrawList* page_list = ImGui::GetWindowDrawList();
  const int page_first = page_list->VtxBuffer.Size;
  row_width_ = panel.w - Pixel() - pad * 2 - (ImGui::GetScrollMaxY() > 0 ? ImGui::GetStyle().ScrollbarSize : 0.0f);
  ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x + pad, ImGui::GetCursorScreenPos().y + px(10)));
  ImGui::BeginGroup();
  ImGui::PushID(static_cast<int>(page_));
  DrawPage(page_);
  ImGui::PopID();
  ImGui::Dummy(ImVec2(row_width_, px(16)));
  ImGui::EndGroup();
  if (page_in_ < 1.0f) {
    const float shown = EaseOut(page_in_);
    Shift(page_list, page_first, ImVec2(std::round((1.0f - shown) * px(16) * page_from_), 0));
    Fade(page_list, page_first, shown);
  }
  ImGui::EndChild();
  ImGui::PopStyleVar();
}

// --- timeline --------------------------------------------------------------------------------

void DirectorUi::DrawTimeline() {
  const Rect& area = layout_.timeline;
  if (area.h <= 0) return;
  ImDrawList* list = ImGui::GetWindowDrawList();
  const Shot& shot = doc_->shot();
  const int fps = std::max(1, doc_->film().fps);
  list->AddRectFilled(Min(area), Max(area), color::kInset);

  // Transport strip: stays when the timeline is collapsed. It is a bar like the one at the
  // top: shaded, with a seam above it and light caught along its upper edge.
  const float strip = std::min(px(40), area.h);
  FillV(list, Min(area), ImVec2(area.right(), area.y + strip), color::kBarTop, color::kBarBottom);
  HLine(list, area.x, area.right(), area.y, color::kSeam);
  HLine(list, area.x, area.right(), area.y + Pixel(), Hex(0xFFFFFF, 14));
  const float button = px(28);
  const float by = area.y + std::round((strip - button) * 0.5f);
  float x = area.x + px(10);
  const bool moving = doc_->playing();
  const GroupButton transport[] = {{"to-start", Icon::ToStart},
                                   {"step-back", Icon::StepBack},
                                   {"play", moving ? Icon::Pause : Icon::Play, moving},
                                   {"step-forward", Icon::StepForward},
                                   {"to-end", Icon::ToEnd}};
  x += ButtonGroup(ImVec2(x, by), px(31), button, transport, 5) + px(14);

  // The timecode: where the playhead is, in the same well and type as the length beside it,
  // amber as the playhead is. Click to replace digits in-place (After Effects style: e.g.
  // "02:52:51" or shorthand "025251" + Enter jumps straight there without breaking the format).
  {
    static char playhead_text[32] = {};
    static bool playhead_active = false;
    static bool playhead_focus = false;
    static bool playhead_was_active = false;
    const std::string now = FormatTimecode(doc_->playhead(), fps);
    if (!playhead_active) {
      strncpy_s(playhead_text, now.c_str(), _TRUNCATE);
    }
    const float well_w = std::max(DigitsWidth(fonts_.body, now), TextWidth(fonts_.body, "00:00:00:00")) + px(18);
    const ImVec2 well_min(x, by);
    const ImVec2 well_max(x + well_w, by + button);
    const bool hovered_well = ImGui::IsMouseHoveringRect(well_min, well_max);
    Recessed(list, well_min, well_max, px(5), playhead_active || hovered_well ? color::kInsetHover : color::kInset);
    if (!playhead_active) {
      DrawDigits(list, fonts_.body,
                 ImVec2(std::round(x + (well_w - DigitsWidth(fonts_.body, now)) * 0.5f),
                        std::round(by + (button - fonts_.body->FontSize) * 0.5f)),
                 color::Accent(), now);
      ImGui::SetCursorScreenPos(well_min);
      if (ImGui::InvisibleButton("##playhead-tc-btn", ImVec2(well_w, button))) {
        playhead_active = true;
        playhead_focus = true;
        playhead_was_active = false;
        strncpy_s(playhead_text, now.c_str(), _TRUNCATE);
      }
      if (ImGui::IsItemHovered()) {
        Tooltip("Playhead timecode. Click to jump (type e.g. 02:52:51 or 25251, then Enter)", {});
      }
    } else {
      struct TimecodeEdit {
        static int Callback(ImGuiInputTextCallbackData* data) {
          if (data->EventFlag == ImGuiInputTextFlags_CallbackCharFilter) {
            const ImWchar c = data->EventChar;
            const bool ok = (c >= '0' && c <= '9') || c == ':' || c == '.';
            return ok ? 0 : 1;
          }
          return 0;
        }
      };
      ImGui::SetCursorScreenPos(well_min);
      PushWellStyle(px(8), button);
      ImGui::PushStyleColor(ImGuiCol_Text, color::Accent());
      ImGui::SetNextItemWidth(well_w);
      if (playhead_focus) {
        ImGui::SetKeyboardFocusHere();
        playhead_focus = false;
      }
      const bool enter = ImGui::InputText(
          "##playhead-tc", playhead_text, sizeof(playhead_text),
          ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackCharFilter,
          &TimecodeEdit::Callback);
      ImGui::PopStyleColor();
      PopWellStyle();
      const bool active_now = ImGui::IsItemActive();
      const bool esc = ImGui::IsKeyPressed(ImGuiKey_Escape);
      if (active_now) {
        playhead_was_active = true;
        FocusRim(list, well_min, well_max, px(5));
      }
      if (esc) {
        playhead_active = false;
        playhead_was_active = false;
        strncpy_s(playhead_text, now.c_str(), _TRUNCATE);
      } else if (enter || ImGui::IsItemDeactivatedAfterEdit() || (playhead_was_active && !active_now)) {
        std::string entered(playhead_text);
        entered.erase(std::remove(entered.begin(), entered.end(), ' '), entered.end());
        int64_t target = -1;
        bool parsed = false;
        if (!entered.empty()) {
          const bool pure_digits = std::all_of(entered.begin(), entered.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
          if (pure_digits && entered.size() >= 3 && entered.size() <= 8) {
            // After Effects right-to-left shorthand: "25251" -> 00:02:52:51, "70309" -> 00:07:03:09.
            std::string padded(8 - entered.size(), '0');
            padded += entered;
            const std::string formatted = padded.substr(0, 2) + ":" + padded.substr(2, 2) + ":" + padded.substr(4, 2) + ":" + padded.substr(6, 2);
            parsed = ParseTimecode(formatted, fps, &target);
          } else {
            parsed = ParseTimecode(entered, fps, &target);
          }
        }
        if (parsed && target >= 0) {
          StopPlayback();
          doc_->SetPlayhead(static_cast<int>(std::clamp<int64_t>(target, 0, std::max(0, shot.length - 1))));
        }
        playhead_active = false;
        playhead_was_active = false;
        strncpy_s(playhead_text, FormatTimecode(doc_->playhead(), fps).c_str(), _TRUNCATE);
      }
    }
    x += well_w + px(10);
  }

  // The length: read-only on recorded scenes so an accidental click/key can never truncate a recording;
  // editable as timecode, frames or seconds on hand-built scenes.
  {
    const char* of = "of";
    list->AddText(fonts_.caption, fonts_.caption->FontSize,
                  ImVec2(x, area.y + std::round((strip - fonts_.caption->FontSize) * 0.5f)), color::kTextFaint, of);
    x += TextWidth(fonts_.caption, of) + px(8);
    bool has_recorded = false;
    for (const Item& item : shot.items) {
      if (!item.views.empty() || !item.walks.empty() || !item.drives.empty()) {
        has_recorded = true;
        break;
      }
    }
    const std::string total = FormatTimecode(shot.length, fps);
    const float width = std::max(DigitsWidth(fonts_.body, total), TextWidth(fonts_.body, "00:00:00:00")) + px(18);
    const ImVec2 well_min(x, by);
    const ImVec2 well_max(x + width, by + button);
    if (has_recorded) {
      length_active_ = false;
      Recessed(list, well_min, well_max, px(5), color::kInset);
      DrawDigits(list, fonts_.body,
                 ImVec2(std::round(x + (width - DigitsWidth(fonts_.body, total)) * 0.5f),
                        std::round(by + (button - fonts_.body->FontSize) * 0.5f)),
                 color::kTextDim, total);
      ImGui::SetCursorScreenPos(well_min);
      ImGui::Dummy(ImVec2(width, button));
      if (ImGui::IsItemHovered()) Tooltip("Length of the recorded scene (use Trim in the Edit menu to shorten)", {});
    } else {
      if (!length_active_) strncpy_s(length_text_, total.c_str(), _TRUNCATE);
      Recessed(list, well_min, well_max, px(5),
               length_active_ || ImGui::IsMouseHoveringRect(well_min, well_max) ? color::kInsetHover : color::kInset);
      ImGui::SetCursorScreenPos(well_min);
      PushWellStyle(px(8), button);
      ImGui::PushStyleColor(ImGuiCol_Text, color::kTextDim);
      ImGui::SetNextItemWidth(width);
      ImGui::InputText("##length", length_text_, sizeof(length_text_), ImGuiInputTextFlags_AutoSelectAll);
      ImGui::PopStyleColor();
      PopWellStyle();
      length_active_ = ImGui::IsItemActive();
      if (length_active_) FocusRim(list, well_min, well_max, px(5));
      if (ImGui::IsItemHovered() && !length_active_) Tooltip("Length of the film: timecode, frames (600) or seconds (10.0)", {});
      if (ImGui::IsItemDeactivatedAfterEdit()) {
        int64_t frames = 0;
        int last_key = -1;
        for (const Item& item : shot.items) {
          if (!item.keys.empty()) last_key = std::max(last_key, item.keys.back());
        }
        if (!ParseTimecode(length_text_, fps, &frames) || frames < 1 || frames > static_cast<int64_t>(fps) * 60 * 60) {
          Notify("That is not a length. Type timecode (00:00:10:00), frames (600) or seconds (10.0).", 2);
        } else if (frames <= last_key) {
          Notify("A key is at " + FormatTimecode(last_key, fps) + ". Move or remove it first.", 2);
        } else if (frames != shot.length) {
          doc_->EditShot("Change length")->length = static_cast<int>(frames);
          doc_->SetPlayhead(doc_->playhead());
        }
      }
    }
    x += width + px(14);
  }

  // The playback speed (host_timescale): the camera's path, the actors and the world together.
  {
    constexpr int kCount = static_cast<int>(sizeof(kSpeeds) / sizeof(kSpeeds[0]));
    GroupButton speeds[kCount];
    for (int i = 0; i < kCount; ++i) {
      speeds[i] = GroupButton{kSpeeds[i].action, Icon::Play, std::fabs(doc_->speed() - kSpeeds[i].speed) < 1e-3f};
      speeds[i].label = kSpeeds[i].label;
    }
    const float cell = std::max(px(38), TextWidth(fonts_.caption, "0.25\xC3\x97") + px(12));
    if (x + cell * kCount < area.right() - px(10)) x += ButtonGroup(ImVec2(x, by), cell, button, speeds, kCount) + px(14);
  }
  // At the far end what the graph needs at hand: how its picked keys are come to and left, and its fit.
  if (graph_open_ || TimeZoomed()) {
    GroupButton fit{"timeline-fit", Icon::Play};
    fit.label = "Fit";
    const float cell = TextWidth(fonts_.caption, "Fit") + px(20);
    const float at = area.right() - px(10) - cell;
    if (at > x) {
      ButtonGroup(ImVec2(at, by), cell, button, &fit, 1);
      if (record_boxes_) boxes_["timeline-fit"] = Rect{at, by, cell, button};
      if (graph_open_) GraphEaseButtons(at - px(10), by, button, x);
    }
  }

  const float body_top = area.y + strip;
  const float body_height = area.h - strip;
  if (body_height < px(40)) return;

  // Tracks.
  const float header = layout_.left.w > 0 ? layout_.left.w : px(230);
  const float ruler = px(24);
  float lane_x = area.x + header + px(12);
  float lane_w = std::max(px(40), area.right() - px(18) - lane_x);
  const float length = static_cast<float>(std::max(1, shot.length - 1));
  // Looked at closer, the film is drawn wider than the lanes and starts before them (graph_ui.cpp).
  const Rect lanes{area.x + header, body_top, area.w - header, body_height};
  TimeWindow(lanes, ruler, length, &lane_x, &lane_w);
  const auto time_x = [&](double frame) { return std::round(lane_x + lane_w * static_cast<float>(frame) / length); };
  const auto frame_x = [&](int frame) { return time_x(static_cast<double>(frame)); };
  const auto x_frame = [&](float mouse_x) {
    return std::max(0, std::min(shot.length - 1, static_cast<int>(std::round((mouse_x - lane_x) / lane_w * length))));
  };

  // The track names stand on a panel; the lanes lie below it, in the well, with the strip
  // above and the names beside them throwing a little shadow in.
  FillV(list, ImVec2(area.x, body_top), ImVec2(area.x + header, area.bottom()), color::kPanelTop, color::kPanelBottom);
  FillV(list, ImVec2(area.x + header, body_top), ImVec2(area.right(), body_top + ruler), Hex(0x1E1E1E), color::kBase);
  HLine(list, area.x, area.right(), body_top, color::kSeam);
  EdgeShadow(list, ImVec2(area.x, body_top + Pixel()), ImVec2(area.right(), body_top + px(7)), Side::Top, 70);
  HLine(list, area.x, area.right(), body_top + ruler, color::kSeam);
  VLine(list, area.x + header, body_top, area.bottom(), color::kSeam);
  VLine(list, area.x + header - Pixel(), body_top, area.bottom(), Hex(0xFFFFFF, 9));

  // Moveable workspace In/Out bar along the foot of the ruler: always available to set the loop region
  // (auto-loops at Out -> In) and custom export stretch; when Workspace caching is enabled in Playback
  // settings it also drives scoped RAM-preview sync and shows readiness fill. Drag either end-cap to
  // move In or Out, drag the bottom bar to slide the whole range, or press I / O at the playhead.
  list->PushClipRect(Min(lanes), Max(lanes), true);
  int workspace_guide_a = -1;
  int workspace_guide_b = -1;
  bool workspace_owned_mouse = false;
  {
    const bool custom = settings_.video.range == ExportRange::Custom;
    const uint64_t doc_serial = doc_->serial();
    const uint64_t doc_rev = doc_->revision();
    const int shot_idx = doc_->shot_index();
    const int sel_id = doc_->selected_id();
    const float film_spd = doc_->speed();
    const uint32_t pic_w = static_cast<uint32_t>(std::round(in_->height * in_->picture_aspect));
    const uint32_t pic_h = static_cast<uint32_t>(std::max(0.0f, in_->height));
    const ExportSettings& vs = settings_.video;
    if (export_band_cache_.doc_serial != doc_serial || export_band_cache_.doc_rev != doc_rev ||
        export_band_cache_.shot_index != shot_idx || export_band_cache_.selected_id != sel_id ||
        export_band_cache_.fps != fps || export_band_cache_.speed != film_spd ||
        export_band_cache_.pic_w != pic_w || export_band_cache_.pic_h != pic_h ||
        export_band_cache_.export_open != export_open_ || export_band_cache_.range != vs.range ||
        export_band_cache_.in_frame != vs.in || export_band_cache_.out_frame != vs.out ||
        export_band_cache_.video_w != vs.width || export_band_cache_.video_h != vs.height ||
        export_band_cache_.video_fps != vs.fps || export_band_cache_.format != vs.format) {
      ExportSource source = ExportSourceNow();
      source.speed_keys.clear();   // the stretch is the same with a ramp, and its frames are not counted on every draw
      export_band_cache_.band = BandOf(vs, PlanExport(vs, source), shot.length, export_open_);
      export_band_cache_.doc_serial = doc_serial;
      export_band_cache_.doc_rev = doc_rev;
      export_band_cache_.shot_index = shot_idx;
      export_band_cache_.selected_id = sel_id;
      export_band_cache_.fps = fps;
      export_band_cache_.speed = film_spd;
      export_band_cache_.pic_w = pic_w;
      export_band_cache_.pic_h = pic_h;
      export_band_cache_.export_open = export_open_;
      export_band_cache_.range = vs.range;
      export_band_cache_.in_frame = vs.in;
      export_band_cache_.out_frame = vs.out;
      export_band_cache_.video_w = vs.width;
      export_band_cache_.video_h = vs.height;
      export_band_cache_.video_fps = vs.fps;
      export_band_cache_.format = vs.format;
    }
    const ExportBand band = export_band_cache_.band;
    const bool shown = band.shown && (export_open_ || custom);
    const int max_frame = std::max(1, shot.length - 1);
    const int cur_in = shown ? std::clamp(band.first, 0, max_frame - 1) : 0;
    const int cur_out = shown ? std::clamp(band.last, cur_in + 1, max_frame) : max_frame;
    const float x0 = frame_x(cur_in);
    const float x1 = std::max(x0 + px(4), frame_x(cur_out));
    const float top = body_top + Pixel();
    const float bottom = body_top + ruler;
    const float hit_half = px(6.5f);
    const float bar_h = px(7.0f);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool in_ruler_y = mouse.y >= body_top && mouse.y <= bottom && mouse.x >= lanes.x;
    const float cur_head_x = time_x(doc_->time());
    const bool on_playhead_cap = in_ruler_y && mouse.y < bottom - bar_h && std::fabs(mouse.x - cur_head_x) <= px(6.0f);
    const auto keys_of = [&](const char* id) {
      const Action* action = FindAction(id);
      return action ? ShortcutText(*action) : std::string();
    };
    const bool on_left = in_ruler_y && !on_playhead_cap && std::fabs(mouse.x - x0) <= hit_half;
    const bool on_right = in_ruler_y && !on_playhead_cap && std::fabs(mouse.x - x1) <= hit_half && !on_left;
    const bool on_bar = in_ruler_y && mouse.y >= bottom - bar_h && mouse.y <= bottom &&
                        mouse.x > x0 + hit_half && mouse.x < x1 - hit_half;

    // Begin drag on left handle, right handle, or bar body (always starts across the full timeline by default).
    if (workspace_drag_ == 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive()) {
      if (on_left) {
        workspace_drag_ = 1;
        workspace_drag_in_ = cur_in;
        workspace_drag_out_ = cur_out;
      } else if (on_right) {
        workspace_drag_ = 2;
        workspace_drag_in_ = cur_in;
        workspace_drag_out_ = cur_out;
      } else if (on_bar) {
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
          ClearWorkspace();
          workspace_owned_mouse = true;
        } else if (custom) {
          workspace_drag_ = 3;
          workspace_drag_grab_ = x_frame(mouse.x);
          workspace_drag_in_ = cur_in;
          workspace_drag_out_ = cur_out;
        }
      }
    }

    if (workspace_drag_ != 0) {
      workspace_owned_mouse = true;
      const int f = x_frame(mouse.x);
      int next_in = settings_.video.range == ExportRange::Custom ? settings_.video.in : workspace_drag_in_;
      int next_out = settings_.video.range == ExportRange::Custom ? settings_.video.out : workspace_drag_out_;
      if (workspace_drag_ == 1) {
        next_out = std::clamp(workspace_drag_out_, 1, max_frame);
        next_in = std::clamp(f, 0, next_out - 1);
        workspace_guide_a = next_in;
      } else if (workspace_drag_ == 2) {
        next_in = std::clamp(workspace_drag_in_, 0, max_frame - 1);
        next_out = std::clamp(f, next_in + 1, max_frame);
        workspace_guide_a = next_out;
      } else if (workspace_drag_ == 3) {
        const int span = std::max(1, workspace_drag_out_ - workspace_drag_in_);
        const int delta = f - workspace_drag_grab_;
        next_in = std::clamp(workspace_drag_in_ + delta, 0, std::max(0, max_frame - span));
        next_out = std::min(max_frame, next_in + span);
        workspace_guide_a = next_in;
        workspace_guide_b = next_out;
      }
      settings_.video.range = ExportRange::Custom;
      settings_.video.in = next_in;
      settings_.video.out = next_out;
      SyncWorkspaceLoop();
      ImGui::SetMouseCursor(workspace_drag_ == 3 ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_ResizeEW);
      if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        workspace_drag_ = 0;
        ChangeSettings(settings_);
        RememberRange();
      }
    } else if (on_left || on_right || (on_bar && custom)) {
      workspace_owned_mouse = true;
      ImGui::SetMouseCursor(on_bar ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_ResizeEW);
    }

    // Always draw the After-Effects-style Workspace bar (defaults to full timeline [0..max_frame])
    // and visually fill it to match the bottom-left Workspace/Overall sync percentage (green when 100% ready).
    {
      const bool is_custom = settings_.video.range == ExportRange::Custom;
      const int d_in = is_custom ? std::clamp(settings_.video.in, 0, max_frame - 1) : 0;
      const int d_out = is_custom ? std::clamp(settings_.video.out, d_in + 1, max_frame) : max_frame;
      const float dx0 = frame_x(d_in);
      const float dx1 = std::max(dx0 + px(4), frame_x(d_out));
      const ImU32 shade = Hex(0x000000, 90);
      if (is_custom && dx0 > lane_x) list->AddRectFilled(ImVec2(lane_x, top), ImVec2(dx0, bottom), shade);
      if (is_custom && dx1 < lane_x + lane_w) list->AddRectFilled(ImVec2(dx1, top), ImVec2(lane_x + lane_w, bottom), shade);

      const ArrivalNow ws_arrival = settings_.workspace_caching ? host_->Arrival() : ArrivalNow{};
      const StatusSync ws_sync = ws_arrival.can ? StatusSyncOf(ws_arrival) : StatusSync{};
      const ImU32 bar_col = settings_.workspace_caching
                                ? (ws_sync.ready ? Hex(0x6ED49B) : color::Accent())
                                : (is_custom ? color::Accent() : color::kTextFaint);
      const bool bar_hot = workspace_drag_ == 3 || (on_bar && is_custom);
      const bool left_hot = workspace_drag_ == 1 || on_left;
      const bool right_hot = workspace_drag_ == 2 || on_right;

      // Clean flat bar along the foot of the ruler with symmetrical pixel-snapped end notches.
      const float x_left = std::round(dx0);
      const float x_right = std::max(x_left + px(4), std::round(dx1));
      const float bar_top = std::round(bottom - px(4.5f));
      const float bar_bot = std::round(bottom - Pixel());
      list->AddRectFilled(ImVec2(x_left, bar_top), ImVec2(x_right, bar_bot),
                          WithAlpha(bar_col, settings_.workspace_caching ? 42u : (is_custom ? 55u : 28u)));
      if (settings_.workspace_caching) {
        const float fill_frac = std::clamp(static_cast<float>(ws_sync.percent) / 100.0f, 0.0f, 1.0f);
        const float fill_x1 = std::round(x_left + (x_right - x_left) * fill_frac);
        if (fill_x1 > x_left) {
          list->AddRectFilled(ImVec2(x_left, bar_top), ImVec2(fill_x1, bar_bot), WithAlpha(bar_col, bar_hot ? 235u : 190u));
        }
      } else if (is_custom) {
        list->AddRectFilled(ImVec2(x_left, bar_top), ImVec2(x_right, bar_bot), WithAlpha(bar_col, bar_hot ? 220u : 155u));
      }
      // Identical mirrored notches strictly inside [x_left, x_right] so both ends always look identical.
      const float notch_w = std::round(std::max(2.0f, px(3.0f)));
      const float notch_top = std::round(bar_top - px(3.0f));
      const ImU32 left_col = left_hot ? Blend(bar_col, IM_COL32_WHITE, 0.50f) : bar_col;
      const ImU32 right_col = right_hot ? Blend(bar_col, IM_COL32_WHITE, 0.50f) : bar_col;
      list->AddRectFilled(ImVec2(x_left, notch_top), ImVec2(x_left + notch_w, bar_bot), left_col);
      list->AddRectFilled(ImVec2(x_right - notch_w, notch_top), ImVec2(x_right, bar_bot), right_col);

      if (record_boxes_) {
        boxes_["workspace-in"] = Rect{dx0 - hit_half, top, hit_half * 2.0f, bottom - top};
        boxes_["workspace-out"] = Rect{dx1 - hit_half, top, hit_half * 2.0f, bottom - top};
        boxes_["workspace-bar"] = Rect{dx0 + hit_half, bottom - bar_h, std::max(0.0f, dx1 - dx0 - hit_half * 2.0f), bar_h};
      }
      if (left_hot || right_hot || bar_hot) {
        char tip[224];
        const double dur = static_cast<double>(d_out - d_in) / static_cast<double>(fps);
        if (settings_.workspace_caching) {
          std::snprintf(tip, sizeof(tip),
                        "Workspace %s - %s (%.2f s · %d%% %s). Drag handles to scope sync/cast, slide bar, or double-click for full timeline.",
                        FormatTimecode(d_in, fps).c_str(), FormatTimecode(d_out, fps).c_str(), dur, ws_sync.percent,
                        ws_sync.ready ? "ready" : "syncing");
        } else {
          std::snprintf(tip, sizeof(tip),
                        "Workspace %s - %s (%.2f s · loop %s). Drag handles to set loop/export range, slide bar, or double-click for full timeline.",
                        FormatTimecode(d_in, fps).c_str(), FormatTimecode(d_out, fps).c_str(), dur,
                        settings_.loop_workspace ? "on" : "off");
        }
        Tooltip(tip, left_hot ? keys_of("workspace-in") : right_hot ? keys_of("workspace-out") : std::string());
      }
    }
  }

  // Ruler: labels at a step that keeps them apart.
  {
    const float per_frame = lane_w / length;
    // Whole seconds unless the film is short enough to show single frames.
    const int steps[] = {1, 2, 5, 10, fps, fps * 2, fps * 5, fps * 10, fps * 30, fps * 60, fps * 300};
    int step = steps[10];
    const bool show_frames = static_cast<float>(fps) * per_frame >= px(360);
    for (const int candidate : steps) {
      if (candidate < fps && !show_frames) continue;
      if (candidate > 0 && static_cast<float>(candidate) * per_frame >= px(64)) {
        step = candidate;
        break;
      }
    }
    // A film of hours: the last of them until its labels have room too.
    while (step < shot.length / 2 && static_cast<float>(step) * per_frame < px(64)) step *= 2;
    const int minor = step % 4 == 0 && static_cast<float>(step / 4) * per_frame >= px(7) ? step / 4 : step % 2 == 0 ? step / 2 : step;
    // Counted past an int's end: the last mark of the longest film there is has another after it.
    const int64_t pace = std::max(1, minor);
    const int64_t shown_from = std::max<int64_t>(0, static_cast<int64_t>((lanes.x - px(60) - lane_x) / per_frame));
    for (int64_t mark = shown_from / pace * pace; mark < shot.length; mark += pace) {
      const int frame = static_cast<int>(mark);
      const bool major = frame % step == 0;
      const float tx = frame_x(frame);
      if (tx > lanes.right()) break;
      VLine(list, tx, body_top + ruler - (major ? px(9) : px(4)), body_top + ruler, major ? color::kLineStrong : color::kLine);
      if (major && tx < lane_x + lane_w - px(30)) {
        char label[24];
        if (step % fps == 0) {
          std::snprintf(label, sizeof(label), "%d s", frame / fps);
        } else {
          std::snprintf(label, sizeof(label), "%d:%02d", frame / fps, frame % fps);
        }
        list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(tx + px(5), body_top + px(3)), color::kTextFaint, label);
      }
    }
    list->PopClipRect();
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(area.x + px(14), body_top + px(5)), color::kTextFaint,
                  graph_open_ ? "Curves" : "Tracks");
    // FAF, Freeze at Frame, at the end of the Tracks' row over the eyes: the film held at the playhead's moment
    // while the cameras play their paths. Lit while it holds;
    // its moment is marked on the ruler. Its tooltip spells it out.
    {
      GroupButton freeze{"timeline-freeze", Icon::Play, doc_->frozen()};
      freeze.label = "FAF";
      const float cell = TextWidth(fonts_.caption, "FAF") + px(16);
      const float tall = ruler - px(6);
      const ImVec2 at(area.x + header - px(6) - cell, body_top + px(3));
      ButtonGroup(at, cell, tall, &freeze, 1, true);
      if (record_boxes_) boxes_["timeline-freeze"] = Rect{at.x, at.y, cell, tall};
      // Beside it the graph: the same film, its values as curves between their keys.
      GroupButton graph{"timeline-graph", Icon::Play, graph_open_};
      graph.label = "Graph";
      const float wide = TextWidth(fonts_.caption, "Graph") + px(16);
      const ImVec2 graph_at(at.x - px(5) - wide, at.y);
      ButtonGroup(graph_at, wide, tall, &graph, 1, true);
      if (record_boxes_) boxes_["timeline-graph"] = Rect{graph_at.x, graph_at.y, wide, tall};
      list->PushClipRect(Min(lanes), Max(lanes), true);
      if (doc_->frozen()) {
        const float fx = time_x(std::clamp(doc_->frozen_at(), 0.0, static_cast<double>(length)));
        VLine(list, fx, body_top + Pixel(), body_top + ruler, Hex(0x8FD3FF, 230));
        const float half = px(4);
        list->AddTriangleFilled(ImVec2(fx - half, body_top + Pixel()), ImVec2(fx + half, body_top + Pixel()),
                                ImVec2(fx, body_top + Pixel() + half * 1.4f), Hex(0x8FD3FF, 230));
      }
    }

    for (const auto& [start, end] : shot.freezes) {
      const float mark_x = frame_x(start), y = frame_x(end);
      list->AddRectFilled(ImVec2(mark_x, body_top), ImVec2(y, body_top + ruler - px(4)), Hex(0x65BDFF, 43));
      list->AddRectFilled(ImVec2(mark_x, body_top), ImVec2(y, body_top + px(2)), Hex(0x65BDFF));
    }
    int near_mark = -1;
    float closest = px(6);
    for (const auto& mark : shot.markers) {
      const float mark_x = frame_x(mark.first);
      const float dist = std::fabs(ImGui::GetIO().MousePos.x - mark_x);
      if (dist <= closest) { closest = dist; near_mark = mark.first; }
      VLine(list, mark_x, body_top, body_top + ruler - px(4), Hex(0xF1B853));
      list->AddTriangleFilled(ImVec2(mark_x - px(5), body_top), ImVec2(mark_x + px(5), body_top),
                              ImVec2(mark_x, body_top + px(7)), Hex(0xF1B853));
    }
    int near_cue = -1;
    snap_line_ = -1;  // cleared once per timeline frame so ruler cue drags & track drags both show the snap guide
    const float cue_lane_x = frame_x(0);
    const float cue_lane_w = frame_x(1000) - cue_lane_x;
    const bool cue_owned_mouse = !workspace_owned_mouse && WorldCueRulerInput(body_top, ruler - px(4), cue_lane_x, cue_lane_w, 1000.0f);
    DrawWorldCueMarks(list, body_top, ruler - px(4), cue_lane_x, cue_lane_w, 1000.0f, &near_cue);
    // Scrub by dragging in the ruler (yields when a workspace In/Out handle, bar, or world cue marker is grabbed).
    if (!workspace_owned_mouse && !cue_owned_mouse) {
      ImGui::SetCursorScreenPos(ImVec2(area.x + header, body_top));
      ImGui::InvisibleButton("##ruler", ImVec2(area.w - header, ruler));
      if (ImGui::IsItemHovered() && near_mark >= 0)
        ImGui::SetTooltip("%s  /  %d", shot.markers.at(near_mark).c_str(), near_mark);
      if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        marker_frame_ = near_mark >= 0 ? near_mark : x_frame(ImGui::GetIO().MousePos.x);
        std::snprintf(marker_name_, sizeof(marker_name_), "%s",
                      near_mark >= 0 ? shot.markers.at(near_mark).c_str() : "");
        ImGui::OpenPopup("##marker-popup");
      }
      if (ImGui::IsItemActive()) {
        scrubbing_ = true;
        StopPlayback();
        doc_->SetPlayhead(near_mark >= 0 && !ImGui::GetIO().KeyAlt ? near_mark : near_cue >= 0 && !ImGui::GetIO().KeyAlt ? near_cue : x_frame(ImGui::GetIO().MousePos.x));
      }
      if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
  }

  list->PopClipRect();
  if (ImGui::BeginPopup("##marker-popup")) {
    ImGui::TextDisabled("MARKER    %d", marker_frame_);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(px(202));
    const bool enter = ImGui::InputTextWithHint("##mark", "Name this moment", marker_name_, sizeof(marker_name_),
                                               ImGuiInputTextFlags_EnterReturnsTrue);
    if (enter || ImGui::Button("Save")) {
      doc_->EditShot("Name marker")->markers[marker_frame_] =
          marker_name_[0] ? std::string(marker_name_) : "Marker " + std::to_string(marker_frame_);
      ImGui::CloseCurrentPopup();
    }
    if (shot.markers.count(marker_frame_)) {
      ImGui::SameLine();
      if (ImGui::Button("Remove")) {
        doc_->EditShot("Remove marker")->markers.erase(marker_frame_);
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::EndPopup();
  }
  // Rows scroll; the ruler does not.
  const float rows_top = body_top + ruler + Pixel();   // below the ruler's seam
  const float bar_height = TimeZoomed() ? px(8) : 0.0f;
  const float rows_height = area.bottom() - rows_top - bar_height;
  // The playhead's cap in the ruler, over what lies below it.
  const auto draw_cap = [&] {
    const float x_now = time_x(doc_->time());
    const float cap_w = std::max(1.0f, std::round(s_));
    list->PushClipRect(ImVec2(lanes.x, body_top), Max(area), true);
    list->AddLine(ImVec2(x_now, body_top + px(4)), ImVec2(x_now, rows_top), color::Accent(), cap_w);
    const float cap = px(6);
    const ImVec2 points[5] = {{x_now - cap, body_top + px(3)},
                              {x_now + cap, body_top + px(3)},
                              {x_now + cap, body_top + px(11)},
                              {x_now, body_top + px(18)},
                              {x_now - cap, body_top + px(11)}};
    list->AddConvexPolyFilled(points, 5, color::Accent());
    list->AddLine(ImVec2(x_now - cap + Pixel(), body_top + px(3) + Pixel() * 0.5f),
                  ImVec2(x_now + cap - Pixel(), body_top + px(3) + Pixel() * 0.5f), Hex(0xFFFFFF, 110), Pixel());
    list->PopClipRect();
  };
  const Rect time_bar{lanes.x, area.bottom() - bar_height, lanes.w, bar_height};
  if (graph_open_) {
    DrawGraph(Rect{area.x, rows_top, area.w, rows_height}, header, lane_x, lane_w, length);
    DrawTimeBar(time_bar);
    draw_cap();
    return;
  }
  ImGui::SetCursorScreenPos(ImVec2(area.x, rows_top));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
  ImGui::BeginChild("##tracks", ImVec2(area.w, rows_height), false, ImGuiWindowFlags_NoScrollWithMouse);
  SmoothScrolling();
  ImDrawList* rows = ImGui::GetWindowDrawList();
  const float row = px(30);
  const float vis_y0 = rows_top - row * 1.5f;
  const float vis_y1 = rows_top + rows_height + row * 1.5f;
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const Item* in_use = Camera();

  const auto over_eye = [&](ImVec2 at) {
    return mouse.x >= at.x + header - px(28) && mouse.x < at.x + header - px(6);
  };
  const auto toggle_eye = [&](const Item& item) {
    if (Item* edit = doc_->EditItem(item.id, item.hidden ? "Show track" : "Hide track")) {
      edit->hidden = !edit->hidden;
      if (item.kind == ItemKind::Actor) host_->Recast();
    }
  };
  const auto draw_eye = [&](const Item& item, ImVec2 at, bool hovered) {
    const bool over = hovered && over_eye(at);
    if (record_boxes_) boxes_["track-visible:" + std::to_string(item.id)] = Rect{at.x + header - px(28), at.y, px(22), row};
    DrawIcon(rows, item.hidden ? Icon::EyeOff : Icon::Eye, ImVec2(at.x + header - px(17), at.y + row * 0.5f),
             px(15), over ? color::kText : item.hidden ? Hex(0xE39065) : color::kTextDim);
    if (over) {
      if (item.kind == ItemKind::Light && item.light == LightKind::Own) Tooltip(item.hidden ? "Light the film with it again" : "Switch the light off for the whole film", {});
      else if (item.kind == ItemKind::Light) Tooltip(item.hidden ? "Enable light keys" : "Return light to level control", {});
      else if (item.kind == ItemKind::Prop) Tooltip(item.hidden ? "Show the prop" : "Take the prop out of the picture", {});
      else if (item.kind == ItemKind::Vehicle) Tooltip(item.hidden ? "Show vehicle and its explosions" : "Hide vehicle and its explosions", {});
      else Tooltip(item.hidden ? "Show track" : "Hide track", {});
    }
  };
  const auto draw_track_plate = [&](ImVec2 at, bool current, bool hovered) {
    const ImVec2 pmin(at.x + px(6), at.y + px(2));
    const ImVec2 pmax(at.x + header - px(6), at.y + row - px(2));
    if (current) {
      // Clear the previous row's bottom hairline so no thin line hugs the selected track pill,
      // and draw a clean frameless plate with a tiny subtle drop shadow underneath.
      HLine(rows, at.x, at.x + header - Pixel(), at.y - Pixel(), color::kPanel);
      SoftShadow(rows, pmin, pmax, px(5), px(3.0f), 78);
      FillV(rows, pmin, pmax, Hex(0x3F3F3F), Hex(0x343434), px(5));
    } else {
      if (hovered) rows->AddRectFilled(pmin, pmax, color::kRaised, px(5));
      HLine(rows, at.x, at.x + header - Pixel(), at.y + row - Pixel(), Hex(0x0B0B0B));
    }
  };

  // The cameras' tracks here, the lights' (lights_ui.cpp) after the actors', in the outliner's order:
  // their keys are picked, dragged and swept alike. A light is never selected, as the picture is seen
  // through the selected camera: a click on its track shows it on the Light page instead.
  const auto keyed_track = [&](const Item& item) {
    const bool light = item.kind == ItemKind::Light;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool row_busy = drag_item_ == item.id || lane_sweep_item_ == item.id;
    if (!row_busy && !record_boxes_ && (at.y + row < vis_y0 || at.y > vis_y1)) {
      ImGui::Dummy(ImVec2(area.w, row));
      return;
    }
    const bool current = light ? item.id == light_ : in_use && item.id == in_use->id;
    ImGui::PushID(item.id);
    if (ImGui::InvisibleButton("##head", ImVec2(header, row))) {
      if (over_eye(at)) toggle_eye(item);
      else if (light) {
        light_ = item.id;
        page_ = Page::Light;
        panels_.right = true;
      } else {
        PickCamera(item.id);
      }
    }
    const bool head_hovered = ImGui::IsItemHovered();
    ImGui::SameLine(0, 0);
    ImGui::InvisibleButton("##lane", ImVec2(area.w - header, row));
    const bool lane_hovered = ImGui::IsItemHovered();
    // The key under the pointer, if any: it can be picked up and dragged to a new time (item.keys is ascending).
    int under = -1;
    if ((lane_hovered || ImGui::IsItemActivated()) && !item.keys.empty()) {
      float best = px(7);
      const float inv_w = length / std::max(1.0f, lane_w);
      const float hit_frames = (px(8) + 1.0f) * inv_w;
      const float center_f = (mouse.x - lane_x) * inv_w;
      const int f0 = static_cast<int>(std::floor(center_f - hit_frames)) - 1;
      const int f1 = static_cast<int>(std::ceil(center_f + hit_frames)) + 1;
      const auto it0 = std::lower_bound(item.keys.begin(), item.keys.end(), f0);
      const auto it1 = std::upper_bound(it0, item.keys.end(), f1);
      for (auto it = it0; it != it1; ++it) {
        const float distance = std::fabs(frame_x(*it) - mouse.x);
        if (distance <= best) {
          best = distance;
          under = *it;
        }
      }
    }
    // Wait for release before seeking. Drags and sweeps leave the playhead alone.
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsItemActivated()) {
      if (light) {
        light_ = item.id;
      } else {
        PickCamera(item.id);
      }
      drag_item_ = 0;
      lane_sweep_item_ = 0;
      if (under >= 0) {
        // One of the picked keys keeps the others picked, so that they can be moved together.
        key_press_picked_ = Picked(key_picks_, item.id, under);
        key_seek_ = !io.KeyCtrl && !io.KeyShift;
        key_press_moved_ = false;
        if (!key_press_picked_ || io.KeyCtrl || io.KeyShift) {
          PickKey(item.id, item.keys, under, io.KeyCtrl, io.KeyShift);
        } else {
          PickedAKey();
        }
        if (Picked(key_picks_, item.id, under)) {   // not a key Ctrl has just let go
          drag_item_ = item.id;
          drag_key_ = under;
          // A key is caught a few pixels to either side of it: it moves by as much as the pointer
          // does from here on, and not at all for a click.
          key_press_x_ = mouse.x;
          key_press_grab_ = x_frame(mouse.x) - under;
        }
      } else {
        lane_sweep_item_ = item.id;
        lane_sweep_x_ = mouse.x;
        lane_sweep_moved_ = false;
        sweep_beside_ = io.KeyCtrl && key_picks_.item == item.id ? key_picks_.frames : std::vector<int>();
      }
    }
    if (ImGui::IsItemActive()) {
      if (drag_item_ == item.id) {
        if (std::fabs(mouse.x - key_press_x_) >= px(3)) key_press_moved_ = true;
        if (key_press_moved_) {
          const int moved =
              doc_->MoveKeys(item.id, key_picks_.frames, x_frame(mouse.x) - key_press_grab_ - drag_key_, "drag-key");
          if (moved != 0) {
            ShiftPicks(&key_picks_, moved);
            drag_key_ += moved;
          }
        }
      } else if (lane_sweep_item_ == item.id) {
        if (std::fabs(mouse.x - lane_sweep_x_) >= px(4)) lane_sweep_moved_ = true;
        if (lane_sweep_moved_) {
          SweepKeys(&key_picks_, item.id, item.keys, x_frame(lane_sweep_x_), x_frame(mouse.x), sweep_beside_);
          if (key_picks_.frames.empty()) {
            key_focus_ = false;
          } else {
            PickedAKey();
          }
        }
      }
    }
    if (ImGui::IsItemDeactivated()) {
      if (drag_item_ == item.id) {
        doc_->EndGesture();
        // A click on one of several picked keys, not a drag: that one alone stays picked.
        if (!key_press_moved_ && key_seek_ && !io.KeyCtrl && !io.KeyShift) {
          if (key_press_picked_) PickKey(item.id, item.keys, drag_key_, false, false);
          if (!light && ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
              !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left, px(3))) {
            StopPlayback();
            doc_->SetPlayhead(drag_key_);
          }
        }
        drag_item_ = 0;
      } else if (lane_sweep_item_ == item.id) {
        if (!lane_sweep_moved_) {
          ClearPicks(&key_picks_);
          key_focus_ = false;
        }
        lane_sweep_item_ = 0;
      }
    }
    const bool dragging = drag_item_ == item.id;
    const bool sweeping = lane_sweep_item_ == item.id && lane_sweep_moved_;
    if ((under >= 0 && lane_hovered && !sweeping) || dragging) {
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
      if (!dragging) {
        Tooltip(Picked(key_picks_, item.id, under) && key_picks_.frames.size() > 1
                    ? "Drag to move the picked keys in time"
                    : light ? "Click to pick this key, drag to move it in time"
                            : "Click to go to this key, drag to move it in time",
                {});
      }
    }
    ImGui::PopID();

    // The name plate, on the panel.
    draw_track_plate(at, current, head_hovered || lane_hovered);
    TapeStrip(rows, ImVec2(at.x + px(14), at.y + px(8)), ImVec2(at.x + px(19), at.y + row - px(8)), Tape(item.tape), px(1.5f));
    DrawIcon(rows, light ? Icon::Light : Icon::Camera, ImVec2(at.x + px(34), at.y + row * 0.5f), px(15),
             current ? color::kText : color::kTextDim);
    DrawTextFit(rows, fonts_.body, ImVec2(at.x + px(50), at.y + std::round((row - fonts_.body->FontSize) * 0.5f)),
                header - px(84), item.hidden ? color::kTextFaint : current ? color::kText : Hex(0xC8C8C8), item.name);
    draw_eye(item, at, head_hovered);

    // The lane, in the well.
    const ImVec2 lane_min(area.x + header + Pixel(), at.y);
    const ImVec2 lane_max(area.right(), at.y + row);
    if (current) {
      rows->AddRectFilled(lane_min, lane_max, Hex(0x1D1D1D));
    } else if (head_hovered || lane_hovered) {
      rows->AddRectFilled(lane_min, lane_max, Hex(0x181818));
    }
    HLine(rows, lane_min.x, lane_max.x, at.y + row - Pixel(), Hex(0x0B0B0B));
    rows->PushClipRect(lane_min, lane_max, true);

    const float inv_w = length / std::max(1.0f, lane_w);
    const int min_f = static_cast<int>(std::floor((lane_min.x - px(40) - lane_x) * inv_w)) - 1;
    const int max_f = static_cast<int>(std::ceil((lane_max.x + px(40) - lane_x) * inv_w)) + 1;
    const auto vis_begin = std::lower_bound(item.keys.begin(), item.keys.end(), min_f);
    const auto vis_end = std::upper_bound(vis_begin, item.keys.end(), max_f);

    const float cy = at.y + row * 0.5f;
    if (light) {
      // When the film has the light on: a band in its tape from each key that switches it on to the
      // next key, a thin dark line while it is off; before its first key, nothing (the level's own).
      // One of the film's own (core/own_light.h) is on from the film's start until a key says otherwise.
      const bool own = item.light == LightKind::Own;
      if (own && !item.light_camera) {
        const float x1 = item.keys.empty() ? lane_x + lane_w : frame_x(item.keys[0]);
        rows->AddRectFilled(ImVec2(frame_x(0), cy - px(4)), ImVec2(x1, cy + px(4)), Tape(item.tape, current ? 150u : 95u), px(2));
      }
      size_t band_i = static_cast<size_t>(vis_begin - item.keys.begin());
      if (band_i > 0) --band_i;   // include a band starting left of the viewport that spans into it
      const size_t band_end = static_cast<size_t>(vis_end - item.keys.begin());
      for (size_t i = band_i; i < band_end; ++i) {
        const bool on = i >= item.switches.size() || item.switches[i] != 0;
        const float x0 = frame_x(item.keys[i]);
        const float x1 = i + 1 < item.keys.size() ? frame_x(item.keys[i + 1]) : lane_x + lane_w;
        if (on) {
          rows->AddRectFilled(ImVec2(x0, cy - px(4)), ImVec2(x1, cy + px(4)), Tape(item.tape, current ? 150u : 95u), px(2));
        } else {
          rows->AddRectFilled(ImVec2(x0, cy - px(1)), ImVec2(x1, cy + px(1)), Hex(0x3C3C3C), px(1));
        }
      }
      if (item.keys.empty() && !own && (current || lane_hovered)) {
        rows->AddText(fonts_.caption, fonts_.caption->FontSize,
                      ImVec2(lanes.x + px(16), at.y + std::round((row - fonts_.caption->FontSize) * 0.5f)), color::kTextFaint,
                      "No keys yet: On or Off at the playhead on the Light page. Until its first key it is as the level has it");
      }
    } else if (int first = 0, last = 0; IsPlayerView(item) && CameraSpan(item, &first, &last)) {
      // A player view: one bar for what the game showed, as a recording's bar, and no keys.
      const ImVec2 min(frame_x(first), at.y + px(4));
      const ImVec2 max(std::max(min.x + px(3), frame_x(last)), at.y + row - px(5));
      if (record_boxes_) boxes_["player-view-bar:" + std::to_string(item.id)] = Rect{min.x, min.y, max.x - min.x, max.y - min.y};
      const ImU32 tape = Tape(item.tape);
      const bool lit = current || (lane_hovered && mouse.x >= min.x && mouse.x <= max.x);
      SoftShadow(rows, min, max, px(4), px(2.5f), 66);
      FillV(rows, min, max, Blend(Hex(0x1E1E1E), tape, lit ? 0.30f : 0.18f), Blend(Hex(0x161616), tape, lit ? 0.22f : 0.12f), px(4));
      rows->AddRect(min, max, Blend(Hex(0x080808), tape, 0.55f), px(4), 0, Pixel());
      if (max.x - min.x > px(30)) {
        const std::string label = "Player view, " + CameraCaption(item, doc_->film().fps);
        const ImVec4 text_clip(min.x + px(2), min.y, max.x - px(4), max.y);
        rows->AddText(fonts_.caption, fonts_.caption->FontSize,
                      ImVec2(min.x + px(7), std::round((min.y + max.y) * 0.5f - fonts_.caption->FontSize * 0.5f - px(1))),
                      lit ? color::kText : Hex(0xDADADA), label.c_str(), label.c_str() + label.size(), 0.0f, &text_clip);
      }
    } else if (item.keys.size() >= 2) {
      // Where the camera moves: a band from its first key to its last.
      const float x0 = frame_x(item.keys.front());
      const float x1 = frame_x(item.keys.back());
      rows->AddRectFilled(ImVec2(x0, cy - px(2)), ImVec2(x1, cy + px(2)), Tape(item.tape, current ? 120u : 70u), px(2));
    }
    // What a sweep has covered so far.
    if (sweeping) {
      const ImVec2 sweep_min(std::max(lane_min.x, std::min(lane_sweep_x_, mouse.x)), at.y + px(3));
      const ImVec2 sweep_max(std::min(lane_max.x, std::max(lane_sweep_x_, mouse.x)), at.y + row - px(3));
      rows->AddRectFilled(sweep_min, sweep_max, WithAlpha(color::Accent(), 34), px(2));
      rows->AddRect(sweep_min, sweep_max, WithAlpha(color::Accent(), 150), px(2), 0, Pixel());
    }
    const KeyLane lane = LaneOfKeys("timeline", TrackKeyList(item.id));
    KeyPile pile(rows);
    for (auto it = vis_begin; it != vis_end; ++it) {
      const size_t k = static_cast<size_t>(it - item.keys.begin());
      const int key = *it;
      const bool here = key == doc_->playhead() && current;
      const bool picked = Picked(key_picks_, item.id, key);
      const float x = frame_x(key);
      if (x < lane_min.x - px(40) || x > lane_max.x + px(40)) continue;   // beside what the lane shows, a flash and all
      const bool over = key == under && lane_hovered && !sweeping;
      // A light's key that switches it off is dark.
      const bool off = light && k < item.switches.size() && item.switches[k] == 0;
      pile.Put(ImVec2(x, cy), px(5.5f),
               picked ? color::Accent() : here ? color::kText : off ? Hex(0x4A4A4A) : Tape(item.tape),
               LookOfKey(lane, key, over, picked, picked && dragging && key_press_moved_));
    }
    pile.Finish();
    rows->PopClipRect();
  };
  for (const Item& item : shot.items) {
    if (item.kind == ItemKind::Camera) keyed_track(item);
  }
  // The look is of the picture, so its values are under the cameras: at the foot of the list "Focus distance" read
  // as the last car's.
  LookKeyRows(rows, area.x, header, area.w, row, lane_x, lane_w, length);

  // The actors' tracks: what each performs, and when (core/performance.h). A clip is a cue of the
  // level, or a clip of the animation browser; it plays when the film's time reaches it while the
  // film plays.
  OverlayTrackRows(rows, area.x, header, area.w, row, lane_x, lane_w, length);   // overlays_ui.cpp
  EffectsTrackRow(rows, area.x, header, area.w, row, lane_x, lane_w, length);    // world_cue_ui.cpp
  int dropped_clip = -1;   // a clip of the browser let go on a row: its index in anims_.shown
  int dropped_on = 0;      // that row's actor
  int dropped_at = 0;      // the frame under the pointer
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Actor) continue;
    const bool has_death = std::any_of(item.clips.begin(), item.clips.end(), DeathClip);
    const bool gait = std::any_of(item.walks.begin(), item.walks.end(), [](const Walk& w) { return !IsTake(w); });
    const bool open = open_tracks_.count(item.id) > 0;
    const auto actor_row = [&](bool death_row) {
      const ImVec2 at = ImGui::GetCursorScreenPos();
      const bool row_busy = (clip_drag_ != 0 && clip_item_ == item.id) || (walk_bar_item_ == item.id) ||
                            (gait_key_item_ == item.id && gait_key_dragging_);
      if (!row_busy && (at.y + row < vis_y0 || at.y > vis_y1)) {
        ImGui::Dummy(ImVec2(area.w, row));
        if (!death_row && gait && open) GaitKeyRow(rows, item, area.x, header, area.w, row, lane_x, lane_w, length);
        return;
      }
      const bool current = picks_.count(item.id) > 0;
      ImGui::PushID(item.id);
      ImGui::PushID(death_row ? "death" : "body");
      const bool expandable = !death_row && (gait || has_death || !item.faces.empty() || !item.pose.empty());
      // A folded actor owns all clips. Expansion moves deaths to their
      // own lane, using the same rule for drawing and pointer input.
      const auto on_row = [&](const Clip& clip) { return (open && DeathClip(clip)) == death_row; };
      const ImVec2 arrow_min(at.x + header - px(48), at.y), arrow_max(at.x + header - px(28), at.y + row);
      if (ImGui::InvisibleButton("##head", ImVec2(header, row))) {
        const ImVec2 m = ImGui::GetIO().MousePos;
        if (!death_row && over_eye(at)) toggle_eye(item);
        else if (expandable && m.x >= arrow_min.x && m.x < arrow_max.x) {
          if (open) {
            open_tracks_.erase(item.id);
          } else {
            open_tracks_.insert(item.id);
          }
        } else if (!ImGui::GetIO().KeyCtrl && picks_.size() == 1 && picks_.count(item.id) > 0) {
          picks_.clear();
          actor_ = 0;
          actor_focus_ = false;
        } else {
          PickActor(item.id, ImGui::GetIO().KeyCtrl);
        }
      }
      const bool head_hovered = ImGui::IsItemHovered();
      if (record_boxes_) {
        NoteBox(std::string(death_row ? "death-row:" : "track:") + std::to_string(item.id));
        if (expandable) boxes_["track-open:" + std::to_string(item.id)] = Rect{arrow_min.x, arrow_min.y, arrow_max.x - arrow_min.x, row};
      }
      // A right click on his row opens his menu (actor_menu.cpp), as on him in the picture.
      const bool head_menu = ImGui::IsItemClicked(ImGuiMouseButton_Right);
      ImGui::SameLine(0, 0);
      ImGui::InvisibleButton("##lane", ImVec2(area.w - header, row));
      const bool lane_hovered = ImGui::IsItemHovered();
      if (head_menu || ImGui::IsItemClicked(ImGuiMouseButton_Right)) OpenActorMenu(item.id, ImGui::GetIO().MousePos);
      const bool activated = ImGui::IsItemActivated();
      const bool active = ImGui::IsItemActive();
      const bool deactivated = ImGui::IsItemDeactivated();
      // A clip dragged out of the animation browser goes onto this row where it is let go: after the
      // rows are drawn, as it changes them.
      if (!death_row && ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kClipPayload);
            payload && payload->DataSize == static_cast<int>(sizeof(size_t))) {
          size_t index = 0;
          std::memcpy(&index, payload->Data, sizeof(index));
          if (index < anims_.shown.size()) {
            dropped_clip = static_cast<int>(index);
            dropped_on = item.id;
            dropped_at = std::max(0, x_frame(mouse.x));
          }
        }
        ImGui::EndDragDropTarget();
      }
      ImGui::PopID();
      ImGui::PopID();

      // The clip under the pointer, and whether the pointer is on its end (which makes it longer or
      // shorter).
      const auto clip_x0 = [&](const Clip& clip) { return frame_x(clip.start); };
      const auto clip_x1 = [&](const Clip& clip) { return time_x(static_cast<double>(clip.start + clip.length)); };
      int under = -1;
      bool on_end = false;
      if (lane_hovered || activated) {
        for (size_t i = 0; i < item.clips.size(); ++i) {
          if (!on_row(item.clips[i])) continue;
          const float x0 = clip_x0(item.clips[i]), x1 = clip_x1(item.clips[i]);
          if (mouse.x < x0 - Pixel() || mouse.x > x1 + px(3)) continue;
          under = static_cast<int>(i);
          on_end = mouse.x >= x1 - px(6) && x1 - x0 >= px(12);
        }
      }
      const auto stretchable = [](const Clip& c) {
        return !c.hold && !IsActPath(c.label) && (!IsScenePath(c.label) || IsWeaponMovePath(c.label));
      };
      if (on_end && under >= 0 && !active && stretchable(item.clips[static_cast<size_t>(under)]))
        ImGui::SetTooltip("Drag to trim   /   Shift + drag to time stretch");
      // walk_tool.cpp: his walks' bars, picked and moved; a clip over one is the clip's.
      const bool walk_bar = !death_row && WalkBarInput(item, under >= 0, lane_x, lane_w, length, lane_hovered, activated, active, deactivated);
      if (activated && !walk_bar) {
        if (under >= 0) StopPlayback();
        if (under >= 0 && !on_end && ImGui::GetIO().KeyShift && clip_item_ == item.id && clip_index_ >= 0 &&
            clip_index_ < static_cast<int>(item.clips.size())) {
          // Shift+click: the run of his performances from the one picked to this one, to copy (Ctrl+C) or
          // remove (Delete) together. Nothing is dragged.
          clip_last_ = under;
          clip_focus_ = true;
          clip_drag_ = 3;
          PickActor(item.id, false);
          actor_focus_ = false;
        } else if (under >= 0) {
          clip_item_ = item.id;
          clip_index_ = under;
          clip_last_ = -1;
          clip_focus_ = true;
          clip_drag_ = on_end ? 2 : 1;
          const Clip& source = item.clips[static_cast<size_t>(under)];
          stretch_span_ = on_end && ImGui::GetIO().KeyShift && stretchable(source)
                              ? static_cast<float>(source.length) * ClipSpeed(source.speed) : 0.0f;
          clip_grab_ = x_frame(mouse.x) - item.clips[static_cast<size_t>(under)].start;
          clip_held_.Take(item.clips, under);
          PickActor(item.id, false);
          actor_focus_ = false;   // Delete is the clip's now, not the actor's
        } else {
          clip_item_ = 0;
          clip_index_ = -1;
          clip_last_ = -1;
        }
      }
      const bool mine = clip_item_ == item.id && clip_index_ >= 0 && clip_index_ < static_cast<int>(item.clips.size());
      if (active && !walk_bar) {
        if ((clip_drag_ == 1 || clip_drag_ == 2) && mine) {
          StopPlayback();
          // Tried on a copy first: an undo step is made only for a change.
          std::vector<Clip> clips = item.clips;
          const int target = x_frame(mouse.x);
          int index = clip_index_;
          // Near another clip's or walk's edge, a camera key, the playhead or an end of the film, it lands
          // on it (core/timeline_snap.h). Alt held: where the pointer says.
          const bool snap = !ImGui::GetIO().KeyAlt;
          const double reach = static_cast<double>(px(8)) * length / std::max(1.0f, lane_w);
          const Clip& dragged = clips[static_cast<size_t>(clip_index_)];
          const std::vector<int> edges =
              snap ? SnapEdges(shot, doc_->playhead(), fps, item.id, clip_index_, -1, -1, ActorPlansNow()) : std::vector<int>();
          if (clip_drag_ == 1) {
            // From the clips as they were when it was taken hold of; without room it stays where it was last.
            const Clip* held = clip_held_.held();
            const int start = SnapBlock(target - clip_grab_, held ? held->length : dragged.length, edges, reach, &snap_line_);
            index = DragClip(clip_held_.taken(), clip_held_.index(), start, shot.length, &clips);
          } else {
            const int start = dragged.start;
            const int end = SnapFrame(target + 1, edges, reach, &snap_line_);   // the frame after its last
            ResizeClip(&clips, clip_index_, end - start, shot.length);
            if (stretch_span_ > 0) {
              auto& stretched = clips[static_cast<size_t>(clip_index_)];
              stretched.speed = ClipSpeed(stretch_span_ / static_cast<float>(std::max(1, stretched.length)));
              ImGui::SetTooltip("Time stretch   %.2fx   %d frames", stretched.speed, stretched.length);
            }
          }
          if (index >= 0 && !SameClips(clips, item.clips)) {
            if (Item* edit = doc_->EditItem(item.id, clip_drag_ == 1 ? "Move performance" : "Change performance's length",
                                            "drag-clip")) {
              edit->clips = std::move(clips);
              clip_index_ = index;
              clip_last_ = -1;   // one block moved: the run is that block alone
            }
          }
        }
      }
      if (deactivated && clip_drag_ != 0 && clip_item_ == item.id) {
        doc_->EndGesture();
        clip_drag_ = 0;
      }
      const bool dragging_clip = active && (clip_drag_ == 1 || clip_drag_ == 2) && clip_item_ == item.id;
      if (dragging_clip ? clip_drag_ == 2 : (under >= 0 && lane_hovered && on_end)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
      } else if (dragging_clip || (under >= 0 && lane_hovered)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      }
      if (under >= 0 && lane_hovered && !dragging_clip) {
        const Clip& clip = item.clips[static_cast<size_t>(under)];
        const std::string timing = ClipTimingText(clip);
        Tooltip(TitleOf(clip.label) + ", " + Format("%.1f s", static_cast<double>(clip.length) / fps) +
                    (timing.empty() ? std::string() : ", " + timing) +
                    ". Drag to move it, drag its end for how long it plays, Delete removes it, Shift+click picks a run "
                    "of them to copy with Ctrl+C. Its speed, direction and freeze frame are on the Actor page.",
                {});
      }

      // The name plate, on the panel.
      draw_track_plate(at, current, head_hovered || lane_hovered);
      TapeStrip(rows, ImVec2(at.x + px(14), at.y + px(8)), ImVec2(at.x + px(19), at.y + row - px(8)), Tape(item.tape), px(1.5f));
      DrawIcon(rows, death_row ? Icon::Star : Icon::Actor, ImVec2(at.x + px(34), at.y + row * 0.5f), px(15), current ? color::kText : color::kTextDim);
      DrawTextFit(rows, fonts_.body, ImVec2(at.x + px(50), at.y + std::round((row - fonts_.body->FontSize) * 0.5f)),
                  header - px(death_row ? 62.f : 84.f) - (expandable ? px(22) : 0.0f),
                  item.hidden ? color::kTextFaint : current ? color::kText : Hex(0xC8C8C8), death_row ? "Deaths" : item.name);
      if (!death_row) draw_eye(item, at, head_hovered);
      if (expandable) {
        // A small triangle: pointing right when the row is shut, down when it is open.
        const ImVec2 c((arrow_min.x + arrow_max.x) * 0.5f, at.y + row * 0.5f);
        const float r = px(4.0f);
        const bool over = head_hovered && mouse.x >= arrow_min.x && mouse.x < arrow_max.x;
        const ImU32 tint = over ? color::kText : color::kTextDim;
        if (open) {
          rows->AddTriangleFilled(ImVec2(c.x - r, c.y - r * 0.6f), ImVec2(c.x + r, c.y - r * 0.6f), ImVec2(c.x, c.y + r * 0.7f), tint);
        } else {
          rows->AddTriangleFilled(ImVec2(c.x - r * 0.6f, c.y - r), ImVec2(c.x - r * 0.6f, c.y + r), ImVec2(c.x + r * 0.7f, c.y), tint);
        }
        if (over) Tooltip(open ? "Collapse actor tracks" : "Expand actor tracks", {});
      }

      // The lane, in the well.
      const ImVec2 lane_min(area.x + header + Pixel(), at.y);
      const ImVec2 lane_max(area.right(), at.y + row);
      if (current) {
        rows->AddRectFilled(lane_min, lane_max, Hex(0x1D1D1D));
      } else if (head_hovered || lane_hovered) {
        rows->AddRectFilled(lane_min, lane_max, Hex(0x181818));
      }
      HLine(rows, lane_min.x, lane_max.x, at.y + row - Pixel(), Hex(0x0B0B0B));
      if (item.clips.empty() && item.walks.empty() && (current || lane_hovered)) {
        rows->AddText(fonts_.caption, fonts_.caption->FontSize,
                      ImVec2(lanes.x + px(16), at.y + std::round((row - fonts_.caption->FontSize) * 0.5f)), color::kTextFaint,
                      "No performance yet: + on a cue of the Actor page, or a clip dragged from the animation browser");
      }

      // The clips: blocks in the actor's tape colour, each with its cue's name, over his walks' bars.
      rows->PushClipRect(lane_min, lane_max, true);
      if (!death_row) DrawWalkBars(rows, item, at.y, row, lane_x, lane_w, length, lane_hovered && under < 0, open);
      const int run_first = mine ? picked_clip_first() : -1;   // the picked block, or the picked run of them
      const int run_last = mine ? picked_clip_last() : -1;
      for (size_t i = 0; i < item.clips.size(); ++i) {
        const Clip& clip = item.clips[i];
        if (!on_row(clip)) continue;
        const bool picked = mine && static_cast<int>(i) >= run_first && static_cast<int>(i) <= run_last;
        const bool lit = picked || (static_cast<int>(i) == under && lane_hovered);
        const ImVec2 min(clip_x0(clip), at.y + px(4));
        const ImVec2 max(std::max(min.x + px(3), clip_x1(clip)), at.y + row - px(5));
        if (record_boxes_ && DeathClip(clip)) {
          boxes_["death-clip:" + std::to_string(item.id) + ":" + std::to_string(i)] =
              Rect{min.x, min.y, max.x - min.x, max.y - min.y};
        }
        const ImU32 tape = Tape(item.tape);
        // A scene that eases (core/scene_ease.h): its way in a ramp up to the bar, its way out a ramp down after it.
        if ((clip.ease_in || clip.ease_out) && IsScenePath(clip.label) && host_->EasesScenes()) {
          const SceneEaseSeconds ways = host_->SceneEase(clip.label);
          const EaseSpan span = EaseFrames(item.clips, i, ways.in, ways.out, 1.0f, std::max(1, doc_->film().fps), shot.length);
          const ImU32 ramp = Blend(Hex(0x1C1C1C), tape, lit ? 0.40f : 0.28f);
          const ImU32 edge = Blend(Hex(0x3A3A3A), tape, 0.55f);
          if (span.before > 0) {
            const float x0 = frame_x(clip.start - span.before);
            rows->AddTriangleFilled(ImVec2(x0, max.y), ImVec2(min.x, min.y), ImVec2(min.x, max.y), ramp);
            rows->AddLine(ImVec2(x0, max.y), ImVec2(min.x, min.y), edge, Pixel());
            if (record_boxes_) boxes_["ease-in:" + std::to_string(item.id) + ":" + std::to_string(i)] = Rect{x0, min.y, min.x - x0, max.y - min.y};
          }
          if (span.after > 0) {
            const float x1 = frame_x(clip.start + clip.length + span.after);
            rows->AddTriangleFilled(ImVec2(max.x, min.y), ImVec2(x1, max.y), ImVec2(max.x, max.y), ramp);
            rows->AddLine(ImVec2(max.x, min.y), ImVec2(x1, max.y), edge, Pixel());
            if (record_boxes_) boxes_["ease-out:" + std::to_string(item.id) + ":" + std::to_string(i)] = Rect{max.x, min.y, x1 - max.x, max.y - min.y};
          }
        }
        SoftShadow(rows, min, max, px(4), px(2.5f), 66);
        FillV(rows, min, max, Blend(Hex(0x262626), tape, lit ? 0.62f : 0.46f), Blend(Hex(0x1C1C1C), tape, lit ? 0.46f : 0.32f), px(4));
        rows->AddRect(min, max, picked ? color::Accent() : Hex(0x080808), px(4), 0, picked ? std::max(1.0f, px(1.5f)) : Pixel());
        HLine(rows, min.x + px(3), max.x - px(3), min.y + Pixel(), Hex(0xFFFFFF, 34));
        // The grip at its end, where it is made longer or shorter.
        if (max.x - min.x >= px(12)) {
          VLine(rows, max.x - px(4), min.y + px(5), max.y - px(5), Hex(0xFFFFFF, lit ? 120u : 60u));
        }
        if (max.x - min.x > px(26)) {
          // Its cue, and how it is performed when not as the game plays it ("0.5x, reversed").
          const std::string timing = ClipTimingText(clip);
          const std::string shown_text = timing.empty() ? TitleOf(clip.label) : TitleOf(clip.label) + "  " + timing;
          const ImVec4 text_clip(min.x + px(2), min.y, max.x - px(7), max.y);
          rows->AddText(fonts_.caption, fonts_.caption->FontSize,
                        ImVec2(min.x + px(7), std::round((min.y + max.y - fonts_.caption->FontSize) * 0.5f)),
                        lit ? color::kText : Hex(0xDADADA), shown_text.c_str(), shown_text.c_str() + shown_text.size(), 0.0f, &text_clip);
        }
      }
      rows->PopClipRect();
      if (!death_row && gait && open) GaitKeyRow(rows, item, area.x, header, area.w, row, lane_x, lane_w, length);
    };
    actor_row(false);
    UnderneathRow(rows, item.id, area.x, header, area.w, row, lane_x, lane_w, length);
    if (has_death && open) actor_row(true);
    if (open && !item.faces.empty()) FaceKeyRow(rows, item.id, area.x, header, area.w, row, lane_x, lane_w, length);
    if (open && !item.pose.empty()) PoseKeyRow(rows, item.id, area.x, header, area.w, row, lane_x, lane_w, length);
  }
  // The vehicles' lanes, after the actors' (drive_tool.cpp): a bar for each drive, dragged to move it, its
  // end dragged for how fast it goes. A click on the name shows the vehicle on its page.
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Vehicle) continue;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool row_busy = (drive_bar_item_ == item.id) || (cue_drag_item_ == item.id);
    if (!row_busy && (at.y + row < vis_y0 || at.y > vis_y1)) {
      ImGui::Dummy(ImVec2(area.w, row));
      continue;
    }
    const bool current = page_ == Page::Vehicle && panels_.right && ShownVehicle() == item.id;
    ImGui::PushID(item.id);
    if (ImGui::InvisibleButton("##head", ImVec2(header, row))) {
      if (over_eye(at)) toggle_eye(item);
      else {
        vehicle_ = item.id;
        vehicle_focus_ = true;
        walk_focus_ = false;
        drive_focus_ = false;
        page_ = Page::Vehicle;
        panels_.right = true;
      }
    }
    const bool head_hovered = ImGui::IsItemHovered();
    if (record_boxes_) NoteBox("track:" + std::to_string(item.id));
    ImGui::SameLine(0, 0);
    ImGui::InvisibleButton("##lane", ImVec2(area.w - header, row));
    const bool lane_hovered = ImGui::IsItemHovered();
    const bool activated = ImGui::IsItemActivated();
    const bool active = ImGui::IsItemActive();
    const bool deactivated = ImGui::IsItemDeactivated();
    ImGui::PopID();
    // An explosion's burst sits over the bars and has the drag first.
    const bool on_cue = CueMarkInput(item, lane_x, lane_w, length, lane_hovered, activated, active, deactivated);
    const bool on_bar = !on_cue && DriveBarInput(item, lane_x, lane_w, length, lane_hovered, activated, active, deactivated);
    if (activated && !on_bar && !on_cue) {
      // An empty place of the lane clears the picked drive without moving the playhead (only the top ruler moves it).
      if (drive_item_ == item.id) {
        drive_index_ = -1;
        drive_point_ = -1;
        drive_focus_ = false;
      }
    }
    if (head_hovered && !over_eye(at)) Tooltip(item.name + ": click to show it on its page", {});

    // The name plate, on the panel.
    draw_track_plate(at, current, head_hovered || lane_hovered);
    TapeStrip(rows, ImVec2(at.x + px(14), at.y + px(8)), ImVec2(at.x + px(19), at.y + row - px(8)), Tape(item.tape), px(1.5f));
    DrawIcon(rows, VehicleIcon(item.kit), ImVec2(at.x + px(34), at.y + row * 0.5f), px(15),
             current ? color::kText : color::kTextDim);
    DrawTextFit(rows, fonts_.body, ImVec2(at.x + px(50), at.y + std::round((row - fonts_.body->FontSize) * 0.5f)),
                header - px(84), item.hidden ? color::kTextFaint : current ? color::kText : Hex(0xC8C8C8), item.name);
    draw_eye(item, at, head_hovered);

    // The lane, in the well.
    const ImVec2 lane_min(area.x + header + Pixel(), at.y);
    const ImVec2 lane_max(area.right(), at.y + row);
    if (current) {
      rows->AddRectFilled(lane_min, lane_max, Hex(0x1D1D1D));
    } else if (head_hovered || lane_hovered) {
      rows->AddRectFilled(lane_min, lane_max, Hex(0x181818));
    }
    HLine(rows, lane_min.x, lane_max.x, at.y + row - Pixel(), Hex(0x0B0B0B));
    if (item.drives.empty() && item.cues.empty() && (current || lane_hovered) && host_->CanDrive() && host_->CanDriveKind(item.kit)) {
      const bool fixed = DriveTimingOf(item.kit).mover == VehicleMover::Fixed;
      rows->AddText(fonts_.caption, fonts_.caption->FontSize,
                    ImVec2(lanes.x + px(16), at.y + std::round((row - fonts_.caption->FontSize) * 0.5f)), color::kTextFaint,
                    fixed ? "A gun stays where it is put" : "No drive yet: Draw a drive on its page, then click the ground");
    }
    rows->PushClipRect(lane_min, lane_max, true);
    DrawDriveBars(rows, item, at.y, row, lane_x, lane_w, length, lane_hovered);
    DrawCueMarks(rows, item, at.y, row, lane_x, lane_w, length, lane_hovered);
    rows->PopClipRect();
    if (!item.transform_keys.empty()) {
      TransformKeyRow(rows, item, area.x, header, area.w, row, lane_x, lane_w, length);
    }
  }
  // Keyframed props appear on the timeline so their X/Y/Z + rotation keys can be scrubbed, dragged, and removed.
  {
    std::vector<int> keyed_props;
    for (const Item& item : shot.items) {
      if (item.kind == ItemKind::Prop && !item.transform_keys.empty()) keyed_props.push_back(item.id);
    }
    for (const int prop_id : keyed_props) {
      for (const Item& item : doc_->shot().items) {
        if (item.id == prop_id) {
          TransformKeyRow(rows, item, area.x, header, area.w, row, lane_x, lane_w, length);
          break;
        }
      }
    }
  }
  {
    // By their ids with index hints: a row of a light's keys may change the film the tracks are drawn from.
    std::vector<std::pair<int, size_t>> lights;
    for (size_t idx = 0; idx < shot.items.size(); ++idx) {
      if (shot.items[idx].kind == ItemKind::Light) lights.emplace_back(shot.items[idx].id, idx);
    }
    const auto find_light = [&](int id, size_t hint) -> const Item* {
      const auto& items = doc_->shot().items;
      if (hint < items.size() && items[hint].id == id) return &items[hint];
      for (const Item& item : items) {
        if (item.id == id) return &item;
      }
      return nullptr;
    };
    for (const auto& [id, hint] : lights) {
      if (const Item* item = find_light(id, hint)) keyed_track(*item);
      if (const Item* item = find_light(id, hint)) {
        LightKeyRows(rows, *item, area.x, header, area.w, row, lane_x, lane_w, length);
      }
    }
  }
  if (dropped_clip >= 0) {
    const AnimInfo& clip = anims_.shown[static_cast<size_t>(dropped_clip)];
    StageCue cue;
    cue.name = clip.name;
    cue.seconds = clip.sixtieths > 0 ? static_cast<float>(clip.sixtieths) / 60.0f : 0.0f;
    cue.loops = ClipLoops(clip.name);
    AddClip(dropped_on, cue, dropped_at);
  }

  // Playhead through the rows.
  const float head_x = time_x(doc_->time());
  const ImVec2 clip_min = ImGui::GetWindowPos();
  const float head_w = std::max(1.0f, std::round(s_));
  rows->PushClipRect(ImVec2(area.x + header, clip_min.y), ImVec2(area.right(), clip_min.y + rows_height), true);
  // The edge a dragged clip, walk, drive or explosion has snapped to, as a thin guide through every row.
  if (snap_line_ >= 0 && (clip_drag_ != 0 || walk_bar_item_ != 0 || drive_bar_item_ != 0 || cue_drag_item_ != 0 ||
                          world_blast_drag_index_ >= 0 || world_effect_drag_id_ > 0)) {
    const float guide_x = frame_x(snap_line_);
    rows->AddLine(ImVec2(guide_x, clip_min.y), ImVec2(guide_x, clip_min.y + rows_height), WithAlpha(color::Accent(), 170),
                  std::max(1.0f, Pixel()));
  }
  if (workspace_guide_a >= 0) {
    const float gx = frame_x(workspace_guide_a);
    rows->AddLine(ImVec2(gx, clip_min.y), ImVec2(gx, clip_min.y + rows_height), WithAlpha(color::Accent(), 190),
                  std::max(1.0f, Pixel()));
  }
  if (workspace_guide_b >= 0) {
    const float gx = frame_x(workspace_guide_b);
    rows->AddLine(ImVec2(gx, clip_min.y), ImVec2(gx, clip_min.y + rows_height), WithAlpha(color::Accent(), 190),
                  std::max(1.0f, Pixel()));
  }
  rows->AddRectFilled(ImVec2(head_x - head_w * 2.5f, clip_min.y), ImVec2(head_x + head_w * 2.5f, clip_min.y + rows_height),
                      WithAlpha(color::Accent(), 26));
  rows->AddLine(ImVec2(head_x, clip_min.y), ImVec2(head_x, clip_min.y + rows_height), color::Accent(), head_w);
  rows->PopClipRect();
  ImGui::EndChild();
  ImGui::PopStyleVar();

  DrawTimeBar(time_bar);
  draw_cap();
}

}  // namespace gta6d::ui
