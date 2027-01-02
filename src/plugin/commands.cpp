#include "plugin/commands.h"

#include <tlhelp32.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include "core/dress.h"
#include "core/dress_times.h"
#include "core/drive_plan.h"
#include "core/walk_plan.h"
#include "core/export_command.h"
#include "core/image_file.h"
#include "core/still_settings.h"
#include "core/video_writer.h"
#include "core/model_key.h"
#include "core/png_writer.h"
#include "core/pose_track.h"
#include "core/protocol.h"
#include "core/hand_props.h"
#include "core/hands.h"
#include "core/light_preset.h"
#include "core/missions.h"
#include "core/native_guard.h"
#include "core/packed_resource.h"
#include "core/vehicle_shop.h"
#include "core/wardrobe_data.h"
#include "core/weapon_names.h"
#include "plugin/actors.h"
#include "plugin/arms.h"
#include "plugin/around.h"
#include "plugin/body_capture.h"
#include "plugin/body_cloth.h"
#include "plugin/body_player.h"
#include "plugin/bones.h"
#include "plugin/health.h"
#include "plugin/interface_layer.h"
#include "plugin/scene_props.h"
#include "plugin/scenes.h"
#include "plugin/vehicles.h"
#include "plugin/wheel_feed.h"
#include "plugin/weapon_things.h"
#include "plugin/world_things.h"
#include "plugin/lights.h"
#include "plugin/walker.h"
#include "plugin/cast_list.h"
#include "plugin/clip_player.h"
#include "plugin/clip_ways.h"
#include "plugin/body_rig.h"
#include "plugin/director.h"
#include "plugin/door_breaks.h"
#include "plugin/film_puffs.h"
#include "plugin/thing_ways.h"
#include "plugin/face_sync.h"
#include "plugin/faces.h"
#include "plugin/film_rooms.h"
#include "plugin/fly.h"
#include "plugin/frame_burst.h"
#include "plugin/game_clock.h"
#include "plugin/frame_order.h"
#include "plugin/free_camera.h"
#include "plugin/game.h"
#include "plugin/game_window.h"
#include "plugin/game_image.h"
#include "plugin/upscale_tap.h"
#include "plugin/game_input.h"
#include "plugin/gamepad.h"
#include "plugin/hang_watch.h"
#include "plugin/hunt.h"
#include "plugin/insides.h"
#include "plugin/keys.h"
#include "plugin/log.h"
#include "plugin/looks.h"
#include "plugin/mission.h"
#include "core/file_names.h"
#include "plugin/mission_launcher.h"
#include "plugin/cinematic_trigger.h"
#include "plugin/retro_record.h"
#include "plugin/vegetation.h"
#include "plugin/wheel_fx.h"
#include "plugin/wind.h"
#include "plugin/natives.h"
#include "plugin/notices.h"
#include "plugin/physics_rest.h"
#include "plugin/pools.h"
#include "plugin/population.h"
#include "plugin/poser.h"
#include "plugin/props.h"
#include "plugin/overlay.h"
#include "plugin/parachute.h"
#include "plugin/parity.h"
#include "plugin/picture.h"
#include "plugin/place_state.h"
#include "plugin/record.h"
#include "plugin/rotors.h"
#include "plugin/scenery.h"
#include "plugin/script_gate.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"
#include "plugin/steering.h"
#include "plugin/studio_lights.h"
#include "plugin/throws.h"
#include "plugin/travel.h"
#include "plugin/wardrobe.h"
#include "ui/files.h"
#include "kinhook/core/memory.hpp"

namespace gta6d {
namespace {

using protocol::Reply;
using Tokens = std::vector<std::string>;

constexpr size_t kMaxRead = 1u << 20;
constexpr size_t kMaxString = 4096;
constexpr size_t kPage = 4096;
// How long a command waits for the game's scripts to run its part.
constexpr uint32_t kTickWaitMs = 3000;

std::string Narrow(const std::wstring& wide) {
  if (wide.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                    nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(n > 0 ? n : 0), '\0');
  if (n > 0) {
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), n,
                        nullptr, nullptr);
  }
  return out;
}

std::wstring Widen(const std::string& text) {
  if (text.empty()) return {};
  const int n =
      MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring out(static_cast<size_t>(n > 0 ? n : 0), L'\0');
  if (n > 0) {
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n);
  }
  return out;
}

// An address is a number, "game+<offset>" for the game's image, "exe+<offset>" for the layer's own
// executable, or "<module>+<offset>".
bool ResolveAddress(const Context& context, const std::string& text, uintptr_t* out,
                    std::string* error) {
  protocol::AddressExpr expr;
  if (!protocol::ParseAddress(text, &expr)) {
    *error = "bad address: " + text;
    return false;
  }
  uintptr_t base = 0;
  if (!expr.module.empty()) {
    if (expr.module == "game") {
      base = context.game.base;
    } else if (expr.module == "exe") {
      base = context.exe.base;
    } else {
      base = reinterpret_cast<uintptr_t>(GetModuleHandleW(Widen(expr.module).c_str()));
    }
    if (!base) {
      *error = "module not loaded: " + expr.module;
      return false;
    }
  }
  *out = base + static_cast<uintptr_t>(expr.offset);
  return true;
}

bool ParseCount(const Tokens& t, size_t index, uint64_t fallback, uint64_t* out) {
  if (index >= t.size()) {
    *out = fallback;
    return true;
  }
  return protocol::ParseU64(t[index], out);
}

// `hooked` and `problem`: gta6d and the launcher say with them whether the plugin that answers can do anything.
std::string Ping(const Context& context) {
  const script_tick::State tick = script_tick::Get();
  Reply reply;
  reply.Bool("ok", true)
      .U64("pid", context.pid)
      .Str("plugin", kPluginVersion)
      .U64("protocol", protocol::kProtocolVersion)
      .Bool("hooked", tick.hooked);
  if (!tick.problem.empty()) reply.Str("problem", tick.problem);
  return reply.Done();
}

std::string Modules() {
  HANDLE snap = INVALID_HANDLE_VALUE;
  for (int attempt = 0; attempt < 8 && snap == INVALID_HANDLE_VALUE; ++attempt) {
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
    if (snap == INVALID_HANDLE_VALUE && GetLastError() != ERROR_BAD_LENGTH) break;
  }
  if (snap == INVALID_HANDLE_VALUE) return protocol::Error("module snapshot failed");
  std::string list = "[";
  MODULEENTRY32W entry{};
  entry.dwSize = sizeof(entry);
  for (BOOL more = Module32FirstW(snap, &entry); more; more = Module32NextW(snap, &entry)) {
    if (list.size() > 1) list.push_back(',');
    list += Reply()
                .Str("name", Narrow(entry.szModule))
                .Addr("base", reinterpret_cast<uintptr_t>(entry.modBaseAddr))
                .Addr("size", entry.modBaseSize)
                .Done();
  }
  CloseHandle(snap);
  list.push_back(']');
  return Reply().Bool("ok", true).Raw("modules", list).Done();
}

std::string Read(const Context& context, const Tokens& t) {
  if (t.size() != 3) return protocol::Error("usage: r <address> <length>");
  uintptr_t address = 0;
  uint64_t length = 0;
  std::string error;
  if (!ResolveAddress(context, t[1], &address, &error)) return protocol::Error(error);
  if (!protocol::ParseU64(t[2], &length) || length == 0 || length > kMaxRead) {
    return protocol::Error("length must be 1..1048576");
  }
  std::vector<uint8_t> buffer(static_cast<size_t>(length));
  if (!kinhook::memory::ReadSafe(address, buffer.data(), buffer.size())) {
    return protocol::Error("memory not readable");
  }
  std::string hex = protocol::ToHex(buffer.data(), buffer.size());
  // Wipe the raw copy before the buffer is freed, so a later `find` for the same bytes does
  // not report this leftover as if it were game memory.
  SecureZeroMemory(buffer.data(), buffer.size());
  return Reply().Bool("ok", true).Addr("addr", address).Str("hex", hex).Done();
}

std::string Write(const Context& context, const Tokens& t) {
  if (t.size() != 3) return protocol::Error("usage: w <address> <hex bytes>");
  uintptr_t address = 0;
  std::string error;
  std::vector<uint8_t> bytes;
  if (!ResolveAddress(context, t[1], &address, &error)) return protocol::Error(error);
  if (!protocol::ParseHexBytes(t[2], &bytes)) return protocol::Error("bad hex bytes");
  if (!kinhook::memory::WriteSafe(address, bytes.data(), bytes.size())) {
    return protocol::Error("memory not writable");
  }
  return Reply().Bool("ok", true).Addr("addr", address).U64("written", bytes.size()).Done();
}

std::string ReadString(const Context& context, const Tokens& t) {
  if (t.size() < 2 || t.size() > 3) return protocol::Error("usage: str <address> [max]");
  uintptr_t address = 0;
  uint64_t limit = 0;
  std::string error;
  if (!ResolveAddress(context, t[1], &address, &error)) return protocol::Error(error);
  if (!ParseCount(t, 2, 256, &limit) || limit == 0 || limit > kMaxString) {
    return protocol::Error("max must be 1..4096");
  }
  std::string text;
  bool terminated = false;
  uintptr_t cursor = address;
  while (text.size() < limit && !terminated) {
    // Read up to the end of the current page so a string ending near an unmapped page works.
    size_t chunk = kPage - (cursor & (kPage - 1));
    if (chunk > limit - text.size()) chunk = static_cast<size_t>(limit - text.size());
    char buffer[kPage];
    if (!kinhook::memory::ReadSafe(cursor, buffer, chunk)) {
      if (text.empty()) return protocol::Error("memory not readable");
      break;
    }
    const void* nul = std::memchr(buffer, 0, chunk);
    const size_t take = nul ? static_cast<size_t>(static_cast<const char*>(nul) - buffer) : chunk;
    text.append(buffer, take);
    terminated = nul != nullptr;
    cursor += chunk;
    SecureZeroMemory(buffer, chunk);
  }
  std::string reply = Reply()
                          .Bool("ok", true)
                          .Addr("addr", address)
                          .Str("text", text)
                          .Bool("terminated", terminated)
                          .Done();
  SecureZeroMemory(text.data(), text.size());
  return reply;
}

const char* StateName(DWORD state) {
  switch (state) {
    case MEM_COMMIT: return "commit";
    case MEM_RESERVE: return "reserve";
    case MEM_FREE: return "free";
  }
  return "unknown";
}

const char* TypeName(DWORD type) {
  switch (type) {
    case MEM_IMAGE: return "image";
    case MEM_MAPPED: return "mapped";
    case MEM_PRIVATE: return "private";
  }
  return "none";
}

std::string Query(const Context& context, const Tokens& t) {
  if (t.size() != 2) return protocol::Error("usage: q <address>");
  uintptr_t address = 0;
  std::string error;
  if (!ResolveAddress(context, t[1], &address, &error)) return protocol::Error(error);
  MEMORY_BASIC_INFORMATION mbi{};
  if (VirtualQuery(reinterpret_cast<const void*>(address), &mbi, sizeof(mbi)) != sizeof(mbi)) {
    return protocol::Error("address cannot be queried");
  }
  Reply reply;
  reply.Bool("ok", true)
      .Addr("addr", address)
      .Addr("base", reinterpret_cast<uintptr_t>(mbi.BaseAddress))
      .Addr("alloc_base", reinterpret_cast<uintptr_t>(mbi.AllocationBase))
      .Addr("size", mbi.RegionSize)
      .Str("state", StateName(mbi.State))
      .Str("type", TypeName(mbi.Type))
      .Addr("protect", mbi.Protect);
  kinhook::target::ModuleInfo owner;
  if (mbi.Type == MEM_IMAGE && kinhook::target::QueryModuleByAddress(address, &owner)) {
    reply.Str("module", owner.name).Addr("rva", address - owner.base);
  }
  return reply.Done();
}

std::string Scan(const Context& context, const Tokens& t) {
  if (t.size() < 2 || t.size() > 4) {
    return protocol::Error("usage: scan <pattern> [section] [max]");
  }
  uint64_t max_hits = 0;
  if (!ParseCount(t, 3, 16, &max_hits) || max_hits == 0 || max_hits > 4096) {
    return protocol::Error("max must be 1..4096");
  }
  std::vector<kinhook::target::PatternByte> parsed;
  if (!kinhook::target::ParsePattern(t[1], &parsed) || parsed.empty()) {
    return protocol::Error("bad pattern");
  }
  // The game's image when there is one: that is where the patterns are.
  kinhook::target::ModuleInfo module = context.exe;
  if (context.game.base && !kinhook::target::QueryModuleByAddress(context.game.base, &module)) {
    return protocol::Error("the game's image cannot be read");
  }
  const char* section = t.size() > 2 && t[2] != "*" ? t[2].c_str() : nullptr;
  const auto hits = kinhook::target::ScanModuleSection(module, t[1], section, static_cast<size_t>(max_hits));
  std::string list = "[";
  for (const uintptr_t hit : hits) {
    if (list.size() > 1) list.push_back(',');
    list += "\"" + kinhook::HexAddress(hit) + "\"";
  }
  list.push_back(']');
  return Reply().Bool("ok", true).U64("count", hits.size()).Raw("hits", list).Done();
}

enum class RegionKind { ReadWrite, Private, Image, Any };

bool RegionWanted(const MEMORY_BASIC_INFORMATION& mbi, RegionKind kind) {
  if (mbi.State != MEM_COMMIT) return false;
  if (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return false;
  const DWORD protect = mbi.Protect & 0xFF;
  const bool writable = protect == PAGE_READWRITE || protect == PAGE_WRITECOPY ||
                        protect == PAGE_EXECUTE_READWRITE || protect == PAGE_EXECUTE_WRITECOPY;
  const bool readable = writable || protect == PAGE_READONLY || protect == PAGE_EXECUTE_READ;
  switch (kind) {
    case RegionKind::ReadWrite: return writable;
    case RegionKind::Private: return writable && mbi.Type == MEM_PRIVATE;
    case RegionKind::Image: return readable && mbi.Type == MEM_IMAGE;
    case RegionKind::Any: return readable;
  }
  return false;
}

// find <hex> [max] [align] [kind]: searches committed memory for a byte sequence, for
// example an object's vtable pointer. The needle and the read buffer live in one private
// allocation that the walk skips, and so is this thread's stack, so the search never reports
// its own copies. Text replies are the one exception: a `str` reply holds the text it read,
// so a search for that same text can also find the plugin's recent reply strings.
std::string Find(const Tokens& t) {
  if (t.size() < 2 || t.size() > 5) {
    return protocol::Error("usage: find <hex bytes> [max] [align] [rw|private|image|any]");
  }
  uint64_t max_hits = 0;
  uint64_t align = 0;
  if (!ParseCount(t, 2, 64, &max_hits) || max_hits == 0 || max_hits > 65536) {
    return protocol::Error("max must be 1..65536");
  }
  if (!ParseCount(t, 3, 1, &align) || align == 0 || align > kPage) {
    return protocol::Error("align must be 1..4096");
  }
  RegionKind kind = RegionKind::ReadWrite;
  if (t.size() > 4) {
    if (t[4] == "rw") kind = RegionKind::ReadWrite;
    else if (t[4] == "private") kind = RegionKind::Private;
    else if (t[4] == "image") kind = RegionKind::Image;
    else if (t[4] == "any") kind = RegionKind::Any;
    else return protocol::Error("kind must be rw, private, image or any");
  }

  constexpr size_t kChunk = 1u << 20;
  constexpr size_t kNeedleMax = 256;
  constexpr ULONGLONG kBudgetMs = 20000;
  const size_t scratch_size = kPage + kChunk + kNeedleMax;
  auto* scratch = static_cast<uint8_t*>(
      VirtualAlloc(nullptr, scratch_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  if (!scratch) return protocol::Error("out of memory");
  const uintptr_t scratch_begin = reinterpret_cast<uintptr_t>(scratch);
  const uintptr_t scratch_end = scratch_begin + scratch_size;
  ULONG_PTR stack_begin = 0;
  ULONG_PTR stack_end = 0;
  GetCurrentThreadStackLimits(&stack_begin, &stack_end);

  size_t needle_size = 0;
  {
    std::vector<uint8_t> parsed;
    if (!protocol::ParseHexBytes(t[1], &parsed) || parsed.size() > kNeedleMax) {
      VirtualFree(scratch, 0, MEM_RELEASE);
      return protocol::Error("needle must be 1..256 hex bytes");
    }
    needle_size = parsed.size();
    std::memcpy(scratch, parsed.data(), needle_size);
    SecureZeroMemory(parsed.data(), parsed.size());  // no second copy left on the heap
  }
  const uint8_t* needle = scratch;
  uint8_t* buffer = scratch + kPage;

  SYSTEM_INFO si{};
  GetSystemInfo(&si);
  uintptr_t cursor = reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress);
  const uintptr_t limit = reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);
  const ULONGLONG deadline = GetTickCount64() + kBudgetMs;

  std::string list = "[";
  uint64_t count = 0;
  uint64_t scanned = 0;
  bool complete = true;

  while (cursor < limit) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<const void*>(cursor), &mbi, sizeof(mbi)) != sizeof(mbi)) break;
    const uintptr_t region = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
    const uintptr_t region_end = region + mbi.RegionSize;
    const bool is_own = (region < scratch_end && region_end > scratch_begin) ||
                        (region < stack_end && region_end > stack_begin);
    if (!is_own && RegionWanted(mbi, kind)) {
      for (uintptr_t at = region; at < region_end; at += kChunk) {
        if (count >= max_hits || GetTickCount64() > deadline) {
          complete = false;
          break;
        }
        // Read a chunk plus enough extra bytes to catch a match that straddles two chunks.
        size_t want = region_end - at;
        if (want > kChunk + needle_size - 1) want = kChunk + needle_size - 1;
        if (want < needle_size) break;
        if (!kinhook::memory::ReadSafe(at, buffer, want)) continue;  // changed under us
        scanned += want < kChunk ? want : kChunk;
        const uint8_t* p = buffer;
        const uint8_t* end = buffer + want - needle_size + 1;
        while (p < end && count < max_hits) {
          p = static_cast<const uint8_t*>(std::memchr(p, needle[0], static_cast<size_t>(end - p)));
          if (!p) break;
          const uintptr_t hit = at + static_cast<uintptr_t>(p - buffer);
          if (hit % align == 0 && std::memcmp(p, needle, needle_size) == 0) {
            if (list.size() > 1) list.push_back(',');
            list += "\"" + kinhook::HexAddress(hit) + "\"";
            ++count;
          }
          ++p;
        }
      }
      if (!complete) break;
    }
    if (region_end <= cursor) break;
    cursor = region_end;
  }
  VirtualFree(scratch, 0, MEM_RELEASE);
  list.push_back(']');
  return Reply()
      .Bool("ok", true)
      .U64("count", count)
      .Raw("hits", list)
      .U64("scanned", scanned)
      .Bool("complete", complete)
      .Done();
}

// A number as JSON.
std::string Number(double value) {
  char text[48];
  std::snprintf(text, sizeof(text), "%.4f", value);
  return text;
}

// A finite number, the whole of the text.
bool ParseNumber(const std::string& text, float* out) {
  char* end = nullptr;
  const double value = std::strtod(text.c_str(), &end);
  if (end == text.c_str() || *end != 0 || !std::isfinite(value)) return false;
  *out = static_cast<float>(value);
  return true;
}

// True when `value` is null, or points at committed memory that can be read now. Guard pages
// count as unreadable: touching one would take the guard off a thread's stack.
bool PointsAtReadable(uint64_t value) {
  if (value == 0) return true;
  MEMORY_BASIC_INFORMATION info{};
  if (!VirtualQuery(reinterpret_cast<const void*>(static_cast<uintptr_t>(value)), &info, sizeof(info))) {
    return false;
  }
  if (info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) return false;
  constexpr DWORD kReadable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                              PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
  return (info.Protect & kReadable) != 0;
}

enum class WriteKind { kQword, kDword, kByte, kFloat, kPointer };

std::string FloatText(const uint8_t* bytes) {
  float value = 0;
  std::memcpy(&value, bytes, sizeof(value));
  char text[32];
  std::snprintf(text, sizeof(text), "%.9g", static_cast<double>(value));
  return text;
}

// wq, wd, wb, wf, wptr: one value, typed, so no pointer or float is ever encoded by hand. The
// reply says what was there before (to put it back) and what is there now (read back).
std::string WriteTyped(const Context& context, const Tokens& t, WriteKind kind) {
  static const char* const kNames[] = {"wq", "wd", "wb", "wf", "wptr"};
  const std::string name = kNames[static_cast<int>(kind)];
  if (t.size() != 3) return protocol::Error("usage: " + name + " <address> <value>");
  uintptr_t address = 0;
  std::string error;
  if (!ResolveAddress(context, t[1], &address, &error)) return protocol::Error(error);

  size_t width = 8;
  uint64_t value = 0;
  if (kind == WriteKind::kFloat) {
    float number = 0;
    if (!ParseNumber(t[2], &number)) return protocol::Error("value must be a finite number");
    width = sizeof(number);
    std::memcpy(&value, &number, sizeof(number));
  } else {
    if (!protocol::ParseU64(t[2], &value)) return protocol::Error("value must be a whole number");
    if (kind == WriteKind::kDword) width = 4;
    if (kind == WriteKind::kByte) width = 1;
    if (width < 8 && value >> (width * 8) != 0) {
      return protocol::Error("value does not fit in " + std::to_string(width) + (width == 1 ? " byte" : " bytes"));
    }
    if (kind == WriteKind::kPointer && !PointsAtReadable(value)) {
      char text[96];
      std::snprintf(text, sizeof(text), "0x%llX does not point at readable memory: nothing written",
                    static_cast<unsigned long long>(value));
      return protocol::Error(text);
    }
  }

  uint8_t before[8]{};
  uint8_t after[8]{};
  if (!kinhook::memory::ReadSafe(address, before, width)) return protocol::Error("memory not readable");
  if (!kinhook::memory::WriteSafe(address, &value, width)) return protocol::Error("memory not writable");
  if (!kinhook::memory::ReadSafe(address, after, width)) return protocol::Error("memory not readable after the write");

  Reply reply;
  reply.Bool("ok", true).Addr("addr", address);
  if (kind == WriteKind::kFloat) {
    reply.Str("before", FloatText(before)).Str("after", FloatText(after));
  } else {
    uint64_t was = 0;
    uint64_t now = 0;
    std::memcpy(&was, before, width);
    std::memcpy(&now, after, width);
    reply.Addr("before", was).Addr("after", now);
  }
  return reply.Done();
}


std::string Floats(const float* values, size_t count) {
  std::string out = "[";
  for (size_t i = 0; i < count; ++i) {
    if (i) out.push_back(',');
    out += std::isfinite(values[i]) ? Number(values[i]) : "null";
  }
  out.push_back(']');
  return out;
}

std::string Info(const Context& context) {
  return Reply()
      .Bool("ok", true)
      .U64("pid", context.pid)
      .Str("exe", context.exe.name)
      .Str("path", Narrow(context.exe.full_path))
      .Addr("base", context.exe.base)
      .Str("game", context.game.name)
      .Addr("game_base", context.game.base)
      .Addr("size_of_image", context.game.size)
      .U64("timestamp", context.game.timestamp)
      .Bool("supported", context.build != nullptr)
      .Str("build", context.build ? context.build->version : "unknown")
      .U64("natives", natives::Count())
      .Str("plugin", kPluginVersion)
      .U64("protocol", protocol::kProtocolVersion)
      .Done();
}

// tick [state]: the plugin's place on the game's script thread.
// What each part of the frame cost (script_tick::Costs), costliest first; `clear` starts counting again.
std::string TickParts() {
  std::string list = "[";
  for (const PartCost& part : script_tick::Costs()) {
    if (list.size() > 1) list.push_back(',');
    list += Reply()
                .Str("name", part.name)
                .Raw("average_ms", Number(part.average_ms))
                .Raw("last_ms", Number(part.last_ms))
                .Raw("worst_ms", Number(part.worst_ms))
                .Raw("total_ms", Number(part.total_ms))
                .U64("runs", part.runs)
                .Done();
  }
  list.push_back(']');
  return Reply().Bool("ok", true).Raw("parts", list).Done();
}

// tick order <vehicle id|0> <actor id|0> [thrown] [ticks]: what the game moves between two ticks (plugin/frame_order.h),
// a table in the plugin's shots folder once they are over. tick stall <ms> [<every so many ticks> [<times>]] | tick stall
// off: slow frames made on purpose.
std::wstring PluginFolder(const Context& context);

std::string TickOrder(const Context& context, const Tokens& t) {
  const std::string usage = "usage: tick order <vehicle id|0> <actor id|0> [thrown] [ticks] | tick stall <ms> [<every> [<times>]] | tick stall off";
  uint64_t numbers[3] = {};
  if (t[1] == "stall") {
    if (t.size() == 3 && t[2] == "off") {
      frame_order::Stall(0, 0, 0);
      return Reply().Bool("ok", true).Done();
    }
    if (t.size() < 3 || t.size() > 5) return protocol::Error(usage);
    for (size_t i = 2; i < t.size(); ++i) {
      if (!protocol::ParseU64(t[i], &numbers[i - 2]) || numbers[i - 2] > 100000) return protocol::Error(usage);
    }
    if (numbers[0] > 5000) return protocol::Error("a stall is 5000 ms at the most");
    frame_order::Stall(static_cast<int>(numbers[0]), static_cast<int>(numbers[1]), static_cast<int>(numbers[2]));
    return Reply().Bool("ok", true).Done();
  }
  const bool thrown = t.size() > 4 && t[4] == "thrown";
  uint64_t ticks = 90;
  if (t.size() < 4 || t.size() > 6 || !protocol::ParseU64(t[2], &numbers[0]) || !protocol::ParseU64(t[3], &numbers[1]) ||
      (t.size() == (thrown ? 6u : 5u) && !protocol::ParseU64(t.back(), &ticks)) || (t.size() == 6 && !thrown) || ticks < 2 || ticks > 2000) {
    return protocol::Error(usage);
  }
  const std::wstring folder = PluginFolder(context);
  if (folder.empty()) return protocol::Error("the plugin's folder is not known");
  frame_order::Watch(numbers[0], numbers[1], static_cast<int>(ticks), thrown);
  for (uint64_t waited = 0; frame_order::Watching() && waited < 200 * ticks + 5000; waited += 20) Sleep(20);
  CreateDirectoryW((folder + L"shots").c_str(), nullptr);
  const std::string path = Narrow(folder + L"shots\\frame_order.csv");
  std::string error;
  if (!ui::WriteText(path, frame_order::Csv(), &error)) return protocol::Error(error);
  return Reply().Bool("ok", true).Str("path", path).Done();
}

std::string TickCommand(const Context& context, const Tokens& t) {
  if (t.size() >= 2 && (t[1] == "order" || t[1] == "stall")) return TickOrder(context, t);
  if (t.size() == 2 && t[1] == "stacks") {
    if (!hang_watch::WriteNow()) return protocol::Error("the watch for a game that stands still is not there");
    return Reply().Bool("ok", true).Str("where", "gta6director.log, in a moment").Done();
  }
  if (t.size() == 2 && t[1] == "callers") return Reply().Bool("ok", true).Str("callers", script_tick::Callers(240)).Done();
  if (t.size() >= 2 && t[1] == "parts") {
    if (t.size() == 3 && t[2] == "clear") {
      script_tick::ClearCosts();
      return Reply().Bool("ok", true).Done();
    }
    if (t.size() == 2) return TickParts();
  }
  if (t.size() == 2 && t[1] == "fault") {
    // A bug in a job, made on purpose: the answer is an error, the game goes on, and the editor says so once.
    std::string error;
    const bool ran = script_tick::Run(
        [] {
          volatile int* volatile nowhere = nullptr;
          *nowhere = 1;
        },
        kTickWaitMs, &error);
    return protocol::Error(ran ? "nothing faulted" : error);
  }
  if (t.size() > 2 || (t.size() == 2 && t[1] != "state")) return protocol::Error("usage: tick [state] | tick callers | tick stacks | tick parts [clear] | tick order ... | tick stall ... | tick fault");
  const script_tick::State s = script_tick::Get();
  const game_clock::Missed missed = game_clock::MissedFrames();
  return Reply()
      .Bool("ok", true)
      .Bool("hooked", s.hooked)
      .U64("ticks", s.ticks)
      .Raw("frame", std::to_string(s.frame))
      .Raw("script_thread", std::to_string(s.script_thread))
      .U64("stood_in", s.stood_in)
      .U64("os_thread", s.os_thread)
      .U64("timer_frames", missed.frames)
      .U64("without_tick", missed.without_tick)
      .U64("without_scripts", missed.without_scripts)
      .Raw("rate", Number(s.rate))
      .Raw("seconds", Number(s.seconds))
      .Raw("age_ms", Number(s.age_ms))
      .U64("jobs", s.jobs)
      .U64("faults", s.faults)
      .Addr("last_fault", s.last_fault)
      .U64("native_faults", natives::Faults())
      .Addr("last_faulted_native", natives::LastFaulted())
      .Done();
}

// One argument of a native, as text: a whole number (a cell), i:<int>, f:<float>, b:0|1,
// v:<x>,<y>,<z> (two cells) or e:<cell>,<cell> (an entity, two cells).
bool ParseNativeArg(const std::string& text, natives::Args* args) {
  const auto split = [](const std::string& list) {
    std::vector<std::string> parts;
    size_t from = 0;
    for (;;) {
      const size_t comma = list.find(',', from);
      parts.push_back(list.substr(from, comma == std::string::npos ? std::string::npos : comma - from));
      if (comma == std::string::npos) break;
      from = comma + 1;
    }
    return parts;
  };
  if (text.size() > 2 && text[1] == ':') {
    const std::string rest = text.substr(2);
    switch (text[0]) {
      case 'i': {
        char* end = nullptr;
        const long value = std::strtol(rest.c_str(), &end, 0);
        if (end == rest.c_str() || *end) return false;
        args->I(static_cast<int32_t>(value));
        return true;
      }
      case 'f': {
        float value = 0;
        if (!ParseNumber(rest, &value)) return false;
        args->F(value);
        return true;
      }
      case 'b':
        if (rest != "0" && rest != "1") return false;
        args->B(rest == "1");
        return true;
      case 'v': {
        const auto parts = split(rest);
        natives::Vec3 v;
        if (parts.size() != 3 || !ParseNumber(parts[0], &v.x) || !ParseNumber(parts[1], &v.y) ||
            !ParseNumber(parts[2], &v.z)) {
          return false;
        }
        args->V(v);
        return true;
      }
      case 'e': {
        const auto parts = split(rest);
        natives::Entity e;
        if (parts.size() != 2 || !protocol::ParseU64(parts[0], &e.a) || !protocol::ParseU64(parts[1], &e.b)) return false;
        args->E(e);
        return true;
      }
      default: return false;
    }
  }
  uint64_t cell = 0;
  if (!protocol::ParseU64(text, &cell)) return false;
  args->U(cell);
  return true;
}

// native <id> [argument]...: calls a native on the game's script thread and says what came back.
// native has <id>: whether this build has it, and where. native near <id> [<how many>]: those whose handlers lie beside its.
std::string NativeCommand(const Context& context, const Tokens& t) {
  const std::string usage = "usage: native <id> [cell | i:<int> | f:<float> | b:0|1 | v:<x>,<y>,<z> | e:<a>,<b> | o:<object number> | p:<hex bytes>]... | native has <id> | native near <id> [<how many>]";
  if ((t.size() == 3 || t.size() == 4) && t[1] == "near") {
    uint64_t id = 0, most = 12;
    if (!protocol::ParseU64(t[2], &id) || (t.size() == 4 && !protocol::ParseU64(t[3], &most))) return protocol::Error(usage);
    std::string list;
    for (const auto& [one, handler] : natives::Near(id, static_cast<size_t>(std::min<uint64_t>(most, 100)))) {
      list += (list.empty() ? "" : ",") + Reply().Addr("id", one).Addr("rva", handler - context.game.base).Done();
    }
    return list.empty() ? protocol::Error("this build has no such native") : Reply().Bool("ok", true).Raw("natives", "[" + list + "]").Done();
  }
  if (t.size() == 3 && t[1] == "has") {
    uint64_t id = 0;
    if (!protocol::ParseU64(t[2], &id)) return protocol::Error(usage);
    const uintptr_t handler = natives::HandlerOf(id);
    Reply reply;
    reply.Bool("ok", true).Bool("has", handler != 0);
    if (handler) reply.Addr("handler", handler).Addr("rva", handler - context.game.base);
    return reply.Done();
  }
  if (t.size() < 2) return protocol::Error(usage);
  uint64_t id = 0;
  if (!protocol::ParseU64(t[1], &id)) return protocol::Error(usage);
  if (!natives::HandlerOf(id)) return protocol::Error("this build has no such native");
  // The game's tasks want their whole sequence; one called bare took the game down.
  if (const char* why = NativeNeedsItsSequence(id)) return protocol::Error(std::string("not by hand: ") + why);
  natives::Args args;
  // p:<hex bytes> is a pointer to those bytes: a native that takes a structure, or fills one in.
  std::vector<std::vector<uint8_t>> memory;
  for (size_t i = 2; i < t.size(); ++i) {
    if (t[i].rfind("p:", 0) == 0) {
      std::vector<uint8_t> bytes;
      if (!protocol::ParseHexBytes(t[i].substr(2), &bytes) || bytes.empty()) return protocol::Error("bad argument: " + t[i]);
      bytes.resize((bytes.size() + 15) / 16 * 16 + 64);   // room for a native that writes past what was given
      memory.push_back(std::move(bytes));
      args.U(reinterpret_cast<uint64_t>(memory.back().data()));
      continue;
    }
    // o:<number>: one of the world's objects, by the number `scenery near` has it with.
    if (t[i].rfind("o:", 0) == 0) {
      uint64_t number = 0;
      natives::Entity object;
      std::string why;
      if (!protocol::ParseU64(t[i].substr(2), &number)) return protocol::Error("bad argument: " + t[i]);
      if (!script_tick::Run([&] { object = pools::ReferenceTo(static_cast<uint32_t>(number)); }, kTickWaitMs, &why)) return protocol::Error(why);
      if (!object.valid()) return protocol::Error("no such object: " + t[i]);
      args.E(object);
      continue;
    }
    if (!ParseNativeArg(t[i], &args)) return protocol::Error("bad argument: " + t[i]);
  }
  natives::Result result;
  std::string error;
  if (!script_tick::Run([&] { result = natives::Call(id, args); }, kTickWaitMs, &error)) return protocol::Error(error);
  if (!result.ok) {
    char text[64];
    std::snprintf(text, sizeof(text), "the native faulted (0x%08X)", result.fault);
    return protocol::Error(text);
  }
  std::string cells = "[";
  for (int i = 0; i < 4; ++i) {
    if (i) cells.push_back(',');
    cells += "\"" + kinhook::HexAddress(result.cells[i]) + "\"";
  }
  cells.push_back(']');
  const natives::Vec3 v = result.Vector();
  const float vector[3] = {v.x, v.y, v.z};
  Reply reply;
  reply.Bool("ok", true)
      .Raw("cells", cells)
      .Raw("int", std::to_string(result.Int()))
      .Raw("float", std::isfinite(result.Float()) ? Number(result.Float()) : "null")
      .Raw("vector", Floats(vector, 3));
  if (!memory.empty()) {
    std::string list = "[";
    for (const auto& bytes : memory) {
      if (list.size() > 1) list.push_back(',');
      list.push_back('"');
      for (size_t at = 0; at + 64 < bytes.size(); ++at) {
        char two[4];
        std::snprintf(two, sizeof(two), "%02x", bytes[at]);
        list += two;
      }
      list.push_back('"');
    }
    list.push_back(']');
    reply.Raw("memory", list);
  }
  return reply.Done();
}

std::string ViewJson(const game::View& view) {
  const float angles[3] = {view.yaw, view.pitch, view.roll};
  const natives::Vec3 in_game = game::ToGame(view.position);
  const float game_place[3] = {in_game.x, in_game.y, in_game.z};
  return Reply()
      .Raw("position", Floats(view.position, 3))
      .Raw("angles", Floats(angles, 3))
      .Raw("fov", Number(view.fov))
      .Raw("game_position", Floats(game_place, 3))
      .Done();
}

const char* UnitsName(game::Units units) {
  switch (units) {
    case game::Units::kDegrees: return "degrees";
    case game::Units::kRadians: return "radians";
    default: return "unknown";
  }
}

// game [state]: the player, the game's camera and the view the frame is drawn from.
// game units degrees|radians|unknown: the unit of the camera natives' rotations.
std::string GameCommand(const Tokens& t) {
  const std::string usage = "usage: game [state] | game units degrees|radians|unknown | game go <x> <y> <z> [heading] | "
                            "game key <name>|mouse1|mouse2 [milliseconds] | game press <name> [milliseconds] | game fade [lift] | game notice [answer|on|off] | game people [on|off]";
  // game people: whether the city's own people and traffic are held back (World > Game people,
  // plugin/population.h) and what the sweeps took; on gives them back to the game, off holds them back.
  if ((t.size() == 2 || (t.size() == 3 && (t[2] == "on" || t[2] == "off"))) && t[1] == "people") {
    if (t.size() == 3) {
      population::Choose(t[2] == "off");
      population::ForThisFilm(t[2] == "off" ? 0 : 1);
    }
    const population::State now = population::Get();
    return Reply()
        .Bool("ok", true)
        .Bool("held", now.held)
        .Bool("deletes", now.how == CityHeld::kOut)
        .Bool("working", now.working)
        .U64("hidden", now.hidden)
        .U64("sweeps", now.sweeps)
        .U64("people_gone", now.people_gone)
        .U64("vehicles_gone", now.vehicles_gone)
        .U64("last_people", static_cast<uint64_t>(now.last_people))
        .U64("last_vehicles", static_cast<uint64_t>(now.last_vehicles))
        .U64("last_seen", static_cast<uint64_t>(now.last_seen))
        .Done();
  }
  // game notice: whether one of the game's full-screen notices is up (plugin/notices.h), and what the
  // watch did about it. game notice answer: it is answered now, whoever has the keys; the reply comes
  // when the scripts run again, when the picture turned out to be no notice, or when its keys went
  // once round. game notice on|off: whether the watch answers by itself (Settings::answer_notices).
  if ((t.size() == 2 || (t.size() == 3 && (t[2] == "answer" || t[2] == "on" || t[2] == "off"))) && t[1] == "notice") {
    if (t.size() == 3 && t[2] != "answer") {
      Settings next = keys::Get();
      next.answer_notices = t[2] == "on";
      std::string error;
      if (!keys::Set(next, &error)) return protocol::Error(error);
    } else if (t.size() == 3) {
      const uint64_t looks = notices::Get().looks;
      notices::Answer();
      const ULONGLONG until = GetTickCount64() + 14000;
      while (GetTickCount64() < until) {
        Sleep(250);
        const script_tick::State tick = script_tick::Get();
        if (tick.age_ms >= 0 && tick.age_ms < 1000) break;
        const notices::State now = notices::Get();
        if (now.looks > looks && !now.answering) break;
      }
    }
    const notices::State now = notices::Get();
    const script_tick::State tick = script_tick::Get();
    return Reply()
        .Bool("ok", true)
        .Bool("watching", now.watching)
        .Bool("up", now.up)
        .Bool("answering", now.answering)
        .Bool("gave_up", now.gave_up)
        .Bool("wish", now.wish)
        .Bool("may", now.may)
        .U64("tried", static_cast<uint64_t>(now.tried))
        .U64("answered", now.answered)
        .U64("looks", now.looks)
        .U64("seen", now.seen)
        .Str("last_key", now.last_key)
        .Raw("scripts_age_ms", Number(static_cast<float>(tick.age_ms)))
        .Done();
  }
  // game key: a key held down for the game with nobody at the keyboard (plugin/game_input.h Press): R
  // for a second and a half takes the game's "Couldn't autosave" notice away, which wants it held.
  // game press: the same, answered at once, so that another key can be pressed while it is held (the commands
  // are served one at a time): `game press W 3000`, then `game key Space 300` walks and jumps.
  // The mouse's buttons for the game too, by these names (a gun's aim and fire, read like a key by the host).
  const auto game_key = [](const std::string& name) {
    if (name == "mouse1" || name == "lbutton") return 0x01;
    if (name == "mouse2" || name == "rbutton") return 0x02;
    return HandKey(name);
  };
  if ((t.size() == 3 || t.size() == 4) && t[1] == "press") {
    const int key = game_key(t[2]);
    float milliseconds = 200.0f;
    if (!key || (t.size() == 4 && (!ParseNumber(t[3], &milliseconds) || milliseconds < 1.0f))) return protocol::Error(usage);
    std::string error;
    if (!game_input::Press(key, static_cast<uint32_t>(std::min(milliseconds, 30000.0f)), &error)) return protocol::Error(error);
    return Reply().Bool("ok", true).U64("key", static_cast<uint64_t>(key)).Done();
  }
  if ((t.size() == 3 || t.size() == 4) && t[1] == "key") {
    const int key = game_key(t[2]);
    float milliseconds = 200.0f;
    if (!key || (t.size() == 4 && (!ParseNumber(t[3], &milliseconds) || milliseconds < 1.0f))) return protocol::Error(usage);
    std::string error;
    const uint64_t before = game_input::PressedReads();
    if (!game_input::Press(key, static_cast<uint32_t>(milliseconds), &error)) return protocol::Error(error);
    Sleep(static_cast<DWORD>(std::min(milliseconds, 30000.0f)) + 50);
    // How many of the game's reads saw it down: none means the game was not reading its keys.
    return Reply().Bool("ok", true).U64("key", static_cast<uint64_t>(key)).U64("reads", game_input::PressedReads() - before).Done();
  }
  // game go: the player's character stands at that place (the director's space), on the ground under
  // it once the world there has streamed in.
  // game fade [lift]: how the game's picture stands after a load (plugin/picture.h), and the load's
  // fade lifted when it was left standing.
  if ((t.size() == 2 || (t.size() == 3 && t[2] == "lift")) && t[1] == "fade") {
    picture::Fade fade;
    bool lifted = false;
    std::string error;
    if (!script_tick::Run(
            [&] {
              if (t.size() == 3) lifted = picture::LiftLoadFade(800);
              fade = picture::Look();
            },
            kTickWaitMs, &error)) {
      return protocol::Error(error);
    }
    return Reply()
        .Bool("ok", true)
        .Bool("known", fade.known)
        .Bool("out", fade.out)
        .Bool("loading", fade.loading)
        .Raw("place", std::to_string(fade.place))
        .Bool("load_out", fade.load_out)
        .Bool("lifted", lifted)
        .Done();
  }
  if ((t.size() == 5 || t.size() == 6) && t[1] == "go") {
    float place[3] = {};
    for (int i = 0; i < 3; ++i) {
      char* end = nullptr;
      place[i] = std::strtof(t[2 + i].c_str(), &end);
      if (end == t[2 + i].c_str() || *end) return protocol::Error(usage);
    }
    // The way the character faces there, radians (0 looks toward -z, as a vehicle's heading).
    float facing = 0;
    if (t.size() == 6) {
      char* end = nullptr;
      facing = std::strtof(t[5].c_str(), &end);
      if (end == t[5].c_str() || *end) return protocol::Error(usage);
    }
    std::string error;
    bool found = false;
    float height = 0;
    // The floor under that height first: in a building the highest ground is its roof (core/film_insides.h).
    const float above[3] = {place[0], place[1] + 2.0f, place[2]};
    FloorBeforeRoof ground;
    // The world there streams in first, and the game's scripts may stand still while it does: a
    // late answer is waited for again (twenty seconds in all).
    const ULONGLONG until = GetTickCount64() + 20000;
    while (!found && GetTickCount64() < until) {
      script_tick::Run(
          [&] {
            game::Focus(place);
            found = game::Ground(above, &height, above[1]);
            if (found) return;
            const InsideNow inside = insides::At(above);
            const bool room = inside.number != 0 && !inside.ready && !inside.off, roof = game::Ground(above, &height);
            const ULONGLONG now = GetTickCount64();
            found = ground.Roof(now / 1000.0, roof, room, now + 1000 >= until);
          },
          kTickWaitMs, &error);
      if (!found) Sleep(100);
    }
    // The game stands a ped that is put somewhere with its feet there (SET_ENTITY_COORDS lifts its middle by
    // its own height). A metre more, as it was, dropped a character onto the ground; the hidden one, which
    // is held and cannot be hit, hung 0.94 m up, and a recording begun there began in the air (2026-12-16).
    const float feet[3] = {place[0], (found ? height : place[1]) + 0.02f, place[2]};
    bool there = false;
    if (!script_tick::Run(
            [&] {
              const natives::Entity player = game::Player();
              there = player.valid();
              if (there) game::Put(player, feet, facing);
              if (!game::camera::IsOn()) game::ClearFocus();
            },
            kTickWaitMs, &error)) {
      return protocol::Error(error);
    }
    if (!there) return protocol::Error("there is no player character now");
    return Reply().Bool("ok", true).Bool("ground", found).Raw("position", Floats(feet, 3)).Done();
  }
  if (t.size() == 3 && t[1] == "units") {
    if (t[2] == "degrees") game::SetCameraUnits(game::Units::kDegrees);
    else if (t[2] == "radians") game::SetCameraUnits(game::Units::kRadians);
    else if (t[2] == "unknown") game::SetCameraUnits(game::Units::kUnknown);
    else return protocol::Error(usage);
    return Reply().Bool("ok", true).Str("units", UnitsName(game::CameraUnits())).Done();
  }
  if (t.size() > 2 || (t.size() == 2 && t[1] != "state")) return protocol::Error(usage);
  natives::Entity player;
  bool there = false;
  float place[3] = {};
  float heading = 0;
  uint64_t model = 0;
  game::View gameplay;
  game::View rendered;
  bool has_gameplay = false;
  bool has_rendered = false;
  natives::Entity car;
  float car_at[3] = {};
  float car_turn[3] = {};
  std::string error;
  const bool ran = script_tick::Run(
      [&] {
        player = game::Player();
        there = game::Where(player, place, &heading);
        model = game::ModelOf(player);
        has_gameplay = game::GameplayView(&gameplay);
        has_rendered = game::RenderedView(&rendered);
        car = game::VehicleOf(player);
        if (car.valid()) {
          game::Origin(car, car_at);
          game::Turn(car, car_turn);
        }
      },
      kTickWaitMs, &error);
  if (!ran) return protocol::Error(error);
  Reply reply;
  reply.Bool("ok", true)
      .Bool("player", there)
      .Addr("player_a", player.a)
      .Addr("player_b", player.b)
      .Addr("model", model)
      .Addr("vehicle_a", car.a)
      .Addr("vehicle_b", car.b)
      .Raw("vehicle_at", Floats(car_at, 3))
      .Raw("vehicle_turn", Floats(car_turn, 3))
      .Raw("position", Floats(place, 3))
      .Raw("heading", Number(heading))
      .Str("units", UnitsName(game::CameraUnits()))
      .Bool("script_camera", game::camera::IsOn());
  if (has_gameplay) reply.Raw("gameplay", ViewJson(gameplay));
  if (has_rendered) reply.Raw("rendered", ViewJson(rendered));
  return reply.Done();
}

bool ParseFloats(const Tokens& t, size_t from, float* out, size_t count) {
  if (t.size() < from + count) return false;
  for (size_t i = 0; i < count; ++i) {
    if (!ParseNumber(t[from + i], &out[i])) return false;
  }
  return true;
}

// cam on | cam off | cam state | cam set <x> <y> <z> <yaw> <pitch> <roll> [fov]: the director's
// script camera, bare: made at the view the frame is drawn from, and placed by hand. Places in the
// director's space, angles in radians.
std::string CamCommand(const Tokens& t) {
  const std::string usage = "usage: cam on | cam off | cam state | cam set <x> <y> <z> <yaw> <pitch> <roll> [fov]";
  if (t.size() < 2) return protocol::Error(usage);
  std::string error;
  std::string failed;
  if (t[1] == "on" && t.size() == 2) {
    const bool ran = script_tick::Run(
        [&] {
          game::View view;
          if (!game::RenderedView(&view)) {
            failed = "the game's view cannot be read";
            return;
          }
          if (!game::camera::On(view, &failed) && failed.empty()) failed = "no script camera";
        },
        kTickWaitMs, &error);
    if (!ran) return protocol::Error(error);
    if (!failed.empty()) return protocol::Error(failed);
  } else if (t[1] == "off" && t.size() == 2) {
    if (!script_tick::Run([] {
          game::camera::Off();
          game::ClearFocus();
        }, kTickWaitMs, &error)) {
      return protocol::Error(error);
    }
  } else if (t[1] == "set" && (t.size() == 8 || t.size() == 9)) {
    float v[7] = {0, 0, 0, 0, 0, 0, 0};
    if (!ParseFloats(t, 2, v, t.size() - 2)) return protocol::Error(usage);
    game::View view;
    for (int i = 0; i < 3; ++i) view.position[i] = v[i];
    view.yaw = v[3];
    view.pitch = v[4];
    view.roll = v[5];
    view.fov = t.size() == 9 ? v[6] : 0;
    if (!script_tick::Run([&] {
          game::camera::Set(view);
          game::Focus(view.position);
        }, kTickWaitMs, &error)) {
      return protocol::Error(error);
    }
  } else if (t[1] != "state" || t.size() != 2) {
    return protocol::Error(usage);
  }
  bool on = false;
  bool rendering = false;
  int handle = -1;
  game::View rendered;
  bool has = false;
  if (!script_tick::Run(
          [&] {
            on = game::camera::IsOn();
            handle = game::camera::Handle();
            rendering = game::camera::Rendering();
            has = game::RenderedView(&rendered);
          },
          kTickWaitMs, &error)) {
    return protocol::Error(error);
  }
  Reply reply;
  reply.Bool("ok", true).Bool("on", on).Raw("handle", std::to_string(handle)).Bool("rendering", rendering);
  if (has) reply.Raw("rendered", ViewJson(rendered));
  return reply.Done();
}

std::string ActorJson(const actors::Actor& a) {
  return Reply()
      .U64("id", a.id)
      .Str("model", a.model)
      .Addr("ped_a", a.ped.a)
      .Addr("ped_b", a.ped.b)
      .Raw("mark", Floats(a.mark, 3))
      .Raw("position", Floats(a.position, 3))
      .Raw("heading", Number(a.heading))
      .Bool("visible", a.visible)
      .Bool("there", a.there)
      .Done();
}

std::string ActorsReply() {
  const actors::Making making = actors::State();
  const spawn::Facts facts = spawn::Get();
  std::string list = "[";
  for (const actors::Actor& a : actors::List()) {
    if (list.size() > 1) list.push_back(',');
    list += ActorJson(a);
  }
  list.push_back(']');
  return Reply()
      .Bool("ok", true)
      .Bool("can", making.can)
      .Bool("busy", making.busy)
      .U64("asks", making.asks)
      .U64("serial", making.serial)
      .Bool("failed", making.failed)
      .Str("note", making.note)
      .U64("made", making.actor)
      .Raw("tls_slot", std::to_string(facts.tls_slot))
      .Addr("program", facts.program)
      .U64("ped_token", facts.ped_token)
      .U64("left_pinned", facts.left_pinned)
      .Raw("actors", list)
      .Done();
}

// actor list | actor make <model> [<x> <y> <z> [heading]] | actor move <id> <x> <y> <z> [heading] |
// actor show <id> on|off | actor remove <id>: the peds this director made. Without a place a new
// one stands two metres in front of the player. `make` waits until the ped is there.
std::string ActorCommand(const Tokens& t) {
  const std::string usage = "usage: actor list | actor make <model> [<x> <y> <z> [heading]] | "
                            "actor move <id> <x> <y> <z> [heading] | actor show <id> on|off | actor remove <id> | "
                            "actor give <id>|me <item> [keep|swap|store|silenced] | actor memory <id> | actor heights";
  if (t.size() < 2) return protocol::Error(usage);
  std::string error;
  if (t[1] == "list" && t.size() == 2) return ActorsReply();
  if (t[1] == "heights" && t.size() == 2) {   // how high each one's middle is over the ground under it
    std::string list = "[";
    if (!script_tick::Run(
            [&] {
              for (const actors::Actor& actor : actors::List()) {
                float at[3], hit[3];
                if (!actor.there || !game::Where(actor.ped, at, nullptr)) continue;
                const float to[3] = {at[0], at[1] - 3.0f, at[2]};
                if (!game::Probe(at, to, hit, actor.ped, game::kProbeStanding)) continue;
                if (list.size() > 1) list.push_back(',');
                list += Reply().U64("id", actor.id).Str("model", actor.model).Raw("mark", Number(actor.mark[1])).Raw("ground", Number(hit[1]))
                            .Raw("feet_below", Number(actor.feet_below)).Raw("over_ground", Number(at[1] - hit[1])).Done();
              }
            },
            kTickWaitMs, &error)) {
      return protocol::Error(error);
    }
    return Reply().Bool("ok", true).Raw("actors", list + "]").Done();
  }
  if (t[1] == "memory" && t.size() == 3) {   // where the game keeps it, to read with `r`
    uint64_t id = 0, object = 0, meta = 0;
    actors::Actor actor;
    if (!protocol::ParseU64(t[2], &id) || !actors::Find(id, &actor) || !actor.there) return protocol::Error("no such actor in the game");
    bool found = false;
    if (!script_tick::Run([&] { found = wardrobe::Places(actor.ped, &object, &meta); }, kTickWaitMs, &error)) return protocol::Error(error);
    if (!found) return protocol::Error("its look could not be found");
    return Reply().Bool("ok", true).Addr("object", object).Addr("look", meta).Done();
  }
  if (t[1] == "make" && (t.size() == 3 || t.size() == 6 || t.size() == 7)) {
    float place[3] = {};
    float heading = 0;
    bool grounded = true;
    if (t.size() == 3) {
      bool found = false;
      if (!script_tick::Run(
              [&] {
                float at[3];
                float facing = 0;
                if (!game::Where(game::Player(), at, &facing)) return;
                // Two metres the way the player faces, on the ground there.
                place[0] = at[0] - std::sin(facing) * 2.0f;
                place[1] = at[1];
                place[2] = at[2] - std::cos(facing) * 2.0f;
                heading = facing + 3.14159265f;
                found = true;
              },
              kTickWaitMs, &error)) {
        return protocol::Error(error);
      }
      if (!found) return protocol::Error("there is no player to stand it in front of");
      grounded = false;
    } else {
      if (!ParseFloats(t, 3, place, 3)) return protocol::Error(usage);
      if (t.size() == 7 && !ParseNumber(t[6], &heading)) return protocol::Error(usage);
    }
    uint64_t asked = 0;
    if (!actors::Make(t[2], place, heading, grounded, &error, &asked)) return protocol::Error(error);
    const ULONGLONG deadline = GetTickCount64() + 30000;
    while (GetTickCount64() < deadline) {
      actors::Making making;
      if (actors::Outcome(asked, &making)) {
        if (making.failed) return protocol::Error(making.note);
        return ActorsReply();
      }
      Sleep(20);
    }
    return protocol::Error("the ped did not come within 30 seconds");
  }
  if (t[1] == "move" && (t.size() == 6 || t.size() == 7)) {
    uint64_t id = 0;
    float place[3] = {};
    actors::Actor actor;
    if (!protocol::ParseU64(t[2], &id) || !ParseFloats(t, 3, place, 3)) return protocol::Error(usage);
    if (!actors::Find(id, &actor)) return protocol::Error("no such actor");
    float heading = actor.heading;
    if (t.size() == 7 && !ParseNumber(t[6], &heading)) return protocol::Error(usage);
    actors::Move(id, place, heading);
    return ActorsReply();
  }
  if (t[1] == "show" && t.size() == 4 && (t[3] == "on" || t[3] == "off")) {
    uint64_t id = 0;
    if (!protocol::ParseU64(t[2], &id)) return protocol::Error(usage);
    if (!actors::SetVisible(id, t[3] == "on")) return protocol::Error("no such actor");
    return ActorsReply();
  }
  // actor give <id>|me <item> [keep|swap|store|silenced]: an inventory item (a weapon's hash) through the
  // game's own task, held and waited for (plugin/spawn.h). The reply says how the task ended. `silenced`: as `swap`, in a
  // setup of the game's with a suppressor.
  if (t[1] == "give" && (t.size() == 4 || t.size() == 5)) {
    uint64_t id = 0, item = 0;
    actors::Actor actor;
    const bool me = t[2] == "me";
    if ((!me && !protocol::ParseU64(t[2], &id)) || !protocol::ParseU64(t[3], &item) || item > 0xFFFFFFFFull) {
      return protocol::Error(usage);
    }
    if (!me && (!actors::Find(id, &actor) || !actor.there)) return protocol::Error("no such actor");
    spawn::Fit fit = spawn::Fit::kKeep;
    const bool silenced = t.size() == 5 && t[4] == "silenced";
    if (t.size() == 5) {
      if (t[4] == "swap" || silenced) fit = spawn::Fit::kSwapRemove;
      else if (t[4] == "store") fit = spawn::Fit::kStore;
      else if (t[4] != "keep") return protocol::Error(usage);
    }
    uint32_t ticket = 0;
    if (!script_tick::Run(
            [&] {
              const natives::Entity ped = me ? game::Player() : actor.ped;
              if (!ped.valid()) {
                error = "there is no such ped";
                return;
              }
              const uint32_t setup = silenced ? game::FirstSilencedSetup(static_cast<uint32_t>(item)) : 0;
              if (silenced && setup == 0) {
                error = "the game has no setup of it with a suppressor";
                return;
              }
              ticket = spawn::AskItem(ped, static_cast<uint32_t>(item), 1, fit, &error, setup);
            },
            kTickWaitMs, &error)) {
      return protocol::Error(error);
    }
    if (!ticket) return protocol::Error(error);
    const ULONGLONG deadline = GetTickCount64() + 30000;
    while (GetTickCount64() < deadline) {
      const spawn::Ticket look = spawn::Look(ticket, true);
      if (look.stage == spawn::Stage::kDone) return Reply().Bool("ok", true).Raw("frames", std::to_string(look.frames)).Done();
      if (look.stage == spawn::Stage::kFailed) return protocol::Error(look.error);
      if (look.stage == spawn::Stage::kNone) return protocol::Error("the ask was lost");
      Sleep(20);
    }
    return protocol::Error("the game did not answer within 30 seconds");
  }
  if (t[1] == "remove" && t.size() == 3) {
    uint64_t id = 0;
    if (!protocol::ParseU64(t[2], &id)) return protocol::Error(usage);
    if (!actors::Remove(id)) return protocol::Error("no such actor");
    Sleep(150);
    return ActorsReply();
  }
  return protocol::Error(usage);
}

// scene scan: what the game's own lists around the person's character hold, vehicles and people, with
// their models, places, distances and who drives each vehicle. Read only.
std::string SceneCommand(const Tokens& t) {
  if (t.size() != 2 || t[1] != "scan") return protocol::Error("usage: scene scan");
  struct Seen {
    game::Entity entity;
    uint64_t model = 0;
    float at[3] = {};
    float metres = 0;
    uint64_t driver = 0;      // a vehicle's: the model of the ped at its wheel
    uint32_t driver_kind = 0; // and how the game counts it among its population
    bool in_vehicle = false;  // a person's
    uint32_t kind = 0;        // how the game counts it among its population (game::PopulationOf)
  };
  std::vector<Seen> cars, people;
  bool cars_read = false, people_read = false;
  uint64_t last_vehicle = 0;
  std::string error;
  if (!script_tick::Run(
          [&] {
            const game::Entity player = game::Player();
            float me[3] = {};
            if (!game::Where(player, me, nullptr)) return;
            last_vehicle = game::LastVehicle().b;
            std::vector<game::Entity> found;
            for (const bool vehicles : {true, false}) {
              const bool read = game::Nearby(player, vehicles, &found);
              (vehicles ? cars_read : people_read) = read;
              for (const game::Entity& entity : found) {
                if (!game::Exists(entity)) continue;
                Seen seen;
                seen.entity = entity;
                seen.model = game::ModelOf(entity);
                seen.kind = game::PopulationOf(entity);
                if (!(vehicles ? game::Origin(entity, seen.at) : game::Where(entity, seen.at, nullptr))) continue;
                seen.metres = std::hypot(seen.at[0] - me[0], seen.at[1] - me[1], seen.at[2] - me[2]);
                if (vehicles) {
                  const game::Entity driver = game::InSeat(entity, -1);
                  if (driver.valid()) {
                    seen.driver = game::ModelOf(driver);
                    seen.driver_kind = game::PopulationOf(driver);
                  }
                } else {
                  seen.in_vehicle = game::VehicleOf(entity).valid();
                }
                (vehicles ? cars : people).push_back(seen);
              }
            }
          },
          kTickWaitMs, &error)) {
    return protocol::Error(error);
  }
  const auto named = [](uint64_t key, bool vehicle) -> std::string {
    if (key == 0) return "";
    if (vehicle) {
      for (const VehicleKind& kind : vehicles::Kinds()) {
        std::string model;
        uint32_t preset = 0;
        if (CityVehicle(kind.path, &model, &preset) && preset == 0 && ModelKey(model) == key) return model;
      }
      return "";
    }
    for (const cast_list::Kind& kind : cast_list::All()) {
      if (ModelKey(kind.model) == key) return kind.model;
    }
    return "";
  };
  const auto list = [&](const std::vector<Seen>& seen, bool vehicles) {
    std::string out = "[";
    for (const Seen& one : seen) {
      if (out.size() > 1) out.push_back(',');
      Reply reply;
      reply.Addr("entity_b", one.entity.b).Addr("model", one.model).Str("name", named(one.model, vehicles)).Raw("at", Floats(one.at, 3)).Raw("metres", Number(one.metres)).U64("kind", one.kind);
      if (vehicles) {
        reply.Addr("driver", one.driver).Str("driver_name", named(one.driver, false)).U64("driver_kind", one.driver_kind);
      } else {
        reply.Bool("in_vehicle", one.in_vehicle);
      }
      out += reply.Done();
    }
    return out + "]";
  };
  return Reply()
      .Bool("ok", true)
      .Bool("vehicles_read", cars_read)
      .Bool("people_read", people_read)
      .Addr("last_vehicle_b", last_vehicle)
      .Raw("vehicles", list(cars, true))
      .Raw("people", list(people, false))
      .Done();
}

// What the game was last told of a vehicle's switches, as an object; null before anything was.
std::string SwitchesText(uint64_t id) {
  VehicleSwitches switches;
  if (!vehicles::SwitchesOf(id, &switches)) return "null";
  return Reply()
      .Raw("doors_open", Number(switches.doors_open))
      .Raw("doors_shut", Number(switches.doors_shut))
      .Raw("headlights", Number(static_cast<int>(switches.headlights)))
      .Raw("indicators", Number(static_cast<int>(switches.indicators)))
      .Bool("cabin_light", switches.cabin_light)
      .Bool("siren", switches.siren)
      .Bool("roof_down", switches.roof_down)
      .Bool("searchlight", switches.searchlight)
      .Bool("drift", switches.drift)
      .Done();
}

std::string VehiclesReply() {
  const vehicles::Making making = vehicles::State();
  std::string list = "[";
  for (const vehicles::Vehicle& v : vehicles::List()) {
    if (list.size() > 1) list.push_back(',');
    list += Reply()
                .U64("id", v.id)
                .Str("model", v.model)
                .U64("preset", v.preset)
                .Raw("mark", Floats(v.mark, 3))
                .Raw("position", Floats(v.position, 3))
                .Raw("heading", Number(v.heading))
                .Raw("lift", Number(v.lift))
                .Raw("floor", Number(v.floor))
                .Raw("length", Number(v.length))
                .Raw("width", Number(v.width))
                .Bool("landed", v.landed)
                .Bool("settled", v.settled)
                .Bool("visible", v.visible)
                .Bool("there", v.there)
                .Bool("wrecked", v.wrecked)
                .Raw("doors_had", Number(v.doors_had))
                .Bool("convertible", v.convertible)
                .Raw("switches", SwitchesText(v.id))
                .Addr("entity_a", v.entity.a)
                .Addr("entity_b", v.entity.b)
                .Bool("driven", vehicles::DriveOf(v.id).on)
                .Bool("moving", vehicles::DriveOf(v.id).moving)
                .Raw("off", Number(vehicles::DriveOf(v.id).off))
                .Raw("worst", Number(vehicles::DriveOf(v.id).worst))
                .U64("placed", static_cast<uint64_t>(vehicles::DriveOf(v.id).placed))
                .U64("shown_put", static_cast<uint64_t>(vehicles::DriveOf(v.id).shown_put))
                .Raw("speed", Number(vehicles::DriveOf(v.id).speed))
                .Done();
  }
  list.push_back(']');
  return Reply()
      .Bool("ok", true)
      .Bool("can", making.can)
      .U64("waiting", making.waiting)
      .U64("serial", making.serial)
      .Bool("failed", making.failed)
      .Str("note", making.note)
      .U64("vehicle_token", spawn::Get().vehicle_token)
      .Raw("vehicles", list)
      .Done();
}

// car list | car make <model> <x> <y> <z> [heading [preset]] | car move <id> <x> <y> <z> [heading] |
// car show <id> on|off | car remove <id>: the vehicles this director made. A place is the ground
// under the vehicle's middle; the heading is in radians.
std::string CarCommand(const Tokens& t) {
  const std::string usage = "usage: car list | car size <model> | car make <model> <x> <y> <z> [heading [preset]] | "
                            "car move <id> <x> <y> <z> [heading] | car show <id> on|off | car engine <id> on|off | car rotor <id> | car remove <id> | "
                            "car free <id> | car seat <id> [seat] | car trace | car look <id> | car push <id> <m/s> [hold,put,forward] | car steer <id> <-1..1> [ticks] | car steer <id> read | car steering [sign] | "
                            "car spots <film vehicle item>";
  if (t.size() < 2) return protocol::Error(usage);
  std::string error;
  if (t[1] == "list" && t.size() == 2) return VehiclesReply();
  if (t[1] == "tune" && t.size() == 8) {
    uint64_t v[6] = {};
    for (int i = 0; i < 6; ++i)
      if (!protocol::ParseU64(t[i+2], &v[i])) return protocol::Error("car tune <id> <grip> <style> <size> <interval> <colour>");
    vehicles::Vehicle car;
    if (!vehicles::Find(v[0], &car) || v[1]<45 || v[1]>150 || v[2]>2 || v[3]<25 || v[3]>200 ||
        v[4]<100 || v[4]>1200 || v[5]>4) return protocol::Error("unknown car or invalid tuning");
    vehicles::Tune(v[0], {int(v[1]), int(v[2]), int(v[3]), int(v[4]), int(v[5])}, v[2] != 0);
    return VehiclesReply();
  }
  // car items <id>|mine: every mod item on it, or on the one the person's character is or was in last, as the game's own list
  // has them, with the slot each goes in, its kit and the version of its model it is taken for.
  if (t[1] == "items" && t.size() == 3) {
    uint64_t id = 0;
    vehicles::Vehicle vehicle;
    const bool mine = t[2] == "mine";
    if (!mine && (!protocol::ParseU64(t[2], &id) || !vehicles::Find(id, &vehicle))) return protocol::Error("no such vehicle");
    std::vector<std::pair<uint32_t, uint32_t>> found;
    std::vector<uint32_t> presets;
    bool read = false, siren_on = false;
    uint32_t kit = 0, version = 0;
    if (!script_tick::Run([&] {
          if (mine) {
            vehicle.entity = game::VehicleOf(game::Player());
            if (!vehicle.entity.valid()) vehicle.entity = game::LastVehicle();
          }
          if (!game::Exists(vehicle.entity)) return;
          kit = game::ModKitOf(vehicle.entity);
          siren_on = game::SirenOn(vehicle.entity);
          game::PresetsOfKit(vehicle.entity, &presets);
          version = vehicles::ReadVersion(vehicle.entity, game::ModelOf(vehicle.entity), vehicles::ReadLook(vehicle.entity));
          std::vector<uint32_t> items;
          read = game::ItemsOn(vehicle.entity, &items);
          for (uint32_t item : items) found.emplace_back(item, game::SlotOfItem(item));
        }, kTickWaitMs, &error)) {
      return protocol::Error(error);
    }
    std::string list = "[";
    for (const auto& [item, slot] : found) {
      char text[96];
      const char* name = LookSlotName(slot);
      std::snprintf(text, sizeof(text), "{\"item\":\"%08X\",\"slot\":\"%08X\",\"look\":%s}", item, slot, name ? "true" : "false");
      list += (list.size() > 1 ? "," : "") + std::string(text);
    }
    list += "]";
    std::string preset_list = "[";
    for (uint32_t pr : presets) {
      char text[16];
      std::snprintf(text, sizeof(text), "\"%08X\"", pr);
      preset_list += (preset_list.size() > 1 ? "," : "") + std::string(text);
    }
    preset_list += "]";
    return Reply().Bool("ok", true).Bool("read", read).Bool("siren_on", siren_on).U64("kit", kit).U64("version", version)
        .Raw("presets", preset_list).U64("count", found.size()).Raw("items", list).Done();
  }
  // car look <id>: its paint, livery, roof and the rest as the game has them (core/vehicle_parts.h), slot by slot.
  if (t[1] == "look" && t.size() == 3) {
    uint64_t id = 0;
    vehicles::Vehicle vehicle;
    if (!protocol::ParseU64(t[2], &id) || !vehicles::Find(id, &vehicle)) return protocol::Error("no such vehicle");
    std::vector<VehiclePart> look;
    const bool known = vehicles::LookOf(id, &look);
    std::string list = "[";
    for (const VehiclePart& part : look) {
      char item[16];
      std::snprintf(item, sizeof(item), "%08X", part.item);
      const char* name = LookSlotName(part.slot);
      list += (list.size() > 1 ? "," : "") + std::string("{\"slot\":\"") + protocol::Escape(name ? name : "?") + "\",\"item\":\"" + item + "\"}";
    }
    list += "]";
    return Reply().Bool("ok", true).U64("vehicle", id).Bool("known", known).U64("count", look.size()).Raw("parts", list).Done();
  }
  // car spots <film vehicle item>: its shape as the lines down onto it read it, and the spots an actor can be put on
  // (core/car_perch.h); asked, it is read on the next ticks.
  if (t[1] == "spots" && t.size() == 3) {
    uint64_t item = 0;
    if (!protocol::ParseU64(t[2], &item)) return protocol::Error(usage);
    return Reply().Bool("ok", true).Raw("shape", director::PerchState(static_cast<int>(item))).Done();
  }
  // car wheels <calls>: the next calls that turn a vehicle's wheels into the log (plugin/wheel_feed.h).
  if (t.size() == 3 && t[1] == "wheels") {
    uint64_t calls = 0;
    if (!protocol::ParseU64(t[2], &calls) || calls > 5000) return protocol::Error("usage: car wheels <calls, 5000 at most>");
    wheel_feed::Watch(static_cast<int>(calls));
    return Reply().Bool("ok", true).U64("calls", calls).Done();
  }
  // car trace: the drives' last ticks into the log. They are kept from the first time it is asked on.
  if (t[1] == "trace" && t.size() == 2) return Reply().Bool("ok", true).U64("ticks", static_cast<uint64_t>(vehicles::LogTheTrace())).Done();
  // car push <id> <m/s> [hold,put,forward]: a test of whether the game lets a vehicle take a speed (a boat it
  // anchors takes none): unheld and given the speed ahead once (hold: every tick, as a drive does; forward: its
  // forward speed too, as a drive gives it), after it is put where it is (put); the speed the game has it at
  // over the next 40 ticks.
  if (t[1] == "push" && (t.size() == 4 || t.size() == 5)) {
    uint64_t id = 0;
    float speed = 0;
    if (!protocol::ParseU64(t[2], &id) || !ParseNumber(t[3], &speed)) return protocol::Error(usage);
    const std::string how = t.size() == 5 ? t[4] : "";
    const bool hold = how.find("hold") != std::string::npos;
    const bool put = how.find("put") != std::string::npos, forward = how.find("forward") != std::string::npos;
    vehicles::Vehicle vehicle;
    if (!vehicles::Find(id, &vehicle) || !vehicle.there) return protocol::Error("no such vehicle");
    const natives::Entity entity = vehicle.entity;
    std::string list;
    for (int tick = 0; tick <= 40; ++tick) {
      float read = -1;
      if (!script_tick::Run(
              [&] {
                read = vehicles::SpeedOf(entity);
                float turn[3] = {};
                game::Turn(entity, turn);
                if (tick == 0) {
                  game::Freeze(entity, false);
                  float at[3] = {};
                  if (put && game::Origin(entity, at)) game::PutOrigin(entity, at, turn[2]);
                }
                if (tick == 0 || (hold && tick < 40)) {
                  const float ahead[3] = {-std::sin(turn[2]) * speed, 0.0f, -std::cos(turn[2]) * speed};
                  if (forward) vehicles::ForwardSpeed(entity, speed);
                  game::SetVelocity(entity, ahead);
                }
              },
              kTickWaitMs, &error)) {
        return protocol::Error(error);
      }
      if (!list.empty()) list += ",";
      list += Number(read);
    }
    return Reply().Bool("ok", true).Raw("speeds", "[" + list + "]").Done();
  }
  // car steering [sign]: drives turn their front wheels with this sign (1 as built, -1 the other way, 0 not at all).
  if (t[1] == "steering" && t.size() >= 2 && t.size() <= 5) {
    float sign = 0, gain = 1.0f;
    if (t.size() >= 3) {
      if (!ParseNumber(t[2], &sign) || (t.size() == 5 && !ParseNumber(t[4], &gain))) return protocol::Error(usage);
      vehicles::SetSteering(sign, t.size() >= 4 && t[3] == "follow", gain);
    }
    return Reply().Bool("ok", true).Raw("sign", Number(vehicles::Steering())).Done();
  }
  // car steer <id> <-1..1> [ticks]: the front wheels turned (plugin/steering.h), posted each tick for `ticks` (60).
  if (t[1] == "steer" && t.size() == 4 && t[3] == "read") {
    uint64_t id = 0;
    if (!protocol::ParseU64(t[2], &id)) return protocol::Error(usage);
    vehicles::Vehicle vehicle;
    if (!vehicles::Find(id, &vehicle) || !vehicle.there) return protocol::Error("no such vehicle");
    float read = -9;
    bool ok = false;
    if (!script_tick::Run([&] { ok = steering::Read(vehicle.entity, &read); }, kTickWaitMs, &error)) return protocol::Error(error);
    return Reply().Bool("ok", ok).Raw("steer", Number(read)).Done();
  }
  if (t[1] == "steer" && (t.size() == 4 || t.size() == 5)) {
    uint64_t id = 0, ticks = 60;
    float steer = 0;
    if (!protocol::ParseU64(t[2], &id) || !ParseNumber(t[3], &steer) || (t.size() == 5 && !protocol::ParseU64(t[4], &ticks))) {
      return protocol::Error(usage);
    }
    vehicles::Vehicle vehicle;
    if (!vehicles::Find(id, &vehicle) || !vehicle.there) return protocol::Error("no such vehicle");
    const natives::Entity entity = vehicle.entity;
    std::string why;
    uint64_t posted = 0;
    float before = -9, after = -9;
    for (uint64_t tick = 0; tick < std::min<uint64_t>(ticks, 600); ++tick) {
      bool ok = false;
      if (!script_tick::Run(
              [&] {
                if (tick == 0) steering::Read(entity, &before);
                ok = steering::Set(entity, steer, &why);
                steering::Read(entity, &after);
              },
              kTickWaitMs, &error)) {
        return protocol::Error(error);
      }
      if (!ok) break;
      ++posted;
    }
    return Reply().Bool("ok", posted > 0).U64("posted", posted).Raw("before", Number(before)).Raw("after", Number(after)).Str("why", why).Done();
  }
  // car rotor <id>: a helicopter's rotors as the game has them (plugin/rotors.h).
  if (t[1] == "rotor" && t.size() == 3) {
    uint64_t id = 0;
    vehicles::Vehicle vehicle;
    if (!protocol::ParseU64(t[2], &id) || !vehicles::Find(id, &vehicle) || !vehicle.there) return protocol::Error("no such vehicle");
    rotors::State now;
    bool ok = false;
    if (!script_tick::Run([&] { ok = rotors::Read(vehicle.entity, &now); }, kTickWaitMs, &error)) return protocol::Error(error);
    return Reply().Bool("ok", ok).Bool("engine", now.engine).Bool("held", now.held).U64("rotors", static_cast<uint64_t>(now.count))
        .Raw("speed", Number(now.speed)).Raw("turning", Number(now.turning)).Raw("full", Number(now.full))
        .Raw("bent", Number(now.bent)).Raw("bent_most", Number(now.bent_most)).Done();
  }
  // car engine <id> on|off
  if (t[1] == "engine" && t.size() == 4 && (t[3] == "on" || t[3] == "off")) {
    uint64_t id = 0;
    if (!protocol::ParseU64(t[2], &id) || !vehicles::SetEngine(id, t[3] == "on")) return protocol::Error("no such vehicle");
    return VehiclesReply();
  }
  // car size <model>: the model's box as the game has it, without making one.
  if (t[1] == "size" && t.size() == 3) {
    float length = 0, width = 0, floor = 0;
    if (!vehicles::Size(t[2], &length, &width, &floor, &error)) return protocol::Error(error);
    return Reply().Bool("ok", true).Str("model", t[2]).Raw("length", Number(length)).Raw("width", Number(width)).Raw("floor", Number(floor)).Done();
  }
  if (t[1] == "make" && t.size() >= 6 && t.size() <= 8) {
    float place[3] = {};
    float heading = 0;
    uint64_t preset = 0;
    if (!ParseFloats(t, 3, place, 3)) return protocol::Error(usage);
    if (t.size() >= 7 && !ParseNumber(t[6], &heading)) return protocol::Error(usage);
    if (t.size() == 8 && !protocol::ParseU64(t[7], &preset)) return protocol::Error(usage);
    const uint64_t before = vehicles::State().serial;
    if (!vehicles::Make(t[2], static_cast<uint32_t>(preset), place, heading, 0, &error)) return protocol::Error(error);
    const ULONGLONG deadline = GetTickCount64() + 30000;
    while (GetTickCount64() < deadline) {
      const vehicles::Making making = vehicles::State();
      if (making.serial != before) {
        if (making.failed) return protocol::Error(making.note);
        return VehiclesReply();
      }
      Sleep(20);
    }
    return protocol::Error("the vehicle did not come within 30 seconds");
  }
  if (t[1] == "move" && (t.size() == 6 || t.size() == 7)) {
    uint64_t id = 0;
    float place[3] = {};
    vehicles::Vehicle vehicle;
    if (!protocol::ParseU64(t[2], &id) || !ParseFloats(t, 3, place, 3)) return protocol::Error(usage);
    if (!vehicles::Find(id, &vehicle)) return protocol::Error("no such vehicle");
    float heading = vehicle.heading;
    if (t.size() == 7 && !ParseNumber(t[6], &heading)) return protocol::Error(usage);
    vehicles::Move(id, place, heading);
    return VehiclesReply();
  }
  if (t[1] == "show" && t.size() == 4 && (t[3] == "on" || t[3] == "off")) {
    uint64_t id = 0;
    if (!protocol::ParseU64(t[2], &id)) return protocol::Error(usage);
    if (!vehicles::SetVisible(id, t[3] == "on")) return protocol::Error("no such vehicle");
    return VehiclesReply();
  }
  // car free <id>: the person's to drive | car seat <id> [seat]: the person's character onto a seat
  if (t[1] == "free" && t.size() == 3) {
    uint64_t id = 0;
    if (!protocol::ParseU64(t[2], &id)) return protocol::Error(usage);
    if (!vehicles::Release(id)) return protocol::Error("no such vehicle");
    return VehiclesReply();
  }
  if (t[1] == "seat" && (t.size() == 3 || t.size() == 4)) {
    uint64_t id = 0;
    float seat = -1;
    if (!protocol::ParseU64(t[2], &id) || (t.size() == 4 && !ParseNumber(t[3], &seat))) return protocol::Error(usage);
    game::Entity player;
    if (!script_tick::Run([&] { player = game::Player(); }, kTickWaitMs, &error)) return protocol::Error(error);
    if (!vehicles::Seat(id, player, static_cast<int>(seat))) return protocol::Error("no such vehicle");
    return VehiclesReply();
  }
  if (t[1] == "remove" && t.size() == 3) {
    uint64_t id = 0;
    if (!protocol::ParseU64(t[2], &id)) return protocol::Error(usage);
    if (!vehicles::Remove(id)) return protocol::Error("no such vehicle");
    return VehiclesReply();
  }
  return protocol::Error(usage);
}

// look <player|actor id>: how many looks (whole outfits) its model has and how the last ask went |
// look <player|actor id> wear <n> [model]: puts look n on, of another model when one is named |
// look model <name>: how many looks a model has.
std::string LookCommand(const Tokens& t) {
  const std::string usage = "usage: look <player|actor id> | look <player|actor id> wear <n> [model] | look model <name>";
  if (t.size() < 2) return protocol::Error(usage);
  std::string error;
  if (t[1] == "model" && t.size() == 3) {
    int count = -1;
    std::string why;
    if (!script_tick::Run([&] { count = looks::CountOf(ModelKey(t[2]), &why); }, kTickWaitMs, &error)) return protocol::Error(error);
    if (count < 0) return protocol::Error(why);
    return Reply().Bool("ok", true).Str("model", t[2]).U64("looks", static_cast<uint64_t>(count)).Done();
  }
  const bool player = t[1] == "player";
  uint64_t id = 0;
  actors::Actor actor;
  if (!player && (!protocol::ParseU64(t[1], &id) || !actors::Find(id, &actor))) return protocol::Error("no such actor");
  natives::Entity ped = actor.ped;
  if (t.size() == 2) {
    int count = -1;
    std::string why;
    if (!script_tick::Run(
            [&] {
              if (player) ped = game::Player();
              count = looks::Count(ped, &why);
            },
            kTickWaitMs, &error)) {
      return protocol::Error(error);
    }
    if (count < 0) return protocol::Error(why);
    const looks::Worn worn = looks::Of(ped);
    return Reply()
        .Bool("ok", true)
        .U64("looks", static_cast<uint64_t>(count))
        .Raw("worn", std::to_string(worn.index))
        .Bool("busy", worn.busy)
        .Bool("failed", worn.failed)
        .Str("note", worn.note)
        .Raw("seconds", Number(worn.seconds))
        .Done();
  }
  uint64_t index = 0;
  if ((t.size() == 4 || t.size() == 5) && t[2] == "wear" && protocol::ParseU64(t[3], &index)) {
    const uint64_t donor = t.size() == 5 ? ModelKey(t[4]) : 0;
    bool asked = false;
    std::string why;
    if (!script_tick::Run(
            [&] {
              if (player) ped = game::Player();
              asked = looks::Wear(ped, static_cast<int>(index), donor, &why);
            },
            kTickWaitMs, &error)) {
      return protocol::Error(error);
    }
    if (!asked) return protocol::Error(why);
    // The look's files come from disk the first time: wait for the answer, as `actor make` does.
    for (int i = 0; i < 120; ++i) {
      Sleep(100);
      const looks::Worn worn = looks::Of(ped);
      if (worn.busy) continue;
      if (worn.failed) return protocol::Error(worn.note);
      return Reply().Bool("ok", true).U64("worn", index).Raw("seconds", Number(worn.seconds)).Done();
    }
    return protocol::Error("the look did not go on within 12 seconds");
  }
  return protocol::Error(usage);
}

// --- the director ----------------------------------------------------------------------------------

std::string FlightJson() {
  const fly::State s = fly::Get();
  const float angles[3] = {s.yaw, s.pitch, s.roll};
  return Reply()
      .Bool("flying", s.flying)
      .Bool("input", s.input)
      .Raw("position", Floats(s.position, 3))
      .Raw("angles", Floats(angles, 3))
      .Raw("fov", Number(s.fov))
      .Raw("speed", Number(s.speed))
      .Bool("held", s.held)
      .Bool("steering", s.steering)
      .Bool("by_pad", s.by_pad)
      .U64("buttons", s.buttons)
      .U64("mouse_events", s.mouse_events)
      .U64("key_events", s.key_events)
      .U64("retakes", s.retakes)
      .Bool("tells_cuts", fly::TellsCuts())
      .U64("cuts", fly::CutsToldSoFar())
      .Bool("begins_light", fly::BeginsLight())
      .U64("lights_begun", fly::LightsBegunSoFar())
      .Bool("mouse_messages", fly::Legacy())
      .Bool("key_messages", fly::KeyMessages())
      .Done();
}

// freecam on | off | state: the free camera with its editor, as its key (F2) turns it on and off.
std::string FreeCamCommand(const Tokens& t) {
  if (t.size() != 2 || (t[1] != "on" && t[1] != "off" && t[1] != "state")) {
    return protocol::Error("usage: freecam on | freecam off | freecam state");
  }
  std::string error;
  if (t[1] == "on" && !free_camera::Enter(&error)) return protocol::Error(error);
  if (t[1] == "off" && !free_camera::Leave(&error)) return protocol::Error(error);
  const free_camera::State s = free_camera::Get();
  return Reply()
      .Bool("ok", true)
      .Bool("supported", s.supported)
      .Bool("on", s.on)
      .Bool("recording", s.recording)
      .U64("presses", s.presses)
      .Str("last", s.last)
      .Raw("flight", FlightJson())
      .Done();
}

// record [state] | start [<actor item>] [shown|hidden] | start game [shown|hidden] | stop | keep | discard: record mode, as the editor's
// Record button and an actor's Record path start it. From the free camera the game is the person's again
// while the view it shows and their character are recorded; stop goes back into the free camera and puts the
// take on the timeline: a camera of its own, or, started for an actor, a take on that actor's track from the
// playhead. `shown` keeps the editor on screen through it (Show director); with neither, as Settings says
// (Ask records hidden). `game` starts it as Record's key does with the free camera off. keep and discard answer the question the take that came back asks.
// record path <actor item> [at <frame>] [count <0-10>] [shown|hidden]: a path for the actor, as the Actor page's Record path: three
// seconds in the actor's place first, unless another count is given. record start <actor item> does without a count.
// record along on|off: the film's other people and vehicles go on from the playhead while an actor's path is recorded.
std::string RecordCommand(const Tokens& t) {
  const std::string usage = "usage: record [state] | record start [<actor item>|game] [shown|hidden] | "
                            "record path <actor item> [at <frame>] [count <0-10>] [shown|hidden] | "
                            "record along on|off | record stop | "
                            "record keep | record discard | record keys <actor item>";
  // record keys: an actor's takes as they are kept, each key as [seconds, x, y, z, heading in degrees].
  if (t.size() == 3 && t[1] == "keys") {
    uint64_t item = 0;
    if (!protocol::ParseU64(t[2], &item)) return protocol::Error(usage);
    std::string takes = "[";
    for (const std::vector<BodyKey>& take : director::TakesOf(static_cast<int>(item))) {
      if (takes.size() > 1) takes += ",";
      takes += "[";
      for (size_t k = 0; k < take.size(); ++k) {
        char text[128];
        std::snprintf(text, sizeof(text), "%s[%.3f,%.3f,%.3f,%.3f,%.1f]", k ? "," : "", static_cast<double>(take[k].seconds),
                      static_cast<double>(take[k].place[0]), static_cast<double>(take[k].place[1]),
                      static_cast<double>(take[k].place[2]), static_cast<double>(take[k].heading) * 57.29578);
        takes += text;
      }
      takes += "]";
    }
    takes += "]";
    return Reply().Bool("ok", true).Raw("takes", takes).Done();
  }
  std::string error;
  std::string said;
  if (t.size() >= 2 && t[1] == "start" && t.size() <= 4) {
    bool shown = keys::Get().record_director == RecordDirector::Show;
    bool from_the_game = false;
    uint64_t item = 0;
    for (size_t i = 2; i < t.size(); ++i) {
      if (t[i] == "shown" || t[i] == "hidden") {
        shown = t[i] == "shown";
      } else if (t[i] == "game" && i == 2) {
        from_the_game = true;
      } else if (item == 0 && protocol::ParseU64(t[i], &item) && item != 0) {
        director::RecordTakeFor(static_cast<int>(item));
      } else {
        return protocol::Error(usage);
      }
    }
    if (!free_camera::StartRecording(shown, &error, from_the_game, 0)) return protocol::Error(error);
  } else if (t.size() >= 3 && t[1] == "path") {
    // As the Actor page's Record path, from the playhead or the frame that is given.
    uint64_t item = 0, count = 3, frame = 0;
    bool shown = keys::Get().record_director == RecordDirector::Show, at = false;
    if (!protocol::ParseU64(t[2], &item) || item == 0) return protocol::Error(usage);
    for (size_t i = 3; i < t.size(); ++i) {
      if (t[i] == "shown" || t[i] == "hidden") {
        shown = t[i] == "shown";
      } else if (t[i] == "at" && i + 1 < t.size() && protocol::ParseU64(t[i + 1], &frame)) {
        at = true;
        ++i;
      } else if (t[i] == "count" && i + 1 < t.size() && protocol::ParseU64(t[i + 1], &count) && count <= 10) {
        ++i;
      } else {
        return protocol::Error(usage);
      }
    }
    if (free_camera::Recording()) return protocol::Error("a take is being recorded: end it first (record stop)");
    if (at && !director::SetPlayhead(static_cast<int>(frame), &error)) return protocol::Error(error);
    director::RecordTakeFor(static_cast<int>(item));
    if (!free_camera::StartRecording(shown, &error, false, static_cast<int>(count))) return protocol::Error(error);
  } else if (t.size() == 3 && t[1] == "along" && (t[2] == "on" || t[2] == "off")) {
    director::PlayAlong(t[2] == "on" ? 1 : 0);
  } else if (t.size() == 2 && t[1] == "stop") {
    if (!free_camera::StopRecording(&error)) return protocol::Error(error);
  } else if (t.size() == 2 && (t[1] == "keep" || t[1] == "discard")) {
    if (!director::AnswerTake(t[1] == "keep", &said)) return protocol::Error(said);
  } else if (!(t.size() == 1 || (t.size() == 2 && t[1] == "state"))) {
    return protocol::Error(usage);
  }
  const record::State s = record::Get();
  const ui::TakeNow question = director::TakeQuestion();
  return Reply()
      .Bool("ok", true)
      .Bool("recording", free_camera::Recording())
      .U64("count", static_cast<uint64_t>(free_camera::CountLeft()))
      .Bool("along", director::PlayAlong())
      .Bool("director_shown", overlay::Get().recording_shown)
      .Bool("asking", question.asking)
      .Str("take", question.name)
      .Str("said", said)
      .Raw("elapsed", Number(static_cast<float>(s.elapsed)))
      .U64("ticks", s.ticks)
      .U64("body", s.body)
      .U64("car", s.car)
      .U64("others", s.others)
      .U64("actor", static_cast<uint64_t>(director::TakeActor()))
      .Bool("free_camera", free_camera::Get().on)
      .Done();
}

std::string TimingJson(const overlay::Timing& timing) {
  return Reply()
      .Raw("average_ms", Number(static_cast<float>(timing.average_ms)))
      .Raw("worst_ms", Number(static_cast<float>(timing.worst_ms)))
      .U64("runs", timing.runs)
      .Done();
}

// ui show | hide | state | page <name> | action <id> | fault: the editor over the game's picture. ui blur passes |
// pixels: how the depth of field that is watched is made (overlay::SmallPasses); its cost is `card` in the state.
std::string UiCommand(const Tokens& t) {
  const std::string usage = "usage: ui show | ui hide | ui state | ui page <name> | ui action <id> | ui fault | "
                            "ui do <steps; of; the; hands> | ui hands off | ui blur passes | ui blur pixels";
  if (t.size() < 2) return protocol::Error(usage);
  std::string error;
  if ((t[1] == "show" || t[1] == "hide") && t.size() == 2) {
    if (!overlay::Show(t[1] == "show", &error)) return protocol::Error(error);
    fly::Hold(t[1] == "show");
  } else if (t[1] == "page" && t.size() == 3) {
    if (!director::ShowPage(t[2], &error)) return protocol::Error(error);
  } else if (t[1] == "action" && t.size() == 3) {
    if (!director::RunAction(t[2], &error)) return protocol::Error(error);
  } else if (t[1] == "fault" && t.size() == 2) {
    director::FaultNextFrame();
  } else if (t[1] == "do" && t.size() >= 3) {
    // The hands (core/hands.h): the editor's pointer and keys worked from here, with nobody at the
    // machine and nothing of its mouse, its keyboard or its windows touched. Answers once every step
    // was carried out.
    std::string script;
    for (size_t i = 2; i < t.size(); ++i) script += (i > 2 ? " " : "") + t[i];
    if (!overlay::Get().visible) return protocol::Error("the editor is not shown (ui show)");
    if (!overlay::HandsDo(script, &error)) return protocol::Error(error);
    const ULONGLONG deadline = GetTickCount64() + 60000;
    while (overlay::Hands().waiting > 0) {
      if (GetTickCount64() > deadline) return protocol::Error("the steps were not carried out within a minute");
      Sleep(10);
    }
    Sleep(80);   // the frames that show what the last step did
  } else if (t[1] == "blur" && t.size() == 3 && (t[2] == "passes" || t[2] == "pixels")) {
    overlay::SmallPasses(t[2] == "passes");
  } else if (t[1] == "hands" && t.size() == 3 && t[2] == "off") {
    overlay::HandsOff();
  } else if (t[1] != "state" || t.size() != 2) {
    return protocol::Error(usage);
  }
  const overlay::State s = overlay::Get();
  return Reply()
      .Bool("ok", true)
      .Bool("hooked", s.hooked)
      .Bool("bound", s.bound)
      .Bool("visible", s.visible)
      .U64("presents", s.presents)
      .U64("frames", s.frames)
      .U64("skipped", s.skipped)
      .U64("editor_faults", s.editor_faults)
      .Addr("editor_fault", s.editor_fault)
      .Addr("swap_chain", s.swap_chain)
      .Addr("queue", s.queue)
      .U64("width", s.width)
      .U64("height", s.height)
      .U64("buffers", s.buffers)
      .U64("format", s.format)
      .U64("thread", s.thread)
      .U64("dpi", s.dpi)
      .Raw("scale", Number(s.ui_scale))
      .Raw("monitor", Floats(s.monitor, 4))
      .Str("pointer", s.pointer)
      .Raw("pointer_at", Floats(s.pointer_at, 2))
      .Bool("hands", overlay::Hands().on)
      .Str("page", director::PageName())
      .Str("notice", director::LastNotice())
      .Bool("typing", director::Typing())
      .Raw("frame", TimingJson(s.frame))
      .Raw("render", TimingJson(s.render))
      .Raw("card", TimingJson(s.card))
      .Str("blur", overlay::SmallPassesOn() ? "passes" : "pixels")
      .Str("marks", s.marks)
      .U64("ticks_skipped", s.ticks_skipped)
      .Str("problem", s.problem)
      .Done();
}

std::string FilmReply() {
  const director::State s = director::Get();
  std::string keys = "[";
  for (size_t i = 0; i < s.keys.size(); ++i) keys += (i ? "," : "") + std::to_string(s.keys[i]);
  keys += "]";
  std::string cast = "[";
  bool first = true;
  for (const ui::ActorInfo& actor : director::Actors()) {
    if (!first) cast += ",";
    first = false;
    cast += Reply()
                .U64("item", static_cast<uint64_t>(actor.item))
                .U64("ped", actor.id)
                .Str("name", actor.name)
                .Bool("visible", actor.visible)
                .Raw("position", Floats(actor.position, 3))
                .Raw("heading", Number(actor.heading))
                .Raw("distance", Number(actor.distance))
                .Done();
  }
  cast += "]";
  std::string rides = "[";
  first = true;
  for (const director::FilmRide& ride : director::FilmRides()) {
    if (!first) rides += ",";
    first = false;
    rides += Reply()
                 .U64("actor", static_cast<uint64_t>(ride.actor))
                 .U64("vehicle", static_cast<uint64_t>(ride.vehicle))
                 .U64("seat", static_cast<uint64_t>(ride.seat))
                 .U64("from", static_cast<uint64_t>(ride.from))
                 .Raw("until", std::to_string(ride.until))
                 .Str("state", ride.state)
                 .Str("problem", ride.problem)
                 .Done();
  }
  rides += "]";
  std::string guns = "[";
  first = true;
  for (const director::FilmGun& gun : director::FilmGuns()) {
    if (!first) guns += ",";
    first = false;
    char holds[16];
    std::snprintf(holds, sizeof(holds), "0x%08X", gun.holds);
    guns += Reply()
                .U64("actor", static_cast<uint64_t>(gun.actor))
                .U64("aims", static_cast<uint64_t>(gun.aims))
                .U64("shots", static_cast<uint64_t>(gun.shots))
                .Str("holds", holds)
                .Raw("dies_at", std::to_string(gun.dies_at))
                .U64("killed_by", static_cast<uint64_t>(gun.killed_by))
                .Bool("fighting", gun.fighting)
                .Bool("aiming", gun.aiming)
                .Bool("dead", gun.dead)
                .Str("fall", gun.fall)
                .Done();
  }
  guns += "]";
  std::string cabins = "[";
  first = true;
  for (const auto& [model, seats] : director::CabinSeatsFound()) {
    if (!first) cabins += ",";
    first = false;
    cabins += Reply().Str("model", model).U64("seats", static_cast<uint64_t>(seats)).Done();
  }
  cabins += "]";
  std::string vehicles = "[";
  first = true;
  for (const director::FilmVehicle& vehicle : director::FilmVehicles()) {
    if (!first) vehicles += ",";
    first = false;
    std::string drives = "[";
    for (size_t i = 0; i < vehicle.drives.size(); ++i) {
      const director::FilmDrive& drive = vehicle.drives[i];
      drives += (i ? "," : "") + Reply()
                                     .Str("name", drive.name)
                                     .U64("start", static_cast<uint64_t>(std::max(0, drive.start)))
                                     .U64("frames", static_cast<uint64_t>(std::max(0, drive.frames)))
                                     .Raw("metres", Number(static_cast<float>(drive.metres)))
                                     .Bool("take", drive.take)
                                     .Done();
    }
    drives += "]";
    vehicles += Reply()
                    .U64("item", static_cast<uint64_t>(vehicle.item))
                    .Str("name", vehicle.name)
                    .U64("vehicle", vehicle.vehicle)
                    .Raw("position", Floats(vehicle.position, 3))
                    .Raw("heading", Number(vehicle.heading))
                    .Raw("drives", drives)
                    .Raw("explodes", [&] {
                      std::string frames = "[";
                      for (size_t i = 0; i < vehicle.explodes.size(); ++i) frames += (i ? "," : "") + std::to_string(vehicle.explodes[i]);
                      return frames + "]";
                    }())
                    .Bool("wrecked", vehicle.wrecked)
                    .Done();
  }
  vehicles += "]";
  std::string film_lights;   // by the names of the Light page's rows, those a light has
  for (const Item& light : director::FilmLights()) {
    const LightPresetInfo* info = LightPresetOf(light.light_preset);
    const HueSat colour = LightHueSat(light, light.light_colour);
    Reply one;
    one.U64("item", static_cast<uint64_t>(light.id)).Str("name", light.name).Str("preset", info ? info->word : "").Str("kind", LightKindTitle(light));
    one.Raw("position", Floats(light.position, 3)).Raw("turn", Number(light.light_yaw)).Raw("tilt", Number(light.light_pitch));
    one.Raw("intensity", Number(light.light_bright * 100.0f)).Raw("range", Number(RangeShare(light, light.light_reach) * 100.0f)).Raw("metres", Number(light.light_reach));
    if (HasBeam(light)) one.Raw("inner", Number(InnerAngle(light))).Raw("outer", Number(light.light_cone));
    if (HasSheet(light)) one.Raw("size", Number(SheetSize(light))).Raw("rotate", Number(light.light_roll));
    one.Raw("hue", Number(colour.hue)).Raw("saturation", Number(colour.saturation * 100.0f)).Bool("shadows", light.light_shadows);
    film_lights += (film_lights.empty() ? "" : ",") + one.Done();
  }
  const director::PlaceReads place = director::PlaceReadsNow();
  return Reply()
      .Bool("ok", true)
      .U64("fps", static_cast<uint64_t>(s.fps))
      .U64("length", static_cast<uint64_t>(s.length))
      .U64("playhead", static_cast<uint64_t>(s.playhead))
      .Raw("time", Number(static_cast<float>(s.time)))
      .Bool("playing", s.playing)
      .Bool("paused", s.paused)
      .Bool("cinematic", s.cinematic)
      .Raw("speed", Number(s.speed))
      .Bool("looking_through", s.looking_through)
      .U64("camera", static_cast<uint64_t>(s.camera))
      .Str("camera_name", s.camera_name)
      .U64("cameras", static_cast<uint64_t>(s.cameras))
      .Raw("keys", keys)
      .U64("actors", static_cast<uint64_t>(s.actors))
      .Raw("cast", cast)
      .Raw("vehicles", vehicles)
      .Raw("lights", "[" + film_lights + "]")
      .Raw("rides", rides)
      .Raw("guns", guns)
      .Raw("cabin_seats", cabins)
      .Raw("world_speed", Number(s.world_speed))
      .Raw("frozen_at", Number(s.frozen_at))
      .Raw("reveal_s", Number(director::RevealSeconds()))
      .Bool("idle_runs", director::IdleWorldRuns())
      .Bool("stands", director::StandsByTheFilm())
      .Bool("world_stands", director::WorldStoodLast())
      .Raw("world_ms", Number(director::WorldMs()))
      .Raw("reads_per_second", Number(place.rate))
      .Raw("reads_that_load", Number(place.loads))
      .Raw("place_calm_s", Number(place.calm))
      .Bool("held", s.held)
      .Raw("smallest_step_us", Number(game::SmallestStepNow() * 1e6))
      .U64("ticks", s.ticks)
      .U64("ticks_skipped", s.ticks_skipped)
      .U64("placed", s.placed)
      .U64("rays_cast", s.rays_cast)
      .U64("rays_kept", s.rays_kept)
      .U64("rays_late", s.rays_late)
      .U64("rays_guessed", s.rays_guessed)
      .Done();
}

// ray <x> <y> <z> <x> <y> <z> [what]: a line through the world, in the director's space; `what` is
// the game's own mask of the things that stop it (-1 all).
std::string RayCommand(const Tokens& t) {
  const std::string usage = "usage: ray <x> <y> <z> <x> <y> <z> [what]: where the line meets the world, and the water's surface there";
  if (t.size() != 7 && t.size() != 8) return protocol::Error(usage);
  float v[6] = {};
  float what = -1;
  if (!ParseFloats(t, 1, v, 6)) return protocol::Error(usage);
  if (t.size() == 8 && !ParseNumber(t[7], &what)) return protocol::Error(usage);
  bool found = false, wet = false;
  float hit[3] = {}, normal[3] = {};
  float surface = 0;
  uint64_t entity[2] = {};
  std::string error;
  if (!script_tick::Run(
          [&] {
            found = game::Probe(v, v + 3, hit, natives::Entity{}, static_cast<int>(what), entity, normal);
            const float* end = found ? hit : v + 3;
            wet = game::Water(end, end[1], &surface);
          },
          kTickWaitMs, &error)) {
    return protocol::Error(error);
  }
  Reply reply;
  reply.Bool("ok", true)
      .Bool("hit", found)
      .Raw("at", Floats(hit, 3))
      .Raw("normal", Floats(normal, 3))
      .Str("entity_a", kinhook::HexAddress(entity[0]))
      .Str("entity_b", kinhook::HexAddress(entity[1]));
  // The water's surface over where the line ended (the game's lines go through it).
  if (wet) reply.Raw("water", Number(surface));
  return reply.Done();
}

// around <x> <y> <z> [all]: what stands around feet there that a scene can be played against (core/surroundings.h), as
// the editor's arrows show it, with how many scenes fit each and the first few of them (all of them with `all`).
std::string AroundCommand(const Tokens& t) {
  const std::string usage = "usage: around <x> <y> <z> [all]: the walls, cars, railings, tables, ledges and curbs around feet there";
  if (t.size() != 4 && !(t.size() == 5 && t[4] == "all")) return protocol::Error(usage);
  const size_t shown = t.size() == 5 ? 1000 : 6;
  float feet[3] = {};
  if (!ParseFloats(t, 1, feet, 3)) return protocol::Error(usage);
  std::vector<Surround> found;
  std::string error;
  if (!around::ScanNow(feet, &found, &error)) return protocol::Error(error);
  std::vector<std::string> paths;
  for (const Scene& scene : scenes::All()) {
    if (scene.group != "Animals") paths.push_back(scene.path);
  }
  std::string list = "[";
  for (const Surround& s : found) {
    const std::vector<std::string> fitting = ScenesFor(s, paths);
    std::string first = "[";
    for (size_t i = 0; i < fitting.size() && i < shown; ++i) first += (i ? ",\"" : "\"") + protocol::Escape(fitting[i]) + "\"";
    first += "]";
    if (list.size() > 1) list += ",";
    list += "{\"kind\":\"" + std::string(SurroundName(s.kind)) + "\",\"distance\":" + Number(s.distance) +
            ",\"bearing\":" + Number(s.bearing) + ",\"top\":" + Number(s.top) + ",\"facing\":" + Number(s.facing) +
            ",\"width\":" + Number(s.width) + ",\"at\":" + Floats(s.point, 3) + ",\"scenes\":" +
            std::to_string(fitting.size()) + ",\"first\":" + first + "}";
  }
  list += "]";
  Reply reply;
  reply.Bool("ok", true).Raw("found", list);
  return reply.Done();
}

// limbs [<actor>]: the limbs of the film's actor, or of all of the shot's, that go through something at the playhead
// (core/seat_fit.h): which, into what, how many centimetres it has to go to be out, and where. A limb that only touches or
// rests on a thing is none. `no_collision` names a prop under it that nothing can be found of. `film fit` puts one right.
std::string LimbsCommand(const Tokens& t) {
  const std::string usage = "usage: limbs [<actor>]: the limbs that go through something, with their depth in centimetres";
  uint64_t only = 0;
  if (t.size() > 2 || (t.size() == 2 && !protocol::ParseU64(t[1], &only))) return protocol::Error(usage);
  const std::vector<int> actors = t.size() == 2 ? std::vector<int>{static_cast<int>(only)} : director::ActorsInShot();
  std::string list = "[";
  for (int actor : actors) {
    std::vector<director::LimbSeen> limbs;
    std::string unseen, error;
    const bool looked = director::LimbsBy(actor, &limbs, &unseen, &error);
    if (!looked && t.size() == 2) return protocol::Error(error);
    std::string through = "[";
    for (const director::LimbSeen& one : limbs) {
      if (through.size() > 1) through += ",";
      through += Reply().Str("limb", one.limb).Str("into", one.into).Raw("cm", Number(std::round(one.depth * 1000.0f) / 10.0f)).Raw("at", Floats(one.at, 3)).Done();
    }
    if (list.size() > 1) list += ",";
    Reply who;
    who.U64("actor", static_cast<uint64_t>(actor)).Bool("looked", looked);
    if (!looked) who.Str("why", error);
    if (!unseen.empty()) who.Str("no_collision", unseen);
    list += who.Raw("through", through + "]").Done();
  }
  return Reply().Bool("ok", true).Raw("actors", list + "]").Done();
}

// Two metres in front of the camera, on the floor under that spot, facing the camera: where `film actor` and `cactor`
// put a new actor they were given no place for.
bool PlaceInFront(float place[3], float* degrees, std::string* error) {
  const fly::State camera = fly::Get();
  if (!camera.flying) {
    *error = "not flying: say where (x y z), or turn the free camera on";
    return false;
  }
  place[0] = camera.position[0] - std::sin(camera.yaw) * 2.0f;
  place[1] = camera.position[1];
  place[2] = camera.position[2] - std::cos(camera.yaw) * 2.0f;
  bool found = false;
  float floor[3] = {};
  const float from[3] = {place[0], place[1] + 0.5f, place[2]};
  const float to[3] = {place[0], place[1] - 30.0f, place[2]};
  if (!script_tick::Run([&] { found = game::Probe(from, to, floor, game::Player(), game::kProbeStanding); }, kTickWaitMs, error)) {
    return false;
  }
  if (!found) {
    *error = "no floor under the spot two metres in front of the camera: say where (x y z)";
    return false;
  }
  place[1] = floor[1];
  *degrees = (camera.yaw + 3.14159265f) * 180.0f / 3.14159265f;
  return true;
}

// `film list`: the saved scenes, the one saved last first, each by the name the other commands take, and the projects.
std::string SavedScenesReply(const std::string& project) {
  std::string open, scenes = "[", projects = "[";
  const FilmList list = director::SavedScenes(&open);
  for (const std::string& name : list.projects) projects += (projects.size() > 1 ? ",\"" : "\"") + protocol::Escape(name) + "\"";
  if (project != kAllProjects && std::none_of(list.projects.begin(), list.projects.end(), [&](const std::string& name) { return SameName(name, project); })) {
    return protocol::Error("there is no project " + project);
  }
  for (const SavedFilm& film : list.films) {
    if (project != kAllProjects && !SameName(film.project, project)) continue;
    if (scenes.size() > 1) scenes += ",";
    scenes += Reply()
                  .Str("name", SceneName(film.project, film.name))
                  .Str("project", film.project)
                  .U64("saved", static_cast<uint64_t>(std::max<int64_t>(0, film.modified)))
                  .Bool("open", SamePath(film.path, open))
                  .Str("path", film.path)
                  .Done();
  }
  return Reply().Bool("ok", true).Raw("projects", projects + "]").Raw("scenes", scenes + "]").Done();
}

bool OnOrOff(const std::string& word) { return word == "on" || word == "off"; }

// film rest [on|off] | film rest puts on|off: `on` has the hook go in at once; `off` leaves it there, and the frames are counted all
// the same. `puts on`: in a video too one frame has the physics after each tick in which something was put.
std::string RestCommand(const Tokens& t) {
  const bool on = t.back() == "on";
  if (t.size() == 4) physics_rest::PutsInAVideo(on);
  if (t.size() == 3) {
    physics_rest::Allow(on);
    std::string why;
    bool ready = !on;
    if (on && !script_tick::Run([&] { ready = physics_rest::Ready(); }, 1500, &why)) ready = false;
    if (!ready) {
      if (why.empty()) why = physics_rest::Health().why;
      physics_rest::Allow(false);
      return protocol::Error(why.empty() ? "the game's timers were not read yet" : why);
    }
  }
  const physics_rest::State now = physics_rest::Get();
  return Reply()
      .Bool("ok", true)
      .Bool("on", now.on)
      .Bool("hooked", now.in)
      .Bool("faulted", now.faulted)
      .Bool("rests_now", now.rests)
      .Bool("puts_in_a_video", now.puts)
      .U64("solver", now.counts.solver)
      .U64("steps", now.counts.steps)
      .U64("after_a_put", now.counts.once)
      .U64("on_purpose", now.counts.on_purpose)
      .U64("without_a_script", now.counts.repeated)
      .U64("against_the_word", now.counts.against)
      .U64("rested", now.counts.rested)
      .U64("most_waited", now.waits)
      .Bool("switch_stuck", now.stuck)
      .Done();
}

// film [state] | key | unkey [frame] | play | cine | pause | stop | seek <frame> | speed <x> |
// look on|off | length <frames> | clear | actor <model> [x y z [degrees]] | move <item> x y z [degrees] |
// remove <item> | scene <item> <words...>|off | scenes: the film, as the editor and the director's
// keys work it. Places in the director's space; a new actor without a place stands two metres in front
// of the camera, on the floor there. `scene` has an actor play one of the game's scenes now (its
// scenario, its path or words of its name), `scenes` says what each was told and how the game took it.
// `act` has two actors do something with each other (core/duo_acts.h), the first with its first part.
// `walk <item> <start> walk|run [pace <share>] [curve <0..1>] [key <frames in> walk|run] <x> <y> <z> [...]`
// gives an actor a walk from that frame through the points, as the walk tool draws one, with the gait
// keyed along it; `walk <item> off` takes its walks away.
// `fit <actor>` brings an actor onto what it sits or leans on (core/seat_fit.h), the knees past the edge and the legs clear,
// as one undo step; `fit <actor> right shin` brings one limb alone out of what it goes through. It answers once it is done.
// `light add [<x> <y> <z>]` gives the film a light of its own (core/own_light.h), in front of the camera
// without a place, a point light or one of the photo mode's six; `light <item> ...` keys it on or off at the playhead, moves
// it, and says what it is like, also by the names of the Light page's rows.
// `light state` (the command of that name) lists the film's lights with their items.
// `explode <vehicle> <frame>` gives a vehicle an Explode cue there (core/vehicle_cue.h), `unexplode` takes it away.
// `rest on|off` lets the game's physics rest while the film's world stands, or not (plugin/physics_rest.h): for measuring, and `rest` alone
// says how its frames were told and what the physics did.
// `list [<project>]` has the projects and the saved films, `project <name> <project>|none` moves one, `open <name>` opens one and
// `copy <name>` saves a copy of the open one: a film in a project is called "Military/Night watch" (core/film_projects.h FindFilm).
std::string FilmCommand(const Tokens& t) {
  const std::string usage =
      "usage: film [state] | key | unkey [frame] | play | cine | pause | stop | seek <frame> | freeze on|off | steps on|off | aims fight|hold | stand <s> | rest [on|off] | rest puts on|off | reveal <s> | idle run|stand | speed <x> | look on|off | "
      "length <frames> | clear | copy <new name> | open <name> | list [<project>] | project <name> <project>|none | bokeh [<radius> <highlights> <blades>] | actor <model> [x y z [degrees]] | move <item> <x> <y> <z> [degrees] | remove <item> | aim <actor> <item>|off | hide <item> on|off | "
      "pose <actor> joints|key|unkey|mirror|off [<joint>] | pose <actor> [drag] <joint> <x> <y> <z> [<x> <y> <z>] | fit <actor> [<limb>] | "
      "scene <item> <words...>|off | scene <item> clip <start> <frames> <words...> | scene <item> unclip <start> | scenes | act <item> <item> <fight|attack|chase|threaten|finish|knock-out> | "
      "act <item> off | gun <actor> held|aim|shot|dies|lives|off ... | walk <item> <start> walk|run [pace <share>] [curve <0..1>] [key <frames in> walk|run] <x> <y> <z> [...] | "
      "walk <item> off | car <model> <x> <y> <z> [degrees] | drive <item> <start> [speed <m/s>] [curve <0..1>] "
      "[rolling none|start|end|both] <x> <y> <z> [...] | "
      "drive <item> off | explode|unexplode <vehicle> <frame> | switch <vehicle> lights off|on|full | door <which> open|shut|recorded | cabin|siren on|off | roof down|up ... | seat <actor> <vehicle> [seat [from <frame>] [until <frame>]] | seat <actor> again <vehicle> <seat> from <frame> [until <frame>] | seat <actor> off | perch <actor> <vehicle> <spot> | perch <actor> off | under <actor> <performance>|off | over <actor> <clip start> on|off | light add [<x> <y> <z>] [stage|reflector|flash|ring|softbox|bulb] | "
      "light <item> on|off|remove | light <item> move <x> <y> <z> | light <item> colour <name or RRGGBB> | "
      "light <item> bright <0..100> | light <item> reach <metres> | light <item> key bright|reach|colour <frame> [<value>] | "
      "light <item> follow none|<actor or vehicle> [turn|still] | light <item> shape point|spot|softbox | light <item> aim <actor or vehicle>|0 | "
      "light <item> aim <turn> <tilt> | light <item> cone <degrees> | light <item> edge <0..100> | light <item> size <width> <height> | "
      "light <item> shadows on|off | light <item> preset stage|reflector|flash|ring|softbox|bulb | light <item> intensity|range|saturation <0..100> | "
      "light <item> hue <0..360> | light <item> inner|outer|rotate <degrees> | light <item> size <metres> | light <item> snap|default";
  if (t.size() == 1 || (t.size() == 2 && t[1] == "state")) return FilmReply();
  if ((t.size() == 2 || t.size() == 3) && t[1] == "list") return SavedScenesReply(t.size() == 3 ? t[2] : std::string(kAllProjects));
  if (t.size() == 4 && t[1] == "project") {
    std::string said;
    if (!director::MoveScene(t[2], t[3] == "none" ? std::string() : t[3], &said)) return protocol::Error(said);
    return Reply().Bool("ok", true).Str("said", said).Done();
  }
  if (t.size() == 3 && (t[1] == "copy" || t[1] == "open")) {
    std::string path, why;
    if (t[1] == "open") {
      if (!director::OpenScene(t[2], &why)) return protocol::Error(why);
      return FilmReply();
    }
    if (!director::SaveSceneCopy(t[2], &path, &why)) return protocol::Error(why);
    return Reply().Bool("ok", true).Str("path", path).Done();
  }
  if (t.size() >= 2 && t[1] == "bokeh") {
    if (t.size() != 2) {
      float v[3] = {};
      std::string why;
      if (t.size() != 5 || !ParseFloats(t, 2, v, 3)) return protocol::Error("film bokeh [radius highlights blades]");
      if (!director::SetBokeh(v[0], v[1], v[2], &why)) return protocol::Error(why);
    }
    return Reply().Bool("ok", true).Bool("depth_active", overlay::DepthLensReady()).Done();
  }
  if (t.size() == 2 && t[1] == "scenes") {
    std::string list = "[";
    for (const director::SceneNow& now : director::SceneStates()) {
      if (list.size() > 1) list += ",";
      char hash[16];
      std::snprintf(hash, sizeof(hash), "0x%08X", now.scene);
      list += Reply()
                  .U64("actor", static_cast<uint64_t>(now.item))
                  .Str("scene", hash)
                  .Str("name", now.name)
                  .Str("way", now.way)
                  .Bool("plays", now.plays)
                  .Bool("refused", now.refused)
                  .Str("act", now.act)
                  .U64("act_with", static_cast<uint64_t>(now.act_with))
                  .Bool("act_told", now.act_told)
                  .Raw("held", std::to_string(now.held))
                  .Raw("tells", std::to_string(now.tells))
                  .Raw("since_tell_ms", Number(now.since_tell_ms))
                  .Done();
    }
    return Reply().Bool("ok", true).Raw("scenes", list + "]").Done();
  }
  std::string error;
  const std::string& verb = t[1];
  uint64_t number = 0;
  float value = 0;
  if (verb == "key" && t.size() == 2) {
    if (!director::KeyHere(&error)) return protocol::Error(error);
  } else if (verb == "rig" && (t.size() == 3 || t.size() == 4)) {
    uint64_t subject = 0;
    if (t.size() == 4 && !protocol::ParseU64(t[3], &subject)) return protocol::Error(usage);
    if (!director::SetRig(t[2], static_cast<int>(subject), &error)) return protocol::Error(error);
  } else if (verb == "unkey" && t.size() == 2) {
    if (!director::UnkeyLast(&error)) return protocol::Error(error);
  } else if (verb == "unkey" && t.size() == 3 && protocol::ParseU64(t[2], &number)) {
    if (!director::Unkey(static_cast<int>(number), &error)) return protocol::Error(error);
  } else if (verb == "play" && t.size() == 2) {
    if (!director::Play(&error)) return protocol::Error(error);
  } else if (verb == "cine" && t.size() == 2) {
    if (!director::PlayCinematic(&error)) return protocol::Error(error);
  } else if (verb == "pause" && t.size() == 2) {
    director::Pause();
  } else if (verb == "stop" && t.size() == 2) {
    if (!director::Stop()) return protocol::Error("a still or a video is being made: it is of the film as it was");
  } else if (verb == "seek" && t.size() == 3 && protocol::ParseU64(t[2], &number)) {
    if (!director::SetPlayhead(static_cast<int>(number), &error)) return protocol::Error(error);
  } else if (verb == "freeze" && t.size() == 3 && (t[2] == "on" || t[2] == "off")) {
    // film freeze on|off: the timeline's Freeze at the playhead (Document::Freeze)
    director::Freeze(t[2] == "on");
  } else if (verb == "blast" && t.size() == 2) {
    // film blast | film blast add <frame> <kind> <x> <y> <z> [size] | film blast remove <index>: the film's own explosions; 33 is lightning
    return Reply().Bool("ok", true).Raw("blasts", director::FilmsBlasts()).Done();
  } else if (verb == "blast" && t[2] == "add" && (t.size() == 8 || t.size() == 9)) {
    float at[3] = {}, size = 1;
    uint64_t kind = 0;
    if (!protocol::ParseU64(t[3], &number) || !protocol::ParseU64(t[4], &kind) || !ParseNumber(t[5], &at[0]) || !ParseNumber(t[6], &at[1]) ||
        !ParseNumber(t[7], &at[2]) || (t.size() == 9 && !ParseNumber(t[8], &size))) {
      return protocol::Error("film blast add <frame> <kind> <x> <y> <z> [size]");
    }
    if (!director::PlaceAFilmsBlast(static_cast<int>(number), static_cast<int>(kind), at, size, &error)) return protocol::Error(error);
  } else if (verb == "blast" && t[2] == "remove" && t.size() == 4 && protocol::ParseU64(t[3], &number)) {
    if (!director::RemoveAFilmsBlast(static_cast<int>(number), &error)) return protocol::Error(error);
  } else if (verb == "effect" && t.size() == 2) {
    // film effect | film effect add <frame> <preset> <x> <y> <z> [scale] [duration] [attach_item] | film effect remove <id>
    return Reply().Bool("ok", true).Raw("effects", director::FilmsEffects()).Done();
  } else if (verb == "effect" && t[2] == "add" && t.size() >= 8 && t.size() <= 11) {
    float at[3] = {}, scale = -1.0f;
    uint64_t dur = 0, attach = 0;
    int duration = -1, attach_item = 0;
    if (!protocol::ParseU64(t[3], &number) || !ParseNumber(t[5], &at[0]) || !ParseNumber(t[6], &at[1]) ||
        !ParseNumber(t[7], &at[2]) || (t.size() >= 9 && !ParseNumber(t[8], &scale)) ||
        (t.size() >= 10 && !protocol::ParseU64(t[9], &dur)) || (t.size() >= 11 && !protocol::ParseU64(t[10], &attach))) {
      return protocol::Error("film effect add <frame> <preset> <x> <y> <z> [scale] [duration] [attach_item]");
    }
    if (t.size() >= 10) duration = static_cast<int>(dur);
    if (t.size() >= 11) attach_item = static_cast<int>(attach);
    if (!director::PlaceAFilmsEffect(static_cast<int>(number), t[4], at, scale, duration, attach_item, &error)) return protocol::Error(error);
  } else if (verb == "effect" && t[2] == "remove" && t.size() == 4 && protocol::ParseU64(t[3], &number)) {
    if (!director::RemoveAFilmsEffect(static_cast<int>(number), &error)) return protocol::Error(error);
  } else if (verb == "lead" && t.size() == 3 && (t[2] == "on" || t[2] == "off")) {
    director::LeadTheCamera(t[2] == "on");
  } else if (verb == "watched" && t.size() == 3) {   // the next so many ticks to the log: the camera, a vehicle and somebody, as they were drawn
    director::WatchFrames(std::atoi(t[2].c_str()));
  } else if (verb == "steps" && t.size() == 3 && (t[2] == "on" || t[2] == "off")) {
    // film steps on|off: a playing film's frames told their length, or left to the game as before 2026-12-22 (TellTheFrames)
    director::TellTheFrames(t[2] == "on");
  } else if (verb == "stand" && t.size() == 3 && ParseNumber(t[2], &value)) {
    // film stand <seconds>: the least the world moves in a frame while it stands (director::SetStillStep)
    if (!director::SetStillStep(static_cast<float>(value))) return protocol::Error("seconds from 0.0000001 to 0.001, or 0 for the usual");
  } else if (verb == "rest" && (t.size() == 2 || (t.size() == 3 && OnOrOff(t[2])) || (t.size() == 4 && t[2] == "puts" && OnOrOff(t[3])))) {
    return RestCommand(t);
  } else if (verb == "reveal" && t.size() == 3 && ParseNumber(t[2], &value)) {
    // film reveal <seconds>: the world's time run when something is made while it stands (director::SetRevealSeconds)
    if (!director::SetRevealSeconds(static_cast<float>(value))) return protocol::Error("seconds from 0 to 5");
  } else if (verb == "idle" && t.size() == 3 && (t[2] == "run" || t[2] == "stand")) {
    // film idle run|stand: the world runs, or stands, while the film does not play (core/world_time.h)
    director::SetIdleWorldRuns(t[2] == "run");
  } else if (verb == "stands" && t.size() == 3 && (t[2] == "on" || t[2] == "off")) {
    // film stands on|off: who only stands does so by the film's time (core/standing.h), or as the game has it
    director::SetStandsByTheFilm(t[2] == "on");
  } else if (verb == "speed" && t.size() == 3 && ParseNumber(t[2], &value)) {
    if (!director::SetSpeed(value, &error)) return protocol::Error(error);
  } else if (verb == "look" && t.size() == 3 && (t[2] == "on" || t[2] == "off")) {
    director::SetLookingThrough(t[2] == "on");
  } else if (verb == "length" && t.size() == 3 && protocol::ParseU64(t[2], &number)) {
    if (!director::SetLength(static_cast<int>(number), &error)) return protocol::Error(error);
  } else if (verb == "clear" && t.size() == 2) {
    director::Clear();
  } else if (verb == "switch" && t.size() >= 5 && protocol::ParseU64(t[2], &number)) {
    // film switch <vehicle item> lights off|on|full | door <which> open|shut|recorded | cabin on|off | siren on|off | roof down|up ...
    const std::vector<std::string> words(t.begin() + 3, t.end());
    if (!director::SwitchVehicle(static_cast<int>(number), words, &error)) return protocol::Error(error);
  } else if (verb == "refresh" && t.size() == 3 && protocol::ParseU64(t[2], &number)) {
    // film refresh <vehicle item>: a new one in its place, or asked for again when the game did not make it.
    if (!director::RefreshVehicle(static_cast<int>(number), &error)) return protocol::Error(error);
  } else if (verb == "shop" && t.size() == 3 && protocol::ParseU64(t[2], &number)) {
    // film shop <vehicle item>: what the game's mod shop offers it (Customise), slot by slot, and what it has.
    std::vector<VehiclePart> look;
    const VehicleShopPtr shop = director::ShopFor(static_cast<int>(number), &look);
    if (!shop) return protocol::Error("no such vehicle in the film");
    std::string slots = "[";
    for (const ShopSlot& slot : shop->slots) {
      const LookSlot* one = FindLookSlot(slot.slot);
      char text[64];
      std::snprintf(text, sizeof(text), "%08X", slot.slot);
      size_t colours = 0;
      for (const ShopPart& part : slot.parts) colours += part.colour ? 1 : 0;
      std::string first;
      for (size_t i = 0; i < slot.parts.size() && i < 4; ++i) {
        first += (i ? "," : "") + std::string("\"") + protocol::Escape(PartLabel(slot.parts[i], slot.slot, i)) + "\"";
      }
      slots += (slots.size() > 1 ? "," : "") + std::string("{\"slot\":\"") + text + "\",\"name\":\"" +
               protocol::Escape(one ? one->name : "") + "\",\"offered\":" + std::to_string(slot.parts.size()) +
               ",\"colours\":" + std::to_string(colours) + ",\"has\":\"" + protocol::Escape(PartLabelIn(&slot, PartIn(look, slot.slot))) +
               "\",\"first\":[" + first + "]}";
    }
    slots += "]";
    return Reply().Bool("ok", true).Bool("ready", shop->ready).Str("note", shop->note).U64("parts", look.size())
        .Raw("slots", slots).Done();
  } else if (verb == "shop" && t.size() == 4 && protocol::ParseU64(t[2], &number)) {
    // film shop <vehicle item> <slot hex>: every part the game's mod shop offers it in that slot, for film part.
    std::vector<VehiclePart> look;
    const VehicleShopPtr shop = director::ShopFor(static_cast<int>(number), &look);
    if (!shop) return protocol::Error("no such vehicle in the film");
    const uint32_t asked = static_cast<uint32_t>(std::strtoul(t[3].c_str(), nullptr, 16));
    const ShopSlot* slot = shop->Find(asked);
    if (!slot) return protocol::Error(shop->ready ? "the game offers it nothing in that slot" : "still reading what the game offers it");
    std::string parts = "[";
    for (size_t i = 0; i < slot->parts.size(); ++i) {
      char text[16];
      std::snprintf(text, sizeof(text), "%08X", slot->parts[i].item);
      parts += (i ? "," : "") + std::string("{\"part\":\"") + text + "\",\"name\":\"" +
               protocol::Escape(PartLabel(slot->parts[i], asked, i)) + "\"}";
    }
    return Reply().Bool("ok", true).Raw("parts", parts + "]").Done();
  } else if (verb == "part" && (t.size() == 5 || t.size() == 8) && protocol::ParseU64(t[2], &number)) {
    // film part <vehicle item> <slot hex> <part hex>|none|colour <r> <g> <b>: one part of its look (Customise); a colour
    // is the game's paint nearest it.
    const auto hex = [](const std::string& text, uint32_t* out) {
      char* end = nullptr;
      const unsigned long value = std::strtoul(text.c_str(), &end, 16);
      *out = static_cast<uint32_t>(value);
      return end && *end == '\0' && !text.empty();
    };
    uint32_t slot = 0, part = 0;
    if (!hex(t[3], &slot)) return protocol::Error("usage: film part <vehicle item> <slot hex> <part hex>|none|colour r g b");
    if (t[4] == "colour" && t.size() == 8) {
      std::vector<VehiclePart> look;
      const VehicleShopPtr shop = director::ShopFor(static_cast<int>(number), &look);
      const ShopSlot* offered = shop && shop->ready ? shop->Find(slot) : nullptr;
      uint64_t rgb[3] = {};
      for (int i = 0; i < 3; ++i) {
        if (!protocol::ParseU64(t[5 + i], &rgb[i]) || rgb[i] > 255) return protocol::Error("a colour is three numbers 0..255");
      }
      const ShopPart* nearest = offered ? NearestColour(offered->parts, static_cast<uint8_t>(rgb[0]), static_cast<uint8_t>(rgb[1]),
                                                     static_cast<uint8_t>(rgb[2]))
                                     : nullptr;
      if (!nearest) return protocol::Error("the game offers no paint in that slot (film shop <item> first)");
      part = nearest->item;
    } else if (t[4] != "none" && (t.size() != 5 || !hex(t[4], &part))) {
      return protocol::Error("usage: film part <vehicle item> <slot hex> <part hex>|none|colour r g b");
    }
    if (!director::CustomiseVehicle(static_cast<int>(number), slot, part, &error)) return protocol::Error(error);
  } else if ((verb == "explode" || verb == "unexplode") && t.size() == 4 && protocol::ParseU64(t[2], &number)) {
    // film explode <vehicle item> <frame>: an Explode cue there; film unexplode takes it away.
    uint64_t frame = 0;
    if (!protocol::ParseU64(t[3], &frame)) return protocol::Error("usage: film explode|unexplode <vehicle item> <frame>");
    const int item = static_cast<int>(number);
    const bool ok = verb == "explode" ? director::AddVehicleCue(item, static_cast<int>(frame), &error)
                                      : director::RemoveVehicleCue(item, static_cast<int>(frame), &error);
    if (!ok) return protocol::Error(error);
  } else if (verb == "actor" && (t.size() == 3 || t.size() == 6 || t.size() == 7)) {
    float place[3] = {};
    float degrees = 0;
    if (t.size() >= 6) {
      if (!ParseFloats(t, 3, place, 3) || (t.size() == 7 && !ParseNumber(t[6], &degrees))) return protocol::Error(usage);
    } else if (!PlaceInFront(place, &degrees, &error)) {
      return protocol::Error(error);
    }
    const int item = director::AddActor(t[2], place, degrees, &error);
    if (item == 0) return protocol::Error(error);
  } else if (verb == "move" && (t.size() == 6 || t.size() == 7) && protocol::ParseU64(t[2], &number)) {
    float place[3] = {};
    float degrees = 0;
    if (!ParseFloats(t, 3, place, 3) || (t.size() == 7 && !ParseNumber(t[6], &degrees))) return protocol::Error(usage);
    if (!director::MoveActor(static_cast<int>(number), place, t.size() == 7 ? &degrees : nullptr, &error)) {
      return protocol::Error(error);
    }
  } else if (verb == "remove" && t.size() == 3 && protocol::ParseU64(t[2], &number)) {
    std::string not_a_vehicle;
    if (!director::RemoveVehicle(static_cast<int>(number), &not_a_vehicle) &&
        !director::RemoveActor(static_cast<int>(number), &error)) {
      return protocol::Error("the film has no actor and no vehicle " + t[2]);
    }
  } else if (verb == "car" && (t.size() == 6 || t.size() == 7)) {
    // film car <model> <x> <y> <z> [degrees]
    float place[3], degrees = 0;
    if (!ParseFloats(t, 3, place, 3) || (t.size() == 7 && !ParseNumber(t[6], &degrees))) return protocol::Error(usage);
    if (director::AddVehicle(t[2], place, degrees, &error) == 0) return protocol::Error(error);
  } else if (verb == "hold" && t.size() == 5 && (t[3] == "right" || t[3] == "left") && protocol::ParseU64(t[2], &number)) {
    // film hold <actor> right|left <prop|none> (core/hand_props.h)
    if (!director::HoldBy(static_cast<int>(number), t[3] == "left", t[4] == "none" ? std::string() : t[4], &error)) {
      return protocol::Error(error);
    }
  } else if (verb == "cash" && t.size() == 4 && protocol::ParseU64(t[2], &number)) {
    // film cash <actor> <count>: bills and stacks on the floor around it
    uint64_t count = 0;
    if (!protocol::ParseU64(t[3], &count) || !director::CashBy(static_cast<int>(number), static_cast<int>(count), &error)) {
      return protocol::Error(error.empty() ? usage : error);
    }
  } else if (verb == "perch" && t.size() == 4 && t[3] == "off" && protocol::ParseU64(t[2], &number)) {
    if (!director::PerchActorBy(static_cast<int>(number), 0, std::string(), &error)) return protocol::Error(error);
  } else if (verb == "perch" && t.size() == 5 && protocol::ParseU64(t[2], &number)) {
    // film perch <actor> <vehicle> <spot>: on the vehicle's hood, roof... (core/car_perch.h)
    uint64_t vehicle = 0;
    if (!protocol::ParseU64(t[3], &vehicle)) return protocol::Error(usage);
    if (!director::PerchActorBy(static_cast<int>(number), static_cast<int>(vehicle), t[4], &error)) return protocol::Error(error);
  } else if (verb == "under" && t.size() >= 4 && protocol::ParseU64(t[2], &number)) {
    // film under <actor> <performance's path>|off: done for the whole film, under its clips (core/underneath.h)
    std::string path;
    for (size_t i = 3; i < t.size(); ++i) path += (i > 3 ? " " : "") + t[i];
    if (!director::UnderBy(static_cast<int>(number), path == "off" ? std::string() : path, &error)) return protocol::Error(error);
  } else if (verb == "over" && t.size() == 5 && (t[4] == "on" || t[4] == "off") && protocol::ParseU64(t[2], &number)) {
    // film over <actor> <clip start> on|off: that clip on the upper body alone, or on the whole body
    uint64_t start = 0;
    if (!protocol::ParseU64(t[3], &start)) return protocol::Error(usage);
    if (!director::ClipOverBy(static_cast<int>(number), static_cast<int>(start), t[4] == "on", &error)) return protocol::Error(error);
  } else if (verb == "seat" && t.size() == 4 && t[3] == "off" && protocol::ParseU64(t[2], &number)) {
    if (!director::SeatActorBy(static_cast<int>(number), 0, 0, 0, -1, &error)) return protocol::Error(error);
  } else if (verb == "seat" && (t.size() == 8 || t.size() == 10) && t[3] == "again" && t[6] == "from" && protocol::ParseU64(t[2], &number)) {
    // film seat <actor> again <vehicle> <seat> from <frame> [until <frame>]: one more ride after its last
    uint64_t vehicle = 0, seat = 0, from = 0, until = 0;
    if (!protocol::ParseU64(t[4], &vehicle) || !protocol::ParseU64(t[5], &seat) || !protocol::ParseU64(t[7], &from) ||
        (t.size() == 10 && (t[8] != "until" || !protocol::ParseU64(t[9], &until)))) {
      return protocol::Error(usage);
    }
    if (!director::RideAgainBy(static_cast<int>(number), static_cast<int>(vehicle), static_cast<int>(seat), static_cast<int>(from),
                               t.size() == 10 ? static_cast<int>(until) : -1, &error)) {
      return protocol::Error(error);
    }
  } else if (verb == "seat" && (t.size() == 4 || t.size() == 5 || t.size() == 7 || t.size() == 9) && protocol::ParseU64(t[2], &number)) {
    // film seat <actor> <vehicle> [seat [from <frame>] [until <frame>]]: no until, it rides to the end
    uint64_t vehicle = 0, seat = 0, from = 0, until = 0;
    bool has_until = false;
    if (!protocol::ParseU64(t[3], &vehicle) || (t.size() >= 5 && !protocol::ParseU64(t[4], &seat))) return protocol::Error(usage);
    for (size_t at = 5; at + 1 < t.size(); at += 2) {
      if (t[at] == "from" && protocol::ParseU64(t[at + 1], &from)) continue;
      if (t[at] == "until" && protocol::ParseU64(t[at + 1], &until)) {
        has_until = true;
        continue;
      }
      return protocol::Error(usage);
    }
    if (!director::SeatActorBy(static_cast<int>(number), static_cast<int>(vehicle), static_cast<int>(seat), static_cast<int>(from),
                               has_until ? static_cast<int>(until) : -1, &error)) {
      return protocol::Error(error);
    }
  } else if (verb == "drive" && t.size() == 4 && t[3] == "off" && protocol::ParseU64(t[2], &number)) {
    if (!director::ClearDrives(static_cast<int>(number), &error)) return protocol::Error(error);
  } else if (verb == "drive" && t.size() >= 7 && protocol::ParseU64(t[2], &number)) {
    // film drive <item> <start> [speed <m/s>] [curve <0..1>] [rolling none|start|end|both] <x> <y> <z> [...]
    uint64_t start = 0;
    if (!protocol::ParseU64(t[3], &start)) return protocol::Error(usage);
    Drive drive = NewDrive(DriveTimingOf(std::string()));
    drive.start = static_cast<int>(start);
    int rolling = -1;   // the vehicle kind's own
    size_t at = 4;
    while (at + 1 < t.size() && (t[at] == "speed" || t[at] == "curve" || t[at] == "rolling")) {
      if (t[at] == "rolling") {
        const std::string& which = t[at + 1];
        rolling = which == "none" ? 0 : which == "start" ? 1 : which == "end" ? 2 : which == "both" ? 3 : -2;
        if (rolling == -2) return protocol::Error(usage);
      } else if (!ParseNumber(t[at + 1], t[at] == "speed" ? &drive.speed : &drive.curve)) {
        return protocol::Error(usage);
      }
      at += 2;
    }
    if (t.size() <= at || (t.size() - at) % 3 != 0) return protocol::Error(usage);
    for (; at + 2 < t.size(); at += 3) {
      float p[3];
      if (!ParseFloats(t, at, p, 3)) return protocol::Error(usage);
      drive.points.push_back({p[0], p[1], p[2]});
    }
    if (!director::AddDrive(static_cast<int>(number), drive, rolling, &error)) return protocol::Error(error);
  } else if (verb == "scene" && t.size() == 5 && t[3] == "unclip" && protocol::ParseU64(t[2], &number)) {
    uint64_t start = 0;
    if (!protocol::ParseU64(t[4], &start)) return protocol::Error(usage);
    if (!director::RemoveSceneClip(static_cast<int>(number), static_cast<int>(start), &error)) return protocol::Error(error);
  } else if (verb == "scene" && t.size() == 7 && t[3] == "ease" && protocol::ParseU64(t[2], &number)) {
    // film scene <item> ease <start> in|out on|off: the way in or out of a scene clip (core/scene_ease.h).
    uint64_t start = 0;
    if (!protocol::ParseU64(t[4], &start) || (t[5] != "in" && t[5] != "out") || (t[6] != "on" && t[6] != "off")) {
      return protocol::Error("usage: film scene <item> ease <start> in|out on|off");
    }
    if (!director::SetSceneEase(static_cast<int>(number), static_cast<int>(start), t[5] == "in", t[6] == "on", &error)) {
      return protocol::Error(error);
    }
  } else if (verb == "scene" && t.size() >= 7 && t[3] == "clip" && protocol::ParseU64(t[2], &number)) {
    // film scene <item> clip <start> <frames> <words...>
    uint64_t start = 0, frames = 0;
    if (!protocol::ParseU64(t[4], &start) || !protocol::ParseU64(t[5], &frames)) return protocol::Error(usage);
    std::string words;
    for (size_t i = 6; i < t.size(); ++i) words += (i > 6 ? " " : "") + t[i];
    if (!director::AddSceneClip(static_cast<int>(number), static_cast<int>(start), static_cast<int>(frames), words, &error)) {
      return protocol::Error(error);
    }
  } else if (verb == "scene" && t.size() >= 4 && protocol::ParseU64(t[2], &number)) {
    std::string words;
    for (size_t i = 3; i < t.size(); ++i) words += (i > 3 ? " " : "") + t[i];
    if (!director::PlayScene(static_cast<int>(number), words, &error)) return protocol::Error(error);
  } else if (verb == "light" && t.size() >= 3 && t.size() <= 7 && t[2] == "add") {
    float place[3] = {};
    LightPreset preset = LightPreset::None;
    const size_t placed = t.size() - (LightPresetFromWord(t.back(), &preset) ? 1 : 0);
    if ((placed != 3 && placed != 6) || (placed == 6 && !ParseFloats(t, 3, place, 3))) return protocol::Error(usage);
    if (director::AddLight(placed == 6 ? place : nullptr, preset, &error) == 0) return protocol::Error(error);
  } else if (verb == "light" && t.size() >= 4 && protocol::ParseU64(t[2], &number)) {
    if (!director::SetLight(static_cast<int>(number), t[3], std::vector<std::string>(t.begin() + 4, t.end()), &error)) {
      return protocol::Error(error);
    }
  } else if (verb == "walk" && t.size() == 4 && t[3] == "off" && protocol::ParseU64(t[2], &number)) {
    if (!director::ClearWalks(static_cast<int>(number), &error)) return protocol::Error(error);
  } else if (verb == "walk" && t.size() >= 8 && protocol::ParseU64(t[2], &number)) {
    // film walk <item> <start> walk|run [pace <share>] [curve <0..1>] <x> <y> <z> [...]
    Walk walk;
    uint64_t start = 0;
    if (!protocol::ParseU64(t[3], &start) || !GaitFromName(t[4], &walk.gait)) return protocol::Error(usage);
    walk.start = static_cast<int>(start);
    size_t at = 5;
    while (at + 1 < t.size() && (t[at] == "pace" || t[at] == "curve" || t[at] == "key")) {
      if (t[at] == "key") {
        // key <frames into the walk> walk|run: the gait from there on
        GaitKey key;
        uint64_t into = 0;
        if (at + 2 >= t.size() || !protocol::ParseU64(t[at + 1], &into) || !GaitFromName(t[at + 2], &key.gait)) return protocol::Error(usage);
        key.at = static_cast<int>(into);
        walk.gait_keys.push_back(key);
        at += 3;
        continue;
      }
      if (!ParseNumber(t[at + 1], t[at] == "pace" ? &walk.pace : &walk.curve)) return protocol::Error(usage);
      at += 2;
    }
    SettleGaitKeys(&walk.gait_keys);
    if (t.size() <= at || (t.size() - at) % 3 != 0) return protocol::Error(usage);
    for (; at + 2 < t.size(); at += 3) {
      float p[3];
      if (!ParseFloats(t, at, p, 3)) return protocol::Error(usage);
      walk.points.push_back({p[0], p[1], p[2]});
    }
    if (!director::AddWalk(static_cast<int>(number), walk, &error)) return protocol::Error(error);
  } else if (verb == "hide" && t.size() == 4 && protocol::ParseU64(t[2], &number) && (t[3] == "on" || t[3] == "off")) {
    // film hide <item> on|off
    if (!director::SetHidden(static_cast<int>(number), t[3] == "on", &error)) return protocol::Error(error);
  } else if (verb == "pose" && t.size() >= 4 && protocol::ParseU64(t[2], &number)) {
    // film pose <actor> joints | key | unkey | mirror | off [joint] | drag <joint> x y z | <joint> x y z [and the hips' move]
    const std::string& what = t[3];
    const bool dragged = what == "drag";
    const size_t first = dragged ? 5 : 4;
    float v[6] = {};
    if (what == "joints" && t.size() == 4) {
      PosedBody body;
      if (!director::JointsBy(static_cast<int>(number), &body, &error)) return protocol::Error(error);
      std::string list = "[";
      for (size_t i = 0; i < body.joints.size(); ++i) {
        const JointPlace& one = body.joints[i];
        const float turn[4] = {one.turn.x, one.turn.y, one.turn.z, one.turn.w};
        if (i) list += ",";
        list += Reply().Str("joint", PoseJoints()[i].key).Bool("there", one.there).Raw("at", Floats(one.at, 3)).Raw("turn", Floats(turn, 4)).Done();
      }
      return Reply().Bool("ok", true).Raw("joints", list + "]").Done();
    }
    if ((what == "key" || what == "unkey" || what == "mirror" || what == "off") && t.size() <= (what == "off" ? 5u : 4u)) {
      if (!director::PoseBy(static_cast<int>(number), what, t.size() == 5 ? t[4] : std::string(), nullptr, 0, &error)) return protocol::Error(error);
    } else {
      const size_t count = t.size() > first ? t.size() - first : 0;
      if ((count != 3 && (dragged || count != 6)) || !ParseFloats(t, first, v, static_cast<int>(count))) return protocol::Error(usage);
      if (!director::PoseBy(static_cast<int>(number), dragged ? "drag" : "turn", t[first - 1], v, static_cast<int>(count), &error)) return protocol::Error(error);
    }
  } else if (verb == "fit" && t.size() >= 3 && t.size() <= 5 && protocol::ParseU64(t[2], &number)) {
    // film fit <actor> [<limb>]: "right shin", as `limbs` names it
    std::string limb, said = "no answer yet";
    for (size_t i = 3; i < t.size(); ++i) limb += (limb.empty() ? "" : " ") + t[i];
    uint64_t fit = 0;
    bool good = false;
    if (!director::FitBy(static_cast<int>(number), limb, &fit, &error)) return protocol::Error(error);
    for (int waited = 0; waited < 20000 && !director::FitAnswer(fit, &said, &good); waited += 50) Sleep(50);
    return good ? Reply().Bool("ok", true).Str("said", said).Done() : protocol::Error(said);
  } else if (verb == "aim" && t.size() == 4 && protocol::ParseU64(t[2], &number)) {
    // film aim <actor> <target item>|off: what its weapon moves aim at (and whom it faces)
    uint64_t target = 0;
    if (t[3] != "off" && !protocol::ParseU64(t[3], &target)) return protocol::Error("film aim <actor> <target item>|off");
    if (!director::SetAimTarget(static_cast<int>(number), static_cast<int>(target), &error)) return protocol::Error(error);
  } else if (verb == "aims" && t.size() == 3 && (t[2] == "fight" || t[2] == "hold")) {
    // film aims fight|hold: how an aim of a recording the film is played into is done
    director::AimsFight(t[2] == "fight");
  } else if (verb == "gun" && t.size() >= 4 && protocol::ParseU64(t[2], &number)) {
    // film gun <actor> held <frame> <weapon> | aim <from> <until> <target> | shot <frame> <target> |
    // dies <frame> [<by>] | lives | off
    uint64_t a = 0, b = 0, c = 0;
    const std::string& what = t[3];
    bool ok = false;
    int frame = 0, until = 0, target = 0;
    uint32_t weapon = 0;
    if (what == "held" && t.size() == 6 && protocol::ParseU64(t[4], &a) && protocol::ParseU64(t[5], &b) && b <= 0xFFFFFFFFull) {
      frame = static_cast<int>(a);
      weapon = static_cast<uint32_t>(b);
      ok = true;
    } else if (what == "aim" && t.size() == 7 && protocol::ParseU64(t[4], &a) && protocol::ParseU64(t[5], &b) && protocol::ParseU64(t[6], &c)) {
      frame = static_cast<int>(a);
      until = static_cast<int>(b);
      target = static_cast<int>(c);
      ok = true;
    } else if (what == "shot" && t.size() == 6 && protocol::ParseU64(t[4], &a) && protocol::ParseU64(t[5], &c)) {
      frame = static_cast<int>(a);
      target = static_cast<int>(c);
      ok = true;
    } else if (what == "dies" && (t.size() == 5 || t.size() == 6) && protocol::ParseU64(t[4], &a) && (t.size() == 5 || protocol::ParseU64(t[5], &c))) {
      frame = static_cast<int>(a);
      target = static_cast<int>(c);
      ok = true;
    } else if ((what == "lives" || what == "off") && t.size() == 4) {
      ok = true;
    }
    if (!ok) return protocol::Error("usage: film gun <actor> held <frame> <weapon> | aim <from> <until> <target> | shot <frame> <target> | dies <frame> [<by>] | lives | off");
    if (!director::EditGun(static_cast<int>(number), what, frame, until, target, weapon, &error)) return protocol::Error(error);
  } else if (verb == "act" && t.size() == 4 && t[3] == "off" && protocol::ParseU64(t[2], &number)) {
    if (!director::StopAct(static_cast<int>(number), &error)) return protocol::Error(error);
  } else if (verb == "act" && t.size() == 5 && protocol::ParseU64(t[2], &number)) {
    uint64_t second = 0;
    if (!protocol::ParseU64(t[3], &second)) return protocol::Error(usage);
    if (!director::PlayAct(static_cast<int>(number), static_cast<int>(second), t[4], &error)) return protocol::Error(error);
  } else {
    return protocol::Error(usage);
  }
  return FilmReply();
}

// fly [state] | to <x> <y> <z> [yaw pitch roll] | speed <m/s> | fov <degrees> | mouse on|off |
// keys on|off | hold on|off: the flight. `mouse` and `keys` say whether the game's windows still
// get the mouse's and the keyboard's messages while flying. cuts on|off: whether the game is told where the
// view cuts, and to begin its light anew where the camera rests (core/cut_told.h).
std::string FlyCommand(const Tokens& t) {
  const std::string usage = "usage: fly [state] | to <x> <y> <z> [yaw pitch roll] | speed <m/s> | fov <degrees> | "
                            "mouse on|off | keys on|off | hold on|off | cuts on|off | raw | lag <frames> | shift <frames>|off | "
                            "sweep <deg/s> <s>";
  std::string error;
  float value = 0;
  if (t.size() == 1 || (t.size() == 2 && t[1] == "state")) {
  } else if (t[1] == "lag" && t.size() == 3 && ParseNumber(t[2], &value)) {
    // fly lag <frames>: the editor's marks are drawn with the pose given that many frames before the newest; -1 is the
    // one in the picture
    fly::SetSeenLag(static_cast<int>(value));
    return Reply().Bool("ok", true).Raw("lag", std::to_string(fly::SeenLag())).Done();
  } else if (t[1] == "shift" && (t.size() == 2 || (t.size() == 3 && (t[2] == "off" || ParseNumber(t[2], &value))))) {
    // fly shift [<frames>|off]: added to the frame taken for the one in the picture, in parts of one too, below 0 for an
    // older one: what a card holds back that the plugin cannot see (core/shown_frame.h kGeneratedShift)
    if (t.size() == 3) fly::SetSeenShift(t[2] == "off" ? fly::kNoShift : value);
    bool by_host = false;
    const int each = overlay::PicturesEach(&by_host);
    char text[160];
    std::snprintf(text, sizeof(text), "{\"in_picture\":%.3f,\"newest\":%llu,\"pictures_each\":%d,\"by_host\":%s,\"shift\":%.3f}",
                  overlay::MomentInPicture(), static_cast<unsigned long long>(game_clock::FrameOfTick()), each, by_host ? "true" : "false",
                  static_cast<double>(fly::SeenShift() == fly::kNoShift ? 0.0f : fly::SeenShift()));
    return Reply().Bool("ok", true).Raw("seen", text).Done();
  } else if (t[1] == "sweep" && t.size() == 4 && ParseNumber(t[2], &value)) {
    // fly sweep <degrees a second> <seconds>: the camera turns steadily (a test of the lag above)
    float seconds = 0;
    if (!ParseNumber(t[3], &seconds)) return protocol::Error(usage);
    fly::Sweep(value, seconds);
    return Reply().Bool("ok", true).Done();
  } else if (t[1] == "raw" && t.size() == 2) {
    const fly::RawState raw = fly::Raw();
    std::string devices = "[";
    for (size_t i = 0; i < raw.devices.size(); ++i) {
      const fly::RawState::Device& d = raw.devices[i];
      if (i) devices += ",";
      devices += Reply()
                     .U64("page", d.page)
                     .U64("usage", d.usage)
                     .Str("flags", kinhook::HexAddress(d.flags))
                     .Str("window", kinhook::HexAddress(d.window))
                     .U64("thread", d.thread)
                     .Str("class", d.window_class)
                     .Done();
    }
    devices += "]";
    return Reply()
        .Bool("ok", true)
        .U64("messages", raw.messages)
        .U64("unread", raw.unread)
        .U64("registered", raw.registered)
        .Raw("devices", devices)
        .Raw("flight", FlightJson())
        .Done();
  } else if (t[1] == "to" && (t.size() == 5 || t.size() == 8)) {
    float v[6] = {};
    if (!ParseFloats(t, 2, v, t.size() - 2)) return protocol::Error(usage);
    if (!fly::MoveTo(v, t.size() == 8 ? v + 3 : nullptr, &error)) return protocol::Error(error);
  } else if (t[1] == "speed" && t.size() == 3 && ParseNumber(t[2], &value)) {
    fly::SetSpeed(value);
  } else if (t[1] == "fov" && t.size() == 3 && ParseNumber(t[2], &value)) {
    if (!fly::SetFov(value)) return protocol::Error("not flying");
  } else if (t[1] == "mouse" && t.size() == 3 && (t[2] == "on" || t[2] == "off")) {
    fly::SetLegacy(t[2] == "on");
  } else if (t[1] == "keys" && t.size() == 3 && (t[2] == "on" || t[2] == "off")) {
    fly::SetKeyMessages(t[2] == "on");
  } else if (t[1] == "hold" && t.size() == 3 && (t[2] == "on" || t[2] == "off")) {
    fly::Hold(t[2] == "on");
  } else if (t[1] == "cuts" && t.size() == 3 && (t[2] == "on" || t[2] == "off")) {
    fly::TellCuts(t[2] == "on");
  } else {
    return protocol::Error(usage);
  }
  return Reply().Bool("ok", true).Raw("flight", FlightJson()).Done();
}

// input [state] | block on|off: what the game itself reads of the mouse and the keys, held back.
std::string InputCommand(const Tokens& t) {
  if (t.size() == 3 && t[1] == "block" && (t[2] == "on" || t[2] == "off")) {
    game_input::Block(t[2] == "on");
  } else if (t.size() > 2 || (t.size() == 2 && t[1] != "state")) {
    return protocol::Error("usage: input [state] | input block on|off");
  }
  const game_input::State s = game_input::Get();
  return Reply()
      .Bool("ok", true)
      .Bool("supported", s.supported)
      .Bool("installed", s.installed)
      .Bool("blocked", s.blocked)
      .Bool("locked", s.locked)
      .U64("key_reads", s.key_reads)
      .U64("key_reads_kept", s.key_reads_kept)
      .U64("cursor_reads", s.cursor_reads)
      .U64("cursor_reads_kept", s.cursor_reads_kept)
      .U64("clips", s.clips)
      .U64("clips_kept", s.clips_kept)
      .U64("moves", s.moves)
      .U64("moves_kept", s.moves_kept)
      .U64("registrations", s.registrations)
      .U64("registrations_kept", s.registrations_kept)
      .U64("front_reads", s.front_reads)
      .U64("front_reads_answered", s.front_reads_answered)
      .Str("problem", s.problem)
      .Done();
}

// pad [state] | pad hold <seconds> [lx=-1..1] [ly=..] [rx=..] [ry=..] [lt=0..1] [rt=..] [button...]: the controller that
// flies the camera, or one made up for a while: its sticks and triggers held so, and its buttons (a b x l3 r3 lb rb up
// down left right) down.
std::string PadCommand(const Tokens& t) {
  const std::string usage = "usage: pad [state] | pad hold <seconds> [lx= ly= rx= ry= lt= rt=] [a b x l3 r3 lb rb up down left right]";
  if (t.size() >= 3 && t[1] == "hold") {
    float seconds = 0;
    if (!ParseNumber(t[2], &seconds) || !(seconds >= 0 && seconds <= 60)) return protocol::Error(usage);
    PadState pad;
    const struct { const char* name; float* value; } sticks[] = {
        {"lx=", &pad.left_x}, {"ly=", &pad.left_y}, {"rx=", &pad.right_x},
        {"ry=", &pad.right_y}, {"lt=", &pad.left_trigger}, {"rt=", &pad.right_trigger}};
    const struct { const char* name; uint16_t button; } buttons[] = {
        {"a", kPadA}, {"b", kPadB}, {"x", kPadX}, {"l3", kPadLeftStick}, {"r3", kPadRightStick}, {"lb", kPadLeftBumper},
        {"rb", kPadRightBumper}, {"up", kPadUp}, {"down", kPadDown}, {"left", kPadLeft}, {"right", kPadRight}};
    for (size_t i = 3; i < t.size(); ++i) {
      bool known = false;
      for (const auto& stick : sticks) {
        if (t[i].rfind(stick.name, 0) != 0) continue;
        if (!ParseNumber(t[i].substr(3), stick.value)) return protocol::Error(usage);
        *stick.value = std::clamp(*stick.value, -1.0f, 1.0f);
        known = true;
      }
      for (const auto& button : buttons) {
        if (t[i] != button.name) continue;
        pad.buttons |= button.button;
        known = true;
      }
      if (!known) return protocol::Error(usage);
    }
    gamepad::Pretend(pad, static_cast<uint32_t>(seconds * 1000.0f));
  } else if (t.size() > 2 || (t.size() == 2 && t[1] != "state")) {
    return protocol::Error(usage);
  }
  const gamepad::State s = gamepad::Get();
  return Reply()
      .Bool("ok", true)
      .Bool("can", s.can)
      .Bool("connected", s.connected)
      .Bool("dualsense", s.dualsense)
      .Raw("slot", std::to_string(s.slot))
      .Bool("other", s.other)
      .Bool("held_back", s.held_back)
      .U64("held_frames", s.held_frames)
      .U64("host_reads", s.host_reads)
      .U64("host_reads_kept", s.host_reads_kept)
      .Str("problem", s.problem)
      .Done();
}

std::wstring PluginFolder(const Context& context) {
  wchar_t self[MAX_PATH * 2]{};
  const DWORD length = GetModuleFileNameW(context.self, self, static_cast<DWORD>(std::size(self)));
  if (!length || length >= std::size(self)) return {};
  std::wstring path(self, length);
  const size_t slash = path.find_last_of(L"\\/");
  return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1);
}

// A name for a file the plugin writes: letters, digits, '-' and '_' only, so it cannot leave the
// folder it is written to.
bool SafeName(const std::string& name) {
  if (name.empty() || name.size() > 64) return false;
  for (const char c : name) {
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') return false;
  }
  return true;
}

// tap on | off | state: the game's upscaler call watched (plugin/upscale_tap.h): what it carries, nothing changed.
std::string TapCommand(const Tokens& t) {
  const std::string usage = "usage: tap on [ngx|xess] | off | state";
  if (t.size() < 2 || t.size() > 3) return protocol::Error(usage);
  if (t[1] == "on") {
    std::string error;
    if (!upscale_tap::Install(t.size() == 3 ? t[2] : "ngx", &error)) return protocol::Error(error);
  } else if (t[1] == "off") {
    if (!upscale_tap::Remove()) return protocol::Error("the call could not be given back cleanly (see the log)");
  } else if (t[1] != "state") {
    return protocol::Error(usage);
  }
  const upscale_tap::State s = upscale_tap::Get();
  const auto resource = [](const upscale_tap::Resource& r) {
    char text[256];
    std::snprintf(text, sizeof(text), "{\"pointer\":\"0x%llx\",\"table\":\"0x%llx\",\"module\":\"%s\",\"type\":%u,\"format\":%u,\"size\":[%u,%u],\"state\":%u}",
                  static_cast<unsigned long long>(r.pointer), static_cast<unsigned long long>(r.table), r.table_module.c_str(),
                  r.type, r.format, r.width, r.height, r.state);
    return std::string(text);
  };
  const float numbers[6] = {s.near_plane, s.far_plane, s.fov, s.meters, s.pre_exposure, s.frame_ms};
  char list[64];
  std::snprintf(list, sizeof(list), "\"0x%llx\"", static_cast<unsigned long long>(s.command_list));
  return Reply()
      .Bool("ok", true)
      .Bool("on", s.on)
      .Str("problem", s.problem)
      .U64("calls", s.calls)
      .U64("upscales", s.upscales)
      .U64("last_type", s.last_type)
      .Bool("readable", s.readable)
      .Raw("render", "[" + std::to_string(s.render_width) + "," + std::to_string(s.render_height) + "]")
      .Raw("upscale", "[" + std::to_string(s.upscale_width) + "," + std::to_string(s.upscale_height) + "]")
      .Raw("jitter", Floats(s.jitter, 2))
      .Raw("near_far_fov_meters_exposure_ms", Floats(numbers, 6))
      .Bool("reset", s.reset)
      .U64("flags", s.flags)
      .Raw("command_list", list)
      .Str("command_list_module", s.command_list_module)
      .Raw("color", resource(s.color))
      .Raw("depth", resource(s.depth))
      .Raw("motion", resource(s.motion))
      .Raw("output", resource(s.output))
      .Done();
}

// The scene's props (plugin/scene_props.h): what there is and where the game has it, one put down (its foot at the place,
// in the director's space; degrees), moved, made solid or not, asked for again, taken out of the film.
std::string ScenePropCommand(const Tokens& t, const std::string& usage) {
  std::string error;
  float numbers[6] = {};
  uint64_t item = 0;
  if (t[1] == "scene") {
    if (t.size() != 2) return protocol::Error(usage);
  } else if (t[1] == "add") {
    if ((t.size() != 6 && t.size() != 7) || !ParseFloats(t, 3, numbers, t.size() - 3)) return protocol::Error(usage);
    const int made = director::AddProp(t[2], numbers, numbers[3], &error);
    if (!made) return protocol::Error(error);
    return Reply().Bool("ok", true).U64("item", static_cast<uint64_t>(made)).Done();
  } else {
    if (t.size() < 3 || !protocol::ParseU64(t[2], &item)) return protocol::Error(usage);
    const int id = static_cast<int>(item);
    bool done = true;
    if (t[1] == "move") {
      const size_t given = t.size() - 3;
      if ((given != 3 && given != 4 && given != 6) || !ParseFloats(t, 3, numbers, given)) return protocol::Error(usage);
      done = director::ChangeProp(id, "Move prop", [&](Item* prop) {
        for (int i = 0; i < 3; ++i) prop->position[i] = numbers[i];
        if (given > 3) prop->heading = numbers[3];
        for (int i = 0; i < 2 && given > 4; ++i) prop->tilt[i] = ClampTilt(numbers[4 + i]);
      }, &error);
    } else if (t[1] == "solid") {
      if (t.size() != 4 || (t[3] != "on" && t[3] != "off")) return protocol::Error(usage);
      done = director::ChangeProp(id, "Prop collision", [&](Item* prop) { prop->solid = t[3] == "on"; }, &error);
    } else if (t[1] == "movie") {
      if (t.size() != 4) return protocol::Error(usage);
      std::string movie;
      if (t[3] != "off" && !ScreenMovieFromText(t[3], &movie, &error)) return protocol::Error(error);
      done = director::ChangeProp(id, movie.empty() ? "Screen video off" : "Screen video",
                                  [&](Item* prop) { prop->screen_movie = movie; }, &error);
    } else if (t[1] == "brightness") {
      if (t.size() != 4 || !ParseFloats(t, 3, numbers, 1)) return protocol::Error(usage);
      done = director::ChangeProp(id, "Screen brightness",
                                  [&](Item* prop) { prop->screen_brightness = ClampScreenBrightness(numbers[0]); }, &error);
    } else if (t.size() != 3) {
      return protocol::Error(usage);
    } else if (t[1] == "remove") {
      done = director::RemoveProp(id, &error);
    } else {
      scene_props::AskAgain(id);
    }
    if (!done) return protocol::Error(error);
    return Reply().Bool("ok", true).Done();
  }
  std::string out;
  if (!script_tick::Run([&] { out = scene_props::State(true); }, kTickWaitMs, &error)) return scene_props::State(false);
  return out;
}

// prop state | list | fit <prop> right|left <bone> ox oy oz rx ry rz | fit <prop> right|left off: the film's props in
// the game (plugin/props.h), the props a hand can hold, and a hand's fit tried until the plugin goes.
std::string PropCommand(const Tokens& t) {
  const std::string usage = "usage: prop state | places | list | fit <prop> right|left <bone> <ox> <oy> <oz> <rx> <ry> <rz> | fit <prop> right|left off | "
                            "scene | add <model> <x> <y> <z> [<heading>] | move <item> <x> <y> <z> [<heading> [<tilt> <lean>]] | "
                            "solid <item> on|off | movie <item> <path|off> | brightness <item> <multiplier> | movies | screens | again <item> | remove <item>";
  const std::string verb = t.size() > 1 ? t[1] : std::string();
  if constexpr (weapon_things::kTrial) {
    if (verb == "weapon") return weapon_things::Command(t);
  }
  if (verb == "scene" || verb == "add" || verb == "move" || verb == "solid" || verb == "movie" || verb == "brightness" || verb == "again" || verb == "remove") {
    return ScenePropCommand(t, usage);
  }
  if (t.size() == 2 && t[1] == "screens") {
    const scene_props::ScreenCatalogPtr catalog = scene_props::ScreenModels();
    std::string arr = "[";
    for (size_t i = 0; i < catalog->models.size(); ++i) {
      const uint32_t rt0 = i < catalog->rt0_hashes.size() ? catalog->rt0_hashes[i] : 0;
      char row[256];
      std::snprintf(row, sizeof row, "%s{\"model\":\"%s\",\"rt0\":\"0x%08X\"}", i == 0 ? "" : ",",
                    catalog->models[i].c_str(), rt0);
      arr += row;
    }
    arr += "]";
    return Reply()
        .Bool("ok", true)
        .Bool("ready", catalog->ready)
        .U64("scanned", catalog->scanned)
        .U64("total", catalog->total)
        .Raw("screens", arr)
        .Done();
  }
  if (t.size() == 2 && t[1] == "movies") {
    std::string list;
    for (const ScreenMoviePreset& preset : ScreenMoviePresets()) {
      list += std::string(list.empty() ? "" : " ") + preset.key;
    }
    return Reply().Bool("ok", true).Str("movies", list).Done();
  }
  if (t.size() == 2 && t[1] == "state") return props::State();
  if (t.size() == 2 && t[1] == "places") {
    std::string out, error;
    if (!script_tick::Run([&] { out = props::State(true); }, kTickWaitMs, &error)) return protocol::Error(error);
    return out;
  }
  if (t.size() == 2 && t[1] == "list") {
    std::string list;
    for (const HandProp& prop : HandProps()) list += std::string(list.empty() ? "" : " ") + prop.key;
    return Reply().Bool("ok", true).Str("props", list).Done();
  }
  if (t.size() >= 5 && t[1] == "fit" && (t[3] == "right" || t[3] == "left")) {
    // A parachute's two are tried as things of the right hand.
    const bool chute = t[2] == "chute-bag" || t[2] == "chute-canopy";
    if (!chute && !FindHandProp(t[2])) return protocol::Error("no prop \"" + t[2] + "\"");
    const float none[3] = {};
    if (t.size() == 5 && t[4] == "off") {
      director::TryFit(t[2], t[3] == "left", std::string(), none, none);
      return props::State();
    }
    float numbers[6] = {};
    if (t.size() != 11 || !ParseFloats(t, 5, numbers, 6)) return protocol::Error(usage);
    director::TryFit(t[2], t[3] == "left", t[4], numbers, numbers + 3);
    return props::State();
  }
  return protocol::Error(usage);
}

json::Value OverlayKindsList() {
  using json::Value;
  Value kinds = Value::Array();
  for (int k = 0; k < kOverlayKinds; ++k) {
    const OverlayKindInfo& info = OverlayInfo(static_cast<OverlayKind>(k));
    Value kind = Value::Object();
    kind.Set("kind", Value::String(info.id));
    kind.Set("called", Value::String(info.label));
    Value looks = Value::Array();
    for (const ReadyOverlay& ready : ReadyOverlays(info.kind)) {
      Value look = Value::Object();
      look.Set("look", Value::String(ready.id));
      look.Set("called", Value::String(ready.label));
      look.Set("seconds", Value::Number(ready.seconds));
      looks.Push(std::move(look));
    }
    kind.Set("looks", std::move(looks));
    Value values = Value::Object();
    for (int v = 0; v < info.values; ++v) {
      Value ends = Value::Array();
      for (const float end : {info.value[v].low, info.value[v].high}) ends.Push(Value::Number(end));
      values.Set(info.value[v].id, std::move(ends));
    }
    kind.Set("values", std::move(values));
    kinds.Push(std::move(kind));
  }
  return kinds;
}

// One value of an overlay from a command's words. False when it has none of that name, or it is not to be that.
bool SetOverlayPart(Overlay* overlay, const std::string& name, const std::string& text) {
  if (name == "blend") return OverlayBlendFromId(text.c_str(), overlay->look.blend);
  if (name == "mirror" || name == "upside-down" || name == "to-end") {
    if (text != "on" && text != "off") return false;
    (name == "mirror" ? overlay->mirror_x : name == "upside-down" ? overlay->mirror_y : overlay->to_end) = text == "on";
    return true;
  }
  const OverlayKindInfo& info = OverlayInfo(overlay->look.kind);
  if (name == "colour" || name == "colour2") {
    const int which = name == "colour2";
    std::vector<uint8_t> rgb;
    if (!info.colour_label[which] || !protocol::ParseHexBytes(text, &rgb) || rgb.size() != 3) return false;
    for (int i = 0; i < 3; ++i) overlay->look.colour[which][i] = static_cast<float>(rgb[i]) / 255.0f;
    return true;
  }
  float number = 0;
  if (!ParseNumber(text, &number) || !std::isfinite(number)) return false;
  const int whole = static_cast<int>(std::clamp(number, -1e6f, 1e6f));
  const int end = overlay->first + overlay->length;
  if (name == "amount") overlay->amount = std::clamp(number, 0.0f, 100.0f);
  else if (name == "speed") overlay->look.speed = number;
  else if (name == "variation") overlay->variation = std::clamp(whole, 0, 65535);
  else if (name == "first") MoveOverlay(overlay, std::max(0, whole));
  else if (name == "frames") SetOverlaySpan(overlay, overlay->first, overlay->first + std::max(1, whole));
  else if (name == "start") SetOverlaySpan(overlay, std::clamp(whole, 0, end - 1), end);
  else if (name == "fade-in") SetOverlayFades(overlay, std::max(0, whole), overlay->fade_out);
  else if (name == "fade-out") SetOverlayFades(overlay, overlay->fade_in, std::max(0, whole));
  else {
    const auto* value = std::find_if(info.value, info.value + info.values, [&](const OverlayValue& one) { return name == one.id; });
    if (value == info.value + info.values) return false;
    overlay->look.value[value - info.value] = number;
  }
  ClampOverlayLook(overlay->look);
  return true;
}

// overlay: the film's overlays (core/overlays.h) with what each is set to | kinds | add <kind or ready-made look> [<first
// frame> [<frames>]] | set <item> <value> <number, on|off, blend or RRGGBB> | key <item> <frame> <amount> | unkey <item>
// <frame> | shuffle <item> | remove <item>.
std::string OverlayCommand(const Tokens& t) {
  const std::string usage =
      "usage: overlay | overlay kinds | overlay add <kind or look> [<first frame> [<frames>]] | overlay set <item> "
      "amount|speed|first|start|frames|to-end|fade-in|fade-out|blend|mirror|upside-down|variation|colour|colour2|<a value of its kind> <value> | "
      "overlay key <item> <frame> <amount> | overlay unkey <item> <frame> | overlay shuffle <item> | overlay remove <item>";
  const std::string verb = t.size() > 1 ? t[1] : std::string("list");
  std::string error;
  uint64_t item = 0, frame = 0, frames = 0;
  if (verb == "kinds" && t.size() == 2) return Reply().Bool("ok", true).Raw("kinds", json::WriteLine(OverlayKindsList())).Done();
  if (verb == "add") {
    if (t.size() < 3 || t.size() > 5 || (t.size() > 3 && (!protocol::ParseU64(t[3], &frame) || frame > 100000000)) ||
        (t.size() > 4 && (!protocol::ParseU64(t[4], &frames) || frames > 100000000))) {
      return protocol::Error(usage);
    }
    for (int k = 0; k < kOverlayKinds; ++k) {
      const OverlayKind kind = static_cast<OverlayKind>(k);
      for (const ReadyOverlay& ready : ReadyOverlays(kind)) {
        if (t[2] != ready.id && t[2] != OverlayInfo(kind).id) continue;
        const int made = director::AddOverlay(ready, t.size() > 3 ? static_cast<int>(frame) : -1, static_cast<int>(frames), &error);
        return made ? Reply().Bool("ok", true).U64("item", static_cast<uint64_t>(made)).Done() : protocol::Error(error);
      }
    }
    return protocol::Error("no overlay \"" + t[2] + "\": overlay kinds");
  }
  if (verb != "list" && (t.size() < 3 || !protocol::ParseU64(t[2], &item))) return protocol::Error(usage);
  const int id = static_cast<int>(item);
  director::FilmOverlays now = director::Overlays();
  const auto one = std::find_if(now.overlays.begin(), now.overlays.end(), [&](const Overlay& overlay) { return overlay.id == id; });
  if (verb != "list" && one == now.overlays.end()) return protocol::Error("the scene has no overlay " + t[2]);
  bool done = true;
  if (verb == "set" && t.size() == 5) {
    if (!SetOverlayPart(&*one, t[3], t[4])) return protocol::Error("overlay " + t[2] + " has no " + t[3] + " that can be " + t[4]);
    done = director::PutOverlay("Overlay", *one, &error);
  } else if (verb == "key" && t.size() == 5) {
    float amount = 0;
    if (!protocol::ParseU64(t[3], &frame) || frame > 100000000 || !ParseNumber(t[4], &amount) || !std::isfinite(amount)) return protocol::Error(usage);
    SetLookKey(&one->amount_keys, static_cast<int>(frame), std::clamp(amount, 0.0f, 100.0f));
    done = director::PutOverlay("Key overlay", *one, &error);
  } else if (verb == "unkey" && t.size() == 4 && protocol::ParseU64(t[3], &frame) && frame <= 100000000) {
    if (!RemoveOverlayKey(&*one, static_cast<int>(frame))) return protocol::Error("no key at that frame");
    done = director::PutOverlay("Remove overlay key", *one, &error);
  } else if (verb == "shuffle" && t.size() == 3) {
    one->variation = NextVariation(one->variation);
    done = director::PutOverlay("Shuffle overlay", *one, &error);
  } else if (verb == "remove" && t.size() == 3) {
    done = director::RemoveOverlay(id, &error);
  } else if (verb != "list" || t.size() > 2) {
    return protocol::Error(usage);
  }
  if (!done) return protocol::Error(error);
  if (verb != "list") now = director::Overlays();
  json::Value all = json::Value::Array();
  for (const Overlay& overlay : now.overlays) {
    json::Value row = OverlayToJson(overlay);
    row.Set("called", json::Value::String(OverlayTitle(overlay)));
    row.Set("shows", json::Value::Number(OverlayStrengthAt(overlay, now.frame)));
    json::Value keys = json::Value::Array();
    for (const LookKey& key : overlay.amount_keys) {
      json::Value pair = json::Value::Array();
      pair.Push(json::Value::Number(key.frame));
      pair.Push(json::Value::Number(key.value));
      keys.Push(std::move(pair));
    }
    if (!keys.items().empty()) row.Set("amount_keys", std::move(keys));
    all.Push(std::move(row));
  }
  return Reply().Bool("ok", true).Raw("frame", Number(static_cast<float>(now.frame))).U64("drawn", static_cast<uint64_t>(now.drawn))
      .Str("problem", now.problem).Raw("overlays", json::WriteLine(all)).Done();
}

// frame burst <name> <pictures> <x> <y> <width> <height>: that part of so many of the game's pictures one after another, each
// with its present, clock and tick (frame_burst.h), in the "shots" folder as <name>.burst.
// frame stats | frame save <name> [editor]: the next frame the game presents, measured, or as a PNG
// in the "shots" folder next to the plugin: the game's own picture, with "editor" the picture with
// the editor drawn over it. "depth" is the distance as grey, with the raw numbers beside it as <name>.f32 (floats,
// row by row). Only the game's frame is read: never the screen.
std::string FrameCommand(const Context& context, const Tokens& t) {
  const std::string usage = "usage: frame stats | frame save <name: letters, digits, - and _> [editor|depth] | "
                            "frame burst <name> <pictures> <x> <y> <width> <height>";
  overlay::Stats stats;
  std::string error;
  if (t.size() == 2 && t[1] == "stats") {
    if (!overlay::Measure(&stats, &error, nullptr, false, false, true)) return protocol::Error(error);
    return Reply()
        .Bool("ok", true)
        .U64("width", stats.width)
        .U64("height", stats.height)
        .U64("format", stats.format)
        .Raw("mean", Floats(stats.mean, 3))
        .Raw("detail", Number(stats.detail))
        .Raw("change", Number(stats.change))
        .Done();
  }
  if (t.size() == 8 && t[1] == "burst" && SafeName(t[2])) {
    const std::wstring folder = PluginFolder(context);
    if (folder.empty()) return protocol::Error("the plugin's folder is not known");
    CreateDirectoryW((folder + L"shots").c_str(), nullptr);
    const std::string path = Narrow(folder + L"shots\\" + Widen(t[2]) + L".burst");
    const int at[2] = {std::atoi(t[4].c_str()), std::atoi(t[5].c_str())}, size[2] = {std::atoi(t[6].c_str()), std::atoi(t[7].c_str())};
    if (!frame_burst::Run(std::atoi(t[3].c_str()), at, size, path, &error)) return protocol::Error(error);
    return Reply().Bool("ok", true).Str("path", path).Done();
  }
  if ((t.size() != 3 && t.size() != 4) || t[1] != "save" || (t.size() == 4 && t[3] != "editor" && t[3] != "depth") || !SafeName(t[2])) {
    return protocol::Error(usage);
  }
  const std::wstring folder = PluginFolder(context);
  if (folder.empty()) return protocol::Error("the plugin's folder is not known");
  const std::wstring shots = folder + L"shots";
  CreateDirectoryW(shots.c_str(), nullptr);
  const std::wstring path = shots + L"\\" + Widen(t[2]) + L".png";
  std::vector<uint8_t> pixels;
  overlay::DepthStats depth;
  if (t.size() == 4 && t[3] == "depth") {
    std::vector<float> raw;
    if (!overlay::MeasureDepth(&depth, &error, &pixels, &raw)) return protocol::Error(error);
    std::ofstream numbers(shots + L"\\" + Widen(t[2]) + L".f32", std::ios::binary | std::ios::trunc);
    numbers.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size() * sizeof(float)));
    if (!numbers.flush()) return protocol::Error("cannot write " + t[2] + ".f32");
    stats.width = depth.width;
    stats.height = depth.height;
  } else if (!overlay::Measure(&stats, &error, &pixels, t.size() == 4, false, true)) return protocol::Error(error);
  const std::vector<uint8_t> png = EncodePng(stats.width, stats.height, pixels);
  if (png.empty()) return protocol::Error("the frame came back without its pixels");
  const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return protocol::Error("cannot write " + Narrow(path));
  DWORD written = 0;
  const BOOL ok = WriteFile(file, png.data(), static_cast<DWORD>(png.size()), &written, nullptr);
  CloseHandle(file);
  if (!ok || written != png.size()) return protocol::Error("cannot write " + Narrow(path));
  if (depth.width) {
    return Reply().Bool("ok", true).Str("path", Narrow(path)).U64("width", depth.width).U64("height", depth.height)
        .U64("format", depth.format).U64("frame", depth.frame).Bool("reversed", depth.inverted == 1)
        .Raw("near", Number(depth.near_plane)).Raw("far", Number(depth.far_plane)).Raw("min", Number(depth.min))
        .Raw("max", Number(depth.max)).Raw("centre_metres", Number(depth.centre_metres)).Done();
  }
  return Reply()
      .Bool("ok", true)
      .Str("path", Narrow(path))
      .U64("width", stats.width)
      .U64("height", stats.height)
      .Raw("mean", Floats(stats.mean, 3))
      .Raw("detail", Number(stats.detail))
      .Raw("change", Number(stats.change))
      .Done();
}

// sync start | sync stop | sync [state] | sync save <name> [pictures]: how far everything is from the film, tick by tick
// while it runs (core/sync_watch.h); saved as a table in the plugin's shots folder, `pictures` a video's alone.
std::string SyncCommand(const Context& context, const Tokens& t) {
  const std::string usage = "usage: sync start | sync stop | sync [state] | sync save <name> [pictures]";
  if (t.size() == 2 && (t[1] == "start" || t[1] == "stop")) {
    director::SyncWatchOn(t[1] == "start");
  } else if ((t.size() == 3 || (t.size() == 4 && t[3] == "pictures")) && t[1] == "save" && SafeName(t[2])) {
    const std::wstring folder = PluginFolder(context);
    if (folder.empty()) return protocol::Error("the plugin's folder is not known");
    CreateDirectoryW((folder + L"shots").c_str(), nullptr);
    const std::string path = Narrow(folder + L"shots\\" + Widen(t[2]) + L".csv");
    std::string error;
    if (!ui::WriteText(path, director::SyncCsv(t.size() == 4), &error)) return protocol::Error(error);
    return Reply().Bool("ok", true).Str("path", path).Done();
  } else if (t.size() > 2 || (t.size() == 2 && t[1] != "state")) {
    return protocol::Error(usage);
  }
  const director::SyncNow now = director::SyncState();
  std::string list = "[";
  for (const auto& one : now.offs) {
    if (list.size() > 1) list.push_back(',');
    char text[240];
    std::snprintf(text, sizeof(text),
                  "{\"item\":%d,\"kind\":\"%s\",\"ticks\":%u,\"over\":%u,\"most_cm\":%.2f,\"mean_cm\":%.2f,\"most_degrees\":%.2f,\"most_clip_ms\":%.1f}",
                  one.item, one.kind == 'v' ? "vehicle" : one.kind == 'w' ? "walks" : one.kind == 'c' ? "clip" : one.kind == 'k' ? "camera" : "stands", one.off.rows, one.off.over,
                  one.off.metres * 100, one.off.rows ? one.off.sum / one.off.rows * 100 : 0.0, one.off.degrees, one.off.clip_ms);
    list += text;
  }
  list.push_back(']');
  return Reply().Bool("ok", true).Bool("on", now.on).U64("rows", now.rows).Raw("items", list).Done();
}

// movement chute: how the person's character is in the air and with a parachute (plugin/parachute.h).
// movement [state] | movement capture|play|cloth|hair|solid|things on|off | movement bodies auto|<0 to 14> | movement check start|stop | movement use <actor> real|walk: the
// recorded movement of bodies: what is taken while a recording runs, how it plays, and, between check start and stop, how
// far the skeletons are from it (core/body_channels.h PoseApart). Off and on are for checks in the game.
std::string MovementCommand(const Tokens& t) {
  const std::string usage = "usage: movement [state] | movement capture|play|cloth|hair|solid|things on|off | movement bodies auto|<0 to 14> | movement check start|stop | movement use <actor> real|walk | "
                            "movement chute";
  std::string why;
  if (t.size() == 2 && t[1] == "chute") {
    std::string out;
    if (!script_tick::Run([&] { out = parachute::State(game::Player()); }, 1500, &why)) return protocol::Error(why);
    return out;
  }
  // movement bones <model> <file>: the bones of one of the film's things of a model, for a trial: number, what it hangs on, its id, how it
  // rests (turn, place, size) and how it is. movement shape <model> <file>|off: all of those in the shape the file has, ten numbers a bone.
  if (t.size() == 4 && (t[1] == "bones" || t[1] == "shape")) {
    const uint64_t model = std::strtoull(t[2].c_str(), nullptr, 16);
    if (t[1] == "shape") {
      std::vector<BodyBone> bones;
      if (std::ifstream in(t[3]); t[3] != "off" && in) {
        for (BodyBone one; in >> one.turn[0] >> one.turn[1] >> one.turn[2] >> one.turn[3] >> one.place[0] >> one.place[1] >> one.place[2] >> one.size[0] >> one.size[1] >> one.size[2];) {
          one.turn_is = one.place_is = one.size_is = BodyIs::Value;
          bones.push_back(one);
        }
      }
      const size_t count = bones.size();
      if (!script_tick::Run([&] { body_player::ShapeAs(model, std::move(bones)); }, 1500, &why)) return protocol::Error(why);
      return Reply().Bool("ok", true).U64("bones", count).Done();
    }
    bool found = false;
    if (!script_tick::Run([&] {
          std::vector<props::ActiveObject> all;
          props::ActiveObjects(&all);
          std::vector<thing_ways::ActiveProp> loose;
          thing_ways::ActiveProps(&loose);
          for (const thing_ways::ActiveProp& one : loose) all.push_back({one.entity, one.model, 0});
          std::ofstream out(t[3]);
          for (const props::ActiveObject& one : all) {
            if (model == 0) out << std::hex << one.model << std::dec << " " << one.owner << "\n";
            if (one.model != model || found) continue;
            body_rig::Rig rig;
            std::vector<BodyBone> now;
            if (!body_rig::ReadObject(one.entity, &rig, &why) || !body_rig::Posed(rig, &now)) continue;
            found = true;
            for (size_t i = 0; i < rig.bones(); ++i) {
              const RestBone& rest = rig.rest[i];
              const BodyBone& is = now[i];
              out << i << " " << rig.parents[i] << " " << body_rig::IdOf(rig, static_cast<int>(i));
              for (const float n : rest.turn) out << " " << n;
              for (int k = 0; k < 3; ++k) out << " " << rest.place[k];
              for (int k = 0; k < 3; ++k) out << " " << rest.size[k];
              out << " | " << static_cast<int>(is.turn_is) << static_cast<int>(is.place_is) << static_cast<int>(is.size_is);
              for (const float n : is.turn) out << " " << n;
              for (int k = 0; k < 3; ++k) out << " " << is.place[k];
              for (int k = 0; k < 3; ++k) out << " " << is.size[k];
              out << "\n";
            }
          }
        }, 1500, &why)) return protocol::Error(why);
    return found || model == 0 ? Reply().Bool("ok", true).Done() : protocol::Error("no such thing with bones: " + why);
  }
  if (t.size() == 3 && (t[1] == "capture" || t[1] == "play" || t[1] == "cloth" || t[1] == "hair" || t[1] == "sway" || t[1] == "solid" || t[1] == "things") && (t[2] == "on" || t[2] == "off")) {
    const bool on = t[2] == "on";
    if (t[1] == "capture") body_capture::Allow(on);
    if (t[1] == "play") body_player::Allow(on);
    if (t[1] == "cloth") body_cloth::Allow(on);
    if (t[1] == "hair") body_cloth::AllowAnew(on);
    if (t[1] == "sway") body_cloth::AllowByPictures(on);
    if (t[1] == "solid") director::SolidBodies(on);
    if (t[1] == "things") {   // the skeletons of bags and the like: read by a recording, and put on in a film
      bones::AllowObjects(on);
      body_player::AllowObjects(on);
    }
  } else if (t.size() == 3 && t[1] == "bodies") {   // further ones, of those who change their clothes
    int most = -1;
    if (t[2] != "auto") {
      most = std::atoi(t[2].c_str());
      if (most < 0 || most > kFurtherOfAFilm || t[2].find_first_not_of("0123456789") != std::string::npos) return protocol::Error(usage);
    }
    director::FurtherBodies(most);
  } else if (t.size() == 3 && t[1] == "check" && (t[2] == "start" || t[2] == "stop")) {
    if (!script_tick::Run([&] { body_player::Measure(t[2] == "start"); }, 1500, &why)) return protocol::Error(why);
  } else if (t.size() == 4 && t[1] == "use" && (t[3] == "real" || t[3] == "walk")) {
    if (!director::UseMovement(std::atoi(t[2].c_str()), t[3] == "real", &why)) return protocol::Error(why);
  } else if (t.size() > 2 || (t.size() == 2 && t[1] != "state")) {
    return protocol::Error(usage);
  }
  const auto quoted = [](const std::string& text) { return "\"" + protocol::Escape(text) + "\""; };
  const auto yes = [](bool on) { return std::string(on ? "true" : "false"); };
  const body_capture::State taken = body_capture::Get();
  std::string capture = "{\"on\":" + yes(taken.on) + ",\"allowed\":" + yes(taken.allowed) + ",\"why\":" + quoted(taken.why);
  const std::pair<const char*, uint64_t> counts[] = {
      {"people", taken.people}, {"tracks", taken.tracks}, {"samples", taken.samples}, {"from_skeleton", taken.from_skeleton},
      {"not_new", taken.not_new}, {"dropped", taken.dropped}, {"changed", taken.changed}, {"same_frame", taken.same_frame},
      {"frame_before", taken.frame_before}, {"bytes", taken.bytes}, {"limit", taken.limit}};
  for (const auto& [name, count] : counts) capture += std::string(",\"") + name + "\":" + std::to_string(count);
  capture += ",\"routines\":" + quoted(poser::RoutinesNow());
  capture += ",\"full\":" + yes(taken.full) + ",\"seconds_left\":" + Number(taken.seconds_left) + ",\"slide\":" + Floats(taken.slide, 3) + "}";
  const body_cloth::State cloth = body_cloth::Get();
  const std::string clothes = "{\"hooked\":" + yes(cloth.in) + ",\"allowed\":" + yes(cloth.allowed) + ",\"faulted\":" + yes(cloth.faulted) +
                              ",\"jobs\":" + std::to_string(cloth.jobs) + ",\"unknown\":" + std::to_string(cloth.unknown) +
                              ",\"kept\":" + std::to_string(cloth.kept) + ",\"followed\":" + std::to_string(cloth.followed) + ",\"hair\":" + yes(body_cloth::AnewAllowed()) +
                              ",\"anew\":" + std::to_string(cloth.anew) + ",\"leapt\":" + std::to_string(cloth.leapt) + ",\"anew_speed\":" + std::to_string(cloth.speed) + ",\"anew_turn\":" + std::to_string(cloth.turn) + "}";
  const face_sync::State fs = face_sync::Get();
  const std::string faces = "{\"pose_hooked\":" + yes(fs.pose_hooked) + ",\"shape_hooked\":" + yes(fs.shape_hooked) +
                            ",\"bound_capture\":" + std::to_string(fs.bound_capture) +
                            ",\"bound_playback\":" + std::to_string(fs.bound_playback) +
                            ",\"read\":[" + std::to_string(fs.read[0]) + "," + std::to_string(fs.read[1]) + "," + std::to_string(fs.read[2]) + "]" +
                            ",\"written\":[" + std::to_string(fs.written[0]) + "," + std::to_string(fs.written[1]) + "," + std::to_string(fs.written[2]) + "]" +
                            ",\"faulted\":[" + yes(fs.faulted[0]) + "," + yes(fs.faulted[1]) + "," + yes(fs.faulted[2]) + "]" +
                            ",\"busy\":" + std::to_string(fs.busy) + "}";
  std::vector<body_player::Look> looks;
  const bool looked = script_tick::Run([&] { looks = body_player::Looks(); }, 1500, &why);
  const director::MovementNow film = director::MovementState();
  std::string actors = "[";
  for (const auto& one : film.actors) {
    if (actors.size() > 1) actors.push_back(',');
    const float shares[3] = {one.body, one.upper, one.face};
    actors += "{\"item\":" + std::to_string(one.item) + ",\"name\":" + quoted(one.name) + ",\"file\":" + quoted(one.file) +
              ",\"track\":" + std::to_string(one.track) + ",\"real\":" + yes(one.on) + ",\"state\":" + quoted(one.state) + ",\"why\":" + quoted(one.why) +
              ",\"now\":" + yes(one.now) + ",\"placed\":" + yes(one.placed) + ",\"waits\":" + yes(one.waits) + ",\"limp\":" + yes(one.limp) +
              ",\"limp_times\":" + std::to_string(one.limp_times) + ",\"limp_asks\":" + std::to_string(one.limp_asks) + ",\"seconds\":" + Number(one.seconds) +
              ",\"shares\":" + Floats(shares, 3) + "}";
  }
  actors.push_back(']');
  std::string bodies = "[";
  for (const body_player::Look& look : looks) {
    if (bodies.size() > 1) bodies.push_back(',');
    char text[640];
    std::snprintf(text, sizeof(text),
                  "{\"item\":%d,\"bones\":%u,\"groups\":%u,\"matched\":%u,\"seconds\":%.4f,\"written\":%llu,\"shared\":%u,\"outside\":%u,"
                  "\"changed\":%llu,\"clothed\":%llu,\"before_scripts\":%s,\"compared\":%llu,\"most_degrees\":%.3f,\"turned_bone\":%d,"
                  "\"most_cm\":%.3f,\"moved_bone\":%d,\"mean_degrees\":%.4f}",
                  look.item, look.bones, look.groups, look.matched, look.seconds, static_cast<unsigned long long>(look.written), look.shared,
                  look.outside, static_cast<unsigned long long>(look.changed), static_cast<unsigned long long>(look.clothed),
                  look.before_scripts ? "true" : "false", static_cast<unsigned long long>(look.compared), look.degrees, look.turned,
                  look.centimetres, look.moved, look.mean_degrees);
    bodies += text;
  }
  bodies.push_back(']');
  Reply reply;
  reply.Bool("ok", true).Raw("capture", capture).Bool("play", body_player::Allowed()).Raw("cloth", clothes)
      .Raw("things", "{\"read\":" + yes(bones::ObjectsAllowed()) + ",\"put\":" + yes(body_player::ObjectsAllowed()) + "}")
      .Raw("faces", faces).Raw("actors", actors).Raw("bodies", bodies);
  if (!looked) reply.Str("bodies_why", why);
  return reply.U64("pictures_late", film.pictures_late).Done();
}

// video export [key=value ...] [path] | video state | video cancel | video steps on|off | video warm <seconds> | video lead <ms> | video info <path> |
// video frame <n> <path>: a video of the film (director.h ExportVideo; core/export_settings.h
// ApplyExportOption), how the last one went, and what a written file holds.
std::string VideoCommand(const Tokens& t) {
  const std::string usage = "usage: video export [preset|range|in|out|fps|height|format|quality|settle|samples|lens|blur|streaks|wheels=<value> ...] "
                            "[layers=all|<of depth,green,matte,clean,overlays> [depth-far=<metres>] [who=all|<items, 3,7>] (in a folder with it)] [path] | "
                            "video state | video cancel | video steps on|off | video warm <seconds> | video lead <ms of its sound> | video info <path> | video frame <n> <path>";
  if (t.size() < 2) return protocol::Error(usage);
  const auto rest = [&t](size_t from) {
    std::string text;
    for (size_t i = from; i < t.size(); ++i) {
      if (!text.empty()) text.push_back(' ');
      text += t[i];
    }
    return text;
  };
  std::string error;
  if (t[1] == "export") {
    ExportSettings settings;
    size_t at = 2;
    if (!ParseExportCommand(t, &at, &settings, &error)) return protocol::Error(error);
    if (!director::ExportVideo(rest(at), settings, &error)) return protocol::Error(error);
  } else if (t[1] == "cancel" && t.size() == 2) {
    director::CancelVideo();
  } else if (t[1] == "steps" && t.size() == 3 && (t[2] == "on" || t[2] == "off")) {
    director::VideoBySteps(t[2] == "on");
  } else if (t[1] == "warm" && t.size() == 3) {
    float seconds = 0;
    if (!ParseNumber(t[2], &seconds)) return protocol::Error(usage);
    director::VideoWarm(seconds);
  } else if (t[1] == "lead" && t.size() == 3) {
    float ms = 0;
    if (!ParseNumber(t[2], &ms)) return protocol::Error(usage);
    director::VideoSoundLead(ms);
  } else if (t[1] == "info" && t.size() >= 3) {
    VideoInfo info;
    if (!ReadVideoInfo(Widen(rest(2)), &info, &error)) return protocol::Error(error);
    return Reply()
        .Bool("ok", true)
        .U64("width", info.width)
        .U64("height", info.height)
        .Raw("fps", Number(static_cast<float>(info.fps)))
        .Raw("seconds", Number(static_cast<float>(info.seconds)))
        .U64("frames", info.frames)
        .Done();
  } else if (t[1] == "frame" && t.size() >= 4) {
    uint64_t index = 0;
    if (!protocol::ParseU64(t[2], &index)) return protocol::Error(usage);
    const std::wstring video = Widen(rest(3));
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgb;
    if (!ReadVideoFrame(video, index, &width, &height, &rgb, &error)) return protocol::Error(error);
    const std::wstring png = video + L".frame" + std::to_wstring(index) + L".png";
    if (!WritePngFile(png, rgb.data(), width, height, width, &error)) return protocol::Error(error);
    double sum[3] = {};
    for (size_t i = 0; i + 2 < rgb.size(); i += 3) {
      for (int c = 0; c < 3; ++c) sum[c] += rgb[i + static_cast<size_t>(c)];
    }
    const double pixels = std::max<double>(1.0, static_cast<double>(rgb.size() / 3)) * 255.0;
    return Reply()
        .Bool("ok", true)
        .Str("path", Narrow(png))
        .U64("width", width)
        .U64("height", height)
        .Raw("r", Number(static_cast<float>(sum[0] / pixels)))
        .Raw("g", Number(static_cast<float>(sum[1] / pixels)))
        .Raw("b", Number(static_cast<float>(sum[2] / pixels)))
        .Done();
  } else if (t[1] != "state" || t.size() != 2) {
    return protocol::Error(usage);
  }
  const ui::VideoNow video = director::VideoState();
  return Reply()
      .Bool("ok", true)
      .Bool("busy", video.busy)
      .U64("frame", static_cast<uint64_t>(video.frame))
      .U64("frames", static_cast<uint64_t>(video.frames))
      .U64("serial", video.serial)
      .Bool("failed", video.failed)
      .Str("note", video.note)
      .Bool("layers", video.layers)
      .Str("made", LayersText(video.made))
      .Str("no_layers", video.no_layers)
      .U64("fps", static_cast<uint64_t>(video.fps))
      .Bool("png", video.png)
      .Bool("hardware", video.hardware)
      .Bool("steps", director::VideoBySteps())
      .Bool("sound", video.sound)
      .Raw("warm", Number(director::VideoWarm()))
      .Raw("lead", Number(director::VideoSoundLead()))
      .Raw("seconds_left", Number(static_cast<float>(video.seconds_left)))
      .Raw("ms_wait", Number(static_cast<float>(video.ms_wait)))
      .Raw("ms_read", Number(static_cast<float>(video.ms_read)))
      .Raw("ms_resize", Number(static_cast<float>(video.ms_resize)))
      .Raw("ms_write", Number(static_cast<float>(video.ms_write)))
      .Done();
}

// queue | queue add [key=value ...] [<film> ...] | queue remove|up|down|again <id> | queue clear | queue render | queue stop
// | queue one on|off [name] | queue crossfade <id> <seconds>:
// the render queue (core/render_queue.h). `add` without a film adds the open one; the key=value are `video export`'s, and
// folder=<path>. `one on`: all that wait become one video, each coming in over the one before it for its crossfade's
// seconds (0: a straight cut).
std::string QueueCommand(const Tokens& t) {
  const std::string usage = "usage: queue | queue add [<video export's key>=<value> ...] [folder=<path>] [<film> ...] | "
                            "queue remove|up|down|again <id> | queue clear | queue render | queue stop | "
                            "queue one on|off [<name>] | queue crossfade <id> <seconds>";
  std::string error, said;
  if (t.size() >= 2 && t[1] == "add") {
    ExportSettings settings;
    size_t at = 2;
    if (!ParseExportCommand(t, &at, &settings, &error)) return protocol::Error(error);
    const std::vector<std::string> films(t.begin() + static_cast<std::ptrdiff_t>(at), t.end());
    if (!(films.empty() ? director::QueueOpenFilm(settings, &said) : director::QueueFilms(films, settings, &said))) return protocol::Error(said);
  } else if (t.size() == 3 && (t[1] == "remove" || t[1] == "up" || t[1] == "down" || t[1] == "again")) {
    uint64_t id = 0;
    if (!protocol::ParseU64(t[2], &id) || id > 1000000000) return protocol::Error(usage);
    const ui::QueueAct act = t[1] == "remove" ? ui::QueueAct::Remove : t[1] == "up" ? ui::QueueAct::Up : t[1] == "down" ? ui::QueueAct::Down : ui::QueueAct::Again;
    if (!director::QueueDo(act, static_cast<int>(id), &error)) return protocol::Error(error);
  } else if (t.size() == 2 && (t[1] == "clear" || t[1] == "render" || t[1] == "stop")) {
    const ui::QueueAct act = t[1] == "clear" ? ui::QueueAct::ClearDone : t[1] == "render" ? ui::QueueAct::Run : ui::QueueAct::Stop;
    error = "the render queue does not run";
    if (!director::QueueDo(act, 0, &error)) return protocol::Error(error);
  } else if ((t.size() == 3 || t.size() == 4) && t[1] == "one" && (t[2] == "on" || t[2] == "off")) {
    if (!director::QueueOneVideo(t[2] == "on", t.size() == 4 ? t[3] : director::Queue()->queue.one_video().name)) {
      return protocol::Error("the render queue is at work");
    }
  } else if (t.size() == 4 && t[1] == "crossfade") {
    uint64_t id = 0;
    float seconds = 0;
    if (!protocol::ParseU64(t[2], &id) || id > 1000000000 || !ParseNumber(t[3], &seconds)) return protocol::Error(usage);
    if (!director::QueueCrossfade(static_cast<int>(id), seconds)) return protocol::Error("nothing of the render queue changed");
  } else if (t.size() != 1) {
    return protocol::Error(usage);
  }
  const std::shared_ptr<const ui::QueueNow> now = director::Queue();
  std::string jobs = "[";
  for (const RenderJob& job : now->queue.jobs()) {
    if (jobs.size() > 1) jobs.push_back(',');
    jobs += Reply().U64("id", static_cast<uint64_t>(job.id)).Str("name", job.name).Str("state", RenderStateName(job.state)).Str("note", job.note)
                .Str("video", job.state == RenderState::Done ? job.output : RenderTarget(job)).Raw("seconds", Number(static_cast<float>(job.seconds)))
                .Raw("crossfade", Number(static_cast<float>(job.crossfade))).Done();
  }
  jobs.push_back(']');
  return Reply()
      .Bool("ok", true)
      .Str("said", said)
      .Bool("running", now->running)
      .U64("making", static_cast<uint64_t>(now->id))
      .U64("number", static_cast<uint64_t>(now->number))
      .U64("of", static_cast<uint64_t>(now->of))
      .Str("step", now->step)
      .U64("runs", now->runs)
      .Bool("failed", now->failed)
      .Str("note", now->note)
      .Str("summary", RenderQueueSummary(now->queue))
      .Bool("one_video", now->queue.one_video().on)
      .Str("one_video_file", OneVideoTarget(now->queue))
      .Raw("jobs", jobs)
      .Done();
}

// still export [key=value ...] [path] | still state: a still of the game's picture (director.h
// ExportStill; core/still_settings.h ApplyStillOption), and how the last one went.
std::string LayerFiles(const std::vector<std::string>& files) {
  std::string out = "[";   // on one line: an answer ends at its first line break
  for (const std::string& file : files) out += (out.size() > 1 ? ",\"" : "\"") + protocol::Escape(file) + "\"";
  return out + "]";
}

std::string StillCommand(const Tokens& t) {
  const std::string usage =
      "usage: still export [preset|format|height|samples|parts|lens=<value> ...] [layers=all|<of depth,green,matte,clean,overlays> "
      "[depth-far=<metres>] [who=all|<items, 3,7>]] [path] | still cancel | still state";
  if (t.size() < 2) return protocol::Error(usage);
  std::string error;
  if (t[1] == "export") {
    StillSettings settings;
    size_t at = 2;
    for (; at < t.size(); ++at) {
      const size_t equals = t[at].find('=');
      if (equals == std::string::npos) break;
      if (!ApplyStillOption(std::string_view(t[at]).substr(0, equals), std::string_view(t[at]).substr(equals + 1), &settings,
                            &error)) {
        return protocol::Error(error);
      }
    }
    std::string path;
    for (size_t i = at; i < t.size(); ++i) {
      if (!path.empty()) path.push_back(' ');
      path += t[i];
    }
    if (!director::ExportStill(path, settings, &error)) return protocol::Error(error);
  } else if (t[1] == "cancel" && t.size() == 2) {
    director::CancelStill();
  } else if (t[1] != "state" || t.size() != 2) {
    return protocol::Error(usage);
  }
  const ui::StillNow still = director::StillState();
  return Reply()
      .Bool("ok", true)
      .Bool("busy", still.busy)
      .Bool("settling", still.settling)
      .U64("done", static_cast<uint64_t>(still.done))
      .U64("steps", static_cast<uint64_t>(still.steps))
      .U64("serial", still.serial)
      .Bool("failed", still.failed)
      .Str("note", still.note)
      .Str("path", still.path)
      .Raw("layers", LayerFiles(still.layers))
      .Bool("partly", still.partly)
      .Done();
}

// arms [state] | arms list [words]: what the film's actors hold (plugin/arms.h), and the game's weapons
// the editor offers, all of them or those the words name.
// walk [state] | go <actor> walk|run [pace] <x> <y> <z> [<x> <y> <z>...] | halt <actor> | ratio <actor> <r>:
// Lights by hand (plugin/lights.h): `light at` adds one, `light off` takes those away. The film's own
// lights are the director's (`film light ...`); the state lists both.
std::string LightCommand(const Tokens& t) {
  const std::string usage = "usage: light [state] | at <x> <y> <z> [<red> <green> <blue> of 255] [<range m>] [<power>] | off | "
                            "studio [state|on|off|cone half|full|width across|up]";
  if (t.size() >= 2 && t[1] == "studio") {
    // The game's studio lights (plugin/studio_lights.h): whether they may be used, and how two of their numbers are told.
    if (t.size() == 3 && (t[2] == "on" || t[2] == "off")) {
      studio_lights::Allow(t[2] == "on");
    } else if (t.size() == 4 && t[2] == "cone" && (t[3] == "half" || t[3] == "full")) {
      studio_lights::HalfCone(t[3] == "half");
    } else if (t.size() == 4 && t[2] == "width" && (t[3] == "across" || t[3] == "up")) {
      studio_lights::WidthUp(t[3] == "up");
    } else if (!(t.size() == 2 || (t.size() == 3 && t[2] == "state"))) {
      return protocol::Error(usage);
    }
    const studio_lights::State now = studio_lights::Get();
    return Reply().Bool("ok", true).Bool("offered", now.offered).Bool("on", now.on).U64("held", static_cast<uint64_t>(now.held)).Str("studio", studio_lights::Describe()).Done();
  }
  if (t.size() >= 5 && t[1] == "at") {
    const size_t more = t.size() - 5;
    if (more != 0 && more != 1 && more != 2 && more != 3 && more != 4 && more != 5) return protocol::Error(usage);
    float v[8] = {0, 0, 0, 255, 255, 255, 10, 300};
    if (!ParseFloats(t, 2, v, 3)) return protocol::Error(usage);
    if (more >= 3) {
      if (!ParseFloats(t, 5, v + 3, more)) return protocol::Error(usage);
    } else if (more > 0) {
      if (!ParseFloats(t, 5, v + 6, more)) return protocol::Error(usage);
    }
    std::vector<lights::Light> shown = lights::Held();
    lights::Light light;
    light.key = static_cast<int>(shown.size()) + 1;
    for (int i = 0; i < 3; ++i) {
      light.position[i] = v[i];
      light.colour[i] = static_cast<uint8_t>(std::clamp(v[3 + i], 0.0f, 255.0f));
    }
    light.range = v[6];
    light.power = v[7];
    shown.push_back(light);
    lights::Hold(std::move(shown));
  } else if (t.size() == 2 && t[1] == "off") {
    lights::Hold({});
  } else if (!(t.size() == 1 || (t.size() == 2 && t[1] == "state"))) {
    return protocol::Error(usage);
  }
  std::string list = "[";
  std::vector<lights::Light> all = lights::Shown();
  const size_t films = all.size();
  for (const lights::Light& light : lights::Held()) all.push_back(light);
  for (size_t i = 0; i < all.size(); ++i) {
    const lights::Light& light = all[i];
    if (list.size() > 1) list.push_back(',');
    char place[96];
    std::snprintf(place, sizeof(place), "[%.2f,%.2f,%.2f]", static_cast<double>(light.position[0]),
                  static_cast<double>(light.position[1]), static_cast<double>(light.position[2]));
    char colour[48];
    std::snprintf(colour, sizeof(colour), "[%d,%d,%d]", light.colour[0], light.colour[1], light.colour[2]);
    char range[32], power[32];
    std::snprintf(range, sizeof(range), "%.2f", static_cast<double>(light.range));
    std::snprintf(power, sizeof(power), "%.1f", static_cast<double>(light.power));
    list += Reply().U64("key", static_cast<uint64_t>(light.key)).Bool("film", i < films).Raw("position", place).Raw("colour", colour).Raw("range", range).Raw("power", power).Done();
  }
  list.push_back(']');
  size_t last = 0;
  const uint64_t drawn = lights::Drawn(&last);
  return Reply().Bool("ok", true).Raw("lights", list).U64("drawn_ticks", drawn).U64("drawn_last", last).Done();
}

// pose bones <actor> <file>: every bone of the actor's skeleton, a line each (plugin/poser.h Describe).
// pose names <actor> <name>[,<name>...]: which of them its skeleton has, and their numbers.
// pose record <actor> <file> <name>[,<name>...]: from now on where those bones are within the body, a line a tick after the
// film's frame (a bone's name, or # and its number); pose record off.
std::string PoseCommand(const Tokens& t) {
  const std::string usage = "usage: pose bones <actor> <file> | names <actor> <name>[,<name>...] | "
                            "record <actor> <file> <name>[,<name>...] | record off";
  std::string error;
  bool good = false;
  if (t.size() == 3 && t[1] == "record" && t[2] == "off") {
    if (!script_tick::Run([&] { good = poser::Record(natives::Entity{}, {}, {}, &error); }, 1500, &error) || !good) return protocol::Error(error);
    return Reply().Bool("ok", true).Done();
  }
  uint64_t item = 0;
  if (t.size() < 4 || !protocol::ParseU64(t[2], &item)) return protocol::Error(usage);
  actors::Actor found;
  if (!actors::Find(static_cast<int>(item), &found) || !found.there) return protocol::Error("no such actor in the game");
  std::vector<std::string> names;
  const std::string& list = t[1] == "record" ? t.back() : t[3];
  for (size_t at = 0; at <= list.size();) {
    const size_t end = std::min(list.find(',', at), list.size());
    if (end > at) names.push_back(list.substr(at, end - at));
    at = end + 1;
  }
  if (t[1] == "bones" && t.size() == 4) {
    std::string text;
    if (!script_tick::Run([&] { good = poser::Describe(found.ped, &text, &error); }, 1500, &error) || !good) return protocol::Error(error);
    std::ofstream file(std::filesystem::u8path(t[3]), std::ios::binary | std::ios::trunc);
    if (!(file << text)) return protocol::Error("the file could not be written");
    return Reply().Bool("ok", true).Done();
  }
  if (t[1] == "names" && t.size() == 4) {
    std::string has;
    if (!script_tick::Run([&] {
          for (const std::string& name : names) {
            std::string none;
            const int number = bones::IndexOf(found.ped, name, &none);
            if (number >= 0) has += (has.empty() ? "" : " ") + name + "=" + std::to_string(number);
          }
        }, 1500, &error)) {
      return protocol::Error(error);
    }
    return Reply().Bool("ok", true).Str("has", has).Done();
  }
  if (t[1] == "record" && t.size() == 5 && !names.empty()) {
    if (!script_tick::Run([&] { good = poser::Record(found.ped, t[3], names, &error); }, 1500, &error) || !good) return protocol::Error(error);
    return Reply().Bool("ok", true).Done();
  }
  return protocol::Error(usage);
}

// the walker (plugin/walker.h) on one of the cast's peds (`actor list`), by hand: a path it walks, and
// how the walk goes.
// anim: the game's clip player (plugin/clip_player.h). `anim exists|load|clips <dictionary>`, `anim play <actor>
// <dictionary> <clip> [loop] [rate <r>] [flags <hex>]`, `anim stop <actor>`. A dictionary is its name, or #<hex hash>.
std::string AnimCommand(const Tokens& t) {
  const std::string usage = "usage: anim exists|load|clips <dictionary> | play <actor> <dictionary> <clip> [loop] [rate <r>] "
                            "[flags <hex>] | stop <actor> | ways|heights|floors <actor>[,<actor>...] <first> <count> [<ticks>]";
  if (t.size() < 3) return protocol::Error(usage);
  // anim ways: where performances <first> and on carry a body over the ground, measured on these actors where they stand
  // (plugin/clip_ways.h). anim heights: how far over or under their marks they are in the middle of each; anim floors:
  // how high the lower foot is through each. 20 seconds of it
  // at the most: `next` says where to go on.
  if (t[1] == "ways" || t[1] == "heights" || t[1] == "floors") {
    uint64_t first = 0, count = 0, ticks = 7;
    std::vector<uint64_t> bodies;
    for (size_t at = 0; at < t[2].size();) {
      const size_t end = std::min(t[2].find(',', at), t[2].size());
      uint64_t id = 0;
      if (!protocol::ParseU64(t[2].substr(at, end - at), &id)) return protocol::Error(usage);
      bodies.push_back(id);
      at = end + 1;
    }
    if (t.size() < 5 || t.size() > 6 || bodies.empty() || !protocol::ParseU64(t[3], &first) || !protocol::ParseU64(t[4], &count) ||
        (t.size() == 6 && !protocol::ParseU64(t[5], &ticks))) {
      return protocol::Error(usage);
    }
    const clip_ways::What what = t[1] == "ways" ? clip_ways::What::Ways : t[1] == "heights" ? clip_ways::What::Heights : clip_ways::What::Floors;
    clip_ways::Measured measured;
    std::string trouble;
    if (!clip_ways::Measure(what, bodies, first, count, static_cast<int>(ticks), 20000, &measured, &trouble)) return protocol::Error(trouble);
    const auto list = [](const std::vector<std::string>& lines) {
      std::string text;
      for (const std::string& line : lines) text += line + "\n";
      return text;
    };
    return Reply().Bool("ok", true).U64("next", measured.next).U64("looked_at", measured.looked_at)
        .Str("ways", list(measured.lines)).Str("missing", list(measured.missing)).Done();
  }
  const auto hash_of = [](const std::string& word) -> uint32_t {
    if (!word.empty() && word[0] == '#') return static_cast<uint32_t>(std::strtoul(word.c_str() + 1, nullptr, 16));
    return clip_player::Joaat(word);
  };
  std::string error;
  if (t.size() == 3 && t[1] == "unload") {
    const uint32_t dict = hash_of(t[2]);
    if (!script_tick::Run([&] { clip_player::RemoveDict(dict); }, 1500, &error)) return protocol::Error(error);
    return Reply().Bool("ok", true).Done();
  }
  if (t.size() == 3 && (t[1] == "exists" || t[1] == "load")) {
    const uint32_t dict = hash_of(t[2]);
    bool exists = false, loaded = false;
    if (!script_tick::Run([&] {
          exists = clip_player::DictExists(dict);
          if (exists && t[1] == "load") clip_player::RequestDict(dict);
          loaded = exists && clip_player::DictLoaded(dict);
        }, 1500, &error)) {
      return protocol::Error(error);
    }
    return Reply().Bool("ok", true).Addr("hash", dict).Bool("exists", exists).Bool("loaded", loaded).Done();
  }
  if (t.size() == 3 && t[1] == "clips") {
    std::vector<clip_player::ClipName> clips;
    if (!clip_player::ClipsOf(hash_of(t[2]), &clips, &error)) return protocol::Error(error);
    std::string list = "[";
    for (const clip_player::ClipName& clip : clips) {
      if (list.size() > 1) list.push_back(',');
      char seconds[32];
      std::snprintf(seconds, sizeof seconds, "%.3f", clip.seconds);
      list += Reply().Addr("hash", clip.hash).Str("name", clip.name).Raw("seconds", seconds).Done();
    }
    list.push_back(']');
    return Reply().Bool("ok", true).U64("count", clips.size()).Raw("clips", list).Done();
  }
  uint64_t item = 0;
  // anim face <actor> <dictionary> <clip> [phase|rate|in|out|for|strength|channel|priority <number>]...: a face clip by hand.
  if (t.size() >= 5 && t[1] == "face" && protocol::ParseU64(t[2], &item)) {
    actors::Actor found;
    if (!actors::Find(static_cast<int>(item), &found) || !found.there) return protocol::Error("no such actor in the game");
    faces::Show show;
    show.dict = hash_of(t[3]);
    show.clip = hash_of(t[4]);
    for (size_t i = 5; i + 1 < t.size(); i += 2) {
      const float value = static_cast<float>(std::atof(t[i + 1].c_str()));
      if (t[i] == "phase") show.phase = value;
      else if (t[i] == "rate") show.rate = value;
      else if (t[i] == "in") show.blend_in = value;
      else if (t[i] == "out") show.blend_out = value;
      else if (t[i] == "for") show.seconds = value;
      else if (t[i] == "strength") show.strength = value;
      else if (t[i] == "channel") show.channel = static_cast<int>(value);
      else if (t[i] == "priority") show.priority = static_cast<int>(value);
      else return protocol::Error(usage);
    }
    bool shown = false;
    if (!script_tick::Run([&] { shown = faces::Put(found.ped, show, &error); }, 1500, &error) || !shown) return protocol::Error(error);
    return Reply().Bool("ok", true).Done();
  }
  if (t.size() == 5 && t[1] == "state" && protocol::ParseU64(t[2], &item)) {
    actors::Actor found;
    if (!actors::Find(item, &found) || !found.there) return protocol::Error("no such actor in the game");
    const uint32_t dict = hash_of(t[3]), clip = hash_of(t[4]);
    int status = -1;
    bool playing = false, frozen = false;
    if (!script_tick::Run([&] {
          status = natives::Call(0x79CD772A880E4147ull, natives::Args().E(found.ped).I(151).B(false)).Int();
          playing = natives::Call(0x593B6EB7211B62A3ull, natives::Args().E(found.ped).I(static_cast<int32_t>(dict))
                                                             .I(static_cast<int32_t>(clip)).I(1)).Bool();
        }, 1500, &error)) {
      return protocol::Error(error);
    }
    (void)frozen;
    return Reply().Bool("ok", true).U64("task_151", static_cast<uint64_t>(status)).Bool("playing", playing).Done();
  }
  if (t.size() >= 3 && (t[1] == "play" || t[1] == "stop") && protocol::ParseU64(t[2], &item)) {
    actors::Actor found;
    if (!actors::Find(static_cast<int>(item), &found) || !found.there) return protocol::Error("no such actor in the game");
    if (t[1] == "stop") {
      if (t.size() != 3) return protocol::Error(usage);
      if (!script_tick::Run([&] { natives::Call(0xE9500D321E10C3EDull, natives::Args().E(found.ped).B(true).B(false)); },
                            1500, &error)) {
        return protocol::Error(error);
      }
      return Reply().Bool("ok", true).Done();
    }
    if (t.size() < 5) return protocol::Error(usage);
    clip_player::ClipAsk ask;
    ask.dict = hash_of(t[3]);
    ask.clip = hash_of(t[4]);
    for (size_t i = 5; i < t.size(); ++i) {
      if (t[i] == "loop") {
        ask.flags |= clip_player::kLoops;
      } else if (t[i] == "rate" && i + 1 < t.size()) {
        ask.rate = static_cast<float>(std::atof(t[++i].c_str()));
      } else if (t[i] == "flags" && i + 1 < t.size()) {
        ask.flags = std::strtoull(t[++i].c_str(), nullptr, 16);
      } else if (t[i] == "flags2" && i + 1 < t.size()) {
        ask.flags2 = std::strtoull(t[++i].c_str(), nullptr, 16);
      } else if (t[i] == "flags3" && i + 1 < t.size()) {
        ask.flags3 = std::strtoull(t[++i].c_str(), nullptr, 16);
      } else if (t[i] == "filter" && i + 1 < t.size()) {
        ask.filter = static_cast<uint32_t>(std::strtoul(t[++i].c_str(), nullptr, 16));
      } else if (t[i] == "upper") {
        ask.flags2 |= clip_player::kSecondaryUpperFlags2;
        ask.flags3 |= clip_player::kSecondaryUpperFlags3;
        ask.filter = clip_player::kUpperBodyFilter;
        ask.blend_in = 0.18f;
        ask.blend_out = clip_player::kUpperBodyBlendOut;
      } else if (t[i] == "time" && i + 1 < t.size()) {
        ask.time_ms = std::atoi(t[++i].c_str());
      } else if (t[i] == "anchor" && i + 2 < t.size()) {
        // anchor <metres over the origin> <degrees added to the heading>: the clip starts at the actor's mark
        const float up = static_cast<float>(std::atof(t[i + 1].c_str()));
        const float turn = static_cast<float>(std::atof(t[i + 2].c_str()));
        const float feet[3] = {found.mark[0], found.mark[1] + found.feet_below + up, found.mark[2]};
        const natives::Vec3 at = game::ToGame(feet);
        const float rot = found.heading * 57.2957795f + turn;
        const float zero = 0.0f;
        uint32_t bits = 0;
        std::memcpy(&bits, &at.x, 4); ask.pokes.emplace_back(0x50, bits);
        std::memcpy(&bits, &at.y, 4); ask.pokes.emplace_back(0x54, bits);
        std::memcpy(&bits, &at.z, 4); ask.pokes.emplace_back(0x58, bits);
        std::memcpy(&bits, &zero, 4); ask.pokes.emplace_back(0x60, bits); ask.pokes.emplace_back(0x64, bits);
        std::memcpy(&bits, &rot, 4); ask.pokes.emplace_back(0x68, bits);
        i += 2;
      } else if (t[i] == "at" && i + 4 < t.size()) {
        // at <x> <y> <z> <degrees>: the clip starts there (the feet, the director's space), facing that heading
        float place[3];
        if (!ParseFloats(t, i + 1, place, 3)) return protocol::Error(usage);
        ask.anchored = true;
        place[1] += found.feet_below;
        const natives::Vec3 at = game::ToGame(place);
        ask.place[0] = at.x;
        ask.place[1] = at.y;
        ask.place[2] = at.z;
        ask.rotation[0] = 0;
        ask.rotation[1] = 0;
        ask.rotation[2] = static_cast<float>(std::atof(t[i + 4].c_str()));
        i += 4;
      } else if (t[i] == "poke" && i + 2 < t.size()) {
        const uint32_t offset = static_cast<uint32_t>(std::strtoul(t[i + 1].c_str(), nullptr, 16));
        const uint32_t value = static_cast<uint32_t>(std::strtoul(t[i + 2].c_str(), nullptr, 16));
        ask.pokes.emplace_back(offset, value);
        i += 2;
      } else {
        return protocol::Error(usage);
      }
    }
    bool loaded = false, played = false;
    if (!script_tick::Run([&] {
          loaded = clip_player::DictLoaded(ask.dict);
          if (!loaded) {
            clip_player::RequestDict(ask.dict);
            return;
          }
          game::Freeze(found.ped, false);
          played = clip_player::Play(found.ped, ask, &error);
        }, 1500, &error)) {
      return protocol::Error(error);
    }
    if (!loaded) return protocol::Error("the dictionary is loading: ask again");
    if (!played) return protocol::Error(error);
    log::Line("clip: actor %d plays %08X/%08X flags %llX rate %.2f", static_cast<int>(item), ask.dict, ask.clip,
              static_cast<unsigned long long>(ask.flags), ask.rate);
    return Reply().Bool("ok", true).Addr("dict", ask.dict).Addr("clip", ask.clip).Done();
  }
  return protocol::Error(usage);
}

std::string WalkCommand(const Tokens& t) {
  const auto Num = [](float value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.3f", static_cast<double>(value));
    return std::string(text);
  };
  const std::string usage = "usage: walk [state] | go <actor> walk|run [pace] <x> <y> <z> [<x> <y> <z>...] | halt <actor> | keep on|off | trace <actor> <s> | "
                            "speed <actor> <metres a second> | jump <actor> [loose|clear|step]";
  uint64_t actor = 0;
  // walk jump: the game's jump for an actor's ped where it is, measured for 1.8 s: when the game first had it
  // jumping, when that ended, and how high it rose. `loose`: unfrozen first; `clear`: and its tasks cleared a
  // tick before; `step`: and sent a metre on (the game's go-to at a walk) a third of a second before.
  if ((t.size() == 3 || t.size() == 4) && t[1] == "jump" && protocol::ParseU64(t[2], &actor)) {
    actors::Actor found;
    if (!actors::Find(actor, &found) || !found.there) return protocol::Error("no such actor in the game");
    const std::string how = t.size() == 4 ? t[3] : "";
    const bool loose = !how.empty();
    if (loose && how != "loose" && how != "clear" && how != "step") return protocol::Error(usage);
    std::string error;
    if (how == "clear" || how == "step") {
      if (!script_tick::Run([&] {
            game::Freeze(found.ped, false);
            natives::Call(0xE9500D321E10C3EDull, natives::Args().E(found.ped).B(true).B(false));   // CLEAR_PED_TASKS, as the walker
            if (how == "step") {
              const float ahead[3] = {found.position[0] - std::sin(found.heading), found.position[1],
                                      found.position[2] - std::cos(found.heading)};
              walker::Go(actor, {WalkPoint{ahead[0], ahead[1], ahead[2]}}, 1.2f,
                         WalkPoint{found.position[0], found.position[1], found.position[2]}, found.heading);
            }
          }, 1500, &error)) {
        return protocol::Error(error);
      }
      Sleep(how == "step" ? 700 : 50);
    }
    float base = found.position[1];
    const auto height = [&](float* y) {
      float place[3] = {};
      float heading = 0;
      if (game::Where(found.ped, place, &heading)) *y = place[1];
    };
    if (!script_tick::Run([&] {
          if (loose) game::Freeze(found.ped, false);
          height(&base);
          if (how == "step") {
            walker::Jump(actor);   // as a take's jump is played
          } else {
            game::Jump(found.ped);
          }
        }, 1500, &error)) {
      return protocol::Error(error);
    }
    float seen = -1, ended = -1, rose = 0;
    const ULONGLONG from = GetTickCount64();
    while (GetTickCount64() - from < 1800) {
      bool in = false;
      float y = base;
      if (!script_tick::Run([&] {
            in = game::Jumping(found.ped);
            height(&y);
          }, 1500, &error)) {
        break;
      }
      const float at = static_cast<float>(GetTickCount64() - from) / 1000.0f;
      if (in && seen < 0) seen = at;
      if (!in && seen >= 0 && ended < 0) ended = at;
      rose = std::max(rose, y - base);
    }
    return Reply().Bool("ok", true).Raw("seen_after", Num(seen)).Raw("ended_after", Num(ended)).Raw("rose", Num(rose)).Done();
  }
  if (t.size() >= 6 && t[1] == "go" && protocol::ParseU64(t[2], &actor)) {
    Gait gait = Gait::Walk;
    if (!GaitFromName(t[3], &gait)) return protocol::Error(usage);
    size_t at = 4;
    float pace = 1.0f;
    if ((t.size() - at) % 3 == 1) {
      if (!ParseNumber(t[at], &pace)) return protocol::Error(usage);
      ++at;
    }
    if (t.size() <= at || (t.size() - at) % 3 != 0) return protocol::Error(usage);
    std::vector<WalkPoint> points;
    for (; at + 2 < t.size(); at += 3) {
      float p[3];
      if (!ParseFloats(t, at, p, 3)) return protocol::Error(usage);
      points.push_back({p[0], p[1], p[2]});
    }
    actors::Actor found;
    if (!actors::Find(actor, &found) || !found.there) return protocol::Error("no such actor in the game");
    // From where it stands, as it faces: the walker's own clock and metres are the measure.
    walker::Go(actor, std::move(points), MeasuredGaits()[gait].speed * ClampedPace(pace),
               WalkPoint{found.position[0], found.position[1], found.position[2]}, found.heading);
  } else if (t.size() == 3 && t[1] == "halt" && protocol::ParseU64(t[2], &actor)) {
    walker::Halt(actor);
  } else if (t.size() == 3 && t[1] == "keep" && (t[2] == "on" || t[2] == "off")) {
    walker::Keep(t[2] == "on");
  } else if (t.size() == 4 && t[1] == "trace" && protocol::ParseU64(t[2], &actor)) {
    float seconds = 0;
    if (!ParseNumber(t[3], &seconds)) return protocol::Error(usage);
    walker::Trace(actor, seconds);
  } else if (t.size() == 4 && t[1] == "speed" && protocol::ParseU64(t[2], &actor)) {
    float speed = 0;
    if (!ParseNumber(t[3], &speed) || !(speed > 0)) return protocol::Error(usage);
    walker::Steer(actor, -1.0f, speed);
  } else if (!(t.size() == 1 || (t.size() == 2 && t[1] == "state"))) {
    return protocol::Error(usage);
  }
  std::string list = "[";
  for (const walker::State& state : walker::States()) {
    if (list.size() > 1) list.push_back(',');
    list += Reply()
                .U64("actor", state.actor)
                .Raw("speed_asked", Num(state.speed_asked))
                .Raw("ratio", Num(state.ratio))
                .Raw("pace", Num(state.pace))
                .U64("points", state.points)
                .U64("next", state.next)
                .Raw("to_go", Num(state.to_go))
                .Raw("gone", Num(state.gone))
                .Raw("along", Num(state.along))
                .Raw("wanted", Num(state.wanted))
                .Raw("worst", Num(state.worst))
                .Raw("speed", Num(state.speed))
                .Raw("seconds", Num(state.seconds))
                .Raw("moved_after", Num(state.moved_after))
                .Raw("arrived_after", Num(state.arrived_after))
                .Bool("gave_up", state.gave_up)
                .Raw("stand_at", Number(state.stand_at))
                .Bool("held", state.held)
                .U64("retold", static_cast<uint64_t>(state.retold))
                .U64("jumps", static_cast<uint64_t>(state.jumps))
                .Bool("jumping", state.jumping)
                .Raw("rate", Num(state.rate))
                .Raw("push", Num(state.push))
                .Raw("facing", Num(state.facing))
                .Raw("kept", Num(state.kept))
                .Done();
  }
  list.push_back(']');
  return Reply().Bool("ok", true).Bool("keep", walker::Keeps()).Raw("walks", list).Done();
}

std::string ArmsCommand(const Tokens& t) {
  if (t.size() >= 2 && t[1] == "list") {
    const std::vector<std::string>& all = arms::List();
    std::string words;
    for (size_t i = 2; i < t.size(); ++i) words += (i > 2 ? " " : "") + t[i];
    std::string list = "[";
    if (words.empty()) {
      for (const std::string& path : all) list += (list.size() > 1 ? "," : "") + ("\"" + protocol::Escape(path) + "\"");
    } else if (const int found = FindWeapon(all, words); found >= 0) {
      list += "\"" + protocol::Escape(all[static_cast<size_t>(found)]) + "\"";
    }
    list.push_back(']');
    return Reply().Bool("ok", true).U64("count", static_cast<uint64_t>(all.size())).Raw("weapons", list).Done();
  }
  if (!(t.size() == 1 || (t.size() == 2 && t[1] == "state"))) return protocol::Error("usage: arms [state] | arms list [words]");
  std::string list = "[";
  for (const arms::Arm& arm : arms::State()) {
    char wish[16], held[16];
    std::snprintf(wish, sizeof(wish), "0x%08X", arm.wish);
    std::snprintf(held, sizeof(held), "0x%08X", arm.held);
    if (list.size() > 1) list.push_back(',');
    list += Reply()
                .Raw("actor", std::to_string(arm.key))
                .Str("wish", wish)
                .Str("held", held)
                .Raw("gives", std::to_string(arm.gives))
                .Str("problem", arm.problem)
                .Done();
  }
  list.push_back(']');
  return Reply().Bool("ok", true).Raw("parts", list).Done();
}

// parity [state] | start <file> <metres> <every ms> [<x> <y> <z>] | stop: writes down everybody, every vehicle and every object
// round a place or round the camera on the picture, for comparing a cutscene with the film of it (plugin/parity.h).
std::string ParityCommand(const Tokens& t) {
  const std::string usage = "usage: parity [state] | parity start <file> <metres> <every ms> [<x> <y> <z>] | parity stop";
  if (t.size() >= 2 && t[1] == "start") {
    float metres = 0, every = 0, place[3] = {};
    if ((t.size() != 5 && t.size() != 8) || !ParseNumber(t[3], &metres) || !ParseNumber(t[4], &every) || metres <= 0 || every <= 0) return protocol::Error(usage);
    for (size_t i = 5; i < t.size(); ++i) {
      if (!ParseNumber(t[i], &place[i - 5])) return protocol::Error(usage);
    }
    std::string error;
    if (!parity::Start(t[2], metres, static_cast<uint32_t>(every), t.size() == 8 ? place : nullptr, &error)) return protocol::Error(error);
  } else if (t.size() == 2 && t[1] == "stop") {
    parity::Stop();
  } else if (!(t.size() == 1 || (t.size() == 2 && t[1] == "state"))) {
    return protocol::Error(usage);
  }
  const parity::State s = parity::Get();
  return Reply()
      .Bool("ok", true)
      .Bool("on", s.on)
      .Str("file", s.file)
      .U64("lines", s.lines)
      .U64("people", s.people)
      .U64("vehicles", s.vehicles)
      .U64("objects", s.objects)
      .Raw("cost_ms", Number(static_cast<float>(s.cost_ms)))
      .Str("problem", s.problem)
      .U64("now_ms", s.now_ms)
      .Done();
}

// police [state] | clear | ignore on|off: the stars kept while the director's camera is on (plugin/hunt.h), and whether nobody
// goes after the character during a recording (Settings::ignore_while_recording).
std::string PoliceCommand(const Tokens& t) {
  if (t.size() == 3 && t[1] == "ignore" && (t[2] == "on" || t[2] == "off")) {
    Settings next = keys::Get();
    next.ignore_while_recording = t[2] == "on";
    std::string error;
    if (!keys::Set(next, &error)) return protocol::Error(error);
  } else if (t.size() == 2 && t[1] == "clear") {
    hunt::Forget();
  } else if (!(t.size() == 1 || (t.size() == 2 && t[1] == "state"))) {
    return protocol::Error("usage: police [state] | clear | ignore on|off");
  }
  const hunt::State s = hunt::Get();
  return Reply()
      .Bool("ok", true)
      .Bool("held", s.held)
      .Bool("ignored", s.ignored)
      .U64("stars_kept", static_cast<uint64_t>(s.stars))
      .U64("fighters_kept", static_cast<uint64_t>(s.fighters))
      .Bool("ignore_while_recording", keys::Get().ignore_while_recording)
      .Done();
}

// mission [state] | hold | run | list [story|side] [filter] | start <id|0xhash> [cp_idx|0xcp] [keep=0|1] [flow=0|1] |
//         jump <0xcp> | stop
std::string MissionCommand(const Context& context, const Tokens& t) {
  const std::string usage =
      "usage: mission [state] | hold | run | list [story|side] [filter] | "
      "start <id|0xhash> [cp_idx|0xcp] [keep=0|1] [flow=0|1] | jump <0xcp> | stop | autosave | skip_intro | flow";
  const auto load_catalog = [&context]() -> const std::vector<MissionEntry>& {
    static const std::vector<MissionEntry> kAll = [&] {
      return context.self ? ParseMissions(LoadTextResource(context.self, L"MISSIONS")) : std::vector<MissionEntry>{};
    }();
    return kAll;
  };
  const auto hex32 = [](uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08X", v);
    return std::string(buf);
  };

  if (t.size() >= 2 && t[1] == "list") {
    const std::vector<MissionEntry>& all = load_catalog();
    const std::string kind_f = t.size() >= 3 ? t[2] : "";
    std::string filter = t.size() >= 4 ? t[3] : "";
    for (char& c : filter) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    std::string arr = "[";
    size_t shown = 0;
    for (const MissionEntry& m : all) {
      if (kind_f == "story" && m.kind != MissionKind::Story) continue;
      if (kind_f == "side" && m.kind != MissionKind::Side) continue;
      if (!filter.empty()) {
        std::string hay = m.id + " " + m.name + " " + m.chapter;
        for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (hay.find(filter) == std::string::npos) continue;
      }
      if (arr.size() > 1) arr.push_back(',');
      arr += Reply()
                 .Str("id", m.id)
                 .Str("kind", m.kind == MissionKind::Story ? "story" : "side")
                 .Str("name", m.name)
                 .Str("script", hex32(m.script_hash))
                 .Str("flow", hex32(m.flow_node))
                 .U64("checkpoints", m.checkpoints.size())
                 .Done();
      ++shown;
    }
    arr.push_back(']');
    return Reply().Bool("ok", true).U64("count", shown).Raw("missions", arr).Done();
  }

  if (t.size() >= 3 && t[1] == "start") {
    const std::vector<MissionEntry>& all = load_catalog();
    const MissionEntry* found = FindMission(all, t[2]);
    if (!found) return protocol::Error("mission not found: " + t[2]);
    int cp_index = 0;
    uint32_t cp_override = 0;
    bool keep_outfits = false;
    bool force_flow = false;
    for (size_t i = 3; i < t.size(); ++i) {
      const std::string& arg = t[i];
      if (arg == "keep=1" || arg == "keep") {
        keep_outfits = true;
      } else if (arg == "keep=0") {
        keep_outfits = false;
      } else if (arg == "flow=1" || arg == "flow") {
        force_flow = true;
      } else if (arg == "flow=0") {
        force_flow = false;
      } else if (arg.size() > 2 && arg[0] == '0' && (arg[1] == 'x' || arg[1] == 'X')) {
        uint64_t v = 0;
        if (!protocol::ParseU64(arg, &v) || v > 0xFFFFFFFFull) return protocol::Error("bad checkpoint hash: " + arg);
        cp_override = static_cast<uint32_t>(v);
      } else {
        uint64_t idx = 0;
        if (!protocol::ParseU64(arg, &idx) || idx > 1000) return protocol::Error("bad checkpoint index: " + arg);
        cp_index = static_cast<int>(idx);
      }
    }
    std::string err;
    if (!mission_launcher::Start(*found, cp_index, keep_outfits, &err, cp_override, force_flow)) {
      return protocol::Error(err);
    }
  } else if (t.size() == 3 && t[1] == "jump") {
    uint64_t cp = 0;
    if (!protocol::ParseU64(t[2], &cp) || !cp || cp > 0xFFFFFFFFull) {
      return protocol::Error("bad checkpoint hash: " + t[2]);
    }
    std::string err;
    if (!mission_launcher::JumpCheckpoint(static_cast<uint32_t>(cp), &err)) return protocol::Error(err);
  } else if (t.size() == 2 && t[1] == "stop") {
    std::string err;
    mission_launcher::Stop(&err);
  } else if (t.size() == 2 && t[1] == "autosave") {
    std::string err;
    if (!mission_launcher::AutoSave(&err)) return protocol::Error(err);
  } else if (t.size() == 2 && t[1] == "skip_intro") {
    std::string err;
    if (!mission_launcher::SkipIntro(&err)) return protocol::Error(err);
  } else if (t.size() == 2 && t[1] == "flow") {
    std::vector<uint32_t> active;
    std::string err;
    if (!mission_launcher::FlowActiveNodes(&active, &err)) return protocol::Error(err);
    std::string arr = "[";
    for (size_t i = 0; i < active.size(); ++i) {
      if (i > 0) arr.push_back(',');
      arr += "\"" + hex32(active[i]) + "\"";
    }
    arr.push_back(']');
    return Reply().Bool("ok", true).U64("count", active.size()).Raw("active", arr).Done();
  } else if (t.size() == 2 && (t[1] == "hold" || t[1] == "run")) {
    Settings next = keys::Get();
    next.hold_mission = t[1] == "hold";
    std::string error;
    if (!keys::Set(next, &error)) return protocol::Error(error);
  } else if (!(t.size() == 1 || (t.size() == 2 && t[1] == "state"))) {
    return protocol::Error(usage);
  }

  const mission::State s = mission::Get();
  const mission_launcher::State l = mission_launcher::Get();
  const std::string launcher_json =
      Reply()
          .Bool("hook", l.hook_installed)
          .Bool("veto", l.veto_installed)
          .Bool("donor_ready", l.donor_ready)
          .Bool("mission_flag", l.mission_flag)
          .Str("phase", l.phase_name)
          .Str("mission_id", l.mission_id)
          .Str("mission_name", l.mission_name)
          .Str("target_script", hex32(l.target_script))
          .Str("target_checkpoint", hex32(l.target_checkpoint))
          .Str("active_script", hex32(l.active_script))
          .U64("active_tid", l.active_tid)
          .Str("live_checkpoint", hex32(l.live_checkpoint))
          .U64("service_id", l.service_id)
          .Str("hub_donor", hex32(l.hub_donor))
          .Str("live_scene", l.live_scene)
          .Bool("keep_outfits", l.keep_outfits)
          .Bool("outfit_restored", l.outfit_restored)
          .Str("backup_dir", l.backup_dir)
          .Str("detail", l.detail)
          .Done();
  return Reply()
      .Bool("ok", true)
      .Bool("can", s.can)
      .Bool("wish", keys::Get().hold_mission)
      .Bool("held", s.held)
      .U64("thread", static_cast<uint64_t>(s.thread))
      .Str("script", hex32(s.script))
      .U64("ended", s.ended)
      .U64("refused", s.refused)
      .Str("problem", s.problem)
      .Raw("launcher", launcher_json)
      .Done();
}

// cinematic [state] | list [story|side] [filter] | open <id|mission> [cp_idx] [rerecord] [keep=0|1] [max=<s>] [parity=<file>] | cancel
std::string CinematicCommand(const Context& context, const Tokens& t) {
  const std::string usage =
      "usage: cinematic [state] | list [story|side] [filter] | "
      "open <id|mission> [cp_idx] [rerecord] [keep=0|1] [max=<s>] [parity=<file>] | cancel";
  const auto load_missions = [&context]() -> const std::vector<MissionEntry>& {
    static const std::vector<MissionEntry> kAll = [&] {
      return context.self ? ParseMissions(LoadTextResource(context.self, L"MISSIONS")) : std::vector<MissionEntry>{};
    }();
    return kAll;
  };
  const auto load_cinematics = [&]() -> const std::vector<CinematicEntry>& {
    static const std::vector<CinematicEntry> kCins = ExtractCinematics(load_missions());
    return kCins;
  };
  const auto hex32 = [](uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08X", v);
    return std::string(buf);
  };

  if (t.size() >= 2 && t[1] == "list") {
    const std::vector<CinematicEntry>& all = load_cinematics();
    const std::string kind_f = t.size() >= 3 ? t[2] : "";
    std::string filter = t.size() >= 4 ? t[3] : "";
    for (char& c : filter) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    std::string arr = "[";
    size_t shown = 0;
    for (const CinematicEntry& c : all) {
      if (kind_f == "story" && c.kind != MissionKind::Story) continue;
      if (kind_f == "side" && c.kind != MissionKind::Side) continue;
      if (!filter.empty()) {
        std::string hay = c.id + " " + c.mission_name + " " + c.checkpoint_name + " " + c.chapter;
        for (char& ch : hay) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (hay.find(filter) == std::string::npos) continue;
      }
      if (arr.size() > 1) arr.push_back(',');
      arr += Reply()
                 .Str("id", c.id)
                 .Str("kind", c.kind == MissionKind::Story ? "story" : "side")
                 .Str("mission", c.mission_id)
                 .Str("name", c.mission_name)
                 .Str("beat", c.checkpoint_name)
                 .U64("cp", static_cast<uint64_t>(c.checkpoint_index))
                 .Str("cp_hash", hex32(c.checkpoint_hash))
                 .Str("scene", c.scene_name)
                 .Done();
      ++shown;
    }
    arr.push_back(']');
    return Reply().Bool("ok", true).U64("count", shown).Raw("cinematics", arr).Done();
  }

  if (t.size() >= 3 && t[1] == "open") {
    const std::vector<MissionEntry>& missions = load_missions();
    const std::vector<CinematicEntry>& cinematics = load_cinematics();
    const CinematicEntry* cin = FindCinematic(cinematics, t[2]);
    const MissionEntry* mission = cin ? FindMission(missions, cin->mission_id) : FindMission(missions, t[2]);
    if (!mission) return protocol::Error("cinematic or mission not found: " + t[2]);
    int cp_index = cin ? cin->checkpoint_index : 0;
    std::string scene_name = cin ? cin->scene_name : std::string();
    bool keep_outfits = true;
    bool rerecord = false;
    double max_s = 0.0;
    std::string parity_path;
    for (size_t i = 3; i < t.size(); ++i) {
      const std::string& arg = t[i];
      if (arg == "rerecord" || arg == "rerecord=1") {
        rerecord = true;
      } else if (arg == "rerecord=0") {
        rerecord = false;
      } else if (arg == "keep=1" || arg == "keep") {
        keep_outfits = true;
      } else if (arg == "keep=0") {
        keep_outfits = false;
      } else if (arg.rfind("parity=", 0) == 0) {
        parity_path = arg.substr(7);
      } else if (arg.rfind("max=", 0) == 0) {
        char* end = nullptr;
        const std::string num = arg.substr(4);
        const double v = std::strtod(num.c_str(), &end);
        if (end == num.c_str() || *end != '\0' || v <= 0.0) return protocol::Error("bad max seconds: " + arg);
        max_s = v;
      } else {
        uint64_t idx = 0;
        if (!protocol::ParseU64(arg, &idx) || idx > 1000) return protocol::Error("bad argument: " + arg);
        cp_index = static_cast<int>(idx);
        scene_name.clear();
      }
    }
    if (scene_name.empty()) {
      std::string beat = cp_index >= 0 && cp_index < static_cast<int>(mission->checkpoints.size())
                             ? mission->checkpoints[static_cast<size_t>(cp_index)].name
                             : "Checkpoint " + std::to_string(cp_index);
      scene_name = "Cinematics/" + SafeFileName(mission->name + " - " + beat + " " + std::to_string(cp_index));
    }
    std::string err;
    if (!cinematic_trigger::Open(*mission, cp_index, scene_name, keep_outfits, rerecord, parity_path, max_s, &err)) {
      return protocol::Error(err);
    }
  } else if (t.size() == 2 && t[1] == "cancel") {
    std::string err;
    if (!cinematic_trigger::Cancel(&err)) return protocol::Error(err);
  } else if (!(t.size() == 1 || (t.size() == 2 && t[1] == "state"))) {
    return protocol::Error(usage);
  }

  const cinematic_trigger::State s = cinematic_trigger::Get();
  char el_buf[32], rec_buf[32];
  std::snprintf(el_buf, sizeof(el_buf), "%.2f", s.elapsed_s);
  std::snprintf(rec_buf, sizeof(rec_buf), "%.2f", s.recorded_s);
  return Reply()
      .Bool("ok", true)
      .Bool("busy", s.busy)
      .Str("phase", s.phase_name)
      .Str("id", s.cinematic_id)
      .Str("mission_id", s.mission_id)
      .Str("name", s.name)
      .Str("scene", s.scene_name)
      .Str("saved_path", s.saved_path)
      .Str("parity_path", s.parity_path)
      .U64("cp", static_cast<uint64_t>(s.checkpoint_index))
      .Bool("cutscene_active", s.cutscene_active)
      .Raw("elapsed_s", el_buf)
      .Raw("recorded_s", rec_buf)
      .Str("detail", s.detail)
      .Done();
}

// retro [state] | on | off | config <duration_s> [memory_mb] [audio=0|1] | save [name]
std::string RetroCommand(const Context& context, const Tokens& t) {
  if (!context.build) return protocol::Error("retroactive recording requires the supported game build");
  const std::string sub = t.size() >= 2 ? t[1] : "state";
  if (sub == "on" || sub == "off") {
    Settings s = keys::Get();
    s.retro_recording.enabled = (sub == "on");
    std::string err;
    if (!keys::Set(s, &err)) return protocol::Error(err);
    return Reply().Bool("ok", true).Bool("enabled", s.retro_recording.enabled).Done();
  }
  if (sub == "config") {
    if (t.size() < 3) return protocol::Error("usage: retro config <duration_s> [memory_mb] [audio=0|1]");
    Settings s = keys::Get();
    uint64_t dur = 0;
    if (!protocol::ParseU64(t[2], &dur)) return protocol::Error("bad duration_s: " + t[2]);
    s.retro_recording.duration_s = static_cast<int>(dur);
    for (size_t i = 3; i < t.size(); ++i) {
      if (t[i].rfind("audio=", 0) == 0) {
        s.retro_recording.capture_audio = (t[i].substr(6) != "0");
      } else {
        uint64_t mb = 0;
        if (!protocol::ParseU64(t[i], &mb)) return protocol::Error("bad memory_mb: " + t[i]);
        s.retro_recording.memory_mb = static_cast<int>(mb);
      }
    }
    s.retro_recording = ClampRetroSettings(s.retro_recording);
    std::string err;
    if (!keys::Set(s, &err)) return protocol::Error(err);
    return Reply()
        .Bool("ok", true)
        .Bool("enabled", s.retro_recording.enabled)
        .U64("duration_s", static_cast<uint64_t>(s.retro_recording.duration_s))
        .U64("memory_mb", static_cast<uint64_t>(s.retro_recording.memory_mb))
        .Bool("capture_audio", s.retro_recording.capture_audio)
        .Done();
  }
  if (sub == "save") {
    std::string name;
    for (size_t i = 2; i < t.size(); ++i) {
      if (!name.empty()) name += ' ';
      name += t[i];
    }
    std::string queued, err;
    if (!retro_record::SaveAsync(name, &queued, &err)) return protocol::Error(err);
    return Reply().Bool("ok", true).Bool("queued", true).Str("name", queued).Done();
  }
  if (sub != "state") return protocol::Error("usage: retro [state] | on | off | config <duration_s> [memory_mb] [audio=0|1] | save [name]");
  const retro_record::State st = retro_record::Get();
  char buf_s[32], snap_ms[32], save_ms[32];
  std::snprintf(buf_s, sizeof(buf_s), "%.2f", st.buffered_s);
  std::snprintf(snap_ms, sizeof(snap_ms), "%.2f", st.last_snapshot_ms);
  std::snprintf(save_ms, sizeof(save_ms), "%.1f", st.last_save_ms);
  return Reply()
      .Bool("ok", true)
      .Bool("enabled", st.enabled)
      .Bool("active", st.active)
      .U64("duration_s", static_cast<uint64_t>(st.duration_s))
      .U64("memory_mb", static_cast<uint64_t>(st.memory_mb))
      .Bool("capture_audio", st.capture_audio)
      .Bool("audio_running", st.audio_running)
      .Raw("buffered_s", buf_s)
      .U64("segments", st.segments)
      .U64("scene_bytes", st.scene_bytes)
      .U64("body_bytes", st.body_bytes)
      .U64("audio_bytes", st.audio_bytes)
      .U64("total_bytes", st.total_bytes)
      .Bool("saving", st.saving)
      .U64("saves_completed", st.saves_completed)
      .Str("last_saved_path", st.last_saved_path)
      .Str("last_wav_path", st.last_wav_path)
      .Str("last_error", st.last_error)
      .Raw("last_snapshot_ms", snap_ms)
      .Raw("last_save_ms", save_ms)
      .Done();
}

// wind [state] | set <speed> <dir_deg> [gust_x] [gust_y] | clear
std::string WindCommand(const Context& context, const Tokens& t) {
  if (!context.build) return protocol::Error("wind requires the supported game build");
  const std::string sub = t.size() >= 2 ? t[1] : "state";
  if (sub == "clear") {
    wind::Restore();
    return Reply().Bool("ok", true).Bool("active", false).Done();
  }
  if (sub == "set") {
    if (t.size() < 4) return protocol::Error("usage: wind set <speed> <dir_deg> [gust_x] [gust_y]");
    const float speed = static_cast<float>(std::strtod(t[2].c_str(), nullptr));
    const float deg = static_cast<float>(std::strtod(t[3].c_str(), nullptr));
    const float gx = t.size() >= 5 ? static_cast<float>(std::strtod(t[4].c_str(), nullptr)) : 0.0f;
    const float gy = t.size() >= 6 ? static_cast<float>(std::strtod(t[5].c_str(), nullptr)) : 0.0f;
    WindNow w;
    if (!wind::ReadNow(&w)) w.time = 100.0f;
    const float rad = deg * 0.0174532925f;
    w.valid = true;
    w.speed = std::max(0.0f, speed);
    w.strength = std::clamp(w.speed / 12.0f, 0.0f, 2.0f);
    w.base_dir[0] = std::cos(rad);
    w.base_dir[1] = std::sin(rad);
    w.base_dir[2] = 0.0f;
    w.base_vel[0] = w.base_dir[0] * w.speed;
    w.base_vel[1] = w.base_dir[1] * w.speed;
    w.base_vel[2] = 0.0f;
    w.gust_vel[0] = gx;
    w.gust_vel[1] = gy;
    w.gust_vel[2] = 0.0f;
    w.smooth_vel[0] = w.base_vel[0] + gx;
    w.smooth_vel[1] = w.base_vel[1] + gy;
    w.smooth_vel[2] = 0.0f;
    if (!wind::Apply(w)) return protocol::Error("could not apply wind");
    return Reply().Bool("ok", true).Bool("active", true).Str("wind", WindText(w)).Done();
  }
  if (sub != "state") return protocol::Error("usage: wind [state] | set <speed> <dir_deg> [gust_x] [gust_y] | clear");
  const wind::State st = wind::Get();
  return Reply()
      .Bool("ok", true)
      .Bool("hooked", st.hooked)
      .Bool("active", st.active)
      .Bool("has_original", st.has_original)
      .U64("writes", st.writes)
      .Str("live", WindText(st.live))
      .Str("applied", WindText(st.applied))
      .Str("original", WindText(st.original))
      .Done();
}

// `veg [state|bend <number> <deg>|fix <number>]` — inspect & test recorded interactive vegetation.
std::string VegCommand(const std::vector<std::string>& t) {
  const std::string sub = t.size() >= 2 ? t[1] : "state";
  if (sub == "bend" && t.size() == 4) {
    uint64_t num = 0;
    float deg = 0;
    if (!protocol::ParseU64(t[2], &num) || !ParseNumber(t[3], &deg)) {
      return protocol::Error("usage: veg bend <number> <angle_deg>");
    }
    bool ok = false;
    std::string info, why;
    if (!script_tick::Run([&] { ok = vegetation::TestBend(static_cast<uint32_t>(num), deg, &info); }, 2500, &why)) {
      return protocol::Error(why);
    }
    return Reply().Bool("ok", ok).Str("info", info).Done();
  }
  if (sub == "fix" && t.size() == 3) {
    uint64_t num = 0;
    if (!protocol::ParseU64(t[2], &num)) return protocol::Error("usage: veg fix <number>");
    bool ok = false;
    std::string info, why;
    if (!script_tick::Run([&] { ok = vegetation::TestFix(static_cast<uint32_t>(num), &info); }, 2500, &why)) {
      return protocol::Error(why);
    }
    return Reply().Bool("ok", ok).Str("info", info).Done();
  }
  if (sub != "state") return protocol::Error("usage: veg [state] | bend <number> <angle_deg> | fix <number>");
  const vegetation::State st = vegetation::Get();
  return Reply()
      .Bool("ok", true)
      .Bool("recording", st.recording)
      .U64("rec_tracked", st.rec_tracked)
      .U64("rec_active", st.rec_active)
      .U64("live_applied", st.live_applied)
      .U64("restores", st.restores)
      .U64("damages", st.damages)
      .U64("poses_written", st.poses_written)
      .Done();
}

// `wheelfx [state|probe|test <surface> [wet]|clear]` — inspect & test surface-specific wheel FX & stains.
std::string WheelFxCommand(const std::vector<std::string>& t) {
  const std::string sub = t.size() >= 2 ? t[1] : "state";
  if (sub == "probe") {
    WheelSurface surface = WheelSurface::Asphalt;
    bool wet = false;
    uint32_t hash = 0;
    float at[3] = {};
    std::string why;
    if (!script_tick::Run([&] {
          if (game::Where(game::Player(), at, nullptr)) surface = wheel_fx::ProbeSurface(at, &wet, &hash);
        }, 2000, &why)) {
      return protocol::Error(why);
    }
    char hbuf[16];
    std::snprintf(hbuf, sizeof hbuf, "0x%08X", hash);
    return Reply()
        .Bool("ok", true)
        .Str("surface", WheelSurfaceName(surface))
        .Bool("wet", wet)
        .Str("material_hash", hbuf)
        .Str("ptfx", WheelPtfxForSurface(surface, false, wet))
        .Done();
  }
  if (sub == "test" && (t.size() == 3 || t.size() == 4)) {
    WheelSurface surface = WheelSurface::Asphalt;
    if (!ParseWheelSurface(t[2], &surface)) {
      return protocol::Error("surface must be asphalt|dirt|sand|grass|wet");
    }
    const bool wet = t.size() == 4 && (t[3] == "wet" || t[3] == "1" || t[3] == "true");
    bool ok = false;
    std::string info, why;
    if (!script_tick::Run([&] {
          float at[3] = {};
          if (game::Where(game::Player(), at, nullptr)) {
            at[2] += 2.2f;
            ok = wheel_fx::TestSurfaceEffect(surface, at, wet, &info);
          }
        }, 2500, &why)) {
      return protocol::Error(why);
    }
    return Reply().Bool("ok", ok).Str("info", info).Done();
  }
  if (sub == "clear") {
    std::string why;
    if (!script_tick::Run([&] { wheel_fx::ClearTestEffects(); }, 1500, &why)) return protocol::Error(why);
    return Reply().Bool("ok", true).Done();
  }
  if (sub != "state") return protocol::Error("usage: wheelfx [state] | probe | test <asphalt|dirt|sand|grass|wet> [wet] | clear");
  const wheel_fx::State st = wheel_fx::Get();
  return Reply()
      .Bool("ok", true)
      .Bool("recording", st.recording)
      .U64("rec_wheel_events", st.rec_wheel_events)
      .U64("active_emitters", st.active_emitters)
      .U64("active_decals", st.active_decals)
      .U64("decal_rewinds", st.decal_rewinds)
      .U64("ped_clears", st.ped_clears)
      .U64("legacy_fallbacks", st.legacy_fallbacks)
      .Done();
}

// scripts [state] | on | off | hold <hash> | free <hash> | exit <thread>: the game's script threads,
// the starts the gate saw, and the scripts it holds back.
// knob: the editor's knobs (the Camera, Look and World pages), by name. `knob` lists them,
// `knob <name> <value>` sets one. `knob key <channel> <frame> [value]` keys the shot's look at a
// frame (dof-focus, dof-blur, exposure, fade, brightness, sharpness, vignette, grain), or takes that
// key away.
std::string KnobCommand(const Tokens& t) {
  const std::string usage = "usage: knob | knob <name> <value> | knob key <channel> <frame> [value] | knob lut-file none|<path of a .cube file>";
  std::string error;
  if ((t.size() == 4 || t.size() == 5) && t[1] == "key") {
    uint64_t frame = 0;
    float value = 0;
    if (!protocol::ParseU64(t[3], &frame) || frame > 1000000) return protocol::Error(usage);
    if (t.size() == 5 && !ParseNumber(t[4], &value)) return protocol::Error(usage);
    if (!director::SetLookKey(t[2], static_cast<int>(frame), t.size() == 5 ? &value : nullptr, &error)) return protocol::Error(error);
  } else if (t.size() >= 3 && t[1] == "lut-file") {
    std::string file;
    for (size_t i = 2; i < t.size(); ++i) file += (i > 2 ? " " : "") + t[i];
    if (!director::SetLut(file == "none" ? "" : file, &error)) return protocol::Error(error);
  } else if (t.size() == 3) {
    float value = 0;
    if (!ParseNumber(t[2], &value)) return protocol::Error(usage);
    if (!director::SetKnob(t[1], value, &error)) return protocol::Error(error);
  } else if (t.size() != 1) {
    return protocol::Error(usage);
  }
  std::string list = "{";
  for (const director::KnobNow& knob : director::Knobs()) {
    if (list.size() > 1) list.push_back(',');
    list += "\"" + knob.name + "\":" + (knob.has ? Number(knob.value) : std::string("null"));
  }
  list.push_back('}');
  return Reply().Bool("ok", true).Raw("knobs", list).Done();
}

std::string ScriptsCommand(const Tokens& t) {
  const std::string usage = "usage: scripts [state] | on | off | hold <hash> | free <hash> | exit <thread>";
  const auto hex = [](uint32_t value) {
    char text[16];
    std::snprintf(text, sizeof(text), "0x%08X", value);
    return std::string(text);
  };
  std::string error;
  if (t.size() == 2 && t[1] == "on") {
    if (!script_gate::Install(&error)) return protocol::Error(error);
  } else if (t.size() == 2 && t[1] == "off") {
    if (!script_gate::Remove()) return protocol::Error("a call may still lead into the plugin");
  } else if (t.size() == 3 && (t[1] == "hold" || t[1] == "free")) {
    uint64_t hash = 0;
    if (!protocol::ParseU64(t[2], &hash) || !hash || hash > 0xFFFFFFFFull) return protocol::Error("the script's name hash is a 32-bit number");
    if (t[1] == "hold" && !script_gate::Install(&error)) return protocol::Error(error);
    if (!script_gate::Hold(static_cast<uint32_t>(hash), t[1] == "hold")) return protocol::Error("no more scripts can be held");
  } else if (t.size() == 3 && t[1] == "exit") {
    uint64_t thread = 0;
    if (!protocol::ParseU64(t[2], &thread) || !thread || thread > 0x7FFFFFFF) return protocol::Error("which thread?");
    if (!script_tick::Run([&] { script_gate::AskToExit(static_cast<int32_t>(thread)); }, 2000, &error)) return protocol::Error(error);
  } else if (!(t.size() == 1 || (t.size() == 2 && t[1] == "state"))) {
    return protocol::Error(usage);
  }
  std::vector<script_gate::Thread> threads;
  if (!script_tick::Run([&] { threads = script_gate::Threads(); }, 2000, &error)) return protocol::Error(error);
  const script_gate::State s = script_gate::Get();
  const uint64_t now = GetTickCount64();
  std::string list = "[";
  for (const auto& thread : threads) {
    if (list.size() > 1) list.push_back(',');
    list += Reply().U64("id", static_cast<uint64_t>(thread.id)).Str("hash", hex(thread.hash)).Bool("active", thread.active).Done();
  }
  list.push_back(']');
  std::string held = "[";
  for (const uint32_t hash : s.held) {
    if (held.size() > 1) held.push_back(',');
    held += "\"" + hex(hash) + "\"";
  }
  held.push_back(']');
  std::string starts = "[";
  for (const auto& start : s.last) {
    if (starts.size() > 1) starts.push_back(',');
    starts += Reply()
                  .Str("hash", hex(start.hash))
                  .U64("by", static_cast<uint64_t>(start.by_thread))
                  .U64("thread", start.result)
                  .Bool("refused", start.refused)
                  .Addr("a1", start.cells[1])
                  .Addr("a2", start.cells[2])
                  .Addr("a3", start.cells[3])
                  .U64("ago_ms", now - start.at)
                  .Done();
  }
  starts.push_back(']');
  return Reply()
      .Bool("ok", true)
      .Bool("gate", s.on)
      .Raw("threads", list)
      .Raw("held", held)
      .U64("starts", s.starts)
      .U64("refused", s.refused)
      .Raw("last", starts)
      .Done();
}

// place list [words] | place go <number|words> | place state: Go to a place (plugin/travel.h). The list is in the
// order the editor shows it, the presets first; a number is a place's in `place list` with no words.
std::string PlaceCommand(const Tokens& t) {
  const std::string usage = "usage: place list [words] | place go <number|words> | place state";
  const std::vector<Place>& places = travel::Places();
  std::vector<int> all(places.size());
  for (size_t i = 0; i < places.size(); ++i) all[i] = static_cast<int>(i);
  std::string typed;
  for (size_t i = 2; i < t.size(); ++i) typed += (typed.empty() ? "" : " ") + t[i];
  const auto listed = [&] {
    const std::vector<std::string> words = SearchWordsOf(typed);
    std::vector<int> found;
    for (const int i : all) {
      if (PlaceMatches(places[static_cast<size_t>(i)], words)) found.push_back(i);
    }
    return PlaceOrder(places, found, keys::Get().place_stars);
  };
  const auto entry = [&](int index, int number) {
    const Place& place = places[static_cast<size_t>(index)];
    const float at[2] = {place.x, place.z};
    return "{\"number\":" + std::to_string(number) + ",\"name\":\"" + protocol::Escape(place.name) + "\",\"area\":\"" +
           protocol::Escape(place.area) + "\",\"preset\":" + (place.preset ? "true" : "false") + ",\"at\":" + Floats(at, 2) + "}";
  };
  if (t.size() >= 2 && t[1] == "list") {
    const std::vector<int> order = listed();
    const std::vector<int> every = PlaceOrder(places, all, keys::Get().place_stars);
    std::string list = "[";
    for (size_t i = 0; i < order.size() && i < 40; ++i) {
      int number = 0;
      for (size_t k = 0; k < every.size(); ++k) {
        if (every[k] == order[i]) number = static_cast<int>(k) + 1;
      }
      list += (i ? "," : "") + entry(order[i], number);
    }
    list += "]";
    return Reply().Bool("ok", true).U64("places", places.size()).U64("found", order.size()).Raw("list", list).Done();
  }
  if (t.size() >= 3 && t[1] == "go") {
    int index = -1;
    char* end = nullptr;
    const long number = std::strtol(t[2].c_str(), &end, 10);
    if (t.size() == 3 && end != t[2].c_str() && *end == 0) {
      const std::vector<int> every = PlaceOrder(places, all, keys::Get().place_stars);
      if (number < 1 || number > static_cast<long>(every.size())) return protocol::Error("no place has that number");
      index = every[static_cast<size_t>(number - 1)];
    } else {
      const std::vector<int> order = listed();
      if (order.empty()) return protocol::Error("no place is called that");
      index = order.front();
    }
    std::string error;
    if (!director::GoToPlace(places[static_cast<size_t>(index)], &error)) return protocol::Error(error);
    return Reply().Bool("ok", true).Raw("place", entry(index, 0)).Done();
  }
  if (t.size() > 2 || (t.size() == 2 && t[1] != "state")) return protocol::Error(usage);
  const travel::State s = travel::Get();
  return Reply()
      .Bool("ok", true)
      .U64("places", places.size())
      .Bool("going", s.going)
      .Str("to", s.to)
      .U64("ended", s.ended)
      .Bool("there", s.ok)
      .Bool("water", s.water)
      .Raw("ground", Floats(&s.ground, 1))
      .U64("ms", static_cast<uint64_t>(std::max(0, s.ms)))
      .Str("said", s.said)
      .Done();
}

// --- C Actors (core/dress.h) ---------------------------------------------------------------------------------

// A plain woman for `cactor woman` (one of the people the store suggests); a plain man is ui::kCustomActorModel.
constexpr char kCustomActressModel[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";

// An item or a pack as data/wardrobe.txt writes it: up to eight hexadecimal digits, with or without 0x.
bool ParseHex32(const std::string& text, uint32_t* out) {
  std::string digits = text;
  if (digits.size() > 2 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) digits = digits.substr(2);
  if (digits.empty() || digits.size() > 8) return false;
  for (const char c : digits) {
    if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
  }
  *out = static_cast<uint32_t>(std::strtoul(digits.c_str(), nullptr, 16));
  return true;
}

std::string Hex32(uint32_t value) {
  char text[16];
  std::snprintf(text, sizeof(text), "%08X", value);
  return text;
}

const char* BodySexName(Sex sex) { return sex == Sex::Man ? "man" : sex == Sex::Woman ? "woman" : "any"; }

std::string StoreJson(const ui::StoreNow& s) {
  return Reply()
      .Bool("can", s.can)
      .Bool("at_store", s.at_store)
      .Bool("going", s.going)
      .U64("item", static_cast<uint64_t>(std::max(0, s.item)))
      .Str("name", s.name)
      .Str("note", s.note)
      .Done();
}

// The C Actor `item` as the film has it and as its ped wears it now (`dress <item> state`).
std::string DressReply(int item) {
  director::DressNow dress;
  std::string error;
  if (!director::DressOf(item, &dress, &error)) return protocol::Error(error);
  const WardrobePtr book = director::Wardrobe();
  const auto name_of = [&](uint32_t one, uint32_t pack) { return book ? ItemName(*book, one, pack) : "Item " + Hex32(one); };
  std::string listed = "[";
  for (const DressPiece& piece : dress.dress) {
    if (listed.size() > 1) listed += ",";
    listed += Reply().Str("item", Hex32(piece.item)).Str("pack", Hex32(piece.pack)).Str("name", name_of(piece.item, piece.pack)).Done();
  }
  listed += "]";
  std::string off = "[";
  for (const uint32_t one : dress.undress) {
    if (off.size() > 1) off += ",";
    off += Reply().Str("item", Hex32(one)).Str("name", name_of(one, 0)).Done();
  }
  off += "]";
  std::string why;
  const bool can = director::CanDress(&why);
  const ui::WardrobeNow none{};
  const ui::WardrobeNow& now = dress.now ? *dress.now : none;
  std::string worn = "[";
  for (const ui::WornPiece& piece : now.worn) {
    if (worn.size() > 1) worn += ",";
    worn += Reply()
                .Str("item", Hex32(piece.item))
                .Str("pack", Hex32(piece.pack))
                .Str("name", piece.name)
                .Raw("category", std::to_string(piece.category))
                .Bool("listed", piece.listed)
                .Bool("own", piece.own)
                .Bool("hair", piece.hair)
                .Done();
  }
  worn += "]";
  std::string given = "[";
  for (const uint64_t key : now.given_up) {
    if (given.size() > 1) given += ",";
    given += "\"" + Hex32(static_cast<uint32_t>(key)) + ":" + Hex32(static_cast<uint32_t>(key >> 32)) + "\"";
  }
  given += "]";
  return Reply()
      .Bool("ok", true)
      .U64("item", static_cast<uint64_t>(item))
      .Str("name", dress.name)
      .Bool("custom", dress.custom)
      .Str("kit", dress.kit)
      .U64("outfit", static_cast<uint64_t>(std::max(0, dress.outfit)))
      .Raw("dress", listed)
      .Raw("undress", off)
      .Bool("can_dress", can)
      .Str("why", can ? std::string() : why)
      .Bool("shown", dress.now != nullptr)
      .Bool("ready", now.ready)
      .Bool("busy", now.busy)
      .Str("note", now.note)
      .Str("sex", BodySexName(now.sex))
      .Bool("body", now.body)
      .U64("looks", static_cast<uint64_t>(std::max(0, now.looks)))
      .Str("lead", now.lead)
      .Raw("worn", worn)
      .Raw("given_up", given)
      .U64("pins", static_cast<uint64_t>(std::max(0, wardrobe::Pins())))
      .Raw("store", StoreJson(director::StoreState()))
      .Done();
}

// dress find <words...>: the first 30 garments whose name or colours hold every word, with their pieces.
// dress lead: what the character the person plays wears, as last read (only while the film has a C Actor).
// dress <item> state | wear <item hex>[:<pack hex>] [<pack hex>] | off <item hex> | on <item hex> | clear |
// frame body|head|top|legs|feet | custom on|off | like lead: a C Actor's clothes (core/dress.h) as the store's window
// changes them, each edit one undo step, and what its ped wears now. `off` takes a piece off the list, or one of its
// person's own look into what is taken off; `on` puts one of those back; `like lead` makes the list what the character
// wears. Items and packs as data/wardrobe.txt has them.
std::string DressCommand(const Tokens& t) {
  const std::string usage =
      "usage: dress find <words...> | dress lead | dress <item> state | wear <item hex>[:<pack hex>] [<pack hex>] | "
      "off <item hex> | on <item hex> | clear | frame body|head|top|legs|feet | custom on|off | like lead";
  if (t.size() == 2 && t[1] == "lead") {
    const director::LeadNow lead = director::LeadWears();
    std::string pieces = "[";
    for (const director::LeadNow::Piece& one : lead.pieces) {
      if (pieces.size() > 1) pieces += ",";
      pieces += Reply()
                    .Str("item", Hex32(one.item))
                    .Bool("known", one.known)
                    .Bool("hair", one.hair)
                    .Str("as", one.known ? Hex32(one.piece.item) + ":" + Hex32(one.piece.pack) : std::string())
                    .Str("name", one.name)
                    .Done();
    }
    pieces += "]";
    return Reply()
        .Bool("ok", true)
        .Str("name", lead.name)
        .Str("sex", lead.male == 1 ? "man" : lead.male == 0 ? "woman" : "any")
        .Raw("pieces", pieces)
        .Done();
  }
  if (t.size() >= 2 && t[1] == "find") {
    const WardrobePtr book = director::Wardrobe();
    if (!book) return protocol::Error("the plugin carries no wardrobe");
    GarmentFilter filter;
    for (size_t i = 2; i < t.size(); ++i) filter.search += (i > 2 ? " " : "") + t[i];
    const std::vector<int> found = FindGarments(*book, filter);
    static constexpr const char* kSexes[] = {"u", "m", "f"};
    static constexpr const char* kBuilds[] = {"r", "x", "b"};
    static constexpr const char* kSources[] = {"c", "s", "k", "n"};
    std::string list = "[";
    for (size_t i = 0; i < found.size() && i < 30; ++i) {
      const WardrobeGarment& garment = book->garments[static_cast<size_t>(found[i])];
      std::string pieces = "[";
      for (const int p : garment.pieces) {
        const WardrobePiece& piece = book->pieces[static_cast<size_t>(p)];
        if (pieces.size() > 1) pieces += ",";
        pieces += Reply()
                      .Str("item", Hex32(piece.item))
                      .Str("pack", Hex32(piece.pack))
                      .Str("variant", piece.variant)
                      .Str("source", kSources[static_cast<size_t>(piece.source)])
                      .Done();
      }
      pieces += "]";
      const bool has_category = garment.category >= 0 && static_cast<size_t>(garment.category) < book->categories.size();
      if (list.size() > 1) list += ",";
      list += Reply()
                  .U64("garment", static_cast<uint64_t>(found[i]))
                  .Str("category", has_category ? book->categories[static_cast<size_t>(garment.category)].key : std::string())
                  .Str("sex", kSexes[static_cast<size_t>(garment.sex)])
                  .Str("build", kBuilds[static_cast<size_t>(garment.build)])
                  .Str("name", garment.name)
                  .Raw("pieces", pieces)
                  .Done();
    }
    list += "]";
    return Reply().Bool("ok", true).U64("matching", found.size()).Raw("garments", list).Done();
  }
  uint64_t number = 0;
  if (t.size() < 3 || !protocol::ParseU64(t[1], &number) || number > 0x7FFFFFFFull) return protocol::Error(usage);
  const int item = static_cast<int>(number);
  const std::string& verb = t[2];
  std::string error;
  uint32_t piece = 0;
  if (verb == "state" && t.size() == 3) return DressReply(item);
  if (verb == "wear" && (t.size() == 4 || t.size() == 5)) {
    uint32_t pack = 0;
    const size_t colon = t[3].find(':');
    if (!ParseHex32(t[3].substr(0, colon), &piece) || (colon != std::string::npos && !ParseHex32(t[3].substr(colon + 1), &pack)) ||
        (t.size() == 5 && !ParseHex32(t[4], &pack))) {
      return protocol::Error(usage);
    }
    if (!director::WearPiece(item, piece, pack, &error)) return protocol::Error(error);
  } else if (verb == "off" && t.size() == 4) {
    if (!ParseHex32(t[3], &piece)) return protocol::Error(usage);
    if (!director::TakeOffPiece(item, piece, &error)) return protocol::Error(error);
  } else if (verb == "on" && t.size() == 4) {
    if (!ParseHex32(t[3], &piece)) return protocol::Error(usage);
    if (!director::PutBackPiece(item, piece, &error)) return protocol::Error(error);
  } else if (verb == "clear" && t.size() == 3) {
    if (!director::ClearDress(item, &error)) return protocol::Error(error);
  } else if (verb == "frame" && t.size() == 4) {
    DressView view = DressView::Body;
    if (t[3] == "head") {
      view = DressView::Head;
    } else if (t[3] == "top") {
      view = DressView::Top;
    } else if (t[3] == "legs") {
      view = DressView::Legs;
    } else if (t[3] == "feet") {
      view = DressView::Feet;
    } else if (t[3] != "body") {
      return protocol::Error(usage);
    }
    if (!director::FrameDress(item, view, &error)) return protocol::Error(error);
  } else if (verb == "custom" && t.size() == 4 && (t[3] == "on" || t[3] == "off")) {
    if (!director::SetCustom(item, t[3] == "on", &error)) return protocol::Error(error);
  } else if (verb == "like" && t.size() == 4 && t[3] == "lead") {
    if (!director::DressLikeLead(item, &error)) return protocol::Error(error);
  } else {
    return protocol::Error(usage);
  }
  return DressReply(item);
}

// store [state] | go <item> | back: the store a C Actor is dressed in (ui::Host::GoToStore): its ped and the camera go
// there, and back to the set.
std::string StoreCommand(const Tokens& t) {
  const std::string usage = "usage: store [state] | go <item> | back";
  std::string error;
  if (t.size() == 3 && t[1] == "go") {
    uint64_t number = 0;
    if (!protocol::ParseU64(t[2], &number) || number > 0x7FFFFFFFull) return protocol::Error(usage);
    if (!director::GoToStore(static_cast<int>(number), true, &error)) return protocol::Error(error);
  } else if (t.size() == 2 && t[1] == "back") {
    if (!director::GoToStore(0, false, &error)) return protocol::Error(error);
  } else if (t.size() > 2 || (t.size() == 2 && t[1] != "state")) {
    return protocol::Error(usage);
  }
  const ui::StoreNow s = director::StoreState();
  return Reply()
      .Bool("ok", true)
      .Bool("can", s.can)
      .Bool("at_store", s.at_store)
      .Bool("going", s.going)
      .U64("item", static_cast<uint64_t>(std::max(0, s.item)))
      .Str("name", s.name)
      .Str("note", s.note)
      .Done();
}

// cactor [man|woman] [model]: a new C Actor two metres in front of the camera, facing it, named "C Actor N"; its person
// a plain man (ui::kCustomActorModel), a plain woman, or the model named.
std::string CActorCommand(const Tokens& t) {
  const std::string usage = "usage: cactor [man|woman] [model]";
  std::string model = ui::kCustomActorModel;
  size_t at = 1;
  if (at < t.size() && (t[at] == "man" || t[at] == "woman")) {
    if (t[at] == "woman") model = kCustomActressModel;
    ++at;
  }
  if (at < t.size()) model = t[at++];
  if (at != t.size()) return protocol::Error(usage);
  float place[3] = {};
  float degrees = 0;
  std::string error;
  if (!PlaceInFront(place, &degrees, &error)) return protocol::Error(error);
  const int item = director::AddCustomActor(model, place, degrees, &error);
  if (item == 0) return protocol::Error(error);
  director::DressNow dress;
  if (!director::DressOf(item, &dress, &error)) return protocol::Error(error);
  return Reply()
      .Bool("ok", true)
      .U64("item", static_cast<uint64_t>(item))
      .Str("name", dress.name)
      .Str("model", model)
      .Raw("position", Floats(place, 3))
      .Raw("heading", Number(degrees))
      .Done();
}

// window [state | full | minimise]: the game's window as the editor's title bar has it (plugin/game_window.h).
std::string WindowCommand(const Tokens& t) {
  if (t.size() == 2 && t[1] == "full") {
    game_window::ToggleFullScreen();
  } else if (t.size() == 2 && t[1] == "minimise") {
    game_window::Minimise();
  } else if (t.size() > 2 || (t.size() == 2 && t[1] != "state")) {
    return protocol::Error("usage: window [state | full | minimise]");
  }
  const game_window::State s = game_window::Get();
  const auto rect = [](const PixelRect& r) {
    return "[" + std::to_string(r.left) + "," + std::to_string(r.top) + "," + std::to_string(r.right) + "," + std::to_string(r.bottom) + "]";
  };
  char style[16];
  std::snprintf(style, sizeof(style), "0x%08X", s.style);
  return Reply()
      .Bool("ok", true)
      .Bool("running", s.running)
      .Bool("found", s.found)
      .Bool("full_screen", s.full_screen)
      .Bool("minimised", s.minimised)
      .Bool("active", s.active)
      .Bool("dragging", s.dragging)
      .Bool("resizing", s.resizing)
      .Raw("window", rect(s.window_rect))
      .Raw("client", rect(s.client))
      .Raw("monitor", rect(s.monitor))
      .Raw("work", rect(s.work))
      .Raw("before", rect(s.before))
      .Str("style", style)
      .U64("moves", s.moves)
      .U64("sizes", s.sizes)
      .Str("problem", s.problem)
      .Done();
}

// cast [state]: the ped models the catalog offers, and how many the game says it can make.
std::string CastCommand(const Tokens& t) {
  if (t.size() > 2 || (t.size() == 2 && t[1] != "state")) return protocol::Error("usage: cast [state]");
  const cast_list::State s = cast_list::Get();
  return Reply()
      .Bool("ok", true)
      .U64("listed", s.listed)
      .U64("asked", s.asked)
      .U64("known", s.known)
      .U64("offered", cast_list::Offered().size())
      .Str("problem", s.problem)
      .Done();
}

// load <path>: maps a second copy of the plugin (a newer build), so that one can take over from
// the other without the game leaving. Only a gta6director*.dll from this copy's own folder.
std::string Load(const Context& context, const Tokens& t) {
  if (t.size() != 2) return protocol::Error("usage: load <path of a gta6director*.dll next to this one>");
  wchar_t self[MAX_PATH * 2]{};
  wchar_t wanted[MAX_PATH * 2]{};
  const DWORD self_length = GetModuleFileNameW(context.self, self, static_cast<DWORD>(std::size(self)));
  const DWORD wanted_length =
      GetFullPathNameW(Widen(t[1]).c_str(), static_cast<DWORD>(std::size(wanted)), wanted, nullptr);
  if (!self_length || self_length >= std::size(self) || !wanted_length || wanted_length >= std::size(wanted)) {
    return protocol::Error("bad path");
  }
  const std::wstring own(self);
  const std::wstring other(wanted);
  const size_t own_slash = own.find_last_of(L"\\/");
  const size_t other_slash = other.find_last_of(L"\\/");
  if (own_slash == std::wstring::npos || other_slash == std::wstring::npos ||
      _wcsicmp(own.substr(0, own_slash).c_str(), other.substr(0, other_slash).c_str()) != 0 ||
      _wcsnicmp(other.c_str() + other_slash + 1, L"gta6director", 12) != 0 ||
      other.size() < 4 || _wcsicmp(other.c_str() + other.size() - 4, L".dll") != 0) {
    return protocol::Error("only a gta6director*.dll from the plugin's own folder can be loaded");
  }
  if (_wcsicmp(own.c_str(), other.c_str()) == 0) return protocol::Error("that copy is the one already loaded");
  if (GetFileAttributesW(other.c_str()) == INVALID_FILE_ATTRIBUTES) return protocol::Error("file not found");
  const HMODULE module = LoadLibraryW(other.c_str());
  if (!module) return protocol::Error("LoadLibrary failed (" + std::to_string(GetLastError()) + ")");
  log::Line("loaded a second copy: %s", Narrow(other).c_str());
  return Reply().Bool("ok", true).Str("module", Narrow(other)).Done();
}

}  // namespace

std::string Execute(const Context& context, const std::string& line, bool* unload) {
  Tokens t;
  std::string error;
  if (!protocol::Tokenize(line, &t, &error)) return protocol::Error(error);
  if (t.empty()) return protocol::Error("empty command");
  const std::string& name = t[0];

  if (name == "ping") return Ping(context);
  if (name == "info") return Info(context);
  if (name == "mods") return Modules();
  if (name == "health") return health::Report();
  if (name == "r") return Read(context, t);
  if (name == "w") return Write(context, t);
  if (name == "wq") return WriteTyped(context, t, WriteKind::kQword);
  if (name == "wd") return WriteTyped(context, t, WriteKind::kDword);
  if (name == "wb") return WriteTyped(context, t, WriteKind::kByte);
  if (name == "wf") return WriteTyped(context, t, WriteKind::kFloat);
  if (name == "wptr") return WriteTyped(context, t, WriteKind::kPointer);
  if (name == "str") return ReadString(context, t);
  if (name == "q") return Query(context, t);
  if (name == "scan") return Scan(context, t);
  if (name == "find") return Find(t);
  if (name == "tick") return TickCommand(context, t);
  if (name == "native") return NativeCommand(context, t);
  if (name == "game") return GameCommand(t);
  if (name == "cam") return CamCommand(t);
  if (name == "actor") return ActorCommand(t);
  if (name == "car") return CarCommand(t);
  if (name == "scene") return SceneCommand(t);
  if (name == "look") return LookCommand(t);
  if (name == "freecam") return FreeCamCommand(t);
  if (name == "record") return RecordCommand(t);
  if (name == "ui") return UiCommand(t);
  if (name == "film") return FilmCommand(t);
  if (name == "ray") return RayCommand(t);
  if (name == "around") return AroundCommand(t);
  if (name == "limbs") return LimbsCommand(t);
  if (name == "fly") return FlyCommand(t);
  if (name == "input") return InputCommand(t);
  if (name == "pad") return PadCommand(t);
  if (name == "frame") return FrameCommand(context, t);
  if (name == "prop") return PropCommand(t);
  if (name == "overlay") return OverlayCommand(t);
  if (name == "hud") {   // the game's own interface in the picture (plugin/interface_layer.h)
    if (t.size() == 2 && (t[1] == "hide" || t[1] == "show")) {
      interface_layer::HideInView(t[1] == "hide");
    } else if (t.size() == 3 && t[1] == "draw" && (t[2] == "on" || t[2] == "off")) {
      // The game's own draw of it left out where the layer is not known (plugin/interface_draw.h).
      if (!interface_layer::UseDrawing(t[2] == "on", &error)) return protocol::Error(error);
    } else if (!(t.size() == 1 || (t.size() == 2 && t[1] == "state"))) {
      return protocol::Error("usage: hud [state] | hud hide | hud show | hud draw on | off");
    }
    return interface_layer::State();
  }
  if (name == "tap") return TapCommand(t);
  if (name == "cast") return CastCommand(t);
  if (name == "dress") return DressCommand(t);
  if (name == "store") return StoreCommand(t);
  if (name == "cactor") return CActorCommand(t);
  if (name == "place") return PlaceCommand(t);
  if (name == "window") return WindowCommand(t);
  if (name == "knob") return KnobCommand(t);
  if (name == "scripts") return ScriptsCommand(t);
  if (name == "mission") return MissionCommand(context, t);
  if (name == "cinematic") return CinematicCommand(context, t);
  if (name == "retro") return RetroCommand(context, t);
  if (name == "wind") return WindCommand(context, t);
  if (name == "veg") return VegCommand(t);
  if (name == "wheelfx") return WheelFxCommand(t);
  if (name == "parity") return ParityCommand(t);
  if (name == "police") return PoliceCommand(t);
  if (name == "arms") return ArmsCommand(t);
  if (name == "walk") return WalkCommand(t);
  if (name == "anim") return AnimCommand(t);
  if (name == "pose") return PoseCommand(t);
  // climb now: whether the character climbs or vaults now (core/climbs.h).
  if (name == "climb") {
    if (t.size() != 2 || t[1] != "now") return protocol::Error("usage: climb now");
    bool climbing = false;
    std::string why;
    if (!script_tick::Run([&] { climbing = game::Climbing(game::Player()); }, 1500, &why)) return protocol::Error(why);
    return Reply().Bool("ok", true).Bool("climbing", climbing).Done();
  }
  if (name == "light") return LightCommand(t);
  if (name == "video") return VideoCommand(t);
  if (name == "queue") return QueueCommand(t);
  if (name == "sync") return SyncCommand(context, t);
  if (name == "movement") return MovementCommand(t);
  if (name == "still") return StillCommand(t);
  if (name == "effect") {   // plugin/film_puffs.h Try
    float v[4] = {0, 0, 0, 1};
    const bool off = t.size() == 2 && t[1] == "off";
    if (!off && ((t.size() != 6 && t.size() != 7) || (t[1] != "loop" && t[1] != "once") || !ParseFloats(t, 3, v, t.size() - 3))) {
      return protocol::Error("usage: effect loop|once <name> <x> <y> <z> [<scale>] | effect off");
    }
    std::string said, why;
    if (!script_tick::Run([&] { said = film_puffs::Try(off ? "" : t[2], v, v[3], !off && t[1] == "once"); }, 1500, &why)) return protocol::Error(why);
    return said;
  }
  if (name == "doors") {   // doors breaks <bits>: what is done to a door that breaks in a film (plugin/door_breaks.h), for a trial
    if (t.size() == 3 && t[1] == "breaks") door_breaks::Do(static_cast<uint32_t>(std::strtoul(t[2].c_str(), nullptr, 0)));
    return Reply().Bool("ok", true).U64("breaks", door_breaks::Does()).Raw("doors", director::DoorBreaksNow()).Done();
  }
  if (name == "insides") {
    // insides state: the inside of a building at the camera and all that is switched round it (plugin/place_state.h).
    // insides as-recorded on|off: whether the film may switch their lamps and furniture (plugin/film_rooms.h), for a trial.
    if (t.size() == 3 && t[1] == "as-recorded" && OnOrOff(t[2])) {
      film_rooms::Allow(t[2] == "on");
      return Reply().Bool("ok", true).Bool("as_recorded", film_rooms::Allowed()).Done();
    }
    // insides groups on|off: the same for the map's groups alone.
    if (t.size() == 3 && t[1] == "groups" && OnOrOff(t[2])) {
      film_rooms::AllowGroups(t[2] == "on");
      return Reply().Bool("ok", true).Bool("groups", film_rooms::GroupsAllowed()).Done();
    }
    if (t.size() != 2 || t[1] != "state") return protocol::Error("usage: insides state | insides as-recorded on|off | insides groups on|off");
    std::string why;
    const std::string said = place_state::StateReply(&why);
    return said.empty() ? protocol::Error(why) : said;
  }
  if (name == "scenery") {
    const std::string usage =
        "usage: scenery reset | scenery state | scenery near [<metres> [<x> <y> <z>]] [broken] | scenery hidden on|off | scenery clouds on|off";
    // scenery hidden: whether a film hides the things of the map that a scene of its recording had hidden or taken away
    // (plugin/world_things.h). scenery clouds: whether smoke goes out of the air where the film is put back before it (plugin/throws.h).
    // For trials.
    if (t.size() == 3 && (t[1] == "hidden" || t[1] == "clouds") && OnOrOff(t[2])) {
      if (t[1] == "hidden") world_things::HideGone(t[2] == "on");
      else throws::EndClouds(t[2] == "on");
      return Reply().Bool("ok", true).Bool("hidden", world_things::HidesGone()).Bool("clouds", throws::EndsClouds()).Done();
    }
    // scenery near: the world's own objects around the camera, the person or a place, with what the game says of each.
    if (t.size() >= 2 && t[1] == "near") {
      Tokens rest(t.begin() + 2, t.end());
      const bool only_broken = !rest.empty() && rest.back() == "broken";
      if (only_broken) rest.pop_back();
      float radius = 60.0f, place[3] = {};
      if (rest.size() != 0 && rest.size() != 1 && rest.size() != 4) return protocol::Error(usage);
      if (!rest.empty() && (!ParseNumber(rest[0], &radius) || radius <= 0.0f)) return protocol::Error(usage);
      for (size_t i = 1; i < rest.size(); ++i) {
        if (!ParseNumber(rest[i], &place[i - 1])) return protocol::Error(usage);
      }
      std::vector<scenery::Seen> seen;
      size_t all = 0;
      std::string why;
      if (!script_tick::Run(
              [&] {
                if (rest.size() != 4) {
                  const fly::State cam = fly::Get();
                  if (cam.flying) std::copy_n(cam.position, 3, place);
                  else game::Where(game::Player(), place, nullptr);
                }
                seen = scenery::Look(place, radius, &all);
              },
              3000, &why)) {
        return protocol::Error(why);
      }
      std::string list = "[";
      size_t broken = 0;
      for (const scenery::Seen& one : seen) {
        broken += one.broken;
        if (only_broken && !one.broken) continue;
        if (list.size() > 1) list.push_back(',');
        list += Reply()
                    .U64("number", one.number)
                    .Addr("model", one.model)
                    .Raw("away", Number(one.away))
                    .Raw("position", Floats(one.at, 3))
                    .Raw("turn", Floats(one.turn, 3))
                    .Bool("shown", one.shown)
                    .Bool("of_the_map", one.of_the_map)
                    .Bool("fastened", one.fastened)
                    .Bool("broken", one.broken)
                    .U64("part_of", one.part_of)
                    .Addr("state", one.state)
                    .Done();
      }
      list.push_back(']');
      return Reply().Bool("ok", true).U64("all", all).U64("seen", seen.size()).U64("broken", broken).Raw("objects", list).Done();
    }
    // scenery elevators: live ElevatorManager cabs currently known to the game.
    if (t.size() == 2 && t[1] == "elevators") {
      std::vector<thing_ways::LiveElevatorCab> cabs;
      std::string why;
      if (!script_tick::Run([&] { thing_ways::LiveElevatorCabs(&cabs); }, 2000, &why)) return protocol::Error(why);
      std::string list = "[";
      for (const thing_ways::LiveElevatorCab& c : cabs) {
        if (list.size() > 1) list.push_back(',');
        list += Reply()
                    .U64("number", c.number)
                    .U64("elev_id", c.elev_id)
                    .Addr("model", c.model)
                    .Raw("position", Floats(c.at, 3))
                    .Bool("shown", c.shown)
                    .Done();
      }
      list.push_back(']');
      return Reply().Bool("ok", true).U64("count", cabs.size()).Raw("cabs", list).Done();
    }
    // scenery state: what it has seen change, when (the film's frame), and what it put right.
    if (t.size() == 2 && t[1] == "state") {
      scenery::State state;
      std::string why;
      if (!script_tick::Run([&] { state = scenery::Get(); }, 3000, &why)) return protocol::Error(why);
      std::string list = "[";
      for (const SceneryKeeper::Change& one : state.changes) {
        if (list.size() > 1) list.push_back(',');
        const char* whose = one.at == SceneryKeeper::kUnknown ? "nobody's" : one.at == SceneryKeeper::kUndone ? "undone" : "the film's";
        list += Reply().U64("number", one.number).Bool("broken", one.broken).Bool("moved", one.moved).Bool("of_the_map", one.of_the_map)
                    .Bool("bent", one.bent)
                    .Bool("seen_whole", one.was_seen).Str("by", whose).Raw("until", Number(one.at < SceneryKeeper::kUndone ? static_cast<float>(one.at) : -1.0f)).Done();
      }
      const pools::References are = pools::Count();
      return Reply()
          .Bool("ok", true)
          .U64("looks", state.looks)
          .U64("things", state.things)
          .U64("broken", state.broken)
          .U64("joints_read", state.joints)
          .U64("joints_old", state.joints_old)
          .U64("joints_known", state.joints_known)
          .U64("around_the_camera", state.near_it)
          .U64("with_bodies", state.solid)
          .Raw("look_ms", Number(state.look_ms))
          .Raw("most_look_ms", Number(state.most_look_ms))
          .U64("fixed", static_cast<uint64_t>(state.done.broken_fixed))
          .U64("moved_back", static_cast<uint64_t>(state.done.moved_reset))
          .U64("parts_removed", static_cast<uint64_t>(state.done.parts_removed))
          .U64("left", static_cast<uint64_t>(state.done.left))
          .U64("references", are.used)
          .U64("references_most", are.most)
          .U64("references_room", are.room)
          .Raw("changes", list + "]")
          .Done();
    }
    if (t.size() != 2 || t[1] != "reset") return protocol::Error(usage);
    scenery::RestoreStats stats;
    std::string why;
    if (!script_tick::Run([&] { stats = scenery::RestoreAll(); }, 3000, &why)) return protocol::Error(why);
    return Reply()
        .Bool("ok", true)
        .U64("broken_fixed", static_cast<uint64_t>(stats.broken_fixed))
        .U64("moved_reset", static_cast<uint64_t>(stats.moved_reset))
        .U64("parts_removed", static_cast<uint64_t>(stats.parts_removed))
        .U64("left", static_cast<uint64_t>(stats.left))
        .Done();
  }
  if (name == "load") return Load(context, t);
  if (name == "log") {
    if (t.size() != 2) return protocol::Error("usage: log <text>");
    log::Line("note: %s", t[1].c_str());
    return Reply().Bool("ok", true).Done();
  }
  if (name == "unload") {
    if (t.size() != 1) return protocol::Error("usage: unload");
    *unload = true;
    return Reply().Bool("ok", true).Bool("unloading", true).Done();
  }
  return protocol::Error("unknown command: " + name);
}

}  // namespace gta6d
