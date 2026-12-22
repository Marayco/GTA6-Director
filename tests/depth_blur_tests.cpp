// The grade's shaders and the two ways its depth of field is made (plugin/depth_blur.h), drawn by Windows' own software
// renderer: what is watched, in small passes, has to look as what is exported, pixel by pixel.

#include "plugin/depth_blur.cpp"
#include "plugin/grade_pipelines.cpp"

#include <d3d12sdklayers.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "check.h"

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
constexpr int kConstants = 44;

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
  Picture Draw(const GradePipelines& pipelines, DepthBlur* passes, float looks) {
    const float mm = 12 / std::tan(40 * 0.00872664626f);
    const float focus = 2.5f, scale = mm * mm * 2.5f * (1080.0f / (2 * 24 * 1400.0f)) / (1 - mm / (1000 * focus));
    // GradeConstants and the rest as GradeFrame fills them in for a film without a look (plugin/overlay.cpp).
    const float k[kConstants] = {1, 1, 0, 1, 0, 0, 1, 0, 1, 1, 1, 0, 1.0f / kWide, 1.0f / kHigh, kAspect, 0, 0, 1, 0, 0, 0, 0, 0, 1,
                                 0, 0, 0, 0, 0, 1, kDepthWide, kDepthHigh, 24, 1 / focus, scale, passes ? -looks : looks, 1, 0, 0, 0,
                                 .5f, 0, .5f, 0};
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
    if (passes) passes->Draw(list_.Get(), pipelines.blur, 3, View(4), step_);
    list_->RSSetViewports(1, &viewport);
    list_->RSSetScissorRects(1, &all);
    list_->OMSetRenderTargets(1, &target, FALSE, nullptr);
    list_->SetPipelineState(pipelines.grade);
    list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list_->DrawInstanced(3, 1, 0, 0);
    return Read();
  }
  D3D12_CPU_DESCRIPTOR_HANDLE LayerViews() {
    auto at = views_->GetCPUDescriptorHandleForHeapStart();
    at.ptr += 4ull * step_;
    return at;
  }
  UINT step() const { return step_; }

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
        layers{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 4, 0, 0};
    D3D12_ROOT_PARAMETER p[4]{};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    p[0].Constants.Num32BitValues = kConstants;
    p[1].ParameterType = p[2].ParameterType = p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[1].DescriptorTable = {1, &pictures};
    p[2].DescriptorTable = {1, &depth};
    p[3].DescriptorTable = {1, &layers};
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    const D3D12_ROOT_SIGNATURE_DESC desc{4, p, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> blob;
    return SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr)) &&
           SUCCEEDED(device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root_)));
  }
  bool MakePictures() {
    std::vector<uint32_t> colours(kWide * kHigh);
    std::vector<float> powers(kDepthWide * kDepthHigh);
    for (UINT y = 0; y < kHigh; ++y) {
      for (UINT x = 0; x < kWide; ++x) {
        const Colour c = ColourAt((x + .5f) / kWide, (y + .5f) / kHigh);
        const auto ten = [](float v) { return static_cast<uint32_t>(std::lround(v * 1023)); };
        colours[y * kWide + x] = ten(c.r) | ten(c.g) << 10 | ten(c.b) << 20 | 3u << 30;
      }
    }
    for (UINT y = 0; y < kDepthHigh; ++y) {
      for (UINT x = 0; x < kDepthWide; ++x) {
        powers[y * kDepthWide + x] = 1 / MetresOf(ThingAt((x + .5f) / kDepthWide, (y + .5f) / kDepthHigh));
      }
    }
    D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4 + DepthBlur::kViews, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (FAILED(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&views_)))) return false;
    heap = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
    if (FAILED(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&targets_)))) return false;
    step_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    if (!Texture(kWide, kHigh, kPicture, false, &source_) || !Texture(kDepthWide, kDepthHigh, DXGI_FORMAT_R32_FLOAT, false, &depth_) ||
        !Texture(kWide, kHigh, kPicture, true, &target_)) {
      return false;
    }
    ComPtr<ID3D12Resource> one, two;
    if (!Upload(source_.Get(), colours.data(), kWide, kHigh, &one) || !Upload(depth_.Get(), powers.data(), kDepthWide, kDepthHigh, &two)) return false;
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
    for (UINT i = 0; i < DepthBlur::kViews; ++i) {
      device_->CreateShaderResourceView(nullptr, &none, at);
      at.ptr += step_;
    }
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
  ComPtr<ID3D12Resource> source_, depth_, target_;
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
  CHECK(card.Complaints() == 0);
  // Made anew, and let go of while it is still at work.
  pipelines.Ask(card.device(), card.root(), DXGI_FORMAT_R8G8B8A8_UNORM);
  CHECK(pipelines.For(DXGI_FORMAT_R8G8B8A8_UNORM) && !pipelines.grade);
  pipelines.Release();
  CHECK(!pipelines.Coming() && !pipelines.grade && !pipelines.For(DXGI_FORMAT_R8G8B8A8_UNORM));
  blur.Release();
  return test::Finish("depth_blur_tests");
}
