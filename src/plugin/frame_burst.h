#pragma once

// A run of the game's pictures one after another, as they are presented, for tests: what is seen while a film plays, frame by
// frame. Each is copied by the card on its way out and read only when all are there, so nothing waits for them: reading one
// picture (`frame save`) holds up the presenting thread for some 60 ms, and what a hitch does is then in every picture.

#include <cstdint>
#include <string>

struct ID3D12CommandQueue;
struct ID3D12Device;
struct ID3D12Resource;

namespace gta6d::frame_burst {

inline constexpr int kMost = 240;

// Takes the next `count` pictures' part of `size` pixels at `at` and writes them to `path` as they are in the game's own
// format, a line of text before them and one for each (its present, the clock in milliseconds, the director's
// tick, the game's frame counts and the one in the picture (between two for a generated one), and the camera's last poses
// as yaw,milliseconds,frame, the newest first).
// Waits for them: not for the presenting thread or the script thread.
bool Run(int count, const int at[2], const int size[2], const std::string& path, std::string* error);

// The presenting thread's, with a frame in its present state.
bool Wanted();
void Take(ID3D12Device* device, ID3D12CommandQueue* queue, ID3D12Resource* buffer, uint64_t present);

}  // namespace gta6d::frame_burst
