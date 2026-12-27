#include "core/window_frame.h"

#include <algorithm>
#include <cmath>

namespace gta6d {

FrameInsets InsetsOf(PixelRect window, PixelRect client) {
  return {client.left - window.left, client.top - window.top, window.right - client.right,
          window.bottom - client.bottom};
}

PixelRect WindowAround(PixelRect client, FrameInsets insets) {
  return {client.left - insets.left, client.top - insets.top, client.right + insets.right,
          client.bottom + insets.bottom};
}

PixelPoint DragPosition(PixelPoint window_at_press, PixelPoint cursor_at_press, PixelPoint cursor_now) {
  return {window_at_press.x + (cursor_now.x - cursor_at_press.x),
          window_at_press.y + (cursor_now.y - cursor_at_press.y)};
}

namespace {

// `window` moved, keeping its size, by as little as it takes to lie inside `area`. It must fit.
PixelRect MovedInside(PixelRect window, PixelRect area) {
  int dx = 0;
  int dy = 0;
  if (window.left < area.left) dx = area.left - window.left;
  if (window.right > area.right) dx = area.right - window.right;
  if (window.top < area.top) dy = area.top - window.top;
  if (window.bottom > area.bottom) dy = area.bottom - window.bottom;
  return {window.left + dx, window.top + dy, window.right + dx, window.bottom + dy};
}

bool Fits(PixelRect window, PixelRect area) {
  return window.width() <= area.width() && window.height() <= area.height();
}

}  // namespace

PixelRect ResizedClient(PixelRect client, FrameInsets insets, int width, int height, PixelRect monitor, PixelRect work) {
  const int left = client.left + (client.width() - width) / 2;
  const int top = client.top + (client.height() - height) / 2;
  PixelRect window = WindowAround({left, top, left + width, top + height}, insets);
  if (Fits(window, work)) {
    window = MovedInside(window, work);
  } else if (Fits(window, monitor)) {
    window = MovedInside(window, monitor);
  } else {
    window = {monitor.left, monitor.top, monitor.left + window.width(), monitor.top + window.height()};
  }
  return {window.left + insets.left, window.top + insets.top, window.right - insets.right,
          window.bottom - insets.bottom};
}

namespace {

bool SameRect(PixelRect a, PixelRect b) {
  return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

}  // namespace

bool FillsScreen(PixelRect client, PixelRect monitor, PixelRect work) {
  return SameRect(client, work) || SameRect(client, monitor);
}

FullScreenMove ToggledFullScreen(PixelRect client, FrameInsets insets, PixelRect monitor, PixelRect work,
                                 PixelRect before) {
  if (FillsScreen(client, monitor, work)) {
    if (before.width() > 0) return {before, false, {}};
    PixelSize size{1280, 720};
    while (size.width > 640 && !Fits(WindowAround({0, 0, size.width, size.height}, insets), work)) {
      size = {size.width * 3 / 4, size.height * 3 / 4};
    }
    return {ResizedClient(client, insets, size.width, size.height, monitor, work), false, {}};
  }
  return {work, true, PlaceToGoBackTo(client, work)};
}

PixelRect PlaceToGoBackTo(PixelRect client, PixelRect work) {
  if (!Fits(client, work) || (client.width() == work.width() && client.height() == work.height())) return {};
  return MovedInside(client, work);
}

EditorPlace PlaceForEditor(PixelRect client, PixelRect monitor, PixelRect work, bool maximised) {
  if (maximised) return {work, PlaceWhy::Maximised};
  const bool taskbar = !SameRect(monitor, work);
  if (taskbar && (SameRect(client, monitor) || client.bottom > work.bottom || client.right > work.right)) {
    return {work, PlaceWhy::CoversTaskbar};
  }
  return {client, PlaceWhy::Stays};
}

bool MaySizeAgain(SizeSettle last, uint64_t now_ms, bool picture_is_client, uint64_t presents_now) {
  if (last.changed_at_ms == 0) return true;
  const uint64_t since = now_ms > last.changed_at_ms ? now_ms - last.changed_at_ms : 0;
  if (since >= kSettleMostMs) return true;
  if (since < kSettleLeastMs) return false;
  return picture_is_client && presents_now >= last.presents + kSettlePresents;
}

int EdgesAt(float x, float y, float width, float height, float band, float corner, bool fills_screen) {
  if (fills_screen) return 0;
  if (width <= 0 || height <= 0 || x < 0 || y < 0 || x >= width || y >= height) return 0;
  const bool in_left = x < band;
  const bool in_right = x >= width - band;
  const bool in_top = y < band;
  const bool in_bottom = y >= height - band;
  const bool near_left = x < corner;
  const bool near_right = x >= width - corner;
  const bool near_top = y < corner;
  const bool near_bottom = y >= height - corner;
  int edges = 0;
  if (in_left || ((in_top || in_bottom) && near_left)) edges |= window_edge::kLeft;
  if (in_right || ((in_top || in_bottom) && near_right)) edges |= window_edge::kRight;
  if (in_top || ((in_left || in_right) && near_top)) edges |= window_edge::kTop;
  if (in_bottom || ((in_left || in_right) && near_bottom)) edges |= window_edge::kBottom;
  return edges;
}

PixelRect DraggedClient(PixelRect client, int edges, PixelPoint press, PixelPoint cursor, int min_width, int min_height) {
  const int dx = cursor.x - press.x;
  const int dy = cursor.y - press.y;
  PixelRect out = client;
  if (edges & window_edge::kLeft) out.left = std::min(client.left + dx, client.right - min_width);
  if (edges & window_edge::kRight) out.right = std::max(client.right + dx, client.left + min_width);
  if (edges & window_edge::kTop) out.top = std::min(client.top + dy, client.bottom - min_height);
  if (edges & window_edge::kBottom) out.bottom = std::max(client.bottom + dy, client.top + min_height);
  return out;
}

PixelRect KeptShape(PixelRect dragged, PixelRect before, int edges, int shape_width, int shape_height) {
  if (shape_width <= 0 || shape_height <= 0 || edges == 0) return dragged;
  const bool across = (edges & (window_edge::kLeft | window_edge::kRight)) != 0;
  const bool up = (edges & (window_edge::kTop | window_edge::kBottom)) != 0;
  bool width_leads = across;
  if (across && up) {
    const double wider = std::abs(dragged.width() - before.width()) / static_cast<double>(std::max(1, before.width()));
    const double taller = std::abs(dragged.height() - before.height()) / static_cast<double>(std::max(1, before.height()));
    width_leads = wider >= taller;
  }
  PixelRect out = dragged;
  if (width_leads) {
    const int height = static_cast<int>(std::lround(static_cast<double>(dragged.width()) * shape_height / shape_width));
    if (edges & window_edge::kTop) {
      out.top = out.bottom - height;
    } else {
      out.bottom = out.top + height;
    }
  } else {
    const int width = static_cast<int>(std::lround(static_cast<double>(dragged.height()) * shape_width / shape_height));
    if (edges & window_edge::kLeft) {
      out.left = out.right - width;
    } else {
      out.right = out.left + width;
    }
  }
  return out;
}

}  // namespace gta6d
