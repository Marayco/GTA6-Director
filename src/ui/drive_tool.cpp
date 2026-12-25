// A film vehicle's drives in the editor (core/drive.h, core/drive_plan.h). As an actor's walks are (walk_tool.cpp):
// drawn in the picture with a glow under them (a flight up
// in the air, each of its points on a stalk down to its shadow), put down point by point with the drive
// tool, set on the Vehicle page, and shown as bars in the vehicle's lane on the timeline. Where a drive
// stops because it would run into something (the bake, core/drive_plan.h BakeDrives) its path is dashed
// red from there, the picture marks the place, and the page and the bar say so.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/cast.h"
#include "core/drive_plan.h"
#include "core/timeline_snap.h"
#include "core/vehicle_kinds.h"
#include "core/walk_plan.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr const char* kDrawGesture = "draw-drive";
constexpr const char* kPointGesture = "drag-drive-point";
constexpr const char* kBarGesture = "drag-drive";
constexpr const char* kShapeGesture = "shape-drive";
constexpr const char* kSpeedGesture = "speed-drive";
constexpr float kPointReach = 0.014f;     // of the picture's height around a point, as a walk's
constexpr float kLowest = 2.0f;           // a flight's points: never nearer the ground than this
constexpr float kHighest = 600.0f;
constexpr float kRaiseStep = 5.0f;        // the page's Raise and Lower
constexpr float kKmh = 3.6f;              // km/h in a metre a second
constexpr float kFarthest = 400.0f;
constexpr float kGroundLook = 2000.0f;    // how far under a flight's point its ground is looked for
constexpr ImU32 kWarning = Hex(0xE8B04A); // an actor in a drive's way: told, not held

const Item* VehicleOf(const Document& doc, int id) {
  if (id == 0) return nullptr;
  for (const Item& item : doc.shot().items) {
    if (item.id == id && item.kind == ItemKind::Vehicle) return &item;
  }
  return nullptr;
}

const char* NameOf(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id) return item.name.c_str();
  }
  return "something";
}

// The height a new flight of this kind is drawn at: a helicopter's 30 m, a jet's 150 m, one of the city's
// planes 60 m, a drone's 5 m.
float FlightHeightOf(const std::string& kit) {
  VehicleKind kind;
  if (ParseVehicleKind(kit, &kind)) {
    if (kind.group == VehicleGroup::Jets) return 150.0f;
    if (kind.group == VehicleGroup::Helicopters) return 30.0f;
    if (kind.group == VehicleGroup::Planes && !IsCityDrone(kit)) return 60.0f;
  }
  return 5.0f;
}

// How much - and + (and a notch of the wheel) change a flight's height: finer near the ground.
float HeightStepUp(float height) { return height < 10.0f ? 1.0f : height < 100.0f ? 5.0f : 10.0f; }
float HeightStepDown(float height) { return HeightStepUp(height - 0.001f); }

// "0:04.12": minutes, seconds and the frame within that second.
std::string ClockOf(int frame, int fps) {
  frame = std::max(0, frame);
  fps = std::max(1, fps);
  const int seconds = frame / fps;
  char text[32];
  std::snprintf(text, sizeof(text), "%d:%02d.%02d", seconds / 60, seconds % 60, frame % fps);
  return text;
}

// "Drive 29.4 m, 7.7 s"; a flight's "Flight ...", a recorded one's by its name.
std::string DriveText(const Drive& drive, const DriveBlock& block, bool air) {
  char text[96];
  std::snprintf(text, sizeof(text), "%s %.1f m, %.1f s", !drive.take.empty() ? drive.name.c_str() : air ? "Flight" : "Drive",
                block.metres, block.seconds);
  return text;
}

bool SameDrive(const Drive& a, const Drive& b) {
  return a.points == b.points && a.name == b.name && a.take.size() == b.take.size();
}

// Where `drive` (by its path) is among `drives` once they were settled; `was` when it is not found.
int IndexOfDrive(const std::vector<Drive>& drives, const Drive& drive, int was) {
  for (size_t i = 0; i < drives.size(); ++i) {
    if (SameDrive(drives[i], drive)) return static_cast<int>(i);
  }
  return was;
}

// Points drawn as dashes, for the part of a path a vehicle never gets to.
void DashedRun(ImDrawList* list, const std::vector<ImVec2>& run, ImU32 colour, float width, float dash, float gap) {
  float left = dash;   // of the dash under way
  bool on = true;
  for (size_t i = 1; i < run.size(); ++i) {
    ImVec2 a = run[i - 1];
    const ImVec2 b = run[i];
    float length = std::hypot(b.x - a.x, b.y - a.y);
    while (length > 0.0f) {
      const float piece = std::min(left, length);
      const float t = piece / length;
      const ImVec2 c(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
      if (on) list->AddLine(a, c, colour, width);
      a = c;
      length -= piece;
      left -= piece;
      if (left <= 0.0f) {
        on = !on;
        left = on ? dash : gap;
      }
    }
  }
}

}  // namespace

// --- what others read ---------------------------------------------------------------------------------

int DirectorUi::DriveToolItem() const { return drive_vehicle_; }

bool DirectorUi::PickedDrive(int* item, int* index) const {
  const Item* vehicle = VehicleOf(*doc_, drive_item_);
  if (!vehicle || drive_index_ < 0 || drive_index_ >= static_cast<int>(vehicle->drives.size())) return false;
  if (item) *item = drive_item_;
  if (index) *index = drive_index_;
  return true;
}

// --- the film's drives ----------------------------------------------------------------------------------

void DirectorUi::StoreDrives(int item_id, std::vector<Drive> drives, const char* label, const char* gesture) {
  const Item* vehicle = VehicleOf(*doc_, item_id);
  if (!vehicle) return;
  const int fps = std::max(1, doc_->film().fps);
  Item copy = *vehicle;
  copy.drives = std::move(drives);
  SettleDrives(&copy, fps);
  const int end = DrivesEnd(DriveBlocks(copy, fps));
  // The drives and the shot's length in one undo step: a gesture of its own when none was given.
  const char* step = gesture && *gesture ? gesture : "store-drives";
  if (Item* edit = doc_->EditItem(item_id, label, step)) edit->drives = std::move(copy.drives);
  // The shot grows with the drives, as with an actor's walks.
  if (end > doc_->shot().length) {
    if (Shot* shot = doc_->EditShot(label, step)) shot->length = end;
  }
  if (step != gesture) doc_->EndGesture();
  // The tool's own change: FollowDrawnDrive takes the drive drawn as it now is.
  drive_revision_ = doc_->revision();
}

std::vector<Drive> DirectorUi::DrivesMovedBy(const Item& item, const std::vector<Drive>& from, const float by[3]) const {
  const VehicleMover mover = DriveTimingOf(item.kit).mover;
  std::vector<Drive> moved = from;
  for (Drive& drive : moved) {
    for (WalkPoint& point : drive.points) {
      const float was[3] = {point[0], point[1], point[2]};
      point = {was[0] + by[0], was[1] + by[1], was[2] + by[2]};
      // On the ground, each onto the floor under where it goes; a flight keeps its height over the ground
      // the vehicle was moved over, and a boat its water.
      float floor = 0;
      if (mover == VehicleMover::Ground && FloorUnder(point.data(), &floor)) point[1] = floor;
    }
  }
  return moved;
}

void DirectorUi::FollowDrawnDrive() {
  if (drive_drawn_ < 0) return;
  const Item* vehicle = VehicleOf(*doc_, drive_vehicle_);
  const int count = vehicle ? static_cast<int>(vehicle->drives.size()) : 0;
  int found = -1;
  if (doc_->revision() == drive_revision_) {
    // Nothing but the tool wrote since: its index holds.
    found = drive_drawn_ < count ? drive_drawn_ : -1;
  } else if (vehicle) {
    found = drive_drawn_ < count && SameDrive(vehicle->drives[static_cast<size_t>(drive_drawn_)], drawn_drive_)
                ? drive_drawn_
                : IndexOfDrive(vehicle->drives, drawn_drive_, -1);
  }
  if (found != drive_drawn_ && drive_item_ == drive_vehicle_ && drive_index_ == drive_drawn_) {
    drive_index_ = found;
    if (found < 0) drive_point_ = -1;
  }
  drive_drawn_ = found;
  drive_revision_ = doc_->revision();
  if (found >= 0) drawn_drive_ = vehicle->drives[static_cast<size_t>(found)];
}

void DirectorUi::StartDriveTool(int item_id) {
  if (!host_->CanDrive()) {
    Notify("Vehicles stay where they are put in this game: there are no drives yet.", 2);
    return;
  }
  const Item* vehicle = VehicleOf(*doc_, item_id);
  if (!vehicle) {
    Notify("Add a vehicle first: a drive is a vehicle's.", 2);
    return;
  }
  if (!host_->CanDriveKind(vehicle->kit)) {
    Notify("Only vehicles on wheels have drives in this game so far: this one stays where it is put.", 2);
    return;
  }
  const VehicleMover mover = DriveTimingOf(vehicle->kit).mover;
  if (mover == VehicleMover::Fixed) {
    Notify(vehicle->name + " stays where it is put: a gun has no drives.", 2);
    return;
  }
  if (vehicle->hidden) {
    Notify("Show " + vehicle->name + " first: a hidden vehicle's drives are not drawn.", 2);
    return;
  }
  if (placing_) return;
  if (placing_vehicle_) {
    Notify("Click to put the new vehicle down first; then draw its drive.", 2);
    return;
  }
  const std::string name = vehicle->name;
  const std::string kit = vehicle->kit;
  // One tool at a time: a walk being drawn, a vehicle turning with the mouse and a light being picked end.
  EndWalkTool();
  EndDriveTool(true);
  if (vehicle_following_) EndVehicleFollowing(true);
  if (props_.placing) EndPlacingProp(true);
  if (props_.following) EndPropFollowing(true);
  if (picking_light_) EndPickingLight();
  StopPlayback();
  drive_vehicle_ = item_id;
  drive_drawn_ = -1;
  drive_extending_ = false;
  drive_height_ = FlightHeightOf(kit);
  vehicle_ = item_id;
  page_ = Page::Vehicle;
  panels_.right = true;
  Notify(mover == VehicleMover::Air
             ? "Click the ground under each point of " + name + "'s flight. Enter, a double click or a right click ends it; "
               "Esc gives it up."
             : "Click the ground for each point of " + name + "'s drive. Enter, a double click or a right click ends it; "
               "Esc gives it up.");
}

void DirectorUi::ExtendDrive(int item_id, int drive_index) {
  const Item* vehicle = VehicleOf(*doc_, item_id);
  if (!vehicle || drive_index < 0 || drive_index >= static_cast<int>(vehicle->drives.size())) return;
  if (!vehicle->drives[static_cast<size_t>(drive_index)].take.empty()) return;
  const VehicleMover mover = DriveTimingOf(vehicle->kit).mover;
  if (mover == VehicleMover::Fixed || vehicle->hidden || placing_ || placing_vehicle_) return;
  const Drive target = vehicle->drives[static_cast<size_t>(drive_index)];
  const std::string name = vehicle->name;
  const std::string kit = vehicle->kit;
  float height = FlightHeightOf(kit);
  if (mover == VehicleMover::Air && !target.points.empty()) {
    const WalkPoint& last = target.points.back();
    height = std::max(1.0f, last[1] - GroundUnderDrivePoint(*vehicle, last));
  }
  EndWalkTool();
  EndDriveTool(true);
  if (vehicle_following_) EndVehicleFollowing(true);
  if (props_.placing) EndPlacingProp(true);
  if (props_.following) EndPropFollowing(true);
  if (picking_light_) EndPickingLight();
  StopPlayback();
  drive_vehicle_ = item_id;
  drive_drawn_ = drive_index;
  drive_extending_ = true;
  drawn_drive_ = target;
  drive_revision_ = doc_->revision();
  drive_height_ = height;
  drive_item_ = item_id;
  drive_index_ = drive_index;
  drive_point_ = static_cast<int>(target.points.size()) - 1;
  drive_focus_ = true;
  walk_focus_ = false;
  vehicle_focus_ = false;
  vehicle_ = item_id;
  page_ = Page::Vehicle;
  panels_.right = true;
  Notify(mover == VehicleMover::Air
             ? "Click the ground under each point to extend " + name + "'s flight. Enter, a double click or a right click ends it; Esc cancels."
             : "Click the ground to extend " + name + "'s drive. Enter, a double click or a right click ends it; Esc cancels.");
}

void DirectorUi::EndDriveTool(bool keep) {
  if (drive_vehicle_ == 0) return;
  FollowDrawnDrive();
  const int vehicle = drive_vehicle_;
  const int drawn = drive_drawn_;
  const bool extending = drive_extending_;
  const Drive was = drawn_drive_;
  drive_vehicle_ = 0;
  drive_drawn_ = -1;
  drive_extending_ = false;
  if (drawn < 0) {
    // Its points were all taken back (Backspace): a step that drew and took back is nothing, and what
    // there was to redo before it is there again.
    doc_->AbandonGesture(kDrawGesture);
    return;
  }
  if (keep) {
    doc_->EndGesture();
    return;
  }
  // Given up (Esc): when extending an existing drive, only roll back the points added in this gesture;
  // never delete the pre-existing drive.
  doc_->AbandonGesture(kDrawGesture);
  if (extending) {
    Notify("Cancelled extending the drive.");
    return;
  }
  if (const Item* item = VehicleOf(*doc_, vehicle)) {
    for (size_t i = 0; i < item->drives.size(); ++i) {
      const Drive& left = item->drives[i];
      const bool part = left.take.empty() && !left.points.empty() && left.points.size() <= was.points.size() &&
                        std::equal(left.points.begin(), left.points.end(), was.points.begin());
      if (!part) continue;
      std::vector<Drive> drives = item->drives;
      drives.erase(drives.begin() + static_cast<std::ptrdiff_t>(i));
      StoreDrives(vehicle, std::move(drives), "Give up drive", "");
      break;
    }
  }
  if (drive_item_ == vehicle) {
    drive_index_ = -1;
    drive_point_ = -1;
    drive_focus_ = false;
  }
  Notify("Gave the drive up.");
}

void DirectorUi::RemovePickedDrive() {
  FollowDrawnDrive();
  const Item* vehicle = VehicleOf(*doc_, drive_item_);
  drive_focus_ = false;
  if (!vehicle || drive_index_ < 0 || drive_index_ >= static_cast<int>(vehicle->drives.size())) return;
  const int item_id = drive_item_;
  const bool drawn = drive_vehicle_ == item_id && drive_drawn_ == drive_index_;
  // A point of the drive being drawn taken back is part of the drawing: Esc still gives it all up.
  const char* gesture = drawn ? kDrawGesture : "";
  std::vector<Drive> drives = vehicle->drives;
  Drive& drive = drives[static_cast<size_t>(drive_index_)];
  if (drive_point_ >= 0 && drive_point_ < static_cast<int>(drive.points.size()) && drive.points.size() > 1) {
    drive.points.erase(drive.points.begin() + drive_point_);
    const int left = static_cast<int>(drive.points.size());
    StoreDrives(item_id, std::move(drives), drawn ? "Draw drive" : "Remove drive point", gesture);
    // While the drive is being drawn, Delete again takes back the point before.
    drive_point_ = drawn ? left - 1 : -1;
    drive_focus_ = drawn;
    return;
  }
  drives.erase(drives.begin() + drive_index_);
  StoreDrives(item_id, std::move(drives), drawn ? "Draw drive" : "Remove drive", gesture);
  if (drive_vehicle_ == item_id) {
    if (drive_drawn_ == drive_index_) {
      drive_drawn_ = -1;
    } else if (drive_drawn_ > drive_index_) {
      --drive_drawn_;
    }
  }
  drive_index_ = -1;
  drive_point_ = -1;
  if (!drawn) Notify("Removed the drive. Ctrl+Z brings it back.", 1);
}

// --- the picture ------------------------------------------------------------------------------------------

float DirectorUi::GroundUnderDrivePoint(const Item& item, const WalkPoint& point) const {
  const float from[3] = {point[0], point[1] + 0.5f, point[2]};
  const float to[3] = {point[0], point[1] - kGroundLook, point[2]};
  float hit[3];
  if (host_->Ground(from, to, hit)) return hit[1];
  return item.position[1];   // a host with no ground to tell of: the level of the ground it stands on
}

bool DirectorUi::DrivePointUnder(const CameraView& view, float aspect, float u, float v, int* item_id, int* drive,
                                 int* point) const {
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Vehicle || item.hidden || item.drives.empty()) continue;
    if (item.id != vehicle_ && item.id != drive_vehicle_) continue;
    // The drives' points as walks' (core/walk_plan.h WalkPointAt): where they are, and a flight's also
    // where their shadows are on the ground.
    std::vector<Walk> at(item.drives.size());
    for (size_t d = 0; d < item.drives.size(); ++d) at[d].points = item.drives[d].points;
    WalkPick found = WalkPointAt(at, view, aspect, u, v, kPointReach);
    if (found.walk < 0 && DriveTimingOf(item.kit).mover == VehicleMover::Air) {
      for (std::vector<Walk>::size_type d = 0; d < at.size(); ++d) {
        for (WalkPoint& p : at[d].points) p[1] = GroundUnderDrivePoint(item, p);
      }
      found = WalkPointAt(at, view, aspect, u, v, kPointReach);
    }
    if (found.walk < 0) continue;
    if (item_id) *item_id = item.id;
    if (drive) *drive = found.walk;
    if (point) *point = found.point;
    return true;
  }
  return false;
}

void DirectorUi::DrawDrivesInPicture(ImDrawList* list, const CameraView& view, float aspect) {
  const PathOverlayMode mode = settings_.path_overlays;
  const auto shadow_height = [&](const Item& item, const WalkPoint& point) {
    // The point that follows the pointer is somewhere new each frame, and how far over the ground it is was asked as it
    // was taken up: the ray's answer would always come for where it was.
    if (drive_dragging_ && item.id == drive_item_ && drive_index_ >= 0 && drive_index_ < static_cast<int>(item.drives.size())) {
      const std::vector<WalkPoint>& points = item.drives[static_cast<size_t>(drive_index_)].points;
      if (drive_point_ >= 0 && drive_point_ < static_cast<int>(points.size()) && points[static_cast<size_t>(drive_point_)] == point)
        return point[1] - drive_drag_over_;
    }
    const float from[3] = {point[0], point[1] + 0.5f, point[2]};
    const float to[3] = {point[0], point[1] - kGroundLook, point[2]};
    return GroundDrawn({point[0], point[1], point[2], item.position[1]}, from, to, item.position[1]);
  };
  const auto at = [&](const float world[3], ImVec2* out) {
    float u = 0, v = 0;
    if (!PictureOf(view, aspect, world, &u, &v)) return false;
    *out = ImVec2(monitor_.x + u * monitor_.w, monitor_.y + v * monitor_.h);
    return true;
  };
  // A path in the picture, in runs of what is in view.
  const auto runs_of = [&](const std::vector<WalkPoint>& path) {
    return ProjectPath(view, aspect, monitor_, path);
  };
  const auto note = [&](const std::string& name, ImVec2 middle, float r) {
    boxes_[name] = Rect{middle.x - r, middle.y - r, r * 2, r * 2};
  };
  const int fps = std::max(1, doc_->film().fps);
  if (drive_curve_doc_ != doc_->serial() || drive_curve_rev_ != doc_->revision() ||
      drive_curve_shot_ != doc_->shot_index() || drive_curve_fps_ != fps) {
    drive_curve_cache_.clear();
    for (const Item& item : doc_->shot().items) {
      if (item.kind != ItemKind::Vehicle || item.hidden || item.drives.empty()) continue;
      const DriveTiming timing = DriveTimingOf(item.kit);
      if (timing.mover == VehicleMover::Fixed) continue;
      const float length = VehicleSizeOf(item.kit).length;
      const std::vector<DriveBlock> blocks = DriveBlocks(item, fps);
      for (size_t d = 0; d < item.drives.size() && d < blocks.size(); ++d) {
        CachedDriveCurve entry;
        entry.item = item.id;
        entry.drive_index = d;
        entry.start = blocks[d].start;
        entry.frames = blocks[d].frames;
        entry.from = blocks[d].from;
        entry.path.push_back(blocks[d].from);
        for (const WalkPoint& point : DrivePath(blocks[d].from, blocks[d].from_heading, item.drives[d], length, timing)) {
          entry.path.push_back(point);
        }
        drive_curve_cache_.push_back(std::move(entry));
      }
    }
    drive_curve_doc_ = doc_->serial();
    drive_curve_rev_ = doc_->revision();
    drive_curve_shot_ = doc_->shot_index();
    drive_curve_fps_ = fps;
  }
  const std::shared_ptr<const DriveTracks> tracks = host_->DriveTracksNow(*doc_);
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Vehicle || item.hidden || item.drives.empty()) continue;
    const bool selected = item.id == vehicle_ || item.id == drive_vehicle_;
    if (mode == PathOverlayMode::Selected && !selected) continue;
    const DriveTiming timing = DriveTimingOf(item.kit);
    if (timing.mover == VehicleMover::Fixed) continue;
    const int first_vertex = list->VtxBuffer.Size;
    const bool air = timing.mover == VehicleMover::Air;
    // Where it stops, if it does: it would run into something there (a clash of the bake), and holds.
    bool stops = false;
    DriveClash clash;
    if (tracks) {
      for (const DriveClash& one : tracks->clashes) {
        if (one.item == item.id) {
          clash = one;
          stops = true;
        }
      }
    }
    float held[3] = {item.position[0], item.position[1], item.position[2]};
    if (stops && !clash.still && tracks) {
      if (const std::shared_ptr<const DriveTrack> track = TrackOf(*tracks, item.id)) {
        const VehiclePose pose = TrackAt(*track, clash.frame);
        held[0] = pose.position[0];
        held[1] = pose.position[1] - kVehicleRest;
        held[2] = pose.position[2];
      }
    }
    for (const CachedDriveCurve& cached : drive_curve_cache_) {
      if (cached.item != item.id || cached.drive_index >= item.drives.size()) continue;
      const size_t d = cached.drive_index;
      const Drive& drive = item.drives[d];
      const bool picked = selected && item.id == drive_item_ && static_cast<int>(d) == drive_index_;
      const float width = px(2.5f);
      const ImU32 tint = selected ? color::Accent() : IM_COL32_WHITE;
      const ImU32 line = picked ? tint : WithAlpha(tint, 200);
      const std::vector<WalkPoint>& path = cached.path;
      // The part it gets to, and the part it never does: all of it when it stops before this drive (or at
      // once), none after it, else from the path's point nearest where it stops.
      std::vector<WalkPoint> done = path, never;
      if (stops) {
        if (clash.still || clash.frame < cached.start) {
          never = path;
          done.clear();
        } else if (clash.frame < cached.start + cached.frames) {
          size_t nearest = 0;
          float best = 1e30f;
          for (size_t i = 0; i < path.size(); ++i) {
            const float dx = path[i][0] - held[0], dz = path[i][2] - held[2];
            if (dx * dx + dz * dz < best) {
              best = dx * dx + dz * dz;
              nearest = i;
            }
          }
          const WalkPoint stop{held[0], air ? path[nearest][1] : held[1], held[2]};
          done.assign(path.begin(), path.begin() + static_cast<std::ptrdiff_t>(nearest) + 1);
          done.push_back(stop);
          never.push_back(stop);
          never.insert(never.end(), path.begin() + static_cast<std::ptrdiff_t>(nearest) + 1, path.end());
        }
      }
      // A spin replaces the rest of the route. Draw the same descent that
      // playback samples, leaving the authored handles available for editing.
      if (air && tracks && !stops && item.spin_out >= 0 && item.spin_out < cached.start + cached.frames) {
        if (const auto track = TrackOf(*tracks, item.id); track && !track->poses.empty()) {
          done.clear();
          if (cached.start <= item.spin_out) {
            const int last = static_cast<int>(track->poses.size()) - 1;
            const int stride = std::max(1, (last - cached.start) / 300);
            for (int f = cached.start; f < last; f += stride) {
              const auto& pos = track->poses[f].position;
              done.push_back({pos[0], pos[1], pos[2]});
            }
            const auto& pos = track->poses.back().position;
            done.push_back({pos[0], pos[1], pos[2]});
          }
        }
      }
      // A flight's shadow: a faint line on the ground under its points.
      if (air) {
        std::vector<WalkPoint> shadow;
        shadow.push_back({cached.from[0], shadow_height(item, cached.from), cached.from[2]});
        for (const WalkPoint& point : drive.points) shadow.push_back({point[0], shadow_height(item, point), point[2]});
        for (const std::vector<ImVec2>& run : runs_of(shadow)) {
          if (run.size() >= 2) {
            list->AddPolyline(run.data(), static_cast<int>(run.size()), IM_COL32(0, 0, 0, 90), ImDrawFlags_None,
                              px(1.5f));
          }
        }
      }
      GlowPath(list, runs_of(done), line, width, selected, s_);
      for (const std::vector<ImVec2>& run : runs_of(never)) {
        DashedRun(list, run, IM_COL32(0, 0, 0, 120), width + px(2), px(7), px(5));
        DashedRun(list, run, color::kRecord, width, px(7), px(5));
      }
      // The points: where it goes through, the last one larger (where it ends). A flight's on a stalk down
      // to its shadow on the ground.
      for (size_t p = 0; p < drive.points.size(); ++p) {
        const WalkPoint& point = drive.points[p];
        ImVec2 here;
        if (!at(point.data(), &here)) continue;
        const bool end = p + 1 == drive.points.size();
        const bool chosen = picked && static_cast<int>(p) == drive_point_;
        const float r = px(end ? 5.0f : 3.5f) + (chosen ? px(1.5f) : 0.0f);
        if (air) {
          const float ground[3] = {point[0], shadow_height(item, point), point[2]};
          ImVec2 foot;
          if (at(ground, &foot)) {
            list->AddLine(here, foot, IM_COL32(0, 0, 0, 110), px(3.0f));
            list->AddLine(here, foot, WithAlpha(tint, 150), px(1.25f));
            // Its shadow: a dark disc lying on the ground.
            constexpr int kSegments = 20;
            float ring[kSegments * 2];
            if (RingInPicture(view, aspect, ground, 0.6f, kSegments, ring)) {
              ImVec2 disc[kSegments];
              for (int i = 0; i < kSegments; ++i) disc[i] = ImVec2(monitor_.x + ring[i * 2] * monitor_.w, monitor_.y + ring[i * 2 + 1] * monitor_.h);
              list->AddConvexPolyFilled(disc, kSegments, IM_COL32(0, 0, 0, 120));
            }
            note("drive-shadow:" + std::to_string(item.id) + ":" + std::to_string(d) + ":" + std::to_string(p), foot, px(4));
          }
        }
        list->AddCircleFilled(here, r + px(1.5f), IM_COL32(0, 0, 0, 140), 16);
        list->AddCircleFilled(here, r, chosen ? IM_COL32(255, 255, 255, 255) : line, 16);
        note("drive-point:" + std::to_string(item.id) + ":" + std::to_string(d) + ":" + std::to_string(p), here, r);
      }
    }
    // Where it stops: a red ring and a cross.
    if (stops) {
      ImVec2 mark;
      if (at(held, &mark)) {
        const float r = px(9);
        list->AddCircle(mark, r + px(1), IM_COL32(0, 0, 0, 140), 24, px(4));
        list->AddCircle(mark, r, color::kRecord, 24, px(2));
        const float c = r * 0.55f;
        list->AddLine(ImVec2(mark.x - c, mark.y - c), ImVec2(mark.x + c, mark.y + c), color::kRecord, px(2));
        list->AddLine(ImVec2(mark.x - c, mark.y + c), ImVec2(mark.x + c, mark.y - c), color::kRecord, px(2));
        note("clash:" + std::to_string(item.id), mark, r);
      }
    }
    if (mode == PathOverlayMode::Transparent && !selected) FadePathVertices(list, first_vertex);
  }
}

bool DirectorUi::DriveInput(ImDrawList* list, const CameraView& view, float aspect, float u, float v, bool hovered,
                            bool flying) {
  const ImGuiIO& io = ImGui::GetIO();
  const int fps = std::max(1, doc_->film().fps);
  // The tool's vehicle gone (removed, undone), hidden or no longer one that moves: the tool is off.
  {
    const Item* vehicle = VehicleOf(*doc_, drive_vehicle_);
    if (drive_vehicle_ != 0 && (!vehicle || vehicle->hidden || DriveTimingOf(vehicle->kit).mover == VehicleMover::Fixed)) {
      EndDriveTool(true);
    }
  }
  FollowDrawnDrive();
  const Item* drawing = VehicleOf(*doc_, drive_vehicle_);
  const VehicleMover mover = drawing ? DriveTimingOf(drawing->kit).mover : VehicleMover::Ground;
  const bool air = mover == VehicleMover::Air;

  // Where a new point goes for the pointer: on the floor under it; a flight's that far over the ground
  // there, a boat's on the water it floats on (the level of its mark: a ray cast would find the bottom).
  const auto new_point = [&](float out[3], float* ground) {
    if (!drawing || !hovered) return false;
    bool grounded = false;
    const bool on = mover == VehicleMover::Water ? GroundAt(view, aspect, u, v, drawing->position[1], kFarthest, out)
                                                  : PlaceAt(view, aspect, u, v, drawing->position[1], out, &grounded);
    if (!on) return false;
    if (ground) *ground = out[1];
    if (air) out[1] += drive_height_;
    return true;
  };

  bool took = false;
  if (ImGui::IsItemActivated() && !flying) {
    int item_id = 0, d = -1, p = -1;
    if (drawing && drive_drawn_ >= 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
      // A double click ends it: its first click put the last point down.
      EndDriveTool(true);
      return true;
    }
    if (DrivePointUnder(view, aspect, u, v, &item_id, &d, &p)) {
      // A point picked, and dragged along the ground (a flight's at its height over it).
      drive_item_ = item_id;
      drive_index_ = d;
      drive_point_ = p;
      drive_focus_ = true;
      walk_focus_ = false;
      vehicle_focus_ = false;
      drive_dragging_ = true;
      drive_drag_over_ = 0;
      if (const Item* item = VehicleOf(*doc_, item_id)) {
        const WalkPoint& point = item->drives[static_cast<size_t>(d)].points[static_cast<size_t>(p)];
        if (DriveTimingOf(item->kit).mover == VehicleMover::Air) drive_drag_over_ = point[1] - GroundUnderDrivePoint(*item, point);
      }
      took = true;
    } else if (drawing) {
      // A point added where the pointer is: the first one makes the drive, from the playhead (or where the
      // drive before it ends).
      float place[3];
      if (new_point(place, nullptr)) {
        const int id = drawing->id;
        Item copy = *drawing;
        if (drive_drawn_ < 0) {
          Drive drive = NewDrive(DriveTimingOf(copy.kit));
          drive.start = doc_->playhead();
          drive.points = {WalkPoint{place[0], place[1], place[2]}};
          drive_drawn_ = PlaceDrive(&copy, std::move(drive), fps);
        } else {
          copy.drives[static_cast<size_t>(drive_drawn_)].points.push_back({place[0], place[1], place[2]});
        }
        StoreDrives(id, std::move(copy.drives), "Draw drive", kDrawGesture);
        // The point just put down is the one picked: Delete or Backspace takes it back.
        if (const Item* now = VehicleOf(*doc_, id); now && drive_drawn_ >= 0 && drive_drawn_ < static_cast<int>(now->drives.size())) {
          drive_item_ = id;
          drive_index_ = drive_drawn_;
          drive_point_ = static_cast<int>(now->drives[static_cast<size_t>(drive_drawn_)].points.size()) - 1;
          drive_focus_ = true;
          walk_focus_ = false;
          vehicle_focus_ = false;
          drawn_drive_ = now->drives[static_cast<size_t>(drive_drawn_)];
        }
      }
      took = true;
    }
  }
  if (drive_dragging_ && ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, px(3))) {
    if (const Item* item = VehicleOf(*doc_, drive_item_);
        item && drive_index_ >= 0 && drive_index_ < static_cast<int>(item->drives.size())) {
      const Drive& drive = item->drives[static_cast<size_t>(drive_index_)];
      if (drive_point_ >= 0 && drive_point_ < static_cast<int>(drive.points.size())) {
        const WalkPoint& was = drive.points[static_cast<size_t>(drive_point_)];
        const VehicleMover its = DriveTimingOf(item->kit).mover;
        const float guess = its == VehicleMover::Air ? was[1] - drive_drag_over_ : was[1];
        float place[3];
        bool grounded = false;
        const bool on = its == VehicleMover::Water ? GroundAt(view, aspect, u, v, was[1], kFarthest, place)
                                                   : PlaceAt(view, aspect, u, v, guess, place, &grounded);
        if (on) {
          if (its == VehicleMover::Air) place[1] += drive_drag_over_;
          std::vector<Drive> drives = item->drives;
          drives[static_cast<size_t>(drive_index_)].points[static_cast<size_t>(drive_point_)] = {place[0], place[1], place[2]};
          const Drive moved = drives[static_cast<size_t>(drive_index_)];
          const int id = item->id;
          StoreDrives(id, std::move(drives), "Move drive point", kPointGesture);
          // Settled, it may have gone before or after another: it stays the one picked.
          if (const Item* now = VehicleOf(*doc_, id)) drive_index_ = IndexOfDrive(now->drives, moved, drive_index_);
        }
      }
    }
  }
  if (drive_dragging_ && !ImGui::IsItemActive()) {
    drive_dragging_ = false;
    doc_->EndGesture();
    took = true;
  }
  if (drive_dragging_) took = true;
  // What was stored above may have moved the film's items: the vehicle is looked up again.
  drawing = VehicleOf(*doc_, drive_vehicle_);

  // Hover: the hand over a point; with the tool on, the next leg drawn faint to the pointer.
  if (hovered && !flying && !drive_dragging_) {
    if (DrivePointUnder(view, aspect, u, v)) {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      Tooltip("Drive point: drag to move it, Delete removes it", {});
    } else if (drawing) {
      float place[3];
      float ground = 0;
      if (new_point(place, &ground)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        // From the end of the drive drawn, or where a drive from the playhead would set off.
        WalkPoint from{drawing->position[0], drawing->position[1], drawing->position[2]};
        if (drive_drawn_ >= 0 && drive_drawn_ < static_cast<int>(drawing->drives.size()) &&
            !drawing->drives[static_cast<size_t>(drive_drawn_)].points.empty()) {
          from = drawing->drives[static_cast<size_t>(drive_drawn_)].points.back();
        } else {
          const std::vector<DriveBlock> blocks = DriveBlocks(*drawing, fps);
          for (size_t i = 0; i < blocks.size() && i < drawing->drives.size(); ++i) {
            if (drawing->drives[i].start <= doc_->playhead()) from = blocks[i].to;
          }
        }
        float fu = 0, fv = 0, tu = 0, tv = 0;
        if (PictureOf(view, aspect, from.data(), &fu, &fv) && PictureOf(view, aspect, place, &tu, &tv)) {
          const ImVec2 a(monitor_.x + fu * monitor_.w, monitor_.y + fv * monitor_.h);
          const ImVec2 b(monitor_.x + tu * monitor_.w, monitor_.y + tv * monitor_.h);
          list->AddLine(a, b, WithAlpha(color::Accent(), 110), px(1.5f));
          list->AddCircle(b, px(5), color::Accent(), 16, px(1.5f));
          // A flight's: on its stalk over the ground the pointer is on.
          const float foot[3] = {place[0], ground, place[2]};
          float gu = 0, gv = 0;
          if (air && PictureOf(view, aspect, foot, &gu, &gv)) {
            const ImVec2 g(monitor_.x + gu * monitor_.w, monitor_.y + gv * monitor_.h);
            list->AddLine(b, g, WithAlpha(color::Accent(), 90), px(1.25f));
            list->AddCircleFilled(g, px(3), IM_COL32(0, 0, 0, 110), 12);
          }
        }
      }
    }
  }
  // The wheel over the picture changes a flight's height (flying, it is the camera's).
  if (drawing && air && hovered && !flying && io.MouseWheel != 0.0f) {
    int notches = static_cast<int>(std::lround(io.MouseWheel));
    if (notches == 0) notches = io.MouseWheel > 0 ? 1 : -1;
    for (; notches > 0; --notches) drive_height_ = std::min(kHighest, drive_height_ + HeightStepUp(drive_height_));
    for (; notches < 0; ++notches) drive_height_ = std::max(kLowest, drive_height_ - HeightStepDown(drive_height_));
  }

  if (drawing) {
    took = true;   // nothing is picked or dragged while a drive is drawn
    // A right click (not a drag of the camera, and not the button held to fly with the keys) ends it, as for a walk.
    const bool right_click = hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
                             io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < px(4) * px(4) &&
                             io.MouseDownDurationPrev[ImGuiMouseButton_Right] < 0.30f;
    if (right_click) EndDriveTool(true);
  }
  return took;
}

void DirectorUi::DrawDriveTool(ImDrawList* list) {
  FollowDrawnDrive();
  const Item* drawing = VehicleOf(*doc_, drive_vehicle_);
  if (!drawing) return;
  const bool air = DriveTimingOf(drawing->kit).mover == VehicleMover::Air;
  // The tool's small pop-up in the picture's corner: whose drive, a flight's height with - and +, and Done.
  const float h = px(30);
  const float pad = px(8);
  const std::string title = drawing->name + (air ? "'s flight" : "'s drive");
  const float title_w = TextWidth(fonts_.caption, title);
  const float button_w = px(52);
  const float small_w = px(30);
  const std::string height = Format("%.0f m up", static_cast<double>(drive_height_));
  const float height_w = air ? std::max(px(64), TextWidth(fonts_.caption, height) + px(12)) : 0.0f;
  const float width = pad + title_w + pad + (air ? small_w * 2 + height_w + px(4) * 3 : 0.0f) + button_w + pad;
  const ImVec2 box_min(monitor_.x + px(10), monitor_.y + monitor_.h - h - pad * 2 - px(8));
  const ImVec2 box_max(box_min.x + width, box_min.y + h + pad * 2);
  Glass(list, box_min, box_max, px(6), 215);
  list->AddText(fonts_.caption, fonts_.caption->FontSize,
                ImVec2(box_min.x + pad, std::round(box_min.y + pad + (h - fonts_.caption->FontSize) * 0.5f)), color::kText,
                title.c_str());
  float x = box_min.x + pad + title_w + pad;
  const auto button = [&](const char* id, const char* label, float w, const char* tip) {
    const ImVec2 min(x, box_min.y + pad), max(x + w, box_min.y + pad + h);
    x += w + px(4);
    return TextButton(id, label, min, max, tip);
  };
  if (air) {
    if (button("##drive-height-less", "-", small_w, "The next points nearer the ground (the wheel does it too)")) {
      drive_height_ = std::max(kLowest, drive_height_ - HeightStepDown(drive_height_));
    }
    NoteBox("drive:height-");
    list->AddText(fonts_.caption, fonts_.caption->FontSize,
                  ImVec2(std::round(x + (height_w - TextWidth(fonts_.caption, height)) * 0.5f),
                         std::round(box_min.y + pad + (h - fonts_.caption->FontSize) * 0.5f)),
                  color::Accent(), height.c_str());
    x += height_w + px(4);
    if (button("##drive-height-more", "+", small_w, "The next points higher over the ground (the wheel does it too)")) {
      drive_height_ = std::min(kHighest, drive_height_ + HeightStepUp(drive_height_));
    }
    NoteBox("drive:height+");
  }
  const bool done = button("##drive-done", "Done", button_w, "Ends the drive being drawn (Enter); Esc gives it up");
  NoteBox("drive:done");
  const bool typing = ImGui::GetIO().WantTextInput;
  const bool enter = !typing && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
  if (done || enter) {
    EndDriveTool(true);
    return;
  }
  // Backspace takes back the last point put down.
  if (!typing && drive_drawn_ >= 0 && drive_drawn_ < static_cast<int>(drawing->drives.size()) &&
      ImGui::IsKeyPressed(ImGuiKey_Backspace, true)) {
    const int points = static_cast<int>(drawing->drives[static_cast<size_t>(drive_drawn_)].points.size());
    drive_item_ = drawing->id;
    drive_index_ = drive_drawn_;
    drive_point_ = points - 1;
    RemovePickedDrive();
  }
}

// --- the page -------------------------------------------------------------------------------------------

void DirectorUi::DrawPerformance(const Item& vehicle) {
  if (DriveTimingOf(vehicle.kit).mover != VehicleMover::Ground) return;
  CarTune tune = vehicle.tune;
  ImGui::PushID(vehicle.id);
  const ImU32 yellow = IM_COL32(255, 215, 27, 255);
  const ImU32 white = IM_COL32(242, 242, 238, 255);
  const auto id = ImGui::GetID("performance-open");
  auto* storage = ImGui::GetStateStorage();
  bool open = storage->GetBool(id);
  auto* draw = ImGui::GetWindowDrawList();
  ImGui::Dummy(ImVec2(0, px(4)));
  const auto head = ImGui::GetCursorScreenPos();
  const float right = head.x + row_width_;
  const float h = px(34);
  if (ImGui::InvisibleButton("##fold", ImVec2(row_width_, h))) {
    open = !open;
    storage->SetBool(id, open);
  }
  const auto hovered = ImGui::IsItemHovered();
  const ImVec2 end(right, head.y+h);
  draw->AddRectFilled(head,end,hovered ? IM_COL32(52,47,28,255) : IM_COL32(21,21,23,255),px(6));
  draw->AddRect(head,end,hovered ? yellow : IM_COL32(102,87,29,255),px(6));
  const float y = head.y + h*.5f, x = head.x + px(14), r = px(4);
  if (open) draw->AddTriangleFilled({x-r,y-r*.6f},{x+r,y-r*.6f},{x,y+r*.65f},yellow);
  else draw->AddTriangleFilled({x-r*.6f,y-r},{x-r*.6f,y+r},{x+r*.65f,y},yellow);
  const std::string summary = tune.smoke_boost ? Format("Smoke %.0f%%", tune.smoke_boost) :
                              tune.flames ? "Flames on" : Format("Grip %.0f%%", tune.grip);
  const float sw = TextWidth(fonts_.caption, summary);
  const bool show = !open && row_width_ > sw + TextWidth(fonts_.body,"Performance") + px(54);
  DrawTextFit(draw, fonts_.body, {head.x+px(27),y-fonts_.body->FontSize*.5f},
              row_width_-px(36)-(show ? sw+px(10) : 0),yellow,"Performance");
  if (show) draw->AddText(fonts_.caption, fonts_.caption->FontSize,
                          {right-px(10)-sw,y-fonts_.caption->FontSize*.5f},white,summary.c_str());
  if (open) {
    const auto group = [&](const char* title) {
      const auto p = ImGui::GetCursorScreenPos();
      const float mid = p.y + px(16);
      draw->AddText(fonts_.caption,fonts_.caption->FontSize,
                    {p.x+px(3),mid-fonts_.caption->FontSize*.5f},yellow,title);
      draw->AddLine({p.x+TextWidth(fonts_.caption,title)+px(13),mid},{right,mid},IM_COL32(87,76,34,255));
      ImGui::Dummy(ImVec2(row_width_,px(29)));
    };
    const auto save = [&](const char* key) {
      if (Item* edit = doc_->EditItem(vehicle.id, "Tune vehicle", key)) edit->tune = tune;
    };
    const auto slider = [&](const char* label, int& value, int lo, int hi, const std::string& text) {
      const auto p = ImGui::GetCursorScreenPos();
      const float left = p.x + px(11);
      const float width = std::max(1.f,row_width_-px(22));
      const float height = px(45);
      ImGui::InvisibleButton(label,ImVec2(row_width_,height));
      const bool active = ImGui::IsItemActive();
      const bool hot = active || ImGui::IsItemHovered();
      if (active) {
        const float t = std::clamp((ImGui::GetIO().MousePos.x-left)/width,0.f,1.f);
        const int next = lo + static_cast<int>(std::round(t*(hi-lo)));
        if (next != value) { value = next; save(label); }
      }
      if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
      if (ImGui::IsItemDeactivated()) doc_->EndGesture();
      draw->AddRectFilled(p,{right,p.y+height-px(2)},hot ? IM_COL32(35,34,29,255) : IM_COL32(22,22,25,255),px(5));
      const float tw = TextWidth(fonts_.body,text);
      DrawTextFit(draw,fonts_.body,{left,p.y+px(5)},width-tw-px(6),white,label);
      draw->AddText(fonts_.body,fonts_.body->FontSize,{left+width-tw,p.y+px(5)},yellow,text.c_str());
      const float line = p.y+px(31);
      const float knob = left + width*(value-lo)/(hi-lo);
      draw->AddLine({left,line},{left+width,line},IM_COL32(100,100,106,255),px(3));
      draw->AddLine({left,line},{knob,line},yellow,px(3));
      draw->AddCircleFilled({knob,line},px(hot ? 6.f : 5.f),yellow);
    };
    group("TRACTION");
    slider("Grip", tune.grip, 45, 150, Format("%.0f%%", tune.grip));
    if (ImGui::IsItemHovered()) Tooltip("Lower grip for drifting. Stock grip is 100%.", {});
    group("TIRE SMOKE");
    slider("Density", tune.smoke_boost, 0, 100, tune.smoke_boost ? Format("+%.0f%%", tune.smoke_boost) : "Stock");
    if (ImGui::IsItemHovered()) Tooltip("Extra smoke during recorded burnouts and slides. Zero keeps the game's smoke.", {});
    slider("Linger", tune.smoke_tail, 0, CarTune::kMaxSmokeTail, Format("%.1f s", tune.smoke_tail * .1));
    if (ImGui::IsItemHovered()) Tooltip("How long tire smoke stays hanging in the air after wheelspin.", {});
    static const std::vector<DropdownOption> colours = {
      {0, "Natural", ""}, {1, "Amber", ""}, {2, "Blue", ""}, {3, "Violet", ""},
      {4, "Green", ""}, {5, "Red", ""}, {6, "Pink", ""}};
    int picked = 0;
    if (DropdownField("smoke-light", "Smoke light", colours, tune.smoke_light,
                      "Lights the smoke and nearby surfaces during playback. Natural adds no light.", &picked)) {
      tune.smoke_light = picked;
      save("Smoke light");
      doc_->EndGesture();
    }
    group("EXHAUST");
    static const Choice flames[] = {{0, "Off", "No flames"}, {1, "Shift", "Quickshift"}, {2, "Backfire", "Backfire"}};
    const int effect = ChoiceField("Flames", flames, 3, static_cast<float>(tune.flames));
    if (effect >= 0 && effect != tune.flames) {
      tune.flames = effect;
      save("Flames");
      doc_->EndGesture();
    }
    if (tune.flames) {
      static const std::vector<DropdownOption> tints(colours.begin(), colours.begin()+5);
      if (DropdownField("flame-colour", "Flame color", tints, tune.colour, "Exhaust flame color", &picked)) {
        tune.colour = picked;
        save("Flame color");
        doc_->EndGesture();
      }
      slider("Size", tune.size, 25, 200, Format("%.0f%%", tune.size));
      if (ImGui::IsItemHovered()) Tooltip("Visual scale of the exhaust flames.", {});
      slider("Interval", tune.interval, 100, 1200, Format("%.0f ms", tune.interval));
      if (ImGui::IsItemHovered()) Tooltip("Time between exhaust flame pops (lower is faster).", {});
    }
    const auto at = ImGui::GetCursorScreenPos();
    const float half = std::floor((row_width_ - px(6)) * .5f);
    if (tune.flames && TextButton("##test", "Test flames", ImVec2(at.x,at.y+px(6)),
             ImVec2(at.x+half,at.y+px(36)), "Preview the exhaust on this car")) host_->TestExhaust(vehicle.id, tune);
    if (TextButton("##stock", "Restore stock", ImVec2(at.x+(tune.flames ? row_width_-half : 0.f),at.y+px(6)),
                   ImVec2(at.x+row_width_,at.y+px(36)), "Reset grip, extra smoke and exhaust settings")) {
      tune = {};
      save("stock");
      doc_->EndGesture();
    }
    ImGui::SetCursorScreenPos(ImVec2(at.x,at.y+px(40)));
    ImGui::Dummy(ImVec2(row_width_,0));
  }
  ImGui::PopID();
}

void DirectorUi::DrawDriveSection(int item_id) {
  if (!host_->CanDrive()) return;
  FollowDrawnDrive();
  const Item* found = VehicleOf(*doc_, item_id);
  if (!found) return;
  // A kind with no drives of its own still shows one it has (a recording of the person at its wheel).
  if (found->drives.empty() && !host_->CanDriveKind(found->kit)) return;
  const Item vehicle = *found;   // a copy: the edits below change the document it lies in
  const DriveTiming timing = DriveTimingOf(vehicle.kit);
  const bool air = timing.mover == VehicleMover::Air;
  Section(air ? "Flight" : "Drive", false);
  boxes_["vehicle:drive"] = Rect{ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y, row_width_, 1.0f};
  ImDrawList* list = ImGui::GetWindowDrawList();
  ImVec2 at = ImGui::GetCursorScreenPos();
  if (timing.mover == VehicleMover::Fixed) {
    Note(fonts_.caption, at.x, at.y, row_width_, "A gun stays where it is put: it has no drives.");
    ImGui::Dummy(ImVec2(row_width_, px(6)));
    return;
  }
  const int fps = std::max(1, doc_->film().fps);
  const char* word = air ? "flight" : "drive";
  const bool drawing = drive_vehicle_ == item_id;
  // The drive the rows below are of: the one picked, else the only one.
  int shown = drive_item_ == item_id ? drive_index_ : -1;
  if (shown >= static_cast<int>(vehicle.drives.size())) shown = -1;
  if (shown < 0 && vehicle.drives.size() == 1) shown = 0;

  // Draw (Done drawing while it draws) and, with one to remove, Remove.
  const bool removable = shown >= 0;
  const float half = std::floor((row_width_ - px(6)) * 0.5f);
  const float draw_w = removable ? half : row_width_;
  if (TextButton("##drive-tool", drawing ? "Done drawing" : air ? "Draw a flight" : "Draw a drive", ImVec2(at.x, at.y + px(4)),
                 ImVec2(at.x + draw_w, at.y + px(34)),
                 drawing ? std::string("Ends the ") + word + " being drawn"
                         : "Click the ground for each point of " + vehicle.name + "'s " + word + ", from the playhead")) {
    if (drawing) {
      EndDriveTool(true);
    } else {
      StartDriveTool(item_id);
    }
  }
  NoteBox("drive:draw");
  if (removable && TextButton("##drive-remove", air ? "Remove flight" : "Remove drive", ImVec2(at.x + row_width_ - half, at.y + px(4)),
                              ImVec2(at.x + row_width_, at.y + px(34)), "Delete does it too; Ctrl+Z brings it back")) {
    drive_item_ = item_id;
    drive_index_ = shown;
    drive_point_ = -1;
    RemovePickedDrive();
    return;   // the rows below were of it
  }
  if (removable) NoteBox("drive:remove");
  at.y += px(42);
  const std::vector<DriveBlock> blocks = DriveBlocks(vehicle, fps);
  if (vehicle.drives.empty()) {
    Note(fonts_.caption, at.x, at.y, row_width_,
         air ? "It flies through the points you click, as high over the ground as the tool says, from the playhead."
             : "It drives through the points you click on the ground, from the playhead, as fast as its kind goes.");
    ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y + px(6)));
    ImGui::Dummy(ImVec2(row_width_, 0));
    return;
  }

  // Its drives, one a row: a click picks one, Extend adds points to its end, the cross removes it.
  const float row = px(28);
  for (size_t i = 0; i < vehicle.drives.size() && i < blocks.size(); ++i) {
    ImGui::PushID(static_cast<int>(i));
    const bool picked = static_cast<int>(i) == shown;
    const bool editable = vehicle.drives[i].take.empty();
    const float button = px(24);
    const float ext_w =
        editable ? std::ceil(std::max(TextWidth(fonts_.body, "Extend"), TextWidth(fonts_.body, "Done")) + px(18)) : 0.0f;
    const float actions_w = button + (ext_w > 0.0f ? ext_w + px(4) : 0.0f);
    const float right = at.x + row_width_;
    ImGui::SetCursorScreenPos(at);
    if (ImGui::InvisibleButton("##drive-row", ImVec2(std::max(1.0f, row_width_ - actions_w - px(4)), row - px(2)))) {
      drive_item_ = item_id;
      drive_index_ = static_cast<int>(i);
      drive_point_ = -1;
      drive_focus_ = true;
    }
    NoteBox("drive-row:" + std::to_string(i));
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    char text[128];
    std::snprintf(text, sizeof(text), "%s  from %s", DriveText(vehicle.drives[i], blocks[i], air).c_str(),
                  ClockOf(blocks[i].start, fps).c_str());
    DrawTextFit(list, fonts_.caption, ImVec2(at.x + px(4), at.y + std::round((row - px(2) - fonts_.caption->FontSize) * 0.5f)),
                std::max(0.0f, right - actions_w - at.x - px(10)), picked ? color::Accent() : hovered ? color::kText : color::kTextDim, text);
    const float btn_top = at.y + std::round((row - px(2) - button) * 0.5f);
    if (editable) {
      const bool extending_this = drive_vehicle_ == item_id && drive_drawn_ == static_cast<int>(i);
      const ImVec2 ext_min(right - button - ext_w - px(4), btn_top);
      const ImVec2 ext_max(right - button - px(4), btn_top + button);
      const bool extend = TextButton("##extend-drive", extending_this ? "Done" : "Extend", ext_min, ext_max,
                                     extending_this ? std::string("Finish extending this ") + word
                                                    : std::string("Click the ground to add more points to the end of this ") + word);
      NoteBox("drive:extend:" + std::to_string(i));
      if (extend) {
        if (extending_this) {
          EndDriveTool(true);
        } else {
          ExtendDrive(item_id, static_cast<int>(i));
        }
      }
    }
    if (IconButton("##remove-drive", Icon::Close, ImVec2(right - button, btn_top), button,
                   air ? "Remove this flight" : "Remove this drive", {})) {
      drive_item_ = item_id;
      drive_index_ = static_cast<int>(i);
      drive_point_ = -1;
      RemovePickedDrive();
      ImGui::PopID();
      return;
    }
    ImGui::PopID();
    at.y += row;
  }

  // The drive shown: how fast, how round its corners are, and a flight's ends and height.
  ImGui::SetCursorScreenPos(at);
  if (shown >= 0 && shown < static_cast<int>(blocks.size()) && vehicle.drives[static_cast<size_t>(shown)].take.empty()) {
    const Drive& drive = vehicle.drives[static_cast<size_t>(shown)];
    Drive shaped = drive;
    const char* label = "";
    const char* gesture = kShapeGesture;
    float kmh = DriveSpeed(drive, timing) * kKmh;
    std::string text = Format("%.0f km/h", static_cast<double>(kmh));
    if (!(drive.speed > 0)) text += ", its own";
    if (SliderField("Speed", &kmh, timing.slowest * kKmh, timing.fastest * kKmh, text)) {
      shaped.speed = std::clamp(std::round(kmh) / kKmh, timing.slowest, timing.fastest);
      label = "Change drive speed";
      gesture = kSpeedGesture;
    }
    boxes_["drive:speed"] = field_box_;
    float curve = drive.curve;
    const std::string shown_curve = curve < 0.005f ? std::string("Straight") : Format("%.0f%%", std::round(curve * 100.0f));
    if (SliderField("Curve", &curve, 0.0f, 1.0f, shown_curve)) {
      shaped.curve = std::round(std::clamp(curve, 0.0f, 1.0f) * 100.0f) / 100.0f;
      label = air ? "Curve flight" : "Curve drive";
    }
    boxes_["drive:curve"] = field_box_;
    if (air) {
      bool rolling_start = drive.rolling_start, rolling_end = drive.rolling_end;
      if (ToggleField("Rolling start", &rolling_start)) {
        shaped.rolling_start = rolling_start;
        label = "Change flight";
      }
      boxes_["drive:rolling-start"] = field_box_;
      if (ToggleField("Rolling end", &rolling_end)) {
        shaped.rolling_end = rolling_end;
        label = "Change flight";
      }
      boxes_["drive:rolling-end"] = field_box_;
      // Every point of it higher or lower, never nearer the ground than kLowest.
      const ImVec2 buttons_at = ImGui::GetCursorScreenPos();
      const float each = std::floor((row_width_ - px(6)) * 0.5f);
      int raise = 0;
      if (TextButton("##drive-raise", "Raise 5 m", ImVec2(buttons_at.x, buttons_at.y + px(4)), ImVec2(buttons_at.x + each, buttons_at.y + px(32)),
                     "Every point of this flight 5 m higher")) {
        raise = 1;
      }
      NoteBox("drive:raise");
      if (TextButton("##drive-lower", "Lower 5 m", ImVec2(buttons_at.x + row_width_ - each, buttons_at.y + px(4)),
                     ImVec2(buttons_at.x + row_width_, buttons_at.y + px(32)), "Every point of this flight 5 m lower")) {
        raise = -1;
      }
      NoteBox("drive:lower");
      ImGui::SetCursorScreenPos(ImVec2(buttons_at.x, buttons_at.y + px(40)));
      ImGui::Dummy(ImVec2(row_width_, 0));
      if (raise != 0) {
        for (WalkPoint& point : shaped.points) {
          const float ground = GroundUnderDrivePoint(vehicle, point);
          point[1] = std::max(ground + kLowest, point[1] + kRaiseStep * static_cast<float>(raise));
        }
        label = raise > 0 ? "Raise flight" : "Lower flight";
        gesture = "";
      }
    }
    if (*label) {
      std::vector<Drive> drives = vehicle.drives;
      drives[static_cast<size_t>(shown)] = shaped;
      if (*gesture) drive_shaping_ = true;
      StoreDrives(item_id, std::move(drives), label, gesture);
      if (const Item* now = VehicleOf(*doc_, item_id)) {
        const int index = IndexOfDrive(now->drives, shaped, shown);
        if (drive_item_ == item_id) drive_index_ = index;
      }
    }
  }
  // A slider's drag is one undo step: it ends when the button is let go.
  if (drive_shaping_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    drive_shaping_ = false;
    doc_->EndGesture();
  }

  // How long it is and lasts, and whether the ground under it is read yet (the game's host reads it a
  // little at a time; until then it rides at its points' heights).
  const std::shared_ptr<const DriveTracks> tracks = host_->DriveTracksNow(*doc_);
  const std::shared_ptr<const DriveTrack> track = tracks ? TrackOf(*tracks, item_id) : nullptr;
  at = ImGui::GetCursorScreenPos();
  {
    double metres = 0, seconds = 0;
    for (size_t i = 0; i < blocks.size(); ++i) {
      if (shown >= 0 && static_cast<int>(i) != shown) continue;
      metres += blocks[i].metres;
      seconds += blocks[i].seconds;
    }
    char text[128];
    std::snprintf(text, sizeof(text), "%.1f m, %.1f s%s", metres, seconds,
                  track && !track->profiled ? ", reading the ground..." : "");
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(at.x, at.y + px(4)), color::kTextFaint, text);
    at.y += fonts_.caption->FontSize + px(10);
  }
  // Where it stops and why, and the actors it passes through: a click goes there.
  const auto told = [&](const std::string& name, const std::string& text, ImU32 colour, int frame) {
    ImGui::SetCursorScreenPos(at);
    Note(fonts_.caption, at.x, at.y, row_width_, text.c_str(), colour);
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    ImGui::SetCursorScreenPos(ImVec2(at.x, min.y));
    if (ImGui::InvisibleButton(("##" + name).c_str(), ImVec2(row_width_, std::max(px(4), max.y - min.y)))) {
      StopPlayback();
      doc_->SetPlayhead(frame);
    }
    NoteBox(name);
    if (ImGui::IsItemHovered()) {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      Tooltip("Click to go there", {});
    }
    at.y = max.y + px(6);
  };
  if (tracks) {
    for (const DriveClash& clash : tracks->clashes) {
      if (clash.item != item_id) continue;
      const std::string into = clash.blocker == kOwnSoldier ? std::string("your own character") : NameOf(*doc_, clash.blocker);
      told("drive:clash",
           clash.still ? "It stays on its mark: it would run into " + into + " at once. Move one of them."
                       : "Stops at " + ClockOf(clash.frame, fps) + ": it would run into " + into + ".",
           color::kRecord, std::max(0, clash.frame));
    }
    std::map<int, int> passes;   // actor -> the first frame it goes through him
    for (const DriveWarning& warning : tracks->warnings) {
      if (warning.item != item_id) continue;
      const auto it = passes.find(warning.actor);
      if (it == passes.end() || warning.frame < it->second) passes[warning.actor] = warning.frame;
    }
    int n = 0;
    for (const auto& [actor, frame] : passes) {
      const std::string who = NameOf(*doc_, actor);
      // One line on the page: on two, the Explosion button under it went below the page at 1551 x 845.
      told("drive:warning:" + std::to_string(n++), "Goes through " + who + " at " + ClockOf(frame, fps) + ": move either one.",
           kWarning, frame);
    }
  }
  ImGui::SetCursorScreenPos(at);
  ImGui::Dummy(ImVec2(row_width_, px(4)));
}

// --- the timeline -----------------------------------------------------------------------------------------

bool DirectorUi::DriveBarInput(const Item& item, float lane_x, float lane_w, float span, bool hovered, bool activated,
                               bool active, bool deactivated) {
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const int fps = std::max(1, doc_->film().fps);
  const auto frame_of = [&](float x) { return static_cast<int>(std::round((x - lane_x) / lane_w * span)); };
  const auto x_of = [&](double frame) { return lane_x + lane_w * static_cast<float>(frame) / span; };
  const bool air = DriveTimingOf(item.kit).mover == VehicleMover::Air;
  if (activated && !item.drives.empty()) {
    const std::vector<DriveBlock> blocks = DriveBlocks(item, fps);
    for (size_t i = 0; i < blocks.size(); ++i) {
      const float x0 = x_of(blocks[i].start), x1 = std::max(x0 + px(3), x_of(blocks[i].start + blocks[i].frames));
      if (mouse.x < x0 - Pixel() || mouse.x > x1) continue;
      StopPlayback();
      // A double click goes to its start.
      if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) doc_->SetPlayhead(blocks[i].start);
      drive_item_ = item.id;
      drive_index_ = static_cast<int>(i);
      drive_point_ = -1;
      drive_focus_ = true;   // Delete is the drive's now
      walk_focus_ = false;
      vehicle_focus_ = false;
      clip_focus_ = false;
      actor_focus_ = false;
      key_focus_ = false;
      // Shown on its page, where its speed and its points are.
      vehicle_ = item.id;
      page_ = Page::Vehicle;
      panels_.right = true;
      drive_bar_item_ = item.id;
      drive_bar_end_ = mouse.x >= x1 - px(6) && x1 - x0 >= px(12);
      drive_bar_grab_ = frame_of(mouse.x) - (drive_bar_end_ ? blocks[i].start + blocks[i].frames : blocks[i].start);
      break;
    }
  }
  const bool mine = drive_bar_item_ == item.id && drive_index_ >= 0 && drive_index_ < static_cast<int>(item.drives.size());
  if (mine && active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, px(3))) {
    const std::vector<DriveBlock> blocks = DriveBlocks(item, fps);
    const size_t index = static_cast<size_t>(drive_index_);
    const int frames = blocks[index].frames;
    // Near a clip's, a walk's or another drive's edge, a camera key, the playhead or an end of the film, it
    // lands on it (core/timeline_snap.h); Alt held: where the pointer says.
    const bool snap = !ImGui::GetIO().KeyAlt;
    const double reach = static_cast<double>(px(8)) * span / std::max(1.0f, lane_w);
    const std::vector<int> edges = snap ? SnapEdges(doc_->shot(), doc_->playhead(), fps, item.id, -1, -1, drive_index_, ActorPlansNow())
                                        : std::vector<int>();
    std::vector<Drive> drives = item.drives;
    const Drive before = drives[index];
    if (!drive_bar_end_) {
      int wanted = frame_of(mouse.x) - drive_bar_grab_;
      if (snap) wanted = SnapBlock(wanted, frames, edges, reach, &snap_line_);
      // Kept inside the shot as it is: a bar dragged past its end would make it longer, and the timeline
      // under the pointer with it, without end.
      const int start = std::clamp(wanted, 0, std::max(0, doc_->shot().length - frames));
      if (start != before.start) {
        drives[index].start = start;
        StoreDrives(item.id, std::move(drives), "Move drive", kBarGesture);
      }
    } else if (before.take.empty()) {
      // Its end: as long as the pointer says, at the speed that makes it so (inside its kind's range: the
      // bar comes back to the length that speed takes).
      int end = frame_of(mouse.x) - drive_bar_grab_;
      if (snap) end = SnapFrame(end, edges, reach, &snap_line_);
      const int wanted = std::max(1, end - blocks[index].start);
      const DriveTiming timing = DriveTimingOf(item.kit);
      const float speed = std::round(SpeedForSeconds(blocks[index].metres, static_cast<double>(wanted) / fps, before, timing) * 1000.0f) /
                          1000.0f;
      if (std::isfinite(speed) && speed > 0 && std::fabs(speed - before.speed) > 1e-4f) {
        drives[index].speed = speed;
        StoreDrives(item.id, std::move(drives), air ? "Change flight speed" : "Change drive speed", kSpeedGesture);
      }
    }
    // Settled, it may have gone before or after another: it stays the one picked.
    if (const Item* now = VehicleOf(*doc_, item.id)) drive_index_ = IndexOfDrive(now->drives, before, drive_index_);
  }
  if (mine && active) ImGui::SetMouseCursor(drive_bar_end_ ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
  if (drive_bar_item_ == item.id && (deactivated || !active)) {
    if (deactivated) doc_->EndGesture();
    drive_bar_item_ = 0;
  }
  if (hovered && drive_bar_item_ == 0 && !item.drives.empty()) {
    const std::vector<DriveBlock> blocks = DriveBlocks(item, fps);
    for (size_t i = 0; i < blocks.size() && i < item.drives.size(); ++i) {
      const float x0 = x_of(blocks[i].start), x1 = std::max(x0 + px(3), x_of(blocks[i].start + blocks[i].frames));
      if (mouse.x < x0 - Pixel() || mouse.x > x1) continue;
      const bool on_end = mouse.x >= x1 - px(6) && x1 - x0 >= px(12);
      ImGui::SetMouseCursor(on_end ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
      Tooltip(DriveText(item.drives[i], blocks[i], air) +
                  ". Drag to move it, drag its end for how fast it goes, double-click to go to its start, Delete removes it.",
              {});
    }
  }
  return drive_bar_item_ == item.id;
}

void DirectorUi::DrawDriveBars(ImDrawList* rows, const Item& item, float top, float row, float lane_x, float lane_w, float span,
                               bool hovered) {
  if (item.drives.empty()) return;
  const int fps = std::max(1, doc_->film().fps);
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const auto x_of = [&](double frame) { return std::round(lane_x + lane_w * static_cast<float>(frame) / span); };
  const std::vector<DriveBlock> blocks = DriveBlocks(item, fps);
  const bool air = DriveTimingOf(item.kit).mover == VehicleMover::Air;
  const ImU32 tape = Tape(item.tape);
  // Where it stops, if it does (from that frame on it holds).
  int stops_at = -1;
  if (const std::shared_ptr<const DriveTracks> tracks = host_->DriveTracksNow(*doc_)) {
    for (const DriveClash& clash : tracks->clashes) {
      if (clash.item == item.id) stops_at = clash.still ? 0 : std::max(0, clash.frame);
    }
  }
  for (size_t i = 0; i < blocks.size() && i < item.drives.size(); ++i) {
    const bool picked = drive_item_ == item.id && drive_index_ == static_cast<int>(i);
    const ImVec2 min(x_of(blocks[i].start), top + px(4));
    const ImVec2 max(std::max(min.x + px(3), x_of(blocks[i].start + blocks[i].frames)), top + row - px(5));
    boxes_["drive-bar:" + std::to_string(item.id) + ":" + std::to_string(i)] = Rect{min.x, min.y, max.x - min.x, max.y - min.y};
    const bool lit = picked || (hovered && mouse.x >= min.x && mouse.x <= max.x);
    // As a walk's bar: darker than a performance, ringed in the vehicle's tape, a line along it for the path.
    SoftShadow(rows, min, max, px(4), px(3), 90);
    FillV(rows, min, max, Blend(Hex(0x1E1E1E), tape, lit ? 0.30f : 0.18f), Blend(Hex(0x161616), tape, lit ? 0.22f : 0.12f), px(4));
    // The part it never gets to, in red.
    if (stops_at >= 0 && stops_at < blocks[i].start + blocks[i].frames) {
      const float from = std::max(min.x, x_of(stops_at));
      rows->AddRectFilled(ImVec2(from, min.y), max, WithAlpha(color::kRecord, 70), px(4));
      if (from > min.x) rows->AddLine(ImVec2(from, min.y + px(2)), ImVec2(from, max.y - px(2)), color::kRecord, std::max(1.0f, px(1.5f)));
    }
    rows->AddRect(min, max, picked ? color::Accent() : Blend(Hex(0x080808), tape, 0.55f), px(4), 0,
                  picked ? std::max(1.0f, px(1.5f)) : Pixel());
    const float mid = std::round((min.y + max.y) * 0.5f);
    // The grip at its end, where its speed is dragged.
    if (max.x - min.x >= px(12)) {
      rows->AddLine(ImVec2(max.x - px(4), min.y + px(5)), ImVec2(max.x - px(4), max.y - px(5)), Hex(0xFFFFFF, lit ? 120u : 60u),
                    Pixel());
    }
    if (max.x - min.x > px(30)) {
      rows->PushClipRect(ImVec2(min.x + px(2), min.y), ImVec2(max.x - px(7), max.y), true);
      rows->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(min.x + px(7), std::round(mid - fonts_.caption->FontSize * 0.5f - px(2))),
                    lit ? color::kText : Hex(0xDADADA), DriveText(item.drives[i], blocks[i], air).c_str());
      rows->PopClipRect();
    }
  }
}

}  // namespace gta6d::ui
