// The numbers of an overlay (core/overlays.h OverlayLayersAt) as the shader has them: src/shaders/overlays.hlsli itself is
// asked, by a small shader of this test's on Windows' own software renderer, what it reads in each place. And the names it
// gives a kind's eight values are the table's, in the table's order.

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/overlays.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

using namespace gta6d;
using Microsoft::WRL::ComPtr;

namespace {

constexpr char kInclude[] = "src/shaders/overlays.hlsli";   // the tests run in the repository's folder
constexpr int kAsked = 25;                                  // numbers a layer

constexpr char kAsks[] = R"(
cbuffer O : register(b0) { float4 overlayLayer[32]; };
static const float overlayCount = 4;
float3 beneath(float2 uv) { return 0; }
#include "src/shaders/overlays.hlsli"
RWStructuredBuffer<uint> said : register(u0);
[numthreads(1, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  OvLayer l = ovLayer((int)id.x);
  float each[24] = {l.kind, l.amount, l.time, l.through, l.blend, l.mirror & 1, (l.mirror & 2) / 2, l.light,
                    l.a, l.b, l.first, l.second, 0, 0};
  for (uint i = 0; i < 24; ++i) said[id.x * 25 + i] = asuint(each[i]);
  said[id.x * 25 + 24] = l.seed;
}
)";

// The variation a layer's seed was made of: what ovLayer does, backwards.
uint32_t VariationOf(uint32_t seed, int kind) {
  uint32_t inverse = 1;
  for (int i = 0; i < 5; ++i) inverse *= 2 - 0x2545F491u * inverse;
  return (seed - static_cast<uint32_t>(kind) * 0x3C6EF372u) * inverse - 1;
}

bool Ask(const OverlayLayers& layers, std::vector<uint32_t>* said) {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context))) return false;
  ComPtr<ID3DBlob> code, wrong;
  const HRESULT compiled = D3DCompile(kAsks, sizeof(kAsks) - 1, "asks", nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0",
                                      D3DCOMPILE_SKIP_OPTIMIZATION, 0, &code, &wrong);
  if (FAILED(compiled)) std::printf("%s\n", wrong ? static_cast<const char*>(wrong->GetBufferPointer()) : "not compiled");
  CHECK(SUCCEEDED(compiled));
  if (FAILED(compiled)) return true;
  D3D11_BUFFER_DESC numbers{sizeof(layers.layer), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
  const D3D11_SUBRESOURCE_DATA from{layers.layer, 0, 0};
  constexpr UINT kSize = kOverlaysAtOnce * kAsked * sizeof(uint32_t);
  D3D11_BUFFER_DESC answers{kSize, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(uint32_t)};
  D3D11_BUFFER_DESC read{kSize, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
  ComPtr<ID3D11Buffer> in, out, back;
  ComPtr<ID3D11UnorderedAccessView> view;
  ComPtr<ID3D11ComputeShader> shader;
  D3D11_MAPPED_SUBRESOURCE mapped{};
  const bool made = SUCCEEDED(device->CreateBuffer(&numbers, &from, &in)) && SUCCEEDED(device->CreateBuffer(&answers, nullptr, &out)) &&
                    SUCCEEDED(device->CreateBuffer(&read, nullptr, &back)) && SUCCEEDED(device->CreateUnorderedAccessView(out.Get(), nullptr, &view)) &&
                    SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader));
  CHECK(made);
  if (!made) return true;
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetConstantBuffers(0, 1, in.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, view.GetAddressOf(), nullptr);
  context->Dispatch(kOverlaysAtOnce, 1, 1);
  context->CopyResource(back.Get(), out.Get());
  CHECK(SUCCEEDED(context->Map(back.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  if (!mapped.pData) return true;
  const uint32_t* first = static_cast<const uint32_t*>(mapped.pData);
  said->assign(first, first + kOverlaysAtOnce * kAsked);
  context->Unmap(back.Get(), 0);
  return true;
}

bool Near(float a, float b) { return std::abs(a - b) <= 1e-5f * std::max(1.0f, std::abs(b)); }

// Four overlays of which no number is like another, and each is found where the shader looks for it.
void TestEachNumber() {
  constexpr int kFps = 60;
  constexpr double kFrame = 130.5;
  constexpr float kDark = 0.375f;
  constexpr OverlayKind kKinds[kOverlaysAtOnce] = {OverlayKind::Scope, OverlayKind::Waves, OverlayKind::Paper, OverlayKind::LightLeak};
  Shot shot;
  shot.length = 600;
  for (int i = 0; i < kOverlaysAtOnce; ++i) {
    Overlay one = NewOverlay(shot, kFps, StartOverlayLook(kKinds[i]), 2.0f + i, 100 + i);
    const OverlayKindInfo& info = OverlayInfo(kKinds[i]);
    for (int v = 0; v < info.values; ++v) {
      const OverlayValue& value = info.value[v];
      one.look.value[v] = value.low + (value.high - value.low) * (0.15f + 0.09f * v + 0.02f * i);
    }
    ClampOverlayLook(one.look);
    for (int c = 0; c < 6; ++c) one.look.colour[c / 3][c % 3] = 0.1f + 0.14f * c + 0.03f * i;
    one.look.speed = 0.5f + 0.75f * i;
    one.look.blend = static_cast<OverlayBlend>(kOverlayBlends - 1 - i);
    one.amount = 90.0f - 20 * i;
    one.mirror_x = (i & 1) != 0;
    one.mirror_y = (i & 2) != 0;
    one.variation = i == 0 ? 0 : i == 1 ? 65535 : 1000 * i + 7;
    AddOverlay(&shot, one);
  }
  const OverlayLayers layers = OverlayLayersAt(shot, kFrame, kFps, kDark);
  CHECK(layers.count == kOverlaysAtOnce);
  std::vector<uint32_t> said;
  if (!Ask(layers, &said)) {
    std::puts("no software renderer here: the shader is not asked");
    return;
  }
  CHECK(said.size() == static_cast<size_t>(kOverlaysAtOnce) * kAsked);
  for (int i = 0; i < kOverlaysAtOnce && !said.empty(); ++i) {
    float f[kAsked];
    std::memcpy(f, &said[static_cast<size_t>(i) * kAsked], sizeof(f));
    const Overlay& one = shot.overlays[i];
    CHECK(f[0] == static_cast<float>(static_cast<int>(kKinds[i])));
    CHECK(Near(f[1], OverlayStrengthAt(one, kFrame)) && f[1] > 0 && f[1] < 1);
    CHECK(Near(f[2], static_cast<float>((kFrame - one.first) / kFps * one.look.speed)));
    CHECK(Near(f[3], static_cast<float>((kFrame - one.first) / (one.length - 1))));
    CHECK(f[4] == static_cast<float>(static_cast<int>(one.look.blend)));
    CHECK(f[5] == (one.mirror_x ? 1 : 0) && f[6] == (one.mirror_y ? 1 : 0));
    CHECK(Near(f[7], 1 - kDark));
    for (int v = 0; v < kOverlayValues; ++v) CHECK(f[8 + v] == one.look.value[v]);
    for (int c = 0; c < 6; ++c) CHECK(f[16 + c] == one.look.colour[c / 3][c % 3]);
    CHECK(VariationOf(said[static_cast<size_t>(i) * kAsked + 24], static_cast<int>(kKinds[i])) == static_cast<uint32_t>(one.variation));
  }
}

std::string Small(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

// Above each kind the shader says what its eight numbers are: "// a: size, heat, ...   b: side (degrees), ...".
void TestTheNamesInOrder() {
  std::ifstream file(kInclude);
  CHECK(file.good());
  int kind = 0;
  for (std::string line; std::getline(file, line);) {
    if (line.rfind("// a: ", 0) != 0 || kind == kOverlayKinds) continue;
    const OverlayKindInfo& info = OverlayInfo(static_cast<OverlayKind>(kind++));
    std::string names = line.substr(6);
    const size_t second = names.find("   b: ");
    CHECK(second != std::string::npos);
    if (second == std::string::npos) continue;
    names.replace(second, 6, ", ");
    size_t at = 0;
    for (int v = 0; v < info.values; ++v) {
      const std::string name = names.substr(at, names.find(',', at) - at);
      const bool same = name.rfind(Small(info.value[v].label), 0) == 0 || name.rfind(info.value[v].id, 0) == 0;
      if (!same) std::printf("%s: the shader's value %d is \"%s\", the table's \"%s\"\n", info.id, v, name.c_str(), info.value[v].label);
      CHECK(same);
      at = std::min(names.size(), names.find(',', at) == std::string::npos ? names.size() : names.find(',', at) + 2);
    }
    CHECK(at == names.size());
  }
  CHECK(kind == kOverlayKinds);
}

}  // namespace

int main() {
  TestEachNumber();
  TestTheNamesInOrder();
  return test::Finish("overlay_layers_tests");
}
