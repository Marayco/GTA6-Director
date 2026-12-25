# Third-party notices

GTA6 Director's own code is under the [MIT licence](LICENSE). The parts below come from other projects, or follow their work, and keep their own licences. The full licence texts are at the end.

The names, ids and pictures that come from the game itself belong to Take-Two Interactive and are not covered by the MIT licence. This repository contains no game files. Grand Theft Auto and Rockstar Games are trademarks of Take-Two Interactive.

| Project | What is used | Licence |
|---|---|---|
| [Kerosene](https://github.com/ACDevkit/Kerosene), by ACDevkit and the Kerosene contributors | Data lists and adapted code, [listed below](#from-kerosene) | MIT |
| [ViceHook](https://github.com/0x000NULL/vicehook), by Ethan Aldrich | Adapted code, [listed below](#from-vicehook) | MIT |
| GTA VI NativeDB, by ScriptHook VI (`github.com/modpapi/scripthook-vi`, no longer online) | The ids and names of the game's script natives, taken from ViceHook and Kerosene. Only the ones used here, written as C++ constants | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [GTA VI Landmarks Data](https://map.gtadb.org), by gtadb.org and contributors | The positions of the named places in `data/places.txt`, as Kerosene reformatted them, with five presets added here | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [gta-vi-data-dumps](https://github.com/DurtyFree/gta-vi-data-dumps), by DurtyFree | The names of the game's animation dictionaries, used to make `data/performances.txt` (clip names, lengths and travel were read from the running game), and of its objects, used to make `data/props.txt` | None declared. Its README says it is free to build on |
| [Hash without Sine](https://www.shadertoy.com/view/4djSRW), by Dave Hoskins | The noise function in `src/shaders/grade.ps.hlsl`, `src/shaders/smoke.ps.hlsl` and `src/core/render_samples.cpp` | MIT |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.88, by Omar Cornut and contributors | `third_party/imgui`. `imconfig.h`, `backends/imgui_impl_win32.h` and `backends/imgui_impl_dx11.cpp` are changed. The gamepad settings in `imgui_impl_win32.h` come from [IHHook](https://github.com/TinManTex/IHHook) by TinManTex (MIT) | MIT, see `third_party/imgui/LICENSE.txt` |
| [KinHook](https://github.com/Marayco/KinHook) | Not in this repository. The build links it into the plugin | MIT |
| [Zydis and Zycore](https://github.com/zyantific/zydis), by Florian Bernd and Joel Höner | Not in this repository. They are part of KinHook, so they are in the built plugin | MIT |
| [VISE](https://github.com/letilav0/VISE), by letilav0 | `third_party/vise/vise.h`, its interface for plugins. VISE itself is not included | MIT |
| [BF6 Director](https://github.com/Marayco/BF6-Director) | My earlier project. The editor, timeline, camera paths and film files started there | MIT |
| MurmurHash3, by Austin Appleby | The method in `src/core/model_key.cpp` | Public domain |

## From Kerosene

Data in this repository made from Kerosene's lists, with a header added:

| File here | From Kerosene |
|---|---|
| `data/peds.txt` | Its list of ped models. Kerosene credits the ViceViewerVI / OpenVI-CE name list (MIT) for model names |
| `data/scenarios.txt`, `data/duos.txt` | `src/animations_data.inc`. The pairing, distances and names in `duos.txt` were made here |
| `data/vehicles.txt` | `data/vehicles.txt`, with the models' sizes read from the game. Its notes on vehicle versions credit letilav0/VISE |
| `data/vehicle_parts.txt`, `src/core/vehicle_parts.cpp` | `data/vehicle_parts.txt` |
| `data/weapons.txt` | `src/weapons_default.inc` |
| `data/places.txt` | `data/locations.txt` |
| `data/wardrobe.txt`, `tools/gen_wardrobe_data.py` | `src/wardrobe_catalog.inc`, `src/wardrobe.cpp` and `tools/re/wardrobe_audit` (commit b18f3ea) |
| `src/core/hand_props.cpp` | Object names from `data/objects.txt` |
| `src/core/weather_kinds.h` | `src/weather_types.inc` |

Code adapted from Kerosene, or written after its research for game build 1.0.2.1:

| File here | From Kerosene |
|---|---|
| `src/plugin/spawn.cpp` | `src/spawn.cpp`, `src/vehicles.cpp` |
| `src/plugin/looks.cpp`, `src/core/look_wait.h` | `src/looks.cpp`, which credits the Protagonist Swap Mod and dschmidt10 |
| `src/plugin/wardrobe.cpp`, `src/core/wardrobe_data.cpp`, `src/core/dress.*` | `src/metaped.cpp`, `src/wardrobe.cpp`, `src/wearlook.cpp`, which credit arcalone and nvianin |
| `src/plugin/heat.cpp` | `src/heat_scan.h`, by Gamen0ut |
| `src/plugin/wheel_feed.cpp`, `src/plugin/steering.cpp` | `drivetrain_wheelread.h`, `drivetrain_car.cpp` |
| `src/plugin/vehicles.cpp` | `src/vehcustom.cpp`, `src/vehshop.cpp`, `src/vehpresets.cpp`, `src/sandbox.cpp`, and the exhaust look-up in `drivetrain_tuning.h` by Daniel210191 |
| `src/plugin/mod_shop.cpp`, `src/core/vehicle_shop.cpp` | `src/vehmods.cpp`, `src/vehshop.cpp`, which credit Gamen0ut and fraustiz |
| `src/plugin/bones.cpp` | `src/bodyshape.cpp`. The bone look-up is by KLVS and Z-ROX, by way of the Modmee Character Editor by Modmee |
| `src/plugin/arms.*` | `src/weapons.cpp` |
| `src/plugin/walker.cpp`, `src/core/game_walk.h` | `src/player.cpp` |
| `src/plugin/game.cpp` | `src/game.cpp`, `src/engine_vicehook.cpp`, `src/player.cpp`, `src/npc.cpp`, `src/animals.cpp`, `src/peds.cpp`, `src/teleport.cpp`, `src/world.cpp`, `src/vehicles.cpp` |
| `src/plugin/director.cpp` | The combat style in `src/engine_vicehook.cpp`, attaching in `src/spooner.cpp`, and Never Wanted in `src/player.cpp` |
| `src/plugin/population.cpp` | "Density None" in `src/world.cpp` |
| `src/plugin/scenes.cpp` | `src/animations.cpp` |
| `src/plugin/travel.cpp` | `src/teleport.cpp` |
| `src/plugin/lights.cpp` | `research/sandbox/NOTES.md` |
| `src/core/model_key.*` | `src/util.cpp` |

## From ViceHook

| File here | From ViceHook |
|---|---|
| `src/plugin/natives.cpp` | The search for a native's handler in `src/core.cpp` |
| `src/plugin/script_tick.cpp` | The place on the script thread in `src/core.cpp` |
| `src/plugin/spawn.cpp` | The steps that make a ped or a vehicle, from its documentation |

## Licence texts

Kerosene, ViceHook, Hash without Sine, IHHook, KinHook, Zydis and VISE use the MIT licence with these copyright lines:

```
Copyright (c) 2026 ACDevkit and the Kerosene contributors (https://github.com/ACDevkit/Kerosene, https://kerosene.gg)
Copyright (c) 2026 Ethan Aldrich
Copyright (c) 2014 David Hoskins
Copyright (c) 2019 TinManTex
Copyright (c) 2026 Marayco
Copyright (c) 2014-2024 Florian Bernd
Copyright (c) 2014-2024 Joel Höner
Copyright (c) 2026 letilav0
```

```
MIT License

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
