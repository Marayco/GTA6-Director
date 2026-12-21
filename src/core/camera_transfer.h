#pragma once

#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

#include "core/camera_track.h"

namespace gta6d {

// Numeric samples only. No user-supplied names are interpolated into scripts.
// Metres, Y up, -Z forward. Both hosts receive the same vertical field of view.
inline std::string CameraScript(const std::vector<CameraView>& samples, int width, int height, int fps, bool blender) {
  if (samples.empty() || width <= 0 || height <= 0 || fps <= 0) return {};
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::setprecision(10);
  if (blender) {
    out << "import bpy, math\nfrom mathutils import Matrix\nw,h,fps = " << width << ',' << height << ',' << fps
        << "\nframes = [\n";
  } else {
    out << "(function(){\nvar w=" << width << ",h=" << height << ",fps=" << fps << ";\nvar frames=[\n";
  }
  for (size_t i = 0; i < samples.size(); ++i) {
    const auto& v = samples[i];
    if (v.fov <= 0 || v.fov >= 180) return {};
    for (float n : {v.position[0], v.position[1], v.position[2], v.yaw, v.pitch, v.roll, v.fov})
      if (!std::isfinite(n)) return {};
    if (i) out << ",\n";
    out << '[' << v.position[0] << ',' << v.position[1] << ',' << v.position[2] << ','
        << v.yaw << ',' << v.pitch << ',' << v.roll << ',' << v.fov << ']';
  }
  if (blender) {
    out << R"(
]
scene = bpy.data.scenes.new("Director")
cam = bpy.data.cameras.new("Director")
obj = bpy.data.objects.new("Camera", cam)
scene.collection.objects.link(obj)
scene.camera = obj
if bpy.context.window:
    bpy.context.window.scene = scene
scene.render.resolution_percentage = 100
scene.render.resolution_x, scene.render.resolution_y = w,h
scene.render.fps, scene.render.fps_base = fps,1.0
scene.frame_start, scene.frame_end = 1,len(frames)
cam.sensor_fit = 'VERTICAL'
cam.clip_end = 50000
obj.rotation_mode = 'QUATERNION'
R = Matrix.Rotation
basis = R(math.pi/2, 3, 'X')
previous = None
for i,(x,y,z,yaw,pitch,roll,fov) in enumerate(frames,1):
    obj.location = x,-z,y
    rot = (basis @ R(yaw,3,'Y') @ R(pitch,3,'X') @ R(-roll,3,'Z')).to_quaternion()
    if previous and rot.dot(previous) < 0:
        rot.negate()
    previous = rot
    obj.rotation_quaternion = rot
    obj.keyframe_insert(data_path='location', frame=i)
    obj.keyframe_insert(data_path='rotation_quaternion', frame=i)
    cam.lens = 0.5*cam.sensor_height/math.tan(math.radians(fov)/2)
    cam.keyframe_insert(data_path='lens', frame=i)
scene.frame_set(1)
)";
  } else {
    out << R"(
];
app.beginUndoGroup("Import Director camera");
try {
  if (!app.project) app.newProject();
  var comp=app.project.items.addComp("Director",w,h,1,frames.length/fps,fps);
  var cam=comp.layers.addCamera("Director camera",[w/2,h/2]);
  cam.autoOrient=AutoOrientType.CAMERA_OR_POINT_OF_INTEREST;
  var tr=cam.property("ADBE Transform Group"), times=[], positions=[], targets=[], rolls=[], zooms=[];
  for (var i=0;i<frames.length;i++) {
    var f=frames[i], p=[w/2+100*f[0],h/2-100*f[1],-100*f[2]], cp=Math.cos(f[4]);
    times.push(i/fps);
    positions.push(p);
    targets.push([p[0]-100*Math.sin(f[3])*cp,p[1]-100*Math.sin(f[4]),p[2]+100*Math.cos(f[3])*cp]);
    var roll=f[5]*180/Math.PI;
    if (i) roll+=360*Math.round((rolls[i-1]-roll)/360);
    rolls.push(roll);
    zooms.push(h/(2*Math.tan(f[6]*Math.PI/360)));
  }
  tr.property("ADBE Position").setValuesAtTimes(times,positions);
  tr.property("ADBE Anchor Point").setValuesAtTimes(times,targets);
  tr.property("ADBE Rotate Z").setValuesAtTimes(times,rolls);
  cam.property("ADBE Camera Options Group").property("ADBE Camera Zoom").setValuesAtTimes(times,zooms);
  comp.openInViewer();
} finally { app.endUndoGroup(); }
})();
)";
  }
  return out.str();
}

}  // namespace gta6d
