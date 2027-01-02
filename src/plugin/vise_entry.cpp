// VISE's plugin interface (third_party/vise/vise.h): Director's name in VISE's own list of plugins, and a row in the
// game's pause menu that opens the editor.
//
// VISE calls this while it loads the plugin, long before there is a game. Nothing else depends on it: the worker
// (plugin_main.cpp) starts by itself, and under a loader that does not know this interface it is never called.

#include "plugin/vise_entry.h"

#include <atomic>
#include <cstddef>
#include <string_view>

#pragma warning(push, 3)
#include "../../third_party/vise/vise.h"
#pragma warning(pop)
#pragma warning(disable : 4505)   // the header's own small functions, not all used here

#include "plugin/commands.h"
#include "plugin/free_camera.h"

namespace {

constexpr std::string_view kName = "GTA6 Director";
constexpr std::string_view kAuthor = "Marayco";
constexpr std::string_view kPauseMenu = "pause_menu";
constexpr double kAskAgainSeconds = 2.0;

std::atomic<const vise_host_api_v1*> g_target_host{nullptr};
const vise_host_api_v1* g_host = nullptr;
vise_handle_t g_row{};
bool g_settled = false;    // the row is there, or this VISE will not have it
std::atomic<bool> g_out{false};
double g_since_asked = kAskAgainSeconds;

vise_str_view_t View(std::string_view text) { return {text.data(), text.size()}; }

// Whether this VISE is new enough to have a function that stands at `offset` in its table.
bool Has(const vise_host_api_v1* host, size_t offset) { return host->size >= offset + sizeof(void*); }

int32_t VISE_CALL RowChosen(void*, vise_handle_t) {
  gta6d::free_camera::OpenOnceRunning();
  return 1;   // handled: the game's own action behind the row stays out
}

// A row of its own, not one on VISE's page of plugins: that page is drawn by VISE's overlay, which it leaves out next to
// frame generation unless a plugin asked for a row while it was loaded, and which then turns frame generation off.
void VISE_CALL AskForTheRow(void*, double seconds) {
  if (g_out.load()) {
    if (g_row.id != 0) g_host->unregister_pause_entry(g_host->ctx, g_row);
    g_row = {};
    g_settled = true;
  }
  if (g_settled) return;
  g_since_asked += seconds;
  if (g_since_asked < kAskAgainSeconds) return;
  g_since_asked = 0;
  int32_t there = 0;
  if (g_host->query_capability(g_host->ctx, View(kPauseMenu), &there) != VISE_OK || !there) return;
  vise_pause_entry_desc_v1 row{};
  row.size = VISE_PAUSE_ENTRY_DESC_V15_SIZE;
  row.flags = VISE_PAUSE_ENTRY_FLAG_TOP_LEVEL;
  row.label = View(kName);
  row.on_select = &RowChosen;
  vise_status_t made = g_host->register_pause_entry(g_host->ctx, &row, &g_row);
  if (made == VISE_ERR_INVALID_ARG) {
    row.flags = VISE_PAUSE_ENTRY_FLAG_NONE;   // a VISE from before the flags: every row is one of its own there
    made = g_host->register_pause_entry(g_host->ctx, &row, &g_row);
  }
  if (made == VISE_ERR_UNAVAILABLE) return;
  g_settled = true;
  if (made != VISE_OK) g_host->log(g_host->ctx, VISE_LOG_WARN, View("no row in the pause menu; F2 opens Director"));
}

}  // namespace

gta6d::vise_entry::Target gta6d::vise_entry::TargetImage() {
  const auto* host = g_target_host.load(std::memory_order_acquire);
  vise_target_image_info_v1 image{};
  image.size = sizeof(image);
  if (!host || g_out.load() || host->target_image(host->ctx, &image) != VISE_OK) return {};
  return {image.base_address, image.image_size, image.coff_timestamp};
}

void gta6d::vise_entry::TakeRowOut() { g_out.store(true); }

// Always taken, whatever the version: refused, VISE would unload the plugin under its worker.
VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
  if (!host || !info) return VISE_ERR_INVALID_ARG;
  *info = {};
  info->size = sizeof(*info);
  info->abi_major = host->abi_major;
  info->name = View(kName);
  info->version = View(gta6d::kPluginVersion);
  info->author = View(kAuthor);
  if (host->abi_major != VISE_ABI_MAJOR) return VISE_OK;
  if (Has(host, offsetof(vise_host_api_v1, target_image)) && host->target_image)
    g_target_host.store(host, std::memory_order_release);
  if (!Has(host, offsetof(vise_host_api_v1, unregister_pause_entry)) || !host->register_tick ||
      !host->query_capability || !host->register_pause_entry || !host->unregister_pause_entry || !host->log) return VISE_OK;
  g_host = host;
  vise_handle_t tick{};
  host->register_tick(host->ctx, &AskForTheRow, nullptr, &tick);
  return VISE_OK;
}
