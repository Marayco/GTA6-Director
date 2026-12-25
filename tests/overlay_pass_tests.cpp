// The overlays' pass (plugin/overlay_pass.h, src/shaders/overlays.ps.hlsl), drawn by Windows' own software renderer: a still
// and a video get what is watched, whatever they are made in, and what is not asked for leaves the picture as it was.

#include "plugin/depth_blur.cpp"
#include "plugin/flare_lights.cpp"
#include "plugin/grade_pipelines.cpp"
#include "plugin/overlay_pass.cpp"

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
#include "core/film.h"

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

using Picture = std::vector<uint16_t>;

// A street at dusk: a sky that grows darker upwards, a dark ground, some lit windows.
Picture Street(UINT width, UINT height) {
  Picture picture(static_cast<size_t>(width) * height * 3);
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const float u = (x + .5f) / width, v = (y + .5f) / height;
      float c[3] = {.18f + .5f * v, .2f + .3f * v, .35f + .1f * v};
      if (v > .62f) c[0] = c[1] = c[2] = .12f + .1f * std::sin(u * 40) * (v - .62f);
      if (v > .3f && v < .6f && std::fmod(u * 12, 1.f) < .4f && std::fmod(v * 14, 1.f) < .5f) c[0] = .9f, c[1] = .75f, c[2] = .4f;
      for (int i = 0; i < 3; ++i) picture[(static_cast<size_t>(y) * width + x) * 3 + i] = static_cast<uint16_t>(std::lround(c[i] * 65535));
    }
  }
  return picture;
}

double Apart(const Picture& a, const Picture& b, double* most = nullptr) {
  double sum = 0, worst = a.size() == b.size() ? 0 : 1;
  for (size_t i = 0; i < a.size() && i < b.size(); ++i) {
    const double off = std::fabs(double{static_cast<double>(a[i])} - b[i]) / 65535;
    sum += off;
    worst = std::max(worst, off);
  }
  if (most) *most = worst;
  return sum / std::max<size_t>(1, a.size());
}

class Card {
 public:
  bool Open() {
    ComPtr<ID3D12Debug> debug;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> software;
    const D3D12_COMMAND_QUEUE_DESC queue{};
    return SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&software))) &&
           SUCCEEDED(D3D12CreateDevice(software.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_))) &&
           SUCCEEDED(device_->CreateCommandQueue(&queue, IID_PPV_ARGS(&queue_))) &&
           SUCCEEDED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_))) &&
           SUCCEEDED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_))) &&
           SUCCEEDED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_))) &&
           SUCCEEDED(list_->Close()) && (event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr)) != nullptr;
  }
  ID3D12Device* device() { return device_.Get(); }

  // What the pass makes of a buffer of ten bits a channel, as the game's are, widened again.
  Picture Watched(OverlayPass* pass, const Picture& from, UINT width, UINT height, UINT slot, const OverlayPicture& what) {
    const UINT pitch = (width * 4 + 255) & ~255u;
    ComPtr<ID3D12Resource> buffer, up, down;
    buffer.Attach(Texture(device(), DXGI_FORMAT_R10G10B10A2_UNORM, width, height, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST));
    up.Attach(Buffer(device(), D3D12_HEAP_TYPE_UPLOAD, static_cast<UINT64>(pitch) * height));
    down.Attach(Buffer(device(), D3D12_HEAP_TYPE_READBACK, static_cast<UINT64>(pitch) * height));
    if (!buffer || !up || !down) return {};
    uint8_t* at = nullptr;
    up->Map(0, nullptr, reinterpret_cast<void**>(&at));
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        uint32_t packed = 3u << 30;
        for (int i = 0; i < 3; ++i) packed |= static_cast<uint32_t>(std::lround(from[(static_cast<size_t>(y) * width + x) * 3 + i] / 65535.0 * 1023)) << (10 * i);
        std::memcpy(at + y * pitch + x * 4, &packed, 4);
      }
    }
    up->Unmap(0, nullptr);
    D3D12_TEXTURE_COPY_LOCATION texture{}, room{};
    texture.pResource = buffer.Get();
    texture.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    room.pResource = up.Get();
    room.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    room.PlacedFootprint.Footprint = {DXGI_FORMAT_R10G10B10A2_UNORM, width, height, 1, pitch};
    list_->Reset(allocator_.Get(), nullptr);
    list_->CopyTextureRegion(&texture, 0, 0, 0, &room, nullptr);
    Turn(list_.Get(), buffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT);
    list_->Close();
    Give(list_.Get());
    ID3D12CommandList* const drawn = pass->Record(device(), buffer.Get(), D3D12_RESOURCE_STATE_PRESENT, slot, what);
    CHECK(drawn != nullptr);
    if (!drawn) return {};
    Give(drawn);
    allocator_->Reset();
    list_->Reset(allocator_.Get(), nullptr);
    Turn(list_.Get(), buffer.Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    room.pResource = down.Get();
    list_->CopyTextureRegion(&room, 0, 0, 0, &texture, nullptr);
    list_->Close();
    Give(list_.Get());
    allocator_->Reset();
    Picture picture(from.size());
    down->Map(0, nullptr, reinterpret_cast<void**>(&at));
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        uint32_t packed = 0;
        std::memcpy(&packed, at + y * pitch + x * 4, 4);
        for (int i = 0; i < 3; ++i) picture[(static_cast<size_t>(y) * width + x) * 3 + i] = static_cast<uint16_t>(std::lround((packed >> (10 * i) & 1023) / 1023.0 * 65535));
      }
    }
    down->Unmap(0, nullptr);
    return picture;
  }

  // What Direct3D's own checks had to say, where they are installed.
  int Complaints() {
    ComPtr<ID3D12InfoQueue> said;
    if (FAILED(device_.As(&said))) return 0;
    int bad = 0;
    for (UINT64 i = 0; i < said->GetNumStoredMessages(); ++i) {
      SIZE_T size = 0;
      said->GetMessage(i, nullptr, &size);
      std::vector<char> room(size);
      auto* message = reinterpret_cast<D3D12_MESSAGE*>(room.data());
      if (FAILED(said->GetMessage(i, message, &size)) || message->Severity > D3D12_MESSAGE_SEVERITY_WARNING) continue;
      std::puts(message->pDescription);
      ++bad;
    }
    return bad;
  }

 private:
  void Give(ID3D12CommandList* list) {
    queue_->ExecuteCommandLists(1, &list);
    queue_->Signal(fence_.Get(), ++given_);
    CHECK(WaitForFenceValue(fence_.Get(), given_, event_, 60000));
  }

  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12Fence> fence_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  HANDLE event_ = nullptr;
  UINT64 given_ = 0;
};

OverlayPicture With(const Shot& shot, double frame, float dark = 0) {
  OverlayPicture what;
  what.layers = OverlayLayersAt(shot, frame, 60, dark);
  return what;
}

Shot FilmOf(OverlayKind kind) {
  Shot shot;
  shot.length = 600;
  const ReadyOverlay& ready = *ReadyOverlays(kind).first;
  AddOverlay(&shot, NewOverlay(shot, 60, ready.look, ready.seconds, 100));
  return shot;
}

void EachKind(Card& card, OverlaysOnPictures* laid, OverlayPass* pass) {
  constexpr UINT kWide = 480, kHigh = 270;
  const Picture street = Street(kWide, kHigh);
  std::string why;
  for (int k = 0; k < kOverlayKinds; ++k) {
    const OverlayKind kind = static_cast<OverlayKind>(k);
    const Shot shot = FilmOf(kind);
    const Overlay& overlay = shot.overlays[0];
    // Where most of it is there: a burst of a glitch or a burn's flash comes and goes.
    double most = 0, at = overlay.first;
    Picture best = street;
    for (int i = 1; i < 8; ++i) {
      const double frame = overlay.first + std::min(overlay.length, 240) * i / 8.0;
      Picture picture = street;
      CHECK(laid->Lay(With(shot, frame), picture.data(), kWide, kHigh, &why));
      const double changed = Apart(street, picture);
      if (changed > most) most = changed, at = frame, best = picture;
    }
    // The same moment again, after others: the same to the last bit.
    Picture again = street;
    CHECK(laid->Lay(With(shot, at), again.data(), kWide, kHigh, &why));
    CHECK(again == best);
    // And what is watched is the same picture in ten bits.
    double worst = 0;
    const Picture watched = card.Watched(pass, street, kWide, kHigh, static_cast<UINT>(k) % OverlayPass::kSlots, With(shot, at));
    const double apart = Apart(best, watched, &worst);
    std::printf("%-10s changes the picture by %.4f; what is watched %.5f from a still, %.4f at the most\n", OverlayInfo(kind).id, most, apart, worst);
    CHECK(most > (kind == OverlayKind::Dust ? .0003 : .002));
    CHECK(apart < 1.5 / 1023);
    // Under the film's fade to black it goes dark with the picture.
    Picture black(street.size(), 0);
    CHECK(laid->Lay(With(shot, at, 1), black.data(), kWide, kHigh, &why));
    CHECK(Apart(Picture(street.size(), 0), black) < .002);
  }
}

void Bands(Card& card, OverlaysOnPictures* laid, OverlayPass* pass) {
  // Larger than one band: each is drawn as its part of the whole.
  constexpr UINT kWide = 1600, kHigh = 900;
  static_assert(kWide * kHigh > kBandPixels);
  Shot shot = FilmOf(OverlayKind::LightLeak);
  AddOverlay(&shot, NewOverlay(shot, 60, StartOverlayLook(OverlayKind::Tape), 0, 0));
  const Picture street = Street(kWide, kHigh);
  Picture picture = street;
  std::string why;
  CHECK(laid->Lay(With(shot, 160), picture.data(), kWide, kHigh, &why));
  double worst = 0;
  const Picture watched = card.Watched(pass, street, kWide, kHigh, 0, With(shot, 160));
  const double apart = Apart(picture, watched, &worst);
  std::printf("in bands %.5f from in one, %.4f at the most\n", apart, worst);
  CHECK(apart < 1.5 / 1023);
}

void UprightAndViewfinder(OverlaysOnPictures* laid) {
  constexpr UINT kWide = 480, kHigh = 270;
  const Shot shot = FilmOf(OverlayKind::LightLeak);
  const Picture street = Street(kWide, kHigh);
  std::string why;
  OverlayPicture what = With(shot, 160);
  what.portrait = true;
  Picture upright = street;
  CHECK(laid->Lay(what, upright.data(), kWide, kHigh, &why));
  const auto light = [&](const Picture& picture, UINT x, UINT y) {
    const uint16_t* c = &picture[(static_cast<size_t>(y) * kWide + x) * 3];
    return (c[0] + c[1] + c[2]) / 3.0 / 65535;
  };
  // 9:16 of the middle, black beside it.
  CHECK(light(upright, 100, 60) == 0 && light(upright, 380, 60) == 0);
  CHECK(light(upright, 240, 60) > .1 && light(upright, 170, 60) > .1 && light(upright, 309, 60) > .1);
  // The viewfinder lies over the overlays, and is drawn where none shows too.
  what = OverlayPicture();
  what.phone_seconds = 83;
  Picture finder = street;
  CHECK(laid->Lay(what, finder.data(), kWide, kHigh, &why));
  const double alone = Apart(street, finder);
  CHECK(alone > .002 && alone < .1);
  what = OverlayPicture();
  Picture none = street;
  CHECK(laid->Lay(what, none.data(), kWide, kHigh, &why) && none == street);
}

}  // namespace

int main() {
  Card card;
  if (!card.Open()) {
    std::puts("no software renderer here: nothing drawn");
    return test::Finish("overlay_pass_tests");
  }
  OverlayPass pass;
  CHECK(!pass.Ready() && !pass.Record(card.device(), nullptr, D3D12_RESOURCE_STATE_PRESENT, 0, {}));
  pass.Ask(card.device(), DXGI_FORMAT_R10G10B10A2_UNORM);
  while (pass.Coming()) Sleep(5);
  CHECK(pass.Ready() && pass.problem().empty());
  OverlaysOnPictures laid;
  std::string why;
  Picture dot(3, 0);
  OverlayPicture one = With(FilmOf(OverlayKind::Paper), 200);
  CHECK(!one.empty() && !laid.Lay(one, dot.data(), 1, 1, &why) && !why.empty());
  CHECK(laid.Open(card.device(), &why));
  if (pass.Ready()) {
    EachKind(card, &laid, &pass);
    Bands(card, &laid, &pass);
    UprightAndViewfinder(&laid);
  }
  laid.Close();
  CHECK(!laid.Lay(one, dot.data(), 1, 1, &why));
  // Once it was given up it is not tried again.
  pass.Fail("no");
  CHECK(!pass.Ready() && !pass.Coming() && pass.problem() == "no");
  pass.Release();
  CHECK(card.Complaints() == 0);
  return test::Finish("overlay_pass_tests");
}
