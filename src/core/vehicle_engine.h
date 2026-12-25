#pragma once

// A vehicle's engine and wheels.
//
// Measured live 2026-12-10:
//   - A helicopter's rotors turn at its motion machine's float "RPM" (store 0, sent to the client): the
//     UH-60's main rotor about 2 turns a minute for each, the tail rotor five times as fast. The game runs a
//     piloted UH-60 at 284.
//   - The engine model updates RPM only while the body moves: with "DriverOccupied" set it runs up to its
//     own speed in about 3 s (0 to 182 in 2.5 s, then 284), without it RPM falls to 0 at once. At rest it
//     leaves RPM as it is, so a value written there stays. However, setting DriverOccupied latches the
//     engine awake so an airborne helicopter falls under gravity instead of sleeping at its mark, and
//     writing velocity to a hovering helicopter resets its internal engine accumulator from 0.
//   - The wheels and tracks turn only when its physics moves the body: given a velocity ("LinearVelocity"
//     and "AngularVelocity") its wheels and tracks roll (4 m/s: 5.7 rad/s on a Marauder with motion blur
//     and tire dust; track angular velocity and dust on an Abrams), while slot writes alone never turn them.
//
// So the keeper gives a ground vehicle gliding along its drive the linear
// and angular velocity of its track (core/drive_plan.h TrackMotion), zeroing them cleanly on stop.

#include <string>

namespace gta6d {

// Whether it has rotors to turn: it flies (core/vehicle_kinds.h VehicleMover::Air) and is no jet.
bool TurnsRotors(const std::string& path);

}  // namespace gta6d
