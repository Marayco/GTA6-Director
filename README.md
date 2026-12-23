# GTA6 Director

![License: not declared](https://img.shields.io/badge/license-not_declared-lightgrey.svg) ![Platform: Windows x64](https://img.shields.io/badge/platform-Windows_x64-blue.svg) ![Game: Xbox Series 1.0.2.1 under Vodka](https://img.shields.io/badge/game-Xbox_Series_1.0.2.1_under_Vodka-4b6b3c.svg)

A filmmaking editor drawn inside the running game: fly a free camera, key camera paths on a timeline, stage actors and vehicles, record live takes, and export stills or video.

**Windows x64 · Build 1.0.2.1 under Vodka · [Build from source](#quick-start)**

<p align="center">
  <img src="assets/screenshots/editor.jpg" width="100%" alt="GTA6 Director open inside the running game with an actor perched on an SUV hood outside a storefront, cameras and actors on the left, Camera properties on the right, and a multi-track timeline along the bottom"><br>
  <sub>The editor in the running game: cameras, actors, lights and vehicles on the left, properties on the right, and the timeline along the bottom.</sub>
</p>

<table><tr>
  <td width="50%"><img src="assets/screenshots/actor-cash-rain.jpg" width="100%" alt="An actor in a jersey throwing dollar bills in the rain outside a pawn shop with cash scattered across the wet pavement beside an SUV"><br><sub>An actor throwing cash with floor bills scattered around his mark.</sub></td>
  <td width="50%"><img src="assets/screenshots/c-actor-smoking.jpg" width="100%" alt="A custom C Actor dressed in a white hoodie, black shorts and slides smoking outside Ernesto's Pawn Shop with other actors and cars behind him"><br><sub>A custom C Actor dressed piece by piece, playing a smoking scene.</sub></td>
</tr><tr>
  <td width="50%"><img src="assets/screenshots/actor-rifle-pose.jpg" width="100%" alt="Three actors staged outside a pawn shop with two parked cars, the center actor holding a rifle overhead"><br><sub>Actors staged together with weapon poses and vehicle props.</sub></td>
  <td width="50%"><img src="assets/screenshots/drift-smoke.jpg" width="100%" alt="A blue coupe drifting across concrete in a parking garage surrounded by thick rear tire smoke"><br><sub>Recorded drift playback with rear tire smoke.</sub></td>
</tr><tr>
  <td width="50%"><img src="assets/screenshots/vehicle-explosion.jpg" width="100%" alt="A film vehicle erupting in a fireball on a palm-lined street"><br><sub>A vehicle explodes on its Explode cue in the timeline.</sub></td>
  <td width="50%"><img src="assets/screenshots/phone-overlay.jpg" width="100%" alt="A drifting blue coupe framed with the handheld phone overlay showing a timer, record button and zoom pills"><br><sub>Handheld phone overlay with live playhead timer and zoom controls.</sub></td>
</tr></table>

<details>
<summary>More screenshots</summary>

<table><tr>
  <td width="50%"><img src="assets/screenshots/actor-trunk.jpg" width="100%" alt="An actor perched on a car's trunk inside the editor with city buildings in the background"><br><sub>An actor dragged onto a vehicle trunk spot in the editor.</sub></td>
  <td width="50%"><img src="assets/screenshots/actors-duo.jpg" width="100%" alt="Two actors performing a seated sofa scene together in the street with the Actor page open in the editor"><br><sub>Two actors playing a duo scene side by side.</sub></td>
</tr><tr>
  <td width="50%"><img src="assets/screenshots/boat-drive.jpg" width="100%" alt="A boat driving under a steel bridge across sunlit water with its wake behind it"><br><sub>A boat following a drawn drive on the water.</sub></td>
  <td width="50%"><img src="assets/screenshots/plane-flight.jpg" width="100%" alt="A biplane banking high over palm trees against dramatic clouds"><br><sub>A biplane following a drawn flight path.</sub></td>
</tr><tr>
  <td width="50%"><img src="assets/screenshots/helicopter-flight.jpg" width="100%" alt="A helicopter flying over suburban rooftops and power lines"><br><sub>A helicopter flying along a drawn elevated path.</sub></td>
  <td width="50%"><img src="assets/screenshots/custom-vehicle.jpg" width="100%" alt="A green sports car with a fitted rear wing parked on a sunny street next to an actor"><br><sub>A vehicle customised with paint and mod-shop parts.</sub></td>
</tr><tr>
  <td width="50%" align="center"><img src="assets/screenshots/vertical-drift.jpg" width="60%" alt="Vertical 9:16 phone view of a silver supercar shooting flames from its exhaust through dense tire smoke"><br><sub>Vertical 9:16 phone mode with dense tire smoke.</sub></td>
  <td width="50%" align="center"><img src="assets/screenshots/vertical-smoke-light.jpg" width="60%" alt="Vertical 9:16 phone view of a supercar surrounded by violet-lit tire smoke"><br><sub>Vertical 9:16 phone mode with coloured smoke light.</sub></td>
</tr></table>

</details>

## Quick start

**Requires:** Windows x64, Visual Studio C++ Build Tools (x64) with the Windows SDK, Python 3.12, a [KinHook](https://github.com/Marayco/KinHook) checkout, and your own running copy of Grand Theft Auto VI (Xbox Series build `1.0.2.1` under Vodka).

1. Copy `local.example.json` to `local.json` and set `kinhookRoot` to your KinHook checkout.
2. Start the game through Vodka and wait until you can move.
3. Double-click **GTA6 Director.cmd** (or run `.\GTA6 Director.cmd editor`). It builds missing binaries on first use and attaches without writing into the game's or Vodka's folders. Press **Enter** to open Director or **S** then **Enter** to pick a saved scene (**Ctrl+O** opens saved films later).

No packaged release yet.

## Shot controls

- **Focus.** Search for **DOF** on the Look page. Choose a face, vehicle or **Follow pin**. Drag the ring in the picture. Try 0.32 s smoothing and f/2.8, then lower the f-number for stronger blur. The pin follows collision geometry, which can differ from visible edges and particles. For a precise rack, key **Focus distance** twice. **Optical** changes lens power evenly on a linear segment. **Metres** preserves the distance curve used by older films.
- **Camera moves.** Use **Edit > Create camera move** to make a dolly or an orbit on a new editable track. Set In and Out first to control its length. For a live actor rig, choose **Watch** or **Eyes** and select a bone. The planned rig takes over when the bone is unavailable.
- **Timing.** Right-click the ruler to name a marker. **Timeline > Time effects** can freeze the scene between In and Out while the camera continues. Save a film to keep each shot's capture range, markers, freeze intervals and lens settings.
- **Transfer.** Set the range, size, frame rate and destination in Export video. **File > Export camera motion** writes a camera script for Blender or After Effects. Choose a planned rig or a keyed path. Scripts omit live bone motion and scene geometry. The JSX exporter accepts up to 99 fps.
- **Updates.** The launcher checks GitHub on startup for source installs. Press **U** to update a clean main checkout and rebuild. Local edits or a diverged branch stop the update.

### Depth bokeh

In **Look → Depth of field**, set focus in metres or pick a subject. Enable **Depth bokeh** for a depth-aware lens. Blur controls the aperture. Max radius caps the size of out-of-focus lights in pixels at 1080p. Shape changes their outline and Highlights gives brighter lights more weight. The shot saves all three settings and uses the existing focus and blur keys. Videos and stills of any Detail use the same lens.

Turn on **Show focus** to see what is sharp while you set a rack: things in front of the focus are tinted warm, things behind it cool. It works with the game's lens too and never appears in a still or a video.

Look for **Scene depth active** during gameplay. Director samples the game's depth plane on supported Direct3D 12 builds. The focus scale is calibrated for the Series S camera. When the feed is unavailable, Director uses the game's lens. Older films keep their original look until you enable the option.

## Features

- **Free camera and camera paths.** Fly with the script camera behind Vodka's frame generation, key views onto the timeline, choose per-key easing, undo and redo, save and reopen films, and run Play Cine (F3). Supports multiple cameras (Standard, Handheld, Phone vertical, Phone horizontal, Vertical clean), Handheld shake and pace, Phone walk with footsteps and wrist movement, Phone overlay with timer and zoom (0.5x to 8x), Vertical 9:16 framing, Player view recording, and frame-lag compensation so overlays stay locked to moving marks.
- **Actors and wardrobe.** Cast from a searchable, filterable, star-sortable list of 2,234 ped models. Drag actors across the ground, turn them, hide or remove them, put them in whole model outfits (272 for Lucia in this build), or build custom **C Actors** dressed piece by piece from 6,139 garments in 43 categories (with a live dressing camera, store trip, and Dress like Lucia/Jason). Fingers close around what a hand holds, with the game's own grips. Give actors hand props (a microphone, cash stacks, rolls, envelopes, cigarettes, joints, cigars, vapes) or spread 6 to 40 bills and stacks as floor cash; props clear automatically from a hand holding a weapon.
- **Scenes, performances, weapons and walks.** Browse 1,065 scenarios (including seat scenes) and 7,475 performances (phones, drinks, smoking and rapping on stage among them) with timeline clip trimming and Shift-drag stretching. Contextual ground arrows highlight scenes that fit nearby walls, cars, railings, tables, ledges, curbs and posts and snap the actor cleanly against them. Equip 113 weapons by category, set Aim at targets and weapon stances, trigger two-actor acts (Fight, Attack, Chase, Threaten, Attack on the ground, Knocked out) and 11 duo scenes (sofa, bench, table, bar), and draw walks or runs with pace, curve and keyed gait.
- **Vehicles, drives and customisation.** Place 327 vehicle models across 8 tabs (plus 60 versions like police cars and taxis) without overlapping other film vehicles. Drag actors onto detected hood, trunk, roof and side spots to perch them, seat actors inside (with enter/exit timing and re-entry), and customise paint (249 colours or nearest-colour match), wheels, body parts, spoilers, tints, lights, doors, bonnet, boot, sirens and convertible roofs. Draw drives for cars and bikes, water drives for boats, elevated flights for helicopters and high-speed flights for planes. Trigger Explode cues that scrub back to intact vehicles, and dial per-car tire smoke **Density**, **Linger** and **Smoke light** for drifts and burnouts.
- **Record mode.** Play directly in the game (with the editor hidden or visible) to capture driving with wheel speeds and burnout state, on-foot movement with jumps, climbs, weapons, aims and shots, and nearby street traffic (tracks up to 40 within 60 m; keeps nearest 8 vehicles and 10 people). Record per-actor takes (including driving takes with the actor at the wheel), keep or discard after preview, capture a Player view camera, and trim the whole film cleanly to the playhead or work area (`Alt+[`, `Alt+]`).
- **Look, lights and world.** Post-process pass over the finished frame with Game, Natural and Film presets plus After Effects-style keyframe diamonds for Brightness, Sharpness, Fade to black, Exposure shift, Vignette, Film grain, Contrast, Saturation, Temperature, Halation, Chromatic aberration, Fisheye, Shadow colour, Highlight colour, Faded film and Depth of field (focus and blur). Place film lights with keyable On/Off, colour, brightness and reach. Control time of day, clock pause, 33 weather types, world speed (freeze and slow motion), **Freeze at Frame (FAF)** for camera moves around one frozen moment, 1,414 named places plus 5 presets, Game people density toggle, Hold the mission, police suppression, and automatic handling of blocking game notices.
- **Render queue.** Add a scene to the queue when you are happy with it, go on with the next one, then render them all in one go: Director opens each scene, exports it to the folder you chose and moves on. **Add saved films** queues scenes you made earlier.
- **Scene previews.** Hover a scene in **Open a film** or the render queue to see it play in a small pop-out. A film keeps its weather, hour, people and look, so it opens the way you left it.
- **Export.** Export 8- or 16-bit PNG stills with optional 2x2 or 3x3 Detail tiling (up to 3840x2160 from a 1080p window) and up to 32-frame jitter Smoothing. Export MP4 video (hardware-encoded) or PNG frame sequences with `timing.json`, custom resolutions and frame rates (1 to 240 fps), 4 to 16-frame Smoothing, a 0 to 360 degree shutter with exposure time, Vertical 9:16 portrait sizes, optional game audio capture (follows speed ramps), and background Minimize. Frames missing bounced light are skipped automatically. After the camera jumps, an export waits for the view's light and detail to come in (10 s, up to 30 s for a video when memory is short), and a card shows the progress with a Cancel button. A frozen moment, or a film paused where it was played to, stands still for this and keeps the light it has.
- **Editor.** Action search (`Ctrl+K`), rebindable keys, saved film picker (`Ctrl+O`), smooth wheel scrolling, autosave and crash recovery, live plugin reload preserving the open film, work-area maximize (`F11`), and interface scaling (90% of Windows scaling by default).

<details>
<summary>Controls</summary>

Hold the right mouse button to fly. Vodka reserves `F5` to `F10`, so Director uses none of them. Every key can be changed in Settings > Keys.

| Key | Does |
|---|---|
| `F2` | Toggle the editor and free camera (or end a recording) |
| `W` `A` `S` `D` | Forward, left, back, right |
| `Space` or `E` / `Ctrl` or `Q` | Up / down |
| Mouse, wheel | Look, zoom |
| `Z` / `C`, `R` | Roll, level the camera |
| `Shift` / `Alt` (held) | Faster / slower flight |
| `K`, or middle click while flying | Add or update camera key at playhead (`Delete` removes) |
| `F3` / `F4` | Play Cine / stop playback |
| `Shift+Space` | Play Cine from the playhead to the last key |
| `Ctrl+Space` | Preview between selected camera keys or the current segment |
| `N` or `Space` | Play and pause the timeline (or start/stop a phone take) |
| `V` | Look through the active camera |
| `Tab` | Switch to the next visible camera with keys |
| `M` / `Alt+M` | Add or remove a marker |
| `Ctrl+Left` / `Ctrl+Right` | Jump to the previous or next marker |
| `Shift+Left` / `Shift+Right` | Step one second |
| `Shift+B` | Dip to 10% speed around the playhead |
| `I` / `O` | Mark In and Out |
| `[` / `]` | Step between keys on the selected track |
| `Alt+[` / `Alt+]` | Trim film start / end to the playhead |
| `Ctrl+K` / `Ctrl+O` | Search actions / open saved films |
| `F11` | Maximize within the desktop work area (keeps taskbar visible) |

Right-click **Play Cine** for preview options, and **Ctrl+right-click** an actor in the picture for its context menu.

</details>

<details>
<summary>Filming drifts and phone takes</summary>

- **Tire smoke.** Four-wheel driving takes store individual wheel speeds and burnout state (including stationary burnouts) so the game's drivetrain drives wheel rotation and smoke during playback. Start playback slightly before the slide so particles build up; seeking straight into a cloud cannot restore earlier particles. Under **Vehicle > Performance > Tire smoke**, **Density** boosts smoke at both rear wheels, **Linger** controls how long extra emitters remain along the path (0 to 12 s, default 2.5 s), and **Smoke light** tints the cloud and nearby surfaces.
- **Phone walk and overlay.** On **Camera > Handheld**, **Phone walk** adds level footsteps, weight shifts and wrist sway tied to horizontal movement. **Phone overlay** independently draws the recording timer (starts at 0 in exports) and controls. Cameras keep the lens at least 32 cm above detected ground while steering manually.
- **Recording a phone take.** Scrub to the opening frame, pick a phone camera from **Cameras > +**, frame the shot, and press `Space` or **Start recording**. Press `Space` again or click **Stop & export phone take** to fill the phone slot (existing takes are preserved when recording another angle).
- **Vertical 9:16.** Crops the center of the rendered window for export and moves phone controls to the bottom. The game still renders at its window resolution, so a 1080p landscape source provides roughly 608x1080 pixels before upscaling. Portrait stills with the phone overlay render a single view so the controls appear once.
- **Game audio.** Enabled by default for MP4 exports. Director plays the section once to capture stereo game audio (speed ramps shift speed and pitch together), then renders the video frames. Turn it off for silent exports. PNG sequences contain images only.

</details>

<details>
<summary>Build, session and headless commands</summary>

```powershell
& ".\GTA6 Director.cmd" build                  # compile everything
& ".\GTA6 Director.cmd" test                   # compile and run offline tests (no game needed)
& ".\GTA6 Director.cmd" play                   # attach to the running game
& ".\GTA6 Director.cmd" editor                 # attach and open the editor
& ".\GTA6 Director.cmd" scenes                 # attach and open the saved film picker
& ".\GTA6 Director.cmd" reload                 # swap a new plugin build into the running game
& ".\GTA6 Director.cmd" eject                  # unload the plugin
& ".\GTA6 Director.cmd" cmd film state         # run one plugin command
& ".\GTA6 Director.cmd" drive "key F2, wait 500"  # send real input to the game window
& ".\GTA6 Director.cmd" shot picture.png       # capture the game window
```

`gta6d` also drives the editor over a named pipe with the game window in the background, without moving the desktop pointer or stealing focus:

| Command | Does |
|---|---|
| `gta6d cmd ui show`, `ui page <name>`, `ui action <id>` | Open the editor, switch pages, or trigger any action |
| `gta6d cmd ui do "move 580,243; click; type techno; key Enter"` | Drive pointer and keys one frame per step (`ui hands off` releases input) |
| `gta6d cmd frame save <name> editor` | Save a PNG of the presented frame into `build\live\shots` |
| `gta6d cmd frame save <name> depth` | Save a grayscale depth preview and report the centre distance in metres |
| `gta6d cmd film copy <name>` | Save a separate film without changing the current filename or overwriting an existing film |
| `gta6d cmd film open <name>` | Open a film from the Films folder (refused while the open one has changes that are not saved or copied) |
| `gta6d cmd still export [samples=8] [parts=2] [path]`, `still state`, `still cancel` | Take a still, see how far it is, or stop it |
| `gta6d cmd film bokeh [radius highlights blades]` | Check the live depth status or set radius (0–24, 0 disables), highlights (0–1) and blades (0 for round or 3–9) |
| `gta6d cmd game key W 1500` | Hold a game key for a duration (milliseconds) |
| `gta6d cmd game notice [answer\|on\|off]` | Check, answer, or toggle the notice watcher |
| `gta6d cmd car ...`, `film ...`, `fly to ...`, `knob ...` | Control vehicles, the film, camera and knobs directly |

To keep a study before starting the next film, pause on a camera with at least two keys. Run `./scripts/save-study.ps1 -Name FocusPull01 -Depth` in PowerShell. This saves a named film in Films and a copy with the still and silent 1080p/24 camera-range MP4 in Videos/Studies. The optional depth preview uses the current frame. Choose a new name each time.

Session activity and per-second entity drift diagnostics are written to `build\live\pass.log` beside the plugin log.

</details>

<details>
<summary>Project layout</summary>

| Path | Contents |
|---|---|
| `src/core` | Portable code: film model and I/O, camera paths, keys, layout, protocol |
| `src/plugin` | In-game DLL: natives, script thread, free camera, actors, outfits, scenes, vehicles, lights, mission hold, D3D12 overlay, input, command pipe |
| `src/ui` | Dear ImGui editor interface |
| `src/shaders` | The editor's own look, depth of field and tire smoke, compiled by the build |
| `src/tool` | `gta6d`: inject, eject, commands, screenshots, input |
| `tools/ui-lab` | Standalone editor UI runner without the game |
| `data` | Ped, scenario, duo, performance, vehicle, vehicle-part, weapon, wardrobe and place lists |
| `tests` | Offline test programs |
| `scripts` | Build and live-session PowerShell scripts |
| `assets/screenshots` | In-game screenshots used in this README |
| `third_party` | Dear ImGui under its own licence ([notices](THIRD_PARTY_NOTICES.md)) |

</details>

## Limits

- Runs only on Xbox Series build `1.0.2.1` under Vodka; the plugin refuses any other executable. It does not start the game or ship any game files (`re/` is ignored by git).
- In-game messages (mission subtitles, full-screen autosave notices) render into the director's picture and exports. Full-screen notices block game scripts until answered; Director detects and answers them automatically unless **World > Answer the game's notices** is turned off. Reloading the plugin while a notice is up can strand film entities in the game.
- The free camera passes through walls, and world speed cannot exceed 1x (the game clamps it).
- **Recordings and takes:** recorded vehicles restore from their model and saved mod look, not their version preset (such as a police lightbar). Driven vehicles removed from a film are hidden underground because the game refuses to delete them. On-foot takes replay paths, jumps (standing jumps start slightly late with a short step), climbs and shots, but not reloads, and NPC acceleration/top speed is slower than the player character. Street passers-by preserve paths and jumps only (not ambient actions, fights or vehicle lights/horns) with default clothing.
- **Animations and vehicles:** two-body coupled moves (hugs, kisses, handshakes) are not supported yet. Duo scenes played from the Together row are not saved on the timeline (acts are). Scenarios cannot be scrubbed, reversed or speed-adjusted. No recording while piloting a boat or aircraft, no exiting a moving vehicle smoothly, no runway takeoffs/landings or spiralling aircraft crashes, and no standing-gun aim without a target.
- **Walks, lights and look:** scrubbing, pausing or changing speed slides an actor along a walk in its standing pose (no crouched walk yet; blocked walks also slide). Lights are omnidirectional, cast no shadows, cannot move over time, and cannot toggle world lamps. The Look pass operates on the finished image, so exposure shift cannot recover clipped highlights, easing on look keys is fixed to smooth, and BF6-only controls (tone curve, bloom, ambient occlusion, reflections, fixed exposure) are unavailable or hidden. Animals as actors are not supported yet.

## Notices

GTA6 Director started from BF6 Director's editor, timeline, camera paths and film format, and builds in-memory hooks with [KinHook](https://github.com/Marayco/KinHook). Research and data references draw on [ViceHook](https://github.com/0x000NULL/vicehook), [Kerosene](https://github.com/ACDevkit/Kerosene) and [GTA VI Landmarks Data](https://map.gtadb.org). Dear ImGui and third-party sources keep their own licences; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Grand Theft Auto and Rockstar Games are trademarks of Take-Two Interactive. This project is not affiliated with or endorsed by Take-Two Interactive or Rockstar Games. The screenshots in `assets/screenshots/` are captured from the game, and the artwork shown belongs to Take-Two Interactive / Rockstar Games. This repository ships no game files and does not currently declare a repository-wide licence.
