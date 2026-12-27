#pragma once

// Clears GTA VI's post-chase police "heat" records (the red heat stars, profiling icons, and forced
// minimap left behind after wanted stars are cleared, e.g. when ending the opening mission).
// Layout verified on build 1.0.2.1 (Kerosene src/heat.cpp): safe SEH + InterlockedCompareExchange
// scan on a low-priority background thread so gameplay and the editor never hitch.

#include <cstdint>

namespace gta6d::heat {

// Starts a background scan that zeroes the heat tier in any active police heat records. No-op if a
// scan is already running, shutting down, or the game is not build 1.0.2.1.
void ClearAsync();

// Incremented each time a background clear actually cleared one or more active heat records.
uint64_t ClearedSerial();

// Ends a scan under way, before the character may be wanted again: it would clear the heat of the new chase.
void Cancel();

// Stops any active scan and joins the worker thread before plugin unload.
void Shutdown();

}  // namespace gta6d::heat
