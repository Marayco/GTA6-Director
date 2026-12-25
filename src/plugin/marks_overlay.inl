// The marks on the ground (core/ground_marks.h), drawn by the card between the game's picture in the editor and what the
// editor draws over it: a callback of Dear ImGui's list. With the scene's depth, what stands in front of a mark hides it;
// when there is none, they are drawn all the same.
struct MarksDrawn {
  uint64_t present = 0;
  int count = 0;
  bool depth = false;
};
MarksDrawn g_marks_drawn;   // under scene_depth::mutex

// What the card drew last, for State.
std::string MarksOnTheCard() {
  std::lock_guard<std::mutex> lock(scene_depth::mutex);
  if (g_marks_drawn.count == 0 || PresentCount() - g_marks_drawn.present > 2) return "none on the card";
  return std::to_string(g_marks_drawn.count) + (g_marks_drawn.depth ? " with depth" : " without depth");
}

bool MarksReady(Renderer& r) {
  static const bool off = switched_off::Is(SwitchedPart::MarksDepth);
  return !off && r.marks.Ready(r.device, r.format);
}

void DrawMarks(const ImDrawList*, const ImDrawCmd* cmd) {
  Renderer& r = g_renderer;
  const MarksFrame& frame = *static_cast<const MarksFrame*>(cmd->UserCallbackData);
  // The editor is laid out as wide as the picture is shown, and drawn as wide as the buffer is.
  const float x = static_cast<float>(r.width) / static_cast<float>(std::max(1u, r.layout_width));
  const float picture[4] = {frame.picture[0] * x, frame.picture[1], frame.picture[2] * x, frame.picture[3]};
  const D3D12_RECT clip{static_cast<LONG>(std::max(0.0f, cmd->ClipRect.x)), static_cast<LONG>(std::max(0.0f, cmd->ClipRect.y)),
                        static_cast<LONG>(cmd->ClipRect.z), static_cast<LONG>(cmd->ClipRect.w)};
  MarksPass::Depth depth;
  UINT view = 11;   // typed null
  std::lock_guard<std::mutex> lock(scene_depth::mutex);
  if (frame.depth && scene_depth::texture && scene_depth::Available()) {
    const DepthStats& seen = scene_depth::snapshot;
    view = scene_depth::View(r);
    depth.width = seen.width;
    depth.height = seen.height;
    depth.far_share = 1.0f / seen.far_plane;
    depth.near_less_far = 1.0f / seen.near_plane - depth.far_share;
  }
  depth.view = r.texture_heap->GetGPUDescriptorHandleForHeapStart();
  depth.view.ptr += static_cast<UINT64>(view) * r.texture_size;
  const int drawn = r.marks.Draw(r.list, frame, picture, depth, static_cast<float>(r.width), static_cast<float>(r.height), clip);
  if (drawn > 0 && frame.depth) scene_depth::marks_at.store(PresentCount());
  g_marks_drawn = {PresentCount(), drawn, depth.width > 0};
}
