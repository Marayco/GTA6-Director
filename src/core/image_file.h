#pragma once

// Pictures as compressed PNG files through Windows' own imaging (WIC): what a video exported as a
// sequence of frames is written as. A 1080p frame
// of the game comes out at a third to a half of core/png_writer's stored one. Nothing here knows
// the game.

#include <cstdint>
#include <string>
#include <vector>

namespace gta6d {

// Writes `rgb` (red, green, blue, 8 bits each, rows top to bottom, `stride` pixels to a row) as a
// PNG at `path`, replacing what is there. COM is started on the calling thread if it has none.
bool WritePngFile(const std::wstring& path, const uint8_t* rgb, uint32_t width, uint32_t height, uint32_t stride,
                  std::string* error);

// The same at 16 bits a channel (a 16-bit PNG): every shade of the game's 10-bit picture is kept.
bool WritePng16File(const std::wstring& path, const uint16_t* rgb, uint32_t width, uint32_t height, uint32_t stride,
                    std::string* error);

// The same with a fourth value a pixel, how much of what is under it is covered: 0 none of it, 65535 all.
bool WriteCutPng16File(const std::wstring& path, const uint16_t* rgba, uint32_t width, uint32_t height, uint32_t stride,
                       std::string* error);

// One grey channel of 16 bits, `stride` values to a row: a layer's depth or matte (core/layers.h). The file says that its
// values are plain numbers, without a picture's curve.
bool WriteGrey16PngFile(const std::wstring& path, const uint16_t* grey, uint32_t width, uint32_t height, uint32_t stride,
                        std::string* error);

}  // namespace gta6d
