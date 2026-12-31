// The grade's shaders, the two ways its depth of field is made (plugin/depth_blur.h) and its lens flare (plugin/flare_lights.h),
// drawn by Windows' own software renderer: what is watched, in small passes, has to look as what is exported, pixel by pixel. And the
// window's motion blur (shaders/open_shutter.hlsli).

#include "plugin/depth_blur.cpp"
#include "plugin/flare_lights.cpp"
#include "plugin/grade_pipelines.cpp"
#include "plugin/lut_texture.cpp"
#include "plugin/motion_reach.cpp"

#include <d3d12sdklayers.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/grade.h"
#include "core/lens.h"
#include "core/render_samples.h"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

namespace gta6d::log {
void Line(const char* format, ...) {
  va_list args;
  va_start(args, format);
  std::vprintf(format, args);
  va_end(args);
  std::puts("");
}
}  // namespace gta6d::log

using namespace gta6d;
using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT kWide = 960, kHigh = 1080, kDepthWide = 640, kDepthHigh = 720;   // the game's lines, half as wide
constexpr float kAspect = static_cast<float>(kWide) / kHigh;
constexpr DXGI_FORMAT kPicture = DXGI_FORMAT_R10G10B10A2_UNORM;
constexpr int kConstants = 54;

struct Colour { float r, g, b; };
using Picture = std::vector<Colour>;

// A street wall 20 m away with bricks and small lights, someone in red at 2.5 m and a blue post at 1 m.
enum class Thing { Wall, Person, Post };
Thing ThingAt(float u, float v) {
  if (u > .12f && u < .24f) return Thing::Post;
  const float dx = (u - .6f) * kAspect, dy = v - .3f;
  return dx * dx + dy * dy < .012f || (std::fabs(dx) < .17f && v > .42f) ? Thing::Person : Thing::Wall;
}
float MetresOf(Thing thing) { return thing == Thing::Wall ? 20.0f : thing == Thing::Person ? 2.5f : 1.0f; }
Colour ColourAt(float u, float v) {
  const Thing thing = ThingAt(u, v);
  if (thing == Thing::Post) return {.05f, .1f, .6f};
  if (thing == Thing::Person) return static_cast<int>(u * 60) % 2 ? Colour{.75f, .05f, .05f} : Colour{.45f, .02f, .02f};
  const float x = std::fmod(u * kAspect * 8, 1.0f) - .5f, y = std::fmod(v * 8, 1.0f) - .5f;
  if (x * x + y * y < .0022f) return {0, 1, 1};
  return static_cast<int>(v * 60) % 4 == 0 ? Colour{0, .16f, .16f} : Colour{0, .3f, .3f};
}

class Card {
 public:
  bool Open() {
    ComPtr<ID3D12Debug> debug;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> software;
    D3D12_COMMAND_QUEUE_DESC queue{};
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))) || FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&software))) ||
        FAILED(D3D12CreateDevice(software.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_))) ||
        FAILED(device_->CreateCommandQueue(&queue, IID_PPV_ARGS(&queue_))) ||
        FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_))) ||
        FAILED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_))) ||
        FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)))) {
      return false;
    }
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    return MakeRoot() && MakePictures();
  }
  ID3D12Device* device() { return device_.Get(); }
  ID3D12RootSignature* root() { return root_.Get(); }

  // The picture graded, its depth of field with `looks` for a pixel (0: none) or, `passes`, from the small passes.
  // `flares` as FlarePacked has it, from the lights `flare` finds. `grown`: a part of a still, so many times larger. `only`:
  // the grade of these pixels alone, which is most of the work; what is outside them is of a picture before.
  Picture Draw(const GradePipelines& pipelines, DepthBlur* passes, float looks, FlareLights* flare = nullptr, float flares = 0,
               const LookPattern& pattern = {}, float grown = 1, const D3D12_RECT* only = nullptr, const Grade& look = {}) {
    const float mm = 12 / std::tan(40 * 0.00872664626f);
    const float focus = 2.5f, scale = mm * mm * 2.5f * (1080.0f / (2 * 24 * 1400.0f)) / (1 - mm / (1000 * focus));
    // GradeConstants and the rest as GradeFrame fills them in for a film without a look (plugin/overlay.cpp).
    float k[kConstants] = {1, 1, 0, 1, 0, 0, 1, 0, 1, 1, 1, 0, 1.0f / kWide, 1.0f / kHigh, kAspect, 0, 0, 1, 0, 0, 0, 0, 0, 1,
                                 0, 0, 0, 0, 0, 1, kDepthWide, kDepthHigh, 24 * grown, 1 / focus, scale * grown, passes ? -looks : looks, 1, 0, 0, pattern.turn,
                                 .5f, 0, pattern.inside, 0, 0, 0, 0, flares};
    k[27] = look.temperature;
    if (smear > 0) {
      k[50] = k[51] = smear / kHigh;   // for something that goes by 1
      k[52] = .2f;
      k[53] = 1;
    }
    GradeLut(look, k + 48);
    const auto target = targets_->GetCPUDescriptorHandleForHeapStart();
    const D3D12_VIEWPORT viewport{0, 0, kWide, kHigh, 0, 1};
    const D3D12_RECT all{0, 0, kWide, kHigh};
    ID3D12DescriptorHeap* heaps[] = {views_.Get()};
    list_->SetDescriptorHeaps(1, heaps);
    list_->SetGraphicsRootSignature(root_.Get());
    list_->SetGraphicsRoot32BitConstants(0, kConstants, k, 0);
    list_->SetGraphicsRootDescriptorTable(1, View(0));
    list_->SetGraphicsRootDescriptorTable(2, View(3));
    list_->SetGraphicsRootDescriptorTable(3, View(4));
    list_->SetGraphicsRootDescriptorTable(4, View(4 + DepthBlur::kViews));
    list_->SetGraphicsRootDescriptorTable(5, View(5 + DepthBlur::kViews));
    list_->SetGraphicsRootDescriptorTable(6, View(6 + DepthBlur::kViews));
    list_->SetGraphicsRootDescriptorTable(7, View(7 + DepthBlur::kViews));
    if (smear > 0) reach_.Draw(list_.Get(), pipelines.reach);
    if (flare) flare->Draw(list_.Get(), pipelines.flare);
    if (passes) passes->Draw(list_.Get(), pipelines.blur, 3, View(4), step_);
    list_->RSSetViewports(1, &viewport);
    list_->RSSetScissorRects(1, only ? only : &all);
    list_->OMSetRenderTargets(1, &target, FALSE, nullptr);
    list_->SetPipelineState(pipelines.grade);
    list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list_->DrawInstanced(3, 1, 0, 0);
    return Read();
  }
  D3D12_CPU_DESCRIPTOR_HANDLE LayerViews(UINT after = 0) {
    auto at = views_->GetCPUDescriptorHandleForHeapStart();
    at.ptr += (4ull + after) * step_;
    return at;
  }
  // Another picture in the place of the street's.
  template <class ColourOf>
  bool Show(ColourOf&& colour_of) {
    Turn(source_.Get(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    ComPtr<ID3D12Resource> buffer;
    const std::vector<uint32_t> colours = Coded(colour_of);
    if (!Upload(source_.Get(), colours.data(), kWide, kHigh, &buffer)) return false;
    Run();
    return true;
  }
  // Other distances, in metres, in the place of the street's.
  template <class MetresAt>
  bool Stand(MetresAt&& metres_at) {
    Turn(depth_.Get(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    ComPtr<ID3D12Resource> buffer;
    const std::vector<float> powers = Powers(metres_at);
    if (!Upload(depth_.Get(), powers.data(), kDepthWide, kDepthHigh, &buffer)) return false;
    Run();
    return true;
  }
  // How far the things go: 1, 0 or -1 across for each, of which `smear` makes pixels.
  template <class GoesAt>
  bool Go(GoesAt&& goes_at) {
    Turn(motion_.Get(), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    ComPtr<ID3D12Resource> buffer;
    std::vector<uint32_t> halves(kDepthWide * kDepthHigh);
    for (UINT y = 0; y < kDepthHigh; ++y) {
      for (UINT x = 0; x < kDepthWide; ++x) {
        const int goes = goes_at((x + .5f) / kDepthWide, (y + .5f) / kDepthHigh);
        halves[y * kDepthWide + x] = goes > 0 ? 0x3C00u : goes < 0 ? 0xBC00u : 0u;
      }
    }
    if (!Upload(motion_.Get(), halves.data(), kDepthWide, kDepthHigh, &buffer)) return false;
    Run();
    return true;
  }
  float smear = 0;
  UINT step() const { return step_; }
  ID3D12GraphicsCommandList* list() { return list_.Get(); }

  // What Direct3D had to say against any of it, when its checks are there (Windows' "Graphics Tools").
  int Complaints() {
    ComPtr<ID3D12InfoQueue> said;
    if (FAILED(device_.As(&said))) return 0;
    int bad = 0;
    for (UINT64 i = 0; i < said->GetNumStoredMessages(); ++i) {
      SIZE_T size = 0;
      said->GetMessage(i, nullptr, &size);
      std::vector<char> bytes(size);
      auto* message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
      if (FAILED(said->GetMessage(i, message, &size)) || message->Severity > D3D12_MESSAGE_SEVERITY_WARNING) continue;
      std::printf("Direct3D: %s\n", message->pDescription);
      ++bad;
    }
    return bad;
  }

 private:
  bool MakeRoot() {
    const D3D12_DESCRIPTOR_RANGE pictures{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 0, 0, 0}, depth{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 3, 0, 0},
        layers{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 4, 0, 0}, lights{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 7, 0, 0},
        lut{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 8, 0, 0}, motion{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 9, 0, 0},
        reach{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, MotionReach::kViews, 10, 0, 0};
    D3D12_ROOT_PARAMETER p[8]{};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    p[0].Constants.Num32BitValues = kConstants;
    p[1].ParameterType = p[2].ParameterType = p[3].ParameterType = p[4].ParameterType = p[5].ParameterType = p[6].ParameterType = p[7].ParameterType =
        D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[1].DescriptorTable = {1, &pictures};
    p[2].DescriptorTable = {1, &depth};
    p[3].DescriptorTable = {1, &layers};
    p[4].DescriptorTable = {1, &lights};
    p[5].DescriptorTable = {1, &lut};
    p[6].DescriptorTable = {1, &motion};
    p[7].DescriptorTable = {1, &reach};
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    const D3D12_ROOT_SIGNATURE_DESC desc{8, p, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> blob;
    return SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr)) &&
           SUCCEEDED(device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root_)));
  }
  template <class ColourOf>
  static std::vector<uint32_t> Coded(ColourOf&& colour_of) {
    std::vector<uint32_t> colours(kWide * kHigh);
    for (UINT y = 0; y < kHigh; ++y) {
      for (UINT x = 0; x < kWide; ++x) {
        const Colour c = colour_of((x + .5f) / kWide, (y + .5f) / kHigh);
        const auto ten = [](float v) { return static_cast<uint32_t>(std::lround(v * 1023)); };
        colours[y * kWide + x] = ten(c.r) | ten(c.g) << 10 | ten(c.b) << 20 | 3u << 30;
      }
    }
    return colours;
  }
  template <class MetresAt>
  static std::vector<float> Powers(MetresAt&& metres_at) {
    std::vector<float> powers(kDepthWide * kDepthHigh);
    for (UINT y = 0; y < kDepthHigh; ++y) {
      for (UINT x = 0; x < kDepthWide; ++x) powers[y * kDepthWide + x] = 1 / metres_at((x + .5f) / kDepthWide, (y + .5f) / kDepthHigh);
    }
    return powers;
  }
  bool MakePictures() {
    const std::vector<uint32_t> colours = Coded(ColourAt);
    const std::vector<float> powers = Powers([](float u, float v) { return MetresOf(ThingAt(u, v)); });
    D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 7 + DepthBlur::kViews + MotionReach::kViews, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (FAILED(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&views_)))) return false;
    heap = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
    if (FAILED(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&targets_)))) return false;
    step_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    if (!Texture(kWide, kHigh, kPicture, false, &source_) || !Texture(kDepthWide, kDepthHigh, DXGI_FORMAT_R32_FLOAT, false, &depth_) ||
        !Texture(kWide, kHigh, kPicture, true, &target_) || !Texture(kDepthWide, kDepthHigh, DXGI_FORMAT_R16G16_FLOAT, false, &motion_)) {
      return false;
    }
    ComPtr<ID3D12Resource> one, two, three;
    const std::vector<uint32_t> still(kDepthWide * kDepthHigh);
    if (!Upload(source_.Get(), colours.data(), kWide, kHigh, &one) || !Upload(depth_.Get(), powers.data(), kDepthWide, kDepthHigh, &two) ||
        !Upload(motion_.Get(), still.data(), kDepthWide, kDepthHigh, &three)) {
      return false;
    }
    Run();
    auto at = views_->GetCPUDescriptorHandleForHeapStart();
    for (ID3D12Resource* what : {source_.Get(), source_.Get(), source_.Get(), depth_.Get()}) {
      device_->CreateShaderResourceView(what, nullptr, at);
      at.ptr += step_;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC none{};
    none.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    none.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    none.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    none.Texture2D.MipLevels = 1;
    for (UINT i = 0; i < DepthBlur::kViews + 1; ++i) {
      device_->CreateShaderResourceView(nullptr, &none, at);
      at.ptr += step_;
    }
    LutTexture::NoView(device_.Get(), at);
    at.ptr += step_;
    device_->CreateShaderResourceView(motion_.Get(), nullptr, at);
    at.ptr += step_;
    if (!reach_.Make(device_.Get(), at, step_)) return false;
    device_->CreateRenderTargetView(target_.Get(), nullptr, targets_->GetCPUDescriptorHandleForHeapStart());
    return true;
  }
  bool Buffer(UINT64 size, D3D12_HEAP_TYPE type, ComPtr<ID3D12Resource>* out) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    const auto state = type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST;
    return SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(out->ReleaseAndGetAddressOf())));
  }
  bool Texture(UINT width, UINT height, DXGI_FORMAT format, bool target, ComPtr<ID3D12Resource>* out) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    if (target) desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    const auto state = target ? D3D12_RESOURCE_STATE_RENDER_TARGET : D3D12_RESOURCE_STATE_COPY_DEST;
    return SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(out->ReleaseAndGetAddressOf())));
  }
  static UINT PitchOf(UINT width) { return (width * 4 + 255) & ~255u; }
  static D3D12_TEXTURE_COPY_LOCATION Rows(ID3D12Resource* buffer, DXGI_FORMAT format, UINT width, UINT height) {
    D3D12_TEXTURE_COPY_LOCATION at{};
    at.pResource = buffer;
    at.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    at.PlacedFootprint.Footprint = {format, width, height, 1, PitchOf(width)};
    return at;
  }
  static D3D12_TEXTURE_COPY_LOCATION Whole(ID3D12Resource* texture) {
    D3D12_TEXTURE_COPY_LOCATION at{};
    at.pResource = texture;
    at.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    return at;
  }
  void Turn(ID3D12Resource* what, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Transition = {what, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list_->ResourceBarrier(1, &barrier);
  }
  bool Upload(ID3D12Resource* to, const void* data, UINT width, UINT height, ComPtr<ID3D12Resource>* buffer) {
    if (!Buffer(static_cast<UINT64>(PitchOf(width)) * height, D3D12_HEAP_TYPE_UPLOAD, buffer)) return false;
    char* at = nullptr;
    if (FAILED((*buffer)->Map(0, nullptr, reinterpret_cast<void**>(&at)))) return false;
    for (size_t y = 0; y < height; ++y) std::memcpy(at + y * PitchOf(width), static_cast<const char*>(data) + y * width * 4, width * 4);
    (*buffer)->Unmap(0, nullptr);
    const auto from = Rows(buffer->Get(), to->GetDesc().Format, width, height), into = Whole(to);
    list_->CopyTextureRegion(&into, 0, 0, 0, &from, nullptr);
    Turn(to, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
    return true;
  }
  void Run() {
    list_->Close();
    ID3D12CommandList* lists[] = {list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), ++value_);
    fence_->SetEventOnCompletion(value_, event_);
    WaitForSingleObject(event_, INFINITE);
    allocator_->Reset();
    list_->Reset(allocator_.Get(), nullptr);
  }
  Picture Read() {
    Picture picture(kWide * kHigh);
    ComPtr<ID3D12Resource> buffer;
    if (!Buffer(static_cast<UINT64>(PitchOf(kWide)) * kHigh, D3D12_HEAP_TYPE_READBACK, &buffer)) return picture;
    Turn(target_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const auto from = Whole(target_.Get()), into = Rows(buffer.Get(), kPicture, kWide, kHigh);
    list_->CopyTextureRegion(&into, 0, 0, 0, &from, nullptr);
    Turn(target_.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    Run();
    char* at = nullptr;
    if (FAILED(buffer->Map(0, nullptr, reinterpret_cast<void**>(&at)))) return picture;
    for (size_t y = 0; y < kHigh; ++y) {
      for (size_t x = 0; x < kWide; ++x) {
        uint32_t v = 0;
        std::memcpy(&v, at + y * PitchOf(kWide) + x * 4, 4);
        picture[y * kWide + x] = {(v & 1023) / 1023.0f, (v >> 10 & 1023) / 1023.0f, (v >> 20 & 1023) / 1023.0f};
      }
    }
    const D3D12_RANGE none{0, 0};
    buffer->Unmap(0, &none);
    return picture;
  }
  D3D12_GPU_DESCRIPTOR_HANDLE View(UINT i) {
    auto at = views_->GetGPUDescriptorHandleForHeapStart();
    at.ptr += static_cast<UINT64>(i) * step_;
    return at;
  }

  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  ComPtr<ID3D12Fence> fence_;
  HANDLE event_ = nullptr;
  UINT64 value_ = 0;
  ComPtr<ID3D12RootSignature> root_;
  ComPtr<ID3D12DescriptorHeap> views_, targets_;
  ComPtr<ID3D12Resource> source_, depth_, motion_, target_;
  MotionReach reach_;
  UINT step_ = 0;
};

// How alike two pictures are, in decibels (each 6 is half the difference), and the most any place differs.
double Alike(const Picture& a, const Picture& b, double* most) {
  double sum = 0;
  *most = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    for (const double d : {double{a[i].r} - b[i].r, double{a[i].g} - b[i].g, double{a[i].b} - b[i].b}) {
      sum += d * d;
      *most = std::max(*most, std::fabs(d));
    }
  }
  return -10 * std::log10(std::max(1e-12, sum / (static_cast<double>(a.size()) * 3)));
}

// The places whose surroundings, `pixels` around them, are all of one thing.
template <class Do>
void Within(Thing thing, int pixels, Do&& each) {
  for (int y = 0; y < static_cast<int>(kHigh); ++y) {
    for (int x = 0; x < static_cast<int>(kWide); ++x) {
      bool all = true;
      for (int j = -1; j <= 1 && all; ++j) {
        for (int i = -1; i <= 1 && all; ++i) {
          const float u = (x + i * pixels + .5f) / kWide, v = (y + j * pixels + .5f) / kHigh;
          all = u > 0 && u < 1 && v > 0 && v < 1 && ThingAt(u, v) == thing;
        }
      }
      if (all) each(static_cast<size_t>(y) * kWide + static_cast<size_t>(x));
    }
  }
}

// The middle of the light on the wall at the row and column of 8 a picture's height, where its blurred disc is.
void MiddleOfLight(const Picture& picture, int column, int row, double out[2]) {
  const int cell = static_cast<int>(kHigh) / 8, x0 = column * cell, y0 = row * cell;
  double sum = 0;
  out[0] = out[1] = 0;
  for (int y = y0 + 24; y < y0 + cell - 24; ++y) {
    for (int x = x0 + 24; x < x0 + cell - 24; ++x) {
      // Of all but the wall's green, which its rows make uneven.
      const double light = std::max(0.0, picture[static_cast<size_t>(y) * kWide + static_cast<size_t>(x)].g - .32);
      sum += light;
      out[0] += light * (x + .5 - (x0 + cell * .5));
      out[1] += light * (y + .5 - (y0 + cell * .5));
    }
  }
  for (int i = 0; i < 2; ++i) out[i] = sum > 0 ? out[i] / sum : 1e9;
}

// The mean light of a square of the picture, `half` pixels to each side of a place.
double LightAt(const Picture& picture, float u, float v, int half) {
  double sum = 0;
  int count = 0;
  for (int y = static_cast<int>(v * kHigh) - half; y <= static_cast<int>(v * kHigh) + half; ++y) {
    for (int x = static_cast<int>(u * kWide) - half; x <= static_cast<int>(u * kWide) + half; ++x) {
      if (x < 0 || y < 0 || x >= static_cast<int>(kWide) || y >= static_cast<int>(kHigh)) continue;
      const Colour& c = picture[static_cast<size_t>(y) * kWide + static_cast<size_t>(x)];
      sum += (double{c.r} + c.g + c.b) / 3;
      ++count;
    }
  }
  return count ? sum / count : 0;
}

void TheLensFlaresFromLights(Card& card, const GradePipelines& pipelines) {
  FlareLights flare;
  CHECK(pipelines.flare && flare.Make(card.device(), card.LayerViews(DepthBlur::kViews)));
  if (!pipelines.flare) return;
  const auto packed = [](float ghosts, float streak) {
    Grade grade;
    grade.flare = ghosts;
    grade.streak = streak;
    return FlarePacked(grade);
  };
  // A dark picture with one white light, `radius` of the picture's height.
  const auto lamp = [](float at_u, float at_v, float radius) {
    return [=](float u, float v) {
      const float x = (u - at_u) * kAspect, y = v - at_v;
      return x * x + y * y < radius * radius ? Colour{1, 1, 1} : Colour{.05f, .05f, .05f};
    };
  };
  CHECK(card.Show(lamp(.25f, .3f, .03f)));
  const Picture plain = card.Draw(pipelines, nullptr, 0, &flare, 0);
  const Picture ghosts = card.Draw(pipelines, nullptr, 0, &flare, packed(1, 0)), streaks = card.Draw(pipelines, nullptr, 0, &flare, packed(0, 1));
  double most = 0;
  Alike(card.Draw(pipelines, nullptr, 0), plain, &most);
  CHECK(most == 0 && std::fabs(LightAt(plain, .73f, .684f, 4) - .05) < .002);
  // A ghost stands across the middle from the light, .92 as far from it; the streak runs level through the light alone.
  std::printf("a ghost %.3f, beside the light %.3f, the streak %.3f by the light and %.3f far from it\n", LightAt(ghosts, .73f, .684f, 4),
              LightAt(ghosts, .32f, .3f, 4), LightAt(streaks, .35f, .3f, 0), LightAt(streaks, .8f, .3f, 0));
  CHECK(LightAt(ghosts, .73f, .684f, 4) > .10 && LightAt(ghosts, .32f, .3f, 4) > .08);
  CHECK(LightAt(streaks, .35f, .3f, 0) > .25 && LightAt(streaks, .8f, .3f, 0) > .07);
  CHECK(std::fabs(LightAt(streaks, .5f, .6f, 4) - .05) < .004);
  // The light moved by a few pixels at a time, over the borders of the blocks it is looked for in: the flare follows, and never
  // jumps in brightness.
  double last = 0, jump = 0, least = 1;
  for (int i = 0; i < 16; ++i) {
    const float u = .30f + i * .004f;
    CHECK(card.Show(lamp(u, .322f, .03f)));
    const double now = LightAt(card.Draw(pipelines, nullptr, 0, &flare, packed(1, 0)), .5f - (u - .5f) * .92f, .5f - (.322f - .5f) * .92f, 4);
    if (i) jump = std::max(jump, std::fabs(now - last));
    least = std::min(least, now);
    last = now;
  }
  std::printf("a ghost followed: %.3f at the least, %.4f from one place to the next\n", least, jump);
  CHECK(least > .10 && jump < .03);
  // A white sky is no light.
  CHECK(card.Show([](float, float v) { return v < .45f ? Colour{1, 1, 1} : Colour{.05f, .05f, .05f}; }));
  Alike(card.Draw(pipelines, nullptr, 0, &flare, 0), card.Draw(pipelines, nullptr, 0, &flare, packed(1, 1)), &most);
  CHECK(most < .01);
  flare.Release();
}

// The card's picture through a LUT is the one the CPU makes for stills and videos, colour for colour.
void TheLutIsTheSameOnTheCard(Card& card, const GradePipelines& pipelines) {
  // Every colour of a cube of 100 steps a side, in no order that follows the picture.
  const auto colours = [](float u, float v) {
    const auto i = static_cast<uint32_t>(v * kHigh) * kWide + static_cast<uint32_t>(u * kWide);
    const uint32_t n = i * 7919u % 1000000u;
    return Colour{n % 100 / 99.0f, n / 100 % 100 / 99.0f, n / 10000 / 99.0f};
  };
  CHECK(card.Show(colours));
  LutTexture texture;
  for (const int size : {2, 17, 65}) {
    CubeLut lut;
    lut.size = size;
    lut.id = 1000 + static_cast<uint64_t>(size);
    lut.low[1] = -0.1f;
    lut.high[2] = 1.2f;
    for (int i = 0; i < size * size * size; ++i) {
      const float r = static_cast<float>(i % size) / (size - 1), g = static_cast<float>(i / size % size) / (size - 1), b = static_cast<float>(i / size / size) / (size - 1);
      lut.table.insert(lut.table.end(), {b * b, 1 - r * g, std::sqrt(g) * (0.3f + 0.7f * r)});
    }
    Grade grade;
    grade.lut = std::make_shared<const CubeLut>(lut);
    grade.lut_strength = size == 17 ? 0.6f : 1.0f;
    grade.temperature = 0.3f;
    CHECK(!texture.Settled(lut) && texture.Make(card.device(), card.list(), card.LayerViews(DepthBlur::kViews + 1), lut) && texture.Shows(lut));
    const Picture drawn = card.Draw(pipelines, nullptr, 0, nullptr, 0, {}, 1, nullptr, grade);
    Picture16 made;
    made.width = kWide;
    made.height = kHigh;
    made.rgb.resize(static_cast<size_t>(kWide) * kHigh * 3);
    for (UINT y = 0; y < kHigh; ++y) {
      for (UINT x = 0; x < kWide; ++x) {
        const Colour c = colours((x + .5f) / kWide, (y + .5f) / kHigh);
        const float three[3] = {c.r, c.g, c.b};
        // As the picture's ten bits have it.
        for (size_t i = 0; i < 3; ++i) {
          made.rgb[(static_cast<size_t>(y) * kWide + x) * 3 + i] = static_cast<uint16_t>(std::lround(std::lround(three[i] * 1023) / 1023.0 * 65535));
        }
      }
    }
    GradePicture(grade, 0, &made);
    double worst = 0;
    for (size_t i = 0; i < drawn.size(); ++i) {
      const float three[3] = {drawn[i].r, drawn[i].g, drawn[i].b};
      for (size_t c = 0; c < 3; ++c) worst = std::max(worst, std::fabs(three[c] - made.rgb[i * 3 + c] / 65535.0));
    }
    std::printf("a LUT of %d points: the card and the CPU %.5f apart at the most\n", size, worst);
    CHECK(worst < 0.5 / 1023 + 1e-4);   // as near as ten bits can say it
  }
  texture.Release();
  LutTexture::NoView(card.device(), card.LayerViews(DepthBlur::kViews + 1));
}

// The disc a small light far out of focus becomes, of so many frames averaged as a still does: how uneven it is (the spread
// of its light over its mean), its middle against the rest, all its light together, and its quarter to the left and up
// against the one to the right and down.
struct DiscSeen {
  double uneven = 0, middle = 0, light = 0, quarter = 0;
};
constexpr float kLightU = .4f, kLightV = .15f;
constexpr float kGrown = 3;           // a part of a still, so that the disc is as large as one ever is
constexpr double kDisc = 15.5 * kGrown;   // its radius, of a wall 20 m away
D3D12_RECT Around(double u, double v, int half) {
  const LONG x = std::lround(u * kWide), y = std::lround(v * kHigh);
  return {x - half, y - half, x + half, y + half};
}
// The mean light of the green of a square of `samples` frames, by its rows.
std::vector<double> LightOf(Card& card, const GradePipelines& pipelines, DepthBlur* passes, int samples, const D3D12_RECT& square, float grown) {
  std::vector<double> light(static_cast<size_t>(square.right - square.left) * static_cast<size_t>(square.bottom - square.top));
  for (int sample = 0; sample < samples; ++sample) {
    const Picture one = card.Draw(pipelines, passes, passes ? 128.0f : 256.0f, nullptr, 0, LookPatternOf(sample, samples), grown, &square);
    size_t i = 0;
    for (LONG y = square.top; y < square.bottom; ++y) {
      for (LONG x = square.left; x < square.right; ++x) {
        const double g = one[static_cast<size_t>(y) * kWide + static_cast<size_t>(x)].g;
        light[i++] += g * g / samples;
      }
    }
  }
  return light;
}
DiscSeen DiscOfLight(Card& card, const GradePipelines& pipelines, DepthBlur* passes, int samples) {
  const D3D12_RECT square = Around(kLightU, kLightV, 60);
  const std::vector<double> light = LightOf(card, pipelines, passes, samples, square, kGrown);
  DiscSeen seen;
  double sum = 0, squares = 0, middle = 0, sides[2] = {};
  int count = 0, inner = 0;
  size_t i = 0;
  for (LONG y = square.top; y < square.bottom; ++y) {
    for (LONG x = square.left; x < square.right; ++x) {
      const double across = x + .5 - double{kLightU} * kWide, down = y + .5 - double{kLightV} * kHigh, far_off = std::hypot(across, down);
      const double here = light[i++] - .0025;   // without the wall's own
      seen.light += here;
      if (far_off < 2) {
        middle += here;
        ++inner;
      } else if (far_off > 5 && far_off < kDisc * .85) {
        sum += here;
        squares += here * here;
        ++count;
        if (std::min(across, down) > 4) sides[1] += here;
        if (std::max(across, down) < -4) sides[0] += here;
      }
    }
  }
  const double mean = sum / count;
  seen.uneven = std::sqrt(std::max(0.0, squares / count - mean * mean)) / mean;
  seen.middle = middle / inner / mean;
  seen.quarter = sides[0] / sides[1];
  return seen;
}
// A dark picture with one white light, `radius` of its height, whose edge takes the pixels it crosses in part.
auto SmallLight(float radius, float at_u = kLightU, float at_v = kLightV) {
  return [=](float u, float v) {
    const float part = std::clamp((radius - std::hypot((u - at_u) * kAspect, v - at_v)) * kHigh + .5f, 0.0f, 1.0f);
    const float c = std::sqrt(.0025f + .9975f * part);
    return Colour{c, c, c};
  };
}

void ASmallLightsDiscIsEven(Card& card, const GradePipelines& pipelines, DepthBlur& blur) {
  CHECK(card.Show(SmallLight(.002f)));
  // Pixel by pixel, the more frames the evener, at every number of them; the passes in the one frame that is watched.
  DiscSeen last;
  double most = 0, least = 1e9;
  for (const int frames : {1, 8, 17, 21, 34}) {
    const DiscSeen seen = DiscOfLight(card, pipelines, nullptr, frames);
    std::printf("a small light's disc of %d frames is uneven by %.3f, its middle %.2f of the rest, its light %.0f\n", frames, seen.uneven, seen.middle, seen.light);
    CHECK(frames == 1 || (seen.uneven < last.uneven && seen.middle < 1.25));
    CHECK(seen.uneven < (frames == 1 ? 1.2 : frames == 8 ? .2 : .08));
    most = std::max(most, seen.light);
    least = std::min(least, seen.light);
    last = seen;
  }
  const DiscSeen watched = DiscOfLight(card, pipelines, &blur, 1);
  std::printf("as it is watched it is uneven by %.3f, its middle %.2f of the rest, its light %.0f\n", watched.uneven, watched.middle, watched.light);
  CHECK(watched.uneven < .3 && watched.middle < 1.35);
  // However it is made, it is as bright.
  CHECK(most < least * 1.02 && std::fabs(watched.light / last.light - 1) < .05);
}

// A lamp on something small, 20 m away, before a building a metre behind it and, to the left and up, the sky behind both:
// surfaces whose discs differ by less than a pixel. None of their edges shows in the lamp's disc.
void ADiscHasNoEdgeInIt(Card& card, const GradePipelines& pipelines, DepthBlur& blur) {
  CHECK(card.Show(SmallLight(.0042f)));
  CHECK(card.Stand([](float u, float v) {
    const float x = (u - kLightU) * kAspect, y = v - kLightV;
    if (std::fabs(x) < .0075f && std::fabs(y) < .014f) return 20.0f;
    return x < -.003f && y < -.003f ? 22.4f : 21.0f;
  }));
  const double still = DiscOfLight(card, pipelines, nullptr, 8).quarter, watched = DiscOfLight(card, pipelines, &blur, 1).quarter;
  std::printf("before the sky a disc is %.2f as bright as before a building, %.2f as it is watched\n", still, watched);
  CHECK(std::fabs(still - 1) < .03 && std::fabs(watched - 1) < .08);
  CHECK(card.Stand([](float u, float v) { return MetresOf(ThingAt(u, v)); }));
}

// A white post near the camera before the dark wall, and before a white one a dark post: its blurred outline has no line in it.
void ABlurredOutlineIsSoft(Card& card, const GradePipelines& pipelines, DepthBlur& blur) {
  const D3D12_RECT square = Around(.24, .75, 8);
  const int wide = square.right - square.left;
  for (const bool white : {true, false}) {
    CHECK(card.Show([=](float u, float v) { return (ThingAt(u, v) == Thing::Post) == white ? Colour{1, 1, 1} : Colour{.05f, .05f, .05f}; }));
    for (DepthBlur* passes : {static_cast<DepthBlur*>(nullptr), &blur}) {
      const std::vector<double> light = LightOf(card, pipelines, passes, passes ? 1 : 8, square, 1);
      double most = 0;
      for (int x = 0; x + 1 < wide; ++x) {
        double step = 0;
        for (int y = 0; y < wide; ++y) {
          const size_t i = static_cast<size_t>(y * wide + x);
          step += (std::sqrt(light[i + 1]) - std::sqrt(light[i])) / wide;
        }
        most = std::max(most, std::fabs(step));
      }
      std::printf("the outline of a blurred %s post steps by %.3f at the most%s\n", white ? "white" : "dark", most, passes ? " as it is watched" : "");
      CHECK(most < (passes ? .04 : .03));
    }
  }
}

// An even bright wall, as a sky by day: out of focus it is as bright as it was.
void AnEvenSkyStaysAsBright(Card& card, const GradePipelines& pipelines, DepthBlur& blur) {
  for (const float own : {.8f, .84f, .9f, .96f}) {
    CHECK(card.Show([=](float, float) { return Colour{own, own, own}; }));
    for (DepthBlur* passes : {static_cast<DepthBlur*>(nullptr), &blur}) {
      const std::vector<double> light = LightOf(card, pipelines, passes, 1, Around(kLightU, kLightV, 4), 1);
      double off = 0;
      for (const double one : light) off = std::max(off, std::fabs(std::sqrt(one) - own));
      std::printf("an even wall of %.2f is off by %.4f at the most%s\n", own, off, passes ? " as it is watched" : "");
      CHECK(off < .002);   // two steps of the picture's 10 bits
    }
  }
}

// A small light on the wall right beside the blurred post: its disc has no bright middle there either.
void ADiscBesideAPostHasNoBrightMiddle(Card& card, const GradePipelines& pipelines) {
  constexpr float kU = .24f + 16.0f / kWide, kV = .75f;
  CHECK(card.Show(SmallLight(.0015f, kU, kV)));
  const D3D12_RECT square = Around(kU, kV, 16);
  const std::vector<double> light = LightOf(card, pipelines, nullptr, 8, square, 1);
  double sums[2] = {};
  int counts[2] = {};
  size_t i = 0;
  for (LONG y = square.top; y < square.bottom; ++y) {
    for (LONG x = square.left; x < square.right; ++x, ++i) {
      const double across = x + .5 - double{kU} * kWide, far_off = std::hypot(across, y + .5 - double{kV} * kHigh);
      if (far_off > 12 || (far_off > 1.5 && (far_off < 3 || across < 0))) continue;
      const int ring = far_off > 1.5;
      sums[ring] += light[i] - .0025;
      ++counts[ring];
    }
  }
  const double middle = sums[0] / counts[0] / (sums[1] / counts[1]);
  std::printf("beside a blurred post the middle of a light's disc is %.2f of the rest\n", middle);
  CHECK(middle < 1.3);
}

// Things that go across while the shutter is open: each is smeared along its own way and by its length, half to each side, what
// stands stays sharp, and no light is lost.
void ThingsThatGoAreSmeared(Card& card, const GradePipelines& pipelines, DepthBlur& blur, const Picture& sharp) {
  constexpr int kWay = 40;
  double most = 0;
  const auto at = [](float u, float v) { return static_cast<size_t>(v * kHigh) * kWide + static_cast<size_t>(u * kWide); };
  const auto across = [&](const Picture& picture, float u, float v, int pixels) { return picture[at(u, v) + pixels]; };
  card.smear = kWay;
  // Nothing goes: not a pixel is another.
  Alike(sharp, card.Draw(pipelines, nullptr, 0), &most);
  CHECK(most == 0);

  // Someone goes along the wall.
  CHECK(card.Go([](float u, float v) { return ThingAt(u, v) == Thing::Person; }));
  const Picture goes = card.Draw(pipelines, nullptr, 0);
  double worst = 0;
  Within(Thing::Wall, kWay / 2 + 6, [&](size_t i) { worst = std::max(worst, std::fabs(double{goes[i].r} - sharp[i].r) + std::fabs(double{goes[i].g} - sharp[i].g)); });
  Within(Thing::Post, 6, [&](size_t i) { worst = std::max(worst, std::fabs(double{goes[i].b} - sharp[i].b)); });
  // The body's left edge, at .6 - .17 / kAspect: how much of them is on each side of it, from the light of their red.
  const float edge = .6f - .17f / kAspect;
  double part[5];
  const int far_off[5] = {-26, -12, 0, 12, 26};
  for (int i = 0; i < 5; ++i) {
    double light = 0;
    int count = 0;
    for (int y = 700; y < 1000; ++y) light += std::pow(across(goes, edge, y / float{kHigh}, far_off[i]).r, 2.0), ++count;
    part[i] = light / count / .38;   // of the stripes' mean light: (.75^2 + .45^2) / 2
  }
  std::printf("someone who goes: the rest off by %.4f; across their edge %.2f %.2f %.2f %.2f %.2f of them\n", worst, part[0], part[1], part[2], part[3], part[4]);
  CHECK(worst < .004);
  CHECK(part[0] < .02 && part[1] > .08 && part[1] < .35 && part[2] > .3 && part[2] < .7 && part[3] > .6 && part[4] > .8);

  // They are followed: the wall goes by, they stay sharp and none of them is on it.
  CHECK(card.Go([](float u, float v) { return ThingAt(u, v) == Thing::Wall ? -1 : 0; }));
  for (DepthBlur* passes : {static_cast<DepthBlur*>(nullptr), &blur}) {
    const Picture followed = card.Draw(pipelines, passes, passes ? 128.0f : 0.0f);
    double red = 0, own = 0, light = 0, was = 0;
    Within(Thing::Person, 6, [&](size_t i) { own = std::max(own, std::fabs(double{followed[i].r} - sharp[i].r)); });
    Within(Thing::Wall, passes ? 28 : 3, [&](size_t i) {
      red = std::max(red, double{followed[i].r} - sharp[i].r);
      light += double{followed[i].g} * followed[i].g;
      was += double{sharp[i].g} * sharp[i].g;
    });
    // A light of the wall, 13 pixels wide, is a streak: as long as the way with it.
    const int row = static_cast<int>(2.5 / 8 * kHigh);
    int streak = 0;
    for (int x = static_cast<int>(2 * kHigh / 8.0); x < static_cast<int>(3 * kHigh / 8.0); ++x) streak += followed[static_cast<size_t>(row) * kWide + x].g > .36f;
    std::printf("followed%s: they are off by %.4f, red on the wall %.4f, its light %.3f of what it was, a light %d pixels long\n", passes ? " and out of focus" : "", own, red, light / was, streak);
    CHECK(own < .004 && red < .02 && light / was > .9 && light / was < (passes ? 1.2 : 1.1));   // out of focus it has the lights' discs
    if (!passes) CHECK(streak > kWay + 4 && streak < kWay + 18);
  }
  card.smear = 0;
  CHECK(card.Go([](float, float) { return 0; }));
}

}  // namespace

int main() {
  Card card;
  if (!card.Open()) {
    std::puts("no software renderer here: nothing drawn");
    return test::Finish("depth_blur_tests");
  }
  GradePipelines pipelines;
  CHECK(!pipelines.Made(kPicture) && !pipelines.Coming());
  pipelines.Ask(card.device(), card.root(), kPicture);
  CHECK(pipelines.For(kPicture) && pipelines.Coming() && !pipelines.Made(DXGI_FORMAT_R8G8B8A8_UNORM));
  while (!pipelines.Made(kPicture)) Sleep(5);
  CHECK(!pipelines.Coming() && pipelines.Made(kPicture));
  CHECK(pipelines.grade && pipelines.smoke && pipelines.blur.of[0] && pipelines.blur.of[1] && pipelines.blur.of[2]);
  DepthBlur blur;
  std::string why;
  CHECK(!blur.Fits(kWide, kHigh));
  CHECK(blur.Make(card.device(), kWide, kHigh, card.LayerViews(), card.step(), &why));
  CHECK(blur.Fits(kWide, kHigh) && !blur.Fits(kHigh, kWide));
  if (!pipelines.grade || !blur.Fits(kWide, kHigh)) return test::Finish("depth_blur_tests");

  const Picture sharp = card.Draw(pipelines, nullptr, 0);
  const Picture still = card.Draw(pipelines, nullptr, 256), watched = card.Draw(pipelines, &blur, 128);
  // A film without a look leaves the picture as it was.
  double most = 0;
  Picture seen(sharp.size());
  for (UINT y = 0; y < kHigh; ++y) {
    for (UINT x = 0; x < kWide; ++x) seen[y * kWide + x] = ColourAt((x + .5f) / kWide, (y + .5f) / kHigh);
  }
  Alike(seen, sharp, &most);
  CHECK(most < .003);
  // What is watched looks as the still does, and both are blurred.
  double widest = 0;
  const double blurred = Alike(sharp, still, &most), alike = Alike(still, watched, &widest);
  std::printf("blurred %.1f dB from sharp; watched %.1f dB from a still, %.3f at the most\n", blurred, alike, widest);
  CHECK(blurred < 28);
  CHECK(alike > 41 && widest < .16);
  // Someone in focus is as sharp as without the blur, but for the outline.
  for (const Picture* one : {&still, &watched}) {
    double worst = 0;
    Within(Thing::Person, 4, [&](size_t i) { worst = std::max(worst, std::fabs(double{(*one)[i].r} - sharp[i].r)); });
    CHECK(worst < .004);
    // None of their red lies on the wall behind them, and none of the wall's light is lost.
    double red = 0, light = 0, was = 0;
    Within(Thing::Wall, 28, [&](size_t i) {
      red = std::max(red, double{(*one)[i].r});
      light += double{(*one)[i].g} * (*one)[i].g;
      was += double{sharp[i].g} * sharp[i].g;
    });
    // A light's disc lies around where the light is.
    double middle[2];
    MiddleOfLight(*one, 2, 2, middle);
    std::printf("sharp within %.4f, red on the wall %.4f, light %.3f of what it was, a light's disc off by %.2f, %.2f pixels\n", worst, red,
                light / was, middle[0], middle[1]);
    CHECK(std::fabs(middle[0]) < .3 && std::fabs(middle[1]) < .3);
    CHECK(red < .02);
    CHECK(light / was > .9 && light / was < 1.35);
  }
  ThingsThatGoAreSmeared(card, pipelines, blur, sharp);
  ASmallLightsDiscIsEven(card, pipelines, blur);
  ADiscHasNoEdgeInIt(card, pipelines, blur);
  ABlurredOutlineIsSoft(card, pipelines, blur);
  AnEvenSkyStaysAsBright(card, pipelines, blur);
  ADiscBesideAPostHasNoBrightMiddle(card, pipelines);
  TheLensFlaresFromLights(card, pipelines);
  TheLutIsTheSameOnTheCard(card, pipelines);
  CHECK(card.Complaints() == 0);
  // Made anew, and let go of while it is still at work.
  pipelines.Ask(card.device(), card.root(), DXGI_FORMAT_R8G8B8A8_UNORM);
  CHECK(pipelines.For(DXGI_FORMAT_R8G8B8A8_UNORM) && !pipelines.grade);
  pipelines.Release();
  CHECK(!pipelines.Coming() && !pipelines.grade && !pipelines.For(DXGI_FORMAT_R8G8B8A8_UNORM));
  blur.Release();
  return test::Finish("depth_blur_tests");
}
