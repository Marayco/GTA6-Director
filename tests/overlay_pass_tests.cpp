// The overlays' pass (plugin/overlay_pass.h, src/shaders/overlays.ps.hlsl), drawn by Windows' own software renderer: a still
// and a video get what is watched, whatever they are made in, and what is not asked for leaves the picture as it was.

#include "plugin/depth_blur.cpp"
#include "plugin/flare_lights.cpp"
#include "plugin/grade_pipelines.cpp"
#include "plugin/motion_reach.cpp"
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
#include "core/overlay_tracks.h"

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

// The columns from `left` on, `width` of them.
Picture Part(const Picture& from, UINT wide, UINT high, UINT left, UINT width) {
  Picture part;
  for (UINT y = 0; y < high; ++y) {
    const auto row = from.begin() + (static_cast<size_t>(y) * wide + left) * 3;
    part.insert(part.end(), row, row + static_cast<size_t>(width) * 3);
  }
  return part;
}

Picture Turned(const Picture& from, UINT wide, UINT high, bool across, bool down) {
  Picture turned(from.size());
  for (UINT y = 0; y < high; ++y) {
    for (UINT x = 0; x < wide; ++x) {
      const size_t to = (static_cast<size_t>(down ? high - 1 - y : y) * wide + (across ? wide - 1 - x : x)) * 3;
      std::copy_n(from.begin() + (static_cast<size_t>(y) * wide + x) * 3, 3, turned.begin() + to);
    }
  }
  return turned;
}

// Mirrored, a kind makes of a mirrored picture the mirror image; and in an upright phone's part of a picture it lies as it
// does on a picture of that shape.
void EveryWayRound(OverlaysOnPictures* laid) {
  constexpr UINT kWide = 512, kHigh = 288, kUpright = 162;
  constexpr UINT kLeft = (kWide - kUpright) / 2;
  const Picture street = Street(kWide, kHigh), middle = Part(street, kWide, kHigh, kLeft, kUpright);
  std::string why;
  for (int k = 0; k < kOverlayKinds; ++k) {
    Shot shot = FilmOf(static_cast<OverlayKind>(k));
    Overlay& overlay = shot.overlays[0];
    const double at = overlay.first + std::min(overlay.length, 240) * 0.4;
    const auto draw = [&](const Picture& on, UINT width, bool portrait) {
      Picture picture = on;
      OverlayPicture what = With(shot, at);
      what.portrait = portrait;
      CHECK(laid->Lay(what, picture.data(), width, kHigh, &why));
      return picture;
    };
    const Picture straight = draw(street, kWide, false);
    double most[3] = {};
    for (int way = 1; way <= 3; ++way) {
      overlay.mirror_x = (way & 1) != 0;
      overlay.mirror_y = (way & 2) != 0;
      const Picture turned = draw(Turned(street, kWide, kHigh, overlay.mirror_x, overlay.mirror_y), kWide, false);
      most[way - 1] = Apart(Turned(turned, kWide, kHigh, overlay.mirror_x, overlay.mirror_y), straight);
      CHECK(most[way - 1] < .004);
    }
    overlay.mirror_x = overlay.mirror_y = false;
    const double upright = Apart(Part(draw(street, kWide, true), kWide, kHigh, kLeft, kUpright), draw(middle, kUpright, false));
    std::printf("%-10s mirrored %.5f %.5f %.5f from its mirror image, upright %.5f from one of that shape\n", OverlayInfo(overlay.look.kind).id,
                most[0], most[1], most[2], upright);
    CHECK(upright < .002);
  }
}

// A dark sheet is dark where it is seen, at the torn edge, and the picture on it about as bright as on a light one.
void DarkPaper(OverlaysOnPictures* laid) {
  constexpr UINT kWide = 480, kHigh = 270;
  std::string why;
  double middle[2] = {}, edge[2] = {};
  for (int dark = 0; dark < 2; ++dark) {
    Shot shot;
    shot.length = 600;
    OverlayLook look = StartOverlayLook(OverlayKind::Paper);
    for (const ReadyOverlay& ready : ReadyOverlays(OverlayKind::Paper)) {
      if (std::string(ready.id) == "torn-edges") look = ready.look;
    }
    if (dark) look.colour[0][0] = look.colour[0][1] = look.colour[0][2] = 0.09f;
    AddOverlay(&shot, NewOverlay(shot, 60, look, 0, 0));
    Picture picture(static_cast<size_t>(kWide) * kHigh * 3, 32768);
    CHECK(laid->Lay(With(shot, 100), picture.data(), kWide, kHigh, &why));
    size_t inside = 0, outside = 0;
    for (UINT y = 0; y < kHigh; ++y) {
      for (UINT x = 0; x < kWide; ++x) {
        const double value = picture[(static_cast<size_t>(y) * kWide + x) * 3 + 1] / 65535.0;
        if (x > kWide / 3 && x < kWide * 2 / 3 && y > kHigh / 3 && y < kHigh * 2 / 3) middle[dark] += value, ++inside;
        if (y < 3 || y >= kHigh - 3) edge[dark] += value, ++outside;
      }
    }
    middle[dark] /= static_cast<double>(inside);
    edge[dark] /= static_cast<double>(outside);
  }
  std::printf("the picture on light paper %.3f and on dark %.3f, the paper itself %.3f and %.3f\n", middle[0], middle[1], edge[0], edge[1]);
  CHECK(std::fabs(middle[0] - middle[1]) < .06 && edge[1] < edge[0] - .4);
}

// Each ready-made look as a layer of its own, laid over the picture as its name says, is the picture with that overlay.
void AloneAndLaidAgain(OverlaysOnPictures* laid) {
  constexpr UINT kWide = 480, kHigh = 270;
  const Picture street = Street(kWide, kHigh);
  std::string why;
  for (int k = 0; k < kOverlayKinds; ++k) {
    for (const ReadyOverlay& ready : ReadyOverlays(static_cast<OverlayKind>(k))) {
      Shot shot;
      shot.length = 600;
      AddOverlay(&shot, NewOverlay(shot, 60, ready.look, ready.seconds, 100));
      const std::vector<OverlayTrack> tracks = OverlayTracksOf(shot, 0, 599);
      CHECK(tracks.size() == 1);
      if (tracks.size() != 1 || tracks[0].ground == OverlayGround::None) {
        std::printf("%-10s %-18s no layer: %s\n", OverlayInfo(ready.look.kind).id, ready.id, tracks.empty() ? "" : tracks[0].says.c_str());
        continue;
      }
      double apart = 0, changed = 0;
      for (int i = 1; i < 6; ++i) {
        const double frame = 100 + std::min(shot.overlays[0].length, 240) * i / 6.0;
        OverlayPicture what;
        what.layers = OverlayTrackAt(shot, tracks[0], frame, 60, 0);
        Picture over = street;
        Picture16 black, white;
        black.width = white.width = kWide;
        black.height = white.height = kHigh;
        black.rgb.assign(street.size(), 0);
        white.rgb.assign(street.size(), 65535);
        CHECK(laid->Lay(what, over.data(), kWide, kHigh, &why) && laid->Lay(what, black.rgb.data(), kWide, kHigh, &why) &&
              laid->Lay(what, white.rgb.data(), kWide, kHigh, &why));
        const std::string blend = BlendOf(tracks[0]);
        Plane cover;
        if (tracks[0].ground == OverlayGround::Cut) CHECK(CutOfOverlay(&black, white, &cover));
        Picture again(street.size());
        for (size_t at = 0; at < street.size(); ++at) {
          const double under = street[at] / 65535.0, lies = black.rgb[at] / 65535.0;
          const double both = blend == "ADD" ? under + lies
                              : blend == "SCREEN" ? 1 - (1 - under) * (1 - lies)
                              : blend == "MULTIPLY" ? under * white.rgb[at] / 65535.0
                                                    : lies * cover.value[at / 3] + under * (1 - cover.value[at / 3]);
          again[at] = static_cast<uint16_t>(std::lround(std::clamp(both, 0.0, 1.0) * 65535));
        }
        apart = std::max(apart, Apart(over, again));
        changed = std::max(changed, Apart(street, over));
      }
      std::printf("%-10s %-18s %-8s %.4f from the overlay itself, which changes %.4f%s%s\n", OverlayInfo(ready.look.kind).id, ready.id,
                  *BlendOf(tracks[0]) ? BlendOf(tracks[0]) : "cut", apart, changed, tracks[0].says.empty() ? "" : "; without ", tracks[0].says.c_str());
      if (tracks[0].says.empty()) CHECK(apart < .002);
      if (ready.look.kind == OverlayKind::Paper) CHECK(apart < .012);
    }
  }
}

// Each value of a kind's own does something: from its low end on, half way to its high one or there, the picture changes.
void EachValue(OverlaysOnPictures* laid) {
  std::string why;
  for (int k = 0; k < kOverlayKinds; ++k) {
    const OverlayKindInfo& info = OverlayInfo(static_cast<OverlayKind>(k));
    // The lines of an old screen are drawn where they have room.
    const UINT kWide = 320, kHigh = info.kind == OverlayKind::Tape ? 720 : 180;
    const Picture street = Street(kWide, kHigh);
    std::printf("%-10s", info.id);
    for (int v = 0; v < info.values; ++v) {
      double changed = 0;
      for (int i = 1; i < 9; ++i) {
        Picture drawn[3] = {street, street, street};
        for (int step = 0; step < 3; ++step) {
          Shot shot;
          shot.length = 600;
          OverlayLook look = StartOverlayLook(info.kind);
          look.value[v] = info.value[v].low + (info.value[v].high - info.value[v].low) * 0.5f * step;
          AddOverlay(&shot, NewOverlay(shot, 60, look, 4, 0));
          CHECK(laid->Lay(With(shot, i * 26.0), drawn[step].data(), kWide, kHigh, &why));
        }
        for (int step = 1; step < 3; ++step) {
          double most = 0;
          Apart(drawn[0], drawn[step], &most);
          changed = std::max(changed, most);
        }
      }
      std::printf(" %s %.2f", info.value[v].id, changed);
      CHECK(changed > .02);
    }
    std::puts("");
  }
}

// A picture larger than the card can hold stays as it was, and the next one is drawn all the same.
void TooLarge(OverlaysOnPictures* laid) {
  constexpr UINT kWide = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION + 1;
  const OverlayPicture what = With(FilmOf(OverlayKind::Paper), 200);
  Picture strip(static_cast<size_t>(kWide) * 3, 40000), square(64 * 64 * 3, 40000);
  const Picture before = strip, plain = square;
  std::string why;
  bool spoiled = false;
  CHECK(!laid->Lay(what, strip.data(), kWide, 1, &why, &spoiled) && !spoiled && !why.empty() && strip == before);
  CHECK(laid->Lay(what, square.data(), 64, 64, &why, &spoiled) && !spoiled && square != plain);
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
    EveryWayRound(&laid);
    EachValue(&laid);
    DarkPaper(&laid);
    AloneAndLaidAgain(&laid);
    TooLarge(&laid);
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
