#include "plugin/upscale_tap.h"

#include <windows.h>
#include <d3d12.h>

#include <atomic>
#include <cctype>
#include <cstring>
#include <mutex>

#include "plugin/log.h"
#include "kinhook/core/types.hpp"
#include "kinhook/hooks/hook_engine.hpp"

namespace gta6d::upscale_tap {

namespace {

// Vodka answers the game's upscaler with DLSS through NVIDIA's NGX (it never calls the game's FidelityFX import:
// a tap there saw no call): `NVSDK_NGX_D3D12_EvaluateFeature(command list, feature, parameters, callback)`, exported
// by the driver's _nvngx.dll, once a frame. Its parameters are a map of names to values behind a table of methods:
// Set and Get, each overloaded eight ways, laid out by MSVC with the overloads in reverse order (Vodka's log says
// it too): Get(name, void**) is the 9th method, Get(name, ID3D12Resource**) the 10th.
using EvaluateFn = int (*)(ID3D12GraphicsCommandList* list, const void* feature, const void* parameters, void* callback);
using GetFn = int (*)(const void* self, const char* name, void** out);
constexpr int kGetPointer = 8;
constexpr int kGetResource = 9;
constexpr int kGetUnsigned = 12;   // Get(name, unsigned int*): void*, ID3D12, ID3D11, int, unsigned... reversed

kinhook::hooks::InlineHook g_hook;
uintptr_t g_target = 0;
std::atomic<int> g_inside{0};
std::atomic<bool> g_on{false};
std::atomic<bool> g_gone{true};
std::mutex g_mutex;
State g_state;

std::string ModuleOf(uint64_t address) {
  if (address == 0) return std::string();
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(static_cast<uintptr_t>(address)), &module)) {
    return "(none)";
  }
  char path[MAX_PATH] = {};
  GetModuleFileNameA(module, path, MAX_PATH);
  const char* name = std::strrchr(path, '\\');
  return name ? name + 1 : path;
}

bool Copy(void* to, const void* from, size_t size) {
  __try {
    std::memcpy(to, from, size);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

// The parameters' Get by its place in their table; false when it faults or answers an error (NGX's failures are
// 0xBAD00000 and up).
bool GetAt(const void* parameters, int slot, const char* name, void** out) {
  __try {
    const GetFn* table = *reinterpret_cast<const GetFn* const*>(parameters);
    const int result = table[slot](parameters, name, out);
    return (static_cast<unsigned>(result) & 0xFFF00000u) != 0xBAD00000u;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

bool DescOf(void* resource, D3D12_RESOURCE_DESC* out) {
  __try {
    *out = static_cast<ID3D12Resource*>(resource)->GetDesc();
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

Resource ResourceNamed(const void* parameters, const char* name) {
  Resource r;
  void* value = nullptr;
  if (!GetAt(parameters, kGetResource, name, &value) || !value) {
    value = nullptr;
    if (!GetAt(parameters, kGetPointer, name, &value)) value = nullptr;
  }
  r.pointer = reinterpret_cast<uintptr_t>(value);
  if (value && !Copy(&r.table, value, sizeof(r.table))) r.table = 0;
  // Only an object whose methods lie in Direct3D 12's runtime is asked for its description.
  std::string module = ModuleOf(r.table);
  for (char& c : module) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  const bool direct3d = module.find("d3d12") != std::string::npos;
  D3D12_RESOURCE_DESC desc{};
  if (value && r.table && direct3d && DescOf(value, &desc)) {
    r.type = static_cast<uint32_t>(desc.Dimension);
    r.format = static_cast<uint32_t>(desc.Format);
    r.width = static_cast<uint32_t>(desc.Width);
    r.height = desc.Height;
    r.state = static_cast<uint32_t>(desc.Flags);
  }
  return r;
}

uint32_t UnsignedNamed(const void* parameters, const char* name) {
  uint64_t value = 0;   // eight bytes, whichever Get answers
  if (!GetAt(parameters, kGetUnsigned, name, reinterpret_cast<void**>(&value))) return 0;
  return static_cast<uint32_t>(value);
}

void Note(ID3D12GraphicsCommandList* list, const void* parameters) {
  std::lock_guard<std::mutex> lock(g_mutex);
  ++g_state.calls;
  // Every 30th call is read in full: enough to watch, little cost.
  if (g_state.calls % 30 != 1) return;
  ++g_state.upscales;
  g_state.command_list = reinterpret_cast<uintptr_t>(list);
  g_state.readable = parameters != nullptr;
  if (!parameters) return;
  g_state.color = ResourceNamed(parameters, "Color");
  g_state.depth = ResourceNamed(parameters, "Depth");
  g_state.motion = ResourceNamed(parameters, "MotionVectors");
  g_state.output = ResourceNamed(parameters, "Output");
  g_state.render_width = UnsignedNamed(parameters, "Width");
  g_state.render_height = UnsignedNamed(parameters, "Height");
  g_state.upscale_width = UnsignedNamed(parameters, "OutWidth");
  g_state.upscale_height = UnsignedNamed(parameters, "OutHeight");
  if (g_state.upscales == 1) {
    log::Line("upscale tap: first evaluate: depth %p format %u %ux%u, color %ux%u, output %ux%u, sizes %u x %u to %u x %u",
              reinterpret_cast<void*>(static_cast<uintptr_t>(g_state.depth.pointer)), g_state.depth.format,
              g_state.depth.width, g_state.depth.height, g_state.color.width, g_state.color.height, g_state.output.width,
              g_state.output.height, g_state.render_width, g_state.render_height, g_state.upscale_width, g_state.upscale_height);
  }
}

// XeSS (libxess.dll, which Vodka loads): xessD3D12Execute(context, command list, parameters), the parameters a
// structure (xess_d3d12.h): the colour, velocity, depth, exposure, mask and output resources, then the jitter, the
// exposure scale, a reset and the input's size.
using XessFn = int (*)(void* context, ID3D12GraphicsCommandList* list, const void* params);
bool g_xess = false;

void NoteXess(ID3D12GraphicsCommandList* list, const void* params) {
  std::lock_guard<std::mutex> lock(g_mutex);
  ++g_state.calls;
  if (g_state.calls % 30 != 1) return;
  ++g_state.upscales;
  g_state.command_list = reinterpret_cast<uintptr_t>(list);
  uint8_t bytes[72] = {};
  g_state.readable = params && Copy(bytes, params, sizeof(bytes));
  if (!g_state.readable) return;
  const auto resource = [&](size_t offset) {
    Resource r;
    std::memcpy(&r.pointer, bytes + offset, 8);
    void* value = reinterpret_cast<void*>(static_cast<uintptr_t>(r.pointer));
    if (value && !Copy(&r.table, value, sizeof(r.table))) r.table = 0;
    std::string module = ModuleOf(r.table);
    for (char& c : module) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    D3D12_RESOURCE_DESC desc{};
    if (value && r.table && module.find("d3d12") != std::string::npos && DescOf(value, &desc)) {
      r.type = static_cast<uint32_t>(desc.Dimension);
      r.format = static_cast<uint32_t>(desc.Format);
      r.width = static_cast<uint32_t>(desc.Width);
      r.height = desc.Height;
      r.state = static_cast<uint32_t>(desc.Flags);
    }
    return r;
  };
  g_state.color = resource(0);
  g_state.motion = resource(8);
  g_state.depth = resource(16);
  g_state.output = resource(40);
  std::memcpy(g_state.jitter, bytes + 48, 8);
  std::memcpy(&g_state.pre_exposure, bytes + 56, 4);
  uint32_t reset = 0;
  std::memcpy(&reset, bytes + 60, 4);
  g_state.reset = reset != 0;
  std::memcpy(&g_state.render_width, bytes + 64, 4);
  std::memcpy(&g_state.render_height, bytes + 68, 4);
  if (g_state.upscales == 1) {
    log::Line("upscale tap: first XeSS execute: depth %p format %u %ux%u, input %ux%u, output %ux%u",
              reinterpret_cast<void*>(static_cast<uintptr_t>(g_state.depth.pointer)), g_state.depth.format,
              g_state.depth.width, g_state.depth.height, g_state.render_width, g_state.render_height,
              g_state.output.width, g_state.output.height);
  }
}

int OnXess(void* context, ID3D12GraphicsCommandList* list, const void* params) {
  g_inside.fetch_add(1, std::memory_order_acq_rel);
  const auto admitted = g_hook.Rundown().TryEnter();
  int result = 0;
  if (!admitted) {
    for (int i = 0; i < 2000 && !g_gone.load(std::memory_order_acquire); ++i) Sleep(1);
    result = reinterpret_cast<XessFn>(g_target)(context, list, params);
  } else {
    if (g_on.load(std::memory_order_acquire)) NoteXess(list, params);
    result = g_hook.Original<XessFn>()(context, list, params);
  }
  g_inside.fetch_sub(1, std::memory_order_acq_rel);
  return result;
}

int OnEvaluate(ID3D12GraphicsCommandList* list, const void* feature, const void* parameters, void* callback) {
  g_inside.fetch_add(1, std::memory_order_acq_rel);
  const auto admitted = g_hook.Rundown().TryEnter();
  int result = 0;
  if (!admitted) {
    // Being taken out: the export's own bytes come back first, then it is called as it was.
    for (int i = 0; i < 2000 && !g_gone.load(std::memory_order_acquire); ++i) Sleep(1);
    result = reinterpret_cast<EvaluateFn>(g_target)(list, feature, parameters, callback);
  } else {
    if (g_on.load(std::memory_order_acquire)) Note(list, parameters);
    result = g_hook.Original<EvaluateFn>()(list, feature, parameters, callback);
  }
  g_inside.fetch_sub(1, std::memory_order_acq_rel);
  return result;
}

}  // namespace

bool Install(const std::string& which, std::string* error) {
  if (g_on.load()) return true;
  g_xess = which == "xess";
  uintptr_t target = 0;
  std::string preimage;
  if (g_xess) {
    const HMODULE xess = GetModuleHandleW(L"libxess.dll");
    if (!xess) {
      *error = "libxess.dll is not loaded";
      return false;
    }
    // The export is a jump (e9 rel32) to the function's body: the body is hooked.
    const uint8_t* thunk = reinterpret_cast<const uint8_t*>(GetProcAddress(xess, "xessD3D12Execute"));
    int32_t rel = 0;
    if (!thunk || thunk[0] != 0xE9) {
      *error = "xessD3D12Execute is not the jump it was";
      return false;
    }
    std::memcpy(&rel, thunk + 1, sizeof(rel));
    target = reinterpret_cast<uintptr_t>(thunk) + 5 + static_cast<intptr_t>(rel);
  } else {
    const HMODULE ngx = GetModuleHandleW(L"_nvngx.dll");
    if (!ngx) {
      *error = "NVIDIA's _nvngx.dll is not loaded: no DLSS here";
      return false;
    }
    target = reinterpret_cast<uintptr_t>(GetProcAddress(ngx, "NVSDK_NGX_D3D12_EvaluateFeature"));
    if (!target) {
      *error = "_nvngx.dll has no NVSDK_NGX_D3D12_EvaluateFeature";
      return false;
    }
    // The export's first instructions in the driver seen on 2026-12-17 (mov [rsp+8], rbx; mov [rsp+10h], rbp;
    // mov [rsp+18h], rsi): anything else there is someone else's patch, or another driver.
    preimage = "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18";
  }
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_state = State();
    g_state.on = true;
  }
  g_target = target;
  g_gone.store(false);
  kinhook::hooks::InlineHookConfig config;
  config.name = g_xess ? "xessD3D12Execute" : "NVSDK_NGX_D3D12_EvaluateFeature";
  config.target = target;
  config.detour = g_xess ? reinterpret_cast<uintptr_t>(&OnXess) : reinterpret_cast<uintptr_t>(&OnEvaluate);
  if (!preimage.empty()) config.preimages.push_back({"NVSDK_NGX_D3D12_EvaluateFeature prologue", target, preimage});
  const kinhook::Status status = g_hook.Install(config);
  if (!status) {
    g_gone.store(true);
    *error = std::string("cannot route ") + config.name + " through the plugin: " +
             kinhook::StatusCodeName(status.code) + (status.detail.empty() ? "" : ": " + status.detail);
    std::lock_guard<std::mutex> lock(g_mutex);
    g_state.on = false;
    g_state.problem = *error;
    return false;
  }
  g_on.store(true, std::memory_order_release);
  log::Line("upscale tap: %s goes through the plugin", config.name.c_str());
  return true;
}

bool Remove() {
  if (!g_hook.installed()) return true;
  g_on.store(false, std::memory_order_release);
  const kinhook::Status intact = g_hook.VerifyIntegrity();
  if (!intact) {
    log::Line("upscale tap: DLSS's evaluate was patched again by someone else: leaving the detour in");
    return false;
  }
  const kinhook::Status status = g_hook.Remove(2000);
  if (!status) {
    log::Line("upscale tap: DLSS's evaluate could not be given back cleanly: %s", kinhook::StatusCodeName(status.code));
    if (g_hook.installed()) g_hook.Rundown().Reset();
    return false;
  }
  g_gone.store(true);
  const ULONGLONG deadline = GetTickCount64() + 2000;
  while (g_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
  const bool clean = g_inside.load(std::memory_order_acquire) == 0;
  if (clean) Sleep(50);
  log::Line(clean ? "upscale tap: out" : "upscale tap: a call is still inside the plugin");
  std::lock_guard<std::mutex> lock(g_mutex);
  g_state.on = false;
  return clean;
}

State Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  State s = g_state;
  uint64_t table = 0;
  if (s.command_list && Copy(&table, reinterpret_cast<const void*>(static_cast<uintptr_t>(s.command_list)), sizeof(table))) {
    s.command_list_module = ModuleOf(table);
  }
  for (Resource* r : {&s.color, &s.depth, &s.motion, &s.output}) r->table_module = ModuleOf(r->table);
  return s;
}

}  // namespace gta6d::upscale_tap
