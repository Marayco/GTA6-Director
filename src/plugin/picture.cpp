#include "plugin/picture.h"

#include <windows.h>

#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/natives.h"

namespace gta6d::picture {
namespace {

constexpr uint32_t kBuild = 1794606036u;                 // Xbox Series 1.0.2.1
constexpr uint64_t kIsScreenFadedOut = 0x20D007B80AB8D37Full;
constexpr uint64_t kIsLoadingScreenActive = 0x6F9A64F38E2B40A7ull;
constexpr uint64_t kShutdownLoadingScreen = 0x7779252003E86281ull;
// The fade's places: 20 bytes each ({in, out, has colour, -; seconds; alpha or -1; colour; a
// number}), and the place shown. Read in the game's code at 0x3238BB0 (the fade's one entry: it
// takes the fade's own lock) and 0x5ED6A10 (what it does with a place).
constexpr uintptr_t kPlacesRva = 0x98C13D0;
constexpr uintptr_t kShownRva = 0x98C1420;
constexpr int kPlaces = 4;
constexpr int kLoadPlace = 2;
// void (int milliseconds, const uint32_t* colour, int place, int number): fades in on a place.
constexpr uintptr_t kFadeInRva = 0x1D87EB0;

bool Readable(uintptr_t address, size_t size) {
  MEMORY_BASIC_INFORMATION info;
  if (!VirtualQuery(reinterpret_cast<void*>(address), &info, sizeof(info)) || info.State != MEM_COMMIT ||
      (info.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
    return false;
  }
  return address + size <= reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize;
}

uintptr_t Base() {
  const game_image::Image& image = game_image::Get();
  return image.base && image.timestamp == kBuild ? image.base : 0;
}

uint32_t CallFadeIn(uintptr_t function, int milliseconds, int place) {
  uint32_t black = 0xFF000000u;
  __try {
    reinterpret_cast<void (*)(int, const uint32_t*, int, int)>(function)(milliseconds, &black, place, 0);
    return 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return GetExceptionCode();
  }
}

}  // namespace

Fade Look() {
  Fade fade;
  fade.out = natives::Call(kIsScreenFadedOut, natives::Args()).Int() != 0;
  fade.loading = natives::Call(kIsLoadingScreenActive, natives::Args()).Int() != 0;
  const uintptr_t base = Base();
  if (!base || !Readable(base + kPlacesRva, kPlaces * 20) || !Readable(base + kShownRva, 4)) return fade;
  fade.known = true;
  fade.place = *reinterpret_cast<const int32_t*>(base + kShownRva);
  const uint8_t* load = reinterpret_cast<const uint8_t*>(base + kPlacesRva + kLoadPlace * 20);
  fade.load_out = fade.place == kLoadPlace && load[1] == 1 && load[0] == 0;
  return fade;
}

bool LiftLoadFade(int milliseconds) {
  const Fade fade = Look();
  if (!fade.known || !fade.load_out) return false;
  if (fade.loading) natives::Call(kShutdownLoadingScreen, natives::Args());
  const uint32_t fault = CallFadeIn(Base() + kFadeInRva, milliseconds, kLoadPlace);
  if (fault) {
    log::Line("picture: lifting the load's fade faulted with 0x%08X", fault);
    return false;
  }
  log::Line("picture: the load's fade was left standing; lifted over %d ms", milliseconds);
  return true;
}

}  // namespace gta6d::picture
