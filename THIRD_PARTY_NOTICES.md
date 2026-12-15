# Third-party notices

GTA6 Director includes, builds against or was written with the help of the following. Each keeps its own licence.

| Software | Where | Licence |
|---|---|---|
| Dear ImGui 1.88, by Omar Cornut and contributors | `third_party/imgui` | MIT, see `third_party/imgui/LICENSE.txt` |
| xHook | not in this repository; built from its own checkout (`local.json`, `xhookRoot`) | its own |
| Kerosene, by ACDevkit and the Kerosene contributors (https://github.com/ACDevkit/Kerosene, commit ba9169a) | `data/peds.txt` is its list of ped models, with a header of ours. Its research is also where the model key (`src/core/model_key.h`), the search for the script thread's slot (`src/plugin/spawn.cpp`) and the reading of the game's camera come from; that code is written anew here. The routines that put a ped in one of its model's looks, their places in build 1.0.2.1, their first bytes and the timing of the wait (`src/plugin/looks.cpp`, `src/core/look_wait.h`) are from its `src/looks.cpp`, which names the Protagonist Swap Mod and a pull request by dschmidt10 as its sources; the kinds of weather (`src/core/weather_kinds.h`) are from its `src/weather_types.inc`. `data/scenarios.txt` is its list of scenario animations (`src/animations_data.inc`), with a header of ours, and playing them by the scenario natives (`src/plugin/scenes.cpp`) is the way its `src/animations.cpp` found. `data/vehicles.txt` is made from its `data/vehicles.txt` (the game's 327 vehicle models in its own categories, and the presets of the versions), with the models' sizes added from the game and a header of ours; that a version is a preset put on a new vehicle, and the three presets left out, are from its `research/vehicles/NOTES.md`, which names letilav0/VISE for the preset natives; the vehicle's creation block (`src/plugin/spawn.cpp`) is ViceHook's `spawnVehicle` as its `src/vehicles.cpp` uses it. `data/weapons.txt` is made from its `src/weapons_default.inc` (the game's weapon names by hash), with the kinds asked of the game and a header of ours; the cells of the native that gives an item (`spawn::AskItem`) follow its `src/spawn.cpp` | MIT, Copyright (c) 2026 ACDevkit and the Kerosene contributors |
| ViceHook (https://github.com/0x000NULL/vicehook) | no file of it is here. The way natives are bound by their own ids (`src/plugin/natives.cpp`), the place on the script thread (`src/plugin/script_tick.cpp`) and the sequence that makes a ped (`src/plugin/spawn.cpp`) follow its documentation; that code is written anew here | MIT |
| The native ids | the 64-bit ids and names of the game's script natives, as Kerosene and ViceHook publish them | with those projects |

BF6 Director, the sibling project, is where the editor, the timeline, camera paths and film files come from.

Grand Theft Auto and Rockstar Games are trademarks of Take-Two Interactive. This repository contains no game files.
