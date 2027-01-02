#include "core/performance.h"
#include "ui/ui_parts.h"
#include "ui/director_ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "core/actor_copy.h"
#include "core/car_perch.h"
#include "core/cast.h"
#include "core/camera_track.h"
#include "core/command_palette.h"
#include "core/file_names.h"
#include "core/floor_guess.h"
#include "core/motion.h"
#include "core/record_path.h"
#include "core/timecode.h"
#include "core/vehicle_cue.h"
#include "core/trim.h"
#include "core/underneath.h"
#include "core/walk_plan.h"
#include "core/window_frame.h"
#include "imgui_internal.h"
#include "ui/key_codes.h"

namespace gta6d::ui {
namespace {

struct Aspect {
  float ratio;          // width over height; 0 for no gate
  const char* label;
};
// The aspect gates drawn over the picture, none first. The monitor always shows the whole
// frame at its own shape; a gate darkens what lies outside it and moves nothing.
const Aspect kAspects[] = {{0.0f, "Full frame"}, {16.0f / 9.0f, "16:9"}, {1.85f, "1.85:1"}, {2.39f, "2.39:1"}};
constexpr int kAspectCount = static_cast<int>(sizeof(kAspects) / sizeof(kAspects[0]));

ImVec2 Min(const Rect& r) { return ImVec2(r.x, r.y); }
ImVec2 Max(const Rect& r) { return ImVec2(r.right(), r.bottom()); }

// Whether a chord was pressed in this frame: its key went down with exactly its modifiers held.
bool ChordPressed(const Chord& chord, bool repeat) {
  if (chord.key == 0) return false;
  const ImGuiIO& io = ImGui::GetIO();
  if (io.KeyCtrl != chord.ctrl || io.KeyShift != chord.shift || io.KeyAlt != chord.alt) return false;
  const int button = ImGuiMouseButtonOfVk(chord.key);
  if (button >= 0) return ImGui::IsMouseClicked(button, repeat);
  const ImGuiKey key = ImGuiKeyOfVk(chord.key);
  return key != ImGuiKey_None && ImGui::IsKeyPressed(key, repeat);
}

// The undo step a new actor is added and placed in while the pointer carries it.
constexpr char kPlaceGesture[] = "place-actor";

// How near a walk's dot a click picks it, of the picture's height (DirectorUi::WalkPointUnder, which
// WalkInput in walk_tool.cpp picks with too).
constexpr float kWalkPointReach = 0.014f;

// A heading in degrees, 0 up to 360, as an actor keeps its facing.
float DegreesOf(float radians) {
  float degrees = std::fmod(radians * 180.0f / 3.14159265f, 360.0f);
  if (degrees < 0) degrees += 360.0f;
  return degrees;
}

}  // namespace

DirectorUi::DirectorUi(Document* document, Host* host) : doc_(document), host_(host) {
  scenes_.disk = std::make_shared<ScenesOnDisk>([host] { host->FilmsSettle(); });
  BuildActions();
}

float DirectorUi::px(float units) const { return std::round(units * s_); }

std::string DirectorUi::FreeCamKey() const {
  const Chord key = settings_.keys.Get("free-camera");
  return key.key != 0 ? ChordText(key) : std::string("F2");
}

// --- actions ---------------------------------------------------------------------------------

void DirectorUi::BuildActions() {
  // An action's keys are the person's (Settings > Keys): ApplyKeys gives each action the keys of
  // the keymap's binding of the same id. `key` and `mods` (1 Ctrl, 2 Shift, 4 Alt) are its keys only if
  // the keymap has no such binding.
  const auto add = [this](const char* id, const char* title, const char* group, ImGuiKey key, int mods,
                          bool repeat, std::function<void()> run) {
    Action action;
    action.id = id;
    action.title = title;
    action.group = group;
    action.chords[0].key = VkOfImGuiKey(key);
    action.chords[0].ctrl = (mods & 1) != 0;
    action.chords[0].shift = (mods & 2) != 0;
    action.chords[0].alt = (mods & 4) != 0;
    action.repeat = repeat;
    action.run = std::move(run);
    actions_.push_back(std::move(action));
  };
  const auto step = [this](int frames) {
    StopPlayback();
    doc_->SetPlayhead(doc_->playhead() + frames);
  };

  // The button is the pause key (N): a playing film pauses where it is, a paused one goes on, a
  // stopped one plays from the playhead.
  add("play", "Play or pause", "Playback", ImGuiKey_Space, 0, false, [this] {
    if (!ExportInTheWay()) doc_->TogglePlay();
  });
  // The Tracks' FAF, Freeze at Frame: everything but the cameras holds at the playhead's
  // moment and the world's time stands, so a camera path plays through a still (Document::Freeze); the playhead then
  // goes to the start, paused.
  add("timeline-freeze", "Freeze at Frame (FAF): hold the film at the playhead, or let it run", "Playback", ImGuiKey_None, 0, false, [this] {
    if (doc_->frozen()) {
      doc_->LetGoOfFrame();
      Notify("Let go at " + FormatTimecode(doc_->playhead(), doc_->film().fps) + ", paused.");
      return;
    }
    doc_->FreezeAtFrame();
    Notify("Frozen at " + FormatTimecode(doc_->scene_frame(), doc_->film().fps) +
           ": the playhead is at the start, and the cameras play their paths over it.");
  });
  GraphActions([&add](const char* id, const char* title, const char* group, std::function<void()> run) {
    // No keys of their own: = and - are the flight's speed, over the editor too.
    add(id, title, group, ImGuiKey_None, 0, std::string(id).rfind("timeline-zoom", 0) == 0, std::move(run));
  });
  add("workspace-in", "Set workspace In at playhead", "Playback", ImGuiKey_I, 0, false,
      [this] { SetWorkspaceIn(doc_->playhead()); });
  add("workspace-out", "Set workspace Out at playhead", "Playback", ImGuiKey_O, 0, false,
      [this] { SetWorkspaceOut(doc_->playhead()); });
  add("workspace-clear", "Clear workspace loop range", "Playback", ImGuiKey_None, 0, false,
      [this] { ClearWorkspace(); });
  // Trimming the film (core/trim.h), with After Effects' keys for trimming a layer to the time: Alt+[ and Alt+].
  add("trim-start", "Trim film start to playhead", "Playback", ImGuiKey_LeftBracket, 4, false,
      [this] { TrimFilm(doc_->playhead(), doc_->shot().length - 1); });
  add("trim-end", "Trim film end to playhead", "Playback", ImGuiKey_RightBracket, 4, false,
      [this] { TrimFilm(0, doc_->playhead()); });
  add("trim-work-area", "Trim film to work area", "Playback", ImGuiKey_None, 0, false, [this] {
    if (settings_.video.range != ExportRange::Custom || settings_.video.out <= settings_.video.in) {
      Notify("Set the work area first: In at its first frame, Out at its last.", 2);
      return;
    }
    TrimFilm(settings_.video.in, settings_.video.out);
  });
  // In the game the director's keys (F3 here, N for freeze) are the free camera watcher's: the
  // overlay never gives them to the editor, so a key shown beside an action does one thing.
  add("cinematic", "Play cinematic", "Playback", ImGuiKey_F3, 0, false, [this] {
    if (const Item* camera = Camera(); camera && EmptyPhone(*camera) && !doc_->cinematic()) {
      if (!phone_take_.armed()) TogglePhoneTake();
      else Notify("Frame the phone and press Space to record.");
      return;
    }
    if (doc_->cinematic()) {
      StopPlayback();
    } else if (ExportInTheWay()) {
      return;
    } else if (!doc_->PlayCinematic()) {
      Notify("Place two keys or more on a camera, then play it as a cinematic.", 2);
    }
  });
  add("cine-here", "Play Cine from playhead", "Playback", ImGuiKey_Space, 2, false, [this] {
    if (ExportInTheWay()) return;
    if (!doc_->PlayCinematic(Document::Preview::FromHere))
      Notify("Place the playhead before the camera's last key.");
  });
  add("cine-segment", "Preview selected keys or current segment", "Playback", ImGuiKey_Space, 1, false, [this] {
    if (ExportInTheWay()) return;
    const Item* cam = CinematicCamera(doc_->shot(), doc_->selected_id());
    if (!cam || !doc_->PlayCinematic(Document::Preview::Segment, KeysToEase(*cam)))
      Notify("Choose a camera with at least two keys.");
  });
  add("camera-view", "Look through the film's camera, or fly your own", "Camera", ImGuiKey_V, 0, false, [this] {
    doc_->SetLookingThrough(!doc_->looking_through());
    through_for_player_view_ = false;   // the person's own choice from now on
    Notify(doc_->looking_through() ? "Looking through the film's camera." : "Your own camera: it stays where you put it.");
  });
  add("jump-to-scene", "Jump camera to scene", "Camera", ImGuiKey_None, 0, false, [this] { JumpToScene(true); });
  // The playback speed, as host_timescale.
  for (const SpeedChoice& choice : kSpeeds) {
    add(choice.action, choice.title, "Playback", ImGuiKey_None, 0, false, [this, choice] {
      doc_->SetSpeed(choice.speed);
      Notify(std::string("Playback at ") + choice.label + ": the camera, the actors and the world.");
    });
  }
  add("marker", "Add marker", "Timeline", ImGuiKey_M, 0, false, [this] {
    const int f = doc_->playhead();
    if (!doc_->shot().markers.count(f))
      doc_->EditShot("Add marker")->markers.emplace(f, "Marker " + std::to_string(f));
    Notify("Right-click the marker on the ruler to name it.");
  });
  add("remove-marker", "Remove marker here", "Timeline", ImGuiKey_M, 4, false, [this] {
    if (doc_->shot().markers.count(doc_->playhead()))
      doc_->EditShot("Remove marker")->markers.erase(doc_->playhead());
  });
  for (bool forward : {false, true}) {
    const ImGuiKey key = forward ? ImGuiKey_RightArrow : ImGuiKey_LeftArrow;
    add(forward ? "next-marker" : "prev-marker", forward ? "Next marker" : "Previous marker", "Timeline", key, 1, true,
        [this, forward] {
          const auto& marks = doc_->shot().markers;
          auto at = forward ? marks.upper_bound(doc_->playhead()) : marks.lower_bound(doc_->playhead());
          if (forward ? at == marks.end() : at == marks.begin()) return;
          if (!forward) --at;
          StopPlayback();
          doc_->SetPlayhead(at->first);
          Notify(at->second);
        });
    add(forward ? "next-second" : "prev-second", forward ? "Forward one second" : "Back one second", "Playback",
        key, 2, true, [this, step, forward] { step((forward ? 1 : -1) * doc_->film().fps); });
  }
  add("freeze-range", "Freeze scene from In to Out", "Timeline", ImGuiKey_None, 0, false, [this] {
    const auto& v = settings_.video;
    if (v.range != ExportRange::Custom || v.out <= v.in) { Notify("Set In and Out on the timeline first."); return; }
    doc_->EditShot("Freeze scene")->FreezeSpan(v.in, v.out);
    Notify("Camera keeps moving. Scene resumes at Out.");
  });
  add("remove-freeze", "Remove freeze here", "Timeline", ImGuiKey_None, 0, false, [this] {
    if (!doc_->shot().FrozenAt(doc_->time())) return;
    auto& holds = doc_->EditShot("Remove freeze")->freezes;
    holds.erase(std::prev(holds.upper_bound(doc_->playhead())));
  });
  add("bullet-time", "Bullet time at playhead", "Timeline", ImGuiKey_B, 2, false, [this] {
    const int fps = std::max(1, doc_->film().fps);
    const int f = doc_->playhead(), last = doc_->shot().length - 1;
    const int a = std::max(0, f - fps / 2), b = std::min(last, f + fps / 2);
    if (b <= a + 1) return;
    const auto& old = doc_->shot().speed_keys;
    if (std::any_of(old.begin(), old.end(), [=](const SpeedKey& k) { return k.frame >= a && k.frame <= b; })) {
      Notify("Choose a second without speed keys."); return;
    }
    const float left = SampleSpeedRamp(old, a), right = SampleSpeedRamp(old, b);
    auto& keys = doc_->EditShot("Bullet time")->speed_keys;
    // The dip's own two ends cut the curve there: outside them it runs on as it did.
    for (const int end : {a, b}) {
      if (BentAt(keys, end)) InsertSpeedKey(&keys, end);
    }
    for (SpeedKey& key : keys) {
      if (key.frame == a) key.bend.out_reach = key.bend.out_slope = 0;
      if (key.frame == b) key.bend.in_reach = key.bend.in_slope = 0;
    }
    if (a < f) SetSpeedKey(&keys, a, left);
    SetSpeedKey(&keys, f, .1f);
    if (b > f) SetSpeedKey(&keys, b, right);
    Notify("Speed dips to 10% at the playhead.");
  });
  add("step-back", "Step back one frame", "Playback", ImGuiKey_LeftArrow, 0, true, [step] { step(-1); });
  add("step-forward", "Step forward one frame", "Playback", ImGuiKey_RightArrow, 0, true, [step] { step(1); });
  add("to-start", "Go to the start", "Playback", ImGuiKey_Home, 0, false, [step] { step(-1000000); });
  add("to-end", "Go to the end", "Playback", ImGuiKey_End, 0, false, [step] { step(1000000); });
  add("prev-key", "Go to the previous key", "Playback", ImGuiKey_LeftBracket, 0, true, [this] {
    int frame = 0;
    if (doc_->PrevKey(&frame)) {
      StopPlayback();
      doc_->SetPlayhead(frame);
    } else {
      Notify("No key before the playhead.");
    }
  });
  add("next-key", "Go to the next key", "Playback", ImGuiKey_RightBracket, 0, true, [this] {
    int frame = 0;
    if (doc_->NextKey(&frame)) {
      StopPlayback();
      doc_->SetPlayhead(frame);
    } else {
      Notify("No key after the playhead.");
    }
  });

  add("key", "Key the camera at the playhead", "Camera", ImGuiKey_K, 0, false, [this] {
    if (KeyState() == 3) Notify("This view is already keyed. Del removes it.", 1);
    else KeyCamera();
  });
  // Delete: the performance picked on the timeline, the picked actors or the picked keys when the
  // last click picked one of them, else the camera's key at the playhead.
  add("unkey", "Remove the picked keys, performance or actors, or the key at the playhead", "Camera", ImGuiKey_Delete, 0,
      false, [this] {
    if (graph_open_ && graph_focus_ && !graph_picks_.empty()) {
      RemoveGraphPicks();      // graph_ui.cpp: the picked keys of the curve
    } else if (overlays_.focus && ShownOverlay()) {
      RemoveShownOverlay();   // overlays_ui.cpp
    } else if (gait_key_focus_ && gait_key_item_ != 0) {
      RemovePickedGaitKey();   // walk_tool.cpp: the picked gait key of a walk
    } else if (cue_focus_ && cue_item_ != 0 && cue_index_ >= 0) {
      RemovePickedCue();       // vehicle_cue_ui.cpp: the picked explosion marker
    } else if (world_cue_focus_ && (world_effect_selected_ > 0 || world_blast_picked_ >= 0)) {
      RemovePickedWorldCue();  // world_cue_ui.cpp: the picked world effect, explosion, or lightning cue
    } else if (walk_focus_ && walk_item_ != 0) {
      RemovePickedWalk();   // walk_tool.cpp: the picked point, else the picked walk
    } else if (drive_focus_ && drive_item_ != 0) {
      RemovePickedDrive();   // drive_tool.cpp: the picked point, else the picked drive
    } else if (props_.focus && ShownProp() != 0) {
      RemoveProp(ShownProp());   // props_ui.cpp
    } else if (vehicle_focus_ && ShownVehicle() != 0) {
      RemoveVehicle(ShownVehicle());   // vehicles_ui.cpp
    } else if (clip_focus_ && clip_item_ != 0) {
      RemovePickedClip();
    } else if (actor_focus_ && !picks_.empty()) {
      RemovePickedActors();
    } else if (key_focus_ && !key_picks_.frames.empty()) {
      RemovePickedKeys();
    } else {
      RemoveKeyAtPlayhead();
    }
  });
  add("add-camera", "Add a camera", "Camera", ImGuiKey_None, 0, false, [this] {
    int count = 0;
    for (const Item& item : doc_->shot().items) count += item.kind == ItemKind::Camera ? 1 : 0;
    doc_->AddItem(ItemKind::Camera, "Camera " + std::to_string(count + 1));
    page_ = Page::Camera;
  });
  add("remove-camera", "Remove this camera", "Camera", ImGuiKey_None, 0, false, [this] {
    if (const Item* camera = Camera()) RemoveCamera(camera->id);
  });
  // Record mode. In the game F6 is the watcher's, and it ends the take too. What comes back is the
  // host's: in GTA the person plays as the game shows them, and the recording is one bar as long as it
  // was, with the film as long, so the words name no camera and no person's view.
  // It asks first whether the editor hides or stays on screen while the person plays, unless Settings remembers the
  // answer (record_question.cpp).
  add("record", "Record yourself playing", "Camera", ImGuiKey_F6, 0, false, [this] { AskToRecord(0); });
  // Record's question, by command as by its buttons; nothing unless it is up.
  add("record-hide-director", "Record: hide the director while you play", "Camera", ImGuiKey_None, 0, false,
      [this] { AnswerRecordQuestion(false); });
  add("record-show-director", "Record: show the director while you play", "Camera", ImGuiKey_None, 0, false,
      [this] { AnswerRecordQuestion(true); });
  add("record-remember", "Record: always remember this option", "Camera", ImGuiKey_None, 0, false,
      [this] { if (record_question_.open) record_question_.remember = !record_question_.remember; });
  // The take that came back: kept, or thrown away.
  add("take-keep", "Keep the take just recorded", "Camera", ImGuiKey_None, 0, false, [this] { AnswerTake(true); });
  add("take-discard", "Discard the take just recorded", "Camera", ImGuiKey_None, 0, false, [this] { AnswerTake(false); });
  add("add-actor", "Add an actor: select your actor, then click the ground to place it", "Actor", ImGuiKey_None, 0,
      false, [this] { AddActor(); });
  // The catalog's own, for when it is up: by command, as its keys do.
  add("catalog-next", "Catalog: the next character", "Actor", ImGuiKey_None, 0, false,
      [this] { if (catalog_open_) ChooseInCatalog(catalog_index_ + 1); });
  add("catalog-previous", "Catalog: the previous character", "Actor", ImGuiKey_None, 0, false,
      [this] { if (catalog_open_) ChooseInCatalog(catalog_index_ - 1); });
  add("catalog-select", "Catalog: select this character", "Actor", ImGuiKey_None, 0, false,
      [this] { if (catalog_open_) SelectFromCatalog(); });
  add("catalog-back", "Catalog: back", "Actor", ImGuiKey_None, 0, false, [this] { if (catalog_open_) CloseCatalog(); });
  add("catalog-star", "Catalog: star this character, or take its star away", "Actor", ImGuiKey_None, 0, false,
      [this] { if (catalog_open_) ToggleCastStar(catalog_index_); });
  // Go to a place (World page), by command as by its window.
  add("places-open", "Go to a place", "World", ImGuiKey_None, 0, false, [this] {
    if (places_open_) {
      ClosePlaces();
    } else {
      OpenPlaces();
    }
  });
  add("places-go", "Go to a place: go to the one chosen", "World", ImGuiKey_None, 0, false,
      [this] { if (places_open_) GoToChosenPlace(); });
  add("places-star", "Go to a place: star the one chosen, or take its star away", "World", ImGuiKey_None, 0, false,
      [this] { if (places_open_) TogglePlaceStar(places_index_); });
  add("places-back", "Go to a place: back", "World", ImGuiKey_None, 0, false, [this] { ClosePlaces(); });
  add("hold-mission", "Hold the mission, or stop holding it", "World", ImGuiKey_None, 0, false, [this] { ToggleMissionHold(); });
  add("add-actor-here", "Add an actor in the middle of the picture", "Actor", ImGuiKey_None, 0, false,
      [this] { AddActorHere(0); });
  add("take-actor", "Add the level's person in the middle of the picture as an actor", "Actor", ImGuiKey_None, 0,
      false, [this] { TakeActorFromLevel(); });
  // The actor the Actor page shows (the chosen one, else the first), as Remove this camera.
  add("remove-actor", "Remove this actor", "Actor", ImGuiKey_None, 0, false, [this] {
    const int shown = ShownActor();
    if (shown == 0) {
      Notify("There is no actor to remove.");
      return;
    }
    if (following_) EndFollowing(true);
    RemoveActor(shown);
  });
  add("record-take", "Record a path for this actor: play it yourself", "Actor", ImGuiKey_None, 0, false,
      [this] {
        const int shown = ShownActor();
        if (shown == 0) {
          Notify("Add an actor first: the path is an actor's.");
          return;
        }
        StartActorTake(shown);
      });
  add("rotate-actors", "Move or turn the picked actors in the picture", "Actor", ImGuiKey_R, 0, false,
      [this] { ToggleTurning(); });
  // walk_tool.cpp: the actor the Actor page shows walks where the ground is clicked.
  add("draw-walk", "Draw a walk for the actor: click the ground for each point", "Actor", ImGuiKey_None, 0, false, [this] {
    if (walk_actor_ != 0) {
      EndWalkTool();
    } else {
      StartWalkTool(actor_);
    }
  });
  add("fit-seat", "Fit the actor to the seat: onto what is under the hips, or against the wall", "Actor", ImGuiKey_None, 0, false,
      [this] { FitShownActor(); });
  add("toggle-walk-gait", "Walk, run or crouch: the walk being drawn, and the next one", "Actor", ImGuiKey_None, 0, false,
      [this] {
        walk_gait_ = NextGait(walk_gait_);
        if (walk_gait_ == Gait::Crouch && !host_->CanCrouchWalk()) walk_gait_ = NextGait(walk_gait_);
      });
  // actor_menu.cpp: copies of actors and of what they do.
  add("duplicate-actor", "Duplicate the picked actor: the copy stands beside the original", "Actor", ImGuiKey_D, 1, false, [this] {
    if (overlays_.focus && ShownOverlay()) {
      DuplicateOverlay();   // overlays_ui.cpp: the last click took an overlay
    } else if (props_.focus && ShownProp() != 0) {
      DuplicateProp();   // props_ui.cpp: the last click took a prop
    } else {
      DuplicateActors();
    }
  });
  add("copy-performances", "Copy the picked performances, or the picked actor", "Actor", ImGuiKey_C, 1, false, [this] { CopyPicked(); });
  add("paste-performances", "Paste the performances on the picked actor, or the copied actor", "Actor", ImGuiKey_V, 1, false,
      [this] { PasteCopied(); });
  add("copy-actor", "Copy the picked actor", "Actor", ImGuiKey_None, 0, false, [this] { CopyActors(); });
  add("paste-actor", "Paste the copied actor in the middle of the picture", "Actor", ImGuiKey_None, 0, false, [this] { PasteActors(); });
  add("shift-actor-time", "Move the actor's performances and walks in time", "Actor", ImGuiKey_None, 0, false, [this] {
    const int shown = picks_.size() == 1 ? *picks_.begin() : ShownActor();
    if (shown == 0) {
      Notify("Add an actor first: what the actor does is moved in time.");
      return;
    }
    OpenActorTime(shown);
  });
  add("keep-pose", "Keep the picked performance's moment at the playhead as a pose", "Actor", ImGuiKey_None, 0, false,
      [this] { OpenKeepPose(); });
  add("actor-menu", "Open the actor's menu", "Actor", ImGuiKey_None, 0, false, [this] {
    const int shown = picks_.size() == 1 ? *picks_.begin() : ShownActor();
    if (shown == 0) {
      Notify("Add an actor first.");
      return;
    }
    OpenActorMenu(shown, ImVec2(monitor_.x + monitor_.w * 0.5f, monitor_.y + monitor_.h * 0.5f));
  });
  // wardrobe_ui.cpp: the store where a C Actor is dressed, by command as by its buttons. Each is for the actor the
  // store is open for, else the picked or shown one.
  add("wardrobe-open", "Dress the C Actor in the store", "Actor", ImGuiKey_None, 0, false, [this] {
    const int shown = wardrobe_open_ ? wardrobe_item_ : picks_.size() == 1 ? *picks_.begin() : ShownActor();
    if (shown == 0) {
      Notify("Add a C Actor first: + and C Actor, then click the ground.", 2);
      return;
    }
    OpenWardrobe(shown);
  });
  add("wardrobe-close", "Close the store", "Actor", ImGuiKey_None, 0, false, [this] { CloseWardrobe(); });
  add("frame-body", "Store: show the whole of the C Actor", "Actor", ImGuiKey_None, 0, false,
      [this] { FrameWardrobe(WardrobeActor(), DressView::Body, false); });
  add("frame-head", "Store: show the C Actor's head", "Actor", ImGuiKey_None, 0, false,
      [this] { FrameWardrobe(WardrobeActor(), DressView::Head, false); });
  add("frame-top", "Store: show the C Actor's top", "Actor", ImGuiKey_None, 0, false,
      [this] { FrameWardrobe(WardrobeActor(), DressView::Top, false); });
  add("frame-legs", "Store: show the C Actor's legs", "Actor", ImGuiKey_None, 0, false,
      [this] { FrameWardrobe(WardrobeActor(), DressView::Legs, false); });
  add("frame-feet", "Store: show the C Actor's feet", "Actor", ImGuiKey_None, 0, false,
      [this] { FrameWardrobe(WardrobeActor(), DressView::Feet, false); });
  add("store-go", "Take the C Actor to the store", "Actor", ImGuiKey_None, 0, false,
      [this] { StoreTrip(WardrobeActor(), true); });
  add("store-back", "Bring the C Actor back from the store to its mark", "Actor", ImGuiKey_None, 0, false,
      [this] { StoreTrip(WardrobeActor(), false); });
  add("wardrobe-like-lead", "Store: dress the C Actor like the character you play", "Actor", ImGuiKey_None, 0, false,
      [this] { DressLikeTheLead(WardrobeActor()); });

  // N plays and pauses the timeline, never the world. In the game the key is the watcher's (plugin/director.h
  // TogglePlay).
  add("pause", "Play or pause the timeline", "Playback", ImGuiKey_N, 0, false, [this] {
    if (!ExportInTheWay()) doc_->TogglePlay();
  });
  // The world's clock alone, as the World page's switch: no key until the person gives it one. A film
  // plays on through a frozen world, its actors posed by the director.
  add("freeze", "Freeze or unfreeze the world", "World", ImGuiKey_None, 0, false, [this] {
    if (!host_->Has(Knob::WorldFrozen)) {
      Notify("The world's clock is out of reach here.", 2);
      return;
    }
    host_->Set(Knob::WorldFrozen, host_->Get(Knob::WorldFrozen) > 0.5f ? 0.0f : 1.0f);
  });

  add("undo", "Undo", "Edit", ImGuiKey_Z, 1, true, [this] {
    TrackPlayheadUndo();
    if (!ui_undo_.empty() && ui_undo_.back().playhead) {
      const UiUndoStep step = ui_undo_.back();
      ui_undo_.pop_back();
      ui_redo_.push_back(step);
      ui_undo_applying_ = true;
      StopPlayback();
      doc_->SetPlayhead(step.before);
      ui_undo_playhead_ = doc_->playhead();
      ui_undo_applying_ = false;
      Notify("Undone: Move playhead (" + FormatTimecode(doc_->playhead(), std::max(1, doc_->film().fps)) + ")");
      return;
    }
    const std::string label = doc_->UndoLabel();
    ui_undo_applying_ = true;
    const bool ok = doc_->Undo();
    ui_undo_applying_ = false;
    if (ok) {
      if (!ui_undo_.empty() && !ui_undo_.back().playhead) {
        ui_redo_.push_back(ui_undo_.back());
        ui_undo_.pop_back();
      }
      ui_undo_rev_ = doc_->revision();
      ui_undo_playhead_ = doc_->playhead();
      Notify("Undone: " + label);
    } else {
      Notify("Nothing to undo.");
    }
  });
  add("redo", "Redo", "Edit", ImGuiKey_Y, 1, true, [this] {
    TrackPlayheadUndo();
    if (!ui_redo_.empty() && ui_redo_.back().playhead) {
      const UiUndoStep step = ui_redo_.back();
      ui_redo_.pop_back();
      ui_undo_.push_back(step);
      ui_undo_applying_ = true;
      StopPlayback();
      doc_->SetPlayhead(step.after);
      ui_undo_playhead_ = doc_->playhead();
      ui_undo_applying_ = false;
      Notify("Redone: Move playhead (" + FormatTimecode(doc_->playhead(), std::max(1, doc_->film().fps)) + ")");
      return;
    }
    const std::string label = doc_->RedoLabel();
    ui_undo_applying_ = true;
    const bool ok = doc_->Redo();
    ui_undo_applying_ = false;
    if (ok) {
      if (!ui_redo_.empty() && !ui_redo_.back().playhead) {
        ui_undo_.push_back(ui_redo_.back());
        ui_redo_.pop_back();
      }
      ui_undo_rev_ = doc_->revision();
      ui_undo_playhead_ = doc_->playhead();
      Notify("Redone: " + label);
    } else {
      Notify("Nothing to redo.");
    }
  });

  add("page-camera", "Show the camera page", "View", ImGuiKey_None, 0, false, [this] {
    page_ = Page::Camera;
    panels_.right = true;
  });
  add("page-look", "Show the look page", "View", ImGuiKey_None, 0, false, [this] {
    page_ = Page::Look;
    overlays_.shown = 0;
    panels_.right = true;
  });
  add("page-world", "Show the world page", "View", ImGuiKey_None, 0, false, [this] {
    page_ = Page::World;
    panels_.right = true;
  });
  add("page-actor", "Show the actor page", "View", ImGuiKey_None, 0, false, [this] {
    page_ = Page::Actor;
    panels_.right = true;
  });
  add("page-light", "Show the light page", "View", ImGuiKey_None, 0, false, [this] {
    page_ = Page::Light;
    panels_.right = true;
  });
  add("page-vehicle", "Show the vehicle page", "View", ImGuiKey_None, 0, false, [this] {
    page_ = Page::Vehicle;
    panels_.right = true;
  });
  add("hide-hud", "Hide or show the game's HUD: map, messages, ammo, subtitles", "View", ImGuiKey_None, 0, false, [this] {
    if (!host_->CanHideHud() && !host_->HudHidden()) {
      Notify("The game's HUD cannot be told from its picture here, so it stays.", 2);
      return;
    }
    host_->HideHud(!host_->HudHidden());
    Notify(host_->HudHidden() ? "The game's HUD is hidden while the editor is open." : "The game's HUD is shown.");
  });
  // overlays_ui.cpp: what is laid over the picture.
  add("add-overlay", "Add an overlay: a film burn, a light leak, dust, a glitch...", "Look", ImGuiKey_None, 0, false, [this] {
    page_ = Page::Look;
    panels_.right = true;
    overlays_.shown = 0;
    overlays_.ask_add = true;
    look_filter_[0] = 0;
  });
  add("split-overlay", "Split the picked overlay at the playhead", "Look", ImGuiKey_None, 0, false, [this] { SplitShownOverlay(); });
  add("shuffle-overlay", "Shuffle the picked overlay: the same look, drawn anew", "Look", ImGuiKey_None, 0, false, [this] {
    if (ShownOverlay()) ShuffleOverlay();
    else Notify("Pick an overlay on the timeline first.");
  });
  // props_ui.cpp: the scene's props.
  add("page-prop", "Show the prop page", "View", ImGuiKey_None, 0, false, [this] {
    page_ = Page::Prop;
    panels_.right = true;
  });
  add("add-prop", "Add a prop: any object of the game", "Prop", ImGuiKey_None, 0, false, [this] {
    if (props_.picker_open) {
      ClosePropPicker();
    } else {
      OpenPropPicker();
    }
  });
  add("put-prop-down", "Put the prop carried down where it is", "Prop", ImGuiKey_None, 0, false, [this] { EndPlacingProp(true); });
  add("duplicate-prop", "Duplicate this prop: the copy stands beside it", "Prop", ImGuiKey_None, 0, false, [this] { DuplicateProp(); });
  add("copy-prop", "Copy this prop", "Prop", ImGuiKey_None, 0, false, [this] { CopyProp(); });
  add("paste-prop", "Paste the copied prop in the middle of the picture", "Prop", ImGuiKey_None, 0, false, [this] { PasteProp(); });
  add("prop-on-ground", "Stand this prop on what is under it", "Prop", ImGuiKey_None, 0, false, [this] { PutPropOnTheGround(ShownProp()); });
  add("remove-prop", "Remove this prop", "Prop", ImGuiKey_None, 0, false, [this] {
    if (ShownProp() == 0) {
      Notify("No prop to remove.");
      return;
    }
    RemoveProp(ShownProp());
  });
  // vehicles_ui.cpp: the film's vehicles.
  add("add-vehicle", "Add a vehicle: cars, bikes, helicopters, boats...", "Vehicle", ImGuiKey_None, 0, false, [this] {
    if (vehicle_picker_open_) {
      CloseVehiclePicker();
    } else {
      OpenVehiclePicker();
    }
  });
  add("place-vehicle", "Place the vehicle chosen in the picker", "Vehicle", ImGuiKey_None, 0, false, [this] {
    if (!vehicle_picker_open_) OpenVehiclePicker();
    if (!vehicle_picker_open_) return;
    const std::vector<VehicleModel> models = PickerModels();
    if (vehicle_model_ < 0 || vehicle_model_ >= static_cast<int>(models.size())) return;
    const VehicleModel& model = models[static_cast<size_t>(vehicle_model_)];
    if (vehicle_version_ < 0 || vehicle_version_ >= static_cast<int>(model.versions.size())) return;
    const VehicleKind kind = model.versions[static_cast<size_t>(vehicle_version_)];
    CloseVehiclePicker();
    PlaceVehicle(kind);
  });
  add("put-vehicle-down", "Put the vehicle carried down where it is", "Vehicle", ImGuiKey_None, 0, false,
      [this] { EndPlacingVehicle(true); });
  add("remove-vehicle", "Remove this vehicle", "Vehicle", ImGuiKey_None, 0, false, [this] {
    const int shown = ShownVehicle();
    if (shown == 0) {
      Notify("No vehicle to remove.");
      return;
    }
    RemoveVehicle(shown);
  });
  // drive_tool.cpp: the vehicle the Vehicle page shows drives (or flies) where the ground is clicked.
  add("draw-drive", "Draw a drive for the vehicle: click the ground for each point", "Vehicle", ImGuiKey_None, 0, false,
      [this] {
        if (drive_vehicle_ != 0) {
          EndDriveTool(true);
        } else {
          StartDriveTool(ShownVehicle());
        }
      });
  add("remove-drive", "Remove the picked drive of the vehicle", "Vehicle", ImGuiKey_None, 0, false, [this] {
    if (!PickedDrive(nullptr, nullptr)) {
      Notify("No drive is picked: click one in the picture or on the timeline.");
      return;
    }
    drive_point_ = -1;
    RemovePickedDrive();
  });
  // lights_ui.cpp: the film's lights.
  add("add-light", "Add a light in front of the camera",
      "Light", ImGuiKey_None, 0, false, [this] {
    StartPickingLight();
  });
  LightActions([&add](const char* id, const char* title, const char* group, std::function<void()> run) {
    add(id, title, group, ImGuiKey_None, 0, false, std::move(run));   // light_flight_ui.cpp
  });
  add("light-on", "Key the light on at the playhead", "Light", ImGuiKey_None, 0, false, [this] { KeyShownLight(true); });
  add("light-off", "Key the light off at the playhead", "Light", ImGuiKey_None, 0, false, [this] { KeyShownLight(false); });
  add("remove-light", "Remove or delete this light", "Light", ImGuiKey_None, 0, false, [this] {
    const int shown = ShownLight();
    if (shown == 0) {
      Notify("There is no light to remove.");
      return;
    }
    RemoveLight(shown);
  });
  add("show-focus", "Show focus: tint what is out of focus, or stop", "Look", ImGuiKey_None, 0, false, [this] {
    if (!host_->CanShowFocus()) return;
    if (const std::string none = host_->NoFocus(); !none.empty() && !host_->FocusShown()) {
      Notify(none, 0);
      return;
    }
    host_->ShowFocus(!host_->FocusShown());
    if (host_->FocusShown() && !OffersFocusView()) Notify("Depth of field is off: turn it on to see its focus.", 0);
  });
  add("look-game", "Look: the game's own", "Look", ImGuiKey_None, 0, false, [this] { ApplyPreset(LookPreset::Game); });
  add("look-natural", "Look: natural", "Look", ImGuiKey_None, 0, false, [this] { ApplyPreset(LookPreset::Natural); });
  add("look-film", "Look: film", "Look", ImGuiKey_None, 0, false, [this] { ApplyPreset(LookPreset::Film); });
  add("animations", "Open or close the animation browser", "Actor", ImGuiKey_None, 0, false, [this] {
    browser_open_ = !browser_open_;
    if (!browser_open_) return;
    browser_focus_ = true;
    anims_at_ = -1;   // every clip, asked for in the browser's first frame
  });
  // The effects whose settings have a window of their own.
  struct EffectWindow {
    const char* id;
    const char* title;
    Knob knob;
  };
  static const EffectWindow kEffectWindows[] = {
      {"dof-settings", "Depth of field settings", Knob::LookDof},
      {"vignette-settings", "Vignette settings", Knob::LookVignette},
      {"grain-settings", "Film grain settings", Knob::LookGrain},
  };
  for (const EffectWindow& window : kEffectWindows) {
    const Knob knob = window.knob;
    add(window.id, window.title, "Look", ImGuiKey_None, 0, false, [this, knob] {
      if (HasSettings(knob)) ToggleSettings(knob, ImVec2(0, 0));
    });
  }
  add("toggle-left", "Show or hide the outliner", "View", ImGuiKey_1, 1, false,
      [this] { panels_.left = !panels_.left; });
  add("toggle-timeline", "Show or hide the timeline", "View", ImGuiKey_2, 1, false,
      [this] { panels_.timeline = !panels_.timeline; });
  add("toggle-right", "Show or hide the properties", "View", ImGuiKey_3, 1, false,
      [this] { panels_.right = !panels_.right; });
  add("picture-only", "Show only the picture", "View", ImGuiKey_H, 0, false, [this] { ShowOnlyPicture(!panels_.clean); });
  add("guides", "Show or hide framing guides", "View", ImGuiKey_G, 0, false, [this] { guides_ = !guides_; });
  add("scene-arrows", "Show or hide the scenes that fit around an actor", "View", ImGuiKey_None, 0, false, [this] {
    fit_arrows_ = !fit_arrows_;
    Notify(fit_arrows_ ? "A picked actor shows arrows to what the actor's scenes can use: a wall, a car, a ledge..."
                       : "No arrows around a picked actor.");
  });
  add("multi-view", "Multi-view (experimental)", "View", ImGuiKey_None, 0, false, [this] {
    multi_view_ = !multi_view_;
    focus_multi_ = multi_view_;
  });
  add("cycle-camera", "Switch camera", "View", ImGuiKey_None, 0, false, [this] {   // Tab never reaches the editor (overlay.cpp)
    if (doc_->cinematic() || in_->recording) return;
    const Item* active = Camera();
    const Item* next = nullptr;
    bool found = !active;
    for (const auto& item : doc_->shot().items) {
      if (item.kind != ItemKind::Camera || item.hidden || item.keys.empty()) continue;
      if (!next) next = &item;
      if (found) { next = &item; break; }
      found = &item == active;
    }
    if (next) {
      survey_.clear();
      doc_->Select(next->id);
      doc_->SetLookingThrough(true);
      through_for_player_view_ = false;
    }
  });
  add("dolly-in", "Dolly in from this view", "Camera", ImGuiKey_None, 0, false, [this] { QuickMove(false); });
  add("dolly-out", "Dolly out from this view", "Camera", ImGuiKey_None, 0, false, [this] { QuickMove(true); });
  // The ready-made moves, each opening the window it is chosen in (camera_moves_ui.cpp).
  static constexpr struct {
    const char* id;
    const char* title;
    ReadyMoveKind kind;
  } kMoves[] = {
      {"move-push", "Camera move: push in or pull out", ReadyMoveKind::Push},
      {"move-slide", "Camera move: slide", ReadyMoveKind::Slide},
      {"move-crane", "Camera move: crane", ReadyMoveKind::Crane},
      {"move-orbit", "Camera move: orbit", ReadyMoveKind::Orbit},
      {"move-dolly-zoom", "Camera move: dolly zoom", ReadyMoveKind::DollyZoom},
      {"move-roll", "Camera move: roll", ReadyMoveKind::Roll}};
  for (const auto& move : kMoves) {
    add(move.id, move.title, "Camera", ImGuiKey_None, 0, false,
        [this, kind = move.kind] { OpenMovePanel(static_cast<int>(kind)); });
  }
  add("camera-monitor", "Pop out the camera monitor", "View", ImGuiKey_None, 0, false, [this] {
    camera_monitor_ = !camera_monitor_;
    focus_monitor_ = camera_monitor_;
  });
  add("camera-label", "Show or hide the camera label on the picture", "View", ImGuiKey_None, 0, false, [this] {
    Settings next = settings_;
    next.camera_label = !next.camera_label;
    ChangeSettings(next);
  });
  add("aspect", "Next aspect gate", "View", ImGuiKey_G, 2, false, [this] {
    aspect_ = (aspect_ + 1) % kAspectCount;
    Notify(kAspects[aspect_].ratio > 0 ? std::string("Aspect gate ") + kAspects[aspect_].label
                                       : std::string("No aspect gate: the whole frame"));
  });
  add("palette", "Search actions", "View", ImGuiKey_K, 1, false, [this] { OpenPalette(); });
  add("shortcuts", "Show keyboard shortcuts", "View", ImGuiKey_F1, 0, false,
      [this] { shortcuts_open_ = !shortcuts_open_; });

  add("new-film", "New film", "File", ImGuiKey_N, 1, false, [this] { NewFilm(); });
  add("open-film", "Open a film", "File", ImGuiKey_O, 1, false, [this] { OpenFilm(); });
  add("save-film", "Save the film", "File", ImGuiKey_S, 1, false, [this] { SaveFilm(); });
  add("save-film-as", "Save the film as", "File", ImGuiKey_S, 3, false, [this] { SaveFilmAs(AfterSave::Nothing); });
  add("show-films", "Show the films folder", "File", ImGuiKey_None, 0, false, [this] { ShowFilmsFolder(); });
  // A still of the picture as it is, without the editor, into Documents\GTA6 Director\Stills.
  add("export-still", "Export still", "File", ImGuiKey_None, 0, false, [this] { OpenStillDialog(); });
  add("take-still", "Take a still now, as Export still's window says", "File", ImGuiKey_P, 0, false,
      [this] { StartStill(); });
  add("show-stills", "Show the stills folder", "File", ImGuiKey_None, 0, false, [this] {
    const std::string folder = StillsFolder();
    std::string error;
    if (folder.empty() || !ShowFolder(folder, &error)) Notify("The stills folder cannot be shown: " + error, 2);
  });
  // A video of the film, into Documents\GTA6
  // Director\Videos, as the Export video window says (export_dialog.cpp).
  add("export-ae", "After Effects camera (.jsx)", "File", ImGuiKey_None, 0, false, [this] { ExportMotion(false); });
  add("export-blender", "Blender camera (.py)", "File", ImGuiKey_None, 0, false, [this] { ExportMotion(true); });
  add("export-video", "Export video", "File", ImGuiKey_None, 0, false, [this] { OpenExportDialog(); });
  // (render_queue_ui.cpp).
  add("queue-add", "Add to the render queue", "File", ImGuiKey_None, 0, false, [this] { AddToQueue(); });
  add("render-queue", "Render queue", "File", ImGuiKey_None, 0, false, [this] { OpenRenderQueue(); });
  add("queue-run", "Render the queue", "File", ImGuiKey_None, 0, false, [this] { RunQueue(); });
  add("phone-take", "Record or stop a phone take", "Camera", ImGuiKey_None, 0, false, [this] { TogglePhoneTake(); });
  add("show-videos", "Show the videos folder", "File", ImGuiKey_None, 0, false, [this] {
    const std::string folder = VideosFolder();
    std::string error;
    if (folder.empty() || !ShowFolder(folder, &error)) Notify("The videos folder cannot be shown: " + error, 2);
  });
  if (host_->LogFolder().empty()) {
    add("save-diagnostic", "Save diagnostic: a zip for a bug report", "Help", ImGuiKey_None, 0, false, [this] { SaveDiagnostic(); });
    add("show-diagnostics", "Open the diagnostic folder", "Help", ImGuiKey_None, 0, false, [this] { ShowDiagnostics(); });
    add("choose-diagnostics", "Change the diagnostic folder", "Help", ImGuiKey_None, 0, false, [this] { ChooseDiagnosticsFolder(); });
  } else {
    add("show-logs", "Open the log folder", "Help", ImGuiKey_None, 0, false, [this] { ShowLogs(); });
  }
  if (host_->CanUnload()) {
    add("uninject-director", "Uninject Director from the game", "Help", ImGuiKey_None, 0, false, [this] {
      std::string error;
      if (!host_->RequestUnload(&error)) {
        Notify(error.empty() ? "Director cannot be uninjected right now." : error, 2);
      } else {
        Notify("Uninjecting GTA6 Director...");
      }
    });
  }
  add("settings", "Settings", "Settings", ImGuiKey_Comma, 1, false, [this] { OpenSettingsWindow(SettingsPage::Editor); });
  add("settings-keys", "Keys", "Settings", ImGuiKey_None, 0, false, [this] { OpenSettingsWindow(SettingsPage::Keys); });
  add("settings-flight", "Flying: speed, mouse and controller", "Settings", ImGuiKey_None, 0, false,
      [this] { OpenSettingsWindow(SettingsPage::Flight); });
  add("settings-playback", "Playback: workspace caching, loop and streaming", "Settings", ImGuiKey_None, 0, false,
      [this] { OpenSettingsWindow(SettingsPage::Playback); });

  add("minimise", "Minimise the game's window", "Window", ImGuiKey_None, 0, false, [this] {
    if (!host_->HasWindow()) {
      Notify("There is no window to minimise here.");
      return;
    }
    host_->Window(WindowAct::Minimise);
  });
  add("full-screen", "Maximize or restore", "Window", ImGuiKey_F11, 0, false, [this] {
    if (!host_->HasWindow()) {
      Notify("There is no window to fill the screen with here.");
      return;
    }
    host_->Window(WindowAct::FullScreen);
  });
  add("close-game", "Close the game", "Window", ImGuiKey_None, 0, false, [this] {
    if (!host_->HasWindow()) {
      Notify("There is no game to close here.");
      return;
    }
    // The game goes, and the film with it: asked first.
    palette_open_ = false;
    shortcuts_open_ = false;
    close_question_ = true;
  });

  action_index_.clear();
  action_index_.reserve(actions_.size());
  for (size_t i = 0; i < actions_.size(); ++i) action_index_[actions_[i].id] = i;
}

const DirectorUi::Action* DirectorUi::FindAction(const std::string& id) const {
  const auto it = action_index_.find(id);
  return it != action_index_.end() ? &actions_[it->second] : nullptr;
}

std::string DirectorUi::ShortcutText(const Action& action) const {
  // The first of its keys; the Keys page of Settings shows both.
  for (const Chord& chord : action.chords) {
    if (chord.key != 0) return ChordText(chord);
  }
  return {};
}

bool DirectorUi::RunAction(const std::string& id) {
  constexpr const char kHere[] = "add-actor-here:";
  if (id.rfind(kHere, 0) == 0) {
    FollowSettings();
    AddActorHere(static_cast<size_t>(std::strtoul(id.c_str() + sizeof(kHere) - 1, nullptr, 10)));
    return true;
  }
  constexpr const char kRemove[] = "remove-actor:";
  if (id.rfind(kRemove, 0) == 0) {
    const int item = static_cast<int>(std::strtoul(id.c_str() + sizeof(kRemove) - 1, nullptr, 10));
    const bool actor = std::any_of(doc_->shot().items.begin(), doc_->shot().items.end(),
                                   [&](const Item& one) { return one.id == item && one.kind == ItemKind::Actor; });
    if (!actor) return false;
    if (following_) EndFollowing(true);
    RemoveActor(item);
    return true;
  }
  const Action* action = FindAction(id);
  if (!action) return false;
  // An action asked for by command runs before the editor's next frame has read the settings
  // again: one that changes them starts from the host's latest, not from the editor's older copy,
  // which would put back what was changed since.
  FollowSettings();
  action->run();
  return true;
}

bool DirectorUi::ExportInTheWay() {
  // A playing film can always be paused: a still of one is of the moment it was asked for.
  const auto queue = host_->Queue();
  const bool video = host_->VideoState().busy || (queue && queue->running);
  if (doc_->playing() || (!video && !host_->StillState().busy)) return false;
  Notify(video ? "A video is being made. The film plays once it is done." : "A still is being taken. The film plays once it is done.");
  return true;
}

void DirectorUi::OpenPalette(const std::string& query) {
  palette_open_ = true;
  palette_focus_ = true;
  palette_index_ = 0;
  shortcuts_open_ = false;
  strncpy_s(palette_query_, query.c_str(), _TRUNCATE);
}

// How long a note stays: four seconds, and a long one as long as it takes to read.
static float ToastSeconds(const std::string& text) { return std::max(4.0f, 0.075f * static_cast<float>(text.size())); }

void DirectorUi::Notify(const std::string& text, int level) {
  // The same message twice in a row replaces itself and does not stack.
  if (!toasts_.empty() && toasts_.back().text == text) {
    toasts_.back().age = 0;
    return;
  }
  toasts_.push_back({text, level, 0.0f});
  if (toasts_.size() > 4) toasts_.erase(toasts_.begin());
}

void DirectorUi::NotifyOf(const std::string& topic, const std::string& text, int level) {
  if (!topic.empty() && !toasts_.empty() && toasts_.back().topic == topic) {
    toasts_.back().text = text;
    toasts_.back().level = level;
    toasts_.back().age = 0;
    return;
  }
  Notify(text, level);
  if (!toasts_.empty() && toasts_.back().text == text) toasts_.back().topic = topic;
}

// A film that was played and waits for its people and vehicles says so for as long as it does, without the panels too.
void DirectorUi::SayWhatPlayWaitsFor() {
  constexpr char kPlayWaits[] = "play-waits";
  const auto its = std::find_if(toasts_.begin(), toasts_.end(), [&](const Toast& toast) { return toast.topic == kPlayWaits; });
  if (in_->play_waits.empty()) {
    if (its != toasts_.end()) toasts_.erase(its);
    return;
  }
  const std::string text = "The film goes on once its scene is loaded: " + in_->play_waits + ". Pause it and play it again to start now.";
  if (its == toasts_.end()) {
    NotifyOf(kPlayWaits, text);
  } else {
    its->text = text;
    its->age = std::min(its->age, 1.0f);
  }
}

void DirectorUi::StopPlayback() { doc_->Stop(); }

// The topic of the note that says how the panels come back: it goes when they do.
constexpr char kPictureOnlyNote[] = "picture-only";

bool DirectorUi::ToolInPicture() const {
  return placing_ || placing_vehicle_ || vehicle_following_ || following_ || drive_vehicle_ != 0 ||
         walk_actor_ != 0 || catalog_open_ || vehicle_picker_open_ || props_.placing != 0 || props_.following != 0 ||
         props_.picker_open;
}

int DirectorUi::WindowsOfThePanels() const {
  return static_cast<int>(popouts_.size()) + (camera_monitor_ ? 1 : 0) + (multi_view_ ? 1 : 0) + (time_open_ ? 1 : 0) +
         (keep_pose_open_ ? 1 : 0);
}

void DirectorUi::ShowOnlyPicture(bool only) {
  if (only == panels_.clean) return;
  if (!only) {
    // As they were, and with them the one asked for meanwhile.
    panels_.clean = false;
    panels_.left = panels_.left || panels_away_.left;
    panels_.right = panels_.right || panels_away_.right;
    panels_.timeline = panels_.timeline || panels_away_.timeline;
    toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(), [](const Toast& t) { return t.topic == kPictureOnlyNote; }),
                  toasts_.end());
    return;
  }
  // What is under way in the picture is drawn with the panels, and could be neither seen nor ended without them.
  if (ToolInPicture() || ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    Notify("Finish what you are doing in the picture first, then hide the panels.");
    return;
  }
  panels_away_ = panels_;
  windows_away_ = WindowsOfThePanels();
  panels_.left = panels_.right = panels_.timeline = false;
  panels_.clean = true;
  const Action* action = FindAction("picture-only");
  const std::string key = action ? ShortcutText(*action) : std::string();
  NotifyOf(kPictureOnlyNote, key.empty() ? std::string("Esc brings the panels back.") : "Esc or " + key + " brings the panels back.");
}

void DirectorUi::FollowOnlyPicture() {
  const bool asking = host_->TakeState().asking;
  const bool take_came = asking && !take_asking_;
  take_asking_ = asking;
  if (!panels_.clean) return;
  const int windows = WindowsOfThePanels();
  if (panels_.left || panels_.right || panels_.timeline || windows > windows_away_ || ToolInPicture() || take_came) {
    ShowOnlyPicture(false);
  } else {
    windows_away_ = windows;
  }
}

const Item* DirectorUi::Camera() const {
  // The selected camera while one is selected, else the first one.
  return gta6d::ViewCamera(doc_->shot(), doc_->selected_id());
}

// A Player view takes no keys, so there is nothing to do with it but look through it. Only when it is
// the camera seen through once picked (a hidden one is not: another camera would be).
void DirectorUi::PickCamera(int item_id) {
  doc_->Select(item_id);
  const Item* camera = Camera();
  if (camera && camera->id == item_id && IsPlayerView(*camera) && !doc_->looking_through()) {
    doc_->SetLookingThrough(true);
    through_for_player_view_ = true;
  }
}

// A look through the Player view that picking it began lasts while it is the camera in use: another camera
// picked, the selection moved on (an actor, an undo, the take discarded), the Player view hidden or removed, or the
// look turned off by any way, and it ends. One asked for by hand (V, the camera monitor, film look) is left alone.
void DirectorUi::EndPlayerViewLook() {
  if (!through_for_player_view_) return;
  const Item* camera = Camera();
  if (doc_->looking_through() && camera && IsPlayerView(*camera) && camera->id == doc_->selected_id()) return;
  if (doc_->looking_through()) doc_->SetLookingThrough(false);
  through_for_player_view_ = false;
}

int DirectorUi::KeyState() const {
  const Item* camera = Camera();
  if (!camera) return 0;
  const CameraView* key = doc_->KeyView(camera->id, doc_->playhead());
  if (!key) return 1;
  CameraView now;
  if (host_->KeyView(&now) && !StillTheKey(now, *key)) return 2;
  return 3;
}

void DirectorUi::KeyCamera() {
  const Item* camera = Camera();
  if (!camera) {
    Notify("Add a camera first: the plus in the outliner.", 2);
    return;
  }
  if (EmptyPhone(*camera) || camera->phone_seed) {
    Notify("Phones record live movement. Use Record phone take or choose Standard for camera keys.");
    return;
  }
  if (IsPlayerView(*camera)) {
    Notify(camera->name + " is what the game showed while you played: it takes no keys. Pick another camera to key.", 2);
    return;
  }
  CameraView view;
  if (!host_->KeyView(&view)) {
    Notify("There is no view to key. Turn the free camera on first (" + FreeCamKey() + ").", 2);
    return;
  }
  // A playing film plays on.
  const bool update = doc_->KeyView(camera->id, doc_->playhead()) != nullptr;
  // A camera with an actor marks the key with where he is then (core/camera_rig.h AnchoredView).
  const Item kept = *camera;
  const CameraView keyed = AnchoredView(kept, view, doc_->playhead(), RigPlanOf(kept));
  if (doc_->KeyCamera(kept.id, keyed)) Notify(update ? "Key updated from the view." : "Key added.", 1);
}

void DirectorUi::RemoveKeyAtPlayhead() {
  const Item* camera = Camera();
  if (!camera || !doc_->RemoveKey(camera->id, doc_->playhead())) {
    Notify("No key at the playhead.");
    return;
  }
  Notify("Key removed. Ctrl+Z brings it back.", 1);
}

void DirectorUi::PickedAKey() {
  key_focus_ = true;      // Delete is the keys' now
  actor_focus_ = false;
  clip_focus_ = false;
  walk_focus_ = false;
  drive_focus_ = false;
}

void DirectorUi::PickKey(int item_id, const std::vector<int>& keys, int frame, bool toggle, bool extend) {
  ClickKey(&key_picks_, item_id, keys, frame, toggle, extend);
  PickedAKey();
}

void DirectorUi::FollowKeyPicks() {
  if (key_picks_.item == 0) return;
  const std::vector<int> none;
  const std::vector<int>* keys = &none;
  for (const Item& item : doc_->shot().items) {
    if (item.id == key_picks_.item && (item.kind == ItemKind::Camera || item.kind == ItemKind::Light)) keys = &item.keys;
  }
  KeepPicks(&key_picks_, *keys);
  if (key_picks_.frames.empty()) key_focus_ = false;
}

void DirectorUi::RemovePickedKeys() {
  const int count = doc_->RemoveKeys(key_picks_.item, key_picks_.frames);
  ClearPicks(&key_picks_);
  key_focus_ = false;
  if (count == 0) {
    Notify("No key is picked.");
  } else if (count == 1) {
    Notify("Key removed. Ctrl+Z brings it back.", 1);
  } else {
    Notify(std::to_string(count) + " keys removed. Ctrl+Z brings them back.", 1);
  }
}

std::vector<int> DirectorUi::KeysToEase(const Item& camera) const {
  if (key_picks_.item == camera.id && !key_picks_.frames.empty()) return key_picks_.frames;
  if (std::binary_search(camera.keys.begin(), camera.keys.end(), doc_->playhead())) return {doc_->playhead()};
  return {};
}

std::vector<int> DirectorUi::PickedKeysHere(const Item& camera) const {
  if (doc_->playing() || IsPlayerView(camera) || !Picked(key_picks_, camera.id, doc_->playhead()) ||
      !doc_->KeyView(camera.id, doc_->playhead())) {
    return {};
  }
  return key_picks_.frames;
}

bool DirectorUi::SetPickedKeys(Knob knob, float value, std::string_view gesture) {
  const Item* camera = Camera();
  const std::vector<int> frames = camera ? PickedKeysHere(*camera) : std::vector<int>();
  if (frames.empty()) return false;
  SetCameraKeys(doc_, camera->id, knob == Knob::CameraRoll ? ViewValue::Roll : ViewValue::Fov, frames, value, gesture);
  return true;
}

void DirectorUi::RemoveCamera(int item_id) {
  int count = 0;
  const Item* target = nullptr;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Camera) continue;
    ++count;
    if (item.id == item_id) target = &item;
  }
  if (!target) return;
  const std::string name = target->name;
  const bool replaceable =
      IsPhoneTake(*target) || EmptyPhone(*target) || IsPlayerView(*target) || target->phone_seed > 0 ||
      target->phone_walk || target->phone_overlay || target->phone_portrait || target->detail == "Phone";
  if (count <= 1 && !replaceable) {
    Notify("The film needs one camera.");
    return;
  }
  if (phone_take_.active() || phone_take_.armed()) phone_take_.Cancel();
  if (count <= 1) {
    const int replacement = doc_->AddItem(ItemKind::Camera, "Camera 1", "remove-camera", false);
    doc_->RemoveItem(item_id, "Remove " + name, "remove-camera");
    doc_->EndGesture();
    PickCamera(replacement);
    Notify("Removed " + name + ". Ctrl+Z brings it back.", 1);
    return;
  }
  doc_->Select(item_id);
  doc_->RemoveSelected();
  Notify("Removed " + name + ". Ctrl+Z brings it back.", 1);
}

// The soldier is chosen before the actor is made, so that an actor is only ever added with one
// and the undo step it makes is a whole one. The selection stays on the camera it was on.
void DirectorUi::AddActor() {
  const NewSoldierNow now = host_->NewSoldierState();
  if (!now.can) {
    TakeActorFromLevel();
    return;
  }
  if (placing_) {   // + again: the one being placed is given up, as with Esc
    EndPlacing(false);
    return;
  }
  // Only the editor's own soldier on his way keeps the catalog shut. A host busy with soldiers of
  // its own (it takes away one no actor has) does not: the kind selected is asked for when the
  // host is free (BeginPlacing).
  if (making_soldier_ || ask_when_free_) {
    Notify("A new person is on its way.");
    return;
  }
  OpenCatalog();
}

// A cue put on the actor's track at the playhead (or at `start`): as long as the cue plays once
// through (two seconds when that is not known), cut short where the next clip begins or the film
// ends. A clip of the animation browser goes on as a cue does, its path for its name.
void DirectorUi::AddClip(int item_id, const StageCue& cue, int start) {
  const Item* actor = nullptr;
  for (const Item& item : doc_->shot().items) {
    if (item.id == item_id && item.kind == ItemKind::Actor) actor = &item;
  }
  if (!actor) return;
  const int fps = std::max(1, doc_->film().fps);
  Clip clip;
  clip.start = start >= 0 ? start : doc_->playhead();
  clip.length = std::max(1, static_cast<int>(std::lround((cue.seconds > 0 ? cue.seconds : 2.0f) * static_cast<float>(fps))));
  clip.label = cue.name;
  clip.to_end = cue.to_end;
  clip.upper_body = GesturesGoOver(*actor) && PlaysOver(clip.label);   // over what they do underneath
  // Tried on a copy first: an undo step is made only when it finds room.
  std::vector<Clip> clips = actor->clips;
  const int index = PlaceClip(&clips, clip, doc_->shot().length);
  if (index < 0) {
    Notify(NoRoomFor(*actor, clip.label, clip.start), 2);
    return;
  }
  const std::string name = actor->name;
  const int placed = clips[static_cast<size_t>(index)].start;
  if (Item* edit = doc_->EditItem(item_id, "Add performance")) edit->clips = std::move(clips);
  NoteRecentClip(cue.name);   // the animation browser's Recent (actor_menu.cpp)
  clip_item_ = item_id;
  clip_index_ = index;
  clip_last_ = -1;
  clip_focus_ = true;
  walk_focus_ = false;
  drive_focus_ = false;
  panels_.timeline = true;
  Notify(name + " performs it from " + FormatTimecode(placed, fps) + " when the film plays.", 1);
}

void DirectorUi::RemovePickedClip() {
  const int item_id = clip_item_;
  // The picked run (Shift+click) goes whole, in one undo step.
  const int first = picked_clip_first();
  const int last = picked_clip_last();
  clip_item_ = 0;
  clip_index_ = -1;
  clip_last_ = -1;
  clip_focus_ = false;
  for (const Item& item : doc_->shot().items) {
    if (item.id != item_id || first < 0 || last >= static_cast<int>(item.clips.size())) continue;
    if (Item* edit = doc_->EditItem(item_id, last > first ? "Remove performances" : "Remove performance")) {
      edit->clips.erase(edit->clips.begin() + first, edit->clips.begin() + last + 1);
      Notify(last > first ? "Removed " + std::to_string(last - first + 1) + " performances. Ctrl+Z brings them back."
                          : std::string("Removed the performance. Ctrl+Z brings it back."),
             1);
    }
    return;
  }
}

// The kind selected is made at once, in the middle of the picture, and the pointer carries him
// from there (DrawActorsInPicture) until a click puts him down.
void DirectorUi::BeginPlacing(uint64_t kind, const std::string& kind_name, const std::string& kit) {
  if (following_) EndFollowing(true);
  if (vehicle_following_) EndVehicleFollowing(true);   // vehicles_ui.cpp: no vehicle turns under a new actor
  if (light_following_) EndLightFollowing(true);
  placing_kind_ = kind;
  placing_name_ = kind_name;
  placing_kit_ = kit;
  carrying_ = 0;
  given_up_ = false;
  CameraView view;
  if (monitor_.w <= 0 || monitor_.h <= 0 || !host_->View(&view)) {
    Notify("The free camera is off: there is no picture to put a new actor in.", 2);
    return;
  }
  place_chosen_ = false;
  ask_when_free_ = false;
  if (host_->NewSoldierState().busy) {
    // The host is still bringing the one it showed in the picture: it is asked as soon as it is
    // free (FollowNewSoldier).
    ask_when_free_ = true;
  } else {
    float place[3];
    bool grounded = false;
    DefaultPlace(view, place, &grounded);
    if (!RequestSoldier(place, grounded, view)) return;
  }
  placing_ = true;
  Notify((kind_name.empty() ? std::string("The new actor") : kind_name) +
         " goes where you point in the picture. Click to put it down, Esc gives up.");
}

void DirectorUi::DefaultPlace(const CameraView& view, float place[3], bool* grounded) const {
  // The middle of the picture, a little under it; else four metres ahead on the guessed ground.
  if (PlaceAt(view, monitor_.w / monitor_.h, 0.5f, 0.6f, GuessedGround(view), place, grounded)) return;
  place[0] = view.position[0] - std::sin(view.yaw) * 4.0f;
  place[1] = GuessedGround(view);
  place[2] = view.position[2] - std::cos(view.yaw) * 4.0f;
  float height = 0;
  *grounded = FloorUnder(place, &height);
  if (*grounded) place[1] = height;
}

bool DirectorUi::RequestSoldier(const float place[3], bool grounded, const CameraView& view) {
  const NewSoldierNow now = host_->NewSoldierState();
  // He faces the camera that placed him.
  const float heading = FacingToward(place, view.position);
  std::string error;
  if (!host_->MakeSoldier(placing_kind_, place, heading, grounded, &error)) {
    Notify(error + ".", 2);
    return false;
  }
  making_soldier_ = true;
  given_up_ = false;
  made_serial_ = now.serial;
  for (int i = 0; i < 3; ++i) new_place_[i] = place[i];
  new_degrees_ = DegreesOf(heading);
  new_grounded_ = grounded;
  return true;
}

// What the pointer has in hand stays where it is, and what it turns as it faces now: the pictures an export is made of are
// all of one scene. A C Actor does not go into the store, which has the camera look at him.
void DirectorUi::PutDownForAnExport() {
  if (carrying_) EndPlacing(true, false);
  if (following_) EndFollowing(true);
  if (placing_vehicle_) EndPlacingVehicle(true);
  if (vehicle_following_) EndVehicleFollowing(true);
  if (props_.placing) EndPlacingProp(true);
  if (props_.following) EndPropFollowing(true);
  if (light_following_) EndLightFollowing(true);
}

void DirectorUi::EndPlacing(bool keep, bool dress) {
  if (!placing_) return;
  placing_ = false;
  const int item_id = carrying_;
  carrying_ = 0;
  if (item_id == 0) {
    // He is not there yet: no actor is made of him when he comes (FollowNewSoldier), and he waits
    // out of the picture until one of his kind is asked for again. One not asked for yet is not.
    given_up_ = making_soldier_;
    ask_when_free_ = false;
    Notify("No new actor.");
    return;
  }
  const auto in_film = [&] {
    return std::any_of(doc_->shot().items.begin(), doc_->shot().items.end(),
                       [&](const Item& item) { return item.id == item_id && item.kind == ItemKind::Actor; });
  };
  if (keep) {
    doc_->EndGesture();
    if (!in_film()) return;
    std::string name;
    bool custom = false;
    for (const Item& item : doc_->shot().items) {
      if (item.id != item_id) continue;
      name = item.name;
      custom = item.custom;
    }
    PickActor(item_id, false);
    if (custom && dress && host_->CanDress()) {
      // A C Actor put down goes into the store, to be dressed (wardrobe_ui.cpp).
      Notify(name + " is placed: dress it in the store. Drag it in the picture to move it, R turns it.", 1);
      OpenWardrobe(item_id);
      return;
    }
    Notify(name + " is placed. Drag it in the picture to move it, R turns it.", 1);
    return;
  }
  // Given up: the film is as it was before him, with nothing of him to undo or redo. When a step
  // of another kind came in between (a key set while he was carried), giving the step up leaves
  // him in the film as it then was, and he is taken out of it as any actor is.
  doc_->AbandonGesture(kPlaceGesture);
  if (in_film()) {
    Shot* shot = doc_->EditShot("Remove actor");
    shot->items.erase(std::remove_if(shot->items.begin(), shot->items.end(),
                                     [&](const Item& item) { return item.id == item_id && item.kind == ItemKind::Actor; }),
                      shot->items.end());
    NobodyNamedWhoIsGone(shot);
  }
  host_->Recast();
  host_->MarksChanged();
  RefreshActors();
  Notify("No new actor.");
}

float DirectorUi::GuessedGround(const CameraView& view) const {
  float best = view.position[1] - 1.7f;
  float nearest = 1e30f;
  for (const ActorInfo& info : actors_) {
    if (info.item == carrying_) continue;   // the one carried stands where this says: it does not say where
    const float dx = info.position[0] - view.position[0], dz = info.position[2] - view.position[2];
    const float distance = dx * dx + dz * dz;
    if (distance < nearest) {
      nearest = distance;
      best = info.position[1];
    }
  }
  return best;
}

bool DirectorUi::FloorUnder(const float point[3], float* height) const {
  const float from[3] = {point[0], point[1] + kFloorReach, point[2]};
  const float to[3] = {point[0], point[1] - kFloorDepth, point[2]};
  float hit[3];
  if (!host_->Ground(from, to, hit)) return false;
  *height = hit[1];
  return true;
}

float DirectorUi::GroundDrawn(const std::array<float, 4>& key, const float from[3], const float to[3], float otherwise,
                              double anew, bool* known_out) {
  constexpr double kUnused = 10.0, kFresh = 1000.0;   // seconds, milliseconds
  const double now = ImGui::GetTime();
  if (now < drawn_ground_swept_ || now - drawn_ground_swept_ > kUnused) {
    drawn_ground_swept_ = now;
    for (auto it = drawn_ground_.begin(); it != drawn_ground_.end();) {
      it = now < it->second.used || now - it->second.used > kUnused ? drawn_ground_.erase(it) : std::next(it);
    }
  }
  DrawnGround& one = drawn_ground_[key];
  one.used = now;
  if (!one.known || (!doc_->playing() && (now < one.told || now - one.told >= anew))) {
    float hit[3];
    bool known = false;
    const bool met = host_->GroundSoon(from, to, one.known ? kFresh : 1e9, hit, &known);
    if (known) {
      one.height = met ? hit[1] : otherwise;
      one.known = true;
      one.told = now;
    }
  }
  if (known_out) *known_out = one.known;
  return one.known ? one.height : otherwise;
}

bool DirectorUi::PlaceAt(const CameraView& view, float aspect, float u, float v, float guess, float out[3],
                         bool* grounded) const {
  constexpr float kFarthest = 400.0f;
  float origin[3], direction[3];
  RayThrough(view, aspect, u, v, origin, direction);
  const float to[3] = {origin[0] + direction[0] * kFarthest, origin[1] + direction[1] * kFarthest,
                       origin[2] + direction[2] * kFarthest};
  float hit[3];
  if (host_->GroundInSight(origin, to, direction, hit)) {
    float from[3], under[3], floor[3];
    LineToFoot(hit, direction, from, under);
    if (host_->Ground(from, under, floor)) {
      out[0] = from[0];
      out[1] = floor[1];
      out[2] = from[2];
    } else {
      for (int i = 0; i < 3; ++i) out[i] = hit[i];
    }
    *grounded = true;
    return true;
  }
  *grounded = false;
  // A host with no ground to ask, or a line of sight into the sky.
  float nothing[3];
  const float probe_from[3] = {view.position[0], view.position[1], view.position[2]};
  const float probe_to[3] = {view.position[0], view.position[1] - 500.0f, view.position[2]};
  if (host_->Ground(probe_from, probe_to, nothing)) return false;   // the host knows the ground: the sky is no place
  return GroundAt(view, aspect, u, v, guess, kFarthest, out);
}

// By command: a new actor of that kind in the middle of the picture, put down there without the
// pointer.
void DirectorUi::AddActorHere(size_t kind_index) {
  const NewSoldierNow now = host_->NewSoldierState();
  if (!now.can) {
    TakeActorFromLevel();
    return;
  }
  CameraView view;
  if (monitor_.w <= 0 || monitor_.h <= 0 || !host_->View(&view)) {
    Notify("The free camera is off: there is no picture to put a new actor in.", 2);
    return;
  }
  EndPlacing(false);   // one being carried gives way
  if (making_soldier_ || ask_when_free_ || now.busy) {
    Notify("A new person is on its way.");
    return;
  }
  const std::vector<SoldierKind> kinds = host_->SoldierKinds();
  placing_kind_ = kind_index < kinds.size() ? kinds[kind_index].id : 0;
  placing_name_ = kind_index < kinds.size() ? kinds[kind_index].name : std::string();
  placing_kit_ = kind_index < kinds.size() ? kinds[kind_index].kit : std::string();
  float place[3];
  bool grounded = false;
  DefaultPlace(view, place, &grounded);
  if (!RequestSoldier(place, grounded, view)) return;
  Notify(placing_name_.empty() ? std::string("Making a new person there...") : "Making " + placing_name_ + " there...");
}

// The soldier asked for is there (or is not to be had): the actor is added with it, and carried
// from then on while the placing lasts.
void DirectorUi::FollowNewSoldier() {
  const NewSoldierNow now = host_->NewSoldierState();
  makes_soldiers_ = now.can;
  // A kind selected while the host was busy: asked for now that it is free, at the place a click
  // chose meanwhile, if one did.
  if (ask_when_free_ && !making_soldier_ && !now.busy) {
    ask_when_free_ = false;
    CameraView view;
    float place[3] = {new_place_[0], new_place_[1], new_place_[2]};
    bool grounded = new_grounded_;
    const bool seen = monitor_.w > 0 && monitor_.h > 0 && host_->View(&view);
    if (seen && !place_chosen_) DefaultPlace(view, place, &grounded);
    if (!seen || !RequestSoldier(place, grounded, view)) placing_ = false;
    return;
  }
  if (!making_soldier_ || now.busy || now.serial == made_serial_) return;
  making_soldier_ = false;
  if (now.failed || now.soldier == 0) {
    placing_ = false;
    given_up_ = false;
    Notify(now.note.empty() ? std::string("No new person could be made.") : now.note, 2);
    return;
  }
  if (given_up_) {
    // The placing was given up before he came: he is the host's, out of the picture.
    given_up_ = false;
    host_->Recast();
    return;
  }
  const int item = AddActorWith(now.soldier, now.name, new_place_, &new_degrees_, placing_kit_, placing_,
                                placing_kind_ == kCustomActorKind);
  if (placing_) carrying_ = item;
}

void DirectorUi::TakeActorFromLevel() {
  std::string soldier_name;
  std::string error;
  const uint64_t soldier = host_->SoldierInView(0, &soldier_name, &error);
  if (soldier == 0) {
    Notify(error + ".", 2);
    return;
  }
  AddActorWith(soldier, soldier_name);
}

int DirectorUi::AddActorWith(uint64_t soldier, const std::string& soldier_name, const float* place,
                             const float* degrees, const std::string& kit, bool carried, bool custom) {
  // A C Actor is named apart from the game's people (wardrobe_ui.cpp): "C Actor 1", as + and the catalog say it.
  const std::string name = custom ? FreeCustomActorName(doc_->shot()) : FreeActorName(doc_->shot());   // core/actor_copy.h
  // The add and the mark it gets where its soldier stands are one undo step (one gesture); a
  // carried one's goes on until it is put down. The selection stays on the camera it was on
  // (selecting would end the step).
  const char* gesture = carried ? kPlaceGesture : "add-actor";
  const int id = doc_->AddItem(ItemKind::Actor, name, gesture, false);
  host_->GiveSoldier(id, soldier);
  RefreshActors();   // this frame's rows have it already
  const ActorInfo* info = ActorInfoOf(id);
  if (info || place || !kit.empty() || custom) {
    if (Item* item = doc_->EditItem(id, "Add actor", gesture)) {
      item->kit = kit;   // one made for the film is made again of this kind where the film is opened
      item->custom = custom;   // dressed piece by piece in the store, over its person's look
      if (info || place) {
        // Its mark is where it was asked to stand (a soldier just made may still be on his way
        // down to it), else where its soldier stands, on the floor under him.
        for (int i = 0; i < 3; ++i) item->position[i] = place ? place[i] : info->position[i];
        float height = 0;
        if (!place && FloorUnder(item->position, &height)) item->position[1] = height;
        item->marked = true;
        // And it keeps the way it was asked to face, or its soldier faces, until turned.
        item->heading = degrees ? *degrees : info ? DegreesOf(info->heading) : 0.0f;
        item->faced = true;
      }
    }
    if (info || place) host_->MarksChanged();
  }
  if (carried) return id;
  doc_->EndGesture();
  PickActor(id, false);
  if (custom && host_->CanDress()) {
    // Straight into the store, as the game's own character creator opens on its new person.
    Notify(name + " is made: dress it in the store.", 1);
    OpenWardrobe(id);
    return id;
  }
  Notify(name + " is " + soldier_name + ".");
  return id;
}

void DirectorUi::TakeSoldier(int item_id) {
  const Item* item = nullptr;
  for (const Item& one : doc_->shot().items) {
    if (one.id == item_id && one.kind == ItemKind::Actor) item = &one;
  }
  if (!item) return;
  std::string soldier_name;
  std::string error;
  const uint64_t soldier = host_->SoldierInView(item_id, &soldier_name, &error);
  if (soldier == 0) {
    Notify(error + ".", 2);
    return;
  }
  host_->GiveSoldier(item_id, soldier);
  host_->MarksChanged();   // the new soldier goes to the actor's mark
  RefreshActors();
  Notify(item->name + " is " + soldier_name + " now.");
}

int DirectorUi::ShownActor() const {
  int shown = 0;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Actor) continue;
    if (shown == 0 || item.id == actor_) shown = item.id;
    if (item.id == actor_) break;
  }
  return shown;
}

void DirectorUi::StartActorTake(int item_id) {
  for (const Item& item : doc_->shot().items) {
    if (item.id != item_id || item.kind != ItemKind::Actor) continue;
    if (const std::string why = WhyNoPath(doc_->shot(), item, static_cast<int>(doc_->scene_time())); !why.empty()) {
      Notify(why, 2);
      return;
    }
  }
  AskToRecord(item_id);
}

void DirectorUi::RemoveActor(int item_id) {
  const int before = doc_->selected_id();
  doc_->Select(item_id);
  const Item* item = doc_->selected();
  if (!item || item->kind != ItemKind::Actor) {
    doc_->Select(before);
    return;
  }
  const std::string name = item->name;
  doc_->RemoveSelected();
  if (before != item_id) doc_->Select(before);
  host_->Recast();
  RefreshActors();
  Notify("Removed " + name + ". Ctrl+Z brings it back.", 1);
}

void DirectorUi::RemovePickedActors() {
  if (following_) EndFollowing(true);
  const std::vector<int> picked(picks_.begin(), picks_.end());
  if (picked.size() == 1) {
    RemoveActor(picked.front());
  } else {
    // One undo step for all of them.
    const int before = doc_->selected_id();
    Shot* shot = doc_->EditShot("Remove actors");
    shot->items.erase(std::remove_if(shot->items.begin(), shot->items.end(),
                                     [&](const Item& item) {
                                       return item.kind == ItemKind::Actor &&
                                              std::find(picked.begin(), picked.end(), item.id) != picked.end();
                                     }),
                      shot->items.end());
    NobodyNamedWhoIsGone(shot);
    if (std::find(picked.begin(), picked.end(), before) != picked.end()) doc_->Select(0);
    host_->Recast();
    RefreshActors();
    Notify("Removed " + std::to_string(picked.size()) + " actors. Ctrl+Z brings them back.", 1);
  }
  picks_.clear();
  actor_focus_ = false;
}

void DirectorUi::ToggleTurning() {
  if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) return;   // flying: R levels the camera
  if (dragging_ || vehicle_dragged_ || props_.dragged || light_drag_ != 0) return;   // not halfway through a drag
  // A selected studio light on the Light page turns instead (lights_ui.cpp).
  if ((light_following_ != 0 || (page_ == Page::Light && panels_.right && OwnLightShown() != nullptr)) &&
      !following_ && !props_.following && !vehicle_following_) {
    ToggleLightTurning();
    return;
  }
  // A prop taken last turns instead (props_ui.cpp).
  if ((props_.focus || props_.following) && ShownProp() != 0 && !following_) {
    TogglePropTurning();
    return;
  }
  // A vehicle taken last turns instead (vehicles_ui.cpp).
  if ((vehicle_focus_ || vehicle_following_) && ShownVehicle() != 0 && !following_) {
    ToggleVehicleTurning();
    return;
  }
  if (!settings_.turn_follows_mouse) {
    turning_ = !turning_;
    Notify(turning_ ? "Turning: drag an actor sideways to turn the picked ones. R moves them again."
                    : "Moving: drag an actor to move the picked ones.");
    return;
  }
  if (following_) {
    EndFollowing(true);
    return;
  }
  if (turning_) {   // left on from the other way of turning
    turning_ = false;
    return;
  }
  drag_from_.clear();
  for (const Item& one : doc_->shot().items) {
    DragFrom from;
    from.id = one.id;
    float radians = 0;
    if (!picks_.count(one.id) || one.kind != ItemKind::Actor || !ActorFeet(one, from.position) ||
        !ActorHeading(one, &radians)) {
      continue;
    }
    from.degrees = radians * 180.0f / 3.14159265f;
    drag_from_.push_back(from);
  }
  if (drag_from_.empty()) {
    Notify("Click an actor in the picture first, then R turns it with the mouse.", 2);
    return;
  }
  following_ = true;
  turning_ = true;
  drag_moved_ = false;
  drag_x_ = ImGui::GetIO().MousePos.x;
  follow_last_x_ = drag_x_;
}

void DirectorUi::EndFollowing(bool keep) {
  if (!following_) return;
  following_ = false;
  turning_ = false;
  doc_->EndGesture();
  if (!keep && drag_moved_) {
    // The turn was one undo step: taken back whole, they face as they did.
    doc_->Undo();
    host_->MarksChanged();
  }
  drag_moved_ = false;
}

void DirectorUi::RefreshActors() {
  actors_ = host_->Actors();
  actor_index_.clear();
  actor_index_.reserve(actors_.size());
  for (size_t i = 0; i < actors_.size(); ++i) actor_index_[actors_[i].item] = i;
}

const ActorInfo* DirectorUi::ActorInfoOf(int item_id) const {
  const auto it = actor_index_.find(item_id);
  if (it != actor_index_.end() && it->second < actors_.size()) return &actors_[it->second];
  return nullptr;
}

void DirectorUi::PickActor(int item_id, bool toggle) {
  walk_focus_ = false;   // Delete is the actors' now
  drive_focus_ = false;
  if (toggle && picks_.count(item_id)) {
    picks_.erase(item_id);
    if (actor_ == item_id && !picks_.empty()) actor_ = *picks_.begin();
    actor_focus_ = true;
    return;
  }
  if (!toggle) picks_.clear();
  picks_.insert(item_id);
  actor_ = item_id;
  actor_focus_ = true;
  page_ = Page::Actor;
  panels_.right = true;
}

bool DirectorUi::OnItsMark(const Item& item) const {
  const std::shared_ptr<const ActorPlan> plan = host_->ActorPlanNow(*doc_, item);
  const double frame = doc_->playhead();
  return item.walks.empty() && !CarriedAt(*plan, frame) && !(plan->restart.frame >= 0 && plan->restart.frame <= frame);
}

bool DirectorUi::ActorFeet(const Item& item, float out[3]) const {
  if (item.marked) {
    for (int i = 0; i < 3; ++i) out[i] = item.position[i];
    return true;
  }
  const ActorInfo* info = ActorInfoOf(item.id);
  if (!info) return false;
  for (int i = 0; i < 3; ++i) out[i] = info->position[i];
  return true;
}

// The walks of the picked actors and of the one the walk tool draws for.
bool DirectorUi::WalkPointUnder(const CameraView& view, float aspect, float u, float v, int* item_id,
                                WalkPick* pick) const {
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Actor || item.hidden || item.walks.empty()) continue;
    if (!picks_.count(item.id) && item.id != walk_actor_) continue;
    const WalkPick found = WalkPointAt(item.walks, view, aspect, u, v, kWalkPointReach);
    if (found.walk < 0) continue;
    if (item_id) *item_id = item.id;
    if (pick) *pick = found;
    return true;
  }
  return false;
}

void DirectorUi::MarkActor(int item_id, const float position[3], const char* label, const char* gesture) {
  Item* item = doc_->EditItem(item_id, label, gesture);
  if (!item) return;
  for (int i = 0; i < 3; ++i) item->position[i] = position[i];
  item->marked = true;
  host_->MarksChanged();
}

void DirectorUi::FaceActor(int item_id, float degrees, const char* label, const char* gesture) {
  if (!std::isfinite(degrees)) return;
  Item* item = doc_->EditItem(item_id, label, gesture);
  if (!item) return;
  degrees = std::fmod(degrees, 360.0f);
  if (degrees < 0) degrees += 360.0f;
  item->heading = degrees;
  item->faced = true;
  host_->MarksChanged();
}

bool DirectorUi::ActorHeading(const Item& item, float* out) const {
  if (item.faced) {
    *out = item.heading * 3.14159265f / 180.0f;
    return true;
  }
  const ActorInfo* info = ActorInfoOf(item.id);
  if (!info) return false;
  *out = info->heading;
  return true;
}

bool DirectorUi::PerchSpotUnder(ImDrawList* list, const CameraView& view, float aspect, const float near[3], int* vehicle,
                                std::string* spot, std::string* name) {
  constexpr float kNear = 25.0f;   // metres: the vehicles whose spots are shown
  const ImVec2 pointer = ImGui::GetIO().MousePos;
  const float reach = px(24);
  float best = reach * reach;
  struct Shown {
    ImVec2 at;
    std::string label;
  };
  std::vector<Shown> shown;
  int lit = -1;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Vehicle || item.hidden) continue;
    const FilmVehicleNow now = host_->FilmVehicle(item.id);
    if (!now.made) continue;
    const float dx = now.position[0] - near[0], dz = now.position[2] - near[2];
    if (dx * dx + dz * dz > kNear * kNear) continue;
    for (const PerchSpotNow& one : host_->PerchSpots(item.id)) {
      float u = 0, v = 0;
      if (!PictureOf(view, aspect, one.position, &u, &v)) continue;
      const ImVec2 at(monitor_.x + u * monitor_.w, monitor_.y + v * monitor_.h);
      const float ex = at.x - pointer.x, ey = at.y - pointer.y;
      const float apart = ex * ex + ey * ey;
      if (apart < best) {
        best = apart;
        lit = static_cast<int>(shown.size());
        *vehicle = item.id;
        *spot = one.key;
        *name = one.name;
      }
      shown.push_back({at, one.name});
    }
  }
  for (size_t i = 0; i < shown.size(); ++i) {
    const ImVec2 at = shown[i].at;
    if (static_cast<int>(i) == lit) continue;
    RoundMark(list, at, px(5), MarkState::Hovered);
  }
  if (lit < 0) return false;
  // The one it would go to: lit, with what the actor would do there.
  const Shown& one = shown[static_cast<size_t>(lit)];
  RoundMark(list, one.at, px(8), MarkState::Picked);
  list->AddCircleFilled(one.at, px(4), color::Accent());
  const float width = TextWidth(fonts_.caption, one.label) + px(14);
  const ImVec2 chip_min(std::round(one.at.x - width * 0.5f), std::round(one.at.y - fonts_.caption->FontSize - px(22)));
  const ImVec2 chip_max(chip_min.x + width, chip_min.y + fonts_.caption->FontSize + px(8));
  Glass(list, chip_min, chip_max, px(4), 220);
  list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(chip_min.x + px(7), chip_min.y + px(4)), color::kText, one.label.c_str());
  return true;
}

void DirectorUi::DrawActorsInPicture() {
  // Picks of actors that are gone (removed, or undone) are dropped.
  for (auto it = picks_.begin(); it != picks_.end();) {
    const bool there = std::any_of(doc_->shot().items.begin(), doc_->shot().items.end(),
                                   [&](const Item& item) { return item.id == *it && item.kind == ItemKind::Actor; });
    it = there ? std::next(it) : picks_.erase(it);
  }
  CameraView view;
  if (monitor_.w <= 0 || monitor_.h <= 0 || !host_->View(&view)) {
    EndFollowing(true);
    EndPlacing(true);   // with no picture to point in, one carried stays where he stands
    EndPlacingVehicle(true);
    EndVehicleFollowing(true);
    EndPlacingProp(true);
    EndPropFollowing(true);
    EndLightFollowing(true);
    if (dragging_ || walk_dragging_ || drive_dragging_ || vehicle_dragged_ || props_.dragged) doc_->EndGesture();
    props_.dragged = 0;
    host_->PropInHand(0);
    dragging_ = false;
    walk_dragging_ = false;
    drive_dragging_ = false;
    vehicle_dragged_ = 0;
    return;
  }
  ReadPicture();
  marks_.view = view;
  const float aspect = monitor_.w / monitor_.h;
  constexpr float kFarthest = 400.0f;    // metres: a click nearer the horizon is not taken
  constexpr float kReach = 0.012f;       // of the picture's height, around a soldier's figure

  // The actors in the picture: drawn, with a soldier here.
  std::vector<Candidate> candidates;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Actor || item.hidden) continue;
    const ActorInfo* info = ActorInfoOf(item.id);
    if (!info || !info->visible) continue;
    Candidate candidate;
    candidate.id = static_cast<uint64_t>(item.id);
    const SeenStand* seen = seen_film_.Find(item.id);
    for (int i = 0; i < 3; ++i) candidate.position[i] = seen ? seen->body[i] : info->position[i];
    candidates.push_back(candidate);
  }

  ImDrawList* list = ImGui::GetWindowDrawList();
  list->PushClipRect(Min(monitor_), Max(monitor_), true);
  const auto at = [&](const float world[3], ImVec2* out) {
    float u = 0, v = 0;
    if (!PictureOf(view, aspect, world, &u, &v)) return false;
    *out = ImVec2(monitor_.x + u * monitor_.w, monitor_.y + v * monitor_.h);
    return true;
  };
  DrawWalksInPicture(list, view, aspect);   // walk_tool.cpp: under the rings
  DrawDrivesInPicture(list, view, aspect);  // drive_tool.cpp: the vehicles' drives and flights
  const Item* fit_actor = nullptr;   // fits_ui.cpp: the one picked actor, and where he stands
  float fit_feet[3] = {};
  ImVec2 fit_name_min, fit_name_max;   // the chip with that actor's name
  // A ring on the ground under each actor (its mark when it has one), lit when picked, and its name
  // over the picked ones.
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Actor || item.hidden) continue;
    // Taken along by a cue: under him, where the picture has him, not on the mark he left.
    const PictureStand stand = StandInPicture(item);
    if (!stand.there) continue;
    float feet[3] = {stand.place[0], stand.place[1], stand.place[2]};
    const bool picked = picks_.count(item.id) > 0 || item.id == carrying_;   // the one carried is lit as a picked one is
    // On the floor he stands on, whatever height his mark was given. On a vehicle's hood or roof
    // (core/car_perch.h), on it.
    GroundMark ring = RingMark(feet, kActorRing, stand.heading);
    ring.arrow = stand.faces;
    if (!(stand.taken && item.perch != 0)) feet[1] = LayOnGround(item.id, &ring).height;
    if (picked && picks_.size() == 1 && picks_.count(item.id) > 0 && item.perch == 0) {
      fit_actor = &item;
      for (int i = 0; i < 3; ++i) fit_feet[i] = feet[i];
    }
    LayMark(item.id, ring, picked ? MarkState::Picked : MarkState::Quiet);
    if (picked) {
      const float head[3] = {feet[0], feet[1] + 2.0f, feet[2]};
      ImVec2 top;
      if (at(head, &top)) {
        const Rect chip = NameChip(list, item.id, ImVec2(top.x, top.y - px(2)), item.name);
        if (fit_actor == &item) fit_name_min = Min(chip), fit_name_max = Max(chip);
      }
    }
  }

  // fits_ui.cpp: what stands around the picked actor that his scenes can use, while the film stands and nothing
  // is being drawn, placed or dragged.
  if (fit_actor && !doc_->playing() && !dragging_ && !placing_ && !following_ && carrying_ == 0 &&
      walk_actor_ == 0 && drive_vehicle_ == 0 && !walk_dragging_ && !drive_dragging_ && vehicle_dragged_ == 0) {
    // The notice over the others' chips, and its buttons before theirs.
    list->ChannelsSplit(2);
    list->ChannelsSetCurrent(1);
    if (fit_name_max.x > fit_name_min.x) DrawLimbNotice(list, *fit_actor, fit_name_min, fit_name_max);
    list->ChannelsSetCurrent(0);
    if (fit_arrows_) DrawFitsInPicture(list, view, aspect, *fit_actor, fit_feet);
    list->ChannelsMerge();
  }
  DrawFitsList();
  DrawWalkTool(list);   // walk_tool.cpp: a chip with buttons, while a walk is drawn
  DrawDriveTool(list);  // drive_tool.cpp: the same while a drive is drawn
  // Keep the pin in picture coordinates. This handle is editor chrome and never part of the grade.
  const Shot& shot = doc_->shot();
  if (shot.dof_focus_actor == -1 && shot.dof_focus_keys.empty() && !shot.dof_bypass &&
      (page_ == Page::Look || settings_open_[static_cast<size_t>(Knob::LookDof)]) &&
      !placing_ && !placing_vehicle_ && !walk_actor_ && !drive_vehicle_) {
    const ImVec2 pin(monitor_.x + monitor_.w * shot.focus_u, monitor_.y + monitor_.h * shot.focus_v);
    const float reach = px(13);
    ImGui::SetCursorScreenPos(ImVec2(pin.x - reach, pin.y - reach));
    ImGui::InvisibleButton("##focus-pin", ImVec2(2 * reach, 2 * reach));
    if (record_boxes_) NoteBox("focus-pin");
    const bool moving = ImGui::IsItemActive();
    if (moving || ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (moving && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
      const ImVec2 pointer = ImGui::GetIO().MousePos;
      const float x = std::clamp((pointer.x - monitor_.x) / monitor_.w, 0.0f, 1.0f);
      const float y = std::clamp((pointer.y - monitor_.y) / monitor_.h, 0.0f, 1.0f);
      if (x != shot.focus_u || y != shot.focus_v) {
        Shot* edit = doc_->EditShot("Move focus pin", "focus-pin");
        edit->focus_u = x;
        edit->focus_v = y;
      }
    }
    if (ImGui::IsItemDeactivated()) doc_->EndGesture();
    RoundMark(list, pin, px(9), MarkState::Picked);
    MarkDot(list, pin, px(2), color::Accent());
  }
  // The input: one button over the whole picture, submitted last so that the chips on it win.
  ImGui::SetCursorScreenPos(Min(monitor_));
  ImGui::InvisibleButton("##picture-input", ImVec2(monitor_.w, monitor_.h));
  const bool hovered = ImGui::IsItemHovered() && ImGui::GetHoveredID() == ImGui::GetItemID();   // and none of those chips
  const ImGuiIO& io = ImGui::GetIO();
  const float u = (io.MousePos.x - monitor_.x) / monitor_.w;
  const float v = (io.MousePos.y - monitor_.y) / monitor_.h;
  const bool flying = ImGui::IsMouseDown(ImGuiMouseButton_Right);
  // Right-click flying out of a Player view switches to the first regular camera (Camera 1) and
  // leaves looking-through off, so unpausing stays in free cam instead of snapping back to Player view.
  if (hovered && flying && !io.KeyCtrl && walk_actor_ == 0 && drive_vehicle_ == 0) {
    if (const Item* active_cam = Camera(); active_cam && IsPlayerView(*active_cam)) {
      if (doc_->looking_through()) doc_->SetLookingThrough(false);
      through_for_player_view_ = false;
      for (const Item& item : doc_->shot().items) {
        if (item.kind == ItemKind::Camera && !IsPlayerView(item)) {
          doc_->Select(item.id);
          break;
        }
      }
    }
  }

  // R with turn_follows_mouse: the picked actors turn as the pointer goes sideways, no button
  // held, until R again; a click in the picture keeps the turn too, Esc puts them back.
  bool click_taken = false;   // the click that ended a turn picks nobody
  // walk_tool.cpp: the walks' points, and the walk tool's clicks on the ground.
  if (placing_) EndWalkTool();
  if (placing_) EndDriveTool(true);
  if (placing_ && placing_vehicle_) EndPlacingVehicle(true);
  if (placing_ && props_.placing) EndPlacingProp(true);
  // lights_ui.cpp: the level's lights while one is picked, and the one the Light page shows.
  // pose_ui.cpp, lights_ui.cpp, world_cue_ui.cpp: joints, lights, and 3D world effect markers before anything under them.
  const bool lights_took = !placing_ && !following_ &&
                           (PoseInPicture(list, view, aspect, hovered, flying) ||
                            LightsInPicture(list, view, aspect, hovered, flying) ||
                            EffectsInPicture(list, view, aspect, hovered, flying));
  if (lights_took) click_taken = true;
  // vehicles_ui.cpp: the film's vehicles, a new one carried by the pointer, and their drags. An actor
  // under the pointer keeps the click, and so does a point of a walk (WalkInput, below).
  const int soldier = hovered && !candidates.empty() ? static_cast<int>(SoldierAt(view, aspect, u, v, candidates, kReach)) : 0;
  const bool over_actor = soldier != 0;
  const bool over_walk_point = hovered && WalkPointUnder(view, aspect, u, v);
  const bool vehicles_free = !placing_ && !following_ && !lights_took;
  const PropPointed prop = hovered && !flying ? PropUnder(view, aspect, u, v) : PropPointed{};
  const bool vehicles_took = VehiclesInPicture(list, view, aspect, u, v, hovered && vehicles_free, flying || !vehicles_free,
                                               over_actor, over_walk_point, prop) && vehicles_free;
  if (vehicles_took) click_taken = true;
  // props_ui.cpp: the scene's props, after everybody else's.
  const bool drawing = over_walk_point || walk_actor_ != 0 || drive_vehicle_ != 0 || placing_vehicle_ || vehicle_following_ ||
                       (hovered && !flying && DrivePointUnder(view, aspect, u, v));
  const bool props_took = PropsInPicture(list, view, aspect, u, v, hovered, flying,
                                         placing_ || following_ || lights_took || vehicles_took || over_actor || drawing,
                                         prop);
  if (props_took) click_taken = true;
  if (over_actor && !drawing && !flying && !placing_ && !following_ && !lights_took) mark_under_ = soldier;
  if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) mark_under_ = 0;
  // walk_tool.cpp and drive_tool.cpp: the points of walks and drives, and the clicks of the tool that is
  // on (the drive tool's first: while it draws, a click on a walk's point is a point of the drive).
  if (!placing_ && !following_ && !lights_took && !vehicles_took && !placing_vehicle_ && !vehicle_following_ && !props_took) {
    const bool took = drive_vehicle_ != 0
                          ? DriveInput(list, view, aspect, u, v, hovered, flying) || WalkInput(list, view, aspect, u, v, hovered, flying)
                          : WalkInput(list, view, aspect, u, v, hovered, flying) || DriveInput(list, view, aspect, u, v, hovered, flying);
    if (took) click_taken = true;
  }
  // A new actor being placed. Once his soldier is there the actor himself goes where the pointer is
  // on the ground, facing the camera, and a click puts him down; before that his outline shows the
  // place, and a click is where he comes to. One put down before he came is shown where until he
  // is there.
  if ((making_soldier_ || ask_when_free_) && !placing_ && !given_up_) DrawGhost(list, view, aspect, new_place_, new_degrees_ * 3.14159265f / 180.0f);
  if (placing_ && carrying_ != 0 &&
      std::none_of(doc_->shot().items.begin(), doc_->shot().items.end(),
                   [&](const Item& item) { return item.id == carrying_ && item.kind == ItemKind::Actor; })) {
    // An undo took him out of the film: the placing is over, and his soldier leaves the picture. Given
    // up as such, so the undo's cut of the gesture ends (core/film.h AbandonGesture).
    placing_ = false;
    carrying_ = 0;
    doc_->AbandonGesture(kPlaceGesture);
    host_->Recast();
  }
  if (placing_) {
    click_taken = true;   // no actor is picked or dragged meanwhile
    float place[3];
    bool grounded = false;
    const bool on = hovered && !flying && PlaceAt(view, aspect, u, v, GuessedGround(view), place, &grounded);
    const bool carried = carrying_ != 0;
    if (on) {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      const float degrees = DegreesOf(FacingToward(place, view.position));
      if (carried) {
        // Only when he would move or turn: a pointer at rest makes no edits.
        bool moves = true;
        bool turns = true;
        for (const Item& item : doc_->shot().items) {
          if (item.id != carrying_) continue;
          const float dx = item.position[0] - place[0], dy = item.position[1] - place[1], dz = item.position[2] - place[2];
          moves = !item.marked || dx * dx + dy * dy + dz * dz > 0.001f * 0.001f;
          const float turn = std::fabs(std::remainder(item.heading - degrees, 360.0f));
          turns = !item.faced || turn > 0.5f;
        }
        if (moves) MarkActor(carrying_, place, "Add actor", kPlaceGesture);
        if (turns) FaceActor(carrying_, degrees, "Add actor", kPlaceGesture);
        if (ImGui::IsItemActivated()) EndPlacing(true);
      } else {
        DrawGhost(list, view, aspect, place, FacingToward(place, view.position));
        if (ImGui::IsItemActivated()) {
          // Put down before he is there: this is where he comes to (FollowNewSoldier).
          for (int i = 0; i < 3; ++i) new_place_[i] = place[i];
          new_degrees_ = degrees;
          new_grounded_ = grounded;
          place_chosen_ = true;
          placing_ = false;
          Notify((placing_name_.empty() ? std::string("The new actor") : placing_name_) + " comes to that place.");
        }
      }
    }
    const std::string text = (placing_name_.empty() ? std::string("New actor") : placing_name_) +
                             (!carried ? " is on its way: click the ground where it is to stand (Esc gives up)"
                              : on || !hovered ? ": click to put it down (Esc gives up)"
                                               : ": point at the ground (Esc gives up)");
    const float width = TextWidth(fonts_.caption, text) + px(14);
    const ImVec2 chip_min(monitor_.x + px(10), monitor_.y + monitor_.h - fonts_.caption->FontSize - px(18));
    const ImVec2 chip_max(chip_min.x + width, chip_min.y + fonts_.caption->FontSize + px(8));
    Glass(list, chip_min, chip_max, px(4), 200);
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(chip_min.x + px(7), chip_min.y + px(4)), color::Accent(),
                  text.c_str());
  }
  if (following_) {
    if (flying) {
      drag_x_ += io.MousePos.x - follow_last_x_;   // flying turns the camera, not them
    } else if (io.MousePos.x != drag_x_ || drag_moved_) {
      const float turn = -(io.MousePos.x - drag_x_) / s_ * 0.5f;
      const char* label = drag_from_.size() > 1 ? "Turn actors" : "Turn actor";
      for (const DragFrom& from : drag_from_) FaceActor(from.id, from.degrees + turn, label, "turn-actors");
      drag_moved_ = true;
    }
    follow_last_x_ = io.MousePos.x;
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (hovered && !flying && ImGui::IsItemActivated()) {
      EndFollowing(true);
      click_taken = true;
    }
  }

  if (ImGui::IsItemActivated() && !flying && !click_taken) {
    const uint64_t hit = SoldierAt(view, aspect, u, v, candidates, kReach);
    const bool ctrl = io.KeyCtrl;
    if (!ctrl) vehicle_ = 0;
    if (hit) {
      const int id = static_cast<int>(hit);
      PickActor(id, ctrl);
      float origin[3];
      float feet[3];
      const Item* item = nullptr;
      for (const Item& one : doc_->shot().items) {
        if (one.id == id) item = &one;
      }
      // A drag moves the picked actors over the ground the pointer is on (the level plane at the
      // grabbed one's feet when the host has no ground to tell of), or, while turning (R), turns
      // each of them by as much as the pointer goes sideways.
      bool grounded = false;
      const bool grabbed = picks_.count(id) && item && ActorFeet(*item, feet) &&
                           (turning_ || PlaceAt(view, aspect, u, v, feet[1], origin, &grounded) ||
                            GroundAt(view, aspect, u, v, feet[1], kFarthest, origin));
      if (grabbed) {
        drag_from_.clear();
        for (const Item& one : doc_->shot().items) {
          DragFrom from;
          from.id = one.id;
          float radians = 0;
          if (!picks_.count(one.id) || !ActorFeet(one, from.position) || !ActorHeading(one, &radians)) continue;
          from.degrees = radians * 180.0f / 3.14159265f;
          for (int i = 0; i < 3; ++i) from.mark[i] = one.position[i];
          from.marked = one.marked;
          // On a vehicle it is dragged from where it sits.
          float sits[3];
          from.perched = one.perch != 0 && host_->StandsAt(one.id, sits, nullptr);
          if (from.perched) {
            for (int i = 0; i < 3; ++i) from.position[i] = sits[i];
          }
          drag_from_.push_back(from);
        }
        perch_vehicle_ = 0;
        perch_spot_.clear();
        if (!turning_) {
          for (int i = 0; i < 3; ++i) drag_origin_[i] = origin[i];
        }
        drag_x_ = io.MousePos.x;
        dragging_ = true;
        drag_moved_ = false;
      }
    } else if (!ctrl) {
      picks_.clear();
      actor_ = 0;
      actor_focus_ = false;
    }
  }
  if (dragging_ && turning_ && ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, px(3))) {
    // Half a degree a point of the pointer, to the right turns clockwise seen from above.
    const float turn = -(io.MousePos.x - drag_x_) / s_ * 0.5f;
    const char* label = drag_from_.size() > 1 ? "Turn actors" : "Turn actor";
    for (const DragFrom& from : drag_from_) FaceActor(from.id, from.degrees + turn, label, "turn-actors");
    drag_moved_ = true;
  }
  if (dragging_ && !turning_ && ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, px(3))) {
    float now[3];
    bool grounded = false;
    if (PlaceAt(view, aspect, u, v, drag_origin_[1], now, &grounded) ||
        GroundAt(view, aspect, u, v, drag_origin_[1], kFarthest, now)) {
      const float dx = now[0] - drag_origin_[0];
      const float dz = now[2] - drag_origin_[2];
      const float dy = now[1] - drag_origin_[1];   // the ground rises or falls under the pointer
      const char* label = drag_from_.size() > 1 ? "Move actors" : "Move actor";
      // One actor over a spot of one of the film's vehicles (core/car_perch.h): its hood, its roof... It goes there
      // when it is let go; until then its mark stays where it was.
      perch_vehicle_ = 0;
      perch_spot_.clear();
      if (drag_from_.size() == 1 && host_->CanPerch()) {
        const float near[3] = {drag_from_.front().position[0] + dx, drag_from_.front().position[1] + dy, drag_from_.front().position[2] + dz};
        PerchSpotUnder(list, view, aspect, near, &perch_vehicle_, &perch_spot_, &perch_spot_name_);
      }
      for (const DragFrom& from : drag_from_) {
        if (perch_vehicle_ != 0) break;
        // With others, one on a vehicle stays there: only one dragged alone comes off it.
        if (from.perched && drag_from_.size() > 1) continue;
        float to[3] = {from.position[0] + dx, from.position[1] + dy, from.position[2] + dz};
        // Each one stands on the floor under where it goes.
        float floor = 0;
        if (FloorUnder(to, &floor)) to[1] = floor;
        MarkActor(from.id, to, label, "drag-actors");
      }
      drag_moved_ = true;
    }
  }
  if (dragging_ && !ImGui::IsItemActive()) {
    dragging_ = false;
    if (drag_moved_ && perch_vehicle_ != 0 && drag_from_.size() == 1) {
      // Onto the spot: its mark back where it was (off the vehicle again it stands there), in the same undo step.
      const DragFrom& from = drag_from_.front();
      std::string actor_name;
      for (const Item& one : doc_->shot().items) {
        if (one.id == from.id) actor_name = one.name;
      }
      if (from.marked) MarkActor(from.id, from.mark, "Move actor", "drag-actors");
      if (PerchActor(doc_, from.id, perch_vehicle_, perch_spot_, "drag-actors")) {
        std::string spot = perch_spot_name_;
        if (!spot.empty() && spot[0] >= 'A' && spot[0] <= 'Z') spot[0] = static_cast<char>(spot[0] - 'A' + 'a');
        Notify(actor_name + ": " + spot + ".");
      }
    } else if (drag_moved_ && !turning_ && drag_from_.size() == 1 && drag_from_.front().perched) {
      // Dragged off its vehicle: on foot where it was let go.
      PerchActor(doc_, drag_from_.front().id, 0, std::string(), "drag-actors");
    }
    perch_vehicle_ = 0;
    perch_spot_.clear();
    if (drag_moved_) doc_->EndGesture();
  }
  if (hovered && !dragging_ && !flying && !placing_ && !lights_took) {
    const uint64_t over = SoldierAt(view, aspect, u, v, candidates, kReach);
    if (over) {
      ImGui::SetMouseCursor(turning_ ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
      for (const Item& item : doc_->shot().items) {
        if (item.id != static_cast<int>(over)) continue;
        Tooltip(item.name + (turning_ ? ": drag sideways to turn, Ctrl+click to pick more, Ctrl+right-click for " + item.name + "'s menu"
                                      : ": drag to move, Ctrl+click to pick more, Ctrl+right-click for " + item.name + "'s menu"),
                {});
      }
    }
  }
  // Ctrl+right click on an actor opens his menu (actor_menu.cpp): a
  // right press let go at once where it began. Held or moved it was the free camera's flight, as
  // everywhere in the picture, and opens nothing. The walk tool's right click ends the walk instead, and
  // the drive tool's the drive.
  if (hovered && io.KeyCtrl && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !placing_ && !following_ && walk_actor_ == 0 &&
      drive_vehicle_ == 0) {
    right_press_actor_ = static_cast<int>(SoldierAt(view, aspect, u, v, candidates, kReach));
    right_press_at_ = ImGui::GetTime();
  }
  if (right_press_actor_ != 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
    const float still = px(5);
    if (hovered && !flying && ImGui::IsMousePosValid() && ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
        ImGui::GetTime() - right_press_at_ <= 0.35 && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] <= still * still) {
      OpenActorMenu(right_press_actor_, io.MousePos);
    }
    right_press_actor_ = 0;
  }
  if (dragging_ && turning_) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
  // While R turns the actors, a chip in the picture's corner says so.
  if (turning_ && !candidates.empty()) {
    const std::string text = following_ ? "Turning with the mouse (R or a click keeps it, Esc puts it back)"
                                        : "Turning (R to move)";
    const float width = TextWidth(fonts_.caption, text) + px(14);
    const ImVec2 chip_min(monitor_.x + px(10), monitor_.y + monitor_.h - fonts_.caption->FontSize - px(18));
    const ImVec2 chip_max(chip_min.x + width, chip_min.y + fonts_.caption->FontSize + px(8));
    Glass(list, chip_min, chip_max, px(4), 200);
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(chip_min.x + px(7), chip_min.y + px(4)), color::Accent(),
                  text.c_str());
  }
  list->PopClipRect();
}

void DirectorUi::DrawGhost(ImDrawList* list, const CameraView& view, float aspect, const float feet[3], float heading) {
  LayMark(0, RingMark(feet, kActorRing, heading), MarkState::Picked);
  DrawFigure(list, view, aspect, feet);
}

// What an export's card says before its first view; then ExportWaitText (core/scene_arrival.h).
constexpr char kThrowsText[] = "Waiting for the last thrown weapon to go out...";

// While a video is written the editor waits behind a panel that says how far it is: the camera is
// the exporter's, frame after frame.
void DirectorUi::DrawVideoProgress() {
  if (DrawQueueProgress()) return;   // render_queue_ui.cpp
  const VideoNow video = host_->VideoState();
  if (video.serial != video_serial_) {
    video_serial_ = video.serial;
    if (!video.note.empty() && !video.queued) Notify(video.note, video.failed || !video.no_layers.empty() ? 2 : 1);
  }
  if (!video.busy) return;
  const int fps = std::max(1, video.fps > 0 ? video.fps : doc_->film().fps);
  std::string count = std::string("Getting ready...");
  if (video.throws) {
    count = kThrowsText;
  } else if (video.settling) {
    count = ExportWaitText(video.loading, host_->Arrival());
  } else if (video.sound) {
    count = Format("%.1f s", video.sound_seconds) + " of " + Format("%.1f s", video.sound_of);
  } else if (video.frames > 0) {
    count = "Frame " + std::to_string(video.frame) + " of " + std::to_string(video.frames) + ", " +
            Format("%.1f s", static_cast<double>(video.frames) / fps) + " of video";
    if (video.frame > 0) count += ", about " + Format("%.0f s", std::max(1.0, video.seconds_left)) + " left";
  }
  const float share = video.sound ? static_cast<float>(video.sound_seconds / std::max(0.1, video.sound_of))
                      : video.frames > 0 ? static_cast<float>(video.frame) / static_cast<float>(video.frames) : 0.0f;
  const char* title = video.sound ? "Recording the film's sound" : video.layers ? "Exporting its layers" : video.png ? "Exporting the frames" : "Exporting the video";
  if (ProgressCard("##video-progress", title, count, share)) host_->CancelVideo();
}

// A still made of many frames, or whose view has yet to settle, takes seconds to half a minute: said while it does,
// and the camera kept from being flown out of it.
void DirectorUi::DrawStillProgress() {
  const StillNow still = host_->StillState();
  still_busy_ = still.busy ? still_busy_ + ImGui::GetIO().DeltaTime : 0;
  if (still_busy_ < 0.4f) return;   // most of one frame are done by then
  std::string count = still.settling ? ExportWaitText(still.loading, host_->Arrival()) : std::string("Reading the picture...");
  float share = 0;
  if (!still.settling && still.steps > 1) {
    const int done = std::min(still.done, still.steps);
    share = static_cast<float>(done) / static_cast<float>(still.steps);
    count = done < still.steps ? "Frame " + std::to_string(done + 1) + " of the " + std::to_string(still.steps) + " it is made of"
                               : std::string("Saving...");
  }
  if (ProgressCard("##still-progress", "Taking the still", count, share)) host_->CancelStill();
}

bool DirectorUi::ProgressCard(const char* id, const char* title, const std::string& line, float share, const char* end) {
  const Rect panel = BeginDialog(id, px(420), px(170));
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float x = panel.x + px(22);
  const float width = panel.w - px(44);
  list->AddText(fonts_.title, fonts_.title->FontSize, ImVec2(x, panel.y + px(18)), color::kText, title);
  DrawTextFit(list, fonts_.caption, ImVec2(x, panel.y + px(50)), width, color::kTextDim, line);
  // How far it is: a well that fills in the accent.
  const ImVec2 bar_min(x, panel.y + px(76));
  const ImVec2 bar_max(x + width, panel.y + px(88));
  Recessed(list, bar_min, bar_max, px(6), color::kInset);
  if (share > 0) {
    const ImVec2 fill_max(bar_min.x + std::max(px(12), (bar_max.x - bar_min.x) * std::min(1.0f, share)), bar_max.y);
    FillV(list, ImVec2(bar_min.x + Pixel(), bar_min.y + Pixel()), ImVec2(fill_max.x - Pixel(), fill_max.y - Pixel()),
          color::Accent(), Shade(color::Accent(), 0.78f), px(5));
  }
  if (host_->HasWindow() && DialogButton("Minimize", ImVec2(x, panel.bottom() - px(50)), DialogButtonWidth("Minimize"), 0))
    host_->Window(WindowAct::Minimise);
  const float button = DialogButtonWidth(end);
  const ImVec2 cancel_at(panel.right() - px(22) - button, panel.bottom() - px(50));
  if (record_boxes_) boxes_["progress-cancel"] = Rect{cancel_at.x, cancel_at.y, button, px(32)};
  const bool cancel = DialogButton(end, cancel_at, button, 0);
  ImGui::End();
  return cancel;
}

void DirectorUi::TrackPlayheadUndo() {
  if (!doc_ || ui_undo_applying_) return;
  const uint64_t film = doc_->serial();
  const int shot = doc_->shot_index();
  if (film != ui_undo_film_ || shot != ui_undo_shot_) {
    ui_undo_.clear();
    ui_redo_.clear();
    ui_undo_film_ = film;
    ui_undo_shot_ = shot;
    ui_undo_rev_ = doc_->revision();
    ui_undo_playhead_ = doc_->playhead();
    ui_undo_scrub_ = false;
    return;
  }
  const uint64_t rev = doc_->revision();
  const int ph = doc_->playhead();
  if (rev != ui_undo_rev_) {
    ui_undo_.push_back(UiUndoStep{false, 0, 0});
    if (ui_undo_.size() > 256) ui_undo_.erase(ui_undo_.begin());
    ui_redo_.clear();
    ui_undo_rev_ = rev;
    ui_undo_playhead_ = ph;
    ui_undo_scrub_ = false;
    return;
  }
  if (doc_->playing()) {
    ui_undo_playhead_ = ph;
    ui_undo_scrub_ = false;
    return;
  }
  if (ph != ui_undo_playhead_) {
    if (scrubbing_ && ui_undo_scrub_ && !ui_undo_.empty() && ui_undo_.back().playhead) {
      ui_undo_.back().after = ph;
    } else {
      ui_undo_.push_back(UiUndoStep{true, ui_undo_playhead_, ph});
      if (ui_undo_.size() > 256) ui_undo_.erase(ui_undo_.begin());
      ui_redo_.clear();
    }
    ui_undo_playhead_ = ph;
    ui_undo_scrub_ = scrubbing_;
  } else if (!scrubbing_) {
    ui_undo_scrub_ = false;
  }
}

void DirectorUi::SyncPlayheadUndo() {
  if (!doc_) return;
  ui_undo_playhead_ = doc_->playhead();
  ui_undo_scrub_ = false;
}

bool DirectorUi::CanUndoAny() const {
  return (!ui_undo_.empty() && ui_undo_.back().playhead) || doc_->CanUndo();
}

bool DirectorUi::CanRedoAny() const {
  return (!ui_redo_.empty() && ui_redo_.back().playhead) || doc_->CanRedo();
}

std::string DirectorUi::UndoLabelAny() const {
  if (!ui_undo_.empty() && ui_undo_.back().playhead) return "Move playhead";
  return doc_->UndoLabel();
}

std::string DirectorUi::RedoLabelAny() const {
  if (!ui_redo_.empty() && ui_redo_.back().playhead) return "Move playhead";
  return doc_->RedoLabel();
}

void DirectorUi::Advance(float dt) {
  if (in_->own_clock) doc_->Advance(dt);
  for (Toast& toast : toasts_) toast.age += dt;
  toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(), [](const Toast& t) { return t.age > ToastSeconds(t.text); }),
                toasts_.end());
}

void DirectorUi::HandleShortcuts() {
  ImGuiIO& io = ImGui::GetIO();
  // A video being written has the editor to itself: Esc ends it, and nothing else is run.
  const auto queue = host_->Queue();
  if (host_->VideoState().busy || (queue && queue->running)) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) host_->CancelVideo();
    return;
  }
  // So has a still, for as long as its card is up.
  if (still_busy_ >= 0.4f) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) host_->CancelStill();
    return;
  }
  // A take recorded with the editor shown: the keys are the game's (the host gives the editor none then).
  if (in_->recording) return;
  // So has the catalog, whose keys are its own (DrawCatalog), and the vehicle picker.
  if (catalog_open_ || vehicle_picker_open_ || props_.picker_open) return;
  // Record's question: Esc records nothing (Enter is its Hide director, DrawRecordQuestion).
  if (record_question_.open) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) record_question_ = RecordQuestion{};
    return;
  }
  if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
    if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
      // A menu is open (the top bar's, an actor's, Played by's list): Esc closes it, and does nothing
      // else (regression, 2026-12-09: Esc left an open menu up and acted behind it).
      ImGui::ClosePopupToLevel(0, true);
    } else if (placing_) {
      EndPlacing(false);
    } else if (placing_vehicle_) {
      EndPlacingVehicle(false);   // vehicles_ui.cpp
    } else if (vehicle_following_) {
      EndVehicleFollowing(false);
    } else if (props_.placing) {
      EndPlacingProp(false);   // props_ui.cpp
    } else if (props_.following) {
      EndPropFollowing(false);
    } else if (light_following_ != 0) {
      EndLightFollowing(false);
    } else if (following_) {
      EndFollowing(false);
    } else if (drive_vehicle_ != 0) {
      EndDriveTool(false);   // drive_tool.cpp: the drive being drawn is given up whole
    } else if (walk_actor_ != 0) {
      EndWalkTool();   // walk_tool.cpp: the walk drawn so far stays
    } else if (close_question_) {
      close_question_ = false;
    } else if (unsaved_question_) {
      unsaved_question_ = false;
      open_path_.clear();
    } else if (ScenesEscape()) {   // scenes_ui.cpp: its question, or what is searched for
    } else if (film_dialog_ != FilmDialog::None) {
      after_save_ = AfterSave::Nothing;
      open_path_.clear();
      CloseFilmDialog();
    } else if (!capturing_key_.empty()) {
      // Esc can never be a key of its own: it gives up waiting for one.
      StopCapture();
    } else if (settings_window_open_) {
      settings_window_open_ = false;
    } else if (palette_open_) {
      palette_open_ = false;
    } else if (shortcuts_open_) {
      shortcuts_open_ = false;
    } else if (places_open_) {
      ClosePlaces();   // places_ui.cpp: and nothing behind it
    } else if (export_open_ || still_open_ || queue_open_) {
      // While one of its fields has the keyboard, Esc only lets go of it.
      if (!io.WantTextInput) export_open_ = still_open_ = queue_open_ = false;
    } else if (flown_light_ != 0) {
      EndLightFlight();   // light_flight_ui.cpp: after the windows over it
    } else if (move_panel_.open) {
      if (!io.WantTextInput) EndMovePanel(false);   // camera_moves_ui.cpp: the move is taken out again
    } else if (panels_.clean) {
      ShowOnlyPicture(false);   // before the windows that are away with the panels
    } else if (keep_pose_open_) {
      keep_pose_open_ = false;   // actor_menu.cpp: the small windows of an actor's menu, the last opened first
    } else if (time_open_) {
      time_open_ = false;
    } else if (!popouts_.empty() && !io.WantTextInput) {
      // The window of its own opened last closes. While the browser's or the store's search has the
      // keyboard, Esc only lets go of it.
      const Knob front = popouts_.back();
      if (front == Knob::Count) {
        browser_open_ = false;
      } else if (front == kStoreWindow) {
        CloseWardrobe();   // wardrobe_ui.cpp: an actor at the store comes back with it
      } else {
        settings_open_[static_cast<size_t>(front)] = false;
      }
      NotePopOut(front, false);
    } else if (turning_ && !dragging_ && !vehicle_dragged_ && !props_.dragged) {
      // Not halfway through a drag that turns: it would go on as one that moves.
      turning_ = false;
      Notify("Moving: drag an actor to move the picked ones.");
    } else if (!picks_.empty() || actor_ != 0) {
      picks_.clear();
      actor_ = 0;
      actor_focus_ = false;
      clip_item_ = 0;
      clip_index_ = -1;
      clip_last_ = -1;
      clip_focus_ = false;
    }
    return;
  }
  // The palette, the questions, the film's dialogs and a key being read for Settings own the
  // keyboard while they are up.
  if (palette_open_ || close_question_ || unsaved_question_ || film_dialog_ != FilmDialog::None ||
      !capturing_key_.empty()) {
    return;
  }
  // A key just given to a binding does nothing more until it has been let go of.
  if (captured_vk_ != 0) {
    const int button = ImGuiMouseButtonOfVk(captured_vk_);
    const ImGuiKey key = ImGuiKeyOfVk(captured_vk_);
    if (button >= 0 ? ImGui::IsMouseDown(button) : key != ImGuiKey_None && ImGui::IsKeyDown(key)) return;
    captured_vk_ = 0;
  }
  for (const Action& action : actions_) {
    if (shortcuts_open_ && action.id != "shortcuts") continue;
    for (const Chord& chord : action.chords) {
      // Typing in a field: letters are letters, and Ctrl+C, Ctrl+V, Ctrl+Z and the like edit the text
      // (core/keymap.h FieldKeepsChord).
      if (io.WantTextInput && FieldKeepsChord(chord)) continue;
      if (ChordPressed(chord, action.repeat)) {
        action.run();
        return;
      }
    }
  }
}

// --- building blocks -------------------------------------------------------------------------

float DirectorUi::KeyCap(ImDrawList* list, ImVec2 pos, const std::string& text, bool draw, bool low) {
  const float pad = px(6);
  // A low key gives its letters about as much room as a full one, on a shallower skirt.
  const float face = fonts_.caption->FontSize + (low ? px(3) : px(4));
  const float skirt = low ? px(1) : px(2);   // how far the skirt shows under the face
  // How far the letters sit below the face's top edge: a low key centres them.
  const float drop = low ? std::round((face - fonts_.caption->FontSize) * 0.5f) : px(2);
  const float width = TextWidth(fonts_.caption, text) + pad * 2;
  if (draw) {
    const ImVec2 max(pos.x + width, pos.y + face);
    // A key seen from the front: its skirt shows under the cap.
    list->AddRectFilled(ImVec2(pos.x, pos.y + skirt), ImVec2(max.x, max.y + skirt), color::kSeam, px(4));
    Raised(list, pos, max, px(4), Hex(0x4C4C4C), Hex(0x393939));
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(pos.x + pad, pos.y + drop), color::kText,
                  text.c_str());
  }
  return width;
}

float DirectorUi::KeyCapHeight(bool low) const {
  return fonts_.caption->FontSize + (low ? px(3) + px(1) : px(4) + px(2));
}

float DirectorUi::Eased(ImGuiID id, float target, float seconds) {
  auto [it, fresh] = motions_.try_emplace(id);
  Motion& motion = it->second;
  // A control that was not drawn in the frame before (a page coming back, a window opening)
  // shows its state at once: only what changes in front of the person moves.
  const bool steady = !fresh && motion.frame == motion_frame_ - 1;
  motion.frame = motion_frame_;
  if (!steady || !settings_.motion) {
    motion.value = target;
    return target;
  }
  motion.value = Approach(motion.value, target, in_ ? in_->dt : 0.0f, seconds);
  return motion.value;
}

DirectorUi::KeyLane DirectorUi::LaneOfKeys(const char* where, int keys) {
  KeyLane lane;
  lane.keys = keys;
  lane.id = ImHashData(&keys, sizeof(keys), ImHashStr(where));
  auto [it, fresh] = motions_.try_emplace(lane.id);
  lane.steady = !fresh && it->second.frame == motion_frame_ - 1;
  it->second.frame = motion_frame_;
  return lane;
}

KeyLook DirectorUi::LookOfKey(const KeyLane& lane, int frame, bool hovered, bool picked, bool at_once) {
  KeyLook look;
  look.picked = picked;
  if (settings_.motion) look.flash = KeyFlashAt(key_watch_.Since(lane.keys, frame));
  const float target = KeySize(hovered, picked);
  // Of thousands of keys only the few that are not at rest are kept.
  if (target == kKeyAtRest && key_sizes_.empty()) return look;
  const ImGuiID id = ImHashData(&frame, sizeof(frame), lane.id);
  const auto kept = key_sizes_.find(id);
  const float before = kept != key_sizes_.end() && kept->second.frame == motion_frame_ - 1 ? kept->second.value : kKeyAtRest;
  const bool moves = settings_.motion && lane.steady && !at_once;
  look.size = moves ? Approach(before, target, in_ ? in_->dt : 0.0f, kKeySizeSeconds) : target;
  if (look.size != kKeyAtRest) {
    key_sizes_[id] = {look.size, motion_frame_};
  } else if (kept != key_sizes_.end()) {
    key_sizes_.erase(kept);
  }
  return look;
}

namespace {

// How long the wheel's glide takes to come most of the way (Approach).
constexpr float kScrollSeconds = 0.14f;

}  // namespace

void DirectorUi::SmoothScrolling() {
  ImGuiContext& g = *GImGui;
  ImGuiWindow* window = g.CurrentWindow;
  if (!window) return;
  auto [it, fresh] = smooth_scrolls_.try_emplace(window->ID);
  SmoothScroll& scroll = it->second;
  const float now = window->Scroll.y;
  const bool steady = !fresh && scroll.frame == motion_frame_ - 1;
  scroll.frame = motion_frame_;
  // New, back after a while, or moved by something else (its scroll bar, a jump to a row): it is where it is.
  // ImGui puts a scroll on whole pixels, so what was set comes back up to a pixel lower.
  if (!steady || std::fabs(now - scroll.set) > 1.5f) scroll.shown = scroll.target = now;
  const ImGuiIO& io = g.IO;
  // The window the wheel scrolls this frame, when it is one of the lists that scroll smoothly: the one under
  // the pointer (or the one ImGui keeps the wheel on for a moment), else the nearest one around it that can
  // scroll. None when one that ImGui scrolls itself comes first, or none can.
  const auto wheel_window = [&]() -> ImGuiWindow* {
    for (ImGuiWindow* at = g.WheelingWindow ? g.WheelingWindow : g.HoveredWindow; at; at = at->ParentWindow) {
      const bool scrolls = at->ScrollMax.y > 0.0f;
      if (scrolls && smooth_scrolls_.count(at->ID) != 0) return at;
      if (scrolls && !(at->Flags & ImGuiWindowFlags_NoScrollWithMouse)) return nullptr;
      if (!(at->Flags & ImGuiWindowFlags_ChildWindow)) return nullptr;
    }
    return nullptr;
  };
  if (io.MouseWheel != 0.0f && !io.KeyCtrl && wheel_window() == window) {
    // As far a notch as ImGui's own: five lines, at most two thirds of what is in view.
    const float step = std::floor(std::min(5.0f * window->CalcFontSize(), window->InnerRect.GetHeight() * 0.67f));
    scroll.target -= io.MouseWheel * step;
  }
  scroll.target = std::max(0.0f, std::min(scroll.target, std::max(0.0f, window->ScrollMax.y)));
  // A frame that takes no time (the lab's scripted steps) is there at once.
  scroll.shown = settings_.motion && in_ && in_->dt > 0 ? Approach(scroll.shown, scroll.target, in_->dt, kScrollSeconds) : scroll.target;
  if (std::fabs(scroll.target - scroll.shown) < 0.5f) scroll.shown = scroll.target;
  if (std::fabs(scroll.shown - now) >= 0.5f) ImGui::SetScrollY(scroll.shown);
  scroll.set = scroll.shown;
}

void DirectorUi::ForgetOldMotions() {
  for (auto it = smooth_scrolls_.begin(); it != smooth_scrolls_.end();) {
    if (motion_frame_ - it->second.frame > 2) {
      it = smooth_scrolls_.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = motions_.begin(); it != motions_.end();) {
    if (motion_frame_ - it->second.frame > 2) {
      it = motions_.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = key_sizes_.begin(); it != key_sizes_.end();) {
    if (motion_frame_ - it->second.frame > 2) {
      it = key_sizes_.erase(it);
    } else {
      ++it;
    }
  }
}
void DirectorUi::Tooltip(const std::string& text, const std::string& shortcut) {
  if (GImGui->HoveredIdTimer < 0.45f) return;   // not while the pointer is just passing
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(10), px(7)));
  ImGui::BeginTooltip();
  // A long one is folded into lines a person can read, rather than one across the whole window.
  ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + px(400));
  ImGui::TextUnformatted(text.c_str());
  ImGui::PopTextWrapPos();
  if (!shortcut.empty()) {
    ImGui::SameLine(0, px(10));
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float width = KeyCap(ImGui::GetWindowDrawList(), at, shortcut);
    ImGui::Dummy(ImVec2(width, fonts_.caption->FontSize + px(6)));
  }
  ImGui::EndTooltip();
  ImGui::PopStyleVar();
}

// An icon on its own: nothing behind it until the pointer is over it, then a button face.
bool DirectorUi::IconButton(const char* id, Icon icon, ImVec2 pos, float size, const std::string& tip,
                            const std::string& shortcut, bool active, ImU32 tint) {
  ImGui::SetCursorScreenPos(pos);
  ImGui::PushID(id);
  const bool clicked = ImGui::InvisibleButton("##button", ImVec2(size, size));
  const bool hovered = ImGui::IsItemHovered();
  const bool held = ImGui::IsItemActive();
  // The face fades in under the pointer and out after it; a press shows at once.
  const float lit = Eased(ImGui::GetItemID(), hovered || held ? 1.0f : 0.0f, 0.1f);
  ImDrawList* list = ImGui::GetWindowDrawList();
  if (held) {
    ButtonFace(list, pos, ImVec2(pos.x + size, pos.y + size), px(5), Face::Held);
  } else if (lit > 0.004f) {
    const int first = list->VtxBuffer.Size;
    ButtonFace(list, pos, ImVec2(pos.x + size, pos.y + size), px(5), Face::Hover);
    Fade(list, first, lit);
  }
  const ImU32 colour = tint ? tint : Blend(active ? color::kText : color::kTextDim, color::kText, lit);
  DrawIcon(list, icon, ImVec2(pos.x + size * 0.5f, pos.y + size * 0.5f + (held ? Pixel() : 0.0f)),
           std::round(size * 0.64f), colour);
  if (hovered && !tip.empty()) Tooltip(tip, shortcut);
  ImGui::PopID();
  return clicked;
}

bool DirectorUi::ActionButton(const char* action_id, Icon icon, ImVec2 pos, float size, bool active,
                              ImU32 tint) {
  const Action* action = FindAction(action_id);
  if (!action) return false;
  const bool clicked = IconButton(action_id, icon, pos, size, action->title, ShortcutText(*action), active, tint);
  if (clicked) action->run();
  return clicked;
}

// Buttons that belong together share one raised face, split by seams. Returns its width.
float DirectorUi::ButtonGroup(ImVec2 pos, float cell, float height, const GroupButton* buttons, int count,
                              bool shallow) {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float seam = Pixel();
  const float width = cell * static_cast<float>(count) - seam * static_cast<float>(count - 1);
  if (shallow) {
    SoftShadow(list, pos, ImVec2(pos.x + width, pos.y + height), px(3), px(1), 78);
  } else {
    SoftShadow(list, pos, ImVec2(pos.x + width, pos.y + height), px(6), px(2.5f), 85);
  }
  for (int i = 0; i < count; ++i) {
    const GroupButton& button = buttons[i];
    const Action* action = FindAction(button.action);
    if (!action) continue;
    const ImVec2 min(pos.x + (cell - seam) * static_cast<float>(i), pos.y);
    const ImVec2 max(min.x + cell, pos.y + height);
    ImGui::SetCursorScreenPos(min);
    ImGui::PushID(button.action);
    const bool clicked = ImGui::InvisibleButton("##cell", ImVec2(cell, height));
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    const float lit = Eased(ImGui::GetItemID(), hovered ? 1.0f : 0.0f, 0.1f);
    ImGui::PopID();
    const ImDrawFlags corners = count == 1   ? ImDrawFlags_RoundCornersAll
                                : i == 0     ? ImDrawFlags_RoundCornersLeft
                                : i == count - 1 ? ImDrawFlags_RoundCornersRight
                                                 : ImDrawFlags_RoundCornersNone;
    const bool latched = button.on;
    if (held || latched) {
      ButtonFace(list, min, max, px(6), held ? Face::Held : Face::On, corners);
    } else {
      ButtonFaceLit(list, min, max, px(6), lit, corners);
    }
    const ImVec2 center(min.x + cell * 0.5f, min.y + height * 0.5f + (held ? seam : 0.0f));
    const ImU32 colour = !button.enabled ? color::kLineStrong
                         : latched       ? color::kText
                         : button.toggle ? Blend(color::kTextFaint, color::kText, lit)
                                         : Blend(Hex(0xC6C6C6), color::kText, lit);
    if (button.label) {
      ImFont* font = fonts_.caption;
      const ImVec2 size = font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, button.label);
      list->AddText(font, font->FontSize, ImVec2(std::round(center.x - size.x * 0.5f), std::round(center.y - size.y * 0.5f)),
                    latched ? color::Accent() : colour, button.label);
    } else {
      // In the top bar's small cells the usual size left the panel icons as three alike boxes
      // (review, 2026-12-07).
      DrawIcon(list, button.icon, center, std::round(height * (shallow ? 0.8f : 0.6f)), colour);
    }
    if (hovered) Tooltip(action->title, ShortcutText(*action));
    if (clicked && button.enabled) action->run();
  }
  return width;
}

// The plate under a row of a list: raised when it is the selection, a tint under the pointer.
void DirectorUi::RowPlate(ImDrawList* list, ImVec2 min, ImVec2 max, bool selected, bool hovered) {
  if (selected) {
    SoftShadow(list, min, max, px(5), px(2.5f), 72);
    Raised(list, min, max, px(5), Hex(0x424242), Hex(0x353535));
  } else if (hovered) {
    list->AddRectFilled(min, max, color::kRaised, px(5));
  }
}

// --- frame -----------------------------------------------------------------------------------

void DirectorUi::TogglePhoneTake() {
  if (phone_take_.active()) {
    doc_->Stop();
    return;
  }
  if (phone_take_.armed()) {
    if (ExportInTheWay()) return;
    doc_->PlayRange(doc_->playhead(), doc_->shot().length - 1);
    return;
  }
  const Item* camera = Camera();
  CameraView view;
  if (!camera || !host_->PhoneLens(&view) || export_open_) {
    Notify("Close export and select a camera to record a phone take.", 2);
    return;
  }
  if (!phone_take_.Arm(*doc_, *camera)) {
    Notify("Stop cinematic playback, unfreeze the film and move to the start of your shot.", 2);
    return;
  }
  through_for_player_view_ = false;
  Notify("Phone ready. Frame the start with right mouse and WASD, then press Space to record.");
}

void DirectorUi::SamplePhoneTake() {
  if (!phone_take_.Matches(*doc_)) return;
  CameraView lens;
  if (host_->PhoneLens(&lens)) phone_take_.Tick(*doc_, lens);
}

void DirectorUi::Frame(const FrameInput& input) {
  in_ = &input;
  if (phone_take_.armed() && !phone_take_.Matches(*doc_)) phone_take_.Cancel();
  if (phone_take_.active() && (!doc_->playing() || !phone_take_.Matches(*doc_))) {
    SamplePhoneTake();
    const int take = phone_take_.Finish(*doc_);
    if (take) {
      PickCamera(take);
      page_ = Page::Camera;
      Notify("Phone take saved. Export now or close the dialog to preview.", 1);
      OpenExportDialog();
    } else {
      Notify("Phone take ended without enough camera samples.", 2);
    }
  }
  scrubbing_ = false;
  doc_->KeepClipsToTheEnd();   // a scene lasting to the end grows with the film
  EndPlayerViewLook();
  if (input.recording && !was_recording_) LetGoForATake();   // record_question.cpp
  was_recording_ = input.recording;
  // Only collect film footage while looking through an authored camera.
  // Skip the first frame after a lens change or seek (still the old view).
  const Item* lens = (doc_->looking_through() || (doc_->playing() && doc_->cinematic())) ? Camera() : nullptr;
  const int id = lens && !lens->keys.empty() ? lens->id : 0;
  const int fps = std::max(1, doc_->film().fps);
  const int frame = doc_->playhead();
  seek_preview_ = -1;
  // Only a fixed path view can reuse an exposure. Keep following a manual
  // adjustment after the mouse is released, until the next seek.
  if (id != previous_lens_ || frame != previous_frame_) manual_view_ = false;
  if (input.steering) manual_view_ = true;
  const bool preview = !input.recording && input.effects_pending && id && !manual_view_ && !panels_.clean;
  if (preview && input.path_frames && input.path_sheet) {
    // At faster playback the sheet can have gaps. Bound any temporary
    // preview by the nearest bursts, even when two vehicles go up together.
    int first = 0, last = frame + fps;
    for (const auto& item : doc_->shot().items) {
      if (item.hidden || item.kind != ItemKind::Vehicle || item.kit.empty()) continue;
      const int cue = FirstExplodeFrame(item.cues);
      if (cue <= frame) first = std::max(first, cue);
      else last = std::min(last, cue - 1);
    }
    seek_preview_ = input.path_frames->Find({doc_->serial(), doc_->revision(), doc_->shot_index(), id, frame},
                                            fps / 15, first, last);
  }
  if (input.retain_picture) *input.retain_picture = preview && !ImGui::IsMouseDown(0);
  // A take being recorded is the game's own view, never a path's.
  if (!input.recording && !input.effects_pending && !manual_view_ && input.path_frames && id && id == previous_lens_ &&
      std::abs(frame - previous_frame_) <= (doc_->playing() ? std::max(1, fps / 5) : 0)) {
    input.path_frames->Request({doc_->serial(), doc_->revision(), doc_->shot_index(), id, frame}, fps,
                               doc_->playing(), input.near_explosion);
  }
  previous_lens_ = id;
  previous_frame_ = frame;
  ++motion_frame_;
  if ((motion_frame_ & 255) == 0) ForgetOldMotions();
  s_ = input.scale;
  SetPixel(input.scale);
  typing_ = ImGui::GetIO().WantTextInput;
  if (record_boxes_) boxes_.clear();
  else boxes_.scenes_list = Rect{};
  RefreshActors();
  FollowNewSoldier();
  {
    const StillNow still = host_->StillState();
    if (still.serial != still_serial_) {
      still_serial_ = still.serial;
      if (!still.note.empty()) Notify(still.note, still.failed || still.partly ? 2 : still.path.empty() ? 0 : 1);
    }
  }
  window_ = host_->HasWindow() ? host_->WindowState() : WindowNow{};
  FollowSettings();
  if (!workspace_drag_) {
    const Shot& current = doc_->shot();
    settings_.video.range = current.capture_whole ? ExportRange::WholeFilm :
                            current.capture_in >= 0 ? ExportRange::Custom : ExportRange::CameraKeys;
    settings_.video.in = std::max(0, current.capture_in);
    settings_.video.out = current.capture_out >= 0 ? current.capture_out : current.length - 1;
  }
  SyncWorkspaceLoop();
  SetAccent(settings_.accent);
  Advance(input.dt);
  TrackPlayheadUndo();
  SayWhatPlayWaitsFor();
  HandleShortcuts();
  KeepLightFlight();   // light_flight_ui.cpp
  // After the shortcuts, which rest while a key is awaited: the key read here is not also run.
  ReadCapturedKey();
  FollowOnlyPicture();
  FollowKeyPicks();   // an undo or a removed camera may have taken picked keys away
  key_watch_.Follow(*doc_, input.dt, settings_.motion);
  // A click anywhere but on an actor (or on the Actor page) gives Delete back to the camera's keys;
  // picking an actor in the drawing below takes it again. The picked keys keep it the same way
  // through a click on the Camera page, where their ease is chosen.
  if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    const ImVec2 at = ImGui::GetIO().MousePos;
    const Rect& right = layout_.right;
    const bool on_page = at.x >= right.x && at.x < right.x + right.w && at.y >= right.y && at.y < right.y + right.h;
    if (!(on_page && page_ == Page::Actor)) actor_focus_ = false;
    if (!(on_page && page_ == Page::Vehicle)) vehicle_focus_ = false;   // a click on one takes it again below
    if (!(on_page && page_ == Page::Vehicle)) drive_focus_ = false;     // so does a click on a drive's point or bar
    if (!(on_page && page_ == Page::Vehicle)) cue_focus_ = false;
    if (!(on_page && page_ == Page::Prop)) props_.focus = false;
    if (!(on_page && page_ == Page::Look)) overlays_.focus = false;
    if (!(on_page && page_ == Page::Camera)) key_focus_ = false;
    // The graph's ease buttons, its names and a key's own menu are about its picked keys.
    const Rect& foot = layout_.timeline;
    const bool at_graph = graph_open_ && at.x >= foot.x && at.x < foot.right() && at.y >= foot.y && at.y < foot.bottom();
    if (!at_graph && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) graph_focus_ = false;
    clip_focus_ = false;   // a click on a clip of the timeline, in the drawing below, takes it again
  }
  // The picture's region is cut to the shape of the game's frame, so the monitor shows all of
  // it with no bars. The aspect gate is drawn over the frame and moves nothing.
  const float frame_aspect = input.picture_aspect > 0 ? input.picture_aspect : 16.0f / 9.0f;
  // The sizes the person dragged the panels' edges to, or the one being dragged.
  FollowSplitter();
  panels_.sized = split_held_ != Splitter::None ? split_live_ : settings_.panels;
  layout_ = ComputeLayout(input.width, input.height, input.scale, panels_, frame_aspect, kWellPad);

  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(ImVec2(input.width, input.height));
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse;
  ImGui::Begin("##director", nullptr, flags);
  if (!panels_.clean) HandleSplitters();
  DrawPicture();
  if (!panels_.clean) {
    DrawOutliner();
    DrawProperties();
    DrawTimeline();
    DrawSplitters();   // over the seams the panels drew
    DrawStatus();
    DrawTopBar();   // last: it is the highest surface and shades what lies under its edge
  }
  DrawActorMenu();   // actor_menu.cpp: an actor's right-click menu, over all of it
  ImGui::End();

  // The browser is opened and closed from several places; it takes its place among the
  // windows of their own here.
  const bool browser_listed = std::find(popouts_.begin(), popouts_.end(), Knob::Count) != popouts_.end();
  if (browser_open_ != browser_listed) NotePopOut(Knob::Count, browser_open_);
  if (!panels_.clean) {
    DrawSettings();
    DrawAnimBrowser();
    DrawWardrobe();   // wardrobe_ui.cpp: the store of a C Actor
    if (camera_monitor_) DrawCameraMonitor();
    if (multi_view_) DrawMultiView();
  }
  DrawCatalog();
  DrawLightPicker();     // lights_ui.cpp
  DrawVehiclePicker();   // vehicles_ui.cpp
  DrawPropPicker();      // props_ui.cpp
  DrawPlaces();          // places_ui.cpp
  DrawSettingsWindow();
  TakeChosenLut();
  FollowDiagnostics();
  TakeScenes();   // scenes_ui.cpp
  DrawExportDialog();
  DrawRenderQueue();   // render_queue_ui.cpp
  DrawStillDialog();
  DrawMovePanel();   // camera_moves_ui.cpp
  if (!panels_.clean) {
    DrawActorTime();   // actor_menu.cpp
    DrawKeepPose();
  }
  DrawVideoProgress();
  DrawStillProgress();
  DrawToasts();
  DrawPalette();
  DrawShortcutSheet();
  DrawFilmDialog();
  DrawScenePreview();     // scene_hover.cpp: over the lists above
  DrawUnsavedQuestion();
  DrawCloseQuestion();
  DrawRecordQuestion();   // record_question.cpp
  DrawWindowEdges();   // last: the sides are in front of everything else
  DrawWindowOutline();
  // A panel's edge held keeps its pointer wherever the drag takes it, over whatever lies there.
  const Splitter shaped = split_held_ != Splitter::None ? split_held_ : split_hovered_;
  if (shaped != Splitter::None && edge_held_ == 0) {
    ImGui::SetMouseCursor(shaped == Splitter::Timeline ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeEW);
  }
}

// A hairline around the window, as Windows 11 draws around every app's window: one pixel
// at any scale, lighter while the window is in front. A picture that fills its screen has none,
// as a maximised window has none.
void DirectorUi::DrawWindowOutline() {
  if (!host_->HasWindow() || window_.full_screen) return;
  const float w = std::floor(in_->width);
  const float h = std::floor(in_->height);
  if (w < 2 || h < 2) return;
  ImDrawList* list = ImGui::GetForegroundDrawList();
  const ImU32 line = window_.active ? color::kWindowOutline : color::kWindowOutlineAway;
  list->AddRectFilled(ImVec2(0, 0), ImVec2(w, 1), line);
  list->AddRectFilled(ImVec2(0, h - 1), ImVec2(w, h), line);
  list->AddRectFilled(ImVec2(0, 1), ImVec2(1, h - 1), line);
  list->AddRectFilled(ImVec2(w - 1, 1), ImVec2(w, h - 1), line);
}

// --- picture ---------------------------------------------------------------------------------

void DirectorUi::DrawPicture() {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const Rect& area = layout_.picture;
  list->AddRectFilled(Min(area), Max(area), panels_.clean ? IM_COL32_BLACK : color::kWell);
  // The whole frame at its own shape, where the layout put it: the monitor never crops it.
  monitor_ = layout_.monitor;
  if (monitor_.w <= 0 || monitor_.h <= 0) return;

  if (!panels_.clean) {
    // The picture stands on the floor of a well. The panels around it are higher and shade
    // the floor along its sides, most of all under the top bar; the picture, standing on
    // the floor, throws a shadow of its own, and a black rim a hairline wide edges it.
    const float reach = px(18);
    EdgeShadow(list, Min(area), ImVec2(area.right(), area.y + reach), Side::Top, 235);
    EdgeShadow(list, ImVec2(area.x, area.bottom() - reach), Max(area), Side::Bottom, 110);
    if (layout_.left.w > 0) EdgeShadow(list, Min(area), ImVec2(area.x + reach, area.bottom()), Side::Left, 200);
    if (layout_.right.w > 0) EdgeShadow(list, ImVec2(area.right() - reach, area.y), Max(area), Side::Right, 200);
    SoftShadowOutside(list, Min(monitor_), Max(monitor_), 0, px(11), 210);
    const float rim = Pixel();
    HLine(list, monitor_.x - rim, monitor_.right() + rim, monitor_.y - rim, IM_COL32_BLACK);
    HLine(list, monitor_.x - rim, monitor_.right() + rim, monitor_.bottom(), IM_COL32_BLACK);
    VLine(list, monitor_.x - rim, monitor_.y, monitor_.bottom(), IM_COL32_BLACK);
    VLine(list, monitor_.right(), monitor_.y, monitor_.bottom(), IM_COL32_BLACK);
  }

  if (seek_preview_ >= 0) {
    const float x = static_cast<float>(seek_preview_ % PathPreview::columns);
    const float y = static_cast<float>(seek_preview_ / PathPreview::columns);
    const auto uv = [](float u, float v) { return ImVec2(u / PathPreview::columns, v / PathPreview::rows); };
    list->AddImage(in_->path_sheet, Min(monitor_), Max(monitor_), uv(x+0.003f,y+0.004f), uv(x+0.997f,y+0.996f));
  } else if (in_->picture) {
    list->AddImage(in_->picture, Min(monitor_), Max(monitor_), in_->picture_uv0, in_->picture_uv1);
  } else {
    FillV(list, Min(monitor_), Max(monitor_), Hex(0x1C1C1C), Hex(0x161616));
    const std::string text = "No picture from the game yet.";
    list->AddText(fonts_.body, fonts_.body->FontSize,
                  ImVec2(monitor_.x + (monitor_.w - TextWidth(fonts_.body, text)) * 0.5f,
                         monitor_.y + monitor_.h * 0.5f - fonts_.body->FontSize * 0.5f),
                  color::kTextFaint, text.c_str());
  }

  // While an opened scene comes in there is nothing to point at yet; a notice of the game's must still be seen.
  FollowArrival();
  if (arrival_.shown() >= 1.0f) {
    DrawArrival(list);
    if (!panels_.clean) DrawNoticeChip(list, monitor_.y + px(10), fonts_.caption->FontSize + px(10));
    return;
  }
  // The marks go here, under all that is drawn over the picture from now on.
  BeginMarks(list);
  DrawOverPicture(list);
  DrawMarks(list);
  DrawArrival(list);
}

void DirectorUi::DrawOverPicture(ImDrawList* list) {
  if (in_->effects_pending && !panels_.clean) {
    const std::string label = seek_preview_ >= 0
        ? "Preview   " + FormatTimecode(in_->path_frames->samples[seek_preview_].frame, doc_->film().fps)
        : in_->clearing_effects ? "Clearing previous take..." : "Preparing explosion...";
    const char* status = label.c_str();
    const ImVec2 pos(monitor_.x + px(12), monitor_.y + px(12));
    list->AddRectFilled(pos, ImVec2(pos.x + TextWidth(fonts_.caption, status) + px(20),
                        pos.y + fonts_.caption->FontSize + px(12)), Hex(0x181818,220), px(4));
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(pos.x+px(10),pos.y+px(6)), color::kText, status);
  }

  // The aspect gate: what lies outside it is darkened, never cut away, so the monitor and the
  // panels stay where they are when the gate changes. In clean view the outside is black.
  // While a take is recorded the picture is the game's as the person plays it: no gate, guides or camera over it.
  const float ratio = in_->recording ? 0.0f : kAspects[aspect_].ratio;
  Rect gate = monitor_;
  if (ratio > 0) {
    const Rect fit = FitAspect(monitor_, ratio);
    if (fit.w > 0 && fit.h > 0 && (monitor_.w - fit.w > 1 || monitor_.h - fit.h > 1)) gate = fit;
  }
  const bool above = gate.y > monitor_.y;
  const bool below = gate.bottom() < monitor_.bottom();
  const bool left = gate.x > monitor_.x;
  const bool right = gate.right() < monitor_.right();
  if (above || below || left || right) {
    // Four bands that do not overlap, so the shade is even.
    const ImU32 shade = panels_.clean ? IM_COL32_BLACK : IM_COL32(0, 0, 0, 166);
    if (above) list->AddRectFilled(Min(monitor_), ImVec2(monitor_.right(), gate.y), shade);
    if (below) list->AddRectFilled(ImVec2(monitor_.x, gate.bottom()), Max(monitor_), shade);
    if (left) list->AddRectFilled(ImVec2(monitor_.x, gate.y), ImVec2(gate.x, gate.bottom()), shade);
    if (right) list->AddRectFilled(ImVec2(gate.right(), gate.y), ImVec2(monitor_.right(), gate.bottom()), shade);
    if (!panels_.clean) {
      // The gate's edge: a hairline just outside it.
      const float line = Pixel();
      const ImU32 edge = IM_COL32(255, 255, 255, 80);
      if (above) HLine(list, gate.x, gate.right(), gate.y - line, edge);
      if (below) HLine(list, gate.x, gate.right(), gate.bottom(), edge);
      if (left) VLine(list, gate.x - line, gate.y, gate.bottom(), edge);
      if (right) VLine(list, gate.right(), gate.y, gate.bottom(), edge);
    }
  }
  if (panels_.clean) return;   // clean view is the picture and nothing else

  if (guides_ && !in_->recording) {
    // The thirds of what the gate keeps: the whole frame when there is none.
    const ImU32 guide = IM_COL32(255, 255, 255, 46);
    for (int i = 1; i <= 2; ++i) {
      const float x = std::round(gate.x + gate.w * static_cast<float>(i) / 3.0f);
      const float y = std::round(gate.y + gate.h * static_cast<float>(i) / 3.0f);
      VLine(list, x, gate.y, gate.bottom(), guide);
      HLine(list, gate.x, gate.right(), y, guide);
    }
  }

  // Which camera this is and its lens, in the corner of the monitor; off in Settings > Editor
  // or the View menu.
  const float chip_height = fonts_.caption->FontSize + px(10);
  const Item* camera = settings_.camera_label && !in_->recording ? Camera() : nullptr;
  if (camera) {
    char lens[48] = {};
    if (host_->Has(Knob::CameraFov)) {
      std::snprintf(lens, sizeof(lens), "%.0f\xC2\xB0 field of view", static_cast<double>(host_->Get(Knob::CameraFov)));
    }
    const float name_width = TextWidth(fonts_.caption, camera->name);
    const float lens_width = lens[0] ? TextWidth(fonts_.caption, lens) + px(12) : 0.0f;
    const ImVec2 chip_min(monitor_.x + px(10), monitor_.y + px(10));
    const ImVec2 chip_max(chip_min.x + name_width + lens_width + px(26), chip_min.y + chip_height);
    Glass(list, chip_min, chip_max, px(5), 190);
    TapeStrip(list, ImVec2(chip_min.x + px(4), chip_min.y + px(4)), ImVec2(chip_min.x + px(7), chip_max.y - px(4)), Tape(camera->tape),
              px(1.5f));
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(chip_min.x + px(13), chip_min.y + px(5)),
                  color::kText, camera->name.c_str());
    if (lens[0]) {
      list->AddText(fonts_.caption, fonts_.caption->FontSize,
                    ImVec2(chip_min.x + px(25) + name_width, chip_min.y + px(5)), color::kTextDim, lens);
    }
  }

  // The world's clock, when it is stopped: centred at the top, where it cannot be missed.
  float center_chip_y = monitor_.y + px(10);
  if (host_->Has(Knob::WorldFrozen) && host_->Get(Knob::WorldFrozen) > 0.5f) {
    const std::string label = doc_->playing() ? "World frozen, the actors posed by the film" : "World frozen";
    const float width = TextWidth(fonts_.caption, label) + px(34);
    const ImVec2 chip_min(std::round(monitor_.x + (monitor_.w - width) * 0.5f), center_chip_y);
    const ImVec2 chip_max(chip_min.x + width, chip_min.y + chip_height);
    Glass(list, chip_min, chip_max, px(5), 220);
    DrawIcon(list, Icon::Pause, ImVec2(chip_min.x + px(14), (chip_min.y + chip_max.y) * 0.5f), px(11), color::Accent());
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(chip_min.x + px(25), chip_min.y + px(5)),
                  color::kText, label.c_str());
    center_chip_y = chip_max.y + px(6);
  }
  // A notice of the game's over its picture, which stops its scripts (notice_ui.cpp).
  center_chip_y = DrawNoticeChip(list, center_chip_y, chip_height);
  // The take that came back: Keep or Discard (record_question.cpp).
  center_chip_y = DrawTakeQuestion(list, center_chip_y);
  DrawRecordingInPicture(list);

  // While a side of the window is dragged: the size the picture is being given, in the middle.
  if (window_.resizing && window_.resize_width > 0) {
    char size[48];
    std::snprintf(size, sizeof(size), "%d \xC3\x97 %d", window_.resize_width, window_.resize_height);
    const float width = TextWidth(fonts_.title, size) + px(36);
    const float height = fonts_.title->FontSize + px(18);
    const ImVec2 box_min(std::round(monitor_.x + (monitor_.w - width) * 0.5f), std::round(monitor_.y + (monitor_.h - height) * 0.5f));
    const ImVec2 box_max(box_min.x + width, box_min.y + height);
    Glass(list, box_min, box_max, px(7), 225);
    list->AddText(fonts_.title, fonts_.title->FontSize, ImVec2(box_min.x + px(18), box_min.y + px(9)), color::kText, size);
  }

  // The aspect gate's name, top right, while one is drawn. Click for the next one.
  if (ratio > 0) {
    const std::string label = kAspects[aspect_].label;
    const float width = TextWidth(fonts_.caption, label) + px(18);
    const ImVec2 chip_min(monitor_.right() - px(10) - width, monitor_.y + px(10));
    const ImVec2 chip_max(chip_min.x + width, chip_min.y + chip_height);
    ImGui::SetCursorScreenPos(chip_min);
    const bool clicked = ImGui::InvisibleButton("##aspect", ImVec2(width, chip_height));
    const bool hovered = ImGui::IsItemHovered();
    Glass(list, chip_min, chip_max, px(5), hovered ? 235u : 190u);
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(chip_min.x + px(9), chip_min.y + px(5)),
                  hovered ? color::kText : color::kTextDim, label.c_str());
    if (const Action* action = FindAction("aspect")) {
      if (hovered) Tooltip(action->title, ShortcutText(*action));
      if (clicked) action->run();
    }
  }

  if (!catalog_open_) DrawActorsInPicture();
}

void DirectorUi::RememberRange(std::string_view gesture) {
  const auto& v = settings_.video;
  const auto& shot = doc_->shot();
  const bool custom = v.range == ExportRange::Custom && v.out > v.in;
  const int first = custom ? v.in : -1, last = custom ? v.out : -1;
  const bool whole = v.range == ExportRange::WholeFilm;
  if (first == shot.capture_in && last == shot.capture_out && whole == shot.capture_whole) return;
  Shot* changed = doc_->EditShot("Change capture range", gesture);
  changed->capture_in = first;
  changed->capture_out = last;
  changed->capture_whole = whole;
}

void DirectorUi::SyncWorkspaceLoop() {
  if (!doc_) return;
  doc_->SetLoopEnabled(settings_.loop_workspace);
  if (settings_.video.range == ExportRange::Custom && settings_.video.out > settings_.video.in) {
    doc_->SetLoopRange(settings_.video.in, settings_.video.out);
  } else {
    doc_->ClearLoopRange();
  }
}

void DirectorUi::TrimFilm(int first, int last) {
  const int fps = std::max(1, doc_->film().fps);
  if (!CanTrimShot(doc_->shot(), first, last)) {
    Notify(first == 0 && last >= doc_->shot().length - 1 ? "Nothing to trim: that is the whole film."
                                                         : "Nothing to trim there.", 2);
    return;
  }
  StopPlayback();
  if (doc_->frozen()) doc_->Freeze(false);
  const int playhead = doc_->playhead();
  // As the film has everyone before the cut: once it is being changed, nobody can say.
  std::map<int, std::shared_ptr<const ActorPlan>> plans;
  for (const Item& item : doc_->shot().items) {
    if (item.kind == ItemKind::Actor) plans[item.id] = host_->ActorPlanNow(*doc_, item);
  }
  Shot* shot = doc_->EditShot("Trim film");
  if (!shot || !TrimShot(shot, first, last, fps, MeasuredGaits(), [&](const Item& actor) { return plans[actor.id]; })) return;
  doc_->SetPlayhead(std::clamp(playhead - first, 0, last - first));
  // The work area was in the old clock: what is left is the whole film now.
  if (settings_.video.range == ExportRange::Custom) {
    Settings next = settings_;
    next.video.range = ExportRange::CameraKeys;
    ChangeSettings(next);
    SyncWorkspaceLoop();
  }
  Notify("Trimmed to " + FormatTimecode(first, fps) + " to " + FormatTimecode(last, fps) + ": the film is " +
         FormatTimecode(last - first + 1, fps) + " long. Undo brings back the rest.");
}

void DirectorUi::SetWorkspaceIn(int frame) {
  const int max_frame = std::max(1, doc_->shot().length - 1);
  Settings next = settings_;
  const bool was_custom = next.video.range == ExportRange::Custom && next.video.out > next.video.in;
  const int cur_out = was_custom ? std::clamp(next.video.out, 1, max_frame) : max_frame;
  int in = std::clamp(frame, 0, max_frame - 1);
  int out = cur_out;
  if (in >= out) out = std::min(max_frame, std::max(in + 1, max_frame));
  next.video.range = ExportRange::Custom;
  next.video.in = in;
  next.video.out = out;
  ChangeSettings(next);
  SyncWorkspaceLoop();
  Notify("Workspace In: " + FormatTimecode(in, std::max(1, doc_->film().fps)) + " (auto-loops at Out)");
}

void DirectorUi::SetWorkspaceOut(int frame) {
  const int max_frame = std::max(1, doc_->shot().length - 1);
  Settings next = settings_;
  const bool was_custom = next.video.range == ExportRange::Custom && next.video.out > next.video.in;
  const int cur_in = was_custom ? std::clamp(next.video.in, 0, max_frame - 1) : 0;
  int out = std::clamp(frame, 1, max_frame);
  int in = cur_in;
  if (out <= in) in = std::max(0, std::min(out - 1, 0));
  next.video.range = ExportRange::Custom;
  next.video.in = in;
  next.video.out = out;
  ChangeSettings(next);
  SyncWorkspaceLoop();
  Notify("Workspace Out: " + FormatTimecode(out, std::max(1, doc_->film().fps)) + " (auto-loops to In)");
}

void DirectorUi::ClearWorkspace() {
  if (settings_.video.range != ExportRange::Custom) {
    Notify("No custom workspace range set.");
    return;
  }
  Settings next = settings_;
  next.video.range = ExportRange::CameraKeys;
  ChangeSettings(next);
  SyncWorkspaceLoop();
  Notify("Workspace loop range cleared.");
}

// --- top bar ---------------------------------------------------------------------------------

// Pin a keyed camera independently of selection. When flying freely, use
// the matching frame from its last pass, never the editor's own picture.
// One game renderer. Keep the selected lens live and label every other
// picture with the actual sample frame. Never reuse a different shot/edit.
void DirectorUi::DrawMultiView() {
  std::vector<const Item*> cameras;
  for (const Item& item : doc_->shot().items)
    if (item.kind == ItemKind::Camera && !item.hidden && !item.keys.empty()) cameras.push_back(&item);
  const int count = static_cast<int>(cameras.size());
  multi_page_ = std::clamp(multi_page_, 0, std::max(0, (count - 1) / 4));
  const int first = multi_page_ * 4, last = std::min(count, first + 4);
  const bool live = doc_->looking_through() || doc_->cinematic();
  const Item* active = live ? Camera() : nullptr;
  const bool available = !in_->recording && !host_->VideoState().busy && !doc_->cinematic();
  const int frame = doc_->playhead(), fps = std::max(1, doc_->film().fps);
  const bool busy = !survey_.empty();
  const auto choose = [&](int id) {
    doc_->Select(id);
    doc_->SetLookingThrough(true);
    through_for_player_view_ = false;
  };
  Rect box;
  const ImVec2 anchor(monitor_.right() - px(8), monitor_.y + px(8));
  const bool open = BeginPopOut("##multi-view", "Multi-view", ImVec2(px(568), px(378)), ImVec2(px(340), px(250)),
                                &multi_view_, focus_multi_, &box, &anchor);
  focus_multi_ = false;
  if (open) {
    auto* list = ImGui::GetWindowDrawList();
    const int cols = last - first > 1 ? 2 : 1, rows = last - first > 2 ? 2 : 1;
    const float gap = px(6), width = (box.w + gap) / cols - gap, height = (box.h - px(32) + gap) / rows - gap;
    if (!count) DrawTextFit(list, fonts_.caption, Min(box), box.w, color::kTextDim, "Key a camera to compare angles.");
    for (int i = first; i < last; ++i) {
      const Item& camera = *cameras[i];
      const bool selected = &camera == active;
      const Rect cell{box.x + ((i-first) % cols) * (width + gap), box.y + ((i-first) / cols) * (height + gap), width, height};
      const Rect image = FitAspect({cell.x, cell.y, cell.w, cell.h - px(21)}, in_->picture_aspect > 0 ? in_->picture_aspect : 16.f/9);
      list->AddRectFilled(Min(cell), Max(cell), Hex(0x101113), px(4));
      const PathPreview* sheet = in_->path_frames;
      const int tile = sheet ? sheet->Find({doc_->serial(), doc_->revision(), doc_->shot_index(), camera.id, frame},
                                            doc_->playing() ? std::max(1, fps/8) : 0) : -1;
      std::string label;
      if (selected && in_->picture && !in_->effects_pending && previous_lens_ == camera.id) {
        list->AddImage(in_->picture, Min(image), Max(image), in_->picture_uv0, in_->picture_uv1);
        label = "LIVE";
      } else if (tile >= 0 && in_->path_sheet) {
        const float x = static_cast<float>(tile % PathPreview::columns), y = static_cast<float>(tile / PathPreview::columns);
        const auto uv = [](float u, float v) { return ImVec2(u / PathPreview::columns, v / PathPreview::rows); };
        list->AddImage(in_->path_sheet, Min(image), Max(image), uv(x+.003f,y+.004f), uv(x+.997f,y+.996f));
        label = "Frame " + std::to_string(sheet->samples[tile].frame);
      } else {
        DrawTextFit(list, fonts_.caption, ImVec2(image.x + px(10), image.y + image.h*.43f), width - px(20),
                    color::kTextDim, busy ? "Sampling..." : "Click to view");
        label = "No sample";
      }
      DrawTextFit(list, fonts_.caption, ImVec2(cell.x+px(8), cell.bottom()-px(17)), width-px(14),
                  selected ? color::Accent() : color::kText, label + "    " + camera.name);
      if (selected) list->AddRect(Min(cell), Max(cell), color::Accent(), px(4), 0, px(1.5f));
      ImGui::SetCursorScreenPos(Min(cell));
      if (ImGui::InvisibleButton(("##angle"+std::to_string(i)).c_str(), ImVec2(width,height)) && available) {
        survey_.clear();
        choose(camera.id);
      }
      if (record_boxes_) NoteBox("angle-" + std::to_string(i));
    }
    const float y = box.bottom() - px(26);
    const bool sample = available && !doc_->playing() && active && !manual_view_ && in_->path_sheet && count > 1;
    if (busy || sample) {
      if (TextButton("##survey", busy ? "Cancel" : "Refresh angles", ImVec2(box.x, y), ImVec2(box.x+px(126), box.bottom()),
                     "Visit each lens at this frame, then return to your camera")) {
        if (busy) { survey_.clear(); choose(survey_return_); }
        else {
          survey_return_ = doc_->selected_id();
          survey_frame_ = frame;
          survey_shot_ = doc_->shot_index();
          survey_revision_ = doc_->revision();
          survey_serial_ = doc_->serial();
          for (int i = last - 1; i >= first; --i) survey_.push_back(cameras[i]->id);
          survey_wait_ = 0;
          choose(survey_.back());
        }
      }
    } else {
      DrawTextFit(list, fonts_.caption, ImVec2(box.x, y + px(5)), box.w-px(76), color::kTextDim,
                  "Click an angle to use it. Pause on a camera to refresh.");
    }
    if (count > 4 && !busy && TextButton("##more-angles", "Next  >", ImVec2(box.right()-px(70),y), Max(box),
                                         "Next group of cameras")) multi_page_ = last == count ? 0 : multi_page_ + 1;
    if (record_boxes_) NoteBox("multi-view");
  }
  EndPopOut();
  if (busy && !survey_.empty()) {
    if (survey_serial_ != doc_->serial() || survey_shot_ != doc_->shot_index() || survey_revision_ != doc_->revision() ||
        frame != survey_frame_ || doc_->playing() || !available || !active || active->id != survey_.back() || in_->steering) {
      survey_.clear();
    } else if (!multi_view_ || ++survey_wait_ > 150) {
      survey_.clear();
      choose(survey_return_);
    } else if (survey_wait_ >= 8 && !in_->effects_pending && in_->path_frames && in_->path_frames->pending >= 0) {
      survey_.pop_back();
      survey_wait_ = 0;
      choose(survey_.empty() ? survey_return_ : survey_.back());
    }
  }
}

void DirectorUi::DrawCameraMonitor() {
  std::vector<const Item*> paths;
  for (const auto& item : doc_->shot().items)
    if (!item.hidden && item.kind == ItemKind::Camera && !item.keys.empty()) paths.push_back(&item);
  const Item* path = paths.empty() ? nullptr : paths.front();
  for (auto* candidate : paths) if (candidate->id == monitor_path_) path = candidate;
  monitor_path_ = path ? path->id : 0;
  const int fps = std::max(1, doc_->film().fps);
  const bool through = path && Camera() == path && (doc_->looking_through() || (doc_->playing() && doc_->cinematic()));
  const std::string title = path ? path->name + "   /   Camera path" : "Camera path";
  Rect box;
  const bool focus = focus_monitor_;
  focus_monitor_ = false;
  const ImVec2 anchor(monitor_.x + monitor_.w - px(10), monitor_.y + px(10));
  if (BeginPopOut("##camera-monitor", title.c_str(), ImVec2(px(366), px(262)), ImVec2(px(242), px(185)),
                  &camera_monitor_, focus, &box, &anchor)) {
    const float aspect = in_->picture_aspect > 0 ? in_->picture_aspect : 16.0f / 9.0f;
    const Rect frame = FitAspect(Rect{box.x, box.y, box.w, std::max(1.0f, box.h - px(22))}, aspect);
    ImDrawList* list = ImGui::GetWindowDrawList();
    FillV(list, Min(frame), Max(frame), Hex(0x272B32), Hex(0x121418));
    const auto* sheet = in_->path_frames;
    const int tile = sheet && path ? sheet->Find({doc_->serial(), doc_->revision(), doc_->shot_index(),
        path->id, doc_->playhead()}, std::max(1, fps / 8)) : -1;
    std::string hint;
    if (through && in_->picture && previous_lens_ == path->id && !in_->effects_pending) {
      list->AddImage(in_->picture, Min(frame), Max(frame), in_->picture_uv0, in_->picture_uv1);
      hint = "Live   " + FormatTimecode(doc_->playhead(), fps);
    } else if (tile >= 0 && in_->path_sheet) {
      const float x = static_cast<float>(tile % PathPreview::columns);
      const float y = static_cast<float>(tile / PathPreview::columns);
      const auto uv = [](float u, float v) { return ImVec2(u / PathPreview::columns, v / PathPreview::rows); };
      list->AddImage(in_->path_sheet, Min(frame), Max(frame), uv(x+0.003f,y+0.004f), uv(x+0.997f,y+0.996f));
      hint = "Preview   " + FormatTimecode(sheet->samples[tile].frame, fps);
    } else {
      const char* note = path ? "Click to preview this path" : "Add a camera key to preview";
      DrawTextFit(list, fonts_.caption, ImVec2(frame.x+px(12), frame.y+frame.h*0.45f),
                  frame.w-px(24), color::kTextDim, note);
      hint = path ? "Play through the camera once" : "No keyed camera";
    }
    const Rect gate = kAspects[aspect_].ratio > 0 ? FitAspect(frame, kAspects[aspect_].ratio) : frame;
    list->AddRect(Min(gate), Max(gate), Hex(0xFFFFFF,110));
    if (paths.size() > 1) hint += "    Right click for next path";
    DrawTextFit(list, fonts_.caption, ImVec2(box.x,box.bottom()-px(17)), box.w, color::kTextDim, hint);
    ImGui::SetCursorScreenPos(Min(frame));
    if (ImGui::InvisibleButton("##camera-swap", ImVec2(frame.w,frame.h)) && path && !doc_->cinematic()) {
      if (!through) doc_->Select(path->id);
      doc_->SetLookingThrough(!through);
      through_for_player_view_ = false;
    }
    if (paths.size() > 1 && ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
      auto it = std::find(paths.begin(), paths.end(), path);
      monitor_path_ = (++it == paths.end() ? paths.front() : *it)->id;
    }
    if (record_boxes_) NoteBox("camera-monitor");
  }
  EndPopOut();
}

void DirectorUi::DrawTopBar() {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const Rect& bar = layout_.top;
  // The bar is the highest surface: it shades the panels under its lower edge.
  EdgeShadow(list, ImVec2(bar.x, bar.bottom()), ImVec2(layout_.left.right(), bar.bottom() + px(6)), Side::Top, 50);
  if (layout_.right.w > 0) {
    EdgeShadow(list, ImVec2(layout_.right.x, bar.bottom()), ImVec2(bar.right(), bar.bottom() + px(6)), Side::Top, 50);
  }
  FillV(list, Min(bar), Max(bar), color::kBarTop, color::kBarBottom);
  HLine(list, bar.x, bar.right(), bar.y, IM_COL32(255, 255, 255, 14));
  HLine(list, bar.x, bar.right(), bar.bottom() - Pixel(), color::kSeam);

  // The controls are 24 units high in the 32-unit bar and centred in it, as a native caption's
  // are; the grooves between them are a little shorter.
  const float button = px(24);
  const float y = bar.y + std::round((bar.h - button) * 0.5f);
  const float groove_top = bar.y + px(7);
  const float groove_bottom = bar.bottom() - px(7);
  // The menus first, at the left, as in any program's title bar.
  float x = DrawMenuBar(ImVec2(bar.x + px(6), y), button) + px(12);

  // The film's name, with an asterisk while it has changes that are not saved.
  const Film& film = doc_->film();
  // Centred in the row of controls, as the menus' names and the search field's text are, so the
  // three share one line at every size.
  const float text_y = y + std::round((button - fonts_.body->FontSize) * 0.5f);
  const float search_most = std::min(px(340), bar.w * 0.28f);

  // Record at the left of the search field and Play Cine at its right. Both are
  // always there, so the bar keeps its shape; each is dimmed while it cannot be used. The three
  // stay centred unless the menus need the room, then they move right.
  const float gap = px(8);
  const Action* record_action = FindAction("record");
  const Action* cine_action = FindAction("cinematic");
  const std::string record_key = record_action ? ShortcutText(*record_action) : std::string();
  const std::string cine_key = cine_action ? ShortcutText(*cine_action) : std::string();
  const auto pill_width = [&](float text, const std::string& key) {
    return text + (key.empty() ? 0.0f : KeyCap(list, ImVec2(0, 0), key, false, true) + px(6)) + px(36);
  };
  const Action* view_action = FindAction("camera-view");
  const std::string view_key = view_action ? ShortcutText(*view_action) : std::string();
  const float record_width = pill_width(TextWidth(fonts_.body, "Record"), record_key);
  const float cine_width =
      pill_width(std::max(TextWidth(fonts_.body, "Play Cine"), TextWidth(fonts_.body, "Stop Cine")), cine_key);
  const float view_width = pill_width(TextWidth(fonts_.body, "Camera"), view_key);

  // What the right end holds, from the window's edge in: the window's buttons in the game, undo
  // and redo, and the panels' buttons when there is room for them. Drawn further down.
  const float group_cell = px(26);
  const float history_width = group_cell * 2 - Pixel();
  const float views_width = group_cell * 3 - Pixel() * 2;
  const float caption_cell = px(46);
  const float right_end = bar.right() - (host_->HasWindow() ? caption_cell * 3 + px(4) : px(8)) - px(1);
  const float history_left = right_end - px(10) - history_width;
  const float views_left = history_left - px(10) - views_width;
  // A narrow bar (a small window, or a large editor size; the editor keeps its
  // size in a window now) narrows the search field before anything meets: down to its words and
  // its key (core/ui_layout.h PlaceTopBar).
  TopBarParts parts;
  parts.width = bar.w;
  parts.start = x + px(4);
  parts.record = record_width;
  parts.cine = cine_width;
  parts.camera = view_width;
  parts.gap = gap;
  parts.search_most = search_most;
  parts.search_least = px(32) + TextWidth(fonts_.body, "Search actions") + px(10) +
                       KeyCap(list, ImVec2(0, 0), "Ctrl+K", false, true) + px(6);
  parts.history_left = history_left;
  parts.views_left = views_left;
  parts.margin = px(10);
  const TopBarPlaces places = PlaceTopBar(parts);
  const float search_x = places.search_x;   // the bar starts at the window's left edge
  const float search_width = places.search_w;
  const bool show_views = places.views;
  const float record_x = search_x - gap - record_width;
  const float cine_x = search_x + search_width + gap;
  const float view_x = cine_x + cine_width + gap;
  const float cluster_right = view_x + view_width;

  // One of them: a raised button with its sign, its name and its key, as Play Cine was on the
  // timeline. Dimmed and inert while it cannot be used; `lit` keeps a switch's face down while on.
  const auto pill = [&](const char* id, float left, float width, bool enabled, bool lit, auto&& sign,
                        const char* label, const std::string& key) {
    const ImVec2 min(left, y);
    const ImVec2 max(left + width, y + button);
    ImGui::SetCursorScreenPos(min);
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(width, button));
    const bool hovered = ImGui::IsItemHovered();
    const bool held = enabled && ImGui::IsItemActive();
    SoftShadow(list, min, max, px(5), px(2), enabled ? 80u : 38u);
    ButtonFace(list, min, max, px(5),
               held ? Face::Held : lit ? Face::On : (hovered && enabled) ? Face::Hover : Face::Rest);
    const float nudge = held ? Pixel() : 0.0f;
    sign(ImVec2(min.x + px(13), min.y + button * 0.5f + nudge), enabled);
    list->AddText(fonts_.body, fonts_.body->FontSize,
                  ImVec2(min.x + px(24), min.y + std::round((button - fonts_.body->FontSize) * 0.5f) + nudge),
                  enabled ? color::kText : color::kTextFaint, label);
    if (!key.empty()) {
      const float cap = KeyCap(list, ImVec2(0, 0), key, false, true);
      KeyCap(list, ImVec2(max.x - cap - px(5), min.y + std::round((button - KeyCapHeight(true)) * 0.5f) + nudge), key,
             true, true);
    }
    return std::make_pair(clicked && enabled, hovered);
  };

  {
    // While a take is recorded with the director shown the button stays down, its light on.
    const bool can = host_->CanRecord() || in_->recording;
    const auto [clicked, hovered] = pill(
        "##record", record_x, record_width, can, in_->recording,
        [&](ImVec2 c, bool on) { list->AddCircleFilled(c, px(4.5f), on ? color::kRecord : WithAlpha(color::kRecord, 90), 20); },
        "Record", record_key);
    if (hovered) {
      Tooltip(can ? (record_key.empty() ? std::string("Record yourself playing: the film is as long as the recording")
                                        : "Record yourself playing: the film is as long as the recording (" + record_key +
                                              " to stop)")
                  : std::string("Recording needs the game, with the free camera on"),
              {});
    }
    if (clicked && record_action && !in_->recording) record_action->run();
  }
  {
    const Item* camera = CinematicCamera(doc_->shot(), doc_->selected_id());
    const bool stop = doc_->cinematic();
    const auto [clicked, hovered] = pill(
        "##cinematic", cine_x, cine_width, stop || camera != nullptr, false,
        [&](ImVec2 c, bool on) {
          DrawIcon(list, stop ? Icon::Stop : Icon::Play, c, px(12),
                   !on ? color::kTextFaint : stop ? color::kText : color::kGo);
        },
        stop ? "Stop Cine" : "Play Cine", cine_key);
    if (hovered) {
      Tooltip(stop ? std::string("Stop cinematic playback")
              : camera == nullptr ? std::string("Play Cine plays a camera's path once the camera has two keys")
                                : "Play " + camera->name + " from first to last key. Right-click for shorter previews.",
              {});
    }
    if (clicked && cine_action) cine_action->run();
    if (hovered && !stop && camera && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
      ImGui::OpenPopup("##cine-preview");
    ImGui::SetNextWindowPos(ImVec2(cine_x, layout_.top.bottom()));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(8), px(9)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(9)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
    if (ImGui::BeginPopup("##cine-preview")) {
      ImGui::PushFont(fonts_.body);
      const bool selection = camera && KeysToEase(*camera).size() >= 2;
      MenuAction("cinematic", "Play full camera path", false, camera != nullptr);
      MenuAction("cine-here", "Play from here");
      MenuAction("cine-segment", selection ? "Play selected range" : "Play this segment",
                 false, camera && !IsPlayerView(*camera));
      ImGui::PopFont();
      ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
  }
  // Camera: look through the film's camera, or keep the director's own.
  {
    const bool on = doc_->looking_through();
    const auto [clicked, hovered] = pill(
        "##camera-view", view_x, view_width, true, on,
        [&](ImVec2 c, bool) { DrawIcon(list, Icon::Camera, c, px(13), on ? color::Accent() : color::kTextDim); },
        "Camera", view_key);
    if (hovered) {
      Tooltip(on ? std::string("Looking through the film's camera: the view follows its path at the playhead. "
                               "Click to fly your own camera again. Right-click for the camera monitor")
                 : std::string("Your own camera: moving the playhead leaves it where it is, and a playing film "
                               "brings it back when it stops. Click to look through the camera. Right-click for the camera monitor"),
              view_key);
    }
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
      camera_monitor_ = !camera_monitor_;
      focus_monitor_ = camera_monitor_;
    }
    if (clicked && view_action) view_action->run();
  }

  const float title_room = record_x - px(16) - x;
  const std::string title = (film.title.empty() ? std::string("Untitled film") : film.title) + (doc_->dirty() ? " *" : "");
  if (title_room > px(24)) {
    EtchV(list, x - px(6), groove_top, groove_bottom);
    DrawTextFit(list, fonts_.body, ImVec2(x + px(6), text_y), title_room - px(6), color::kTextDim, title);
    ImGui::SetCursorScreenPos(ImVec2(x + px(6), y));
    ImGui::Dummy(ImVec2(std::min(TextWidth(fonts_.body, title), title_room - px(6)), button));
    if (ImGui::IsItemHovered()) {
      Tooltip(doc_->dirty() ? "This film has changes that are not saved" : doc_->file_path().empty() ? "Not saved yet" : "Saved",
              {});
    }
  }

  // Search: the way to every action.
  {
    const ImVec2 box_min(search_x, y);
    const ImVec2 box_max(search_x + search_width, y + button);
    ImGui::SetCursorScreenPos(box_min);
    const bool clicked = ImGui::InvisibleButton("##search", ImVec2(search_width, button));
    const bool hovered = ImGui::IsItemHovered();
    Recessed(list, box_min, box_max, px(6), hovered ? color::kInsetHover : color::kInset);
    DrawIcon(list, Icon::Search, ImVec2(box_min.x + px(16), box_min.y + button * 0.5f), px(15), color::kTextDim);
    list->AddText(fonts_.body, fonts_.body->FontSize,
                  ImVec2(box_min.x + px(32), box_min.y + std::round((button - fonts_.body->FontSize) * 0.5f)),
                  hovered ? color::kText : color::kTextDim, "Search actions");
    // A low key, centred with its skirt: a full one would fill the field from rim to rim.
    const float cap = KeyCap(list, ImVec2(0, 0), "Ctrl+K", false, true);
    KeyCap(list, ImVec2(box_max.x - cap - px(6), box_min.y + std::round((button - KeyCapHeight(true)) * 0.5f)),
           "Ctrl+K", true, true);
    if (clicked) OpenPalette();
  }

  // Right: undo and redo. In the game the bar is the window's title bar, and the window's own
  // buttons come last, as Windows 11 draws a caption's: cells as high as the bar and 46 units
  // wide, flush with its top and right edges. Full screen takes the place of maximise, and does
  // what it does: the picture is as large as the window, which fills the screen up to the
  // taskbar.
  float right = bar.right() - px(8);
  if (host_->HasWindow()) {
    const ImVec2 cell(caption_cell, bar.h);
    right = bar.right() - cell.x;
    WindowButton("close-game", Icon::Close, ImVec2(right, bar.y), cell, true);
    right -= cell.x;
    WindowButton("full-screen", window_.full_screen ? Icon::LeaveFullScreen : Icon::FullScreen, ImVec2(right, bar.y),
                 cell, false);
    right -= cell.x;
    WindowButton("minimise", Icon::Minimise, ImVec2(right, bar.y), cell, false);
    right -= px(4);
  }
  right -= px(1);
  EtchV(list, right, groove_top, groove_bottom);
  // The two groups are lower than the bar's other controls and cast a short shadow, so that
  // their raised faces sit in the middle of the bar with room above and below.
  const float group_height = px(20);
  const float group_y = bar.y + std::round((bar.h - group_height) * 0.5f);
  const GroupButton history[] = {{"undo", Icon::Undo, false, CanUndoAny()},
                                 {"redo", Icon::Redo, false, CanRedoAny()}};
  right -= px(10) + history_width;
  ButtonGroup(ImVec2(right, group_y), group_cell, group_height, history, 2, true);
  // The panels, shown or hidden, beside them: the room the bar has left over is at the right.
  // A hidden panel's button shows an empty frame: the filled side is the panel that is there.
  const GroupButton views[] = {
      {"toggle-left", panels_.left ? Icon::PanelLeft : Icon::PanelNone, panels_.left, true, true},
      {"toggle-timeline", panels_.timeline ? Icon::PanelBottom : Icon::PanelNone, panels_.timeline, true, true},
      {"toggle-right", panels_.right ? Icon::PanelRight : Icon::PanelNone, panels_.right, true, true}};
  if (show_views && right - px(10) - views_width >= cluster_right + px(10)) {
    right -= px(10) + views_width;
    ButtonGroup(ImVec2(right, group_y), group_cell, group_height, views, 3, true);
  }

  // Newer release indicator in the open space between the middle cluster and the right controls.
  // Automatically adapts its label to the available room so nothing in the title bar ever meets.
  const UpdateNow update = host_->UpdateState();
  if (update.available && !update.version.empty() && update_dismissed_ != update.version) {
    const float avail = right - px(10) - (cluster_right + px(10));
    const std::string tag = "v" + update.version;
    const float left_pad = px(10);
    const float right_pad = px(8);
    const float tag_gap = px(7);
    const float tag_w = TextWidth(fonts_.caption, tag) + px(10);
    const float full_w = left_pad + TextWidth(fonts_.body, "New update available") + tag_gap + tag_w + right_pad;
    const float med_w = left_pad + TextWidth(fonts_.body, "New update available") + left_pad;
    const float short_w = left_pad + TextWidth(fonts_.body, ("Update " + tag).c_str()) + left_pad;
    const float min_w = left_pad + TextWidth(fonts_.body, "Update") + left_pad;

    std::string pill_label;
    bool show_tag = false;
    float pill_w = 0;
    if (avail >= full_w) {
      pill_label = "New update available";
      show_tag = true;
      pill_w = full_w;
    } else if (avail >= med_w) {
      pill_label = "New update available";
      pill_w = med_w;
    } else if (avail >= short_w) {
      pill_label = "Update " + tag;
      pill_w = short_w;
    } else if (avail >= min_w) {
      pill_label = "Update";
      pill_w = min_w;
    }

    if (pill_w > 0) {
      const float pill_x = std::floor(right - px(10) - pill_w);
      const ImVec2 umin(pill_x, y);
      const ImVec2 umax(pill_x + pill_w, y + button);
      ImGui::SetCursorScreenPos(umin);
      const bool clicked = ImGui::InvisibleButton("##update-available", ImVec2(pill_w, button));
      const bool hovered = ImGui::IsItemHovered();
      const bool held = ImGui::IsItemActive();
      NoteBox("topbar:update");
      if (clicked || open_update_popup_) {
        open_update_popup_ = false;
        ImGui::OpenPopup("##update-popup");
      }
      const bool popup_open = ImGui::IsPopupOpen("##update-popup");
      SoftShadow(list, umin, umax, px(5), px(2), 80u);
      ButtonFace(list, umin, umax, px(5),
                 held ? Face::Held : popup_open ? Face::On : hovered ? Face::Hover : Face::Rest);
      const float nudge = held ? Pixel() : 0.0f;
      list->AddText(fonts_.body, fonts_.body->FontSize,
                    ImVec2(umin.x + left_pad, umin.y + std::round((button - fonts_.body->FontSize) * 0.5f) + nudge),
                    color::kText, pill_label.c_str());
      if (show_tag) {
        const float badge_h = px(16);
        const ImVec2 bmin(umax.x - right_pad - tag_w, umin.y + std::round((button - badge_h) * 0.5f) + nudge);
        const ImVec2 bmax(bmin.x + tag_w, bmin.y + badge_h);
        list->AddRectFilled(bmin, bmax, Hex(0x161616), px(3));
        list->AddText(fonts_.caption, fonts_.caption->FontSize,
                      ImVec2(bmin.x + px(5), bmin.y + std::round((badge_h - fonts_.caption->FontSize) * 0.5f)),
                      color::Accent(), tag.c_str());
      }
      if (hovered && !popup_open) {
        const std::string cur = host_->Version();
        const std::string tip = "GTA6 Director " + update.version + " is available" +
                                (cur.empty() ? std::string() : " (installed: " + cur + ")") +
                                ". Click to view what's new and update.";
        Tooltip(tip, {});
      }

      // Details popover anchored directly below the pill's right edge.
      const float pop_w = px(340);
      const float pop_x = std::clamp(umax.x - pop_w, px(8), std::max(px(8), in_->width - pop_w - px(8)));
      ImGui::SetNextWindowPos(ImVec2(pop_x, layout_.top.bottom() + px(3)), ImGuiCond_Always);
      ImGui::SetNextWindowSize(ImVec2(pop_w, 0));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(14), px(14)));
      ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
      if (ImGui::BeginPopup("##update-popup")) {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImDrawList* pop = ImGui::GetWindowDrawList();
        const float inner_w = pop_w - px(28);
        const ImVec2 head = ImGui::GetCursorScreenPos();
        pop->AddText(fonts_.title, fonts_.title->FontSize, head, color::kText, "New update available");
        const std::string badge_text = tag + (update.date.empty() ? std::string() : "  \xC2\xB7  " + update.date);
        const float badge_tw = TextWidth(fonts_.caption, badge_text) + px(12);
        const float badge_th = px(20);
        const ImVec2 pmin(head.x + inner_w - badge_tw, head.y + std::round((fonts_.title->FontSize - badge_th) * 0.5f));
        const ImVec2 pmax(pmin.x + badge_tw, pmin.y + badge_th);
        pop->AddRectFilled(pmin, pmax, Hex(0x181818), px(4));
        pop->AddText(fonts_.caption, fonts_.caption->FontSize,
                     ImVec2(pmin.x + px(6), pmin.y + std::round((badge_th - fonts_.caption->FontSize) * 0.5f)),
                     color::Accent(), badge_text.c_str());
        ImGui::Dummy(ImVec2(inner_w, fonts_.title->FontSize + px(4)));
        const std::string installed = host_->Version();
        if (!installed.empty()) {
          const ImVec2 sub = ImGui::GetCursorScreenPos();
          pop->AddText(fonts_.caption, fonts_.caption->FontSize, sub, color::kTextFaint,
                       ("Installed: GTA6 Director " + installed).c_str());
          ImGui::Dummy(ImVec2(inner_w, fonts_.caption->FontSize + px(10)));
        } else {
          ImGui::Dummy(ImVec2(inner_w, px(8)));
        }
        const ImVec2 sep1 = ImGui::GetCursorScreenPos();
        EtchH(pop, sep1.x, sep1.x + inner_w, sep1.y);
        ImGui::Dummy(ImVec2(inner_w, px(12)));

        if (!update.notes.empty()) {
          const ImVec2 wh = ImGui::GetCursorScreenPos();
          pop->AddText(fonts_.caption, fonts_.caption->FontSize, wh, color::kTextDim, "WHAT'S NEW");
          ImGui::Dummy(ImVec2(inner_w, fonts_.caption->FontSize + px(8)));
          for (size_t i = 0; i < update.notes.size(); ++i) {
            const std::string& note = update.notes[i];
            const ImVec2 row_at = ImGui::GetCursorScreenPos();
            pop->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(row_at.x + px(2), row_at.y), color::kTextFaint, "\xE2\x80\x93");
            Note(fonts_.body, row_at.x + px(15), row_at.y, inner_w - px(15), note.c_str(), color::kText);
            ImGui::SetCursorScreenPos(ImVec2(row_at.x, ImGui::GetCursorScreenPos().y + (i + 1 < update.notes.size() ? px(7) : px(2))));
          }
        } else {
          const ImVec2 row_at = ImGui::GetCursorScreenPos();
          Note(fonts_.body, row_at.x, row_at.y, inner_w, "A newer version of GTA6 Director is ready to download.", color::kTextDim);
          ImGui::SetCursorScreenPos(ImVec2(row_at.x, ImGui::GetCursorScreenPos().y + px(4)));
        }

        ImGui::Dummy(ImVec2(inner_w, px(10)));
        const ImVec2 sep2 = ImGui::GetCursorScreenPos();
        EtchH(pop, sep2.x, sep2.x + inner_w, sep2.y);
        ImGui::Dummy(ImVec2(inner_w, px(12)));

        const ImVec2 foot = ImGui::GetCursorScreenPos();
        const float btn_h = px(32);
        const float get_w = DialogButtonWidth("Get update");
        const float later_w = DialogButtonWidth("Dismiss");
        const ImVec2 get_min(foot.x + inner_w - get_w, foot.y);
        const ImVec2 later_min(get_min.x - px(8) - later_w, foot.y);
        if (DialogButton("Dismiss", later_min, later_w, 0)) {
          update_dismissed_ = update.version;
          ImGui::CloseCurrentPopup();
        }
        NoteBox("update:dismiss");
        if (DialogButton("Get update", get_min, get_w, 1)) {
          std::string err;
          if (host_->OpenUpdate(&err)) {
            Notify("Updating GTA6 Director to " + update.version + "...", 1);
          } else {
            Notify(err.empty() ? "Could not start update." : err, 2);
          }
          ImGui::CloseCurrentPopup();
        }
        NoteBox("update:get");
        ImGui::SetCursorScreenPos(ImVec2(foot.x, foot.y));
        ImGui::Dummy(ImVec2(inner_w, btn_h));
        ImGui::PopStyleVar();
        ImGui::EndPopup();
      }
      ImGui::PopStyleVar(2);
    }
  }

  // The rest of the bar holds the window: pressed and dragged, it moves it. It comes after
  // every control, so that a control under the pointer always has it first.
  if (host_->HasWindow() && bar.w > 0 && bar.h > 0) {
    ImGui::SetCursorScreenPos(Min(bar));
    ImGui::InvisibleButton("##window-drag", ImVec2(bar.w, bar.h));
    if (ImGui::IsItemActivated()) {
      host_->Window(WindowAct::Grab);
    } else if (ImGui::IsItemActive()) {
      host_->Window(WindowAct::Drag);
    }
    if (ImGui::IsItemDeactivated()) host_->Window(WindowAct::Release);
    // A double click on a title bar fills the screen, as it maximises any window.
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
      host_->Window(WindowAct::FullScreen);
    }
  }
}

// --- the window's sides ----------------------------------------------------------------------

// Each side of the window is a thin window of its own, kept in front of every other, so that
// no panel or scroll bar that reaches the edge has the pointer first. A press takes hold of
// the side, or of both sides at a corner; the host's window follows the pointer until the
// button comes up, and the game's picture takes the new size. A picture that fills its screen
// has no sides to take hold of, as a maximised window has none: nothing is drawn over the top
// bar's corners then, and the pointer pushed into the screen's top right corner is on Close.
void DirectorUi::DrawWindowEdges() {
  if (!host_->HasWindow() || window_.full_screen) {
    edge_held_ = 0;
    return;
  }
  const float w = in_->width;
  const float h = in_->height;
  const float band = std::max(4.0f, px(5));
  const float corner = std::max(band * 3.0f, px(18));
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  struct Side {
    const char* id;
    ImVec2 pos;
    ImVec2 size;
  };
  const Side sides[] = {{"##edge-top", ImVec2(0, 0), ImVec2(w, band)},
                        {"##edge-bottom", ImVec2(0, h - band), ImVec2(w, band)},
                        {"##edge-left", ImVec2(0, band), ImVec2(band, h - band * 2.0f)},
                        {"##edge-right", ImVec2(w - band, band), ImVec2(band, h - band * 2.0f)}};
  int hovered = 0;
  for (const Side& side : sides) {
    if (side.size.x <= 0 || side.size.y <= 0) continue;
    ImGui::SetNextWindowPos(side.pos);
    ImGui::SetNextWindowSize(side.size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin(side.id, nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(3);
    ImGui::SetCursorScreenPos(side.pos);
    ImGui::InvisibleButton("##side", side.size);
    const int edges = EdgesAt(mouse.x, mouse.y, w, h, band, corner, window_.full_screen);
    if (ImGui::IsItemActivated() && edges != 0) {
      edge_held_ = edges;
      host_->ResizeWindow(edges);
    }
    if (ImGui::IsItemHovered()) hovered = edges;
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImGui::End();
  }
  if (edge_held_ != 0) {
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      host_->Window(WindowAct::Drag);
    } else {
      host_->Window(WindowAct::Release);
      edge_held_ = 0;
    }
  }
  const int shown = edge_held_ != 0 ? edge_held_ : hovered;
  if (shown != 0) {
    using namespace window_edge;
    const bool across = (shown & (kLeft | kRight)) != 0;
    const bool along = (shown & (kTop | kBottom)) != 0;
    const bool falling = shown == (kLeft | kTop) || shown == (kRight | kBottom);
    ImGui::SetMouseCursor(across && along ? (falling ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW)
                          : across        ? ImGuiMouseCursor_ResizeEW
                                          : ImGuiMouseCursor_ResizeNS);
  }
}

// --- the panels' edges -----------------------------------------------------------------------

namespace {

// Where a panel's edge is now: an x for the sides, a y for the timeline.
float EdgeOf(const Layout& layout, Splitter which) {
  switch (which) {
    case Splitter::Left: return layout.left.right();
    case Splitter::Right: return layout.right.x;
    case Splitter::Timeline: return layout.timeline.y;
    case Splitter::None: break;
  }
  return 0;
}

float& SizeOf(PanelSizes& sizes, Splitter which) {
  static float none = 0;
  switch (which) {
    case Splitter::Left: return sizes.left;
    case Splitter::Right: return sizes.right;
    case Splitter::Timeline: return sizes.timeline;
    case Splitter::None: break;
  }
  none = 0;
  return none;
}

const char* PanelWord(Splitter which) {
  return which == Splitter::Left ? "outliner" : which == Splitter::Right ? "properties panel" : "timeline";
}

constexpr Splitter kSplitters[] = {Splitter::Left, Splitter::Right, Splitter::Timeline};

}  // namespace

void DirectorUi::FollowSplitter() {
  split_hovered_ = Splitter::None;   // HandleSplitters finds it again
  if (split_held_ == Splitter::None) return;
  if (panels_.clean) {
    split_held_ = Splitter::None;   // clean view took the panels away: nothing is kept
    return;
  }
  const ImGuiIO& io = ImGui::GetIO();
  const bool across = split_held_ != Splitter::Timeline;
  if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    if (!ImGui::IsMousePosValid(&io.MousePos)) return;
    const float at = across ? io.MousePos.x : io.MousePos.y;
    // A press that does not move is no drag: the panel keeps the size it had.
    if (std::fabs(at - split_press_) >= std::max(2.0f, px(3))) split_moved_ = true;
    if (split_moved_) {
      SizeOf(split_live_, split_held_) = SplitterSize(split_held_, at - split_grab_, layout_, in_->width, in_->height);
    }
    return;
  }
  // Let go: the size is kept, in settings.json with the rest, once, where the drag ended.
  split_held_ = Splitter::None;
  if (!split_moved_) return;
  const PanelSizes& was = settings_.panels;
  if (split_live_.left == was.left && split_live_.right == was.right && split_live_.timeline == was.timeline) return;
  Settings changed = settings_;
  changed.panels = split_live_;
  ChangeSettings(changed);
}

void DirectorUi::HandleSplitters() {
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  for (const Splitter which : kSplitters) {
    const Rect band = SplitterBand(layout_, panels_, which);
    if (band.w <= 0 || band.h <= 0) continue;
    ImGui::SetCursorScreenPos(Min(band));
    ImGui::PushID(static_cast<int>(which));
    ImGui::InvisibleButton("##splitter", ImVec2(band.w, band.h));
    const bool hovered = ImGui::IsItemHovered();
    if (ImGui::IsItemActivated()) {
      if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        // The panel's size goes back to the layout's, as it was before it was ever dragged.
        split_held_ = Splitter::None;
        if (SizeOf(settings_.panels, which) != 0) {
          Settings changed = settings_;
          SizeOf(changed.panels, which) = 0;
          ChangeSettings(changed);
        }
      } else {
        const float at = which == Splitter::Timeline ? mouse.y : mouse.x;
        split_held_ = which;
        split_press_ = at;
        split_grab_ = at - EdgeOf(layout_, which);
        split_moved_ = false;
        split_live_ = panels_.sized;
      }
    }
    if (hovered) {
      split_hovered_ = which;
      if (split_held_ == Splitter::None) {
        Tooltip(std::string("Drag to size the ") + PanelWord(which) + "\nDouble-click for the size it takes by itself", {});
      }
    }
    ImGui::PopID();
  }
}

// Quiet until the pointer comes: a faint light along the seam under it, the accent while held.
void DirectorUi::DrawSplitters() {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float line = Pixel() * 2;
  for (const Splitter which : kSplitters) {
    const Rect band = SplitterBand(layout_, panels_, which);
    if (band.w <= 0 || band.h <= 0) continue;
    const bool held = split_held_ == which;
    ImGui::PushID(static_cast<int>(which));
    const float lit = Eased(ImGui::GetID("##splitter-lit"), held || split_hovered_ == which ? 1.0f : 0.0f);
    ImGui::PopID();
    if (lit <= 0.004f) continue;
    const ImU32 colour = held ? color::Accent() : Hex(0xFFFFFF, static_cast<uint32_t>(std::lround(64.0f * lit)));
    // Over the seam and a pixel beside it, on the panel's side of the band.
    if (which == Splitter::Timeline) {
      const float y = EdgeOf(layout_, which);
      list->AddRectFilled(ImVec2(band.x, y), ImVec2(band.right(), y + line), colour);
    } else {
      const float x = EdgeOf(layout_, which) - Pixel();
      list->AddRectFilled(ImVec2(x, band.y), ImVec2(x + line, band.bottom()), colour);
    }
  }
}

// One of the window's own buttons, a cell of the top bar flush with its top: nothing behind the
// icon until the pointer is over it, then a face as wide and high as the cell, as Windows 11
// lights a caption's buttons. The face stops at the bar's lower seam, which runs on under it.
// Close turns red under the pointer, the colour of removal, because it ends the game.
bool DirectorUi::WindowButton(const char* action_id, Icon icon, ImVec2 pos, ImVec2 size, bool danger) {
  const Action* action = FindAction(action_id);
  if (!action) return false;
  ImGui::SetCursorScreenPos(pos);
  ImGui::PushID(action_id);
  const bool clicked = ImGui::InvisibleButton("##window", size);
  const bool hovered = ImGui::IsItemHovered();
  const bool held = ImGui::IsItemActive();
  ImGui::PopID();
  ImDrawList* list = ImGui::GetWindowDrawList();
  const ImVec2 max(pos.x + size.x, pos.y + size.y - Pixel());
  if (danger && held) {
    // Pushed in: the red shaded darker from above.
    FillV(list, pos, max, Shade(color::kRecord, 0.55f), Shade(color::kRecord, 0.7f));
  } else if (danger && hovered) {
    FillV(list, pos, max, Blend(color::kRecord, IM_COL32_WHITE, 0.08f), Shade(color::kRecord, 0.78f));
  } else if (held) {
    FillV(list, pos, max, Hex(0x222222), Hex(0x2D2D2D));
  } else if (hovered) {
    FillV(list, pos, max, Hex(0x454545), Hex(0x383838));
  }
  const ImU32 colour = hovered || held ? color::kText : color::kTextDim;
  DrawIcon(list, icon, ImVec2(pos.x + size.x * 0.5f, pos.y + size.y * 0.5f + (held ? Pixel() : 0.0f)), px(16), colour);
  if (hovered) Tooltip(action->title, ShortcutText(*action));
  if (clicked) action->run();
  return clicked;
}

// --- status bar ------------------------------------------------------------------------------

bool DirectorUi::PadFlies() const { return settings_.flight.pad.on && host_->Pad().connected; }

void DirectorUi::DrawStatus() {
  ImDrawList* list = ImGui::GetWindowDrawList();
  const Rect& bar = layout_.status;
  FillV(list, Min(bar), Max(bar), Hex(0x212121), color::kBase);
  HLine(list, bar.x, bar.right(), bar.y, color::kSeam);
  HLine(list, bar.x, bar.right(), bar.y + Pixel(), IM_COL32(255, 255, 255, 13));
  const float y = bar.y + Pixel() + std::round((bar.h - Pixel() - fonts_.caption->FontSize) * 0.5f);

  // Right: the link to the game, the frame rate, the scale; a groove between each.
  const auto readout = [&](float right_edge, const std::string& text, ImU32 colour) {
    const float left = right_edge - TextWidth(fonts_.caption, text);
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(left, y), colour, text.c_str());
    return left;
  };
  char text[48];
  std::snprintf(text, sizeof(text), "%d%%", static_cast<int>(std::round(s_ * 100.0f)));
  float right = readout(bar.right() - px(12), text, color::kTextFaint) - px(11);
  EtchV(list, right, bar.y + px(6), bar.bottom() - px(5));
  std::snprintf(text, sizeof(text), "%d fps", doc_->film().fps);
  right = readout(right - px(10), text, color::kTextFaint) - px(11);
  EtchV(list, right, bar.y + px(6), bar.bottom() - px(5));
  // The picture's size, which is the window's: its sides and corners change it. The interface is laid out on a wider or
  // narrower sheet than the picture when the window has another shape, so its own width is not the picture's.
  std::snprintf(text, sizeof(text), "%d \xC3\x97 %d", static_cast<int>(std::lround(in_->height * in_->picture_aspect)),
                static_cast<int>(in_->height));
  right = readout(right - px(10), text, color::kTextFaint) - px(11);
  ImGui::SetCursorScreenPos(ImVec2(right + px(11), bar.y));
  ImGui::Dummy(ImVec2(TextWidth(fonts_.caption, text), bar.h));
  if (ImGui::IsItemHovered() && host_->HasWindow()) {
    Tooltip("The game's picture, as large as its window. Drag a side or a corner of the window to change it.", {});
  }
  EtchV(list, right, bar.y + px(6), bar.bottom() - px(5));
  const std::string link = in_->link.empty() ? (in_->connected ? "Connected to the game" : "Not connected") : in_->link;
  right = readout(right - px(10), link, in_->connected ? color::kTextDim : color::kTextFaint);

  // Left: live sync/streaming status, or active tool hint.
  std::string hint;
  std::string tip;
  ImU32 hint_color = color::kTextDim;
  const auto key_hint = [this]() -> std::string {
    if (!settings_.flight.pad.on) return "K";
    const auto pad = host_->Pad();
    if (!pad.connected) return "K";
    return pad.dualsense ? "K, or Cross on the controller," : "K, or A on the controller,";
  };
  const Item* camera = Camera();
  const int key = KeyState();
  const TravelNow travel = host_->TravelState();
  const ArrivalNow arrival = host_->Arrival();
  const double stood_for = host_->GameStandsFor();
  const bool tool_active = travel.going || phone_take_.active() || phone_take_.armed() ||
                           placing_ || placing_vehicle_ || props_.placing || light_following_ != 0 || flown_light_ != 0 || walk_actor_ != 0 || drive_vehicle_ != 0;
  if (travel.going) {
    hint = "Moving camera to " + travel.to + " \xE2\x80\x94 waiting for ground to stream in\xE2\x80\xA6";
  } else if (host_->GameStandsFor() > 3.0) {
    hint = "The game is busy loading or in its own menu. The picture goes on when it does.";
  } else if (phone_take_.active()) {
    hint = "Recording phone take. WASD walks, right mouse steers, Space finishes and opens export.";
  } else if (phone_take_.armed()) {
    hint = "Phone take ready. Frame your opening angle, then press Space to record (Cancel is on the Camera page).";
  } else if (placing_) {
    hint = "Placing actor. Click the ground in the picture to drop them (Esc cancels).";
  } else if (placing_vehicle_) {
    hint = "Placing vehicle. Click clear ground in the picture to put it down (Esc cancels).";
  } else if (props_.placing) {
    hint = "Placing prop. Click in the picture where it is to stand (Esc cancels).";
  } else if (light_following_ != 0) {
    hint = "Rotating light with mouse: drag sideways to turn, up/down to tilt (Shift rolls). Click or R keeps, Esc cancels.";
  } else if (flown_light_ != 0) {
    hint = LightFlightHint();
  } else if (walk_actor_ != 0) {
    hint = "Drawing walk path. Click the ground for each waypoint (Enter or Esc finishes).";
  } else if (drive_vehicle_ != 0) {
    hint = "Drawing drive path. Click the ground for each waypoint (Enter finishes, Esc gives it up).";
  } else if (doc_->playing()) {
    hint = in_->play_waits.empty() ? "Playing. Space pauses." : "Waiting for the scene to load. Space pauses.";
  } else if (doc_->paused()) {
    hint = "Paused. Space plays on from here.";
  } else if (!camera) {
    hint = "Add a camera with the + button in the outliner.";
  } else if (key == 2) {
    hint = "The view has changed since this key. K updates it, Del removes the key.";
  } else if (key == 3) {
    hint = "On a key of " + camera->name + ". Drag it on the timeline to retime it, Del removes it.";
  } else if (camera->keys.empty()) {
    hint = PadFlies() ? "Fly with the controller, or hold right mouse (WASD + Q/E). " + key_hint() + " sets your first camera key."
                      : "Hold right mouse to fly (WASD + Q/E). Press K or middle-click to set your first camera key.";
  } else if (camera->keys.size() == 1) {
    hint = "1 key set. Scrub the timeline, move the camera, and press " + key_hint() +
           " for a second key to make a path.";
  } else {
    hint = key_hint() + " keys " + camera->name + " here. [ and ] jump between keys. Space plays, F3 plays cinematic.";
  }
  if (!tool_active && arrival.can) {
    const StatusSync sync = StatusSyncOf(arrival);
    tip = hint;
    hint = sync.text;
    if (stood_for > 3.0) {
      hint += "  \xC2\xB7  Game loading/paused (" + std::to_string(static_cast<int>(std::floor(stood_for))) + "s)";
      hint_color = Hex(0xE8B858);
    } else {
      hint_color = sync.ready ? Hex(0x6ED49B) : Hex(0xE8B858);
    }
  }
  // Middle: what is running, this and the program with the game. Left out where the window is too narrow for all three.
  float hint_ends = right - px(12);
  if (const std::string version = host_->Version(); !version.empty()) {
    const std::string own = "Director " + version;
    const std::string runs_in = host_->RunsIn();
    const float own_wide = TextWidth(fonts_.caption, own);
    const float all = own_wide + (runs_in.empty() ? 0.0f : px(21) + TextWidth(fonts_.caption, runs_in));
    float x = std::round(bar.x + (bar.w - all) * 0.5f);
    if (x - bar.x > px(420) && x + all + px(24) < right) {
      hint_ends = x - px(24);
      list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(x, y), color::kTextFaint, own.c_str());
      if (!runs_in.empty()) {
        x += own_wide + px(10);
        EtchV(list, x, bar.y + px(6), bar.bottom() - px(5));
        list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(x + px(11), y), color::kTextFaint, runs_in.c_str());
      }
    }
  }
  const float hint_w = hint_ends - px(12) - bar.x;
  DrawTextFit(list, fonts_.caption, ImVec2(bar.x + px(12), y), hint_w, hint_color, hint);
  if (!tip.empty() && hint_w > 0) {
    ImGui::SetCursorScreenPos(ImVec2(bar.x + px(12), bar.y));
    ImGui::Dummy(ImVec2(hint_w, bar.h));
    if (ImGui::IsItemHovered()) Tooltip(tip, {});
  }
}

// --- toasts ----------------------------------------------------------------------------------

void DirectorUi::DrawToasts() {
  if (toasts_.empty()) return;
  ImDrawList* list = ImGui::GetForegroundDrawList();
  const Rect& area = layout_.picture;
  float y = area.bottom() - px(18);
  for (size_t i = toasts_.size(); i-- > 0;) {
    const Toast& toast = toasts_[i];
    const float fade = std::min(1.0f, std::min(toast.age / 0.12f, (ToastSeconds(toast.text) - toast.age) / 0.5f));
    if (fade <= 0) continue;
    // One wider than the picture goes on in lines below: a still's says at its end which of its files are missing and why.
    const float width = std::min(TextWidth(fonts_.body, toast.text) + px(36), area.w - px(36));
    const float wrap = width - px(34);
    const float height = fonts_.body->CalcTextSizeA(fonts_.body->FontSize, FLT_MAX, wrap, toast.text.c_str()).y + px(18);
    const ImVec2 box_min(area.right() - px(18) - width, y - height);
    const ImVec2 box_max(area.right() - px(18), y);
    if (record_boxes_ && i + 1 == toasts_.size()) boxes_["toast"] = Rect{box_min.x, box_min.y, width, height};
    const ImU32 bar = toast.level == 1 ? color::kGo : toast.level == 2 ? color::kRecord : color::Accent();
    const int first = list->VtxBuffer.Size;
    SoftShadow(list, box_min, box_max, px(7), px(10), 130);
    Raised(list, box_min, box_max, px(7), Hex(0x3A3A3A), Hex(0x2C2C2C));
    const ImVec2 bar_min(box_min.x + px(9), box_min.y + px(9));
    const ImVec2 bar_max(box_min.x + px(12), box_max.y - px(9));
    list->AddRectFilled(bar_min, bar_max, bar, px(1.5f));
    list->PushClipRect(box_min, ImVec2(box_max.x - px(10), box_max.y), true);
    list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(box_min.x + px(22), box_min.y + px(9)), color::kText,
                  toast.text.c_str(), nullptr, wrap);
    list->PopClipRect();
    Fade(list, first, fade);
    y -= height + px(9);
  }
}

// --- command palette ---------------------------------------------------------------------------

void DirectorUi::DrawPalette() {
  if (!palette_open_) return;
  std::vector<std::string> titles;
  titles.reserve(actions_.size());
  for (const Action& action : actions_) titles.push_back(action.title);
  const std::vector<size_t> found = FilterCommands(titles, palette_query_, 9);
  if (palette_index_ >= static_cast<int>(found.size())) palette_index_ = std::max(0, static_cast<int>(found.size()) - 1);

  const float width = std::min(px(600), in_->width - px(40));
  const float row = px(36);
  const float input_height = px(56);
  const float list_height = found.empty() ? row : row * static_cast<float>(found.size());
  const float height = input_height + list_height + px(40);
  const ImVec2 panel_min(std::round((in_->width - width) * 0.5f), std::round(in_->height * 0.16f));
  const ImVec2 panel_max(panel_min.x + width, panel_min.y + height);

  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(ImVec2(in_->width, in_->height));
  if (palette_focus_) ImGui::SetNextWindowFocus();
  ImGui::Begin("##palette", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoSavedSettings);
  ImDrawList* list = ImGui::GetWindowDrawList();
  list->AddRectFilled(ImVec2(0, 0), ImVec2(in_->width, in_->height), IM_COL32(0, 0, 0, 125));
  SoftShadowOutside(list, panel_min, panel_max, px(6), px(24), 92);
  Raised(list, panel_min, panel_max, px(6), Hex(0x323232), Hex(0x252525));

  // Query, in a field of its own.
  const ImVec2 field_min(panel_min.x + px(10), panel_min.y + px(10));
  const ImVec2 field_max(panel_max.x - px(10), panel_min.y + input_height - px(6));
  Recessed(list, field_min, field_max, px(7), color::kInset);
  DrawIcon(list, Icon::Search, ImVec2(field_min.x + px(19), (field_min.y + field_max.y) * 0.5f), px(17), color::kTextDim);
  ImGui::SetCursorScreenPos(ImVec2(field_min.x + px(38),
                                   field_min.y + std::round((field_max.y - field_min.y - fonts_.title->FontSize) * 0.5f) - px(2)));
  ImGui::PushFont(fonts_.title);
  ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, px(2)));
  ImGui::SetNextItemWidth(field_max.x - field_min.x - px(50));
  if (palette_focus_) {
    ImGui::SetKeyboardFocusHere();
    palette_focus_ = false;
  }
  const bool enter = ImGui::InputTextWithHint("##query", "Type what you want to do", palette_query_,
                                              sizeof(palette_query_), ImGuiInputTextFlags_EnterReturnsTrue);
  if (ImGui::IsItemEdited()) palette_index_ = 0;
  ImGui::PopStyleVar();
  ImGui::PopStyleColor();
  ImGui::PopFont();

  if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true)) palette_index_ = std::min(palette_index_ + 1, std::max(0, static_cast<int>(found.size()) - 1));
  if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true)) palette_index_ = std::max(palette_index_ - 1, 0);

  // Results.
  int run = -1;
  float y = panel_min.y + input_height;
  if (found.empty()) {
    list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(panel_min.x + px(20), y + std::round((row - fonts_.body->FontSize) * 0.5f)),
                  color::kTextFaint, "No action matches. Try another word, like key, camera or look.");
  }
  for (size_t i = 0; i < found.size(); ++i) {
    const Action& action = actions_[found[i]];
    const ImVec2 row_min(panel_min.x + px(8), y + px(2));
    const ImVec2 row_max(panel_max.x - px(8), y + row - px(2));
    ImGui::SetCursorScreenPos(row_min);
    ImGui::PushID(static_cast<int>(i));
    if (ImGui::InvisibleButton("##result", ImVec2(row_max.x - row_min.x, row_max.y - row_min.y))) run = static_cast<int>(i);
    if (ImGui::IsItemHovered() && (ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0)) {
      palette_index_ = static_cast<int>(i);
    }
    ImGui::PopID();
    const bool current = static_cast<int>(i) == palette_index_;
    if (current) {
      Raised(list, row_min, row_max, px(6), Hex(0x4A4A4A), Hex(0x3C3C3C));
      list->AddRectFilled(ImVec2(row_min.x + px(4), row_min.y + px(8)), ImVec2(row_min.x + px(7), row_max.y - px(8)), color::Accent(), px(1.5f));
    }
    const float text_y = y + std::round((row - fonts_.body->FontSize) * 0.5f);
    float right = row_max.x - px(10);
    const std::string shortcut = ShortcutText(action);
    if (!shortcut.empty()) {
      const float cap = KeyCap(list, ImVec2(0, 0), shortcut, false);
      KeyCap(list, ImVec2(right - cap, y + std::round((row - fonts_.caption->FontSize - px(5)) * 0.5f)), shortcut);
      right -= cap + px(12);
    }
    right -= TextWidth(fonts_.caption, action.group);
    list->AddText(fonts_.caption, fonts_.caption->FontSize,
                  ImVec2(right, y + std::round((row - fonts_.caption->FontSize) * 0.5f)),
                  current ? color::kTextDim : color::kTextFaint, action.group.c_str());
    // The title has what the group and the keys leave of the row.
    const float text_x = row_min.x + px(16);
    DrawTextFit(list, fonts_.body, ImVec2(text_x, text_y), right - px(12) - text_x, current ? color::kText : color::kTextDim,
                action.title);
    y += row;
  }
  if (found.empty()) y += row;

  EtchH(list, panel_min.x + px(10), panel_max.x - px(10), y + px(5));
  float hint_x = panel_min.x + px(18);
  const float hint_y = y + px(14);
  const auto hint = [&](const char* key, const char* text) {
    hint_x += KeyCap(list, ImVec2(hint_x, hint_y), key) + px(6);
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(hint_x, hint_y + px(2)), color::kTextFaint, text);
    hint_x += TextWidth(fonts_.caption, text) + px(16);
  };
  hint("Enter", "run");
  hint("Up", "and");
  hint("Down", "choose");
  hint("Esc", "close");

  if (enter && !found.empty()) run = palette_index_;
  const bool outside = ImGui::IsMouseClicked(0) && !ImGui::IsMouseHoveringRect(panel_min, panel_max, false);
  ImGui::End();

  if (run >= 0 && run < static_cast<int>(found.size())) {
    palette_open_ = false;
    actions_[found[static_cast<size_t>(run)]].run();
  } else if (outside) {
    palette_open_ = false;
  }
}

// --- shortcut sheet ----------------------------------------------------------------------------

namespace {

// What the sheet calls the actions whose own titles are longer than a row of it.
constexpr struct {
  const char* id;
  const char* title;
} kSheetTitles[] = {
    {"cine-segment", "Preview between two keys"},
    {"camera-view", "Look through the camera, or fly"},
    {"unkey", "Remove what is picked, or the key"},
    {"rotate-actors", "Move or turn the picked actors"},
    {"duplicate-actor", "Duplicate the picked actor"},
    {"copy-performances", "Copy performances or the actor"},
    {"paste-performances", "Paste performances or the actor"},
    {"take-still", "Take a still"},
};

}  // namespace

std::vector<DirectorUi::SheetGroup> DirectorUi::SheetGroups() const {
  // The keys of the flight are the keymap's own (Settings > Keys): no action of the editor's has them.
  // The right mouse button and the wheel are always the flight's.
  const Keymap& keys = settings_.keys;
  std::vector<SheetGroup> groups = {{"Flying", {}}};
  // One row for the first key of each binding, in the order its title names them; a dash for one
  // without, and no row when none has a key.
  const auto first_keys = [&keys](const char* title, std::initializer_list<const char*> ids) {
    SheetRow row{title, {}};
    bool any = false;
    for (const char* id : ids) {
      std::string key = ChordText(keys.Get(id, 0));
      if (key.empty()) key = ChordText(keys.Get(id, 1));
      any = any || !key.empty();
      row.keys.push_back(key.empty() ? std::string("\xE2\x80\x93") : key);
    }
    if (!any) row.keys.clear();
    return row;
  };
  // One row for both keys of a binding.
  const auto both_keys = [&keys](const char* title, const char* id) {
    SheetRow row{title, {}};
    for (int slot = 0; slot < 2; ++slot) {
      const std::string key = ChordText(keys.Get(id, slot));
      if (!key.empty()) row.keys.push_back(key);
    }
    return row;
  };
  for (const SheetRow& row : {
           first_keys("Open or close the editor", {"free-camera"}),
           SheetRow{"Hold to fly and look around", {"Right mouse"}},
           first_keys("Forward, left, back, right", {"fly-forward", "fly-left", "fly-back", "fly-right"}),
           both_keys("Up", "fly-up"),
           both_keys("Down", "fly-down"),
           first_keys("Faster, slower while held", {"fly-fast", "fly-slow"}),
           first_keys("Raise, lower the fly speed", {"speed-up", "speed-down"}),
           first_keys("Roll left, right", {"roll-left", "roll-right"}),
           first_keys("Level the camera", {"level"}),
           SheetRow{"Zoom", {"Wheel"}},
           first_keys("Key while flying", {"place-key"}),
           first_keys("Take the last camera key away", {"remove-key"}),
       }) {
    if (!row.keys.empty()) groups.front().rows.push_back(row);
  }
  // And the controller's, while one flies the camera.
  if (PadFlies()) {
    SheetGroup pad{"Controller", {}};
    for (const PadRow& one : PadRows(settings_.flight.pad.layout, host_->Pad().dualsense)) {
      SheetRow row{one.does, {}};
      const std::string control = one.control;
      for (size_t from = 0; from < control.size();) {   // "RT, LT": a cap for each
        const size_t comma = std::min(control.find(", ", from), control.size());
        row.keys.push_back(control.substr(from, comma - from));
        from = comma + 2;
      }
      pad.rows.push_back(std::move(row));
    }
    groups.push_back(std::move(pad));
  }
  // The actions that have a key, their groups in the order they first appear in the registry.
  const auto list = [&groups](const std::string& title, SheetRow row) {
    if (row.keys.empty()) return;
    auto group = std::find_if(groups.begin(), groups.end(), [&](const SheetGroup& one) { return one.title == title; });
    if (group == groups.end()) group = groups.insert(groups.end(), SheetGroup{title, {}});
    group->rows.push_back(std::move(row));
  };
  for (const Action& action : actions_) {
    std::string title = action.title;
    for (const auto& one : kSheetTitles) {
      if (action.id == one.id) title = one.title;
    }
    if (const std::string key = ShortcutText(action); !key.empty()) list(action.group, {title, {key}});
    // The key that stops is the watcher's alone (core/director_keys.h), beside the one that plays.
    if (action.id == "cinematic") list(action.group, first_keys("Stop playing", {"stop"}));
  }
  return groups;
}

void DirectorUi::DrawShortcutSheet() {
  if (!shortcuts_open_) return;
  const std::vector<SheetGroup> groups = SheetGroups();
  // Two columns of groups when the window is wide enough for them; more, a little narrower where they
  // have to be, when they would run past the window's foot (2026-12-09: at the editor's own size a
  // 1280x720 window cut the sheet off); and where even those would, lower rows.
  const float chrome = px(64) + px(12);
  const float room = in_->height - px(40);
  const float across = in_->width - px(60);
  const int most = std::clamp(static_cast<int>(across / px(290)), 1, 4);
  float row = 0;
  size_t columns = 1;
  std::vector<float> group_heights;
  for (const float units : {29.0f, 26.0f, 23.0f}) {
    row = px(units);
    group_heights.clear();
    for (const SheetGroup& group : groups) {
      group_heights.push_back(px(36) + row * static_cast<float>(group.rows.size()) + px(10));
    }
    columns = static_cast<size_t>(SheetColumns(group_heights, most, chrome, room));
    if (SheetHeight(group_heights, static_cast<int>(columns), chrome) <= room) break;
  }
  const float column = std::min(px(330), std::floor(across / static_cast<float>(columns)));
  const std::vector<int> places = SheetPlaces(group_heights, static_cast<int>(columns));
  const float height = SheetHeight(group_heights, static_cast<int>(columns), chrome);
  const float width = column * static_cast<float>(columns) + px(20);
  const ImVec2 panel_min(std::round((in_->width - width) * 0.5f), std::round(std::max(px(20), (in_->height - height) * 0.5f)));
  const ImVec2 panel_max(panel_min.x + width, panel_min.y + height);

  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(ImVec2(in_->width, in_->height));
  ImGui::SetNextWindowFocus();
  ImGui::Begin("##shortcuts", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoSavedSettings);
  ImDrawList* list = ImGui::GetWindowDrawList();
  list->AddRectFilled(ImVec2(0, 0), ImVec2(in_->width, in_->height), IM_COL32(0, 0, 0, 125));
  SoftShadowOutside(list, panel_min, panel_max, px(6), px(24), 92);
  Raised(list, panel_min, panel_max, px(6), Hex(0x323232), Hex(0x252525));
  list->AddText(fonts_.title, fonts_.title->FontSize, ImVec2(panel_min.x + px(20), panel_min.y + px(18)), color::kText,
                "Keyboard shortcuts");
  const Action* toggle = FindAction("shortcuts");
  const std::string key = toggle ? ShortcutText(*toggle) : std::string();
  const std::string close = key.empty() ? std::string("Esc closes") : "Esc or " + key + " closes";
  list->AddText(fonts_.caption, fonts_.caption->FontSize,
                ImVec2(panel_max.x - px(20) - TextWidth(fonts_.caption, close), panel_min.y + px(22)), color::kTextFaint,
                close.c_str());

  if (record_boxes_) boxes_["shortcuts"] = Rect{panel_min.x, panel_min.y, width, height};
  std::vector<float> column_y(columns, panel_min.y + px(58));
  for (size_t g = 0; g < groups.size(); ++g) {
    const size_t c = static_cast<size_t>(places[g]);
    const float x = panel_min.x + px(20) + column * static_cast<float>(c);
    float& y = column_y[c];
    if (record_boxes_) boxes_["shortcuts:" + groups[g].title] = Rect{x, y, column - px(20), group_heights[g]};
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(x, y + px(8)), color::kTextDim, groups[g].title.c_str());
    EtchH(list, x, x + column - px(20), y + px(29));
    y += px(36);
    for (const SheetRow& one : groups[g].rows) {
      // Its keys at the right, in their order.
      float left = x + column - px(20);
      for (size_t k = one.keys.size(); k-- > 0;) {
        left -= KeyCap(list, ImVec2(0, 0), one.keys[k], false);
        KeyCap(list, ImVec2(left, y + std::round((row - fonts_.caption->FontSize - px(5)) * 0.5f)), one.keys[k]);
        left -= px(4);
      }
      const float wide = left - px(12) - x;
      DrawTextFit(list, fonts_.body, ImVec2(x, y + std::round((row - fonts_.body->FontSize) * 0.5f)), wide, color::kText,
                  one.title);
      if (record_boxes_ && TextWidth(fonts_.body, one.title) > wide) boxes_["shortcuts-cut"] = Rect{x, y, wide, row};
      y += row;
    }
    y += px(10);
  }
  const bool outside = ImGui::IsMouseClicked(0) && !ImGui::IsMouseHoveringRect(panel_min, panel_max, false);
  ImGui::End();
  if (outside) shortcuts_open_ = false;
}

// --- closing the game ------------------------------------------------------------------------

// The close button ends the game, and nothing of the film is saved anywhere yet, so it asks
// first. Esc, Cancel or a click outside keeps the game.
void DirectorUi::DrawCloseQuestion() {
  if (!close_question_) return;
  const char* title = "Close the game?";
  const std::string text = doc_->dirty() ? "The game shuts down, and the changes to " + FilmName() +
                                               " that are not saved go with it. File, Save the film keeps them."
                                         : std::string("The game shuts down.");
  const char* body = text.c_str();
  const float width = std::min(px(440), in_->width - px(40));
  const float pad = px(20);
  const float text_width = width - pad * 2;
  const float body_height = fonts_.body->CalcTextSizeA(fonts_.body->FontSize, FLT_MAX, text_width, body).y;
  const float button_height = px(32);
  const float height = pad + fonts_.title->FontSize + px(10) + body_height + px(22) + button_height + pad;
  const ImVec2 panel_min(std::round((in_->width - width) * 0.5f),
                         std::round(std::max(px(20), (in_->height - height) * 0.42f)));
  const ImVec2 panel_max(panel_min.x + width, panel_min.y + height);

  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(ImVec2(in_->width, in_->height));
  ImGui::SetNextWindowFocus();
  ImGui::Begin("##close-question", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoSavedSettings);
  ImDrawList* list = ImGui::GetWindowDrawList();
  list->AddRectFilled(ImVec2(0, 0), ImVec2(in_->width, in_->height), IM_COL32(0, 0, 0, 125));
  SoftShadowOutside(list, panel_min, panel_max, px(6), px(24), 92);
  Raised(list, panel_min, panel_max, px(6), Hex(0x323232), Hex(0x252525));
  float y = panel_min.y + pad;
  list->AddText(fonts_.title, fonts_.title->FontSize, ImVec2(panel_min.x + pad, y), color::kText, title);
  y += fonts_.title->FontSize + px(10);
  list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(panel_min.x + pad, y), color::kTextDim, body, nullptr,
                text_width);

  // Cancel, then Close at the far right, in red as everything that removes something.
  const auto button_width = [&](const char* label) { return std::max(px(92), TextWidth(fonts_.body, label) + px(32)); };
  const auto text_button = [&](const char* label, ImVec2 min, float button_w, bool danger) {
    ImGui::SetCursorScreenPos(min);
    const bool clicked = ImGui::InvisibleButton(label, ImVec2(button_w, button_height));
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    const ImVec2 max(min.x + button_w, min.y + button_height);
    SoftShadow(list, min, max, px(6), px(2.5f), 80);
    if (danger) {
      const ImU32 top = held ? Shade(color::kRecord, 0.62f)
                        : hovered ? Blend(color::kRecord, IM_COL32_WHITE, 0.1f)
                                  : color::kRecord;
      Raised(list, min, max, px(6), top, Shade(top, 0.8f));
    } else {
      ButtonFace(list, min, max, px(6), held ? Face::Held : hovered ? Face::Hover : Face::Rest);
    }
    const float label_width = TextWidth(fonts_.body, label);
    list->AddText(fonts_.body, fonts_.body->FontSize,
                  ImVec2(std::round(min.x + (button_w - label_width) * 0.5f),
                         std::round(min.y + (button_height - fonts_.body->FontSize) * 0.5f) + (held ? Pixel() : 0.0f)),
                  danger ? IM_COL32_WHITE : color::kText, label);
    return clicked;
  };
  const float close_width = button_width("Close");
  const float cancel_width = button_width("Cancel");
  const ImVec2 close_min(panel_max.x - pad - close_width, panel_max.y - pad - button_height);
  const ImVec2 cancel_min(close_min.x - px(10) - cancel_width, close_min.y);
  const bool cancel = text_button("Cancel", cancel_min, cancel_width, false);
  const bool close = text_button("Close", close_min, close_width, true);
  const bool outside = ImGui::IsMouseClicked(0) && !ImGui::IsMouseHoveringRect(panel_min, panel_max, false);
  ImGui::End();

  if (close) {
    close_question_ = false;
    host_->Window(WindowAct::Close);
    Notify("Closing the game.");
  } else if (cancel || outside) {
    close_question_ = false;
  }
}

}  // namespace gta6d::ui
