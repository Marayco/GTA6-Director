#pragma once

// Whether the game's picture is made for an HDR screen. Its numbers mean other brightnesses and colours then: a picture
// kept of it as an ordinary one is grey, and so is what a look makes of it.

#include <cstdint>
#include <string>

namespace gta6d {

inline constexpr uint32_t kFormatHalfFloats = 10;   // DXGI_FORMAT_R16G16B16A16_FLOAT
inline constexpr uint32_t kFormatTenBits = 24;      // DXGI_FORMAT_R10G10B10A2_UNORM

// `format`: the swap chain's DXGI_FORMAT. `screen`: what Windows says of the screen the window is on: 1 it shows HDR, 0 it
// does not, -1 not known. Ten bits alone can be an ordinary picture; on a screen that shows HDR, or an unknown one, they
// are taken for what the hosts use them for.
inline bool IsHdrPicture(uint32_t format, int screen) { return format == kFormatHalfFloats || (format == kFormatTenBits && screen != 0); }

// `host`: the program that runs the game (core/game_hosts.h HostName); empty when it is not known.
inline std::string HdrText(const std::string& host) {
  return "HDR is on: looks, pictures and videos come out grey. Turn HDR off in " + (host.empty() ? std::string("the launcher's") : host + "'s") +
         " settings, then start the game again.";
}

}  // namespace gta6d
