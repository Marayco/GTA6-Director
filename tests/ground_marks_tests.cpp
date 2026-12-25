// The marks on the ground (core/ground_marks.h), as triangles and as the card draws them with the game's depth
// (plugin/marks_pass.h), by Windows' own software renderer.
//
//   ground_marks_tests.exe                          the tests
//   ground_marks_tests.exe draw <marks> <picture>   the marks of a text file over a picture, to look at (Draw below)

#include "plugin/marks_pass.cpp"

#include <d3d12sdklayers.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/cast.h"
#include "core/scene_depth.h"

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

constexpr float kPi = 3.14159265f;
constexpr uint32_t kAmber = 0xFFB224;
constexpr DepthRange kRange{0.15f, 10000.0f, 1};   // as plugin/scene_depth.inl has the game's

using Pixels = std::vector<uint32_t>;   // red in the lowest byte
int Channel(uint32_t rgba, int i) { return static_cast<int>(rgba >> (i * 8) & 255); }
int Apart(uint32_t a, uint32_t b) {
  return std::max({std::abs(Channel(a, 0) - Channel(b, 0)), std::abs(Channel(a, 1) - Channel(b, 1)), std::abs(Channel(a, 2) - Channel(b, 2))});
}

class Card {
 public:
  bool Open() {
    ComPtr<ID3D12Debug> debug;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> software;
    D3D12_COMMAND_QUEUE_DESC queue{};
    D3D12_DESCRIPTOR_HEAP_DESC views{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    D3D12_DESCRIPTOR_HEAP_DESC targets{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))) || FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&software))) ||
        FAILED(D3D12CreateDevice(software.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_))) ||
        FAILED(device_->CreateCommandQueue(&queue, IID_PPV_ARGS(&queue_))) ||
        FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_))) ||
        FAILED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_))) ||
        FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_))) ||
        FAILED(device_->CreateDescriptorHeap(&views, IID_PPV_ARGS(&views_))) || FAILED(device_->CreateDescriptorHeap(&targets, IID_PPV_ARGS(&targets_)))) {
      return false;
    }
    while (!pass_.Ready(device_.Get(), DXGI_FORMAT_R8G8B8A8_UNORM)) {
      if (++tries_ > 3000) return false;
      Sleep(10);
    }
    return true;
  }
  ~Card() { pass_.Release(); }

  // The marks over a picture of so many pixels, hidden by `depth` (the game's own values, reversed; none: nothing hides).
  // `squeezed`: how much narrower the target has the frame's picture than it is shown.
  Pixels Draw(const Pixels& under, UINT width, UINT height, const MarksFrame& frame, const std::vector<float>& depth, UINT depth_width,
              UINT depth_height, int* drawn = nullptr, float squeezed = 1) {
    ComPtr<ID3D12Resource> target, values, one, two, read;
    if (!Texture(width, height, DXGI_FORMAT_R8G8B8A8_UNORM, true, &target) || !Upload(target.Get(), under.data(), width, height, &one)) return {};
    Turn(target.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET);
    MarksPass::Depth seen;
    seen.view = views_->GetGPUDescriptorHandleForHeapStart();
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_R32_FLOAT;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = 1;
    if (!depth.empty()) {
      if (!Texture(depth_width, depth_height, DXGI_FORMAT_R32_FLOAT, false, &values) || !Upload(values.Get(), depth.data(), depth_width, depth_height, &two)) return {};
      Turn(values.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
      seen.width = depth_width;
      seen.height = depth_height;
      seen.near_less_far = 1 / kRange.near_plane - 1 / kRange.far_plane;
      seen.far_share = 1 / kRange.far_plane;
    }
    device_->CreateShaderResourceView(values.Get(), &view, views_->GetCPUDescriptorHandleForHeapStart());
    const auto to = targets_->GetCPUDescriptorHandleForHeapStart();
    device_->CreateRenderTargetView(target.Get(), nullptr, to);
    ID3D12DescriptorHeap* heaps[] = {views_.Get()};
    list_->SetDescriptorHeaps(1, heaps);
    list_->OMSetRenderTargets(1, &to, FALSE, nullptr);
    const float picture[4] = {frame.picture[0] * squeezed, frame.picture[1], frame.picture[2] * squeezed, frame.picture[3]};
    const D3D12_RECT clip{static_cast<LONG>(picture[0]), static_cast<LONG>(picture[1]),
                          static_cast<LONG>(picture[0] + picture[2]), static_cast<LONG>(picture[1] + picture[3])};
    const int count = pass_.Draw(list_.Get(), frame, picture, seen, static_cast<float>(width), static_cast<float>(height), clip);
    if (drawn) *drawn = count;
    Turn(target.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    if (!Buffer(static_cast<UINT64>(PitchOf(width)) * height, D3D12_HEAP_TYPE_READBACK, &read)) return {};
    const auto from = Whole(target.Get()), into = Rows(read.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, width, height);
    list_->CopyTextureRegion(&into, 0, 0, 0, &from, nullptr);
    Run();
    Pixels out(static_cast<size_t>(width) * height);
    char* at = nullptr;
    if (FAILED(read->Map(0, nullptr, reinterpret_cast<void**>(&at)))) return {};
    for (size_t y = 0; y < height; ++y) std::memcpy(&out[y * width], at + y * PitchOf(width), width * 4ull);
    const D3D12_RANGE none{0, 0};
    read->Unmap(0, &none);
    return out;
  }
  // What Direct3D had to say against any of it, when its checks are there.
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
    return SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                      IID_PPV_ARGS(out->ReleaseAndGetAddressOf())));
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
    for (size_t y = 0; y < height; ++y) std::memcpy(at + y * PitchOf(width), static_cast<const char*>(data) + y * width * 4, width * 4ull);
    (*buffer)->Unmap(0, nullptr);
    const auto from = Rows(buffer->Get(), to->GetDesc().Format, width, height), into = Whole(to);
    list_->CopyTextureRegion(&into, 0, 0, 0, &from, nullptr);
    return true;
  }
  void Run() {
    list_->Close();
    ID3D12CommandList* lists[] = {list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), ++value_);
    fence_->SetEventOnCompletion(value_, nullptr);   // waits
    allocator_->Reset();
    list_->Reset(allocator_.Get(), nullptr);
  }

  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  ComPtr<ID3D12Fence> fence_;
  ComPtr<ID3D12DescriptorHeap> views_, targets_;
  MarksPass pass_;
  UINT64 value_ = 0;
  int tries_ = 0;
};

// The triangles as a card fills them, each pixel by its middle.
Pixels Fill(const MarkMesh& mesh, Pixels under, int width, int height, float left, float top) {
  for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
    const MarkVertex* v[3];
    for (int k = 0; k < 3; ++k) v[k] = &mesh.vertices[mesh.indices[i + static_cast<size_t>(k)]];
    const double area = (double{v[1]->x} - v[0]->x) * (double{v[2]->y} - v[0]->y) - (double{v[1]->y} - v[0]->y) * (double{v[2]->x} - v[0]->x);
    if (std::fabs(area) < 1e-9) continue;
    const auto limit = [](double a, int most) { return static_cast<int>(std::clamp(a, 0.0, static_cast<double>(most))); };
    const int x0 = limit(std::floor(std::min({v[0]->x, v[1]->x, v[2]->x}) + left), width), x1 = limit(std::ceil(std::max({v[0]->x, v[1]->x, v[2]->x}) + left) + 1, width);
    const int y0 = limit(std::floor(std::min({v[0]->y, v[1]->y, v[2]->y}) + top), height), y1 = limit(std::ceil(std::max({v[0]->y, v[1]->y, v[2]->y}) + top) + 1, height);
    for (int y = y0; y < y1; ++y) {
      for (int x = x0; x < x1; ++x) {
        const double px = x + 0.5 - left, py = y + 0.5 - top;
        double w[3];
        for (int k = 0; k < 3; ++k) {
          const MarkVertex &a = *v[(k + 1) % 3], &b = *v[(k + 2) % 3];
          w[k] = ((double{b.x} - a.x) * (py - a.y) - (double{b.y} - a.y) * (px - a.x)) / area;
        }
        // One edge of two triangles that share it, not both.
        const auto in = [&](int k) {
          const MarkVertex &a = *v[(k + 1) % 3], &b = *v[(k + 2) % 3];
          const bool first = area > 0 ? (a.y > b.y || (a.y == b.y && a.x < b.x)) : (a.y < b.y || (a.y == b.y && a.x > b.x));
          return w[k] > 0 || (w[k] == 0 && first);
        };
        if (!in(0) || !in(1) || !in(2)) continue;
        double c[4] = {};
        for (int k = 0; k < 3; ++k) {
          for (int j = 0; j < 4; ++j) c[j] += w[k] * Channel(v[k]->rgba, j) / 255.0;
        }
        uint32_t& pixel = under[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
        uint32_t out = 0xFF000000u;
        for (int j = 0; j < 3; ++j) {
          out |= static_cast<uint32_t>(std::lround(std::clamp(Channel(pixel, j) / 255.0 * (1 - c[3]) + c[j] * c[3], 0.0, 1.0) * 255)) << (j * 8);
        }
        pixel = out;
      }
    }
  }
  return under;
}

MarkMesh MeshOf(const MarksFrame& frame) {
  MarkMesh mesh;
  const MarkCamera camera(frame.view, frame.picture[2], frame.picture[3]);
  for (const GroundMark& mark : frame.marks) AddMark(camera, mark, LookOfMark(mark, frame.accent, frame.point), &mesh);
  return mesh;
}

CameraView ViewFrom(float x, float y, float z, float yaw, float pitch, float roll, float fov) {
  CameraView view;
  view.position[0] = x;
  view.position[1] = y;
  view.position[2] = z;
  view.yaw = yaw;
  view.pitch = pitch;
  view.roll = roll;
  view.fov = fov;
  return view;
}

MarksFrame FrameOf(const CameraView& view, float width, float height, std::vector<GroundMark> marks) {
  MarksFrame frame;
  frame.view = view;
  frame.picture[2] = width;
  frame.picture[3] = height;
  frame.accent = kAmber;
  frame.marks = std::move(marks);
  return frame;
}

GroundMark Picked(GroundMark mark) {
  mark.state = MarkState::Picked;
  return mark;
}

// The view ahead is along -z at no yaw.
constexpr float kAhead[3] = {0, 0, -4};

// --- the card's drawing and the triangles' ---------------------------------------------------------------------------

void TestBothDrawingsLookAlike(Card& card) {
  struct Case {
    const char* name;
    CameraView view;
    int width, height;
    std::vector<GroundMark> marks;
  };
  GroundMark hill = Picked(BoxMark(kAhead, 1.9f, 4.4f, 0.7f));
  hill.slope[0] = 0.2f;
  hill.slope[1] = -0.1f;
  GroundMark quiet = BoxMark(kAhead, 1.9f, 4.4f, 2.0f);
  quiet.open = true;
  GroundMark hump = hill;
  hump.bend[0] = -0.04f;
  hump.bend[1] = 0.03f;
  CameraView bent = ViewFrom(0, 1.6f, 0.5f, 0, -0.3f, 0, 60);
  bent.fisheye = 0.7f;
  CameraView upright = ViewFrom(0, 1.6f, 0.5f, 0, -0.3f, 0, 60);
  upright.fisheye = 0.5f;
  upright.upright = true;
  const float inside[3] = {0.2f, 0, -0.3f}, far_off[3] = {3, 0, -60};
  const Case cases[] = {
      {"a ring", ViewFrom(0, 1.6f, 0, 0, -0.35f, 0, 50), 960, 540, {Picked(RingMark(kAhead, kActorRing, 0.4f))}},
      {"a quiet ring", ViewFrom(0, 1.6f, 0, 0, -0.35f, 0, 50), 960, 540, {RingMark(kAhead, kActorRing, 2.4f)}},
      {"a car on a hill, rolled", ViewFrom(0, 2.2f, 1, 0.1f, -0.4f, 0.5f, 55), 960, 540, {hill}},
      {"a car over a hump", ViewFrom(0, 1.5f, 1.5f, 0, -0.3f, 0, 45), 960, 540, {hump}},
      {"the corners of a car", ViewFrom(0, 2.2f, 1.5f, 0, -0.35f, 0, 55), 960, 540, {quiet}},
      {"the camera in a car's outline", ViewFrom(0, 1.2f, 0, 0.3f, -0.2f, 0, 70), 960, 540, {Picked(BoxMark(inside, 2, 4.6f, 0.2f))}},
      {"low and far", ViewFrom(0, 0.5f, 0, 0, 0, 0, 30), 960, 540, {Picked(BoxMark(far_off, 2, 4.6f, 0.9f)), RingMark(kAhead, kActorRing, 0)}},
      {"a bent picture", bent, 960, 540, {Picked(RingMark(kAhead, kActorRing, 0.4f)), quiet}},
      {"an upright bent one", upright, 960, 540, {Picked(RingMark(kAhead, kActorRing, 0.4f))}},
      {"an upright window", ViewFrom(0, 1.6f, 0, 0, -0.35f, 0, 70), 480, 854, {Picked(RingMark(kAhead, kActorRing, 0.4f)), hill}},
  };
  for (const Case& one : cases) {
    const Pixels ground(static_cast<size_t>(one.width) * static_cast<size_t>(one.height), 0xFF707880u);
    const MarksFrame frame = FrameOf(one.view, static_cast<float>(one.width), static_cast<float>(one.height), one.marks);
    int drawn = 0;
    const Pixels by_card = card.Draw(ground, static_cast<UINT>(one.width), static_cast<UINT>(one.height), frame, {}, 0, 0, &drawn);
    const Pixels by_mesh = Fill(MeshOf(frame), ground, one.width, one.height, 0, 0);
    CHECK(drawn == static_cast<int>(one.marks.size()));
    CHECK(by_card.size() == ground.size());
    if (by_card.size() != ground.size()) return;
    size_t marked = 0, apart = 0;
    double sum = 0;
    for (size_t i = 0; i < ground.size(); ++i) {
      if (Apart(by_card[i], ground[i]) > 12 || Apart(by_mesh[i], ground[i]) > 12) ++marked;
      const int off = Apart(by_card[i], by_mesh[i]);
      sum += off;
      if (off > 60) ++apart;
    }
    std::printf("  %-30s %6zu pixels, %4zu of them far apart, %.1f on average\n", one.name, marked, apart, marked ? sum / static_cast<double>(marked) : 0.0);
    CHECK(marked > 150);
    CHECK(static_cast<double>(apart) < 0.06 * static_cast<double>(marked) + 20);
    CHECK(sum / static_cast<double>(std::max<size_t>(1, marked)) < 14);
  }
}

// The camera rolled, or low: a mark's part of the picture reaches over the horizon, where nothing of it is.
void TestNothingIsDrawnAtTheHorizon(Card& card) {
  constexpr int kWide = 1280, kHigh = 720;
  const float aside[3] = {-4.2f, 0, -9}, near_by[3] = {1.5f, 0, -3};
  const Pixels ground(kWide * kHigh, 0xFF707880u);
  for (const CameraView& view : {ViewFrom(0, 1.65f, 0, 0, -0.2f, 0.6f, 50), ViewFrom(0, 0.4f, 0, 0, 0.02f, -0.9f, 60), ViewFrom(0, 1.65f, 0, 0, 0, 1.5707963f, 50)}) {
    const MarksFrame frame = FrameOf(view, kWide, kHigh, {BoxMark(aside, 1.95f, 4.5f, 0.3f), Picked(RingMark(near_by, kActorRing, 2))});
    const Pixels by_card = card.Draw(ground, kWide, kHigh, frame, {}, 0, 0), by_mesh = Fill(MeshOf(frame), ground, kWide, kHigh, 0, 0);
    int alone = 0;
    for (int y = 3; y < kHigh - 3; ++y) {
      for (int x = 3; x < kWide - 3; ++x) {
        const size_t i = static_cast<size_t>(y) * kWide + static_cast<size_t>(x);
        if (Apart(by_card[i], ground[i]) <= 12) continue;
        bool drawn = false;
        for (int dy = -3; dy <= 3 && !drawn; ++dy) {
          for (int dx = -3; dx <= 3 && !drawn; ++dx) {
            const size_t k = i + static_cast<size_t>(dy * kWide + dx);
            drawn = by_mesh[k] != ground[k];
          }
        }
        alone += drawn ? 0 : 1;
      }
    }
    std::printf("  rolled by %.1f: %d pixels away from the marks\n", static_cast<double>(view.roll), alone);
    CHECK(alone == 0);
  }
}

// The window's picture is wider or narrower than the card's: the marks lie where the editor has their things all the same.
void TestAPictureOfAnotherShapeThanItsPixels(Card& card) {
  constexpr int kWide = 960, kHigh = 540;
  const float aside[3] = {-2.4f, 0, -6};
  CameraView bent = ViewFrom(0, 1.6f, 0.5f, 0, -0.3f, 0, 60);
  bent.fisheye = 0.6f;
  // The middle and the ends of what is marked, in shares of the picture's width.
  const auto reach = [](const Pixels& drawn, int width, double out[3]) {
    out[0] = 0;
    out[1] = 1;
    out[2] = 0;
    int count = 0;
    for (size_t i = 0; i < drawn.size(); ++i) {
      if (Channel(drawn[i], 0) < 90) continue;
      const double x = (static_cast<double>(i % static_cast<size_t>(width)) + 0.5) / width;
      out[0] += x;
      out[1] = std::min(out[1], x);
      out[2] = std::max(out[2], x);
      ++count;
    }
    if (count) out[0] /= count;
    return count;
  };
  for (const CameraView& view : {ViewFrom(0, 1.6f, 0, 0, -0.25f, 0, 50), bent}) {
    for (const float squeezed : {0.75f, 1.25f}) {
      const int width = static_cast<int>(kWide * squeezed);
      const MarksFrame frame = FrameOf(view, kWide, kHigh, {Picked(RingMark(aside, kActorRing, 0.4f))});
      const Pixels black(static_cast<size_t>(width) * kHigh, 0xFF000000u);
      const Pixels by_card = card.Draw(black, static_cast<UINT>(width), kHigh, frame, {}, 0, 0, nullptr, squeezed);
      const Pixels by_mesh = Fill(MeshOf(frame), Pixels(kWide * kHigh, 0xFF000000u), kWide, kHigh, 0, 0);
      double shown[3], wanted[3];
      const bool any = reach(by_card, width, shown) > 40 && reach(by_mesh, kWide, wanted) > 40;
      CHECK(any);
      const double off = std::max({std::fabs(shown[0] - wanted[0]), std::fabs(shown[1] - wanted[1]), std::fabs(shown[2] - wanted[2])}) * kWide;
      std::printf("  %.2f times as wide: the card's ring is %.1f pixels of %d off\n", static_cast<double>(squeezed), off, kWide);
      CHECK(off < 3);
    }
  }
}

// --- what stands in front ---------------------------------------------------------------------------------------------

// The depth a flat ground and upright cylinders on it have, as the game keeps it.
struct Post {
  float x, z, radius, height;
};
std::vector<float> DepthOf(const CameraView& view, UINT width, UINT height, const std::vector<Post>& posts, float ground = 0, float jitter = 0) {
  std::vector<float> out(static_cast<size_t>(width) * height);
  const float aspect = 16.0f / 9.0f;
  const MarkCamera camera(view, 1600, 900);
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      float from[3], along[3];
      RayThrough(view, aspect, (static_cast<float>(x) + 0.5f + jitter) / static_cast<float>(width), (static_cast<float>(y) + 0.5f + jitter) / static_cast<float>(height), from, along);
      float nearest = 9000;
      if (along[1] < 0) nearest = std::min(nearest, (ground - from[1]) / along[1]);
      for (const Post& post : posts) {
        const float ox = from[0] - post.x, oz = from[2] - post.z;
        const float a = along[0] * along[0] + along[2] * along[2], b = ox * along[0] + oz * along[2], c = ox * ox + oz * oz - post.radius * post.radius;
        const float d = b * b - a * c;
        if (d <= 0) continue;
        const float t = (-b - std::sqrt(d)) / a, at = from[1] + along[1] * t;
        if (t > 0 && at > ground && at < ground + post.height) nearest = std::min(nearest, t);
      }
      const float metres = nearest * (along[0] * camera.ahead[0] + along[1] * camera.ahead[1] + along[2] * camera.ahead[2]);
      const float far_share = 1 / kRange.far_plane;
      out[static_cast<size_t>(y) * width + x] = (1 / metres - far_share) / (1 / kRange.near_plane - far_share);
    }
  }
  return out;
}

void TestWhatStandsInFrontHidesAMark(Card& card) {
  constexpr int kWide = 960, kHigh = 540;
  const Pixels ground(kWide * kHigh, 0xFF707880u);
  const CameraView view = ViewFrom(0, 1.5f, 0, 0, -0.3f, 0, 45);
  // Two legs in the ring, and the ground a little uneven under it.
  const std::vector<Post> legs = {{-0.1f, -4, 0.07f, 0.9f}, {0.12f, -3.95f, 0.07f, 0.9f}};
  const MarksFrame frame = FrameOf(view, kWide, kHigh, {Picked(RingMark(kAhead, kActorRing, 0.4f))});
  const Pixels open = card.Draw(ground, kWide, kHigh, frame, {}, 0, 0);
  const std::vector<float> depth = DepthOf(view, 1280, 720, legs);
  const Pixels hidden = card.Draw(ground, kWide, kHigh, frame, depth, 1280, 720);
  int behind = 0, left = 0, beside = 0, lost = 0;
  const std::vector<float> bare = DepthOf(view, kWide, kHigh, {}), with = DepthOf(view, kWide, kHigh, legs);
  for (int y = 2; y < kHigh - 2; ++y) {
    for (int x = 2; x < kWide - 2; ++x) {
      const size_t i = static_cast<size_t>(y) * kWide + static_cast<size_t>(x);
      if (Apart(open[i], ground[i]) < 40) continue;
      int covered = 0;
      for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) covered += with[i + static_cast<size_t>(dy * kWide + dx)] != bare[i + static_cast<size_t>(dy * kWide + dx)] ? 1 : 0;
      }
      if (covered == 25) {
        ++behind;
        left += Apart(hidden[i], ground[i]) > 6 ? 1 : 0;
      } else if (covered == 0) {
        ++beside;
        lost += Apart(hidden[i], open[i]) > 6 ? 1 : 0;
      }
    }
  }
  std::printf("  behind two legs %d pixels (%d still seen), beside them %d (%d gone)\n", behind, left, beside, lost);
  CHECK(behind > 60 && left <= behind / 20);
  CHECK(beside > 400 && lost == 0);

  // The ground is up to 3 cm higher or lower than the mark's plane, and the game's depth trembles: nothing of it goes.
  for (const float uneven : {-0.03f, 0.028f}) {
    const Pixels on = card.Draw(ground, kWide, kHigh, frame, DepthOf(view, 1280, 720, {}, uneven, 0.4f), 1280, 720);
    int gone = 0;
    for (size_t i = 0; i < ground.size(); ++i) gone += Apart(on[i], open[i]) > 8 ? 1 : 0;
    CHECK(gone == 0);
  }
  // A mark under a floor, or behind a wall, is not seen at all.
  const Pixels under = card.Draw(ground, kWide, kHigh, frame, DepthOf(view, 1280, 720, {}, 0.5f), 1280, 720);
  int seen = 0;
  for (size_t i = 0; i < ground.size(); ++i) seen += Apart(under[i], ground[i]) > 2 ? 1 : 0;
  CHECK(seen == 0);

  // The depth of the next frame, or one a part of a texel off: what is hidden changes by little.
  double most = 0;
  size_t changed = 0;
  const Pixels trembled = card.Draw(ground, kWide, kHigh, frame, DepthOf(view, 1280, 720, legs, 0, 0.5f), 1280, 720);
  for (size_t i = 0; i < ground.size(); ++i) {
    const int off = Apart(trembled[i], hidden[i]);
    most = std::max(most, static_cast<double>(off));
    changed += off > 100 ? 1 : 0;
  }
  std::printf("  half a texel of tremble: at the most %.0f of 255, over 100 in %zu pixels\n", most, changed);
  CHECK(changed <= 3);
}

// --- where it is ------------------------------------------------------------------------------------------------------

void TestALineIsAsWideNearAndFar() {
  // The line's strongest place across the ring's near side, and how many pixels are at least half as strong.
  for (const float distance : {2.0f, 6.0f, 18.0f}) {
    const float middle[3] = {0, 0, -distance};
    GroundMark mark = RingMark(middle, kActorRing, 0);
    mark.arrow = false;
    MarkLook look = LookOfMark(mark, kAmber, 1);
    look.shade = 0;
    const CameraView view = ViewFrom(0, distance * 0.7f, 0, 0, -0.61f, 0, 40);
    MarkMesh mesh;
    AddMark(MarkCamera(view, 1920, 1080), mark, look, &mesh);
    const Pixels drawn = Fill(mesh, Pixels(1920 * 1080, 0xFF000000u), 1920, 1080, 0, 0);
    double column = 0;
    int near_side = -1;
    float u = 0, v = 0;
    CHECK(PictureOf(view, 16.0f / 9.0f, middle, &u, &v));
    for (int y = static_cast<int>(v * 1080); y < 1080; ++y) {
      const int light = Channel(drawn[static_cast<size_t>(y) * 1920 + 960], 0);
      column += light / (255.0 * 0.6);
      if (light > 100) near_side = y;
    }
    std::printf("  %.0f m away the line is %.1f pixels\n", distance, column);
    CHECK(near_side > 0);
    CHECK(column > 1.4 && column < 2.9);
  }
}

// The mark lies on the ground whatever the camera's roll: where the picture shows that ground (core/cast.h PictureOf).
void TestItIsOnTheGround() {
  GroundMark mark = Picked(BoxMark(kAhead, 1.4f, 2.4f, 0.8f));
  mark.slope[0] = 0.15f;
  mark.bend[1] = -0.05f;
  const float s = std::sin(mark.heading), c = std::cos(mark.heading);
  for (const float roll : {0.0f, 0.6f, 1.5707963f}) {
    const CameraView view = ViewFrom(0.4f, 1.8f, 0.5f, 0.1f, -0.35f, roll, 50);
    const Pixels drawn = Fill(MeshOf(FrameOf(view, 960, 540, {mark})), Pixels(960 * 540, 0xFF000000u), 960, 540, 0, 0);
    // The middles of its four sides.
    for (int side = 0; side < 4; ++side) {
      const float x = side == 0 ? mark.half[0] : side == 1 ? -mark.half[0] : 0, y = side == 2 ? mark.half[1] : side == 3 ? -mark.half[1] : 0;
      const float at[3] = {kAhead[0] + c * x - s * y, mark.slope[0] * x + mark.bend[1] * y * y, kAhead[2] - s * x - c * y};
      float u = 0, v = 0;
      CHECK(PictureOf(view, 16.0f / 9.0f, at, &u, &v));
      CHECK(Channel(drawn[static_cast<size_t>(v * 540) * 960 + static_cast<size_t>(u * 960)], 0) > 120);
    }
  }
}

void TestARoundMark() {
  constexpr int kSide = 80;
  MarkMesh mesh;
  AddRoundMark(40, 40, 20, LookOfMark(Picked(RingMark(kAhead, kActorRing, 0)), kAmber, 1), &mesh);
  const Pixels ground(kSide * kSide, 0xFF707880u), drawn = Fill(mesh, ground, kSide, kSide, 0, 0);
  CHECK(drawn[40 * kSide + 40] == ground[40 * kSide + 40] && drawn[40 * kSide + 2] == ground[40 * kSide + 2]);
  for (int k = 0; k < 16; ++k) {
    const double angle = k * kPi / 8;
    const size_t at = static_cast<size_t>(40 + 20 * std::sin(angle)) * kSide + static_cast<size_t>(40 + 20 * std::cos(angle));
    CHECK(Channel(drawn[at], 0) > 190 && Channel(drawn[at], 2) < 90);   // amber
  }
}

void TestPlacesThatGoWrongEasily() {
  const auto fine = [](const CameraView& view, const GroundMark& mark) {
    MarksFrame frame = FrameOf(view, 1280, 720, {mark});
    const MarkMesh mesh = MeshOf(frame);
    for (const MarkVertex& vertex : mesh.vertices) CHECK(std::isfinite(vertex.x) && std::isfinite(vertex.y));
    for (const uint32_t index : mesh.indices) CHECK(index < mesh.vertices.size());
    CHECK(mesh.indices.size() % 3 == 0);
    float box[4];
    const MarkCamera camera(view, 1280, 720);
    const bool any = MarkBounds(camera, mark, LookOfMark(mark, kAmber, 1), box);
    // All it draws in the picture is within what the card is told to draw.
    for (size_t i = 0; any && i < mesh.vertices.size(); ++i) {
      const float x = std::clamp(mesh.vertices[i].x, 0.0f, 1280.0f), y = std::clamp(mesh.vertices[i].y, 0.0f, 720.0f);
      if (mesh.vertices[i].rgba >> 24 > 8) CHECK(x >= box[0] - 1.5f && x <= box[2] + 1.5f && y >= box[1] - 1.5f && y <= box[3] + 1.5f);
    }
    return mesh.indices.size() / 3;
  };
  const float behind[3] = {0, 0, 6}, under[3] = {0, 0, 0}, half[3] = {0, 0, -0.2f};
  CHECK(fine(ViewFrom(0, 1.6f, 0, 0, 0, 0, 50), Picked(RingMark(behind, kActorRing, 0))) == 0);
  // Straight down onto it, and the camera in its middle looking level: some of it is behind.
  CHECK(fine(ViewFrom(0, 3, 0, 0, -kPi / 2, 0, 60), Picked(RingMark(under, kActorRing, 0))) > 100);
  CHECK(fine(ViewFrom(0, 1.0f, 0, 0.3f, -0.4f, 0.2f, 70), Picked(BoxMark(half, 2, 5, 0.1f))) > 50);
  CHECK(fine(ViewFrom(0, 1.0f, 0, 0.3f, -0.4f, 1.6f, 70), Picked(BoxMark(half, 2, 5, 0.1f))) > 50);
  // In the plane it lies in, where it is no more than a stroke, and under it.
  CHECK(fine(ViewFrom(0, 0, 0, 0, 0, 0, 50), Picked(RingMark(kAhead, kActorRing, 0))) == 0);
  CHECK(fine(ViewFrom(0, -1, 0, 0, 0.3f, 0, 50), Picked(RingMark(kAhead, kActorRing, 0))) > 50);
  // Aside of the picture, tiny, and without any size.
  const float aside[3] = {30, 0, -4}, away[3] = {0, 0, -900};
  CHECK(fine(ViewFrom(0, 1.6f, 0, 0, 0, 0, 50), RingMark(aside, kActorRing, 0)) == 0);
  CHECK(fine(ViewFrom(0, 40, 0, 0, 0, 0, 50), RingMark(away, kActorRing, 0)) == 0);
  CHECK(fine(ViewFrom(0, 1.6f, 0, 0, -0.3f, 0, 50), GroundMark{}) == 0);
  // A thing's mark keeps clear of it and is as long as it, small or large.
  for (const float size : {0.05f, 0.4f, 2.0f, 12.0f}) {
    const GroundMark mark = BoxMark(kAhead, size, size * 2, 0);
    CHECK(mark.half[0] > size / 2 && mark.half[0] < size / 2 + 0.17f && mark.half[1] > size && mark.corner < mark.half[0]);
    CHECK(fine(ViewFrom(0, 3, 3, 0, -0.5f, 0, 50), Picked(mark)) > 50);
  }
}

void TestLooks() {
  const GroundMark ring = RingMark(kAhead, kActorRing, 0);
  const MarkLook quiet = LookOfMark(ring, kAmber, 1), picked = LookOfMark(Picked(ring), kAmber, 1);
  GroundMark hovered = ring, red = ring, faint = BoxMark(kAhead, 2, 4.6f, 0), car = faint;
  hovered.state = MarkState::Hovered;
  red.red = true;
  faint.state = MarkState::Faint;
  car.open = true;
  CHECK(quiet.rgb[2] == 1 && quiet.inside == 0 && quiet.line < LookOfMark(hovered, kAmber, 1).line);
  CHECK(picked.rgb[2] < 0.2f && picked.inside > 0 && picked.arrow > quiet.arrow);
  CHECK(LookOfMark(red, kAmber, 1).rgb[1] < 0.4f && LookOfMark(faint, kAmber, 1).line < quiet.line);
  CHECK(LookOfMark(car, kAmber, 1).sides == 0 && LookOfMark(Picked(car), kAmber, 1).sides == 1);
  CHECK(LookOfMark(ring, kAmber, 2).line_most == 2 * quiet.line_most);
}

void MeasureTheTriangles() {
  MarksFrame frame = FrameOf(ViewFrom(0, 2, 6, 0, -0.15f, 0, 55), 1300, 731, {});
  for (int i = 0; i < 20; ++i) {
    const float at[3] = {(i % 7 - 3) * 1.4f, 0, -2.0f - i * 0.8f};
    frame.marks.push_back(RingMark(at, kActorRing, i * 0.7f));
  }
  for (int i = 0; i < 10; ++i) {
    const float at[3] = {(i % 5 - 2) * 4.0f, 0, -4.0f - i * 2.5f};
    frame.marks.push_back(BoxMark(at, 1.9f, 4.5f, i * 0.5f));
    frame.marks.back().open = true;
  }
  for (int i = 0; i < 20; ++i) {
    const float at[3] = {(i % 6 - 3) * 1.1f, 0, -1.0f - i * 0.7f};
    frame.marks.push_back(BoxMark(at, 0.5f, 0.5f, i * 0.3f));
  }
  frame.marks[3].state = MarkState::Picked;
  const auto time = [](const auto& what) {
    constexpr int kTimes = 200;
    const auto began = std::chrono::steady_clock::now();
    for (int i = 0; i < kTimes; ++i) what();
    return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - began).count() / kTimes;
  };
  size_t triangles = 0;
  const double mesh = time([&] { triangles = MeshOf(frame).indices.size() / 3; });
  float sum = 0;
  const double constants = time([&] {
    const MarkCamera camera(frame.view, 1300, 731);
    for (const GroundMark& mark : frame.marks) {
      MarkConstants one;
      if (ConstantsOf(camera, mark, LookOfMark(mark, kAmber, 1), 0, 0, 1920, 1080, &one)) sum += one.bounds[0];
    }
  });
  std::printf("  50 marks: %.0f us as %zu triangles, %.0f us for the card%s\n", mesh, triangles, constants, sum > 1e9f ? "!" : "");
}

// Draws the marks a text file names over a picture, with the depth when it has one:
//   picture <width> <height> <file of 4 bytes a pixel>
//   depth <width> <height> <file of metres, 4 bytes each>
//   view <x> <y> <z> <yaw> <pitch> <roll> <fov>
//   ring|box <state 0 to 3> <red 0|1> <open 0|1> <x> <y> <z> <2 slopes> <2 bends> <heading> <half width> <half length>
//   triangles          as the editor draws them without the card
int Draw(Card& card, const char* list, const char* out) {
  std::ifstream lines(list);
  std::string line;
  UINT width = 0, height = 0, depth_width = 0, depth_height = 0;
  Pixels picture;
  std::vector<float> depth;
  MarksFrame frame;
  frame.accent = kAmber;
  bool triangles = false;
  while (std::getline(lines, line)) {
    std::istringstream in(line);
    std::string what, file;
    in >> what;
    if (what == "picture") {
      in >> width >> height >> file;
      picture.resize(static_cast<size_t>(width) * height);
      std::ifstream(file, std::ios::binary).read(reinterpret_cast<char*>(picture.data()), static_cast<std::streamsize>(picture.size() * 4));
      frame.picture[2] = static_cast<float>(width);
      frame.picture[3] = static_cast<float>(height);
    } else if (what == "depth") {
      in >> depth_width >> depth_height >> file;
      depth.resize(static_cast<size_t>(depth_width) * depth_height);
      std::ifstream(file, std::ios::binary).read(reinterpret_cast<char*>(depth.data()), static_cast<std::streamsize>(depth.size() * 4));
      for (float& one : depth) one = (1 / std::max(0.2f, one) - 1 / kRange.far_plane) / (1 / kRange.near_plane - 1 / kRange.far_plane);
    } else if (what == "view") {
      CameraView& v = frame.view;
      in >> v.position[0] >> v.position[1] >> v.position[2] >> v.yaw >> v.pitch >> v.roll >> v.fov;
    } else if (what == "point") {
      in >> frame.point;
    } else if (what == "triangles") {
      triangles = true;
    } else if (what == "ring" || what == "box") {
      int state = 0, red = 0, open = 0;
      float at[3], slope[2], bend[2], heading, half[2];
      in >> state >> red >> open >> at[0] >> at[1] >> at[2] >> slope[0] >> slope[1] >> bend[0] >> bend[1] >> heading >> half[0] >> half[1];
      GroundMark mark = what == "ring" ? RingMark(at, half[0], heading) : BoxMark(at, half[0] * 2, half[1] * 2, heading);
      std::copy(slope, slope + 2, mark.slope);
      std::copy(bend, bend + 2, mark.bend);
      mark.state = static_cast<MarkState>(state);
      mark.red = red != 0;
      mark.open = open != 0;
      frame.marks.push_back(mark);
    }
  }
  if (picture.empty()) return 1;
  const Pixels drawn = triangles ? Fill(MeshOf(frame), picture, static_cast<int>(width), static_cast<int>(height), 0, 0)
                                 : card.Draw(picture, width, height, frame, depth, depth_width, depth_height);
  std::ofstream(out, std::ios::binary).write(reinterpret_cast<const char*>(drawn.data()), static_cast<std::streamsize>(drawn.size() * 4));
  return drawn.empty() ? 1 : 0;
}

}  // namespace

int main(int count, char** given) {
  Card card;
  const bool there = card.Open();
  if (count == 4 && std::strcmp(given[1], "draw") == 0) return there ? Draw(card, given[2], given[3]) : 1;
  CHECK(there);
  if (there) {
    TestBothDrawingsLookAlike(card);
    TestAPictureOfAnotherShapeThanItsPixels(card);
    TestNothingIsDrawnAtTheHorizon(card);
    TestWhatStandsInFrontHidesAMark(card);
    CHECK(card.Complaints() == 0);
  }
  TestALineIsAsWideNearAndFar();
  TestItIsOnTheGround();
  TestARoundMark();
  TestPlacesThatGoWrongEasily();
  TestLooks();
  MeasureTheTriangles();
  return test::Finish("ground_marks_tests");
}
