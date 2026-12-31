// GTA6 Director UI lab: the editor interface in a window of its own, without the game.
//
//   gta6-ui-lab                                   open the editor on the sample film
//   gta6-ui-lab --shot out.png [--size 1920x1080] [--scale 1.0] [--dpi 96] [--state name]
//                             [--backdrop picture.png] [--own-folder folder] [--hover x,y] [--click x,y]
//                             [--accent RRGGBB or a name] [--settle seconds]
//                                                render one frame off screen to a PNG
//
// Without --scale the editor takes the scale the plugin gives it (core/settings_io.h
// EditorScaleFor): the screen's DPI, --dpi (96 is 100 percent in Display > Scale, 120 is 125, 144
// is 150), times the editor size, held to what the window holds. Open, the lab takes its window's
// own DPI.
//
// A script's move, down and up drag a panel's inner edge as a person does; the JSON printed
// after the shot says where the panels ended ("outliner_at" and kin), the sizes kept
// ("panel_sizes", in units) and the pointer's shape ("cursor").
//
// --accent draws the editor in that accent, as if chosen in Settings > Editor (core/accent.h):
// six hex digits (PowerShell takes a # for a comment, so it may be left out) or amber, lime,
// cyan, blue, violet, pink.
//
// --settle is how long the last frame of a script takes: half a second when it is not given, so that what moves has come to
// rest in the shot. With less, a motion the script began is caught that far on its way.
//
// --click presses and lets go of the left button at x,y before the shot, as a click on a menu's
// name would, so the menu it opens is in the picture.
//
// States for --shot: camera (default), onkey, update, look, look-dof (depth of field's own
// window open), look-city (the Look page where the look is the editor's own pass over the picture),
// look-settings (two effects' windows), look-grain (film grain's window, set by
// hand), world, world-level (the stand-in can take the level's twelve soldiers away),
// world-level-stay (three of them stay), world-level-refused (it takes no request now), actor,
// actor-mark (Actor 1 on a mark), actor-walk (and a walk of his), actor-take (a take of his with recorded
// movement; actor-take-walk, -two, -missing, -other and -seat: see ApplyState), browser (the animation
// browser in a folder with a clip chosen), browser-all, browser-actor (and an actor it offers clips
// for), frozen, playing, palette, shortcuts,
// shortcuts-changed (the sheet with keys of the person's own),
// clean, collapsed, empty, toast, settings, settings-editor (Settings on its Editor page),
// save-as (the Save as dialog), scenes-5 (the list of saved scenes with five of them; any number goes: they are files in a
// home folder of the lab's own, see sample_scenes.h, or in the one GTA6D_HOME names), scenes-5-save (Save as over them),
// scenes-5-queue (the render queue's list of them), scenes-5-phone-queue (the open film's camera with a phone's viewfinder, and the
// real lens chosen for videos), scenes-5-late (what is done with the files takes three frames), recording (record mode: the picture and the take's timer), makes
// (the stand-in makes soldiers, as the game does), makes-busy (and is busy with soldiers of its
// own for its first frames), catalog (Select your actor, open), catalog-cast
// (with actors in the film and a kind that cannot be made), catalog-preview (the one chosen shown
// in the picture), lights (two of the level's lights in the film, the Light page on the first,
// keyed off where the playhead stands), lights-empty (the Light page with no light yet),
// light-picking (the level's lights marked in the picture to pick one), vehicles (two vehicles in
// the film, the Vehicle page on the first), vehicles-apart (the two farther apart, and the stand-in
// makes soldiers and has lights), vehicles-drag-turn (apart, and R switches a drag to turning, as
// Settings > Editor can have it), vehicle-walk (an actor on his mark and a tank beside where his
// walk goes), vehicle-picker (the Vehicles' picker open on the tanks), vehicle-picker-helis (on the
// helicopters), vehicle-picker-many (on eleven tanks, more than it shows at once), vehicle-city-picker
// (the city's picker: hundreds of models, a search, eight tabs), vehicle-city (a police car of the
// city's on the Vehicle page; the city's vehicles neither drive nor blow up), vehicle-drive (a
// tank with a drive of three points, the playhead partway along it), vehicle-drive-tool (the same, the
// drive tool drawing it another), vehicle-flight (a helicopter with a flight of three points 20 m up),
// vehicle-drive-lanes (a tank with one drive and a car with two, as bars on the timeline),
// vehicle-drive-clash (a tank whose drive runs into a helicopter standing in its way, past an actor
// on his mark), props (a table, two chairs and a street light in the scene, the Prop page on the table), props-missing
// (and one the game does not know), marks (twenty actors, ten vehicles, two of them inside each other, and twenty props, large
// and small, for the marks under them), marks-late and marks-late-slow (a tank on its drive, with people in and on it, somebody
// who walks and things that stand, in a picture three frames older than the film: "late" says where each mark was), prop-picker (the Props' picker open; `--script "wait; type street light"` searches),
// vehicle-gun (an M2 gun on its page: it has no drives), vehicle-placing (the M1 Abrams
// chosen: with
// `--script "wait; run place-vehicle; move x,y"` one is carried by the pointer), actor-cast (an actor
// of a kind on a mark, with two performances, and one of the level's soldiers), actor-city (the same
// in the city: its weapons, and no kit's own), actor-mark-city and actor-walk-city (actor-mark and
// actor-walk in the city: a walk is a walk or a run, and no take is recorded), lights-city (two lights
// of the film's own, which the city's game draws where the film has them, the Light page on the first)
// and lights-city-empty (that page with no light yet), lights-spot, lights-softbox, lights-full and lights-refused (spots and
// softboxes on the game's studio lights), world-hours (the time of day keyed), look-lut and look-lut-missing (a film with a
// LUT), actor-menu (his own
// menu open), actor-time (Move in time open), keep-pose (Keep a pose open on his first performance),
// actor-pose (Actor 1 on his mark with his joints in the picture, to be posed by hand),
// browser-shelf and browser-poses (the browser on the shelf's Favourites or Poses), actor-wardrobe (a C Actor in
// the store, on Hoodies), actor-wardrobe-wearing (on what it wears), actor-wardrobe-person (on its person) and
// actor-wardrobe-unmade (on Hoodies before its person is made). look-dof-opening,
// browser-opening and settings-opening catch
// that window as it pops out, 30 ms after it opened.
//
// overlays-none, overlays-one, overlays and overlays-many (the Look page of a film with 0, 1, 3 and 12 overlays), overlays-picked
// (one of them taken) and overlays-refused (none can be drawn): they are drawn over the stand-in by the plugin's own shader
// (overlay_preview.h). The person's own looks are kept in --own-folder, or until the lab ends.
//
// The picture is a stand-in (a drawn dawn street, or --backdrop). Nothing here talks to the
// game; the lab exists so the interface can be built, looked at and judged on its own.

#include <windows.h>

#include <d3d11.h>
#include <wincodec.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"
#include "core/weather_kinds.h"
#include "core/anim_names.h"
#include "core/car_perch.h"
#include "core/cast.h"
#include "core/chord_reader.h"
#include "core/day_time.h"
#include "core/dress.h"
#include "core/duo_list.h"
#include "core/face_track.h"
#include "core/film.h"
#include "core/game_performances.h"
#include "core/places.h"
#include "core/keymap.h"
#include "core/light_place.h"
#include "core/light_preset.h"
#include "core/light_track.h"
#include "core/own_light.h"
#include "core/packed_resource.h"
#include "core/portrait.h"
#include "core/portrait_pack.h"
#include "core/protocol.h"
#include "core/record_path.h"
#include "core/recording.h"
#include "core/scene_list.h"
#include "core/seat_fit.h"
#include "core/settings_io.h"
#include "core/take.h"
#include "core/take_gun.h"
#include "core/ui_layout.h"
#include "core/vehicle_kinds.h"
#include "core/walk_plan.h"
#include "core/weapon_moves.h"
#include "core/weapon_names.h"
#include "imgui.h"
#include "core/scene_previews.h"
#include "core/text_file.h"
#include "ui/director_ui.h"
#include "ui/luts.h"
#include "ui/record_badge.h"
#include "late_picture.h"
#include "overlay_preview.h"
#include "sample_scenes.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

namespace {

using namespace gta6d;

template <typename T>
void Release(T*& pointer) {
  if (pointer) pointer->Release();
  pointer = nullptr;
}

struct Options {
  std::wstring shot;
  std::wstring backdrop;
  std::string own_folder;   // --own-folder: where the person's own overlays are kept
  std::string state = "camera";
  bool state_set = false;
  int width = 1920;
  int height = 1080;
  float scale = 0;         // 0: from the DPI and the window's size, as the plugin picks it
  unsigned dpi = kBaseDpi;   // --dpi: the screen's, for that scale
  bool hover = false;
  float hover_x = 0;
  float hover_y = 0;
  bool click = false;
  float click_x = 0;
  float click_y = 0;
  // --script "move 100,190; down; move 100,238; up; ctrl on; run unkey": what a person does with
  // the pointer and the keys before the shot, a step a frame. Steps: move x,y; down; up; wheel n;
  // ctrl on|off; shift on|off; alt on|off; type <text>; run <editor action>; wait; scale n (the editor's size
  // from the next frame on, as when the window or the size in Settings changes); rename a > b (with the "scenes" states: a file
  // or a folder in the Films folder, behind the editor's back, as in Explorer); and the keys
  // enter, esc, left, right, arrow-up and arrow-down, each pressed by its name and let go of by
  // "<name> up".
  std::vector<std::string> script;
  float settle = 0.5f;     // --settle: how long a script's last frame takes
  bool accent_given = false;
  uint32_t accent = 0;     // --accent: #RRGGBB, RRGGBB or a choice's name (core/accent.h)
};

struct Gpu {
  ID3D11Device* device = nullptr;
  ID3D11DeviceContext* context = nullptr;
  IDXGISwapChain* swap = nullptr;
  ID3D11RenderTargetView* target = nullptr;
  ID3D11Texture2D* offscreen = nullptr;
  ID3D11ShaderResourceView* picture = nullptr;
  float picture_aspect = 16.0f / 9.0f;
  ID3D11ShaderResourceView* portraits = nullptr;          // the sheet of the catalog's pictures; null with none
  ID3D11ShaderResourceView* vehicle_previews = nullptr;   // the sheet of the vehicles' previews; null with none
};

Gpu g_gpu;
int g_resize_width = 0;
int g_resize_height = 0;
// The pictures of the kinds of soldier that came with the lab (core/portrait_pack.h), as the
// plugin has them: they point into the lab's own resource.
std::vector<PackedPortrait> g_pack;
std::vector<PackedPortrait> g_vehicle_pack;

// --- the stand-in picture ------------------------------------------------------------------

// A street at dawn, drawn in code: sky, sun haze, two rows of buildings, a road.
std::vector<uint8_t> DrawStandIn(int width, int height) {
  std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
  const float horizon = 0.56f;
  uint32_t seed = 0x1234567u;
  const auto noise = [&seed] {
    seed = seed * 1664525u + 1013904223u;
    return static_cast<float>((seed >> 8) & 0xFFFF) / 65535.0f - 0.5f;
  };
  struct Block {
    float x0, x1, top;
  };
  std::vector<Block> blocks;
  for (int side = 0; side < 2; ++side) {
    float edge = side == 0 ? 0.0f : 1.0f;
    float top = 0.10f;
    for (int i = 0; i < 7; ++i) {
      const float w = 0.11f - 0.012f * static_cast<float>(i) + 0.02f * noise();
      const float next = side == 0 ? edge + w : edge - w;
      blocks.push_back({std::min(edge, next), std::max(edge, next), top + 0.05f * noise()});
      edge = next;
      top += (horizon - 0.04f - top) * 0.34f;
    }
  }
  for (int y = 0; y < height; ++y) {
    const float v = static_cast<float>(y) / static_cast<float>(height - 1);
    for (int x = 0; x < width; ++x) {
      const float u = static_cast<float>(x) / static_cast<float>(width - 1);
      float r, g, b;
      if (v < horizon) {
        const float t = v / horizon;
        r = 0.09f + (0.86f - 0.09f) * t * t;
        g = 0.13f + (0.56f - 0.13f) * t * t;
        b = 0.21f + (0.38f - 0.21f) * t;
        const float dx = u - 0.57f;
        const float dy = (v - horizon) * 1.6f;
        const float glow = std::exp(-(dx * dx + dy * dy) * 22.0f);
        r += 0.30f * glow;
        g += 0.20f * glow;
        b += 0.08f * glow;
      } else {
        const float t = (v - horizon) / (1.0f - horizon);
        const float road = std::fabs(u - 0.5f) < 0.05f + 0.42f * t ? 1.0f : 0.0f;
        r = (0.30f - 0.22f * t) * (0.72f + 0.28f * road);
        g = (0.24f - 0.17f * t) * (0.72f + 0.28f * road);
        b = (0.20f - 0.13f * t) * (0.72f + 0.28f * road);
        const float lane = std::fabs(u - 0.5f) < 0.004f + 0.012f * t && std::fmod(t * 9.0f + 0.2f, 1.0f) < 0.5f ? 0.10f : 0.0f;
        r += lane;
        g += lane * 0.9f;
        b += lane * 0.7f;
      }
      for (const Block& block : blocks) {
        if (u >= block.x0 && u <= block.x1 && v >= block.top && v < horizon + 0.012f) {
          const float depth = std::min(1.0f, std::fabs(u - 0.5f) * 2.2f);
          const float shade = 0.035f + 0.07f * (1.0f - depth);
          r = shade * 1.5f + 0.10f * (1.0f - depth);
          g = shade * 1.25f + 0.06f * (1.0f - depth);
          b = shade * 1.3f + 0.05f * (1.0f - depth);
        }
      }
      const float corner = 1.0f - 0.35f * ((u - 0.5f) * (u - 0.5f) + (v - 0.5f) * (v - 0.5f)) * 2.0f;
      const float grain = noise() * 0.018f;
      const auto pack = [&](float value) {
        const float out = std::max(0.0f, std::min(1.0f, value * corner + grain));
        return static_cast<uint8_t>(std::pow(out, 1.0f / 1.1f) * 255.0f + 0.5f);
      };
      uint8_t* p = &pixels[(static_cast<size_t>(y) * width + x) * 4];
      p[0] = pack(r);
      p[1] = pack(g);
      p[2] = pack(b);
      p[3] = 255;
    }
  }
  return pixels;
}

bool LoadImageFile(const std::wstring& path, std::vector<uint8_t>* pixels, int* width, int* height) {
  IWICImagingFactory* factory = nullptr;
  IWICBitmapDecoder* decoder = nullptr;
  IWICBitmapFrameDecode* frame = nullptr;
  IWICFormatConverter* converter = nullptr;
  bool ok = false;
  do {
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) break;
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder))) break;
    if (FAILED(decoder->GetFrame(0, &frame))) break;
    if (FAILED(factory->CreateFormatConverter(&converter))) break;
    if (FAILED(converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom))) {
      break;
    }
    UINT w = 0;
    UINT h = 0;
    if (FAILED(converter->GetSize(&w, &h)) || w == 0 || h == 0 || w > 16384 || h > 16384) break;
    pixels->resize(static_cast<size_t>(w) * h * 4);
    if (FAILED(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(pixels->size()), pixels->data()))) break;
    *width = static_cast<int>(w);
    *height = static_cast<int>(h);
    ok = true;
  } while (false);
  Release(converter);
  Release(frame);
  Release(decoder);
  Release(factory);
  return ok;
}

bool SavePng(const std::wstring& path, const uint8_t* bgra, int width, int height, int stride) {
  IWICImagingFactory* factory = nullptr;
  IWICStream* stream = nullptr;
  IWICBitmapEncoder* encoder = nullptr;
  IWICBitmapFrameEncode* frame = nullptr;
  bool ok = false;
  do {
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) break;
    if (FAILED(factory->CreateStream(&stream))) break;
    if (FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) break;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))) break;
    if (FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache))) break;
    if (FAILED(encoder->CreateNewFrame(&frame, nullptr))) break;
    if (FAILED(frame->Initialize(nullptr))) break;
    if (FAILED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height)))) break;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&format))) break;
    if (FAILED(frame->WritePixels(static_cast<UINT>(height), static_cast<UINT>(stride),
                                  static_cast<UINT>(stride) * static_cast<UINT>(height), const_cast<BYTE*>(bgra)))) {
      break;
    }
    if (FAILED(frame->Commit()) || FAILED(encoder->Commit())) break;
    ok = true;
  } while (false);
  Release(frame);
  Release(encoder);
  Release(stream);
  Release(factory);
  return ok;
}

bool CreatePicture(const Options& options) {
  std::vector<uint8_t> pixels;
  int width = 0;
  int height = 0;
  if (options.backdrop.empty() || !LoadImageFile(options.backdrop, &pixels, &width, &height)) {
    if (!options.backdrop.empty()) std::fprintf(stderr, "cannot read the backdrop; using the drawn stand-in\n");
    width = 1920;
    height = 1080;
    pixels = DrawStandIn(width, height);
  }
  D3D11_TEXTURE2D_DESC desc{};
  desc.Width = static_cast<UINT>(width);
  desc.Height = static_cast<UINT>(height);
  desc.MipLevels = 1;
  desc.ArraySize = 1;
  desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.SampleDesc.Count = 1;
  desc.Usage = D3D11_USAGE_IMMUTABLE;
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  D3D11_SUBRESOURCE_DATA data{};
  data.pSysMem = pixels.data();
  data.SysMemPitch = static_cast<UINT>(width) * 4;
  ID3D11Texture2D* texture = nullptr;
  if (FAILED(g_gpu.device->CreateTexture2D(&desc, &data, &texture))) return false;
  const HRESULT hr = g_gpu.device->CreateShaderResourceView(texture, nullptr, &g_gpu.picture);
  texture->Release();
  g_gpu.picture_aspect = static_cast<float>(width) / static_cast<float>(height);
  return SUCCEEDED(hr);
}

// The catalog's pictures, from the pack the build put into the lab: each in its cell of one sheet,
// as the plugin's overlay keeps them. Without a pack the cards show a figure instead.
void CreatePortraits() {
  const HRSRC found = FindResourceW(nullptr, kPortraitPackResource, MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
  const void* data = loaded ? LockResource(loaded) : nullptr;
  if (!data || !ReadPortraitPack(static_cast<const uint8_t*>(data), SizeofResource(nullptr, found), &g_pack)) return;
  if (g_pack.empty()) return;
  std::vector<uint8_t> sheet(static_cast<size_t>(kPortraitSheetWidth) * kPortraitSheetHeight * 4);
  for (size_t i = 0; i < g_pack.size() && i < static_cast<size_t>(kPortraitCells); ++i) {
    int x = 0;
    int y = 0;
    const std::vector<uint8_t> cell = PortraitPixels(g_pack[i]);
    if (cell.empty() || !PortraitCellOrigin(static_cast<int>(i), &x, &y)) continue;
    for (int row = 0; row < kPortraitHeight; ++row) {
      std::copy(cell.begin() + static_cast<ptrdiff_t>(row) * kPortraitWidth * 4,
                cell.begin() + static_cast<ptrdiff_t>(row + 1) * kPortraitWidth * 4,
                sheet.begin() + (static_cast<ptrdiff_t>(y + row) * kPortraitSheetWidth + x) * 4);
    }
  }
  D3D11_TEXTURE2D_DESC desc{};
  desc.Width = static_cast<UINT>(kPortraitSheetWidth);
  desc.Height = static_cast<UINT>(kPortraitSheetHeight);
  desc.MipLevels = 1;
  desc.ArraySize = 1;
  desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.SampleDesc.Count = 1;
  desc.Usage = D3D11_USAGE_IMMUTABLE;
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  D3D11_SUBRESOURCE_DATA pixels{};
  pixels.pSysMem = sheet.data();
  pixels.SysMemPitch = static_cast<UINT>(kPortraitSheetWidth) * 4;
  ID3D11Texture2D* texture = nullptr;
  if (FAILED(g_gpu.device->CreateTexture2D(&desc, &pixels, &texture))) return;
  g_gpu.device->CreateShaderResourceView(texture, nullptr, &g_gpu.portraits);
  texture->Release();
}

void CreateVehiclePreviews() {
  const HRSRC found = FindResourceW(nullptr, kVehiclePreviewPackResource, MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
  const void* data = loaded ? LockResource(loaded) : nullptr;
  if (!data || !ReadPortraitPackSized(static_cast<const uint8_t*>(data), SizeofResource(nullptr, found),
                                      kVehiclePreviewWidth, kVehiclePreviewHeight, &g_vehicle_pack)) {
    return;
  }
  if (g_vehicle_pack.empty()) return;
  std::vector<uint8_t> sheet(static_cast<size_t>(kVehiclePreviewSheetWidth) * kVehiclePreviewSheetHeight * 4);
  for (size_t i = 0; i < g_vehicle_pack.size() && i < static_cast<size_t>(kVehiclePreviewCells); ++i) {
    int x = 0, y = 0;
    const std::vector<uint8_t> cell = PortraitPixelsSized(g_vehicle_pack[i], kVehiclePreviewWidth, kVehiclePreviewHeight);
    if (cell.empty() || !VehiclePreviewCellOrigin(static_cast<int>(i), &x, &y)) continue;
    for (int row = 0; row < kVehiclePreviewHeight; ++row) {
      std::copy(cell.begin() + static_cast<ptrdiff_t>(row) * kVehiclePreviewWidth * 4,
                cell.begin() + static_cast<ptrdiff_t>(row + 1) * kVehiclePreviewWidth * 4,
                sheet.begin() + (static_cast<ptrdiff_t>(y + row) * kVehiclePreviewSheetWidth + x) * 4);
    }
  }
  D3D11_TEXTURE2D_DESC desc{};
  desc.Width = static_cast<UINT>(kVehiclePreviewSheetWidth);
  desc.Height = static_cast<UINT>(kVehiclePreviewSheetHeight);
  desc.MipLevels = 1;
  desc.ArraySize = 1;
  desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.SampleDesc.Count = 1;
  desc.Usage = D3D11_USAGE_IMMUTABLE;
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  D3D11_SUBRESOURCE_DATA pixels{};
  pixels.pSysMem = sheet.data();
  pixels.SysMemPitch = static_cast<UINT>(kVehiclePreviewSheetWidth) * 4;
  ID3D11Texture2D* texture = nullptr;
  if (FAILED(g_gpu.device->CreateTexture2D(&desc, &pixels, &texture))) return;
  g_gpu.device->CreateShaderResourceView(texture, nullptr, &g_gpu.vehicle_previews);
  texture->Release();
}

// --- device ----------------------------------------------------------------------------------

bool CreateDevice(HWND hwnd, int width, int height, bool offscreen) {
  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
  for (const D3D_DRIVER_TYPE driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
    HRESULT hr;
    if (offscreen) {
      hr = D3D11CreateDevice(nullptr, driver, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &g_gpu.device, nullptr, &g_gpu.context);
    } else {
      DXGI_SWAP_CHAIN_DESC desc{};
      desc.BufferCount = 2;
      desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
      desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
      desc.OutputWindow = hwnd;
      desc.SampleDesc.Count = 1;
      desc.Windowed = TRUE;
      desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
      hr = D3D11CreateDeviceAndSwapChain(nullptr, driver, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &desc, &g_gpu.swap,
                                         &g_gpu.device, nullptr, &g_gpu.context);
    }
    if (SUCCEEDED(hr)) break;
  }
  if (!g_gpu.device) return false;
  if (offscreen) {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(width);
    desc.Height = static_cast<UINT>(height);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(g_gpu.device->CreateTexture2D(&desc, nullptr, &g_gpu.offscreen))) return false;
    return SUCCEEDED(g_gpu.device->CreateRenderTargetView(g_gpu.offscreen, nullptr, &g_gpu.target));
  }
  ID3D11Texture2D* back = nullptr;
  if (FAILED(g_gpu.swap->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
  const HRESULT hr = g_gpu.device->CreateRenderTargetView(back, nullptr, &g_gpu.target);
  back->Release();
  return SUCCEEDED(hr);
}

void ResizeSwapChain(int width, int height) {
  Release(g_gpu.target);
  g_gpu.swap->ResizeBuffers(0, static_cast<UINT>(width), static_cast<UINT>(height), DXGI_FORMAT_UNKNOWN, 0);
  ID3D11Texture2D* back = nullptr;
  if (SUCCEEDED(g_gpu.swap->GetBuffer(0, IID_PPV_ARGS(&back)))) {
    g_gpu.device->CreateRenderTargetView(back, nullptr, &g_gpu.target);
    back->Release();
  }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  if (ImGui_ImplWin32_WndProcHandler(hwnd, message, wparam, lparam)) return 1;
  switch (message) {
    case WM_SIZE:
      if (wparam != SIZE_MINIMIZED) {
        g_resize_width = LOWORD(lparam);
        g_resize_height = HIWORD(lparam);
      }
      return 0;
    case WM_GETMINMAXINFO:
      reinterpret_cast<MINMAXINFO*>(lparam)->ptMinTrackSize = POINT{960, 600};
      return 0;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
    default:
      return DefWindowProcW(hwnd, message, wparam, lparam);
  }
}

// --- the editor ------------------------------------------------------------------------------

// Stands in for the game: every knob is there and keeps what it is given, and the camera
// sees from one fixed view.
class LabHost : public ui::Host {
 public:
  std::string Version() const override { return "0.2.9"; }
  std::string RunsIn() const override { return "Vodka 0.9.2"; }
  LabHost() {
    const float defaults[] = {55.0f, 0.0f, 6.0f,                      // fov, roll, fly speed
                              0.0f, 0.0f, 0.0f,                       // contrast, saturation, temperature
                              0.0f, 0.0f, 0.0f,                       // shadow colour, highlight colour, faded film
                              0.0f, 0.0f, 1.0f,                       // brightness, fade, sharpness
                              0.0f,                                   // exposure shift
                              1.0f, 1.0f, 1.0f,                       // vignette and its amount, grain
                              -1.0f, -1.0f, 0.0f, 30.0f, 1.0f, 1.0f,  // grain amount, size, saturation, hue, moving, soft
                              0.0f, 0.0f, 0.0f,                       // halation, chromatic aberration, fisheye
                              0.0f, 0.0f, 0.0f, 0.0f, 2.0f,           // lens flare, light streaks, motion blur (on, intensity, quality=High)
                              100.0f,                                 // how much of the LUT shows
                              0.0f, 12.0f, 0.5f,                      // depth of field
                              0.0f, 1.0f,                             // frozen, speed
                              0.0f,                                   // level soldiers: as the director starts
                              1.0f,                                   // the city's parked cars: there
                              0.0f,                                   // the person's own soldier: hidden, as the director starts
                              14.0f, 1.0f, -1.0f, 0.0f};              // time of day, clock running, game's weather, wet tarmac
    static_assert(sizeof(defaults) / sizeof(defaults[0]) == static_cast<size_t>(ui::Knob::Count), "one default a knob");
    for (size_t i = 0; i < kCount; ++i) defaults_[i] = values_[i] = defaults[i];
    view_.position[0] = 12.0f;
    view_.position[1] = 1.7f;
    view_.position[2] = -4.0f;
    // A few soldiers of a level, nearest the middle of the picture first: the director takes
    // them into the film as actors.
    const float distances[] = {6.8f, 9.1f, 12.4f, 15.7f, 33.0f};
    for (int i = 0; i < 5; ++i) {
      ui::ActorInfo soldier;
      soldier.id = 0x1001 + static_cast<uint64_t>(i);
      soldier.name = "Soldier " + std::to_string(i + 1);
      soldier.position[0] = -965.1f + static_cast<float>(i) * 2.0f;
      soldier.position[1] = 199.1f;
      soldier.position[2] = 174.5f + static_cast<float>(i);
      soldier.heading = 0.4f * static_cast<float>(i);
      soldier.distance = distances[i];
      soldiers_.push_back(soldier);
    }
    // Clips as a level lists them: made-up names in the shape of the game's paths
    // (Animations/<project>/Assets/...), and a few cinematics at 30 frames a second.
    const struct {
      const char* name;
      float frames;
      float fps;
    } clips[] = {
        {"Animations/Glacier/Assets/1P/Common/2HGadget/Loco/A_1P_2HGadget_Prone_Crawl_Right_01", 48, 60},
        {"Animations/Glacier/Assets/1P/Common/2HGadget/Loco/A_1P_2HGadget_Prone_Idle_01", 6, 60},
        {"Animations/Glacier/Assets/1P/Common/LMG/Loco/A_1P_LMG_Prone_Crawl_Bwd_01", 52, 60},
        {"Animations/Glacier/Assets/1P/Common/Pistol/Loco/A_1P_Pistol_Stand_Start_Sprint_01", 138, 60},
        {"Animations/Glacier/Assets/1P/Weapons/Rifles/HK433/A_1P_HK433_Stand_Reload_01", 150, 60},
        {"Animations/Glacier/Assets/3P/Idle/A_3P_Crouch_Idle_01", 120, 30},
        {"Animations/Glacier/Assets/3P/Idle/A_3P_Stand_Idle_01", 188, 30},
        {"Animations/Glacier/Assets/3P/Idle/A_3P_Stand_Idle_Relaxed_01", 240, 30},
        {"Animations/Glacier/Assets/3P/Locomotion/Crouch/A_3P_Crouch_Walk_Fwd_01", 36, 30},
        {"Animations/Glacier/Assets/3P/Locomotion/Stand/A_3P_Stand_Run_Fwd_01", 24, 30},
        {"Animations/Glacier/Assets/3P/Locomotion/Stand/A_3P_Stand_Sprint_Fwd_01", 20, 30},
        {"Animations/Glacier/Assets/3P/Locomotion/Stand/A_3P_Stand_Walk_Fwd_01", 32, 30},
        {"Animations/Glacier/Assets/3P/Traversal/Climb/A_3P_Climb_Ledge_01", 150, 30},
        {"Animations/Glacier/Assets/3P/Traversal/Vault/A_3P_Vault_High_01", 62, 30},
        {"Animations/Glacier/Assets/3P/Traversal/Vault/A_3P_Vault_Low_01", 45, 30},
        {"Animations/Glacier/Assets/3P/Gestures/A_3P_Gesture_Halt_01", 54, 30},
        {"Animations/Glacier/Assets/3P/Gestures/A_3P_Gesture_Point_01", 48, 30},
        {"Animations/Glacier/Assets/3P/Gestures/A_3P_Gesture_Wave_01", 70, 30},
        {"Animations/Glacier/Assets/3P/Weapons/Pistols/M17/A_3P_M17_Stand_Draw_01", 28, 30},
        {"Animations/Glacier/Assets/3P/Weapons/Pistols/M17/A_3P_M17_Stand_Reload_01", 64, 30},
        {"Animations/Glacier/Assets/3P/Weapons/Rifles/HK433/A_3P_HK433_Crouch_Reload_01", 92, 30},
        {"Animations/Glacier/Assets/3P/Weapons/Rifles/HK433/A_3P_HK433_Stand_Reload_01", 96, 30},
        {"Animations/Glacier/Assets/3P/Weapons/Rifles/HK433/A_3P_HK433_Stand_ReloadEmpty_01", 118.8f, 30},
        {"Animations/Glacier/Assets/3P/Weapons/Rifles/M4A1/A_3P_M4A1_Stand_Reload_01", 90, 30},
        {"Animations/Glacier/Assets/Campaign/Cinematics/m01/C_m01_Briefing_Commander_01", 1820, 30},
        {"Animations/Glacier/Assets/Campaign/Cinematics/m01/C_m01_Intro_Soldier_A_01", 960, 30},
        {"Animations/Glacier/Assets/Campaign/Cinematics/m01/C_m01_Intro_Soldier_B_01", 960, 30},
        {"Animations/Glacier/Assets/Campaign/Cinematics/m02/C_m02_Breach_Door_01", 410, 30},
        {"Animations/Kingston/Assets/Cinematic/RTC/Conquest/RTC_Insertion_01", 600, 30},
        {"Animations/Glacier/Assets/Vehicles/Air/Parachute/A_3P_Parachute_Deploy_01", 60, 30},
        {"Animations/Glacier/Assets/Vehicles/Air/Parachute/A_3P_Parachute_Idle_01", 188, 30},
        {"Animations/Glacier/Assets/Props/Door/A_Door_Open_Push_01", 0, 0},
    };
    for (size_t i = 0; i < sizeof(clips) / sizeof(clips[0]); ++i) {
      ui::AnimInfo clip;
      clip.id = 0x2000 + i;
      clip.name = clips[i].name;
      clip.frames = clips[i].frames;
      clip.fps = clips[i].fps;
      clip.sixtieths = clips[i].fps > 0 ? static_cast<int>(std::lround(clips[i].frames / clips[i].fps * 60.0f)) : 0;
      clip.loaded = clips[i].fps > 0;
      // What each is made for, as the game's rigs go: the soldier's body (rig kSoldierRig, the whole
      // body kWholeBody), his upper body under a weapon, first-person arms, and props and vehicles.
      const std::string name = clips[i].name;
      const bool arms = name.find("/1P/") != std::string::npos;
      const bool other = name.find("/Vehicles/") != std::string::npos || name.find("/Props/") != std::string::npos;
      clip.rig = arms ? kArmsRig : other ? kPropRig : kSoldierRig;
      clip.dofs = name.find("/Weapons/") != std::string::npos ? kUpperBody : kWholeBody;
      clips_.push_back(clip);
    }
    std::sort(clips_.begin(), clips_.end(), [](const ui::AnimInfo& a, const ui::AnimInfo& b) { return a.name < b.name; });
  }
  bool Has(ui::Knob) const override { return true; }
  bool gta6_live_ = false;
  bool grades_itself_ = true;
  bool GradesItself() const override { return grades_itself_; }
  bool DepthLensReady() const override { return gta6_live_; }
  bool CanSwitchVehicles() const override { return gta6_live_; }
  bool MakesProps() const override { return gta6_live_; }
  bool EasesScenes() const override { return gta6_live_; }

  struct Gta6Ped {
    uint64_t id = 0;
    std::string model;
    std::string name;
    std::string category;
  };
  static std::string PrettyPedName(const std::string& model) {
    std::string_view name = model;
    for (const std::string_view prefix : {std::string_view("cs_"), std::string_view("ig_"), std::string_view("a_")}) {
      if (name.size() > prefix.size() && name.substr(0, prefix.size()) == prefix) {
        name.remove_prefix(prefix.size());
        break;
      }
    }
    std::string shown;
    bool start = true;
    for (const char c : name) {
      if (c == '_') {
        shown += ' ';
        start = true;
        continue;
      }
      shown += start ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
      start = false;
    }
    return shown;
  }
  static const std::vector<Gta6Ped>& Gta6Peds() {
    static const std::vector<Gta6Ped> kPeds = [] {
      std::vector<Gta6Ped> out;
      const std::string_view text = Packed(L"PEDS");
      size_t at = 0;
      uint64_t next_id = 1;
      while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        if (line.empty() || line.front() == '#') continue;
        const size_t bar = line.find('|');
        if (bar == std::string_view::npos) continue;
        std::string_view rest = line.substr(bar + 1);
        const size_t next = rest.find('|');
        Gta6Ped ped;
        ped.category = std::string(line.substr(0, bar));
        ped.model = std::string(rest.substr(0, next));
        if (ped.model.empty()) continue;
        const uint64_t id = next_id++;
        if (ped.category.rfind("Animals", 0) == 0) continue;
        const size_t named = rest.find("name=");
        ped.name = named != std::string_view::npos ? std::string(rest.substr(named + 5)) : PrettyPedName(ped.model);
        ped.id = id;
        out.push_back(std::move(ped));
      }
      return out;
    }();
    return kPeds;
  }
  static const std::vector<Scene>& Gta6Scenes() {
    static const std::vector<Scene> kScenes = ParseScenes(Packed(L"SCENES"));
    return kScenes;
  }
  static const std::vector<GamePerformance>& Gta6Performances() {
    static const std::vector<GamePerformance> kPerformances = ParsePerformances(Packed(L"PERFORMANCES"));
    return kPerformances;
  }
  static const std::vector<GamePerformance>& Gta6Faces() {
    static const std::vector<GamePerformance> kFaces = ParsePerformances(Packed(L"FACES"), kFaceRoot);
    return kFaces;
  }
  static const std::vector<Duo>& Gta6Duos() {
    static const std::vector<Duo> kDuos = ResolveDuos(ParseDuos(Packed(L"DUOS")), Gta6Scenes());
    return kDuos;
  }
  const std::vector<GamePerformance>* Faces() const override { return gta6_live_ ? &Gta6Faces() : nullptr; }
  std::string PerformanceFolder(const std::string& weapon) const override {
    if (!gta6_live_) return {};
    return PerformanceFolderFor(Gta6Performances(), WeaponKindOf(weapon));
  }
  int WeaponPerformanceRank(const std::string& path, const std::string& weapon) const override {
    if (!gta6_live_) return 0;
    for (const GamePerformance& one : Gta6Performances()) {
      if (one.path == path) return WeaponPick(one, WeaponKindOf(weapon));
    }
    return 0;
  }
  bool Ground(const float from[3], const float to[3], float hit[3]) const override {
    if (!gta6_live_) return false;
    const float dy = to[1] - from[1];
    if (std::fabs(dy) < 1e-6f) return false;
    const float t = (199.1f - from[1]) / dy;
    if (t < 0.0f || t > 1.0f) return false;
    hit[0] = from[0] + (to[0] - from[0]) * t;
    hit[1] = 199.1f;
    hit[2] = from[2] + (to[2] - from[2]) * t;
    return true;
  }
  void EnableGta6Live() {
    gta6_live_ = true;
    city_ = city_arms_ = city_seats_ = city_walks_ = city_lights_ = true;
    no_cues_ = duo_ = vehicles_ = props_ = makes_ = perches_ = poses_ = dress_ = shop_ = true;
    places_can_ = mission_can_ = notices_can_ = grades_itself_ = true;
    lights_ = false;
    outfits_ = 5;
    soldiers_.clear();
    leases_.clear();
    made_kinds_.clear();
    view_.position[0] = -963.0f;
    view_.position[1] = 200.9f;
    view_.position[2] = 177.0f;
    view_.yaw = 0.0f;
    view_.pitch = -0.08f;
    view_.roll = 0.0f;
  }
  // The focus view, in the lab of a host that has the scene's depth: only the switch, nothing is tinted.
  bool focus_shown_ = false;
  // Help > Save diagnostic, in the lab: where to, and over a frame later.
  std::string diagnostic_;
  int diagnostic_asks_ = 0;
  bool SaveDiagnostic(const std::string& path, std::string*) override {
    diagnostic_ = path;
    diagnostic_asks_ = 0;
    return true;
  }
  bool DiagnosticDone(std::string* error) override {
    error->clear();
    return ++diagnostic_asks_ == 2;
  }
  // "no-launcher": as the edition for a mod loader, which has no scripts to make that zip.
  std::string log_folder_;
  std::string LogFolder() const override { return log_folder_; }
  bool CanShowFocus() const override { return grades_itself_; }
  bool FocusShown() const override { return focus_shown_; }
  void ShowFocus(bool shown) override { focus_shown_ = shown; }
  std::vector<ui::DropdownOption> Weathers() const override {
    std::vector<ui::DropdownOption> weathers;
    for (int i = 0; i < kWeatherKindCount; ++i) weathers.push_back({i, kWeatherKinds[i].label, ""});
    return weathers;
  }
  float Get(ui::Knob knob) const override {
    // The clock is where the film has it, as the game's is (its keys, its hour, an undo of that).
    float hour = 0;
    if (knob == ui::Knob::WorldHour && film_ && SampleHour(film_->shot().hour_keys, film_->hour_time(), &hour)) return hour;
    if (knob == ui::Knob::WorldHour && film_ && film_->film().world.hour >= 0) return film_->film().world.hour;
    return values_[Index(knob)];
  }
  // "look-lut" and "look-lut-missing": the film's LUT as the game's side would have it.
  ui::LutNow lut_;
  ui::LutNow Lut() const override { return lut_; }
  ui::UpdateNow update_;
  ui::UpdateNow UpdateState() const override { return update_; }
  bool OpenUpdate(std::string*) override { return true; }
  std::vector<MissionEntry> missions_;
  std::string started_mission_;
  int started_checkpoint_ = -1;
  bool started_keep_outfits_ = true;
  std::vector<MissionEntry> Missions() const override { return missions_; }
  bool StartMission(const std::string& mission_id, int checkpoint, bool keep_outfits, std::string*) override {
    started_mission_ = mission_id;
    started_checkpoint_ = checkpoint;
    started_keep_outfits_ = keep_outfits;
    return true;
  }
  std::string OverlayProblem() const override { return overlay_problem_; }
  std::string OwnFolder() const override { return own_folder_; }
  std::string overlay_problem_, own_folder_;
  void Set(ui::Knob knob, float value) override { values_[Index(knob)] = value; }
  void Reset(ui::Knob knob) override { values_[Index(knob)] = defaults_[Index(knob)]; }
  // The clip whose name ends in `end`, for staging a picture; 0 if none does.
  uint64_t ClipEndingIn(const std::string& end) const {
    for (const ui::AnimInfo& clip : clips_) {
      if (clip.name.size() >= end.size() && clip.name.compare(clip.name.size() - end.size(), end.size(), end) == 0) return clip.id;
    }
    return 0;
  }
  // The film's actors and their soldiers, as the plugin gives them: an actor the film hides is
  // not drawn.
  std::vector<ui::ActorInfo> Actors() const override {
    std::vector<ui::ActorInfo> out;
    if (!film_) return out;
    for (const Item& item : film_->shot().items) {
      const auto lease = leases_.find(item.id);
      if (item.kind != ItemKind::Actor || lease == leases_.end()) continue;
      for (const ui::ActorInfo& soldier : soldiers_) {
        if (soldier.id != lease->second) continue;
        ui::ActorInfo actor = soldier;
        actor.item = item.id;
        actor.visible = !item.hidden;
        out.push_back(actor);
      }
    }
    return out;
  }
  // The nearest soldier of the level no other actor has: the lab's picture has them all in the
  // middle. Not one made for the film: he waits out of the picture until he is given again.
  uint64_t SoldierInView(int item, std::string* name, std::string* error) const override {
    if (gta6_live_) {
      *error = "The game's own people cannot be taken into the film yet: add an actor with +";
      return 0;
    }
    for (const ui::ActorInfo& soldier : soldiers_) {
      if (soldier.made) continue;
      bool taken = false;
      for (const auto& [other, id] : leases_) taken = taken || (other != item && id == soldier.id && Exists(other));
      if (taken) continue;
      *name = soldier.name;
      return soldier.id;
    }
    *error = "No soldier of the level is free to take";
    return 0;
  }
  void GiveSoldier(int item, uint64_t soldier) override { leases_[item] = soldier; }
  // Recast as another kind: he has no soldier now, and the cast keeper (KeepCast) has one of his kind
  // made on his mark, as the plugin's does.
  void LetGoOfSoldier(int item) override { leases_.erase(item); }
  // A soldier of the `kind_index`th kind, made for the film and standing at `place` at once, as the
  // game's would be after its second or two: for a state that begins with him.
  uint64_t MadeNow(size_t kind_index, const float place[3]) {
    ui::ActorInfo soldier;
    soldier.made = true;
    soldier.id = 0x4001 + made_kinds_.size();
    soldier.name = "Soldier " + std::to_string(soldiers_.size() + 1);
    for (int i = 0; i < 3; ++i) soldier.position[i] = place[i];
    made_kinds_[soldier.id] = 0x3001 + kind_index;
    soldiers_.push_back(soldier);
    return soldier.id;
  }
  // The same for a kind by its id (the C Actor's, ui::kCustomActorKind), which the cast keeper then leaves as it is.
  uint64_t MadeAs(uint64_t kind, const float place[3]) {
    const uint64_t soldier = MadeNow(0, place);
    made_kinds_[soldier] = kind;
    return soldier;
  }
  // As the plugin's stage does, at once: each marked actor's soldier stands on its mark.
  void MarksChanged() override {
    if (!film_) return;
    for (const Item& item : film_->shot().items) {
      const auto lease = leases_.find(item.id);
      if (item.kind != ItemKind::Actor || !item.marked || lease == leases_.end()) continue;
      for (ui::ActorInfo& soldier : soldiers_) {
        if (soldier.id != lease->second) continue;
        for (int i = 0; i < 3; ++i) soldier.position[i] = item.position[i];
      }
    }
  }
  bool FrameActor(uint64_t id) override {
    for (const ui::ActorInfo& soldier : soldiers_) {
      if (soldier.id == id) return true;
    }
    return false;
  }
  bool FramePoint(const float point[3], float metres) override { return true; }
  // The level's lights, as the plugin finds them (plugin/lights.h): a few lamps and lights about the
  // stand-in street, some on and some off. A light of the film is held as its keys say at the playhead.
  bool lights_ = false;
  struct LabLight {
    uint64_t id;
    LightKind kind;
    float position[3];
    bool on;
  };
  std::vector<LabLight> lab_lights_ = {
      {0x2001, LightKind::Lamp, {-962.5f, 202.6f, 168.0f}, true},
      {0x2002, LightKind::Lamp, {-966.0f, 202.4f, 166.5f}, false},
      {0x2003, LightKind::Spot, {-960.0f, 203.1f, 165.0f}, true},
      {0x2004, LightKind::Sphere, {-967.5f, 200.4f, 170.0f}, true},
      {0x2005, LightKind::Panel, {-958.5f, 201.8f, 169.5f}, false},
      {0x2006, LightKind::Tube, {-964.0f, 203.4f, 162.0f}, true},
  };
  bool city_lights_ = true;
  bool CanLight() const override { return lights_ || city_lights_; }
  bool MakesLights() const override { return city_lights_; }
  // "lights-refused": the game does not offer its studio lights.
  std::string studio_why_;
  std::string studio_missing_;   // "lighting-missing": its list has no bulb
  ui::StudioLightsNow StudioLights() const override { return {city_lights_ && studio_why_.empty(), false, light_modes_, studio_why_, studio_missing_}; }
  bool light_modes_ = false;   // "lighting-mode": they can shine on people alone
  // A light flown: while the right button is held, W, A, S, D, E and Q and the wheel move it and the pointer turns it.
  bool CanFlyLight() const override { return city_lights_; }
  LightMove FlyLight() override {
    const ImGuiIO& io = ImGui::GetIO();
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) return {};
    const auto held = [](ImGuiKey more, ImGuiKey less) { return (ImGui::IsKeyDown(more) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(less) ? 1.0f : 0.0f); };
    FlyInput input;
    input.forward = held(ImGuiKey_W, ImGuiKey_S);
    input.right = held(ImGuiKey_D, ImGuiKey_A);
    input.up = held(ImGuiKey_E, ImGuiKey_Q);
    input.turn = io.MouseDelta.x;
    input.look_up = -io.MouseDelta.y;
    FlyPose camera;
    camera.yaw = view_.yaw;
    camera.pitch = view_.pitch;
    return LightMoveOf(input, {}, false, io.MouseWheel, io.DeltaTime, camera, FlyTuning{});
  }
  const Item* FilmLightItem(const LabLight& light) const {
    if (!film_) return nullptr;
    for (const Item& item : film_->shot().items) {
      if (item.kind != ItemKind::Light || item.light != light.kind) continue;
      const float dx = item.position[0] - light.position[0], dy = item.position[1] - light.position[1],
                  dz = item.position[2] - light.position[2];
      if (dx * dx + dy * dy + dz * dz < 0.25f * 0.25f) return &item;
    }
    return nullptr;
  }
  float FromCamera(const float* position) const {
    const float dx = position[0] - view_.position[0], dy = position[1] - view_.position[1],
                dz = position[2] - view_.position[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
  }
  // On as the film has it at the playhead, else as the level has it.
  bool LabLightOn(const LabLight& light) const {
    const Item* item = FilmLightItem(light);
    if (!item || item->hidden) return light.on;
    const int wanted = LightAt(*item, film_->playhead());
    return wanted == kLightAsTheLevelHasIt ? light.on : wanted == 1;
  }
  ui::FilmLightNow FilmLight(int item_id) const override {
    ui::FilmLightNow out;
    out.looked = true;   // the stand-in knows its lights at once
    if (city_lights_ && film_) {
      for (const Item& item : film_->shot().items) {
        if (item.id != item_id || item.kind != ItemKind::Light || item.light != LightKind::Own) continue;
        out.found = true;
        out.on = OwnLightOn(item, film_->playhead());
        out.held = true;
        out.distance = FromCamera(item.position);
      }
      return out;
    }
    for (const LabLight& light : lab_lights_) {
      const Item* item = FilmLightItem(light);
      if (!item || item->id != item_id) continue;
      out.found = true;
      out.on = LabLightOn(light);
      out.held = !item->hidden && LightAt(*item, film_->playhead()) != kLightAsTheLevelHasIt;
      out.own = light.on;
      out.distance = FromCamera(light.position);
    }
    return out;
  }
  // The game's vehicles, as the plugin reads them from its catalog (plugin/vehicles.h): some of the
  // campaign's own, and the film's are made at once.
  bool vehicles_ = false;
  // "vehicle-city...": the game is the city (GTA VI): its vehicles are the list the editor carries
  // (data/vehicles.txt), hundreds of models in eight tabs, and they neither drive nor blow up.
  bool city_ = false;
  bool CanVehicle() const override { return vehicles_; }
  bool hud_hidden_ = false;
  bool CanHideHud() const override { return true; }
  bool HudHidden() const override { return hud_hidden_; }
  void HideHud(bool hide) override { hud_hidden_ = hide; }
  // The props' picker with the game's own list; a few sizes stand in for the game's.
  bool props_ = false;
  bool CanProp() const override { return props_; }
  PropListPtr PropModels() const override {
    static const PropListPtr kList = std::make_shared<const PropList>(ReadPropList(Packed(L"PROPS")));
    return kList;
  }
  bool PropBoxOf(const std::string& model, PropBox* box) const override {
    struct Known { const char* has; float across, along, up; };
    static const Known kKnown[] = {{"chair", 0.55f, 0.6f, 0.95f},   {"table", 1.8f, 0.9f, 0.75f},     {"streetlight", 0.5f, 2.4f, 7.5f},
                                   {"container", 2.4f, 6.1f, 2.6f}, {"softbox", 0.9f, 0.9f, 2.1f},    {"backdrop", 5.0f, 0.4f, 3.0f},
                                   {"barrier", 1.2f, 0.5f, 1.0f},   {"microphone", 0.4f, 0.4f, 1.5f}};
    for (const Known& known : kKnown) {
      if (model.find(known.has) == std::string::npos) continue;
      box->low[0] = -known.across / 2;
      box->high[0] = known.across / 2;
      box->low[1] = -known.along / 2;
      box->high[1] = known.along / 2;
      box->low[2] = 0;
      box->high[2] = known.up;
      return true;
    }
    return false;
  }
  ui::FilmPropNow FilmProp(int item_id) const override {
    ui::FilmPropNow out;
    if (!film_) return out;
    for (const Item& item : film_->shot().items) {
      if (item.id != item_id || item.kind != ItemKind::Prop) continue;
      out.there = !item.hidden && (gta6_live_ || item.kit.compare(0, 5, "prop_") == 0);
      if (!out.there && !item.hidden) out.why = "the game refused it (is the model's name right?)";
    }
    return out;
  }
  // Customise ("vehicle-shop"): a stand-in for what the game's mod shop offers, the same for every vehicle.
  bool shop_ = false;
  bool CanCustomise() const override { return shop_; }
  VehicleShopPtr ShopOf(int) const override {
    if (!shop_) return nullptr;
    static const VehicleShopPtr shop = [] {
      auto made = std::make_shared<VehicleShop>();
      made->ready = true;
      const auto paints = [](uint32_t first) {
        ShopSlot slot;
        for (int i = 0; i < 48; ++i) {
          ShopPart part;
          part.item = first + static_cast<uint32_t>(i);
          part.colour = true;
          // Round the colour wheel, three lightnesses, and four greys.
          const float hue = static_cast<float>(i % 12) * 30.0f, light = 0.25f + 0.25f * static_cast<float>(i / 12 % 3);
          const auto channel = [&](float n) {
            const float k = std::fmod(n + hue / 30.0f, 12.0f);
            const float a = 0.8f * std::min(light, 1.0f - light);
            return static_cast<uint8_t>(std::lround(255.0f * (light - a * std::max(-1.0f, std::min({k - 3.0f, 9.0f - k, 1.0f})))));
          };
          if (i >= 36) {
            part.r = part.g = part.b = static_cast<uint8_t>(20 + (i - 36) * 20);
          } else {
            part.r = channel(0);
            part.g = channel(8);
            part.b = channel(4);
          }
          part.name = i == 3 ? "Jade" : "Paint " + std::to_string(i);
          slot.parts.push_back(part);
        }
        SortByColour(&slot.parts);
        return slot;
      };
      ShopSlot primary = paints(0x1000u);
      primary.slot = 0xFDB508CBu;
      ShopSlot secondary = paints(0x2000u);
      secondary.slot = 0x96853611u;
      ShopSlot rims;
      rims.slot = 0x975AC445u;
      for (const char* name : {"Poly", "Cognitio Sapientia", "Multispoke 10s SUV Rims", "Yellow Rimbalzo", "", "Cheetah"}) {
        ShopPart part;
        part.item = 0x3000u + static_cast<uint32_t>(rims.parts.size());
        part.name = name;
        rims.parts.push_back(part);
      }
      ShopSlot spoiler;
      spoiler.slot = 0x8CB81681u;
      for (const char* name : {"Ducktail Spoiler", "Angular Canards", "Small Roof Scoop"}) {
        ShopPart part;
        part.item = 0x4000u + static_cast<uint32_t>(spoiler.parts.size());
        part.name = name;
        spoiler.parts.push_back(part);
      }
      ShopSlot tint;
      tint.slot = 0x75139CD6u;
      for (const char* name : {"Light Smoke", "Dark Smoke", "Limo"}) {
        ShopPart part;
        part.item = 0x5000u + static_cast<uint32_t>(tint.parts.size());
        part.name = name;
        tint.parts.push_back(part);
      }
      made->slots = {primary, secondary, rims, spoiler, tint};
      return made;
    }();
    return shop;
  }
  // C Actors ("actor-wardrobe"): the wardrobe the plugin carries (data/wardrobe.txt), and a stand-in for what the game
  // puts on a C Actor's person: the film's list, read back at once, with a T-shirt and a hairstyle of its own look under
  // it. The game would not put on the first piece of the second men's hoodie, so a refused piece is in the picture.
  bool dress_ = false;
  std::string framed_;   // the part of the actor the camera was last brought to ("feet"); "" none yet
  bool at_store_ = false;
  int store_item_ = 0;
  bool CanDress() const override { return dress_; }
  WardrobePtr Wardrobe() const override {
    if (!dress_) return nullptr;
    static const WardrobePtr wardrobe = []() -> WardrobePtr {
      const std::string text = LoadTextResource(nullptr, L"WARDROBE");
      if (text.empty()) return nullptr;
      auto read = std::make_shared<WardrobeData>();
      std::string error;
      if (!ParseWardrobe(text, read.get(), &error)) {
        std::fprintf(stderr, "the wardrobe could not be read: %s\n", error.c_str());
        return nullptr;
      }
      return read;
    }();
    return wardrobe;
  }
  // The first piece of the `skip`th men's garment of a category the game's shops sell: what the stand-in dresses with.
  static const WardrobePiece* MensPiece(const WardrobeData& data, const char* key, size_t skip = 0) {
    GarmentFilter filter;
    filter.sex = Sex::Man;
    filter.kit_gear = false;
    for (const WardrobeCategory& category : data.categories) {
      if (category.key == key) filter.category = category.index;
    }
    if (filter.category < 0) return nullptr;
    size_t seen = 0;
    for (const int g : FindGarments(data, filter)) {
      const WardrobeGarment& garment = data.garments[static_cast<size_t>(g)];
      if (garment.pieces.empty() || data.pieces[static_cast<size_t>(garment.pieces.front())].source != PieceSource::Catalog) continue;
      if (seen++ == skip) return &data.pieces[static_cast<size_t>(garment.pieces.front())];
    }
    return nullptr;
  }
  ui::WardrobeNowPtr WardrobeOf(int item_id) const override {
    const WardrobePtr data = Wardrobe();
    if (!data || !film_) return nullptr;
    const Item* actor = nullptr;
    for (const Item& one : film_->shot().items) {
      if (one.id == item_id && one.kind == ItemKind::Actor) actor = &one;
    }
    if (!actor || !actor->custom) return nullptr;
    auto now = std::make_shared<ui::WardrobeNow>();
    now->lead = "Lucia";   // the character the person plays, whose clothes DressLikeLead copies
    now->ready = leases_.count(item_id) > 0;   // its person is made
    if (!now->ready) {
      // As the plugin says while the person is being made ("actor-wardrobe-unmade").
      now->busy = true;
      now->note = actor->name + "'s person is on its way.";
      return now;
    }
    now->sex = Sex::Man;
    now->body = true;
    now->looks = outfits_;
    const auto category_of = [&data](uint32_t item, uint32_t pack) {
      const WardrobePiece* piece = FindPiece(*data, item, pack);
      const WardrobeCategory* category = piece ? CategoryOf(*data, *piece) : nullptr;
      return category ? category->index : -1;
    };
    for (const DressPiece& piece : actor->dress) {
      if (std::find(given_up_.begin(), given_up_.end(), PieceKey(piece.item, piece.pack)) != given_up_.end()) continue;
      ui::WornPiece worn;
      worn.item = piece.item;
      worn.pack = piece.pack;
      worn.name = ItemName(*data, piece.item, piece.pack);
      worn.category = category_of(piece.item, piece.pack);
      worn.listed = true;
      now->worn.push_back(worn);
    }
    // Its own look's T-shirt and hair, unless taken off or a piece of the film's list took their place.
    const auto own = [&](const WardrobePiece* piece, bool hair) {
      if (!piece) return;
      const int category = category_of(piece->item, piece->pack);
      for (const ui::WornPiece& worn : now->worn) {
        if (worn.category == category) return;
      }
      if (std::find(actor->undress.begin(), actor->undress.end(), piece->item) != actor->undress.end()) return;
      ui::WornPiece worn;
      worn.item = piece->item;
      worn.pack = piece->pack;
      worn.name = PieceName(*data, *piece);
      worn.category = category;
      worn.own = true;
      worn.hair = hair;
      now->worn.push_back(worn);
    };
    own(MensPiece(*data, "T-Shirts & Tops"), false);
    own(MensPiece(*data, "Hairstyles"), true);
    now->given_up = given_up_;
    return now;
  }
  std::vector<uint64_t> given_up_;   // PieceKey of the pieces the stand-in's game would not put on
  float framed_across_ = 0;          // where across the picture the last framing put the actor
  bool FrameDress(int, DressView view, float across) override {
    if (!dress_) return false;
    framed_across_ = across;
    const char* const names[] = {"body", "head", "top", "legs", "feet"};
    const size_t at = static_cast<size_t>(view);
    framed_ = at < 5 ? names[at] : "body";
    return true;
  }
  // The trip ends at once: the actor is at the store or back on its mark the moment it is asked.
  bool GoToStore(int item, bool go, std::string* error) override {
    if (!dress_) {
      *error = "There is no store here";
      return false;
    }
    at_store_ = go;
    store_item_ = go ? item : 0;
    return true;
  }
  ui::StoreNow StoreState() const override {
    ui::StoreNow now;
    now.can = dress_;
    now.at_store = at_store_;
    now.item = store_item_;
    now.name = "A1 Fashions, Southside";
    return now;
  }
  // The stand-in's Lucia wears the first men's hoodie and pants the store sells: Dress like Lucia puts both on the
  // C Actor's list, one undo step, as the plugin puts on what the character wears.
  bool DressLikeLead(int item_id, std::string* error) override {
    const WardrobePtr data = Wardrobe();
    if (!data || !film_) {
      *error = "There is no character to copy here";
      return false;
    }
    std::string name;
    for (const Item& one : film_->shot().items) {
      if (one.id == item_id && one.kind == ItemKind::Actor && one.custom) name = one.name;
    }
    if (name.empty()) {
      *error = "Only a C Actor is dressed like Lucia";
      return false;
    }
    const WardrobePiece* top = MensPiece(*data, "Hoodies");
    const WardrobePiece* legs = MensPiece(*data, "Pants");
    if (!top || !legs) {
      *error = "Lucia wears nothing the store knows of";
      return false;
    }
    Item* edit = film_->EditItem(item_id, "Dress " + name + " like Lucia");
    if (!edit) {
      *error = "The film has no actor " + std::to_string(item_id);
      return false;
    }
    edit->dress = WithPiece(*data, edit->dress, DressPiece{top->item, top->pack}, &edit->undress);
    edit->dress = WithPiece(*data, edit->dress, DressPiece{legs->item, legs->pack}, &edit->undress);
    return true;
  }
  bool CanDrive() const override { return true; }
  // The city's drives are its game's physics: for what goes on wheels.
  bool CanDriveKind(const std::string& kit) const override {
    if (gta6_live_) return CityDrivenKind(kit);
    return !city_ || MoverOf(kit) == VehicleMover::Ground;
  }
  bool CanBlowUp() const override { return gta6_live_ || !city_; }
  // "actor-city-seat": the city seats its people in the film's vehicles (core/ride.h): two seats in what
  // is a sports car or a motorcycle here, four in the rest; `seat_problem_` is what the game says of a seat.
  bool city_seats_ = false;
  std::string seat_problem_;
  bool CanSeat() const override { return city_seats_; }
  int SeatsOf(const std::string& kit) const override {
    return kit.find("/Sports/") != std::string::npos || kit.find("/Motorcycles/") != std::string::npos ? 2 : 4;
  }
  std::string SeatProblem(int) const override { return seat_problem_; }
  static std::string CityList() { return Packed(L"VEHICLES"); }
  static std::string Packed(const wchar_t* name) { return LoadTextResource(nullptr, name); }
  std::vector<VehicleKind> VehicleKinds() const override {
    if (city_) {
      static const std::vector<VehicleKind> kCity = [] {
        KnowVehicleSizes(ParseVehicleSizes(CityList()));
        return ParseVehicleList(CityList());
      }();
      return kCity;
    }
    static const char* const kPaths[] = {
        "CombatGround/Vehicle_Abrams_SP",          "CombatGround/Vehicle_Abrams_Team_SP",
        "CombatGround/Vehicle_Abrams_Enemy_SP",    "CombatGround/Vehicle_Abrams_Player_SP_M07_NoTurret",
        "CombatGround/Vehicle_Abrams_PersistentWreck_SP", "CombatGround/Vehicle_CV90_Enemy_SP",
        "CombatGround/Vehicle_Bradley_Team_SP",    "CombatGround/Vehicle_Leopard_Enemy_SP",
        "CombatGround/Vehicle_Gepard_Enemy_SP",    "CombatGround/Vehicle_AAV7A1_Team_SP",
        "CombatAir/Vehicle_AH64E_Team_SP",         "CombatAir/Vehicle_AH6M_Team_M05_Cine_SP",
        "TransportAir/Vehicle_UH60_Team_Prologue_SP", "TransportAir/Vehicle_UH60_Enemy_SP",
        "TransportAir/Vehicle_MH47_Team_SP",       "Planes/Vehicle_F16_Team_SP",
        "Planes/Vehicle_JAS39_Enemy_SP",           "TransportGround/Vehicle_Marauder_Enemy_SP_LightsOn",
        "TransportGround/Vehicle_QuadBike_Team_SP", "Exotics/Vehicle_TheBeast_MarineOne_SP",
        "TransportGround/Vehicle_Vector_Player_Exotic_CarChase_SP", "Stationary/Vehicle_BGM-71TOW_Squad_SP",
        "Stationary/Vehicle_M2MG_Enemy_SP",        "Stationary/Vehicle_GDF009_Enemy_SP",
        "Exotics/Vehicle_RHIB_SP",                 "Vehicle_Drone_SP",
    };
    // "vehicle-picker-many": five tanks more, eleven in all, more than the picker shows at once.
    static const char* const kMoreTanks[] = {
        "CombatGround/Vehicle_Cheetah_Enemy_SP", "CombatGround/Vehicle_T90_Enemy_SP", "CombatGround/Vehicle_BMP3_Enemy_SP",
        "CombatGround/Vehicle_Challenger_Team_SP", "CombatGround/Vehicle_M10Booker_Team_SP",
    };
    std::vector<const char*> paths(std::begin(kPaths), std::end(kPaths));
    if (more_tanks_) paths.insert(paths.end(), std::begin(kMoreTanks), std::end(kMoreTanks));
    std::vector<VehicleKind> out;
    uint32_t id = 0x3000;
    for (const char* path : paths) {
      VehicleKind kind;
      if (!ParseVehicleKind(std::string("Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/") + path, &kind)) continue;
      kind.id = ++id;
      kind.preview = PackedCellSized(g_vehicle_pack, kind.path, kVehiclePreviewCells);
      if (kind.preview < 0) kind.preview = PackedCellSized(g_vehicle_pack, kind.model, kVehiclePreviewCells);
      out.push_back(kind);
    }
    return out;
  }
  bool more_tanks_ = false;
  // The film's vehicles as the shot left them, and where each stands in the picture (the middle of its
  // ground, as x and y in pixels; -1 when it is not in front of the camera) and its row in the
  // outliner. With its drives (core/drive.h): each one's start, how many frames its bar lasts, its
  // speed (0: its kind's own), its points where they are and where they are in the picture; and where
  // its track (core/drive_plan.h, as this host bakes it) has it at the film's time, in the world and in
  // the picture, worked out here on their own so a test can hold the editor to them.
  std::string VehiclesJson(const ui::DirectorUi& editor) const {
    std::string out;
    if (!film_) return out;
    CameraView view;
    View(&view);
    const Rect monitor = editor.monitor();
    const auto screen = [&](const float world[3], float* x, float* y) {
      float u = 0, v = 0;
      *x = -1;
      *y = -1;
      if (monitor.w > 0 && monitor.h > 0 && PictureOf(view, monitor.w / monitor.h, world, &u, &v)) {
        *x = monitor.x + u * monitor.w;
        *y = monitor.y + v * monitor.h;
      }
    };
    const int fps = std::max(1, film_->film().fps);
    const std::shared_ptr<const DriveTracks> tracks = DriveTracksNow(*film_);
    for (const Item& item : film_->shot().items) {
      if (item.kind != ItemKind::Vehicle) continue;
      float x = -1, y = -1;
      screen(item.position, &x, &y);
      const Rect row = editor.vehicle_row(item.id);
      char text[640];
      std::snprintf(text, sizeof(text),
                    "%s{\"id\":%d,\"name\":\"%s\",\"kit\":\"%s\",\"x\":%.3f,\"y\":%.3f,\"z\":%.3f,\"heading\":%.3f,\"hidden\":%s,"
                    "\"at\":[%.1f,%.1f],\"row\":[%.1f,%.1f,%.1f,%.1f]",
                    out.empty() ? "" : ",", item.id, protocol::Escape(item.name).c_str(), protocol::Escape(item.kit).c_str(),
                    static_cast<double>(item.position[0]), static_cast<double>(item.position[1]),
                    static_cast<double>(item.position[2]), static_cast<double>(item.heading), item.hidden ? "true" : "false",
                    static_cast<double>(x), static_cast<double>(y), static_cast<double>(row.x), static_cast<double>(row.y),
                    static_cast<double>(row.w), static_cast<double>(row.h));
      out += text;
      out += ",\"icon\":" + std::to_string(static_cast<int>(ui::VehicleIcon(item.kit)));
      // Its look: [slot, item] a part.
      out += ",\"parts\":[";
      for (size_t p = 0; p < item.parts.size(); ++p) {
        out += (p ? ",[" : "[") + std::to_string(item.parts[p].slot) + "," + std::to_string(item.parts[p].item) + "]";
      }
      out += "]";
      // Its drives.
      const std::vector<DriveBlock> blocks = DriveBlocks(item, fps);
      out += ",\"drives\":[";
      for (size_t d = 0; d < item.drives.size(); ++d) {
        const Drive& drive = item.drives[d];
        const DriveBlock block = d < blocks.size() ? blocks[d] : DriveBlock{};
        std::snprintf(text, sizeof(text),
                      "%s{\"start\":%d,\"frames\":%d,\"points\":%d,\"name\":\"%s\",\"take\":%d,\"speed\":%.4f,\"curve\":%.3f,\"rolling_start\":%s,"
                      "\"rolling_end\":%s,\"metres\":%.3f,\"where\":[",
                      d ? "," : "", drive.start, block.frames, static_cast<int>(drive.points.size()),
                      protocol::Escape(drive.name).c_str(), static_cast<int>(drive.take.size()),
                      static_cast<double>(drive.speed), static_cast<double>(drive.curve), drive.rolling_start ? "true" : "false",
                      drive.rolling_end ? "true" : "false", block.metres);
        out += text;
        std::string shown;
        for (size_t p = 0; p < drive.points.size(); ++p) {
          const WalkPoint& point = drive.points[p];
          std::snprintf(text, sizeof(text), "%s[%.3f,%.3f,%.3f]", p ? "," : "", static_cast<double>(point[0]),
                        static_cast<double>(point[1]), static_cast<double>(point[2]));
          out += text;
          float px = -1, py = -1;
          screen(point.data(), &px, &py);
          std::snprintf(text, sizeof(text), "%s[%.1f,%.1f]", p ? "," : "", static_cast<double>(px), static_cast<double>(py));
          shown += text;
        }
        out += "],\"at\":[" + shown + "]}";
      }
      out += "],\"cues\":[";
      for (size_t c = 0; c < item.cues.size(); ++c) out += (c ? "," : "") + std::to_string(item.cues[c].frame);
      out += "]";
      // Where its track has it now: the floor under it, as the mark is kept.
      float floor[3] = {item.position[0], item.position[1], item.position[2]};
      float heading = item.heading;
      bool tracked = false;
      if (tracks) {
        if (const std::shared_ptr<const DriveTrack> track = TrackOf(*tracks, item.id)) {
          const VehiclePose pose = TrackAt(*track, film_->time());
          floor[0] = pose.position[0];
          floor[1] = pose.position[1] - kVehicleRest;
          floor[2] = pose.position[2];
          heading = pose.heading * 180.0f / 3.14159265f;
          tracked = true;
        }
      }
      float tx = -1, ty = -1;
      screen(floor, &tx, &ty);
      std::snprintf(text, sizeof(text), ",\"tracked\":%s,\"track\":[%.3f,%.3f,%.3f],\"track_heading\":%.3f,\"track_at\":[%.1f,%.1f]}",
                    tracked ? "true" : "false", static_cast<double>(floor[0]), static_cast<double>(floor[1]),
                    static_cast<double>(floor[2]), static_cast<double>(heading), static_cast<double>(tx), static_cast<double>(ty));
      out += text;
    }
    return out;
  }
  // What the bake of the film's drives says: which vehicles stop where (and run into what), and which
  // actors one passes through.
  std::string DriveNotesJson() const {
    std::string clashes, warnings;
    if (film_) {
      if (const std::shared_ptr<const DriveTracks> tracks = DriveTracksNow(*film_)) {
        char text[160];
        for (const DriveClash& clash : tracks->clashes) {
          std::snprintf(text, sizeof(text), "%s{\"item\":%d,\"frame\":%d,\"blocker\":%d,\"still\":%s}", clashes.empty() ? "" : ",",
                        clash.item, clash.frame, clash.blocker, clash.still ? "true" : "false");
          clashes += text;
        }
        for (const DriveWarning& warning : tracks->warnings) {
          std::snprintf(text, sizeof(text), "%s{\"item\":%d,\"frame\":%d,\"actor\":%d}", warnings.empty() ? "" : ",",
                        warning.item, warning.frame, warning.actor);
          warnings += text;
        }
      }
    }
    return "\"clashes\":[" + clashes + "],\"drive_warnings\":[" + warnings + "]";
  }
  ui::FilmVehicleNow FilmVehicle(int item_id) const override {
    ui::FilmVehicleNow out;
    if (!film_) return out;
    for (const Item& item : film_->shot().items) {
      if (item.id != item_id || item.kind != ItemKind::Vehicle) continue;
      out.looked = true;
      out.made = !item.hidden;
      out.placed = out.made;
      for (int i = 0; i < 3; ++i) out.position[i] = item.position[i];
      out.distance = FromCamera(item.position);
    }
    return out;
  }
  Document* film_ = nullptr;
  ui::StageNow StageState() const override {
    ui::StageNow out;
    out.can = true;
    out.ready = true;
    return out;
  }
  bool no_cues_ = false;
  // The actor the lab pretends is performing (the Stop button shows for him).
  bool Performing(uint64_t id) const override { return id == performing_; }
  void StageStop(uint64_t id) override {
    if (id == performing_) performing_ = 0;
  }
  uint64_t performing_ = 0;
  // The catalog: the kinds of soldier a level makes, and a booth that is the lab's own picture.
  // The kinds are the Prologue's, by the names and the kits the game lists them with.
  bool makes_ = false;
  int extras_ = 0;                // more kinds than the lab's own, "Extra 1" and on: enough of them make Select your actor a list
  int busy_kind_ = -1;   // the kind whose place of the level is busy, for a picture of one; -1 none
  int busy_other_ = 0;   // frames the host is busy with soldiers of its own (it takes one away)
  // The weapons an actor can be given, as the game lists them in the Prologue (a few of each kind).
  // "actor-city": the game is the city (GTA VI): its weapons are the list the editor carries
  // (data/weapons.txt), and nobody there has a kit with a weapon of its own.
  bool city_arms_ = false;
  bool HasKitWeapons() const override { return !city_arms_; }
  std::vector<std::string> Weapons() const override {
    if (city_arms_) {
      static const std::vector<std::string> kCity = [] {
        const std::string text = LoadTextResource(nullptr, L"WEAPONS");
        return text.empty() ? std::vector<std::string>() : ParseWeaponList(text);
      }();
      return kCity;
    }
    return {"Common/Hardware/Weapons/AssaultRifle/HK433/HK433_Ability", "Common/Hardware/weapons/AssaultRifle/G3A4/G3A4_Ability",
            "Common/Hardware/Weapons/AssaultRifle/SCARL/SCARL_Ability", "Common/Hardware/Weapons/Carbine/M4A1/M4A1_Ability",
            "Common/Hardware/weapons/Carbine/XM7/XM7_Ability",          "Common/Hardware/weapons/SMG/P90/P90_Ability",
            "Common/Hardware/Weapons/SMG/MP7A2/MP7A2_Ability",          "Common/Hardware/Weapons/MG/M250/M250_Ability",
            "Common/Hardware/Weapons/MG/M240L/M240L_Ability",           "Common/Hardware/Weapons/DMR/M39EMR/M39EMR_Ability",
            "Common/Hardware/Weapons/BoltAction/M2010ESR/M2010ESR_Ability", "Common/Hardware/weapons/shotgun/M1014/M1014_Ability",
            "Common/Hardware/Weapons/Secondary/M18/M18_Ability",         "Common/Hardware/weapons/Secondary/G22/G22_Ability",
            "Common/Hardware/Weapons/Melee/CombatKnife/Ability_Melee_CombatKnife"};
  }

  std::vector<ui::SoldierKind> SoldierKinds() const override {
    std::vector<ui::SoldierKind> kinds;
    if (!makes_) return kinds;
    if (gta6_live_) {
      ui::SoldierKind custom;
      custom.id = ui::kCustomActorKind;
      custom.name = "C Actor";
      custom.kit = ui::kCustomActorModel;
      custom.group = "Custom";
      custom.ready = CanDress();
      std::unordered_map<std::string, int> in_film;
      if (film_) {
        for (const Item& item : film_->shot().items) {
          if (item.kind != ItemKind::Actor) continue;
          if (item.custom) {
            ++custom.in_film;
          } else {
            ++in_film[item.kit];
          }
        }
      }
      kinds.push_back(std::move(custom));
      for (const Gta6Ped& ped : Gta6Peds()) {
        ui::SoldierKind one;
        one.id = ped.id;
        one.name = ped.name;
        one.kit = ped.model;
        one.group = ped.category;
        one.ready = true;
        if (const auto had = in_film.find(ped.model); had != in_film.end()) one.in_film = had->second;
        kinds.push_back(std::move(one));
      }
      return kinds;
    }
    // "actor-wardrobe": the city's (data/peds.txt), where the C Actor comes first and a few of the city's people
    // follow by their models' names, as the plugin lists them.
    if (dress_) {
      ui::SoldierKind custom;
      custom.id = ui::kCustomActorKind;
      custom.name = "C Actor";
      custom.kit = ui::kCustomActorModel;
      custom.ready = true;
      custom.group = "Custom";
      kinds.push_back(custom);
      static const struct {
        const char* name;
        const char* kit;
        const char* group;
      } people[] = {
          {"a_m_y_aa_hiphop_casual_mixed_mid_00", "a_m_y_aa_hiphop_casual_mixed_mid_00", "Ambient Male"},
          {"a_m_y_aa_hipsterarty_casual_mixed_mid_00", "a_m_y_aa_hipsterarty_casual_mixed_mid_00", "Ambient Male"},
          {"a_m_x_aa_hiphop_casual_mixed_mid_00", "a_m_x_aa_hiphop_casual_mixed_mid_00", "Ambient Male"},
          {"a_f_y_aa_hiphop_casual_mixed_mid_00", "a_f_y_aa_hiphop_casual_mixed_mid_00", "Ambient Female"},
          {"a_f_y_aa_hipsterarty_casual_mixed_mid_00", "a_f_y_aa_hipsterarty_casual_mixed_mid_00", "Ambient Female"},
          {"a_f_x_aa_hiphop_casual_mixed_mid_00", "a_f_x_aa_hiphop_casual_mixed_mid_00", "Ambient Female"},
          {"Lucia (Player Model)", "player_story000_00", "Player & Protagonists"},
          {"Jason (Player Model)", "player_story000_01", "Player & Protagonists"},
      };
      for (size_t i = 0; i < sizeof(people) / sizeof(people[0]); ++i) {
        ui::SoldierKind kind;
        kind.id = 0x5001 + i;
        kind.name = people[i].name;
        kind.kit = people[i].kit;
        kind.group = people[i].group;
        kind.ready = true;
        kinds.push_back(kind);
      }
      return kinds;
    }
    static const struct {
      const char* name;
      const char* kit;
    } rows[] = {
        {"Enemy Assault", "Game/GlacierSP/Kits/Enemies/Assault/PDAISC_Enemy_Assault_SP_Build_Random"},
        {"Enemy Assault Flashlight", "Game/GlacierSP/Kits/Enemies/Assault/PDAISC_Enemy_Assault_SP_Build_Random_Flashlight"},
        {"Enemy Assault LowVis", "Game/GlacierSP/Kits/Enemies/Assault/PDAISC_Enemy_Assault_SP_Build_Random_LowVis"},
        {"Enemy Engineer", "Game/GlacierSP/Kits/Enemies/Engineer/PDAISC_Enemy_Engineer_SP"},
        {"Enemy Recon", "Game/GlacierSP/Kits/Enemies/Recon/PDAISC_Enemy_Recon_SP"},
        {"Friendlies Assault US", "Game/GlacierSP/Kits/Friendlies/US/PDAISC_Friendlies_Assault_US"},
        {"Friendlies Engineer US", "Game/GlacierSP/Kits/Friendlies/US/PDAISC_Friendlies_Engineer_US"},
        {"Friendlies Recon US", "Game/GlacierSP/Kits/Friendlies/US/PDAISC_Friendlies_Recon_US"},
        {"Squad Assault", "Test/TestData/SP/Kits/PDAISC_Squad_Assault_Testrange"},
        {"Squad Assault M01", "Game/GlacierSP/Kits/Mission01/Gameplay/PDAISC_Squad_Assault_M01"},
        {"Squad Assault M01 HeliCrash", "Game/GlacierSP/Kits/Mission01/Gameplay/PDAISC_Squad_Assault_M01_HeliCrash"},
        {"Squad Assault M09", "Game/GlacierSP/Kits/Mission09/PDAISC_Squad_Assault_M09"},
        {"Squad Engineer", "Test/TestData/SP/Kits/PDAISC_Squad_Engineer_Testrange"},
        {"Squad Recon", "Test/TestData/SP/Kits/PDAISC_Squad_Recon_Testrange"},
        {"Squad Recon M01", "Game/GlacierSP/Kits/Mission01/Gameplay/PDAISC_Squad_Recon_M01"},
        {"Squad Recon M01 HeliCrash", "Game/GlacierSP/Kits/Mission01/Gameplay/PDAISC_Squad_Recon_M01_HeliCrash"},
        {"Squad Support", "Test/TestData/SP/Kits/PDAISC_Squad_Support_Testrange"},
        {"Squad Support M01", "Game/GlacierSP/Kits/Mission01/Gameplay/PDAISC_Squad_Support_M01"},
        {"Squad Support M01 HeliCrash", "Game/GlacierSP/Kits/Mission01/Gameplay/PDAISC_Squad_Support_M01_HeliCrash"},
        {"Tertiary Berkeley", "Game/GlacierSP/Kits/Tertiary/PDAISC_Tertiary_Berkeley"},
        {"Tertiary Jackson SniperLeader", "Game/GlacierSP/Kits/Tertiary/PDAISC_Tertiary_Jackson_SniperLeader"},
        {"Tertiary NATO Pilot", "Game/GlacierSP/Kits/Tertiary/PDAISC_Tertiary_NATO_Pilot"},
    };
    for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i) {
      ui::SoldierKind kind;
      kind.id = 0x3001 + i;
      kind.name = rows[i].name;
      kind.kit = rows[i].kit;
      kind.ready = static_cast<int>(i) != busy_kind_;
      kind.portrait = PackedCell(g_pack, kind.kit);
      // Of his kind in the film: its actors that keep this kit.
      if (film_) {
        for (const Item& item : film_->shot().items) kind.in_film += item.kind == ItemKind::Actor && item.kit == kind.kit ? 1 : 0;
      }
      kinds.push_back(kind);
    }
    for (int i = 0; i < extras_; ++i) {
      ui::SoldierKind kind;
      kind.id = 0x4001 + static_cast<uint64_t>(i);
      kind.name = "Extra " + std::to_string(i + 1);
      kind.kit = "Lab/Extras/Extra_" + std::to_string(i + 1);
      // Every twentieth is one of the city's soldiers, whom Select your actor stars until told otherwise.
      kind.group = (i + 1) % 20 == 0 ? "Military & Coast Guard" : "Extras";
      kind.ready = true;
      kinds.push_back(kind);
    }
    return kinds;
  }
  // A new soldier takes a few frames to be there, as the game takes a second or two. One of his
  // kind made before that no actor has is given again, as the game's stage gives its spares.
  static constexpr int kArrival = 4;
  ui::NewSoldierNow NewSoldierState() const override {
    ui::NewSoldierNow now;
    now.can = makes_;
    now.busy = arriving_ > 0 || busy_other_ > 0;
    now.serial = made_serial_;
    now.soldier = last_made_;
    for (const ui::ActorInfo& soldier : soldiers_) {
      if (soldier.id == last_made_) now.name = soldier.name;
    }
    return now;
  }
  bool MakeSoldier(uint64_t kind, const float place[3], float heading, bool, std::string* error) override {
    if (!makes_) {
      *error = "No soldiers can be made here";
      return false;
    }
    if (arriving_ > 0 || busy_other_ > 0) {
      *error = "A soldier is being made or taken away: try again in a moment";
      return false;
    }
    coming_ = ui::ActorInfo();
    coming_.made = true;
    for (int i = 0; i < 3; ++i) coming_.position[i] = place[i];
    coming_.heading = heading;
    coming_kind_ = kind;
    arriving_ = kArrival;
    return true;
  }
  // "world-places": the stand-in has the places the plugin carries (data/places.txt), and a trip to one ends at
  // once; `travelled_` is the last one gone to.
  bool places_can_ = false;
  std::string travelled_;
  uint64_t trips_ = 0;
  std::vector<Place> Places() const override {
    if (!places_can_) return {};
    const std::string text = LoadTextResource(nullptr, L"PLACES");
    return text.empty() ? std::vector<Place>() : ParsePlaces(text);
  }
  bool GoToPlace(const Place& place, std::string* error) override {
    if (!places_can_) {
      *error = "There are no places to go to here";
      return false;
    }
    travelled_ = place.name;
    ++trips_;
    return true;
  }
  ui::TravelNow TravelState() const override {
    ui::TravelNow now;
    now.can = places_can_;
    now.to = travelled_;
    now.ended = trips_;
    now.ok = true;
    if (!travelled_.empty()) now.said = "At " + travelled_ + ".";
    return now;
  }
  int stars_kept_ = 0;           // the stand-in's character had these when the editor opened
  int StarsKept() const override { return stars_kept_; }
  void ForgetStars() override { stars_kept_ = 0; }
  bool mission_can_ = false;     // the stand-in's game has a mission that can be held
  ui::MissionNow MissionState() const override {
    ui::MissionNow now;
    now.can = mission_can_;
    now.wish = now.held = settings_.hold_mission;
    return now;
  }
  // "world-notice": the stand-in's game shows a full-screen notice now and then; one is up. Answering
  // takes it away (the stand-in's "keys" take at once): by itself when the person wants that, and when
  // the chip's button asks.
  bool notices_can_ = false;
  mutable bool notice_up_ = false;
  mutable uint64_t notices_answered_ = 0;
  int notice_asks_ = 0;          // times the editor asked for the notice to be answered
  ui::NoticeNow NoticeState() const override {
    ui::NoticeNow now;
    now.can = notices_can_;
    now.wish = settings_.answer_notices;
    if (notice_up_ && now.wish) {
      notice_up_ = false;
      ++notices_answered_;
    }
    now.up = notice_up_;
    now.answered = notices_answered_;
    return now;
  }
  void AnswerNotice() override {
    ++notice_asks_;
    if (notice_up_) ++notices_answered_;
    notice_up_ = false;
  }
  int outfits_ = 0;              // the stand-in's people each have this many outfits to choose from
  int own_outfit_ = 0;           // the one the person's own character wears; 0 as the game dressed it
  ui::OutfitNow Outfit(int item) const override {
    ui::OutfitNow now;
    now.count = outfits_;
    if (item == 0) {
      now.worn = own_outfit_;
    } else if (film_) {
      for (const Item& one : film_->shot().items) {
        if (one.id == item) now.worn = std::min(one.outfit, outfits_);
      }
    }
    return now;
  }
  void SetOwnOutfit(int outfit) override { own_outfit_ = outfit; }
  // Once a frame: the soldier asked for is a frame nearer, and there on the last.
  void Tick() {
    for (size_t i = 0; i < waiting_.size(); ++i) {
      if (--waiting_[i].first > 0) continue;
      const std::function<void()> work = std::move(waiting_[i].second);
      waiting_.erase(waiting_.begin() + static_cast<ptrdiff_t>(i--));
      work();
    }
    if (busy_other_ > 0) --busy_other_;
    KeepCast();
    if (arriving_ == 0 || --arriving_ > 0) return;
    ++made_serial_;
    for (ui::ActorInfo& soldier : soldiers_) {
      const auto kind = made_kinds_.find(soldier.id);
      if (kind == made_kinds_.end() || kind->second != coming_kind_ || Leased(soldier.id)) continue;
      for (int i = 0; i < 3; ++i) soldier.position[i] = coming_.position[i];
      soldier.heading = coming_.heading;
      last_made_ = soldier.id;
      GiveCast();
      return;
    }
    coming_.id = 0x4001 + made_kinds_.size();
    coming_.name = "Soldier " + std::to_string(soldiers_.size() + 1);
    if (gta6_live_) {
      if (coming_kind_ == ui::kCustomActorKind) {
        coming_.name = "C Actor";
      } else {
        coming_.name = "Actor " + std::to_string(soldiers_.size() + 1);
        for (const Gta6Ped& ped : Gta6Peds()) {
          if (ped.id == coming_kind_) {
            coming_.name = ped.name;
            break;
          }
        }
      }
    }
    made_kinds_[coming_.id] = coming_kind_;
    soldiers_.push_back(coming_);
    last_made_ = coming_.id;
    GiveCast();
  }
  // The plugin's cast keeper (director.cpp EnsureCast, core/cast.h), a soldier at a time: an actor of a
  // kind with a mark and no soldier gets one made on his mark; one whose made soldier is of another
  // kind (an undo of a recast) lets him go first.
  void KeepCast() {
    if (!film_ || !makes_ || arriving_ > 0 || busy_other_ > 0) return;
    const std::vector<ui::SoldierKind> kinds = SoldierKinds();
    const auto kind_of_kit = [&](const std::string& kit) {
      for (const ui::SoldierKind& kind : kinds) {
        if (kind.kit == kit) return kind.id;
      }
      return uint64_t{0};
    };
    for (const Item& item : film_->shot().items) {
      if (item.kind != ItemKind::Actor || item.kit.empty() || !item.marked) continue;
      const auto lease = leases_.find(item.id);
      if (lease != leases_.end()) {
        const auto made = made_kinds_.find(lease->second);
        std::string made_kit;
        for (const ui::SoldierKind& kind : kinds) {
          if (made != made_kinds_.end() && kind.id == made->second) made_kit = kind.kit;
        }
        if (!gta6d::LetGoOfSoldier(item.kit, made != made_kinds_.end(), made_kit)) continue;
        leases_.erase(lease);
      }
      const uint64_t kind = kind_of_kit(item.kit);
      if (kind == 0) continue;
      const float radians = item.faced ? item.heading * 3.14159265f / 180.0f : 0.0f;
      std::string error;
      if (MakeSoldier(kind, item.position, radians, true, &error)) casting_ = item.id;
      return;
    }
  }
  // The soldier the keeper asked for is there: he is the actor's, on his mark.
  void GiveCast() {
    if (casting_ == 0) return;
    if (Exists(casting_)) leases_[casting_] = last_made_;
    casting_ = 0;
    MarksChanged();
  }
  int casting_ = 0;   // the actor the keeper's soldier on his way is for; 0 none
  size_t made() const { return made_kinds_.size(); }
  // The film's actors as JSON, each with its soldier's name: for the line the lab prints.
  std::string ActorsJson() const {
    std::string out;
    if (!film_) return out;
    for (const Item& item : film_->shot().items) {
      if (item.kind != ItemKind::Actor) continue;
      std::string soldier;
      const auto lease = leases_.find(item.id);
      for (const ui::ActorInfo& one : soldiers_) {
        if (lease != leases_.end() && one.id == lease->second) soldier = one.name;
      }
      char row[768];
      std::snprintf(row, sizeof(row),
                    "%s{\"id\":%d,\"name\":\"%s\",\"kit\":\"%s\",\"weapon\":\"%s\",\"soldier\":\"%s\",\"marked\":%s,\"x\":%.3f,\"y\":%.3f,\"z\":%.3f,"
                    "\"faced\":%s,\"heading\":%.1f,\"hidden\":%s,\"rides\":%d,\"seat\":%d,\"rides_from\":%d,\"outfit\":%d,",
                    out.empty() ? "" : ",", item.id, item.name.c_str(), item.kit.c_str(), item.weapon.c_str(), soldier.c_str(), item.marked ? "true" : "false",
                    static_cast<double>(item.position[0]), static_cast<double>(item.position[1]),
                    static_cast<double>(item.position[2]), item.faced ? "true" : "false", static_cast<double>(item.heading),
                    item.hidden ? "true" : "false", item.rides, item.seat, item.rides_from, item.outfit);
      out += row;
      // A C Actor's list (core/dress.h): the pieces put on, each "ITEM:PACK" in hex, and the items of its own look
      // taken off.
      out += std::string("\"custom\":") + (item.custom ? "true" : "false") + ",\"dress\":[";
      for (size_t d = 0; d < item.dress.size(); ++d) {
        char piece[32];
        std::snprintf(piece, sizeof(piece), "%s\"%08X:%08X\"", d ? "," : "", static_cast<unsigned>(item.dress[d].item),
                      static_cast<unsigned>(item.dress[d].pack));
        out += piece;
      }
      out += "],\"undress\":[";
      for (size_t u = 0; u < item.undress.size(); ++u) {
        char taken[16];
        std::snprintf(taken, sizeof(taken), "%s\"%08X\"", u ? "," : "", static_cast<unsigned>(item.undress[u]));
        out += taken;
      }
      // How he is posed: each joint with its keys, a frame and the three numbers of its turn.
      out += "],\"pose\":{";
      for (size_t p = 0; p < item.pose.size(); ++p) {
        out += std::string(p ? "," : "") + "\"" + item.pose[p].joint + "\":[";
        for (size_t k = 0; k < item.pose[p].keys.size(); ++k) {
          const PoseKey& key = item.pose[p].keys[k];
          char told[128];
          std::snprintf(told, sizeof(told), "%s[%d,%.2f,%.2f,%.2f]", k ? "," : "", key.frame, static_cast<double>(key.turn[0]),
                        static_cast<double>(key.turn[1]), static_cast<double>(key.turn[2]));
          out += told;
        }
        out += "]";
      }
      out += "},\"perch\":" + std::to_string(item.perch) + ",\"under\":\"" + protocol::Escape(item.under) + "\",\"clips\":[";
      // His performances on the timeline: what each plays, from which frame, for how many.
      for (size_t c = 0; c < item.clips.size(); ++c) {
        const Clip& clip = item.clips[c];
        char timing[128];
        std::snprintf(timing, sizeof(timing), ",\"speed\":%g,\"reverse\":%s,\"in\":%d,\"hold\":%s,\"to_end\":%s,\"over\":%s",
                      static_cast<double>(clip.speed), clip.reverse ? "true" : "false", clip.in, clip.hold ? "true" : "false",
                      clip.to_end ? "true" : "false", clip.upper_body ? "true" : "false");
        out += std::string(c ? "," : "") + "{\"label\":\"" + protocol::Escape(clip.label) + "\",\"start\":" +
               std::to_string(clip.start) + ",\"length\":" + std::to_string(clip.length) + timing + "}";
      }
      // His walks: where each starts, its gait, how many points and how many frames it lasts.
      out += "],\"walks\":[";
      const std::vector<WalkBlock> blocks = WalkBlocksOf(item, std::max(1, film_->film().fps), MeasuredGaits());
      for (size_t w = 0; w < item.walks.size() && w < blocks.size(); ++w) {
        char walk[160];
        std::snprintf(walk, sizeof(walk), "%s{\"start\":%d,\"gait\":\"%s\",\"points\":%d,\"frames\":%d,\"take\":\"%s\",\"gait_keys\":[",
                      w ? "," : "", item.walks[w].start, GaitName(item.walks[w].gait),
                      static_cast<int>(item.walks[w].points.size()), blocks[w].frames,
                      protocol::Escape(item.walks[w].name).c_str());
        out += walk;
        for (size_t k = 0; k < item.walks[w].gait_keys.size(); ++k) {
          char key[64];
          std::snprintf(key, sizeof(key), "%s{\"at\":%d,\"gait\":\"%s\"}", k ? "," : "", item.walks[w].gait_keys[k].at,
                        GaitName(item.walks[w].gait_keys[k].gait));
          out += key;
        }
        out += "]}";
      }
      out += "]}";
    }
    return out;
  }
  // A video being written, as the "video" state pretends.
  ui::VideoNow video_;
  ui::VideoNow VideoState() const override { return video_; }
  // A scene's preview, from the films on this machine: the "queue" state's by their names.
  ScenePreviews previews_;
  ID3D11ShaderResourceView* preview_view_ = nullptr;
  uint64_t preview_tag_ = 0;
  ui::PreviewNow Preview(const std::string& film, double since) override {
    ui::PreviewNow now;
    std::shared_ptr<const ScenePreview> preview;
    uint64_t id = 0;
    const std::filesystem::path path = std::filesystem::u8path(film);
    const auto state = previews_.Find(path.is_absolute() ? film : ui::FilmsFolder() + "\\" + path.filename().u8string(), &preview, &id);
    now.state = state == ScenePreviews::State::Ready ? ui::PreviewNow::State::Ready
                : state == ScenePreviews::State::Reading ? ui::PreviewNow::State::Reading
                                                             : ui::PreviewNow::State::None;
    if (!preview) return now;
    const int frame = PreviewFrameAt(*preview, since);
    if (const uint64_t tag = id * 4096 + static_cast<uint64_t>(frame) + 1; tag != preview_tag_) {
      D3D11_TEXTURE2D_DESC desc{};
      desc.Width = preview->width;
      desc.Height = preview->height;
      desc.MipLevels = desc.ArraySize = 1;
      desc.Format = DXGI_FORMAT_BC1_UNORM;
      desc.SampleDesc.Count = 1;
      desc.Usage = D3D11_USAGE_IMMUTABLE;
      desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      D3D11_SUBRESOURCE_DATA blocks{};
      blocks.pSysMem = preview->frames[static_cast<size_t>(frame)]->data();
      blocks.SysMemPitch = preview->width * 2;
      ID3D11Texture2D* texture = nullptr;
      if (SUCCEEDED(g_gpu.device->CreateTexture2D(&desc, &blocks, &texture))) {
        if (preview_view_) preview_view_->Release();
        preview_view_ = nullptr;
        g_gpu.device->CreateShaderResourceView(texture, nullptr, &preview_view_);
        texture->Release();
        preview_tag_ = tag;
      }
    }
    now.texture = preview_view_;
    now.aspect = static_cast<float>(preview->width) / static_cast<float>(preview->height);
    now.seconds = preview->seconds;
    return now;
  }
  // The saved scenes. Off screen the lab waits for what the game's thread would do meanwhile, so that every run is the same.
  bool offscreen_ = false;
  int files_late_ = 0;                                               // frames until work on the files is done
  std::string bin_;                                                  // where deleted scenes go; empty: the recycle bin
  std::vector<std::pair<int, std::function<void()>>> waiting_;
  ID3D11ShaderResourceView* stills_view_ = nullptr;
  uint64_t stills_id_ = 0;
  ui::SmallPicture FilmPicture(const std::string& film) override {
    int place = 0;
    ScenePreviews::State state = previews_.Still(film, &place);
    for (int i = 0; offscreen_ && state == ScenePreviews::State::Reading && i < 2000; ++i) {
      Sleep(1);
      state = previews_.Still(film, &place);
    }
    uint64_t id = 0;
    const Bc1Frame sheet = previews_.StillSheet(&id);
    if (state != ScenePreviews::State::Ready || !sheet) return {};
    if (id != stills_id_) {
      D3D11_TEXTURE2D_DESC desc{};
      desc.Width = kStillSheetWidth;
      desc.Height = kStillSheetHeight;
      desc.MipLevels = desc.ArraySize = 1;
      desc.Format = DXGI_FORMAT_BC1_UNORM;
      desc.SampleDesc.Count = 1;
      desc.Usage = D3D11_USAGE_DEFAULT;
      desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      if (!stills_view_) {
        ID3D11Texture2D* texture = nullptr;
        if (FAILED(g_gpu.device->CreateTexture2D(&desc, nullptr, &texture))) return {};
        g_gpu.device->CreateShaderResourceView(texture, nullptr, &stills_view_);
        texture->Release();
        if (!stills_view_) return {};
      }
      ID3D11Resource* texture = nullptr;
      stills_view_->GetResource(&texture);
      g_gpu.context->UpdateSubresource(texture, 0, nullptr, sheet->data(), kStillSheetWidth * 2, 0);
      texture->Release();
      stills_id_ = id;
    }
    ui::SmallPicture picture;
    picture.texture = stills_view_;
    float from[2], to[2];
    StillUv(place, from, to);
    picture.uv0 = ImVec2(from[0], from[1]);
    picture.uv1 = ImVec2(to[0], to[1]);
    return picture;
  }
  bool InBackground(std::function<void()> work) override {
    if (!offscreen_) return previews_.Work(std::move(work));
    if (files_late_) waiting_.emplace_back(files_late_, std::move(work));
    else work();
    return true;
  }
  void FilmsMoved(const std::vector<FilmChange>& changes) override {
    for (const FilmChange& change : changes) {
      previews_.Forget(change.from);
      if (!change.to.empty()) previews_.Forget(change.to);
    }
  }
  ToBin RecycleBin() const override {
    if (bin_.empty()) return &ui::ToRecycleBin;
    return [bin = bin_](const std::vector<std::string>& paths, std::string* error) {
      std::error_code failed;
      std::filesystem::create_directory(std::filesystem::u8path(bin), failed);
      for (const std::string& path : paths) {
        const std::filesystem::path from = std::filesystem::u8path(path);
        std::filesystem::rename(from, std::filesystem::u8path(bin) / from.filename(), failed);
        if (failed) *error = "it could not be moved";
        if (failed) return false;
      }
      return true;
    };
  }
  // Nobody chooses a file in a script: GTA6D_PICK says which it is.
  std::future<std::string> AskScenesFile(const std::string& name) override {
    if (!offscreen_) return ui::Host::AskScenesFile(name);
    wchar_t chosen[MAX_PATH] = L"";
    const DWORD length = GetEnvironmentVariableW(L"GTA6D_PICK", chosen, MAX_PATH);
    std::promise<std::string> answer;
    answer.set_value(length < MAX_PATH ? NarrowText(chosen) : std::string());
    return answer.get_future();
  }
  // The render queue, whose scenes are never made here: "queue-running" pretends one is.
  ui::QueueNow queue_;
  std::shared_ptr<const ui::QueueNow> Queue() const override { return std::make_shared<ui::QueueNow>(queue_); }
  bool QueueOpenFilm(const ExportSettings& settings, std::string* said) override {
    RenderJob job;
    job.name = "Scene " + std::to_string(queue_.queue.jobs().size() + 1);
    job.source = job.name;
    job.settings = settings;
    queue_.queue.Add(job);
    *said = job.name + " is in the render queue.";
    return true;
  }
  bool QueueFilms(const std::vector<std::string>& paths, const ExportSettings& settings, std::string* said) override {
    for (const std::string& path : paths) {
      RenderJob job;
      job.name = std::filesystem::u8path(path).stem().u8string();
      job.source = path;
      job.settings = settings;
      queue_.queue.Add(job);
    }
    *said = std::to_string(paths.size()) + " films added to the render queue.";
    return true;
  }
  bool QueueDo(ui::QueueAct act, int id, std::string*) override {
    switch (act) {
      case ui::QueueAct::Remove: return queue_.queue.Remove(id);
      case ui::QueueAct::Up: return queue_.queue.Move(id, -1);
      case ui::QueueAct::Down: return queue_.queue.Move(id, 1);
      case ui::QueueAct::Again: return queue_.queue.Again(id);
      case ui::QueueAct::ClearDone: return queue_.queue.ClearDone() > 0;
      case ui::QueueAct::Run:
        queue_.running = queue_.queue.Next() != 0;
        queue_.id = queue_.queue.Next();
        queue_.number = 1;
        queue_.of = queue_.queue.Count(RenderState::Waiting);
        queue_.step = "Waiting for 3 people to be dressed";
        return queue_.running;
      case ui::QueueAct::Stop:
        queue_.running = false;
        queue_.note = "The render queue stopped: 0 videos made, " + std::to_string(queue_.queue.Count(RenderState::Waiting)) + " still waiting.";
        ++queue_.runs;
        return true;
    }
    return false;
  }
  bool QueueOneVideo(bool on, const std::string& name) override {
    queue_.queue.SetOneVideo(on, name);
    return true;
  }
  bool QueueCrossfade(int id, double seconds) override { return queue_.queue.SetCrossfade(id, seconds); }
  ui::StillNow still_;
  ui::StillNow StillState() const override { return still_; }
  // The last still's and the last video's settings, and whom their layers cut out.
  std::string still_asked_ = "null", video_asked_ = "null";
  static std::string Asked(json::Value asked, const LayerChoice& layers) {
    json::Value who = json::Value::Array();
    for (const int one : layers.who) who.Push(json::Value::Number(one));
    asked.Set("who", who);
    std::string text = json::Write(asked);
    text.erase(std::remove(text.begin(), text.end(), '\n'), text.end());   // what the lab prints is one line
    return text;
  }
  void ExportStill(const std::string&, const StillSettings& settings) override { still_asked_ = Asked(StillSettingsValue(settings), settings.layers); }
  void ExportVideo(const std::string&, const ExportSettings& settings) override { video_asked_ = Asked(ExportSettingsValue(settings), settings.layers); }
  void CancelStill() override {
    still_.busy = false;
    still_.note = "Stopped: no still was saved.";
    ++still_.serial;
  }
  // The lab's rigs: every soldier is of the one body.
  static constexpr uint64_t kSoldierRig = 0x7100, kArmsRig = 0x7200, kPropRig = 0x7300, kWholeBody = 0x8100, kUpperBody = 0x8200;
  ActorRig RigOf(uint64_t) const override { return ActorRig{{kSoldierRig}, {kWholeBody}}; }
  int ClipTravels(const std::string& path) const override {
    if (gta6_live_) return 0;
    for (const char* word : {"_Walk_", "_Run_", "_Sprint_", "_Vault_", "_Climb_", "_Crawl_"}) {
      if (path.find(word) != std::string::npos) return 1;
    }
    return 0;
  }
  void StagePlayClip(uint64_t id, const std::string& path) override {
    played_clip_ = path;
    played_by_[id] = path;
  }
  std::string played_clip_;
  std::map<uint64_t, std::string> played_by_;   // the clip each soldier was last told to play
  // "actor-duo": two actors together (ui/duo_ui.cpp). The pairs are the list the editor carries
  // (data/duos.txt), their scenes' paths made up; an act is kept as it was asked.
  bool duo_ = false;
  std::string act_;
  int act_first_ = 0, act_second_ = 0;
  std::vector<Duo> Duos() const override {
    if (!duo_) return {};
    if (gta6_live_) return Gta6Duos();
    static const std::vector<Duo> kDuos = [] {
      const std::string text = LoadTextResource(nullptr, L"DUOS");
      std::vector<Duo> duos = text.empty() ? std::vector<Duo>() : ParseDuos(text);
      for (Duo& duo : duos) {
        duo.left_path = "Scenes/Two/" + duo.group + "/" + duo.name + "/left";
        duo.right_path = "Scenes/Two/" + duo.group + "/" + duo.name + "/right";
      }
      return duos;
    }();
    return kDuos;
  }
  bool CanDuoAct() const override { return duo_; }
  void StageDuoAct(int first, int second, const std::string& id) override {
    act_ = id;
    act_first_ = first;
    act_second_ = second;
  }
  std::string DuoActOf(int item, int* partner, bool* leads) const override {
    if (act_.empty() || (item != act_first_ && item != act_second_)) return {};
    if (partner) *partner = item == act_first_ ? act_second_ : act_first_;
    if (leads) *leads = item == act_first_;
    return act_;
  }
  void StageDuoStop(int item) override {
    if (item == act_first_ || item == act_second_) act_.clear();
  }
  std::string DuoJson() const {
    std::string played;
    for (const auto& [id, path] : played_by_) {
      played += (played.empty() ? "" : ",") + ("\"" + std::to_string(id) + "\":\"" + protocol::Escape(path) + "\"");
    }
    return "{\"act\":\"" + act_ + "\",\"first\":" + std::to_string(act_.empty() ? 0 : act_first_) + ",\"second\":" +
           std::to_string(act_.empty() ? 0 : act_second_) + ",\"played\":{" + played + "}}";
  }
  ui::AnimListing Animations(const std::string& filter, size_t most) const override {
    if (gta6_live_) {
      static constexpr uint64_t kWeaponMoveIds = 0x100000000ull;
      static constexpr uint64_t kWeaponSceneIds = 0x200000000ull;
      static constexpr uint64_t kPerformanceIds = 0x300000000ull;
      ui::AnimListing listing;
      const std::vector<Scene>& all = Gta6Scenes();
      listing.can_read = listing.read = !all.empty();
      listing.scenes = true;
      listing.generation = 1;
      for (const Scene& scene : all) {
        if (scene.group == "Animals") continue;
        ++listing.total;
        if (!ClipMatches(scene.path, filter)) continue;
        ++listing.matching;
        if (listing.shown.size() >= most) continue;
        ui::AnimInfo info;
        info.id = scene.group == "Weapon" ? kWeaponSceneIds | scene.hash : scene.hash;
        info.name = scene.path;
        listing.shown.push_back(std::move(info));
      }
      for (const WeaponMoveInfo& move : WeaponMoves()) {
        const std::string path = WeaponMovePath(move.move);
        ++listing.total;
        if (!ClipMatches(path, filter)) continue;
        ++listing.matching;
        if (listing.shown.size() >= most) continue;
        ui::AnimInfo info;
        info.id = kWeaponMoveIds + static_cast<uint64_t>(move.move);
        info.name = path;
        info.sixtieths = static_cast<int>(std::lround(move.seconds * 60.0f));
        listing.shown.push_back(std::move(info));
      }
      const std::vector<GamePerformance>& own = Gta6Performances();
      listing.read = listing.can_read = listing.read || !own.empty();
      for (size_t i = 0; i < own.size(); ++i) {
        ++listing.total;
        if (!ClipMatches(own[i].path, filter)) continue;
        ++listing.matching;
        if (listing.shown.size() >= most) continue;
        ui::AnimInfo info;
        info.id = kPerformanceIds + i;
        info.name = own[i].path;
        info.sixtieths = std::max(1, static_cast<int>(std::lround(own[i].seconds * 60.0f)));
        listing.shown.push_back(std::move(info));
      }
      std::sort(listing.shown.begin(), listing.shown.end(),
                [](const ui::AnimInfo& a, const ui::AnimInfo& b) { return ClipNameLess(a.name, b.name); });
      return listing;
    }
    ui::AnimListing out;
    out.can_read = true;
    out.read = true;
    out.scenes = no_cues_;
    out.total = clips_.size();
    for (const ui::AnimInfo& clip : clips_) {
      if (!ClipMatches(clip.name, filter)) continue;
      ++out.matching;
      if (out.shown.size() < most) out.shown.push_back(clip);
    }
    return out;
  }
  bool View(CameraView* view) const override {
    *view = view_;
    view->fov = values_[Index(ui::Knob::CameraFov)];
    return true;
  }
  // The controller of the free camera, and where the editor put the camera back to last.
  ui::PadNow pad_ = {true, false, false, {}};
  ui::PadNow Pad() const override { return pad_; }
  std::string jumped_;
  bool JumpCamera(const CameraView& view, const float[3]) override {
    char text[96];
    std::snprintf(text, sizeof(text), "%.3f,%.3f,%.3f", view.position[0], view.position[1], view.position[2]);
    jumped_ = text;
    return false;
  }
  // "actor-fits": what the game's lines found around an actor (core/surroundings.h), the same wherever he stands.
  std::vector<Surround> around_;
  bool SurroundingsAt(int, const float[3], std::vector<Surround>* out) override {
    if (around_.empty()) return false;
    *out = around_;
    return true;
  }
  // "actor-sit": Actor 1 sits on a crate, too far back on it: his shins go down through it. The fit is the plugin's own
  // (core/seat_fit.h), with the crate and the ground for the game's lines, and there at once.
  bool sits_ = false;
  float crate_[3] = {};          // the middle of its foot
  static constexpr float kCrate[3] = {0.6f, 0.6f, 0.45f};   // half its width, its height, half its depth
  RayHit CrateLine(const float from[3], const float to[3]) const {
    RayHit best;
    float nearest = 2;
    const float boxes[2][6] = {{crate_[0] - kCrate[0], crate_[1], crate_[2] - kCrate[2], crate_[0] + kCrate[0], crate_[1] + kCrate[1], crate_[2] + kCrate[2]},
                               {crate_[0] - 50, crate_[1] - 1, crate_[2] - 50, crate_[0] + 50, crate_[1], crate_[2] + 50}};
    for (int b = 0; b < 2; ++b) {
      float enter = 0, leave = 1;
      int axis = -1;
      for (int k = 0; k < 3; ++k) {
        const float way = to[k] - from[k], low = boxes[b][k] - from[k], high = boxes[b][k + 3] - from[k];
        if (std::fabs(way) < 1e-6f) {
          if (low > 0 || high < 0) leave = -1;
          continue;
        }
        if (std::min(low / way, high / way) > enter) enter = std::min(low / way, high / way), axis = k;
        leave = std::min(leave, std::max(low / way, high / way));
      }
      if (axis < 0 || enter > leave || enter >= nearest) continue;
      nearest = enter;
      best = {};
      best.hit = true;
      best.entity = b == 0 ? 1 : 0;
      for (int k = 0; k < 3; ++k) best.point[k] = from[k] + (to[k] - from[k]) * enter;
      best.normal[axis] = to[axis] > from[axis] ? -1.0f : 1.0f;
    }
    return best;
  }
  const Item* Sitter(int item_id) const {
    for (const Item& one : film_->shot().items) {
      if (sits_ && one.id == item_id && one.kind == ItemKind::Actor) return &one;
    }
    return nullptr;
  }
  bool CanFitActor(int item_id, std::string*) const override { return Sitter(item_id) != nullptr; }
  void FitActor(int item_id, const std::string& limb, uint64_t step) override {
    const Item* item = Sitter(item_id);
    PosedBody body;
    if (!item || !Joints(item_id, &body)) return;
    const RayFn ray = [this](const float from[3], const float to[3]) { return CrateLine(from, to); };
    BodyFit fit;
    if (limb.empty()) {
      fit = FitToSeat(body, item->pose, film_->scene_time(), true, ray);
    } else {
      for (const LimbIn& one : LimbsThrough(body, ray)) {
        if (limb == one.name) fit = BringOut(body, item->pose, film_->scene_time(), one, true, ray);
      }
    }
    if (fit.kind == FitKind::None) return;
    // A scene with the legs up bends none: it is only laid on the top.
    if (!item->clips.empty() && item->clips.back().label.find("Feetup") != std::string::npos) fit.joints.clear();
    Item* edit = step ? film_->EditInStep(step, item_id) : film_->EditItem(item_id, item->name + ": fitted to what is there");
    if (edit) {
      unfitted_ = edit->pose;
      PutFit(fit, film_->playhead(), film_->shot().length, edit->position, edit->heading, edit);
      fitted_ = edit->pose;
    }
    film_->EndGesture();
  }
  std::vector<PoseTrack> unfitted_, fitted_;   // the pose before the last fit, and after it
  bool PoseBeforeFit(int item_id, std::vector<PoseTrack>* pose) const override {
    const Item* item = Sitter(item_id);
    if (!item || fitted_.empty() || !(item->pose == fitted_)) return false;
    *pose = unfitted_;
    return true;
  }
  ui::LimbNotice LimbsIn(int item_id) override {
    ui::LimbNotice notice;
    PosedBody body;
    if (!Sitter(item_id) || !Joints(item_id, &body)) return notice;
    const std::vector<LimbIn> limbs = LimbsThrough(body, [this](const float from[3], const float to[3]) { return CrateLine(from, to); });
    if (limbs.empty()) return notice;
    notice.text = LimbsSaid(limbs, "the crate");
    notice.button = "Fit to the seat";
    return notice;
  }
  // "actor-fits-car": the spots of every vehicle of the film, their hood's here.
  bool perches_ = false;
  float hood_[3] = {};
  bool CanPerch() const override { return perches_; }
  std::vector<ui::PerchSpotNow> PerchSpots(int) const override {
    std::vector<ui::PerchSpotNow> spots;
    if (!perches_) return spots;
    for (const char* key : {"hood", "hood-lean", "side-left"}) {
      const PerchKind* kind = FindPerch(key);
      ui::PerchSpotNow spot{kind->key, kind->name, kind->chip};
      std::copy(hood_, hood_ + 3, spot.position);
      if (std::string_view(key) == "side-left") spot.position[0] += 1.8f;
      spots.push_back(spot);
    }
    return spots;
  }
  // The game's scenes among the clips, as GTA VI lists them (Scenes/<group>/<name>).
  void AddScenes(const std::vector<std::string>& paths) {
    for (const std::string& path : paths) {
      ui::AnimInfo scene;
      scene.id = 0x3000 + clips_.size();
      scene.name = path;
      scene.rig = kSoldierRig;
      scene.dofs = kWholeBody;
      clips_.push_back(scene);
    }
    std::sort(clips_.begin(), clips_.end(), [](const ui::AnimInfo& a, const ui::AnimInfo& b) { return a.name < b.name; });
  }
  bool CanFly() const override { return true; }
  // "actor-pose": people can be posed by hand (core/pose_track.h). The stand-in's joints: a man standing on his mark
  // with his arms a little out, each joint turned from there as the film has it.
  bool poses_ = false;
  bool Poses() const override { return poses_; }
  bool Joints(int item_id, PosedBody* body) const override {
    const Item* item = nullptr;
    for (const Item& one : film_->shot().items) {
      if (one.id == item_id) item = &one;
    }
    if ((!poses_ && !sits_) || !item) return false;
    static const float stands[][3] = {
        {0, .95f, 0}, {0, 1.05f, 0}, {0, 1.25f, 0}, {0, 1.5f, 0}, {0, 1.62f, 0},                              // hips to head
        {-.05f, 1.45f, 0}, {-.2f, 1.43f, 0}, {-.3f, 1.17f, 0}, {-.38f, .93f, -.05f},                          // left arm
        {.05f, 1.45f, 0}, {.2f, 1.43f, 0}, {.3f, 1.17f, 0}, {.38f, .93f, -.05f},                              // right arm
        {-.1f, .9f, 0}, {-.12f, .5f, -.03f}, {-.13f, .09f, .02f}, {-.13f, .03f, -.12f},                       // left leg
        {.1f, .9f, 0}, {.12f, .5f, -.03f}, {.13f, .09f, .02f}, {.13f, .03f, -.12f},                           // right leg
        {-.37f, .89f, -.1f}, {-.4f, .84f, -.1f}, {-.41f, .84f, -.07f}, {-.42f, .84f, -.04f}, {-.42f, .85f, -.01f},   // fingers
        {.37f, .89f, -.1f}, {.4f, .84f, -.1f}, {.41f, .84f, -.07f}, {.42f, .84f, -.04f}, {.42f, .85f, -.01f},
        {0, 1.6f, -.06f}};
    const std::vector<PoseJointKind>& kinds = PoseJoints();
    static const float sits[][3] = {
        {0, .74f, .02f}, {0, .84f, .02f}, {0, 1.04f, .03f}, {0, 1.29f, .03f}, {0, 1.41f, .01f},
        {-.05f, 1.24f, .03f}, {-.2f, 1.22f, .03f}, {-.26f, .97f, .02f}, {-.2f, .86f, -.2f},
        {.05f, 1.24f, .03f}, {.2f, 1.22f, .03f}, {.26f, .97f, .02f}, {.2f, .86f, -.2f},
        {-.1f, .71f, 0}, {-.17f, .7f, -.43f}, {-.18f, .28f, -.46f}, {-.18f, .22f, -.62f},
        {.1f, .71f, 0}, {.17f, .7f, -.43f}, {.18f, .28f, -.46f}, {.18f, .22f, -.62f},
        {-.17f, .84f, -.22f}, {-.18f, .82f, -.29f}, {-.2f, .82f, -.3f}, {-.22f, .82f, -.29f}, {-.24f, .82f, -.27f},
        {.17f, .84f, -.22f}, {.18f, .82f, -.29f}, {.2f, .82f, -.3f}, {.22f, .82f, -.29f}, {.24f, .82f, -.27f},
        {0, 1.39f, -.05f}};
    if (std::size(stands) != kinds.size() || std::size(sits) != kinds.size()) return false;
    const auto& table = sits_ ? sits : stands;
    const float facing[3] = {0, item->heading, 0};
    body->root = QuatOfTurn(facing);
    body->joints.assign(kinds.size(), JointPlace{});
    for (size_t j = 0; j < kinds.size(); ++j) {
      const int above = kinds[j].parent;
      const Quat within = above < 0 ? body->root : body->joints[static_cast<size_t>(above)].turn;
      float turn[3] = {}, move[3] = {}, from[3], out[3];
      if (const PoseTrack* track = TrackOf(*item, kinds[j].key)) PoseAt(*track, film_->scene_time(), turn, move);
      for (int i = 0; i < 3; ++i) from[i] = table[j][i] - (above < 0 ? 0.0f : table[above][i]) + move[i];
      Turned(within, from, out);
      JointPlace& place = body->joints[j];
      for (int i = 0; i < 3; ++i) place.at[i] = out[i] + (above < 0 ? item->position[i] : body->joints[static_cast<size_t>(above)].at[i]);
      place.turn = Times(within, QuatOfTurn(turn));
      place.there = true;
    }
    return true;
  }
  // "actor-mark-city", "actor-walk-city": the game is the city (GTA VI): its people walk and run, and a
  // take can be recorded for them, but none walks crouched.
  bool city_walks_ = false;
  bool CanRecord() const override { return true; }
  bool CanCrouchWalk() const override { return !city_walks_; }
  // In the city ("vehicle-city...") Record ends as the game's does (the plugin's director::AddTake): the
  // person drove a Banshee for eight seconds, standing a second and then straight on at 3 m/s across the
  // view. One bar on the vehicle's row as long as the recording, the film as long; no camera and no key.
  void Record(bool show_director) override {
    recorded_ = true;
    record_shown_ = show_director;
    if (!city_ || !film_) return;
    const int playhead_before = film_->playhead();
    Recording recording;
    recording.seconds = 8.0;
    for (int i = 0; i <= 240; ++i) {
      const double t = i / 30.0;
      BodySample sample;
      sample.seconds = 100.0 + t;
      sample.place = {-972.0f + (t < 1 ? 0.0f : static_cast<float>((t - 1) * 3)), 199.1f, 167.0f};   // clear of the Lowline at z 160
      sample.heading = -1.5707963f;
      recording.car.push_back(sample);
    }
    const gta6d::Recorded made = AddRecordedDrive(film_, 0, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits());
    if (made.item) Ask(made.name, recording.seconds, playhead_before);
  }
  // The take that came back asks Keep or Discard, as the plugin's does (director::AnswerTake): the one undo step
  // it made is retracted on Discard.
  struct TakeAsked {
    bool asking = false;
    uint64_t step = 0;
    std::string name;
    double seconds = 0;
    int playhead_before = 0;
  };
  TakeAsked take_;
  std::string answered_;   // "keep" or "discard", the last answer that was carried out
  void Ask(const std::string& name, double seconds, int playhead_before) {
    take_ = TakeAsked{true, film_->last_step(), name, seconds, playhead_before};
  }
  ui::TakeNow TakeState() const override {
    ui::TakeNow now;
    if (!take_.asking || !film_ || film_->last_step() != take_.step) return now;
    now.asking = true;
    now.name = take_.name;
    now.seconds = take_.seconds;
    return now;
  }
  bool AnswerTake(bool keep, std::string* said) override {
    if (!TakeState().asking) {
      *said = "No take is waiting for an answer.";
      return false;
    }
    const TakeAsked take = take_;
    take_ = TakeAsked{};
    if (keep) {
      answered_ = "keep";
      *said = take.name + " is kept.";
      return true;
    }
    film_->Stop();
    if (!film_->Retract(take.step)) {
      *said = take.name + " was changed since: Undo takes it back.";
      return false;
    }
    film_->SetPlayhead(take.playhead_before);
    answered_ = "discard";
    *said = take.name + " was thrown away: the film is as it was before it.";
    return true;
  }
  bool record_shown_ = false;   // the last Record asked for the editor to stay on screen (Show director)
  // A take for an actor, as the game's would end: the person walked 3 m straight on from where he
  // stands, in two seconds, and it is his from the playhead (the plugin's director::AddActorTake).
  void RecordTake(int item, bool show_director) override {
    took_for_ = item;
    record_shown_ = show_director;
    if (!film_) return;
    const Item* actor = nullptr;
    for (const Item& one : film_->shot().items) {
      if (one.id == item && one.kind == ItemKind::Actor) actor = &one;
    }
    if (!actor || !actor->marked) return;
    Walk take;
    take.start = film_->playhead();
    take.name = NextTakeName(film_->shot());
    for (int i = 0; i <= 4; ++i) {
      BodyKey key;
      key.seconds = 0.5f * static_cast<float>(i);
      key.place = {actor->position[0], actor->position[1], actor->position[2] - 0.75f * static_cast<float>(i)};
      take.take.push_back(key);
    }
    const int fps = std::max(1, film_->film().fps);
    const int playhead_before = film_->playhead();
    const std::string name = take.name;
    SetAtItsPlace(&take, *actor);
    ClearForPath(film_, item, take, MeasuredGaits(), nullptr, "Record path", "record-take");
    PlaceTake(film_->EditItem(item, "Record path", "record-take"), take, {}, fps, MeasuredGaits());
    film_->EndGesture();
    Ask(name, 2.0, playhead_before);
  }
  int took_for_ = 0;
  // "actor-take": the takes' recorded movement; "actor-take-missing", "actor-take-other": its file is gone, or the actor's
  // body is another.
  ui::TakeMovement MovementOf(int, const std::string&) const override { return movement_; }
  ui::TakeMovement movement_;
  bool Recorded() const { return recorded_; }
  void Fly() override { fly_ = true; }
  // The game's window, as the "window" state pretends: the title bar's buttons are there, and
  // a corner is being dragged.
  bool HasWindow() const override { return window_; }
  ui::WindowNow WindowState() const override { return window_now_; }
  bool window_ = false;
  ui::WindowNow window_now_;

  // The person's settings, kept for the lab's run only (the plugin keeps them in a file).
  Settings GetSettings() const override { return settings_; }
  float interface_size() const { return settings_.interface_size; }
  uint64_t SettingsRevision() const override { return settings_revision_; }
  bool SetSettings(const Settings& settings, std::string*) override {
    settings_ = settings;
    ++settings_revision_;
    return true;
  }
  // Settings > Keys waiting for a key: read from the keyboard while the lab is in front, as the
  // plugin does while the game is. A wait not polled for a while starts again.
  bool PressedChord(gta6d::Chord* chord) override {
    const ULONGLONG now = GetTickCount64();
    if (now - last_poll_ > 400) reader_.Reset();
    last_poll_ = now;
    DWORD pid = 0;
    const HWND front = GetForegroundWindow();
    if (front) GetWindowThreadProcessId(front, &pid);
    if (pid != GetCurrentProcessId()) {
      reader_.Reset();
      return false;
    }
    bool down[256] = {};
    for (int key = 1; key < 256; ++key) down[key] = (GetAsyncKeyState(key) & 0x8000) != 0;
    return reader_.Feed(down, chord);
  }

  // The lab has nothing to fly: a request to fly shows the picture alone instead.
  bool TakeFly() {
    const bool fly = fly_;
    fly_ = false;
    return fly;
  }
  CameraView view_;
  // "marks-late": the picture is some frames older than the film.
  lab::LatePicture late_;
  bool FilmInPicture(SeenFilm* out) const override { return late_.Seen(out); }
  bool StandsAt(int item, float out[3], float* heading) const override { return late_.Where(item, out, heading); }

 private:
  static constexpr size_t kCount = static_cast<size_t>(ui::Knob::Count);
  static size_t Index(ui::Knob knob) { return static_cast<size_t>(knob); }
  bool Exists(int item) const {
    if (!film_) return false;
    for (const Item& one : film_->shot().items) {
      if (one.id == item && one.kind == ItemKind::Actor) return true;
    }
    return false;
  }
  // An actor of the film has this soldier.
  bool Leased(uint64_t soldier) const {
    for (const auto& [item, id] : leases_) {
      if (id == soldier && Exists(item)) return true;
    }
    return false;
  }
  int arriving_ = 0;                        // frames until the soldier asked for is there; 0 with none
  ui::ActorInfo coming_;                    // him, as he was asked for
  uint64_t coming_kind_ = 0;
  uint64_t made_serial_ = 0;                // counts the soldiers that came
  uint64_t last_made_ = 0;                  // the one that came last
  std::map<uint64_t, uint64_t> made_kinds_; // each soldier made for the film -> his kind
  float values_[kCount] = {};
  float defaults_[kCount] = {};
  bool fly_ = false;
  bool recorded_ = false;
  std::vector<ui::ActorInfo> soldiers_;   // the level's, with no actor's item
  std::map<int, uint64_t> leases_;        // the film's actor item -> its soldier
  std::vector<ui::AnimInfo> clips_;
  // But it opens no Explorer window at a diagnostic, which the lab only says it saved: on the PC the tests run on one came up in each run.
  Settings settings_ = [] {
    Settings settings;
    settings.open_diagnostics_after_save = false;
    return settings;
  }();
  uint64_t settings_revision_ = 1;
  ChordReader reader_;
  ULONGLONG last_poll_ = 0;
};

// The game's film with a few keys on its camera and a second camera, as after some work.
void KeySample(Document* doc, LabHost* host) {
  const auto key = [&](int camera, int frame, float x, float yaw, float fov) {
    CameraView view;
    view.position[0] = x;
    view.position[1] = 1.6f + 0.1f * yaw;
    view.position[2] = -6.0f + x * 0.3f;
    view.yaw = yaw;
    view.pitch = -0.05f;
    view.fov = fov;
    doc->SetPlayhead(frame);
    doc->KeyCamera(camera, view);
  };
  const int first = doc->shot().items.front().id;
  key(first, 0, 0.0f, 0.0f, 55.0f);
  key(first, 150, 4.0f, 0.4f, 50.0f);
  key(first, 330, 9.0f, 0.9f, 42.0f);
  key(first, 540, 12.0f, 1.2f, 38.0f);
  const int second = doc->AddItem(ItemKind::Camera, "Camera 2");
  key(second, 60, -3.0f, -0.3f, 70.0f);
  key(second, 420, 2.0f, 0.2f, 65.0f);
  doc->Select(first);
  doc->EndGesture();
  host->view_ = *doc->KeyView(first, 150);
}

void ApplyState(const std::string& state, Document* doc, LabHost* host, ui::DirectorUi* editor) {
  if (state == "gta6") {
    host->EnableGta6Live();
    return;
  }
  // "actor-mark-city", "actor-walk-city": "actor-mark" and "actor-walk" in the city, where a walk is
  // a walk or a run and nobody records a take.
  if (state == "actor-mark-city" || state == "actor-walk-city") {
    host->city_walks_ = true;
    ApplyState(state == "actor-mark-city" ? "actor-mark" : "actor-walk", doc, host, editor);
    return;
  }
  // "actor-pose": "actor-mark" where people can be posed, Actor 1's joints shown in the picture.
  if (state == "actor-pose") {
    host->city_walks_ = true;
    host->poses_ = true;
    ApplyState("actor-mark", doc, host, editor);
    editor->ShowPoseDots(true);
    return;
  }
  // "actor-fits": "actor-mark" in the city, where the lines find a wall a metre behind Actor 1 (away from the
  // camera) and a car whose chip would stand far left of the picture, over the outliner (fits_ui.cpp); the scenes
  // that fit them are among the clips.
  if (state == "actor-fits") {
    host->city_walks_ = true;
    host->no_cues_ = true;
    ApplyState("actor-mark", doc, host, editor);
    host->AddScenes({"Scenes/Lean/Wall Back (Female, Male)", "Scenes/Lean/Railing On Back (Female, Male)",
                     "Scenes/Lean/Wall On Left (Female, Male) #1", "Scenes/Stand/Browse Table (Female, Male)"});
    Surround wall;
    wall.kind = SurroundKind::Wall;
    wall.bearing = 0.0f;
    wall.distance = 1.0f;
    wall.top = 2.4f;
    wall.point[0] = -964.0f;
    wall.point[1] = 199.1f;
    wall.point[2] = 170.0f;
    wall.facing = 180.0f;   // its face looks back at him, toward the camera
    wall.width = 3.0f;
    Surround car = wall;
    car.kind = SurroundKind::Vehicle;
    car.bearing = 90.0f;
    car.distance = 1.4f;
    car.top = 1.3f;
    car.point[0] = -975.0f;
    car.point[2] = 172.0f;
    car.facing = 270.0f;
    host->around_ = {wall, car};
    return;
  }
  // "actor-sit": Actor 1 sits on a crate his shins go through, with the ledge scenes for it ("actor-fits").
  if (state == "actor-sit") {
    ApplyState("actor-fits", doc, host, editor);
    host->AddScenes({"Scenes/Sit/Ledge (Female, Male) #1", "Scenes/Sit/Ledge Feetup (Female, Male) #1"});
    // Its front, where he looks, is 0.6 m before him.
    Surround crate = host->around_[0];
    crate.kind = SurroundKind::Ledge;
    crate.top = LabHost::kCrate[1];
    crate.distance = 0.6f;
    crate.facing = 0;
    crate.point[2] = 170.4f;
    host->crate_[0] = crate.point[0];
    host->crate_[1] = crate.point[1];
    host->crate_[2] = crate.point[2] + LabHost::kCrate[2];
    host->around_ = {crate};
    host->sits_ = true;
    return;
  }
  // "actor-fits-car": a sedan of the film's behind him instead, and a gesture on his track from the start.
  if (state == "actor-fits-car") {
    ApplyState("actor-fits", doc, host, editor);
    const char* point = "Performances/Gestures/Make a point, angry, in front (Man) 1";
    host->AddScenes({"Scenes/Smoke & Drink/Lean Bar On Back Drink (Female, Male)", point});
    Surround car = host->around_[0];
    car.kind = SurroundKind::Vehicle;
    car.top = 0.9f;
    host->around_ = {car};
    host->perches_ = true;
    std::copy(car.point, car.point + 3, host->hood_);
    int actor = 0;
    for (const Item& item : doc->shot().items) {
      if (item.kind == ItemKind::Actor && actor == 0) actor = item.id;
    }
    const int sedan = doc->AddItem(ItemKind::Vehicle, "Sedan", "lab-vehicles", false);
    Item* placed = doc->EditItem(sedan, "lab-vehicles");
    std::copy(car.point, car.point + 3, placed->position);
    placed->marked = true;
    doc->EditItem(actor, "lab-vehicles")->clips = {{0, doc->shot().length, point}};
    doc->EndGesture();
    return;
  }
  if (state != "empty") KeySample(doc, host);
  doc->SetPlayhead(240);
  if (state == "update") {
    doc->SetPlayhead(150);
    host->view_.yaw += 0.2f;   // the camera has been flown since this key
  }
  if (state == "onkey") doc->SetPlayhead(150);
  if (state == "eased") {
    // The second key is come to and left at rest, the third holds its view until the fourth.
    const int camera = doc->selected_id();
    doc->SetKeyEase(camera, {150}, KeyEase::Ease);
    doc->SetKeyEase(camera, {330}, KeyEase::Hold);
    doc->EndGesture();
    doc->SetPlayhead(150);
  }
  // "graph": the timeline's graph open on the camera's tilt with a key picked, and a value of the Look page, the speed and
  // a joint of an actor keyed as well: a curve of each kind in the list.
  if (state == "graph") {
    const int camera = doc->selected_id();
    Shot* shot = doc->EditShot("lab-graph", "lab-graph");
    for (Item& item : shot->items) {
      if (item.id != camera) continue;
      const float tilts[4] = {-0.05f, 0.12f, 0.02f, 0.2f};
      for (size_t i = 0; i < item.views.size() && i < 4; ++i) item.views[i].pitch = tilts[i];
    }
    SetLookKey(&LookKeysOf(*shot, LookChannel::Contrast), 60, 0.0f);
    SetLookKey(&LookKeysOf(*shot, LookChannel::Contrast), 300, 40.0f);
    SetSpeedKey(&shot->speed_keys, 120, 1.0f);
    SetSpeedKey(&shot->speed_keys, 260, 0.4f);
    doc->EndGesture();
    const int actor = doc->AddItem(ItemKind::Actor, "Actor 1");
    host->GiveSoldier(actor, 0x1001);
    PoseTrack arm;
    arm.joint = "l-forearm";
    for (const int frame : {100, 200}) {
      PoseKey bent;
      bent.frame = frame;
      bent.turn[0] = frame == 200 ? 70.0f : 0.0f;
      arm.keys.push_back(bent);
    }
    doc->EditItem(actor, "Pose actor")->pose.push_back(arm);
    doc->EndGesture();
    doc->Select(camera);
    doc->SetPlayhead(150);
    editor->RunAction("timeline-graph");
  }
  // "world-hours": the time of day keyed over the film, from the afternoon through the night into the morning, the
  // playhead after the sun is down.
  if (state == "world-hours") {
    Shot* shot = doc->EditShot("Key time of day");
    SetLookKey(&shot->hour_keys, 0, 17.25f);
    SetLookKey(&shot->hour_keys, 200, 19.0f);
    SetLookKey(&shot->hour_keys, 420, 6.5f);
    doc->EndGesture();
    doc->SetPlayhead(240);
  }
  // "look-lut": a film with a LUT, keyed from none of it to all of it. "look-lut-missing": its file is not there.
  if (state == "look-lut" || state == "look-lut-missing") {
    host->grades_itself_ = true;
    doc->EditFilm("LUT")->look.lut = "Warm evening.cube";
    host->lut_.size = state == "look-lut" ? 33 : 0;
    host->lut_.title = state == "look-lut" ? "Warm evening" : "";
    if (state == "look-lut-missing") host->lut_.problem = "the file Warm evening.cube is not in the LUTs folder beside the film";
    if (state == "look-lut") {
      Shot* shot = doc->EditShot("Key LUT strength");
      SetLookKey(&shot->lut_keys, 0, 0.0f);
      SetLookKey(&shot->lut_keys, 300, 100.0f);
    }
    doc->EndGesture();
    editor->ShowPage(ui::DirectorUi::Page::Look);
  }
  if (state == "look-city" || state == "look-dof-city") host->grades_itself_ = true;
  if (state == "look" || state == "look-city") editor->ShowPage(ui::DirectorUi::Page::Look);
  if (state.rfind("world", 0) == 0) editor->ShowPage(ui::DirectorUi::Page::World);
  // "world-ramp": a film made before the World page lost its Key speed row, with a speed ramp of two
  // keys: the page shows what it is and the way to clear it.
  if (state == "world-ramp") {
    Shot* shot = doc->EditShot("Key speed ramp");
    SetSpeedKey(&shot->speed_keys, 60, 1.0f, KeyEase::Ease);
    SetSpeedKey(&shot->speed_keys, 180, 0.5f, KeyEase::Ease);
    doc->EndGesture();
  }
  // "world-mission": the stand-in's game has a mission to hold.
  if (state == "world-mission") host->mission_can_ = true;
  // "world-stars": the character had three stars when the editor opened.
  if (state == "world-stars") host->stars_kept_ = 3;
  if (state == "world-places") host->places_can_ = host->mission_can_ = true;
  // "world-notice": the game shows notices, one is up, and the person has answering switched off (so
  // the chip has its button). "world-notice-answered": answering is on, as it is at first.
  if (state == "world-notice" || state == "world-notice-answered") {
    host->notices_can_ = host->notice_up_ = true;
    if (state == "world-notice") {
      Settings quiet = host->GetSettings();
      quiet.answer_notices = false;
      std::string ignored;
      host->SetSettings(quiet, &ignored);
    }
  }
  // "world-outfits", "actor-outfits": the stand-in's people have five outfits each to choose from.
  if (state == "world-outfits" || state == "actor-outfits") host->outfits_ = 5;
  if (state == "actor-scenes" || state == "actor-scenes-playing" || state == "browser-scenes") host->no_cues_ = true;
  if (state == "actor-scenes-playing") host->performing_ = 0x1001;
  if (state == "actor" || state == "actors" || state == "actor-outfits" || state == "actor-scenes" || state == "actor-scenes-playing") {
    // Two actors taken into the film, the second hidden on its page; the selection stays on the
    // camera, as adding one leaves it.
    const int selected = doc->selected_id();
    host->GiveSoldier(doc->AddItem(ItemKind::Actor, "Actor 1"), 0x1001);
    const int second = doc->AddItem(ItemKind::Actor, "Actor 2");
    host->GiveSoldier(second, 0x1002);
    doc->EditItem(second, "Hide actor")->hidden = true;
    doc->Select(selected);
    doc->EndGesture();
  }
  if (state == "actor-mark" || state == "actor-walk" || state == "actor-walk-keys" || state == "actor-walk-death") {
    // Actor 1 placed on a mark in front of the camera, Actor 2 in the level's hands beside him.
    // "actor-walk": and a walk of his from frame 110, the Actor page's Walk section with a row.
    const int selected = doc->selected_id();
    const int first = doc->AddItem(ItemKind::Actor, "Actor 1");
    host->GiveSoldier(first, 0x1001);
    const int second = doc->AddItem(ItemKind::Actor, "Actor 2");
    host->GiveSoldier(second, 0x1002);
    Item* placed = doc->EditItem(first, "Place actor");
    placed->position[0] = -964.0f;
    placed->position[1] = 199.1f;
    placed->position[2] = 171.0f;
    placed->marked = true;
    if (state == "actor-walk" || state == "actor-walk-keys" || state == "actor-walk-death") {
      Walk walk;
      walk.start = 110;
      walk.points = {{-960.0f, 199.1f, 168.0f}, {-952.0f, 199.1f, 166.0f}};
      // "actor-walk-keys": and a run keyed 90 frames into it.
      if (state == "actor-walk-keys" || state == "actor-walk-death") walk.gait_keys = {{90, Gait::Run}};
      placed->walks.push_back(walk);
      if (state == "actor-walk-death") {
        Clip death;
        death.start = 290;
        death.length = 85;
        death.label = "Animations/Deaths/A_3P_Stand_Death_Right_Explosion_02";
        placed->clips.push_back(death);
      }
      doc->SetPlayhead(200);   // 90 frames into it
    }
    doc->Select(selected);
    doc->EndGesture();
    host->MarksChanged();
    host->view_.position[0] = -963.0f;
    host->view_.position[1] = 200.9f;
    host->view_.position[2] = 177.0f;
    host->view_.yaw = 0.15f;
    host->view_.pitch = -0.12f;
    host->view_.roll = 0.0f;
  }
  // "actor-take": a take recorded for Actor 1 with the movement of the body; "actor-take-walk": it is walked again;
  // "actor-take-missing": its movement's file is gone; "actor-take-other": the actor has another body; "actor-take-seat": the
  // actor was recorded in a vehicle's seat.
  if (state.rfind("actor-take", 0) == 0) {
    host->city_walks_ = true;
    host->no_cues_ = true;
    const int selected = doc->selected_id();
    const int first = doc->AddItem(ItemKind::Actor, "Actor 1");
    host->GiveSoldier(first, 0x1001);
    Item* placed = doc->EditItem(first, "Place actor");
    placed->position[0] = -964.0f;
    placed->position[1] = 199.1f;
    placed->position[2] = 171.0f;
    placed->marked = true;
    BodyUse body;
    body.file = "0123456789abcdef";
    body.on = state != "actor-take-walk";
    if (state == "actor-take-seat") placed->seat_body = body;
    // "actor-take-two": and a second one of an older film, without it. With two, the one picked shows its switch.
    for (int n = 1; n <= (state == "actor-take-two" ? 2 : state == "actor-take-seat" ? 0 : 1); ++n) {
      Walk take;
      take.start = n == 1 ? 40 : 200;
      take.name = "Take " + std::to_string(n);
      for (int i = 0; i <= 8; ++i) {
        BodyKey key;
        key.seconds = 0.5f * static_cast<float>(i);
        key.place = {-964.0f + 0.7f * static_cast<float>(i), 199.1f, 171.0f - (n == 1 ? 0.0f : 3.0f)};
        take.take.push_back(key);
      }
      if (n == 1) take.body = body;
      placed->walks.push_back(take);
    }
    if (state == "actor-take-missing") {
      host->movement_.there = false;
      host->movement_.problem = "the file with its movement is missing";
    }
    if (state == "actor-take-other") host->movement_.problem = "this actor's body has other bones than the one that was recorded";
    doc->Select(selected);
    doc->EndGesture();
    host->MarksChanged();
    editor->ShowPage(ui::DirectorUi::Page::Actor);
  }
  if (state == "actor" || state == "actor-outfits" || state == "actor-scenes" || state == "actor-scenes-playing" ||
      state == "actor-empty" || state == "actor-mark" || state == "actor-walk" || state == "actor-walk-keys" || state == "actor-walk-death") editor->ShowPage(ui::DirectorUi::Page::Actor);
  // Cameras that work with an actor (core/camera_rig.h), on the Camera page: Actor 1 on a mark ahead of
  // Camera 1's keys, Actor 2 without one. "camera-watch", "camera-follow", "camera-eyes": Camera 1 works
  // with Actor 1 so. "camera-rig-own": the actors are there, the camera is its own. "camera-rig-empty":
  // no actors in the film, the section dimmed.
  if (state.rfind("camera-", 0) == 0 && state != "camera-rig-empty") {
    const int camera = doc->selected_id();
    const int first = doc->AddItem(ItemKind::Actor, "Actor 1");
    host->GiveSoldier(first, 0x1001);
    const int second = doc->AddItem(ItemKind::Actor, "Actor 2");
    host->GiveSoldier(second, 0x1002);
    Item* placed = doc->EditItem(first, "Place actor");
    placed->position[0] = 6.0f;
    placed->position[1] = 0.0f;
    placed->position[2] = -12.0f;
    placed->marked = true;
    placed->faced = true;
    placed->heading = 20.0f;
    doc->Select(camera);
    doc->EndGesture();
    host->MarksChanged();
    const CameraRig rig = state == "camera-watch"    ? CameraRig::Watch
                          : state == "camera-follow" ? CameraRig::Follow
                          : state == "camera-eyes"   ? CameraRig::Eyes
                                                     : CameraRig::Own;
    PlanSource source;
    source.fps = doc->film().fps;
    if (rig != CameraRig::Own) SetCameraRig(doc, camera, rig, first, source);
  }
  if (state.rfind("camera-", 0) == 0) editor->ShowPage(ui::DirectorUi::Page::Camera);
  // "camera-move", "camera-move-orbit" and so on: the window of the ready-made moves, about Actor 1 in the picture;
  // "camera-move-follow": who walks meanwhile; "camera-move-alone": without anybody.
  if (state.rfind("camera-move", 0) == 0) {
    host->view_.position[0] = 6.0f;
    host->view_.position[1] = 1.6f;
    host->view_.position[2] = -6.0f;
    host->view_.yaw = 0;
    host->view_.pitch = -0.05f;
    host->view_.roll = 0;
    for (const Item& item : doc->shot().items) {
      if (item.kind != ItemKind::Actor || !item.marked) continue;
      if (state == "camera-move-alone") {
        doc->EditItem(item.id, "Hide actor")->hidden = true;
      } else if (state == "camera-move-follow") {
        Walk walk;
        walk.start = 150;
        walk.points = {{9.0f, 0.0f, -13.0f}, {14.0f, 0.0f, -14.0f}};
        doc->EditItem(item.id, "Add walk")->walks.push_back(walk);
      }
      break;
    }
    doc->EndGesture();
    doc->SetPlayhead(150);
    editor->RunAction(state == "camera-move-orbit" || state == "camera-move-alone" ? "move-orbit"
                      : state == "camera-move-dolly-zoom"                          ? "move-dolly-zoom"
                      : state == "camera-move-follow"                              ? "move-slide"
                      : state == "camera-move-roll"                                ? "move-roll"
                                                                                   : "move-push");
  }
  // "lights": two of the stand-in's lights in the film, the first keyed off and on again, the Light page
  // on it with the playhead where it is off. "light-picking": the Lights' + clicked, the level's lights
  // shown in the picture to pick from.
  if (state == "lights" || state == "light-picking" || state == "lights-empty") host->lights_ = true;
  if (state == "lights" || state == "light-picking") {
    const int selected = doc->selected_id();
    const int first = doc->AddItem(ItemKind::Light, "Light 1", "lab-lights", false);
    Item* lamp = doc->EditItem(first, "Add light", "lab-lights");
    lamp->light = LightKind::Lamp;
    for (int i = 0; i < 3; ++i) lamp->position[i] = host->lab_lights_[0].position[i];
    lamp->keys = {120, 300, 480};
    lamp->switches = {0, 1, 0};
    const int second = doc->AddItem(ItemKind::Light, "Light 2", "lab-lights", false);
    Item* spot = doc->EditItem(second, "Add light", "lab-lights");
    spot->light = LightKind::Spot;
    for (int i = 0; i < 3; ++i) spot->position[i] = host->lab_lights_[2].position[i];
    spot->keys = {60};
    spot->switches = {1};
    doc->EndGesture();
    // An actor as well: the timeline lists cameras, actors and lights in the outliner's order.
    host->GiveSoldier(doc->AddItem(ItemKind::Actor, "Actor 1"), 0x1001);
    doc->EndGesture();
    doc->Select(selected);
    doc->SetPlayhead(200);
    host->view_.position[0] = -963.0f;
    host->view_.position[1] = 200.9f;
    host->view_.position[2] = 177.0f;
    host->view_.yaw = 0.0f;
    host->view_.pitch = 0.08f;
    host->view_.roll = 0.0f;
    editor->RunAction("page-light");
  }
  if (state == "lights-empty") editor->RunAction("page-light");
  // "lights-city": two lights of the film's own in the city, the first keyed off at 120 and on again at
  // 300, in front of the camera to the left and the right, the Light page on the first with the playhead
  // where it is off. "lights-city-empty": the Light page there with no light yet.
  // "lights-spot": Light 2 a spot that goes with Actor 1 and turns with him, its page shown. "lights-softbox": it is a
  // softbox that shines at him. "lights-full": five spots before it, more than which the game has not. "lights-refused": the
  // game does not offer them.
  const bool shaped = state == "lights-spot" || state == "lights-softbox" || state == "lights-full" || state == "lights-refused";
  if (state == "lights-city" || state == "lights-city-empty" || shaped) host->city_lights_ = true;
  if (state == "lights-city" || shaped) {
    const int selected = doc->selected_id();
    host->view_.position[0] = -963.0f;
    host->view_.position[1] = 200.9f;
    host->view_.position[2] = 177.0f;
    host->view_.yaw = 0.0f;
    host->view_.pitch = 0.08f;
    host->view_.roll = 0.0f;
    float origin[3], ray[3];
    const int first = doc->AddItem(ItemKind::Light, "Light 1", "lab-lights", false);
    Item* key = doc->EditItem(first, "Add light", "lab-lights");
    key->light = LightKind::Own;
    key->detail = "Light";
    RayThrough(host->view_, 16.0f / 9.0f, 0.35f, 0.45f, origin, ray);
    for (int i = 0; i < 3; ++i) key->position[i] = origin[i] + ray[i] * 5.0f;
    key->keys = {120, 300};
    key->switches = {0, 1};
    const int second = doc->AddItem(ItemKind::Light, "Light 2", "lab-lights", false);
    Item* fill = doc->EditItem(second, "Add light", "lab-lights");
    fill->light = LightKind::Own;
    fill->detail = "Light";
    fill->light_colour = 0x2F6BFF;
    fill->light_bright = 0.6f;
    fill->light_reach = 20.0f;
    RayThrough(host->view_, 16.0f / 9.0f, 0.65f, 0.5f, origin, ray);
    for (int i = 0; i < 3; ++i) fill->position[i] = origin[i] + ray[i] * 5.0f;
    if (shaped) {
      const int actor = doc->AddItem(ItemKind::Actor, "Actor 1", "lab-lights", false);
      host->GiveSoldier(actor, 0x1001);
      Item* placed = doc->EditItem(actor, "Place actor", "lab-lights");
      placed->position[0] = -963.4f;
      placed->position[1] = 199.1f;
      placed->position[2] = 171.0f;
      placed->marked = true;
      for (int i = 0; i < (state == "lights-full" ? 5 : 0); ++i) {
        const int more = doc->AddItem(ItemKind::Light, "Spot " + std::to_string(i + 1), "lab-lights", false);
        Item* spot = doc->EditItem(more, "Add light", "lab-lights");
        spot->light = LightKind::Own;
        spot->light_shape = LightShape::Spot;
        spot->hidden = false;
        for (int k = 0; k < 3; ++k) spot->position[k] = placed->position[k];
        spot->position[0] += static_cast<float>(i) - 2.0f;
        spot->position[1] += 3.0f;
      }
      Item changed;
      for (const Item& item : doc->shot().items) {
        if (item.id == second) changed = item;
      }
      changed.light_shape = state == "lights-softbox" ? LightShape::Soft : LightShape::Spot;
      changed.position[0] = -962.0f;
      changed.position[1] = 201.4f;
      changed.position[2] = 171.6f;
      changed.light_yaw = 40.0f;
      changed.light_pitch = -35.0f;
      if (state == "lights-softbox") changed.light_target = actor;
      if (state == "lights-spot") FollowWith(&changed, doc->shot(), actor, true, 0, host->CameraRigSource());
      if (state == "lights-refused") host->studio_why_ = "This version of the game does not offer its studio lights";
      Item* fill_now = doc->EditItem(second, "Add light", "lab-lights");
      *fill_now = changed;
      if (state == "lights-full") {   // the last of them in the film's order
        Shot* shot = doc->EditShot("Add light", "lab-lights");
        const auto at = std::find_if(shot->items.begin(), shot->items.end(), [&](const Item& item) { return item.id == second; });
        std::rotate(at, at + 1, shot->items.end());
      }
    }
    doc->EndGesture();
    doc->Select(selected);
    doc->SetPlayhead(200);
  }
  if (state == "lights-city" || state == "lights-city-empty" || shaped) editor->RunAction("page-light");
  if (shaped) {
    for (const Item& item : doc->shot().items) {
      if (item.name == "Light 2") editor->ShowLight(item.id);
    }
  }
  // "lighting-stage", "-reflector", "-flash", "-ring", "-softbox" and "-bulb": a light of that preset beside an actor, its
  // page shown. "lighting-page": a stage light in a colour of its own. "lighting-six": six lights, the sixth shown.
  // "lighting-old": a spot and a point light as films had them before the presets. "lighting-behind", "lighting-near" and
  // "lighting-close": a stage light behind the camera, half a metre and a metre in front of it. "lighting-mode": a game whose
  // lights can shine on people alone. "lighting-missing": a bulb in a game without one. "lighting-empty": the actor and no
  // light. "lighting-placing": a stage light the camera's controls move.
  if (state.rfind("lighting-", 0) == 0) {
    const std::string kind = state.substr(9);
    const int selected = doc->selected_id();
    host->city_lights_ = true;
    host->light_modes_ = kind == "mode";
    if (kind == "missing") host->studio_missing_ = "Bulb";
    host->view_.position[0] = -963.0f;
    host->view_.position[1] = 200.9f;
    host->view_.position[2] = 177.0f;
    host->view_.yaw = 0.0f;
    host->view_.pitch = 0.02f;
    host->view_.roll = 0.0f;
    host->view_.fov = 45.0f;
    float origin[3], ray[3], person[3];
    RayThrough(host->view_, 16.0f / 9.0f, 0.66f, 0.42f, origin, ray);
    for (int i = 0; i < 3; ++i) person[i] = origin[i] + ray[i] * 4.2f;
    const int actor = doc->AddItem(ItemKind::Actor, "Actor 1", "lab-lights", false);
    host->GiveSoldier(actor, 0x1001);
    Item* placed = doc->EditItem(actor, "Place actor", "lab-lights");
    for (int i = 0; i < 3; ++i) placed->position[i] = person[i] - (i == 1 ? 1.35f : 0.0f);
    placed->marked = true;
    int shown = 0;
    // A light `metres` along the line of sight through (u, v), shining at the actor's chest.
    const auto put = [&](LightPreset preset, float u, float v, float metres) {
      int count = 0;
      for (const Item& item : doc->shot().items) count += item.kind == ItemKind::Light;
      shown = doc->AddItem(ItemKind::Light, "Light " + std::to_string(count + 1), "lab-lights", false);
      Item* light = doc->EditItem(shown, "Add light", "lab-lights");
      light->light = LightKind::Own;
      TakePreset(light, preset);
      float from[3], along[3];
      RayThrough(host->view_, 16.0f / 9.0f, u, v, from, along);
      for (int i = 0; i < 3; ++i) from[i] += along[i] * metres;
      const float to[3] = {person[0] - from[0], person[1] - from[1], person[2] - from[2]};
      PutLight(light, from, std::atan2(-to[0], -to[2]), std::atan2(to[1], std::hypot(to[0], to[2])), {});
      return light;
    };
    LightPreset preset = kind == "missing" ? LightPreset::Bulb : LightPreset::Stage;
    LightPresetFromWord(kind, &preset);
    if (kind == "six") {
      for (int i = 0; i < kLightPresets; ++i) put(LightPresetAt(i).preset, 0.08f + 0.16f * static_cast<float>(i), 0.2f, 3.4f);
    } else if (kind == "old") {
      Item* point = put(LightPreset::None, 0.25f, 0.4f, 3.4f);
      point->light_colour = 0x3CD35A;
      Item* spot = put(LightPreset::None, 0.42f, 0.2f, 2.8f);
      spot->light_shape = LightShape::Spot;
    } else if (kind != "empty") {
      put(preset, 0.38f, 0.22f, 2.7f);
    }
    for (const Item& item : doc->shot().items) {
      if (item.id != shown) continue;
      Item* light = doc->EditItem(shown, "Add light", "lab-lights");
      if (kind == "page") {
        light->light_bright = 0.65f;
        light->light_colour = ChooseHueSat(light, light->light_colour, 28, 0.62f);
      }
      if (kind == "behind" || kind == "near" || kind == "close") {
        const float ahead = kind == "behind" ? -1.0f : kind == "near" ? 0.5f : 1.0f;
        const float at[3] = {origin[0] - 0.25f, origin[1] + 0.1f, origin[2] - ahead};
        PutLight(light, at, -0.25f, -0.05f, {});
      }
      break;
    }
    doc->EndGesture();
    doc->Select(selected);
    doc->SetPlayhead(200);
    editor->RunAction("page-light");
    editor->ShowLight(shown);
    if (kind == "placing") editor->RunAction("light-camera");
  }
  // "vehicles": a tank and a helicopter of the stand-in's in the film, the Vehicle page on the tank.
  // "vehicles-apart": the same with the helicopter farther off, the stand-in making soldiers and having
  // its lights. "vehicles-drag-turn": as "vehicles-apart", R switching a drag from moving to turning
  // (Settings > Editor).
  // "vehicle-picker" and "vehicle-picker-helis": the Vehicles' + clicked, on the tanks (the M1 Abrams
  // and its Enemy version chosen) or the helicopters; "vehicle-picker-many": on eleven tanks, the first
  // chosen. "vehicle-placing": a tank carried by the pointer. "vehicle-walk": Actor 1 on his mark, a
  // tank standing to his right ahead of the camera.
  if (state.rfind("vehicle", 0) == 0) {
    host->vehicles_ = true;
    host->view_.position[0] = -963.0f;
    host->view_.position[1] = 200.9f;
    host->view_.position[2] = 177.0f;
    host->view_.yaw = 0.0f;
    host->view_.pitch = -0.10f;
    host->view_.roll = 0.0f;
  }
  if (state == "vehicles" || state == "vehicles-drag-turn" || state == "vehicles-apart" || state == "vehicle-shop") {
    const int selected = doc->selected_id();
    const int first = doc->AddItem(ItemKind::Vehicle, "M1 Abrams", "lab-vehicles", false);
    Item* tank = doc->EditItem(first, "Add vehicle", "lab-vehicles");
    tank->kit = "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/CombatGround/Vehicle_Abrams_Team_SP";
    tank->detail = "Team";
    tank->position[0] = -961.0f;
    tank->position[1] = 199.1f;
    tank->position[2] = 160.0f;
    tank->heading = 300.0f;
    const int second = doc->AddItem(ItemKind::Vehicle, "UH-60 Black Hawk", "lab-vehicles", false);
    Item* heli = doc->EditItem(second, "Add vehicle", "lab-vehicles");
    heli->kit = "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/TransportAir/Vehicle_UH60_Enemy_SP";
    heli->detail = "Enemy";
    // Near the tank in "vehicles"; farther off in the others, out of the way of the tank turned any way.
    const bool apart = state != "vehicles";
    heli->position[0] = apart ? -985.0f : -972.0f;
    heli->position[1] = 199.1f;
    heli->position[2] = apart ? 140.0f : 150.0f;
    heli->heading = 30.0f;
    if (state == "vehicle-shop") {
      // Its look as the game gave it: primary and secondary paints, rims; nothing in the spoiler or the tint.
      // (The tank's pointer went with the helicopter's add: it is asked for again.)
      if (Item* again = doc->EditItem(first, "Add vehicle", "lab-vehicles")) {
        again->parts = {{0xFDB508CBu, 0x1000u}, {0x96853611u, 0x2024u}, {0x975AC445u, 0x3001u}};
      }
      host->shop_ = true;
    }
    doc->EndGesture();
    doc->Select(selected);
    editor->RunAction("page-vehicle");
  }
  // "props": a table, two chairs and a street light in the scene, the Prop page on the table. "props-missing": on one the
  // game does not know. "prop-picker": the Props' + clicked.
  if (state.rfind("prop", 0) == 0) {
    host->props_ = true;
    host->view_.position[0] = -963.0f;
    host->view_.position[1] = 201.0f;
    host->view_.position[2] = 177.0f;
    host->view_.yaw = 0.0f;
    host->view_.pitch = -0.18f;
    host->view_.roll = 0.0f;
  }
  if (state == "props" || state == "props-missing") {
    const int selected = doc->selected_id();
    struct Placed { const char* model; float x, z, heading; };
    const Placed placed[] = {{"prop_am_table_wood_01a", -963.0f, 170.5f, 20.0f},
                             {"prop_am_chair_wood_02a", -964.6f, 170.0f, 80.0f},
                             {"prop_am_chair_wood_02a", -961.2f, 170.9f, 260.0f},
                             {"prop_am_streetlight_02b", -958.0f, 162.0f, 180.0f},
                             {"no_such_model", -966.5f, 168.0f, 0.0f}};
    for (const Placed& one : placed) {
      if (state == "props" && std::string_view(one.model) == "no_such_model") continue;
      const std::string name = FreePropName(doc->shot(), PropTitle(one.model));
      Item* item = doc->EditItem(doc->AddItem(ItemKind::Prop, name, "lab-props", false), "Add prop", "lab-props");
      item->kit = one.model;
      item->position[0] = one.x;
      item->position[1] = 199.1f;
      item->position[2] = one.z;
      item->heading = one.heading;
    }
    doc->EndGesture();
    doc->Select(selected);
    editor->RunAction("page-prop");
  }
  if (state == "marks") {
    host->city_ = host->vehicles_ = host->props_ = host->makes_ = true;
    host->view_.position[0] = -963.0f;
    host->view_.position[1] = 202.4f;
    host->view_.position[2] = 177.0f;
    host->view_.yaw = 0.0f;
    host->view_.pitch = -0.24f;
    host->view_.roll = 0.0f;
    const int selected = doc->selected_id();
    const auto put = [&](ItemKind kind, const std::string& name, const char* kit, float x, float z, float heading) {
      const int id = doc->AddItem(kind, name, "lab-marks", false);
      Item* item = doc->EditItem(id, "Add", "lab-marks");
      item->kit = kit;
      item->position[0] = -963.0f + x;
      item->position[1] = 199.1f;
      item->position[2] = 170.0f - z;
      item->heading = heading;
      item->marked = kind == ItemKind::Actor;
      return id;
    };
    for (int i = 0; i < 20; ++i) {
      const float x = -4.2f + 1.7f * static_cast<float>(i % 6) + 0.35f * static_cast<float>(i % 3);
      const float z = -0.6f + 2.3f * static_cast<float>(i / 6) + 0.3f * static_cast<float>(i % 4);
      const int id = put(ItemKind::Actor, "Actor " + std::to_string(i + 1), "", x, z, static_cast<float>(i * 77 % 360));
      host->GiveSoldier(id, 0x1001 + static_cast<uint64_t>(i));
    }
    for (int i = 0; i < 10; ++i) {
      const float side = i % 2 ? 7.5f : -7.5f, z = 1.0f + 6.5f * static_cast<float>(i / 2);
      put(ItemKind::Vehicle, "Car " + std::to_string(i + 1), i % 3 ? "Vehicles/Coupes & Sedans/asterope2/Asterope GZ" : "Vehicles/Sports/banshee/Banshee",
          i == 9 ? 6.0f : side, i == 9 ? 22.0f : z, i % 2 ? 8.0f : 175.0f);
    }
    const char* models[] = {"prop_am_table_wood_01a", "prop_am_chair_wood_02a", "prop_am_streetlight_02b", "prop_lab_microphone"};
    for (int i = 0; i < 20; ++i) {
      put(ItemKind::Prop, "Prop " + std::to_string(i + 1), i == 19 ? "prop_lab_container" : models[i % 4], -3.6f + 1.45f * static_cast<float>(i % 7), -3.2f + 0.85f * static_cast<float>(i / 7) + (i > 13 ? 11.0f : 0.0f),
          static_cast<float>(i * 47 % 360));
    }
    doc->EndGesture();
    doc->Select(selected);
    host->MarksChanged();
  }
  // "marks-late": "vehicle-drive" in a picture three frames late, with somebody who walks, one in the tank and one on its
  // roof, one who stands, a car that stands and a table. "marks-late-slow": and the film slows down to half its speed.
  if (state == "marks-late" || state == "marks-late-slow") {
    ApplyState("vehicle-drive", doc, host, editor);
    host->late_.frames = 3;
    host->props_ = host->perches_ = true;
    const float camera[3] = {-963.0f, 203.4f, 177.0f};
    std::copy(camera, camera + 3, host->view_.position);
    host->view_.yaw = host->view_.roll = 0;
    host->view_.pitch = -0.24f;
    const int selected = doc->selected_id();
    int tank = 0;
    for (const Item& item : doc->shot().items) tank = item.kind == ItemKind::Vehicle ? item.id : tank;
    const auto put = [&](ItemKind kind, const char* name, const char* kit, float x, float z) {
      const int id = doc->AddItem(kind, name, "lab-late", false);
      Item* item = doc->EditItem(id, "Add", "lab-late");
      item->kit = kit;
      item->position[0] = x;
      item->position[1] = 199.1f;
      item->position[2] = z;
      item->marked = kind == ItemKind::Actor;
      if (kind == ItemKind::Actor) host->GiveSoldier(id, 0x1001 + host->late_.goers.size());
      return id;
    };
    host->late_.goers[put(ItemKind::Actor, "Walker", "", -967.0f, 166.0f)] = {0, {-972.0f, 199.1f, 166.0f}, {0.024f, 0, -0.004f}};
    host->late_.goers[put(ItemKind::Actor, "Driver", "", -961.0f, 160.0f)] = {tank, {-0.4f, 0.5f, 0.3f}, {}};
    const int roof = put(ItemKind::Actor, "Rider", "", -961.0f, 160.0f);
    doc->EditItem(roof, "Add", "lab-late")->perch = tank;
    host->late_.goers[roof] = {tank, {0.2f, 2.3f, 0.6f}, {}};
    put(ItemKind::Actor, "Stander", "", -963.5f, 168.0f);
    put(ItemKind::Vehicle, "Parked", "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/TransportGround/Vehicle_Marauder_Enemy_SP_LightsOn",
        -969.0f, 160.0f);
    put(ItemKind::Prop, "Table", "prop_am_table_wood_01a", -961.0f, 169.0f);
    if (state == "marks-late-slow") {
      Shot* shot = doc->EditShot("Add", "lab-late");
      SetSpeedKey(&shot->speed_keys, 200, 1.0f, KeyEase::Ease);
      SetSpeedKey(&shot->speed_keys, 330, 0.5f, KeyEase::Ease);
    }
    doc->EndGesture();
    doc->Select(selected);
    host->MarksChanged();
    if (host->late_.frames > 0) editor->ChooseVehicle(0, 4, 0);
  }
  if (state == "prop-picker") {
    host->still_.can = true;
    editor->RunAction("add-prop");
  }
  // "overlays-none", "overlays-one", "overlays" and "overlays-many": the Look page of a film with 0, 1, 3 and 12 overlays.
  // "overlays-picked": the light leak of the three taken. "overlays-refused": the same where the graphics card makes nothing of them.
  if (state.rfind("overlays", 0) == 0) {
    struct Laid { OverlayKind kind; int look, first, frames; };
    const Laid three[] = {{OverlayKind::LightLeak, 1, 150, 210}, {OverlayKind::Dust, 0, 0, 0}, {OverlayKind::FilmBurn, 0, 380, 120}};
    const Laid twelve[] = {{OverlayKind::Paper, 0, 0, 0},       {OverlayKind::Dust, 1, 0, 300},      {OverlayKind::LightLeak, 0, 20, 160},
                           {OverlayKind::LightLeak, 2, 200, 180}, {OverlayKind::FilmBurn, 1, 90, 70}, {OverlayKind::Tape, 0, 300, 160},
                           {OverlayKind::Glitch, 0, 330, 24},    {OverlayKind::Glitch, 1, 420, 30},   {OverlayKind::Waves, 0, 230, 150},
                           {OverlayKind::Ink, 0, 470, 90},       {OverlayKind::Scope, 0, 520, 60},    {OverlayKind::FilmBurn, 2, 548, 50}};
    const auto lay = [&](const Laid* first, size_t count) {
      Shot* shot = doc->EditShot("Add overlay", "lab-overlays");
      for (const Laid* one = first; one < first + count; ++one) {
        const ReadyOverlayList looks = ReadyOverlays(one->kind);
        const ReadyOverlay& ready = looks.first[std::min(one->look, looks.count - 1)];
        Overlay overlay = NewOverlay(*shot, doc->film().fps, ready.look, ready.seconds, one->first);
        overlay.ready = ready.id;
        if (one->frames > 0) SetOverlaySpan(&overlay, one->first, one->first + one->frames);
        AddOverlay(shot, overlay);
      }
      doc->EndGesture();
    };
    if (state == "overlays-many") lay(twelve, std::size(twelve));
    else if (state != "overlays-none") lay(three, state == "overlays-one" ? 1 : std::size(three));
    if (state == "overlays-refused") host->overlay_problem_ = "Direct3D 12 gives no pipeline for them";
    editor->RunAction("page-look");
    if (state == "overlays-picked" || state == "overlays-refused") editor->ShowOverlay(1);
  }
  if (state == "vehicles-drag-turn") {
    Settings settings = host->GetSettings();
    settings.turn_follows_mouse = false;
    std::string ignored;
    host->SetSettings(settings, &ignored);
  }
  if (state == "vehicles-apart") {
    host->makes_ = true;
    host->lights_ = true;
  }
  if (state == "vehicle-walk") {
    // Actor 1 six metres ahead of the camera; the tank ten metres ahead and five to the right, its
    // length along the line of sight, clear of him.
    const int selected = doc->selected_id();
    const int actor = doc->AddItem(ItemKind::Actor, "Actor 1");
    host->GiveSoldier(actor, 0x1001);
    Item* placed = doc->EditItem(actor, "Place actor");
    placed->position[0] = -964.0f;
    placed->position[1] = 199.1f;
    placed->position[2] = 171.0f;
    placed->marked = true;
    const int tank_id = doc->AddItem(ItemKind::Vehicle, "M1 Abrams", "lab-vehicles", false);
    Item* tank = doc->EditItem(tank_id, "Add vehicle", "lab-vehicles");
    tank->kit = "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/CombatGround/Vehicle_Abrams_Team_SP";
    tank->detail = "Team";
    tank->position[0] = -958.0f;
    tank->position[1] = 199.1f;
    tank->position[2] = 167.0f;
    tank->heading = 0.0f;
    doc->EndGesture();
    doc->Select(selected);
    host->MarksChanged();
    editor->ShowPage(ui::DirectorUi::Page::Actor);
  }
  // Vehicles with drives (core/drive.h). "vehicle-drive": an M1 Abrams seventeen metres ahead, its nose
  // away from the camera, with a drive of three points from frame 60 (29 m: too short for it to reach its
  // speed); the playhead at 340, between its first and second points. "vehicle-drive-tool": the same, the
  // drive tool on for it. "vehicle-flight": a UH-60 with a flight of three points twenty metres up, the
  // camera looking a little up. "vehicle-drive-lanes": the tank and a Marauder with two drives, the second
  // 91 m long. "vehicle-drive-clash": the tank's drive runs into a UH-60
  // standing across its way, past Actor 1 on his mark. "vehicle-gun": an M2 gun, which never moves.
  if (state == "vehicle-drive" || state == "vehicle-drive-tool" || state == "vehicle-flight" ||
      state == "vehicle-drive-lanes" || state == "vehicle-drive-clash" || state == "vehicle-reaction" || state == "vehicle-gun" || state == "vehicle-cue") {
    const int selected = doc->selected_id();
    const auto add = [&](const char* name, const char* path, float x, float z, float heading) {
      const int id = doc->AddItem(ItemKind::Vehicle, name, "lab-vehicles", false);
      Item* item = doc->EditItem(id, "Add vehicle", "lab-vehicles");
      item->kit = std::string("Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/") + path;
      VehicleKind kind;
      if (ParseVehicleKind(item->kit, &kind)) item->detail = kind.version;
      item->position[0] = x;
      item->position[1] = 199.1f;
      item->position[2] = z;
      item->heading = heading;
      return id;
    };
    const auto drive = [&](int id, int start, std::vector<WalkPoint> points) {
      Item* item = doc->EditItem(id, "Add vehicle", "lab-vehicles");
      Drive one = NewDrive(DriveTimingOf(item->kit));
      one.start = start;
      one.points = std::move(points);
      item->drives.push_back(std::move(one));
    };
    if (state == "vehicle-drive" || state == "vehicle-drive-tool" || state == "vehicle-drive-lanes" || state == "vehicle-cue") {
      const int tank = add("M1 Abrams", "CombatGround/Vehicle_Abrams_Team_SP", -961.0f, 160.0f, 0.0f);
      drive(tank, 60, {{-961.0f, 199.1f, 150.0f}, {-956.0f, 199.1f, 141.0f}, {-950.0f, 199.1f, 134.0f}});
      // "vehicle-cue": an explosion on its lane (core/vehicle_cue.h), and a second one later.
      if (state == "vehicle-cue") {
        Item* item = doc->EditItem(tank, "Add an explosion", "lab-vehicles");
        item->cues = {{260, VehicleCueKind::Explode}, {420, VehicleCueKind::Explode}};
      }
    }
    if (state == "vehicle-drive-lanes") {
      const int car = add("Marauder", "TransportGround/Vehicle_Marauder_Enemy_SP_LightsOn", -975.0f, 150.0f, 90.0f);
      drive(car, 30, {{-985.0f, 199.1f, 150.0f}, {-990.0f, 199.1f, 140.0f}});
      // Long enough (91 m) that a car gets up to its speed and past it: its bar's end changes how fast it goes.
      drive(car, 400, {{-995.0f, 199.1f, 130.0f}, {-1000.0f, 199.1f, 50.0f}});
    }
    if (state == "vehicle-flight") {
      const int heli = add("UH-60 Black Hawk", "TransportAir/Vehicle_UH60_Enemy_SP", -961.0f, 160.0f, 0.0f);
      drive(heli, 60, {{-961.0f, 219.1f, 135.0f}, {-952.0f, 219.1f, 120.0f}, {-940.0f, 219.1f, 118.0f}});
      host->view_.pitch = 0.10f;
    }
    if (state == "vehicle-drive-clash" || state == "vehicle-reaction") {
      const int tank = add("M1 Abrams", "CombatGround/Vehicle_Abrams_Team_SP", -961.0f, 165.0f, 0.0f);
      drive(tank, 30, {{-961.0f, 199.1f, 150.0f}, {-961.0f, 199.1f, 125.0f}});
      if (state != "vehicle-reaction") add("UH-60 Black Hawk", "TransportAir/Vehicle_UH60_Enemy_SP", -961.0f, 135.0f, 90.0f);
      doc->EndGesture();
      const int actor = doc->AddItem(ItemKind::Actor, "Actor 1");
      host->GiveSoldier(actor, 0x1001);
      Item* placed = doc->EditItem(actor, "Place actor");
      placed->position[0] = -961.0f;
      placed->position[1] = 199.1f;
      placed->position[2] = 154.0f;
      placed->marked = true;
      host->MarksChanged();
      doc->SetPlayhead(0);
    }
    if (state == "vehicle-gun") add("M2 Browning", "Stationary/Vehicle_M2MG_Enemy_SP", -961.0f, 165.0f, 0.0f);
    // The film as long as its drives and two seconds more, as the editor makes it when they are drawn.
    int end = doc->shot().length;
    for (const Item& item : doc->shot().items) {
      if (item.kind == ItemKind::Vehicle) end = std::max(end, DrivesEnd(DriveBlocks(item, std::max(1, doc->film().fps))) + 120);
    }
    if (end > doc->shot().length) doc->EditShot("Add vehicle", "lab-vehicles")->length = end;
    doc->EndGesture();
    doc->Select(selected);
    if (state == "vehicle-drive" || state == "vehicle-drive-tool" || state == "vehicle-cue") doc->SetPlayhead(340);
    editor->RunAction("page-vehicle");
    if (state == "vehicle-drive-tool") editor->RunAction("draw-drive");
  }
  // "vehicle-city-picker": the city's picker, open (hundreds of models, a search, eight tabs).
  // "vehicle-city": a police Lowline of the city's on the Vehicle page.
  // "vehicle-city-boat": a boat of the city's on the Vehicle page (the city has drives for wheels only).
  // "take-question": "vehicle-city", where a drive recorded came back and asks Keep or Discard over the picture.
  if (state == "vehicle-city-picker" || state == "vehicle-city" || state == "vehicle-city-boat" || state == "take-question") {
    host->city_ = true;
  }
  // "record-question": Record pressed, its Hide or Show director question up (Settings ask, as they start).
  if (state == "record-question") editor->RunAction("record");
  // "player-view": a recording's Player view among the cameras, the director's own camera in the picture.
  // "phone-take": it is one recorded with a phone, in a film whose videos are of all of it.
  if (state == "player-view" || state == "phone-take") {
    const int selected = doc->selected_id();
    const int id = doc->AddItem(ItemKind::Camera, "Player view", "lab-player-view", false);
    Item* item = doc->EditItem(id, "Record", "lab-player-view");
    item->detail = "Recording 1";
    for (int i = 0; i < 3; ++i) {
      PlayedView view;
      view.frame = i * 60.0;
      view.position[0] = -961.0f + static_cast<float>(i);
      view.position[1] = 201.0f;
      view.position[2] = 150.0f;
      item->played.push_back(view);
    }
    if (state == "phone-take") {
      item->phone_seed = 1;
      doc->EditShot("Record", "lab-player-view")->capture_whole = true;
      host->video_.can = true;
    }
    doc->EndGesture();
    doc->Select(selected);
  }
  if (state == "vehicle-city-boat") {
    const int selected = doc->selected_id();
    const int id = doc->AddItem(ItemKind::Vehicle, "Como", "lab-vehicles", false);
    Item* item = doc->EditItem(id, "Add vehicle", "lab-vehicles");
    item->kit = "Vehicles/Boats/dinghy/Como";
    item->position[0] = -961.0f;
    item->position[1] = 199.1f;
    item->position[2] = 160.0f;
    item->heading = 90.0f;
    doc->EndGesture();
    doc->Select(selected);
    editor->RunAction("page-vehicle");
  }
  if (state == "vehicle-city-picker") editor->RunAction("add-vehicle");
  if (state == "vehicle-city" || state == "take-question") {
    const int selected = doc->selected_id();
    const int id = doc->AddItem(ItemKind::Vehicle, "Lowline", "lab-vehicles", false);
    Item* item = doc->EditItem(id, "Add vehicle", "lab-vehicles");
    item->kit = "Vehicles/Coupes & Sedans/lowline/Lowline/Police/0x25A217E7";
    item->detail = "Police";
    item->position[0] = -961.0f;
    item->position[1] = 199.1f;
    item->position[2] = 160.0f;
    item->heading = 90.0f;
    doc->EndGesture();
    doc->Select(selected);
    editor->RunAction("page-vehicle");
  }
  if (state == "take-question") host->Record(false);
  if (state == "vehicle-picker-many") host->more_tanks_ = true;
  if (state == "vehicle-picker" || state == "vehicle-picker-helis" || state == "vehicle-picker-many") {
    editor->RunAction("add-vehicle");
    if (state == "vehicle-picker") editor->ChooseVehicle(0, 4, 1);   // tanks by title: the M1 Abrams, its Enemy version
    if (state == "vehicle-picker-helis") editor->ChooseVehicle(1, 0, 0);
    if (state == "vehicle-picker-many") editor->ChooseVehicle(0, 0, 0);
  }
  // "vehicle-placing": the M1 Abrams chosen; `--script "wait; run place-vehicle; move x,y"` then
  // carries one (the picture is only known once a frame has been drawn).
  if (state == "vehicle-placing") editor->ChooseVehicle(0, 4, 0);
  if (state == "light-picking") editor->RunAction("add-light");
  if (state == "performance" || state == "performing" || state == "performance-timing") {
    // An actor with two performances on its track; in "performing", he plays one; in
    // "performance-timing" the first is picked, and the Actor page shows its timing.
    const int selected = doc->selected_id();
    const int first = doc->AddItem(ItemKind::Actor, "Actor 1");
    host->GiveSoldier(first, 0x1001);
    Item* actor = doc->EditItem(first, "Add performance");
    actor->clips.push_back({90, 96, "Animations/Glacier/Assets/3P/Traversal/Vault/A_3P_Vault_Low_01"});
    actor->clips.push_back({260, 190, "Animations/Glacier/Assets/3P/Idle/A_3P_Stand_Idle_01"});
    doc->Select(selected);
    doc->EndGesture();
    editor->RunAction("page-actor");
    if (state == "performing") host->performing_ = 0x1001;
    if (state == "performance-timing") editor->PickClip(first, 0);
  }
  // "actor-cast": Actor 1 played by a new soldier of a kind (Enemy Assault), on a mark in front of the
  // camera with two performances; Actor 2, a soldier of the level, beside him; the stand-in makes
  // soldiers, and the Actor page shows Actor 1. "actor-menu": and his own menu open in the middle of
  // the picture (ApplyLater; a right click on him opens it where it was). "actor-time": Move in time
  // open for him. "keep-pose": his first performance picked, the playhead in it, Keep a pose open.
  // "browser-shelf" and "browser-poses": the person's shelf (core/pose_shelf.h) with starred and recent
  // clips, one starred clip this level has not, and three poses: of a clip, of a level's cue, and of
  // the door's clip the level has not loaded (greyed, with why); the browser open on Favourites or Poses.
  // "actor-city": the same two, in the city: the Weapon row lists the city's weapons.
  // "actor-duo": the same two in the city, where two can do something together (the Together row).
  // "actor-city-seat": the same two in the city with a Banshee (two seats) and an Asterope (four) in the
  // film: the Actor page's Seat row. "actor-city-seat-refused": Actor 1 on a back seat the game says the
  // vehicle has not.
  const bool seats = state == "actor-city-seat" || state == "actor-city-seat-refused";
  const bool cast = state == "actor-cast" || state == "actor-city" || state == "actor-duo" || state == "actor-menu" || seats ||
                    state == "actor-time" || state == "actor-under" ||
                    state == "keep-pose" || state == "browser-shelf" || state == "browser-poses";
  if (cast) {
    host->makes_ = true;
    host->city_arms_ = state == "actor-city" || state == "actor-duo" || seats;
    host->city_seats_ = seats;
    host->duo_ = state == "actor-duo";
    const int selected = doc->selected_id();
    const int first = doc->AddItem(ItemKind::Actor, "Actor 1");
    const int second = doc->AddItem(ItemKind::Actor, "Actor 2");
    host->GiveSoldier(second, 0x1002);
    Item* aside = doc->EditItem(second, "Place actor");   // to the right of the picture, clear of Actor 1
    aside->position[0] = -961.2f;
    aside->position[1] = 199.1f;
    aside->position[2] = 172.0f;
    aside->marked = true;
    Item* placed = doc->EditItem(first, "Place actor");
    placed->position[0] = -964.0f;
    placed->position[1] = 199.1f;
    placed->position[2] = 171.0f;
    placed->marked = true;
    placed->kit = "Game/GlacierSP/Kits/Enemies/Assault/PDAISC_Enemy_Assault_SP_Build_Random";
    placed->clips.push_back({90, 96, "AI_3P_SP_Rifle_Alert_Stand_React_Explosion_From_Front_01"});
    placed->clips.push_back({260, 190, "AISE_M01_0310_Squad_Run_to_GearUp_Crate_Idle_Dash"});
    host->GiveSoldier(first, host->MadeNow(0, placed->position));
    if (seats) {
      host->city_ = true;
      const int banshee = doc->AddItem(ItemKind::Vehicle, "Banshee", {}, false);
      Item* car = doc->EditItem(banshee, "Add vehicle");
      car->kit = "Vehicles/Sports/banshee/Banshee";
      car->position[0] = -958.0f;
      car->position[1] = 199.1f;
      car->position[2] = 168.0f;
      const int asterope = doc->AddItem(ItemKind::Vehicle, "Asterope GZ", {}, false);
      car = doc->EditItem(asterope, "Add vehicle");
      car->kit = "Vehicles/Coupes & Sedans/asterope2/Asterope GZ";
      car->position[0] = -968.0f;
      car->position[1] = 199.1f;
      car->position[2] = 166.0f;
      if (state == "actor-city-seat-refused") {
        Item* rider = doc->EditItem(first, "Seat actor");
        rider->rides = asterope;
        rider->seat = 3;
        host->seat_problem_ = "The Asterope GZ has no such seat: Actor 1 stays on foot.";
      }
    }
    doc->Select(selected);
    doc->EndGesture();
    host->MarksChanged();
    host->view_.position[0] = -963.0f;
    host->view_.position[1] = 200.9f;
    host->view_.position[2] = 177.0f;
    host->view_.yaw = 0.15f;
    host->view_.pitch = -0.12f;
    host->view_.roll = 0.0f;
    editor->ShowPage(ui::DirectorUi::Page::Actor);
    if (state == "actor-under") {
      // Gestures on Actor 1's track from the film's start to its end, and the performances in the animation browser.
      const char* point = "Performances/Gestures/Make a point, angry, in front (Man) 1";
      const int half = doc->shot().length / 2;
      doc->EditItem(first, "Add performance")->clips = {{0, half, point}, {half, doc->shot().length - half, point}};
      doc->EndGesture();
      host->AddScenes({point, "Performances/Sitting and leaning/Lean back on a wall (Man)"});
      doc->Select(first);
    }
    if (state == "actor-time") editor->OpenActorTime(first);
    if (state == "keep-pose") {
      doc->SetPlayhead(120);
      editor->PickClip(first, 0);
      editor->OpenKeepPose();
    }
    if (state == "browser-shelf" || state == "browser-poses") {
      const std::string assets = "Animations/Glacier/Assets/";
      Settings settings = host->GetSettings();
      settings.shelf.favourites = {assets + "3P/Traversal/Vault/A_3P_Vault_High_01", assets + "3P/Gestures/A_3P_Gesture_Wave_01",
                                   assets + "3P/Gestures/A_3P_Gesture_Salute_01"};
      settings.shelf.recent = {assets + "3P/Gestures/A_3P_Gesture_Point_01", assets + "3P/Traversal/Vault/A_3P_Vault_Low_01",
                               assets + "3P/Idle/A_3P_Stand_Idle_01"};
      settings.shelf.poses = {{"Kneel and watch", assets + "3P/Idle/A_3P_Crouch_Idle_01", 30},
                              {"Braced", "AI_3P_SP_Rifle_Alert_Stand_React_Explosion_From_Front_01", 45},
                              {"Door half open", assets + "Props/Door/A_Door_Open_Push_01", 20}};
      std::string ignored;
      host->SetSettings(settings, &ignored);
      editor->OpenBrowser();
      editor->ShowShelf(state == "browser-poses" ? 2 : 0);
    }
  }
  // "actor-wardrobe": C Actor 1 (Item::custom) on a mark in front of the camera, in the first men's shoes of the
  // store, with its person made; the store open on Hoodies (wardrobe_ui.cpp). "actor-wardrobe-wearing": the store on
  // what it wears (the shoes of the film's list, and a T-shirt and hair of its own look). "actor-wardrobe-person": on
  // its person, with eight looks to step through and the city's people to choose from. "actor-wardrobe-unmade": on
  // Hoodies, its person not made yet (the stand-in makes none), so the host says why it cannot read what it wears.
  const bool unmade = state == "actor-wardrobe-unmade";
  if (state == "actor-wardrobe" || state == "actor-wardrobe-wearing" || state == "actor-wardrobe-person" || unmade) {
    host->makes_ = !unmade;
    host->dress_ = true;
    host->still_.can = true;
    host->outfits_ = 8;
    const int id = doc->AddItem(ItemKind::Actor, "C Actor 1");   // chosen: the Actor page shows it
    Item* placed = doc->EditItem(id, "Place actor");
    placed->position[0] = -964.0f;
    placed->position[1] = 199.1f;
    placed->position[2] = 171.0f;
    placed->marked = true;
    placed->custom = true;
    placed->kit = ui::kCustomActorModel;
    placed->outfit = 1;
    if (const WardrobePtr wardrobe = host->Wardrobe()) {
      if (const WardrobePiece* shoes = LabHost::MensPiece(*wardrobe, "Shoes")) placed->dress.push_back({shoes->item, shoes->pack});
      // The second hoodie the store lists for men is one the stand-in's game would not put on.
      if (const WardrobePiece* refused = LabHost::MensPiece(*wardrobe, "Hoodies", 1)) {
        host->given_up_.push_back(PieceKey(refused->item, refused->pack));
      }
    }
    if (!unmade) host->GiveSoldier(id, host->MadeAs(ui::kCustomActorKind, placed->position));
    doc->EndGesture();
    host->MarksChanged();
    host->view_.position[0] = -963.0f;
    host->view_.position[1] = 200.9f;
    host->view_.position[2] = 177.0f;
    host->view_.yaw = 0.15f;
    host->view_.pitch = -0.12f;
    host->view_.roll = 0.0f;
    editor->ShowPage(ui::DirectorUi::Page::Actor);
    editor->OpenWardrobe(id);
    editor->ShowWardrobeView(state == "actor-wardrobe-wearing" ? "wearing" : state == "actor-wardrobe-person" ? "person" : "Hoodies");
  }
  // "makes": the host makes soldiers, as the game does, and nothing is open yet. "makes-busy": it
  // is busy with soldiers of its own for the first frames, as the game is while it takes one away.
  if (state == "makes" || state == "makes-busy") host->makes_ = true;
  if (state == "makes-busy") host->busy_other_ = 8;
  if (state == "catalog" || state == "catalog-second" || state == "catalog-cast" || state == "catalog-preview" ||
      state == "catalog-list") {
    host->makes_ = true;
    if (state == "catalog-list") host->extras_ = 60;   // more than Select your actor has cards for: it is a list
    if (state == "catalog-cast") {
      // A film with three actors of two kinds already, and one kind the level cannot make just now:
      // the numbers in the cards' corners and the dimmed card.
      const int selected = doc->selected_id();
      const char* kits[] = {"Game/GlacierSP/Kits/Enemies/Assault/PDAISC_Enemy_Assault_SP_Build_Random",
                            "Game/GlacierSP/Kits/Enemies/Assault/PDAISC_Enemy_Assault_SP_Build_Random",
                            "Test/TestData/SP/Kits/PDAISC_Squad_Recon_Testrange"};
      for (int i = 0; i < 3; ++i) {
        const int actor = doc->AddItem(ItemKind::Actor, "Actor " + std::to_string(i + 1));
        doc->EditItem(actor, "Add actor")->kit = kits[i];
        host->GiveSoldier(actor, 0x1001 + static_cast<uint64_t>(i));
      }
      doc->Select(selected);
      doc->EndGesture();
      host->busy_kind_ = 11;
    }
    editor->RunAction("add-actor");
    if (state == "catalog-second") editor->RunAction("catalog-next");
  }
  if (state == "queue" || state == "queue-running" || state == "queue-one" || state == "queue-one-running") {
    // Five scenes: one made, one that could not be, three to come.
    host->video_.can = true;
    ExportSettings settings;
    settings.width = 1920;
    settings.height = 1080;
    settings.folder = "C:\\Users\\me\\Documents\\GTA6 Director\\Videos";
    std::string said;
    const char* names[] = {"SC_01_Street", "SC_02_Door", "SC_03_Close_up", "SC_04_Car_park", "SC_05_Rooftop_wide"};
    for (const char* name : names) {
      host->QueueFilms({std::string("Films/") + name + ".gta6film"}, settings, &said);
    }
    RenderQueue& queue = host->queue_.queue;
    queue.Finish(queue.jobs()[0].id, true, "87 frames, 3.6 s of video", "x", 74);
    queue.Finish(queue.jobs()[1].id, false, "A video needs a camera path: two keys at least, or choose Whole film.", "", 0);
    if (state.rfind("queue-one", 0) == 0) {
      queue.SetOneVideo(true, {});
      queue.SetCrossfade(queue.jobs()[3].id, 1.0);
    }
    if (state == "queue" || state == "queue-one") {
      editor->RunAction("render-queue");
    } else {
      host->QueueDo(ui::QueueAct::Run, 0, &said);
      host->queue_.number = 3;
      host->queue_.of = 5;
      host->queue_.step.clear();
      host->video_.busy = true;
      host->video_.frame = 31;
      host->video_.frames = 87;
      host->video_.seconds_left = 21;
    }
  }
  if (state == "video") {
    host->video_.can = true;
    host->video_.busy = true;
    host->video_.frame = 212;
    host->video_.frames = 541;
  }
  if (state == "still-settling" || state == "still-frames") {
    host->still_.can = host->still_.finer = host->still_.busy = true;
    host->still_.settling = state == "still-settling";
    host->still_.done = 30;
    host->still_.steps = 40;
  }
  if (state == "export-video-finer" || state == "export-video-lens") {
    // The Export video window of a host that averages several views a frame: Smoothing and Motion blur. Or with the
    // frames taken through a real lens, kept from the last export.
    host->video_.can = true;
    host->video_.finer = true;
    if (state == "export-video-lens") {
      Settings settings = host->GetSettings();
      settings.video.lens = 64;
      std::string ignored;
      host->SetSettings(settings, &ignored);
    }
    editor->RunAction("export-video");
  }
  // "export-video-overlays", "export-still-overlays": the two below in a film with an overlay that can be a layer and one that cannot.
  if (state == "export-video-overlays" || state == "export-still-overlays") {
    Shot* shot = doc->EditShot("Add overlay", "lab-overlays");
    for (const OverlayKind kind : {OverlayKind::LightLeak, OverlayKind::Glitch}) {
      const ReadyOverlay& ready = *ReadyOverlays(kind).first;
      Overlay overlay = NewOverlay(*shot, doc->film().fps, ready.look, ready.seconds, 0);
      overlay.ready = ready.id;
      AddOverlay(shot, overlay);
    }
    doc->EndGesture();
  }
  if (state == "export-video-layers" || state == "export-video-no-depth" || state == "export-video-overlays") {
    // The same, of a host that writes layers beside it, in a scene of two actors and a car.
    host->video_.can = host->video_.finer = host->video_.can_layer = true;
    if (state == "export-video-no-depth") host->video_.no_depth = "they need a game window from 16:10 to 32:9, as 1920 x 1080";
    const int selected = doc->selected_id();
    host->GiveSoldier(doc->AddItem(ItemKind::Actor, "Lead"), 0x1001);
    host->GiveSoldier(doc->AddItem(ItemKind::Actor, "Dancer in the back row"), 0x1002);
    doc->AddItem(ItemKind::Vehicle, "Car");
    doc->Select(selected);
    doc->EndGesture();
    Settings settings = host->GetSettings();
    settings.video.layers.green = settings.video.layers.clean = false;   // for once it is on: the tick is off
    settings.video.range = ExportRange::WholeFilm;
    std::string ignored;
    host->SetSettings(settings, &ignored);
    editor->RunAction("export-video");
  }
  if (state == "export-still-layers" || state == "export-still-no-depth" || state == "export-still-overlays") {
    // The same, of a host that writes layers beside it, in a scene of two actors and a car; there may be no depth to make
    // them of.
    host->still_.can = host->still_.finer = host->still_.can_layer = true;
    if (state == "export-still-no-depth") host->still_.no_depth = "they need a game window from 16:10 to 32:9, as 1920 x 1080";
    const int selected = doc->selected_id();
    host->GiveSoldier(doc->AddItem(ItemKind::Actor, "Lead"), 0x1001);
    host->GiveSoldier(doc->AddItem(ItemKind::Actor, "Dancer in the back row"), 0x1002);
    doc->AddItem(ItemKind::Vehicle, "Car");
    doc->Select(selected);
    doc->EndGesture();
    Settings settings = host->GetSettings();
    settings.still.layers.depth = settings.still.layers.matte = true;
    std::string ignored;
    host->SetSettings(settings, &ignored);
    editor->RunAction("export-still");
  }
  if (state == "still-partly") {
    // What the host says of a still that has not all of its layers.
    host->still_.can = host->still_.finer = host->still_.can_layer = host->still_.partly = true;
    host->still_.path = "Night street 2026-12-20 21-14-05.png";
    host->still_.note = "Saved the still " + host->still_.path + " in Documents\\GTA6 Director\\Stills (3840 x 2160, 16 bits a channel; it took "
                        "31.2 s), and beside it its clean plate. Not all its layers: no depth, green screen and matte: they need a game "
                        "window from 16:10 to 32:9, as 1920 x 1080.";
    ++host->still_.serial;
  }
  if (state == "export-still-finer") {
    // The Export still window of a host that joins a still from parts: Detail and Smoothing.
    host->still_.can = true;
    host->still_.supersample = true;
    host->still_.finer = true;
    editor->RunAction("export-still");
  }
  if (state == "browser") {
    editor->ShowPage(ui::DirectorUi::Page::Actor);
    editor->OpenBrowser("3P/Traversal", host->ClipEndingIn("A_3P_Vault_High_01"));
  }
  if (state == "browser-all" || state == "browser-scenes") {
    editor->ShowPage(ui::DirectorUi::Page::Actor);
    editor->OpenBrowser();
  }
  if (state == "browser-actor") {
    // An actor in the film, the browser open on a folder of clips that fit him, one chosen.
    const int selected = doc->selected_id();
    host->GiveSoldier(doc->AddItem(ItemKind::Actor, "Actor 1"), 0x1001);
    doc->Select(selected);
    doc->EndGesture();
    editor->ShowPage(ui::DirectorUi::Page::Actor);
    editor->OpenBrowser("3P/Traversal", host->ClipEndingIn("A_3P_Vault_High_01"));
  }
  if (state == "look-dof" || state == "look-dof-city") {
    // Depth of field switched on and its window open beside the page, as from its row's button.
    editor->ShowPage(ui::DirectorUi::Page::Look);
    host->Set(ui::Knob::LookDof, 1.0f);
    editor->OpenSettings(ui::Knob::LookDof);
  }
  // The "-opening" states: the page their window is opened from. OpenLate opens the window.
  if (state == "look-dof-opening") {
    editor->ShowPage(ui::DirectorUi::Page::Look);
    host->Set(ui::Knob::LookDof, 1.0f);
  }
  if (state == "browser-opening") editor->ShowPage(ui::DirectorUi::Page::Actor);
  if (state == "look-settings") {
    // Two effects' windows open at once; grain's was opened last, so it is in front.
    editor->ShowPage(ui::DirectorUi::Page::Look);
    host->Set(ui::Knob::LookVignette, 1.0f);
    editor->OpenSettings(ui::Knob::LookVignette);
    editor->OpenSettings(ui::Knob::LookGrain);
  }
  if (state == "look-grain") {
    // Film grain's window, its amount, size and colour set by hand.
    editor->ShowPage(ui::DirectorUi::Page::Look);
    host->Set(ui::Knob::LookGrainAmount, 6.0f);
    host->Set(ui::Knob::LookGrainSize, 1.5f);
    host->Set(ui::Knob::LookGrainSaturation, 40.0f);
    host->Set(ui::Knob::LookGrainHue, 200.0f);
    editor->OpenSettings(ui::Knob::LookGrain);
  }
  if (state == "frozen") {
    editor->ShowPage(ui::DirectorUi::Page::World);
    host->Set(ui::Knob::WorldFrozen, 1.0f);
  }
  if (state == "window-full") {
    // Full screen: the button between minimise and close takes the picture back into its window.
    host->window_ = true;
    host->window_now_.full_screen = true;
  }
  if (state == "window" || state == "window-resizing") {
    // In the game: the editor is the window, with its own buttons; the second state shows a
    // corner being dragged to 1600 x 900.
    host->window_ = true;
    if (state == "window-resizing") {
      host->window_now_.resizing = true;
      host->window_now_.resize_width = 1600;
      host->window_now_.resize_height = 900;
    }
  }
  if (state == "playing") {
    doc->SetPlayhead(60);
    doc->Play();
  }
  if (state == "palette") editor->OpenPalette("key");
  if (state == "shortcuts" || state == "shortcuts-pad") editor->ShowShortcuts(true);
  if (state == "shortcuts-pad" || state == "pad") host->pad_.connected = true;   // "pad": the status line's hints
  if (state == "shortcuts-changed") {
    // F12 opens the editor, the arrows fly, the roll to the left has no key, and U hides the panels.
    Settings settings = host->GetSettings();
    const auto set = [&settings](const char* id, int key) {
      gta6d::Chord chord;
      chord.key = key;
      settings.keys.Set(id, 0, chord);
    };
    set("free-camera", 0x7B);
    set("fly-forward", 0x26);
    set("fly-left", 0x25);
    set("fly-back", 0x28);
    set("fly-right", 0x27);
    set("picture-only", 'U');
    settings.keys.Clear("roll-left", 0);
    std::string ignored;
    host->SetSettings(settings, &ignored);
    editor->ShowShortcuts(true);
  }
  if (state == "settings" || state == "settings-capture" || state == "settings-changed") {
    if (state == "settings-changed") {
      // P pauses in place of N, and F5 plays the cinematic as well as F3.
      Settings settings = host->GetSettings();
      gta6d::Chord pause;
      pause.key = 'P';
      settings.keys.Set("pause", 0, pause);
      gta6d::Chord play;
      play.key = 0x74;
      settings.keys.Set("cinematic", 1, play);
      std::string ignored;
      host->SetSettings(settings, &ignored);
    }
    editor->OpenSettingsWindow(ui::DirectorUi::SettingsPage::Keys);
    if (state == "settings-capture") editor->CaptureKey("pause", 0);
  }
  // "settings-flight": how the camera flies, no controller there; "-pad": with one; "-drone": in the other layout.
  if (state.rfind("settings-flight", 0) == 0) {
    host->pad_.connected = state != "settings-flight";
    if (state == "settings-flight-drone") {
      Settings settings = host->GetSettings();
      settings.flight.pad.layout = PadLayout::Drone;
      std::string ignored;
      host->SetSettings(settings, &ignored);
    }
    editor->OpenSettingsWindow(ui::DirectorUi::SettingsPage::Flight);
  }
  if (state == "settings-editor") editor->OpenSettingsWindow(ui::DirectorUi::SettingsPage::Editor);
  if (state == "save-as") editor->RunAction("save-film-as");   // its Save button is in the accent
  if (state == "update-available" || state == "update-available-open" ||
      state == "scenes-5-missions" || state == "scenes-5-side-missions") {
    host->update_.available = true;
    host->update_.version = "0.3.1";
    host->update_.date = "Dec 30";
    host->update_.url = "https://github.com/Marayco/GTA6-Director/releases/latest";
    host->update_.notes = {
        "Eliminated multi-passenger vehicle jitter and cabin camera clipping.",
        "Added Story & Side Missions with Checkpoints and outfit continuity.",
        "2-9x smaller movement recordings with Lossless and Compact capture modes.",
        "Up to 10x faster exports, film open/save, and timeline playback."
    };
  }
  if (state == "update-available-open") {
    editor->OpenUpdatePopup();
  }
  if (state == "update-available" || state == "update-available-open" ||
      state == "scenes-5-missions" || state == "scenes-5-side-missions") {
    static const std::vector<MissionEntry> kMissions = ParseMissions(LoadTextResource(nullptr, L"MISSIONS"));
    host->missions_ = kMissions;
  }
  if (state.rfind("scenes-", 0) == 0) {
    const auto ends = [&state](std::string_view end) { return state.size() > end.size() && state.compare(state.size() - end.size(), end.size(), end) == 0; };
    host->files_late_ = ends("-late") ? 3 : 0;
    host->video_.can = true;
    if (ends("-phone-queue")) {
      host->video_.finer = true;
      Settings settings = host->GetSettings();
      settings.video.lens = 64;
      std::string ignored;
      host->SetSettings(settings, &ignored);
      Shot* shot = doc->EditShot("Phone overlay", "lab-phone");
      for (Item& item : shot->items) item.phone_overlay = item.kind == ItemKind::Camera;
      doc->EndGesture();
    }
    doc->MarkSaved();
    if (state == "scenes-5-missions") {
      editor->OpenMissionsView(MissionKind::Story, "m_ban_carte", 1);
    } else if (state == "scenes-5-side-missions") {
      editor->OpenMissionsView(MissionKind::Side, "csc_drt_mall", 0);
    } else {
      editor->RunAction(ends("-save") ? "save-film-as" : ends("-queue") ? "render-queue" : "open-film");
    }
  }
  // The camera's label switched off from the View menu before the editor's first frame, as an
  // action asked for by command runs: the settings it changes start from the host's, so an
  // accent given with --accent stays.
  if (state == "label-off") editor->RunAction("camera-label");
  if (state == "clean") editor->RunAction("picture-only");
  if (state == "collapsed") {
    editor->panels().left = false;
    editor->panels().right = false;
    editor->panels().timeline = false;
  }
  if (state == "toast") {
    doc->SetPlayhead(150);
    editor->RunAction("unkey");
  }
}

// After the editor's first frame, which measured where the picture is: "actor-menu" opens the
// actor's own menu in the middle of it.
void ApplyLater(const std::string& state, ui::DirectorUi* editor) {
  if (state == "actor-menu") editor->RunAction("actor-menu");
}

// The "-opening" states open their window one frame before the shot, which catches it as it pops
// out: depth of field's settings, the animation browser, Settings. False for any other state.
bool OpenLate(const std::string& state, LabHost* host, ui::DirectorUi* editor) {
  if (state == "look-dof-opening") {
    editor->OpenSettings(ui::Knob::LookDof);
  } else if (state == "browser-opening") {
    editor->OpenBrowser("3P/Traversal", host->ClipEndingIn("A_3P_Vault_High_01"));
  } else if (state == "settings-opening") {
    editor->OpenSettingsWindow(ui::DirectorUi::SettingsPage::Keys);
  } else {
    return false;
  }
  return true;
}

// The pointer's shape the editor asked for in its last frame, by the names the plugin's `ui state`
// gives them (plugin/native_cursor.cpp).
const char* CursorName(ImGuiMouseCursor cursor) {
  switch (cursor) {
    case ImGuiMouseCursor_None: return "none";
    case ImGuiMouseCursor_Arrow: return "arrow";
    case ImGuiMouseCursor_TextInput: return "text";
    case ImGuiMouseCursor_ResizeAll: return "move";
    case ImGuiMouseCursor_ResizeNS: return "resize-ns";
    case ImGuiMouseCursor_ResizeEW: return "resize-ew";
    case ImGuiMouseCursor_ResizeNESW: return "resize-nesw";
    case ImGuiMouseCursor_ResizeNWSE: return "resize-nwse";
    case ImGuiMouseCursor_Hand: return "hand";
    case ImGuiMouseCursor_NotAllowed: return "not-allowed";
    default: return "other";
  }
}

bool ParseOptions(int argc, wchar_t** argv, Options* options) {
  for (int i = 1; i < argc; ++i) {
    const std::wstring arg = argv[i];
    const bool has_value = i + 1 < argc;
    if (arg == L"--shot" && has_value) {
      options->shot = argv[++i];
    } else if (arg == L"--backdrop" && has_value) {
      options->backdrop = argv[++i];
    } else if (arg == L"--own-folder" && has_value) {
      options->own_folder = std::filesystem::path(argv[++i]).u8string();
    } else if (arg == L"--state" && has_value) {
      options->state.clear();
      options->state_set = true;
      for (const wchar_t c : std::wstring(argv[++i])) options->state.push_back(c < 128 ? static_cast<char>(c) : '?');
    } else if (arg == L"--size" && has_value) {
      if (swscanf_s(argv[++i], L"%dx%d", &options->width, &options->height) != 2) return false;
    } else if (arg == L"--scale" && has_value) {
      options->scale = static_cast<float>(_wtof(argv[++i]));
    } else if (arg == L"--dpi" && has_value) {
      const int dpi = _wtoi(argv[++i]);
      if (dpi < 48 || dpi > 480) return false;
      options->dpi = static_cast<unsigned>(dpi);
    } else if (arg == L"--hover" && has_value) {
      if (swscanf_s(argv[++i], L"%f,%f", &options->hover_x, &options->hover_y) != 2) return false;
      options->hover = true;
    } else if (arg == L"--click" && has_value) {
      if (swscanf_s(argv[++i], L"%f,%f", &options->click_x, &options->click_y) != 2) return false;
      options->click = true;
    } else if (arg == L"--script" && has_value) {
      // Steps apart by ';', each without the blanks around it.
      std::string step;
      const auto end_step = [&] {
        const size_t first = step.find_first_not_of(' ');
        const size_t last = step.find_last_not_of(' ');
        if (first != std::string::npos) options->script.push_back(step.substr(first, last - first + 1));
        step.clear();
      };
      for (const wchar_t c : std::wstring(argv[++i])) {
        if (c == L';') {
          end_step();
        } else {
          step.push_back(c < 128 ? static_cast<char>(c) : '?');
        }
      }
      end_step();
    } else if (arg == L"--settle" && has_value) {
      options->settle = static_cast<float>(_wtof(argv[++i]));
      if (!(options->settle >= 0 && options->settle <= 10)) return false;
    } else if (arg == L"--accent" && has_value) {
      std::string text;
      for (const wchar_t c : std::wstring(argv[++i])) text.push_back(c < 128 ? static_cast<char>(c) : '?');
      if (!ParseAccent(text, &options->accent)) return false;
      options->accent_given = true;
    } else {
      return false;
    }
  }
  return options->width >= 320 && options->height >= 240 && options->width <= 8192 && options->height <= 8192;
}

// `--put-lut <a .cube file> <a film's path>`: the file checked and copied beside that film as the editor does it, and
// nothing drawn (ui/luts.h).
int PutLutFor(const std::filesystem::path& file, const std::filesystem::path& film) {
  std::string name, error;
  const bool ok = ui::PutLut(file.u8string(), film.u8string(), &name, &error);
  std::printf("{\"ok\":%s,\"name\":\"%s\",\"error\":\"%s\"}\n", ok ? "true" : "false", protocol::Escape(name).c_str(),
              protocol::Escape(error).c_str());
  return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc == 4 && std::wstring_view(argv[1]) == L"--put-lut") return PutLutFor(argv[2], argv[3]);
  Options options;
  if (!ParseOptions(argc, argv, &options)) {
    std::fprintf(stderr,
                 "usage: gta6-ui-lab [--shot out.png] [--size WxH] [--scale S] [--dpi 96|120|144|...] [--state name]\n"
                 "                  [--backdrop picture.png] [--own-folder folder] [--hover x,y] [--click x,y]\n"
                 "                  [--script \"move x,y; down; up; wheel n; ctrl on|off; shift on|off; type <text>;\n"
                 "                             rdown; rup; run <action>; wait; scale n; key <letter, digit, f1 or delete>;\n"
                 "                             rename <file in Films> > <its new name>;\n"
                 "                             and the keys enter esc left right arrow-up arrow-down, each\n"
                 "                             key let go of with ' up' after its name\"]\n"
                 "                  [--accent RRGGBB or a name: amber lime cyan blue violet pink] [--settle seconds]\n"
                 "states: camera onkey eased update look look-city look-dof look-settings look-grain world world-ramp world-level\n"
                 "        world-level-stay world-level-refused actor browser browser-all browser-actor\n"
                 "        graph frozen window window-full window-resizing playing palette shortcuts shortcuts-changed clean\n"
                 "        collapsed empty toast\n"
                 "        settings settings-editor save-as label-off\n"
                 "        makes makes-busy catalog catalog-second catalog-cast catalog-preview\n"
                 "        actor-cast actor-city actor-mark-city actor-walk-city actor-menu actor-time keep-pose\n"
                 "        actor-wardrobe actor-wardrobe-wearing actor-wardrobe-person actor-wardrobe-unmade\n"
                 "        lights lights-empty light-picking lights-city lights-city-empty\n"
                 "        lights-spot lights-softbox lights-full lights-refused world-hours look-lut look-lut-missing\n"
                 "        lighting-page lighting-stage lighting-reflector lighting-flash lighting-ring lighting-softbox lighting-bulb\n"
                 "        lighting-six lighting-old lighting-behind lighting-near lighting-close lighting-mode lighting-empty\n"
                 "        lighting-placing lighting-missing\n"
                 "        browser-shelf browser-poses\n"
                 "        props props-missing prop-picker marks marks-late marks-late-slow\n"
                 "        overlays-none overlays-one overlays overlays-many overlays-picked overlays-refused\n"
                 "        export-video-overlays export-still-overlays\n"
                 "        look-dof-opening browser-opening settings-opening\n"
                 "        camera-watch camera-follow camera-eyes camera-rig-own camera-rig-empty\n"
                 "        camera-move camera-move-orbit camera-move-dolly-zoom camera-move-roll camera-move-follow\n"
                 "        camera-move-alone settings-flight settings-flight-pad settings-flight-drone shortcuts-pad pad\n");
    return 2;
  }
  const bool offscreen = !options.shot.empty();
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  // Said, or a test that fails here (twice in one run of the suite, 2026-12-21, little memory free) looks like a fault of
  // the editor's.
  if (const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); FAILED(com)) {
    std::fprintf(stderr, "cannot start COM (0x%08lx)\n", static_cast<unsigned long>(com));
    return 1;
  }

  WNDCLASSEXW cls{};
  cls.cbSize = sizeof(cls);
  cls.style = CS_CLASSDC;
  cls.lpfnWndProc = WindowProc;
  cls.hInstance = GetModuleHandleW(nullptr);
  cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  cls.lpszClassName = L"Gta6DirectorUiLab";
  RegisterClassExW(&cls);
  RECT frame{0, 0, 1600, 900};
  AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, FALSE);
  const HWND hwnd = CreateWindowExW(0, cls.lpszClassName, L"GTA6 Director UI lab", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                    CW_USEDEFAULT, frame.right - frame.left, frame.bottom - frame.top, nullptr, nullptr,
                                    cls.hInstance, nullptr);
  if (!hwnd) {
    std::fprintf(stderr, "cannot create the window (error %lu)\n", GetLastError());
    return 1;
  }

  if (!CreateDevice(hwnd, options.width, options.height, offscreen) || !CreatePicture(options)) {
    std::fprintf(stderr, "cannot create the Direct3D 11 device\n");
    return 1;
  }
  CreatePortraits();
  CreateVehiclePreviews();

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;   // the lab keeps no window state
  ImGui_ImplWin32_Init(hwnd);
  ImGui_ImplDX11_Init(g_gpu.device, g_gpu.context);
  if (offscreen) {
    // A script's Ctrl+C in a text field copies to a clipboard of the lab's own, never the person's.
    static std::string clipboard;
    io.SetClipboardTextFn = [](void*, const char* text) { clipboard = text ? text : ""; };
    io.GetClipboardTextFn = [](void*) { return clipboard.c_str(); };
  }

  Document document(GameFilm());
  LabHost host;
  host.film_ = &document;
  host.own_folder_ = options.own_folder;
  if (options.accent_given) {
    // As if chosen in Settings > Editor before the lab started.
    Settings settings = host.GetSettings();
    settings.accent = options.accent;
    std::string ignored;
    host.SetSettings(settings, &ignored);
  }
  host.offscreen_ = offscreen;
  std::unique_ptr<SampleScenes> scenes;
  if (int count = 0; sscanf_s(options.state.c_str(), "scenes-%d", &count) == 1) {
    int width = 960, height = 540;
    std::vector<uint8_t> pixels;
    if (options.backdrop.empty() || !LoadImageFile(options.backdrop, &pixels, &width, &height)) pixels = DrawStandIn(width, height);
    scenes = std::make_unique<SampleScenes>(count, document.film(), pixels, width, height);
    host.bin_ = scenes->home() + "\\Bin";
    // The second of them is open, or the one the test left there.
    const std::string open = scenes->film_path("Military/Night watch");
    if (FileExists(open)) {
      Film film = document.film();
      film.title = "Night watch";
      document = Document(film);
      document.SetFilePath(open);
      document.MarkSaved();
    }
  }
  if (options.state == "no-launcher") host.log_folder_ = "C:\\plugins\\gta6director";
  ui::DirectorUi editor(&document, &host);
  editor.SetRecordBoxes(true);

  float scale = 0;
  ui::Fonts fonts;
  const auto set_scale = [&](float wanted) {
    if (wanted == scale) return;
    scale = wanted;
    ImGui_ImplDX11_InvalidateDeviceObjects();
    io.Fonts->Clear();
    fonts = ui::LoadFonts(io, scale);
    editor.SetFonts(fonts);
    ui::ApplyStyle(scale);
  };

  const auto draw = [&](float width, float height, float dt) {
    ui::FrameInput input;
    input.width = width;
    input.height = height;
    input.scale = scale;
    input.dt = dt;
    static OverlayPreview overlays;
    if (host.overlay_problem_.empty()) {
      const OverlayLayers shown = OverlayLayersAt(document.shot(), document.time(), std::max(1, document.film().fps), 0);
      input.picture = static_cast<ImTextureID>(overlays.Draw(g_gpu.device, g_gpu.context, g_gpu.picture, shown));
    } else {
      input.picture = static_cast<ImTextureID>(g_gpu.picture);
    }
    // The game's frame has the shape of the game's window, so the stand-in takes the lab
    // window's: its middle, cut to that shape, never stretched.
    const float window_aspect = height > 0 ? width / height : 16.0f / 9.0f;
    input.picture_aspect = window_aspect;
    if (g_gpu.picture_aspect > window_aspect) {
      const float keep = window_aspect / g_gpu.picture_aspect;
      input.picture_uv0.x = (1.0f - keep) * 0.5f;
      input.picture_uv1.x = 1.0f - input.picture_uv0.x;
    } else if (g_gpu.picture_aspect > 0) {
      const float keep = g_gpu.picture_aspect / window_aspect;
      input.picture_uv0.y = (1.0f - keep) * 0.5f;
      input.picture_uv1.y = 1.0f - input.picture_uv0.y;
    }
    input.portraits = static_cast<ImTextureID>(g_gpu.portraits);
    input.vehicle_previews = static_cast<ImTextureID>(g_gpu.vehicle_previews);
    input.connected = false;
    input.link = "Stand-in picture, not the game";
    host.Tick();
    if (host.late_.frames > 0) {
      // As in the game: its tick moves the film on and puts everything there.
      input.own_clock = false;
      document.Advance(io.DeltaTime);
      host.late_.Keep(document, host.DriveTracksNow(document).get());
    }
    // "recording-room", "recording-shown-room": and the room for the bodies' movement runs out.
    const bool room = options.state == "recording-room" || options.state == "recording-shown-room";
    const std::string note = room ? "Body movement: about 40 s left" : "";
    if (options.state == "recording" || options.state == "recording-room") {
      // Record mode as the game shows it: the picture, and only the take's timer over it.
      ImGui::GetBackgroundDrawList()->AddImage(input.picture, ImVec2(0, 0), ImVec2(width, height), input.picture_uv0,
                                               input.picture_uv1);
      // The key that ends it, as Settings > Keys has it.
      ui::DrawRecordBadge(fonts, width, height, scale, 12.4, gta6d::ChordText(host.GetSettings().keys.Get("record")), note);
    } else {
      if (options.state == "recording-shown" || options.state == "recording-shown-room") {
        // Show director: the whole editor through the take, the timer over its picture.
        input.recording = true;
        input.recording_seconds = 12.4;
        input.recording_note = note;
        // The key that ends it as the plugin's overlay says (StopKey): Record's, else the free camera's.
        const Settings keyed = host.GetSettings();
        gta6d::Chord stop = keyed.keys.Get("record");
        if (stop.key == 0) stop = keyed.keys.Get("free-camera");
        input.recording_stop = stop.key != 0 ? gta6d::ChordText(stop) : std::string();
        input.link = "Recording: " + input.recording_stop + " ends it";
      }
      editor.Frame(input);
      host.late_.Hold(document, editor.marks());
    }
    if (host.TakeFly()) editor.ShowOnlyPicture(!editor.panels().clean);
    ImGui::Render();
    const float clear[4] = {0.047f, 0.047f, 0.047f, 1.0f};
    g_gpu.context->OMSetRenderTargets(1, &g_gpu.target, nullptr);
    g_gpu.context->ClearRenderTargetView(g_gpu.target, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
  };

  if (offscreen) {
    const float width = static_cast<float>(options.width);
    const float height = static_cast<float>(options.height);
    set_scale(options.scale > 0 ? options.scale : EditorScaleFor(options.dpi, host.interface_size(), width, height));
    ApplyState(options.state, &document, &host, &editor);
    // A few frames: scroll regions and popups take one to measure themselves. A script takes two
    // to begin with, one for each of its steps and three to come to rest.
    const bool scripted = !options.script.empty();
    constexpr int kWarmUp = 2;
    const int frames = scripted ? kWarmUp + static_cast<int>(options.script.size()) + 3 : 6;
    bool opened_late = false;
    bool script_failed = false;
    float next_scale = 0;   // a script's "scale": the editor's size from the frame after it on
    for (int i = 0; i < frames; ++i) {
      if (next_scale > 0) set_scale(next_scale);
      next_scale = 0;
      ImGui_ImplDX11_NewFrame();
      ImGui_ImplWin32_NewFrame();
      io.DisplaySize = ImVec2(width, height);
      // Long enough for a hovered control to show its tooltip; a script's steps are 50 ms apart,
      // so that two clicks of it are a double click.
      io.DeltaTime = scripted ? 0.05f : 0.1f;
      if (options.hover) io.AddMousePosEvent(options.hover_x, options.hover_y);
      if (options.click) {
        // Down in one frame and up in the next: a button acts on the release.
        io.AddMousePosEvent(options.click_x, options.click_y);
        if (i == 1) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (i == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
      }
      std::string run;
      if (scripted && i >= kWarmUp && i < kWarmUp + static_cast<int>(options.script.size())) {
        const std::string& step = options.script[static_cast<size_t>(i - kWarmUp)];
        float x = 0, y = 0;
        if (sscanf_s(step.c_str(), "move %f,%f", &x, &y) == 2) {
          io.AddMousePosEvent(x, y);
        } else if (step == "down" || step == "up") {
          io.AddMouseButtonEvent(ImGuiMouseButton_Left, step == "down");
        } else if (step == "rdown" || step == "rup") {
          io.AddMouseButtonEvent(ImGuiMouseButton_Right, step == "rdown");
        } else if (step == "ctrl on" || step == "ctrl off") {
          io.AddKeyEvent(ImGuiKey_ModCtrl, step == "ctrl on");
        } else if (step == "shift on" || step == "shift off") {
          io.AddKeyEvent(ImGuiKey_ModShift, step == "shift on");
        } else if (step == "alt on" || step == "alt off") {
          io.AddKeyEvent(ImGuiKey_ModAlt, step == "alt on");
        } else if (step.rfind("run ", 0) == 0) {
          run = step.substr(4);
        } else if (const size_t to = step.find(" > "); scenes && to != std::string::npos && step.rfind("rename ", 0) == 0) {
          std::error_code failed;
          const std::filesystem::path films = std::filesystem::u8path(scenes->home()) / "Films";
          const auto old_name = films / std::filesystem::u8path(step.substr(7, to - 7)), new_name = films / std::filesystem::u8path(step.substr(to + 3));
          // A folder in which something is just being read, by a virus scanner say, is not renamed at the first try.
          for (int tries = 0; tries < 40; ++tries) {
            std::filesystem::rename(old_name, new_name, failed);
            if (!failed || !std::filesystem::exists(old_name)) break;
            Sleep(50);
          }
          if (failed) std::fprintf(stderr, "not renamed: %s\n", step.c_str());
        } else if (step.rfind("type ", 0) == 0) {
          io.AddInputCharactersUTF8(step.c_str() + 5);
        } else if (step == "enter" || step == "enter up") {
          io.AddKeyEvent(ImGuiKey_Enter, step == "enter");
        } else if (step == "esc" || step == "esc up") {
          io.AddKeyEvent(ImGuiKey_Escape, step == "esc");
        } else if (step == "left" || step == "left up") {
          io.AddKeyEvent(ImGuiKey_LeftArrow, step == "left");
        } else if (step == "right" || step == "right up") {
          io.AddKeyEvent(ImGuiKey_RightArrow, step == "right");
        } else if (step == "arrow-up" || step == "arrow-up up") {
          io.AddKeyEvent(ImGuiKey_UpArrow, step == "arrow-up");
        } else if (step == "arrow-down" || step == "arrow-down up") {
          io.AddKeyEvent(ImGuiKey_DownArrow, step == "arrow-down");
        } else if (step.rfind("type ", 0) == 0) {
          // Text typed into the field that has the keyboard ("type scoop").
          io.AddInputCharactersUTF8(step.c_str() + 5);
        } else if (step.rfind("key ", 0) == 0) {
          // A key by its letter or digit, f1 to f12, delete or backspace: pressed, and let go of with " up" after it
          // ("key d", "key d up"); with "ctrl on" before it, Ctrl+D.
          std::string name = step.substr(4);
          const bool up = name.size() > 3 && name.compare(name.size() - 3, 3, " up") == 0;
          if (up) name.resize(name.size() - 3);
          ImGuiKey key = ImGuiKey_None;
          if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z') key = static_cast<ImGuiKey>(ImGuiKey_A + (name[0] - 'a'));
          if (name.size() == 1 && name[0] >= '0' && name[0] <= '9') key = static_cast<ImGuiKey>(ImGuiKey_0 + (name[0] - '0'));
          if (int f = 0; sscanf_s(name.c_str(), "f%d", &f) == 1 && f >= 1 && f <= 12) key = static_cast<ImGuiKey>(ImGuiKey_F1 + (f - 1));
          if (name == "tab") key = ImGuiKey_Tab;
          if (name == "delete") key = ImGuiKey_Delete;
          if (name == "home") key = ImGuiKey_Home;
          if (name == "end") key = ImGuiKey_End;
          if (name == "page-down") key = ImGuiKey_PageDown;
          if (name == "page-up") key = ImGuiKey_PageUp;
          if (name == "backspace") key = ImGuiKey_Backspace;
          if (key == ImGuiKey_None) {
            std::fprintf(stderr, "not a key of a script: %s\n", step.c_str());
            script_failed = true;
          } else {
            io.AddKeyEvent(key, !up);
          }
        } else if (int seek_to = 0; sscanf_s(step.c_str(), "seek %d", &seek_to) == 1) {
          document.SetPlayhead(seek_to);   // the playhead to a frame, as a click on the ruler puts it
        } else if (sscanf_s(step.c_str(), "wheel %f", &x) == 1) {
          io.AddMouseWheelEvent(0, x);
        } else if (sscanf_s(step.c_str(), "scale %f", &x) == 1 && x >= 0.5f && x <= 2.5f) {
          next_scale = x;
        } else if (step != "wait") {
          std::fprintf(stderr, "not a step of a script: %s\n", step.c_str());
          script_failed = true;
        }
      }
      ImGui::NewFrame();
      // An action of the editor, as its key or its menu runs it.
      if (!run.empty() && !editor.RunAction(run)) {
        std::fprintf(stderr, "not an action of the editor: %s\n", run.c_str());
        script_failed = true;
      }
      if (i == 1) ApplyLater(options.state, &editor);
      // "page-change": the Look page is chosen one frame before the shot and caught on its way
      // in, 60 ms later: the page fading up and the tab's raised face between the two tabs.
      const bool page_change = options.state == "page-change";
      if (page_change && i == 4) editor.ShowPage(ui::DirectorUi::Page::Look);
      // The "-opening" states: the window opens one frame before the shot and is caught 30 ms
      // later, a sixth of the way through its opening: smaller and faint, growing.
      if (i == 4) opened_late = OpenLate(options.state, &host, &editor);
      // Half a second once, so that what moves has come to rest in the shot: at the end of a script.
      const float settle = scripted ? (i == frames - 1 ? options.settle : 0.0f) : i == 3 ? 0.5f : 0.0f;
      draw(width, height, (page_change && i == 5) ? 0.06f : (opened_late && i == 5) ? 0.03f : settle);
    }
    if (script_failed) return 2;
    D3D11_TEXTURE2D_DESC desc{};
    g_gpu.offscreen->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D* staging = nullptr;
    int result = 1;
    if (SUCCEEDED(g_gpu.device->CreateTexture2D(&desc, nullptr, &staging))) {
      g_gpu.context->CopyResource(staging, g_gpu.offscreen);
      D3D11_MAPPED_SUBRESOURCE mapped{};
      if (SUCCEEDED(g_gpu.context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
        std::vector<uint8_t> bgra(static_cast<size_t>(options.width) * options.height * 4);
        for (int y = 0; y < options.height; ++y) {
          const uint8_t* source = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch;
          uint8_t* target = &bgra[static_cast<size_t>(y) * options.width * 4];
          for (int x = 0; x < options.width; ++x) {
            target[x * 4 + 0] = source[x * 4 + 2];
            target[x * 4 + 1] = source[x * 4 + 1];
            target[x * 4 + 2] = source[x * 4 + 0];
            target[x * 4 + 3] = 255;
          }
        }
        g_gpu.context->Unmap(staging, 0);
        if (SavePng(options.shot, bgra.data(), options.width, options.height, options.width * 4)) {
          // The settings as the host holds them after the shot, as the plugin's file would.
          const Settings kept = host.GetSettings();
          // The film as the shot left it: where the playhead is, the keys of the camera in use
          // with how each is come to, and which of them are picked.
          std::string keys, eases, picked;
          // And the actor it works with (core/camera_rig.h): how, whom, and how many of its keys are
          // marked with where he was.
          std::string rig = "own";
          int subject = 0;
          int anchored = 0;
          if (const Item* camera = document.selected(); camera && camera->kind == ItemKind::Camera) {
            for (size_t k = 0; k < camera->keys.size(); ++k) {
              keys += (k ? "," : "") + std::to_string(camera->keys[k]);
              const KeyEase ease = k < camera->views.size() ? camera->views[k].ease : KeyEase::Smooth;
              eases += std::string(k ? "," : "") + "\"" + KeyEaseName(ease) + "\"";
            }
            rig = CameraRigName(camera->rig);
            subject = camera->subject;
            for (const CameraView& view : camera->views) anchored += view.anchored ? 1 : 0;
          }
          for (size_t k = 0; k < editor.key_picks().frames.size(); ++k) {
            picked += (k ? "," : "") + std::to_string(editor.key_picks().frames[k]);
          }
          // And its actors, with what the editor and the stand-in for the game are doing about a
          // new one: the catalog, the booth, the soldiers made, what an undo and a redo would do.
          const auto flag = [](bool on) { return on ? "true" : "false"; };
          // The outfit of each actor of the film, in the film's order.
          std::string outfits;
          for (const Item& item : document.shot().items) {
            if (item.kind == ItemKind::Actor) outfits += (outfits.empty() ? "" : ",") + std::to_string(item.outfit);
          }
          // Where things stood in the last frame, as x, y, width and height in pixels.
          const auto place = [](const Rect& r) {
            char text[96];
            std::snprintf(text, sizeof text, "[%.1f,%.1f,%.1f,%.1f]", static_cast<double>(r.x), static_cast<double>(r.y),
                          static_cast<double>(r.w), static_cast<double>(r.h));
            return std::string(text);
          };
          // The panels as the last frame laid them out, the sizes the person's drags kept (in units,
          // 0 for the layout's own), the DPI the scale came from and the pointer's shape.
          const Layout& laid = editor.layout();
          char sizes[96];
          std::snprintf(sizes, sizeof sizes, "[%.0f,%.0f,%.0f]", static_cast<double>(kept.panels.left),
                        static_cast<double>(kept.panels.right), static_cast<double>(kept.panels.timeline));
          // The places starred, as the settings keep them.
          std::string place_stars;
          for (const std::string& name : kept.place_stars) place_stars += (place_stars.empty() ? "\"" : ",\"") + name + "\"";
          // The name of the first place Go to a place lists (the presets, then the starred), "" for none.
          std::string first_place;
          if (!editor.places_rows().empty()) {
            const size_t at = static_cast<size_t>(editor.places_rows().front());
            if (at < editor.places().size()) first_place = editor.places()[at].name;
          }
          // The kit of the first one Select your actor lists (the starred come first), "" for none.
          std::string first_listed;
          if (!editor.catalog_rows().empty()) {
            const std::vector<ui::SoldierKind> listed = host.SoldierKinds();
            const size_t at = static_cast<size_t>(editor.catalog_rows().front());
            if (at < listed.size()) first_listed = listed[at].kit;
          }
          int cameras = 0;
          for (const Item& item : document.shot().items) cameras += item.kind == ItemKind::Camera ? 1 : 0;
          // The store of a C Actor (wardrobe_ui.cpp): the garment chosen in it, by name.
          std::string garment_name;
          if (const WardrobePtr wardrobe = host.Wardrobe(); wardrobe && editor.wardrobe_garment() >= 0 &&
                                                            static_cast<size_t>(editor.wardrobe_garment()) < wardrobe->garments.size()) {
            garment_name = wardrobe->garments[static_cast<size_t>(editor.wardrobe_garment())].name;
          }
          const std::string panels = ",\"dpi\":" + std::to_string(options.dpi) + ",\"cameras\":" + std::to_string(cameras) +
                                     ",\"panel_sizes\":" + sizes +
                                     ",\"outliner_at\":" + place(laid.left) + ",\"properties_at\":" + place(laid.right) +
                                     ",\"timeline_at\":" + place(laid.timeline) + ",\"picture_at\":" + place(laid.picture) +
                                     ",\"top_at\":" + place(laid.top) + ",\"cursor\":\"" + CursorName(ImGui::GetMouseCursor()) +
                                     "\",\"catalog_listed\":" + std::to_string(editor.catalog_listed()) +
                                     ",\"catalog_search\":\"" + editor.catalog_search() + "\"" +
                                     ",\"catalog_starred\":" + std::to_string(editor.catalog_starred()) +
                                     ",\"catalog_first\":\"" + first_listed + "\"" +
                                     ",\"catalog_group\":\"" + protocol::Escape(editor.catalog_group()) + "\"" +
                                     ",\"catalog_filter_at\":" + place(editor.catalog_filter_rect()) +
                                     ",\"vehicle_category\":\"" + protocol::Escape(editor.vehicle_category()) + "\"" +
                                     ",\"actor_tab_tint\":" + std::to_string(editor.TabTint(false)) +
                                     ",\"vehicle_tab_tint\":" + std::to_string(editor.TabTint(true)) +
                                     ",\"places_open\":" + (editor.places_open() ? "true" : "false") +
                                     ",\"places_listed\":" + std::to_string(editor.places_rows().size()) +
                                     ",\"places_first\":\"" + first_place + "\"" +
                                     ",\"places_button_at\":" + place(editor.places_button()) +
                                     ",\"travelled\":\"" + host.travelled_ + "\"" +
                                     ",\"place_stars\":[" + place_stars + "]" +
                                     ",\"outfit_at\":" + place(editor.outfit_list()) +
                                     ",\"performing\":" + std::to_string(host.performing_) + ",\"duo\":" + host.DuoJson() +
                                     ",\"own_outfit\":" + std::to_string(host.own_outfit_) + ",\"outfits\":[" + outfits + "]" +
                                     ",\"record_question\":" + (editor.record_question_open() ? "true" : "false") +
                                     ",\"record_shown\":" + (host.record_shown_ ? "true" : "false") +
                                     ",\"stars_kept\":" + std::to_string(host.stars_kept_) +
                                     ",\"ignore_while_recording\":" + flag(kept.ignore_while_recording) +
                                     ",\"record_director\":\"" +
                                     (kept.record_director == RecordDirector::Show   ? "show"
                                      : kept.record_director == RecordDirector::Hide ? "hide"
                                                                                       : "ask") +
                                     "\"" + ",\"take_asking\":" + (host.TakeState().asking ? "true" : "false") +
                                     ",\"take_name\":\"" + protocol::Escape(host.TakeState().name) + "\"" +
                                     ",\"take_answered\":\"" + host.answered_ + "\"" +
                                     ",\"looking_through\":" + (document.looking_through() ? "true" : "false") +
                                     ",\"selected\":" + std::to_string(document.selected_id()) +
                                     ",\"wardrobe_open\":" + (editor.wardrobe_open() ? "true" : "false") +
                                     ",\"wardrobe_item\":" + std::to_string(editor.wardrobe_item()) +
                                     ",\"wardrobe_view\":\"" + protocol::Escape(editor.wardrobe_view()) + "\"" +
                                     ",\"wardrobe_listed\":" + std::to_string(editor.wardrobe_listed()) +
                                     ",\"wardrobe_garment\":" + std::to_string(editor.wardrobe_garment()) +
                                     ",\"wardrobe_garment_name\":\"" + protocol::Escape(garment_name) + "\"" +
                                     ",\"wardrobe_search\":\"" + protocol::Escape(editor.wardrobe_search()) + "\"" +
                                     ",\"wardrobe_note\":\"" + protocol::Escape(editor.wardrobe_note()) + "\"" +
                                     ",\"frame_view\":\"" + host.framed_ + "\"" + ",\"frame_across\":" + std::to_string(host.framed_across_) + ",\"store\":" + (host.at_store_ ? "true" : "false");
          std::printf("{\"ok\":true,\"width\":%d,\"height\":%d,\"scale\":%.2f,\"state\":\"%s\",\"accent\":\"%s\","
                      "\"camera_label\":%s,\"interface_size\":%.2f,\"playhead\":%d,\"length\":%d,\"playing\":%s,\"cinematic\":%s,\"frozen\":%s,\"film_frozen\":%.1f,"
                      "\"keys\":[%s],\"eases\":[%s],\"picked\":[%s],\"can_undo\":%s,\"can_redo\":%s,"
                      "\"undo\":\"%s\",\"redo\":\"%s\",\"actors\":[%s],\"placing\":%s,\"catalog\":%s,\"chosen\":%d,"
                      "\"catalog_at\":%s,\"cards_at\":%s,\"chosen_at\":%s,\"status_at\":%s,"
                      "\"made\":%d,"
                      "\"mission_at\":%s,\"hold_mission\":%s,\"monitor_at\":%s,\"said\":\"%s\",\"played\":\"%s\","
                      "\"clip_speed_at\":%s,\"clip_reverse_at\":%s,\"clip_in_at\":%s,\"clip_hold_at\":%s,\"clip_fit_at\":%s,"
                      "\"record_take_at\":%s,\"took_for\":%d,\"recorded\":%s,"
                      "\"perform_at\":%s,"
                      "\"vehicles\":[%s],\"shown_vehicle\":%d,\"vehicle_following\":%s,\"placing_vehicle\":%d,"
                      "\"vehicle_picker\":%s,\"vehicle_model\":%d,\"vehicle_models_at\":%s,\"vehicle_models_scroll\":%.1f,"
                      "\"vehicle_search\":\"%s\",\"vehicle_tab\":%d,\"vehicle_listed\":%d,\"vehicle_picker_at\":%s,"
                      "\"rig\":\"%s\",\"subject\":%d,\"anchored\":%d,\"rig_mode_at\":%s,\"rig_actor_at\":%s,"
                      "\"rig_list_at\":%s%s,",
                      options.width, options.height, static_cast<double>(scale), options.state.c_str(),
                      AccentText(kept.accent).c_str(), kept.camera_label ? "true" : "false",
                      static_cast<double>(kept.interface_size), document.playhead(), document.shot().length,
                      flag(document.playing()), flag(document.cinematic()), flag(host.Get(ui::Knob::WorldFrozen) > 0.5f),
                      document.frozen() ? document.frozen_at() : -1.0,
                      keys.c_str(), eases.c_str(), picked.c_str(), flag(document.CanUndo()), flag(document.CanRedo()),
                      document.UndoLabel().c_str(), document.RedoLabel().c_str(), host.ActorsJson().c_str(),
                      flag(editor.placing()), flag(editor.catalog_open()), editor.catalog_index(),
                      place(editor.catalog_rect()).c_str(), place(editor.catalog_cards()).c_str(),
                      place(editor.catalog_chosen()).c_str(), place(editor.layout().status).c_str(),
                      static_cast<int>(host.made()),
                      place(editor.mission_button()).c_str(),
                      flag(host.GetSettings().hold_mission),
                      place(editor.monitor()).c_str(), protocol::Escape(editor.last_notice()).c_str(),
                      protocol::Escape(host.played_clip_).c_str(), place(editor.clip_timing().speed).c_str(),
                      place(editor.clip_timing().reverse).c_str(), place(editor.clip_timing().in).c_str(),
                      place(editor.clip_timing().hold).c_str(), place(editor.clip_timing().fit).c_str(),
                      place(editor.record_take_button()).c_str(), host.took_for_, flag(host.Recorded()),
                      place(editor.perform_title()).c_str(),
                      host.VehiclesJson(editor).c_str(), editor.shown_vehicle(), flag(editor.vehicle_following()),
                      editor.placing_vehicle(), flag(editor.vehicle_picker_open()), editor.vehicle_model(),
                      place(editor.vehicle_models()).c_str(), static_cast<double>(editor.vehicle_models_scroll()),
                      protocol::Escape(editor.vehicle_search()).c_str(), editor.vehicle_tab(),
                      editor.vehicle_picker_open() ? editor.vehicle_listed() : 0, place(editor.vehicle_picker()).c_str(),
                      rig.c_str(), subject, anchored, place(editor.rig_mode_well()).c_str(),
                      place(editor.rig_actor_box()).c_str(), place(editor.rig_actor_list()).c_str(), panels.c_str());
          // The actor's own menu and its small windows, the performances copied and the run picked, the
          // shelf as the settings keep it, and where the controls named in DirectorUi::boxes stood.
          const auto strings = [](const std::vector<std::string>& list) {
            std::string out;
            for (const std::string& one : list) out += (out.empty() ? "\"" : ",\"") + protocol::Escape(one) + "\"";
            return "[" + out + "]";
          };
          std::string poses;
          for (const Pose& pose : kept.shelf.poses) {
            poses += std::string(poses.empty() ? "" : ",") + "{\"name\":\"" + protocol::Escape(pose.name) + "\",\"clip\":\"" +
                     protocol::Escape(pose.clip) + "\",\"moment\":" + std::to_string(pose.moment) + "}";
          }
          std::string props;
          for (const Item& item : document.shot().items) {
            if (item.kind != ItemKind::Prop) continue;
            char one[256];
            std::snprintf(one, sizeof one, "\"x\":%.3f,\"y\":%.3f,\"z\":%.3f,\"heading\":%.2f,\"tilt\":%.2f,\"lean\":%.2f,\"hidden\":%s,\"solid\":%s}",
                          static_cast<double>(item.position[0]), static_cast<double>(item.position[1]), static_cast<double>(item.position[2]),
                          static_cast<double>(item.heading), static_cast<double>(item.tilt[0]), static_cast<double>(item.tilt[1]),
                          flag(item.hidden), flag(item.solid));
            props += std::string(props.empty() ? "" : ",") + "{\"id\":" + std::to_string(item.id) + ",\"name\":\"" +
                     protocol::Escape(item.name) + "\",\"model\":\"" + protocol::Escape(item.kit) + "\"," + one;
          }
          std::string boxes;
          for (const auto& [name, rect] : editor.boxes()) {
            boxes += (boxes.empty() ? "\"" : ",\"") + protocol::Escape(name) + "\":" + place(rect);
          }
          // The film's lights: what each is, and what the film has it as at the playhead.
          std::string lights;
          for (const Item& item : document.shot().items) {
            if (item.kind != ItemKind::Light) continue;
            std::string light_keys;
            for (size_t i = 0; i < item.keys.size(); ++i) {
              light_keys += std::string(i ? "," : "") + "[" + std::to_string(item.keys[i]) + "," +
                            (i < item.switches.size() && item.switches[i] == 0 ? "0" : "1") + "]";
            }
            char numbers[200];
            std::snprintf(numbers, sizeof numbers, "\"at\":[%.3f,%.3f,%.3f],\"colour\":\"%06X\",\"bright\":%.3f,\"reach\":%.2f",
                          static_cast<double>(item.position[0]), static_cast<double>(item.position[1]),
                          static_cast<double>(item.position[2]), static_cast<unsigned>(item.light_colour & 0xFFFFFFu),
                          static_cast<double>(item.light_bright), static_cast<double>(item.light_reach));
            char more[400];
            const LightPresetInfo* preset = LightPresetOf(item.light_preset);
            const HueSat hue = LightHueSat(item, item.light_colour);
            std::snprintf(more, sizeof more, ",\"shape\":%d,\"follow\":%d,\"turns\":%s,\"target\":%d,\"turn\":%.2f,\"tilt\":%.2f,\"cone\":%.1f"
                          ",\"preset\":\"%s\",\"inner\":%.1f,\"size\":[%.2f,%.2f],\"rotate\":%.1f,\"hue\":%.1f,\"saturation\":%.3f",
                          static_cast<int>(item.light_shape), item.light_follow, flag(item.light_turns), item.light_target,
                          static_cast<double>(item.light_yaw), static_cast<double>(item.light_pitch), static_cast<double>(item.light_cone),
                          preset ? preset->word : "", static_cast<double>(InnerAngle(item)), static_cast<double>(item.light_width),
                          static_cast<double>(item.light_height), static_cast<double>(item.light_roll), static_cast<double>(hue.hue),
                          static_cast<double>(hue.saturation));
            lights += std::string(lights.empty() ? "" : ",") + "{\"id\":" + std::to_string(item.id) + ",\"name\":\"" +
                      protocol::Escape(item.name) + "\",\"kind\":\"" + LightKindName(item.light) + "\"," + numbers + more +
                      ",\"hidden\":" + flag(item.hidden) + ",\"on\":" + flag(OwnLightOn(item, document.playhead())) +
                      ",\"keys\":[" + light_keys + "]";
            // What of it changes over the film: each value's keys, and the light as they make it at the playhead.
            for (int value = 0; value < kLightValueCount; ++value) {
              std::string value_keys;
              for (const LookKey& key : LightKeysOf(item, static_cast<LightValue>(value))) {
                char one[48];
                std::snprintf(one, sizeof(one), "%s[%d,%.3f]", value_keys.empty() ? "" : ",", key.frame, static_cast<double>(key.value));
                value_keys += one;
              }
              lights += std::string(",\"") + LightValueName(static_cast<LightValue>(value)) + "_keys\":[" + value_keys + "]";
            }
            char now_text[120];
            std::snprintf(now_text, sizeof now_text, ",\"now\":{\"colour\":\"%06X\",\"bright\":%.3f,\"reach\":%.2f}}",
                          static_cast<unsigned>(LightColourAt(item, document.time())), static_cast<double>(LightBrightAt(item, document.time())),
                          static_cast<double>(LightReachAt(item, document.time())));
            lights += now_text;
          }
          std::printf("\"lights\":[%s],", lights.c_str());
          // The overlays as a film's file has them, with their keys; the one taken; and those drawn at the playhead.
          json::Value overlays = json::Value::Array();
          for (const Overlay& one : document.shot().overlays) {
            json::Value value = OverlayToJson(one);
            json::Value amounts = json::Value::Array();
            for (const LookKey& key : one.amount_keys) {
              json::Value pair = json::Value::Array();
              pair.Push(json::Value::Number(key.frame));
              pair.Push(json::Value::Number(key.value));
              amounts.Push(std::move(pair));
            }
            value.Set("keys", std::move(amounts));
            overlays.Push(std::move(value));
          }
          std::printf("\"overlays\":%s,\"overlay_taken\":%d,\"overlays_drawn\":%d,", json::WriteLine(overlays).c_str(), editor.shown_overlay(),
                      OverlayLayersAt(document.shot(), document.time(), std::max(1, document.film().fps), 0).count);
          // The game's notices: whether one is up, how often the editor asked for its answer, how many went.
          std::printf("\"notice_up\":%s,\"notice_asks\":%d,\"notices_answered\":%d,\"answer_notices\":%s,",
                      flag(host.notice_up_), host.notice_asks_, static_cast<int>(host.notices_answered_),
                      flag(host.GetSettings().answer_notices));
          // The look's keys, by channel: each a frame and its value.
          std::string look_keys;
          for (int i = 0; i < kLookChannelCount; ++i) {
            const LookChannel channel = static_cast<LookChannel>(i);
            std::string channel_keys;
            for (const LookKey& key : LookKeysOf(document.shot(), channel)) {
              char one[48];
              std::snprintf(one, sizeof(one), "%s[%d,%.3f]", channel_keys.empty() ? "" : ",", key.frame, static_cast<double>(key.value));
              channel_keys += one;
            }
            look_keys += std::string(look_keys.empty() ? "\"" : ",\"") + LookChannelName(channel) + "\":[" + channel_keys + "]";
          }
          std::printf("\"capture\":[%d,%d],", document.shot().capture_in, document.shot().capture_out);
          std::printf("\"hour\":%.3f,\"film_hour\":%.3f,\"lut\":\"%s\",", static_cast<double>(host.Get(ui::Knob::WorldHour)),
                      static_cast<double>(document.film().world.hour), protocol::Escape(document.film().look.lut).c_str());
          std::printf("\"look_keys\":{%s},\"focus_shown\":%s,", look_keys.c_str(), host.FocusShown() ? "true" : "false");
          std::printf("\"dof_blur\":%.4f,\"blur_amount\":%.4f,", static_cast<double>(host.Get(ui::Knob::LookDofBlur)),
                      static_cast<double>(document.shot().blur_amount));
          std::printf("\"diagnostic\":\"%s\",", protocol::Escape(host.diagnostic_).c_str());
          // The Look page's values that a preset sets.
          std::printf("\"look\":{\"vignette\":%.3f,\"vignette_amount\":%.3f,\"grain\":%.3f,\"grain_amount\":%.3f,"
                      "\"grain_size\":%.3f,\"sharpness\":%.3f},",
                      static_cast<double>(host.Get(ui::Knob::LookVignette)), static_cast<double>(host.Get(ui::Knob::LookVignetteAmount)),
                      static_cast<double>(host.Get(ui::Knob::LookGrain)), static_cast<double>(host.Get(ui::Knob::LookGrainAmount)),
                      static_cast<double>(host.Get(ui::Knob::LookGrainSize)), static_cast<double>(host.Get(ui::Knob::LookSharpness)));
          // Where the last press on a vehicle took it on the ground.
          const float* grab = editor.vehicle_grab();
          std::printf("\"vehicle_grab\":[%.3f,%.3f,%.3f],", static_cast<double>(grab[0]), static_cast<double>(grab[1]),
                      static_cast<double>(grab[2]));
          // The drive tool's vehicle (0: off), the drive picked (its vehicle and its index; 0 and -1 for
          // none), and what the bake of the drives says.
          int picked_drive_item = 0, picked_drive = -1;
          if (!editor.PickedDrive(&picked_drive_item, &picked_drive)) {
            picked_drive_item = 0;
            picked_drive = -1;
          }
          // The picture on its own, the windows that stand over it, and what the shortcuts sheet lists.
          std::string sheet;
          for (const ui::DirectorUi::SheetGroup& group : editor.SheetGroups()) {
            sheet += (sheet.empty() ? "\"" : ",\"") + protocol::Escape(group.title) + "\":[";
            for (size_t r = 0; r < group.rows.size(); ++r) {
              sheet += (r ? ",[\"" : "[\"") + protocol::Escape(group.rows[r].title) + "\"," + strings(group.rows[r].keys) + "]";
            }
            sheet += "]";
          }
          std::printf("\"clean\":%s,\"shortcuts_open\":%s,\"settings_open\":%s,\"export_open\":%s,\"still_open\":%s,"
                      "\"queue_open\":%s,\"sheet\":{%s},",
                      flag(editor.panels().clean), flag(editor.shortcuts_open()), flag(editor.settings_window_open()),
                      flag(editor.export_open()), flag(editor.still_open()), flag(editor.queue_open()), sheet.c_str());
          // The list of the saved scenes: which are shown and which are chosen, in its order, and what it says.
          {
            const ui::ScenesWindow& w = editor.scenes_window();
            std::vector<std::string> shown, chosen;
            for (const int i : w.view.films) {
              const SavedFilm& film = w.list.films[static_cast<size_t>(i)];
              shown.push_back(SceneName(film.project, film.name));
              if (w.chosen.count(film.path)) chosen.push_back(shown.back());
            }
            std::printf("\"scenes\":{\"open\":%s,\"project\":\"%s\",\"projects\":%s,\"shown\":%s,\"chosen\":%s,\"search\":\"%s\","
                        "\"said\":\"%s\",\"asks\":%d},\"film_path\":\"%s\",\"film_title\":\"%s\",\"film_changed\":%s,\"queued\":%d,\"queued_lens\":%d,\"queued_range\":%d,",
                        flag(editor.films_open()), protocol::Escape(w.shown).c_str(), strings(w.list.projects).c_str(), strings(shown).c_str(),
                        strings(chosen).c_str(), protocol::Escape(w.search).c_str(), protocol::Escape(w.said).c_str(), static_cast<int>(w.ask),
                        protocol::Escape(document.file_path()).c_str(), protocol::Escape(document.film().title).c_str(), flag(document.dirty()),
                        static_cast<int>(host.queue_.queue.jobs().size()),
                        host.queue_.queue.jobs().empty() ? 0 : host.queue_.queue.jobs().back().settings.lens,
                        host.queue_.queue.jobs().empty() ? -1 : static_cast<int>(host.queue_.queue.jobs().back().settings.range));
          }
          // The cameras' keys as they are, the ready-made move's window and how the camera flies.
          std::string paths;
          for (const Item& one : document.shot().items) {
            if (one.kind != ItemKind::Camera) continue;
            paths += std::string(paths.empty() ? "" : ",") + "{\"id\":" + std::to_string(one.id) + ",\"name\":\"" +
                       protocol::Escape(one.name) + "\",\"keys\":[";
            for (size_t k = 0; k < one.keys.size() && k < one.views.size(); ++k) {
              const CameraView& v = one.views[k];
              char text[200];
              std::snprintf(text, sizeof(text), "%s[%d,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%.3f]", k ? "," : "", one.keys[k],
                            v.position[0], v.position[1], v.position[2], v.yaw, v.pitch, v.roll, v.fov);
              paths += text;
            }
            paths += "]}";
          }
          const FlightSettings& flight = kept.flight;
          std::printf("\"paths\":[%s],\"move_open\":%s,\"move_camera\":%d,\"jumped\":\"%s\","
                      "\"flight\":{\"mouse\":%.2f,\"invert_mouse\":%s,\"gentle\":%s,\"pad\":%s,\"drone\":%s,\"dead_zone\":%.2f,"
                      "\"response\":%.2f,\"look_speed\":%.0f,\"invert_look\":%s},",
                      paths.c_str(), flag(editor.move_panel_open()), editor.move_panel_camera(), host.jumped_.c_str(),
                      flight.mouse, flag(flight.invert_mouse), flag(flight.gentle), flag(flight.pad.on),
                      flag(flight.pad.layout == PadLayout::Drone), flight.pad.dead_zone, flight.pad.response,
                      flight.pad.look_speed, flag(flight.pad.invert_look));
          std::printf("\"flown\":[%.3f,%.3f],", host.Get(ui::Knob::CameraFov), host.Get(ui::Knob::CameraRoll));
          std::printf("\"late\":%s,", host.late_.Json(document).c_str());
          std::printf("\"drive_tool\":%d,\"drive_picked\":[%d,%d],%s,", editor.DriveToolItem(), picked_drive_item, picked_drive,
                      host.DriveNotesJson().c_str());
          std::printf("\"actor_menu\":%d,\"actor_menu_at\":%s,\"copied\":%d,\"copied_actors\":%d,\"clip_run\":[%d,%d,%d],\"time_open\":%s,"
                      "\"keep_pose_open\":%s,\"keep_pose_at\":%s,\"shelf\":{\"poses\":[%s],\"favourites\":%s,\"recent\":%s},"
                      "\"shelf_at\":%s,\"first_pose_at\":%s,\"typing\":%s,\"browser_open\":%s,\"props\":[%s],\"placing_prop\":%d,\"props_found\":%d,\"still_asked\":%s,\"video_asked\":%s,\"boxes\":{%s}}\n",
                      editor.actor_menu_item(), place(editor.actor_menu_rect()).c_str(),
                      static_cast<int>(editor.copied_performances()), static_cast<int>(editor.copied_actors()), editor.picked_clip_item(), editor.picked_clip_first(),
                      editor.picked_clip_last(), flag(editor.actor_time_open()), flag(editor.keep_pose_open()),
                      place(editor.clip_timing().keep_pose).c_str(), poses.c_str(), strings(kept.shelf.favourites).c_str(),
                      strings(kept.shelf.recent).c_str(), place(editor.shelf_rows()).c_str(),
                      place(editor.first_pose_row()).c_str(), flag(editor.typing()), flag(editor.browser_open()), props.c_str(), editor.placing_prop(),
                      editor.props_found(), host.still_asked_.c_str(), host.video_asked_.c_str(), boxes.c_str());
          result = 0;
        } else {
          std::printf("{\"ok\":false,\"error\":\"cannot write the PNG\"}\n");
        }
      }
      staging->Release();
    }
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    return result;
  }

  {
    const std::string live_state = options.state_set ? options.state : std::string("gta6");
    set_scale(options.scale > 0 ? options.scale : EditorScaleFor(GetDpiForWindow(hwnd), host.interface_size(),
                                                                 static_cast<float>(options.width), static_cast<float>(options.height)));
    ApplyState(live_state, &document, &host, &editor);
  }

  ShowWindow(hwnd, SW_SHOWDEFAULT);
  UpdateWindow(hwnd);
  bool running = true;
  while (running) {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
      if (message.message == WM_QUIT) running = false;
    }
    if (!running) break;
    if (g_resize_width > 0 && g_resize_height > 0) {
      ResizeSwapChain(g_resize_width, g_resize_height);
      g_resize_width = 0;
      g_resize_height = 0;
    }
    RECT client{};
    GetClientRect(hwnd, &client);
    const float width = static_cast<float>(client.right - client.left);
    const float height = static_cast<float>(client.bottom - client.top);
    if (width < 1 || height < 1) {
      Sleep(50);
      continue;
    }
    set_scale(options.scale > 0 ? options.scale : EditorScaleFor(GetDpiForWindow(hwnd), host.interface_size(), width, height));
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    draw(width, height, io.DeltaTime);
    g_gpu.swap->Present(1, 0);
  }
  ImGui_ImplDX11_Shutdown();
  ImGui_ImplWin32_Shutdown();
  ImGui::DestroyContext();
  DestroyWindow(hwnd);
  return 0;
}
