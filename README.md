# GTA6 Director

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE) ![Platform: Windows x64](https://img.shields.io/badge/platform-Windows_x64-blue.svg) ![Status: work in progress](https://img.shields.io/badge/status-work_in_progress-orange.svg)

A filmmaking editor drawn inside the running game: fly a free camera, key camera paths on a timeline, stage actors and vehicles, record live takes, and export stills or video.

It already makes finished shots, but expect bugs. The ones I'm working on are under [Active bugs](#active-bugs). If something else breaks, [open an issue](https://github.com/Marayco/GTA6-Director/issues/new/choose). If you want to help, see [CONTRIBUTING.md](CONTRIBUTING.md).

It is for story mode only and has nothing for online play. No game files are included, and you need your own copy of the game.

[Download the newest version](https://github.com/Marayco/GTA6-Director/releases/latest) and follow [Install](#install).

<p align="center">
  <img src="assets/showcase.gif" width="100%" alt="Five shots: a man sitting beside a red convertible, two people on a dock, a man running on the beach, a white supercar doing a burnout, and two cars parked on a neon street at night">
</p>

<table><tr>
  <td width="20%"><img src="assets/screenshots/airfield.jpg" width="100%" alt="A soldier with a rifle standing on a loader at an airfield in low evening sun, another lying in front of the camera, and five more beside an armoured truck"><br><sub>Still.</sub></td>
  <td width="20%"><img src="assets/screenshots/airfield-depth.jpg" width="100%" alt="The same picture as depth, near things dark and far things light"><br><sub>Depth.</sub></td>
  <td width="20%"><img src="assets/screenshots/airfield-green-screen.jpg" width="100%" alt="The soldiers and the truck of the same picture on plain green"><br><sub>Green screen.</sub></td>
  <td width="20%"><img src="assets/screenshots/airfield-matte.jpg" width="100%" alt="The soldiers and the truck of the same picture in white on black"><br><sub>Matte.</sub></td>
  <td width="20%"><img src="assets/screenshots/airfield-clean-plate.jpg" width="100%" alt="The same airfield without the soldiers and the truck"><br><sub>Clean plate.</sub></td>
</tr></table>

## Active bugs

These are in the newest release and I'm working on them:

- Grenades you throw are not replayed, and scenery that gets destroyed stays destroyed when the film plays again
- Parked cars nobody drove are not recorded, so blowing one up is missing from the film
- Shots fired from a vehicle, silencers and reload sounds are not recorded
- Police cars nobody sits in can be missing from a recording
- The game can stop answering right after the editor opens. If it does, save a diagnostic after the next start and open an [issue](https://github.com/Marayco/GTA6-Director/issues)
- Parachutes and some cutscenes can still play back wrong
- The wheels of a recorded car can sink into the road while it stands
- Loose objects that touch can fly off in an exported video
- Horns, sirens, radios and animals are not recorded
- A video on a screen runs on its own, not with the timeline, and other copies of the same screen nearby light up too
- The rings and boxes around actors and cars can slip off while you turn the camera with frame generation on

<details>
<summary>Smaller bugs</summary>

- It can take about 20 seconds until everybody is there after a film with a recorded street is opened
- Dents of a recorded car only show when the film plays through the crash, not after a jump past it
- Loose tyres and small flames of an exploded car can still lie there when the film plays again
- A drive that was recorded while the place was still loading can hit things when it plays
- Climbing out of a car that lies on its side or roof looks wrong for a moment
- A film can play up to 13 % too fast when the game stutters
- A character recorded in a mission's clothes can wear their own clothes in the film
- Walking actors slide while you drag the playhead, and when World speed is not 1
- Actors who walk or run along a path can slide or limp in an exported video, most of all at 60 fps or with several blur samples. People you recorded by playing them keep their real steps, as long as the take is set to **Real movement**
- An actor who is shot dead falls a little stiffly in an exported video
- A car's wheels and number plate can change when a film is opened again, unless you picked them yourself, and people can stand up to 10 cm higher or lower than before
- A dark film can come out brighter or darker after the game was started again. Export the shots of one scene in one session
- The game's own messages, like the autosave notice, can end up in a still or a video, or make its brightness jump. Check your exports
- With strong ReShade colours the game's own full-screen notices may not close by themselves. Press **Shift** to close them
- Some LED walls lie on their back when you place them. Tilt them up
- A video on a screen is hard to see in daylight. Raise the brightness of the screen
- After a jump far across the map, the note that the place is still loading can be missing. Wait until it looks complete before you take a still

</details>

## Features

- Free camera with mouse or controller, camera paths on a timeline, and ready-made moves
- Cameras that follow somebody, keep them in frame or ride on a car, and handheld and vertical phone cameras
- Actors with their own clothes, faces, poses, walks and animations, and props you can place
- Videos on LED walls, TVs, cash machines and phones, the game's own or yours
- Cars, boats, planes and helicopters that follow a path you draw
- Record yourself playing and use it as a take, with your real body movement
- The six lights of the game's photo mode, weather, time of day, speed ramps, LUTs, depth of field and overlays
- Stills and video with sound, with depth, matte and green screen as files of their own
- Saved scenes sorted into projects, and several scenes joined into one video

<p align="center">
  <img src="assets/screenshots/editor.jpg" width="100%" alt="GTA6 Director open inside the running game with an actor perched on an SUV hood outside a storefront, cameras and actors on the left, Camera properties on the right, and a multi-track timeline along the bottom">
</p>

<details>
<summary>More screenshots</summary>

<table><tr>
  <td width="50%"><img src="assets/screenshots/actor-cash-rain.jpg" width="100%" alt="An actor in a jersey throwing dollar bills in the rain outside a pawn shop with cash scattered across the wet pavement beside an SUV"><br><sub>An actor throwing cash with floor bills scattered around his mark.</sub></td>
  <td width="50%"><img src="assets/screenshots/c-actor-smoking.jpg" width="100%" alt="A custom C Actor dressed in a white hoodie, black shorts and slides smoking outside Ernesto's Pawn Shop with other actors and cars behind him"><br><sub>A custom C Actor dressed piece by piece, playing a smoking scene.</sub></td>
</tr><tr>
  <td width="50%"><img src="assets/screenshots/actor-rifle-pose.jpg" width="100%" alt="Three actors staged outside a pawn shop with two parked cars, the center actor holding a rifle overhead"><br><sub>Actors staged together with weapon poses and vehicle props.</sub></td>
  <td width="50%"><img src="assets/screenshots/drift-smoke.jpg" width="100%" alt="A blue coupe drifting across concrete in a parking garage surrounded by thick rear tire smoke"><br><sub>Recorded drift playback with rear tire smoke.</sub></td>
</tr><tr>
  <td width="50%"><img src="assets/screenshots/phone-overlay.jpg" width="100%" alt="A drifting blue coupe framed with the handheld phone overlay showing a timer, record button and zoom pills"><br><sub>Handheld phone overlay with live playhead timer and zoom controls.</sub></td>
  <td width="50%"><img src="assets/screenshots/plane-flight.jpg" width="100%" alt="A biplane banking high over palm trees against dramatic clouds"><br><sub>A biplane following a drawn flight path.</sub></td>
</tr><tr>
  <td width="50%"><img src="assets/screenshots/boat-drive.jpg" width="100%" alt="A boat driving under a steel bridge across sunlit water with its wake behind it"><br><sub>A boat following a drawn drive on the water.</sub></td>
  <td width="50%"><img src="assets/screenshots/helicopter-flight.jpg" width="100%" alt="A helicopter flying over suburban rooftops and power lines"><br><sub>A helicopter flying along a drawn elevated path.</sub></td>
</tr><tr>
  <td width="50%" align="center"><img src="assets/screenshots/vertical-drift.jpg" width="60%" alt="Vertical 9:16 phone view of a silver supercar shooting flames from its exhaust through dense tire smoke"><br><sub>Vertical 9:16 phone mode with dense tire smoke.</sub></td>
  <td width="50%" align="center"><img src="assets/screenshots/vertical-smoke-light.jpg" width="60%" alt="Vertical 9:16 phone view of a supercar surrounded by violet-lit tire smoke"><br><sub>Vertical 9:16 phone mode with coloured smoke light.</sub></td>
</tr></table>

</details>

## Install

You need 64-bit Windows 10 or 11, 16 GB of memory, and your own copy of Grand Theft Auto VI, already running on the PC. Only the Xbox Series build `1.0.2.1` works, and I have only tested it under Vodka. Getting the game to run is not something this project does or helps with.

Get `GTA6-Director-<version>-win-x64.zip` from the [releases page](https://github.com/Marayco/GTA6-Director/releases/latest), then:

1. Unpack the whole zip into a folder with a short path, like `C:\GTA6-Director`. It does not run from inside the zip.
2. Start the game and wait until you can move.
3. Double-click **GTA6 Director.cmd**. Press **Enter** to open Director, or **S** then **Enter** to pick a saved scene.
4. Go back to the game window. The editor is open.

Inside the game, `F2` opens and closes the editor.

The launcher says when a new version is out. Press **U** then **Enter** and it installs it; your films and settings stay. To know that, it asks GitHub for the newest versions and their notes each time you open it.

<details>
<summary>Build it from source</summary>

You need Git, and Visual Studio 2022 or newer (Community or Build Tools) with "Desktop development with C++" and a Windows SDK. Python 3.9 or newer is only needed for the tests.

```powershell
git clone https://github.com/Marayco/KinHook
git clone https://github.com/Marayco/GTA6-Director
cd GTA6-Director
copy local.example.json local.json
```

1. Open `local.json` and set `kinhookRoot` to your KinHook folder. Write the path with forward slashes, like `C:/Tools/KinHook`.
2. Run `& ".\GTA6 Director.cmd" build`. The first build also builds KinHook and takes a few minutes.
3. Start it as above.

Press **U** in the launcher to update from GitHub and rebuild. It stops if you have changed files yourself. KinHook is not updated with it.

</details>

## Your first shot

1. Stand somewhere you like in story mode, with no mission running. In a mission the game can cut to a scene somewhere else; **World > Hold the mission** ends that. `F2` opens the editor if it is not open yet. A new film has one camera and is 10 seconds long.
2. Hold the right mouse button and fly with `W` `A` `S` `D`, `E` for up and `Q` for down. The wheel zooms.
3. Press `K`. That is your first camera key.
4. Click the ruler above the timeline a few seconds further on, fly somewhere else and press `K` again.
5. Press `F3` to watch it.
6. `Ctrl+S` saves the film. The first time it asks for a name and a project.
7. **File > Export video** makes an MP4 in `Documents\GTA6 Director\Videos`. 720p at 24 fps is quick for a first test, and `Esc` stops it.

`F1` lists the keys and `Ctrl+K` searches everything the editor can do.

## If something goes wrong

- It keeps waiting although you can move: the program that runs your game is not one that Director knows. It looks for Vodka and the programs like it.
- It says Windows does not let it see into the game: the game runs as administrator. Start **GTA6 Director.cmd** as administrator too.
- Windows says it protected your PC: the files are not signed. Choose "More info", then "Run anyway". Smart App Control has no such button and blocks every unsigned program.
- An antivirus program blocks `gta6d.exe`: it loads a DLL into the game, which is what cheats do too. The source is here if you want to check it or build it yourself.
- The editor stands still: the game is in its own menu, loading or showing a message. It goes on when that is gone.
- After **Hold the mission** the game can load for up to two minutes and put you somewhere else. It goes on by itself.
- `F3` does nothing: the camera needs two keys.
- An export stands still at first: it waits up to two minutes for the place to load, then goes on by itself.
- An export is very slow or stops: the PC is short of memory. Close other programs.
- Actors stop playing their scenes after a few hours: restart the game and the film comes back.
- You opened a film and see nothing of it: **View > Jump camera to scene**.
- The picture is far too bright or too dark after a jump on the timeline: press `Space` and let it play for a second.
- Looks, stills and videos come out grey: HDR is on. Turn it off in the settings of the program that runs the game and start the game again.
- The whole picture is white or black after you load in: this can happen when the PC runs short of memory while the game starts. Close other programs and restart the game.

For anything else, use **Help > Save diagnostic** right after it happens. It saves one zip with the logs, your settings, facts about your PC and the film you have open, and **Help > Open diagnostic folder** shows it. If the game has crashed or hangs, press **D** in the launcher instead. Double-clicking **Save diagnostic.cmd** beside it does the same. The plugin zip for a mod loader has no launcher and can't make that zip: add the end of `gta6director.log` from **Help > Open log folder**. [Open an issue](https://github.com/Marayco/GTA6-Director/issues/new/choose) and add it there. [CONTRIBUTING.md](CONTRIBUTING.md#report-a-bug) says what is in the zip.

## Before you run it

Director loads its own DLL into the running game and hooks functions in memory. It does not change any of the game's files. The DLL is unsigned and cheats load the same way, so Windows or an antivirus program may warn about it or block it. If you are not sure, read the source and build it yourself.

Use it in story mode only. It has no online features, and nothing in the code stops you from loading it in an online session, so don't.

While the editor is open it can hide your character, move them across the map and keep the wanted level at zero. Stars you had before come back, with the police, when you record or close the editor. The game may autosave during that, so use a spare save.

It writes films, stills, videos and settings to `Documents\GTA6 Director` (a project is a folder in `Films`), and two logs, `gta6director.log` and `pass.log`: in `program\live` with the launcher, in `plugins\gta6director` with a mod loader and in `build\live` when you built it yourself. The logs have your Windows user name in them; the zip from **Help > Save diagnostic** does not. To remove it, close the game and delete the files you unpacked, and `%LOCALAPPDATA%\GTA6 Director` if it is there. Your films, stills and videos stay in `Documents\GTA6 Director` until you delete that folder too. It leaves nothing in the registry.

## Controls

<details>
<summary>Keys</summary>

Hold the right mouse button to fly. Director leaves `F5` to `F10` alone. Most keys can be changed in Settings > Keys.

| Key | Does |
|---|---|
| `F2` | Toggle the editor and free camera (or end a recording) |
| `F12` | Record yourself playing, or end the recording |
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
| `X` | On the Light page: move the light with the flying controls, or the camera again |
| `M` / `Alt+M` | Add or remove a marker |
| `Ctrl+Left` / `Ctrl+Right` | Jump to the previous or next marker |
| `Shift+Left` / `Shift+Right` | Step one second |
| `Shift+B` | Dip to 10% speed around the playhead |
| `I` / `O` | Mark In and Out |
| `[` / `]` | Step between keys on the selected track |
| `Alt+[` / `Alt+]` | Trim film start / end to the playhead |
| `Ctrl+K` / `Ctrl+O` / `Ctrl+S` | Search actions / open the saved scenes / save |
| `Ctrl+Z` / `Ctrl+Y` | Undo / redo |
| `Ctrl+D` | Duplicate the picked actor |
| `G` | Framing guides |
| `H` | Show only the picture (`Esc` brings the panels back) |
| `P` | Take a still |
| `F1` | List of all keys |
| `F11` | Maximize within the desktop work area (keeps taskbar visible) |

With an Xbox controller connected, it flies the free camera. `F1` then lists its buttons too, and **Settings > Flying** changes them.

Right-click **Play Cine** for preview options, and **Ctrl+right-click** an actor in the picture for its context menu.

</details>

<details>
<summary>Tips for focus, camera moves and export</summary>

- Focus: search for **DOF** on the Look page and pick a face, a vehicle or **Follow pin**. Lower the f-number for more blur. Key **Focus distance** twice for a focus pull.
- **Depth bokeh**, in **Look > Depth of field**, blurs by real depth instead of using the game's lens. Turn on **Show focus** to see what is sharp while you set it. It never shows in an export or a preview.
- ReShade works with Director. Its effects are in your stills and videos, and its menu is not.
- **Look > Overlays** lays film burns, light leaks, dust, tape and other looks over the picture. Move and stretch one on the timeline, and pull its upper corners to fade it. At most four show at a time. A look you keep under your own name is in `overlays.json`, beside `settings.json`.
- With **Overlays** lit under **Layers**, a still or a video has each overlay as a file of its own beside it, and the picture without them. A name ending in (Screen), (Add) or (Multiply) says how to lay it over that; the others are PNGs with transparency. Glitches, a photocopy and waves that follow the picture change the picture itself and get no file.
- **Edit > Create camera move** makes a dolly or an orbit you can edit. Set In and Out first to choose its length.
- **One video** in the render queue joins the scenes in it into one file, with straight cuts or crossfades.
- **Timeline > Time effects** freezes the scene between In and Out while the camera keeps moving.
- **File > Open a film** lists the saved scenes by project. Drag scenes onto a project to move them, or right-click one to rename, duplicate or delete it (`F2`, `Ctrl+D`, `Delete`). Deleted scenes go to the recycle bin. Folders you make in `Films` yourself are projects too. **Export...** in the menu of a project or a scene puts it into one `.g6scenes` file with its recordings, LUTs and videos, and **Import...** takes such a file in.
- **File > Export camera motion** writes a camera script for Blender or After Effects. I have not opened either one there yet.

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

In the zip download, read `program` where it says `build`. `build`, `test`, `package` and `scripts\save-study.ps1` need the source.

```powershell
& ".\GTA6 Director.cmd" build                  # compile everything
& ".\GTA6 Director.cmd" test                   # compile and run offline tests (no game needed)
& ".\GTA6 Director.cmd" package                # build and pack the download
& ".\GTA6 Director.cmd" play                   # attach to the running game
& ".\GTA6 Director.cmd" editor                 # attach and open the editor
& ".\GTA6 Director.cmd" scenes                 # attach and open the saved scenes
& ".\GTA6 Director.cmd" reload                 # swap a new plugin build into the running game
& ".\GTA6 Director.cmd" eject                  # unload the plugin
& ".\GTA6 Director.cmd" cmd film state         # run one plugin command
& ".\GTA6 Director.cmd" drive "key F2, wait 500"  # send real input to the game window
& ".\GTA6 Director.cmd" shot picture.png       # capture the game window
```

`build\tool\gta6d.exe` also drives the editor over a named pipe with the game window in the background, without moving the desktop pointer or stealing focus. `& ".\GTA6 Director.cmd" cmd ...` does the same as `gta6d cmd ...`:

| Command | Does |
|---|---|
| `gta6d cmd ui show`, `ui page <name>`, `ui action <id>` | Open the editor, switch pages, or trigger any action |
| `gta6d cmd ui do "move 580,243; click; type techno; key Enter"` | Drive pointer and keys one frame per step (`ui hands off` releases input) |
| `gta6d cmd frame save <name> editor` | Save a PNG of the presented frame into `build\live\shots` |
| `gta6d cmd frame save <name> depth` | Save a grayscale depth preview and report the centre distance in metres |
| `gta6d cmd film copy <name>` | Save a separate film without changing the current filename or overwriting an existing film. `"Military/Night watch"` puts it in a project |
| `gta6d cmd film open <name>` | Open a saved film (refused while the open one has changes that are not saved or copied). `"Military/Night watch"` is the one in that project; a name alone is the one without a project, else the only one of that name |
| `gta6d cmd film list [<project>]` | List the projects and the saved scenes |
| `gta6d cmd film project <name> <project>\|none` | Move a saved scene to a project (made when there is none of that name), or out of its project |
| `gta6d cmd still export [samples=8] [parts=2] [path]`, `still state`, `still cancel` | Take a still, see how far it is, or stop it |
| `gta6d cmd still export layers=depth,green,matte,clean,overlays [depth-far=50] [who=3,7] [path]` | Take a still with files of its own for the depth (white at `depth-far` metres), a green screen, a matte, a clean plate and the film's overlays. `layers=all` is all of them, and `who` names the actors and vehicles cut out (everyone without it) |
| `gta6d cmd overlay`, `overlay kinds`, `overlay add <kind or look> [<first frame> [<frames>]]`, `overlay set <item> amount 60`, `overlay remove <item>` | List the film's overlays or the kinds there are, add one, change it, or take it out. `overlay key`, `unkey` and `shuffle` too |
| `gta6d cmd film bokeh [radius highlights blades]` | Check the live depth status or set radius (0–24, 0 disables), highlights (0–1) and blades (0 for round or 3–9) |
| `gta6d cmd film light add [x y z] [stage\|reflector\|flash\|ring\|softbox\|bulb]` | Add a light: one of the six, or a plain point light |
| `gta6d cmd film light <item> preset\|intensity\|range\|hue\|saturation\|inner\|outer\|rotate\|size <value>` | Set a row of the Light page. `snap` puts the light at the camera, `default` restores its preset |
| `gta6d cmd limbs [actor]` | List the limbs that go through something at the playhead: which, into what, and how many centimetres |
| `gta6d cmd film fit <actor> [limb]` | Fit an actor to what it sits or leans on, or bring one limb out (`right shin`), as one undo step |
| `gta6d cmd game key W 1500` | Hold a game key for a duration (milliseconds) |
| `gta6d cmd game notice [answer\|on\|off]` | Check, answer, or toggle the notice watcher |
| `gta6d cmd car ...`, `film ...`, `fly to ...`, `knob ...` | Control vehicles, the film, camera and knobs directly |

To keep a study before starting the next film, pause on a camera with at least two keys. Run `powershell -ExecutionPolicy Bypass -File scripts\save-study.ps1 -Name FocusPull01 -Depth`. This saves a named film in Films and a copy with the still and silent 1080p/24 camera-range MP4 in Videos/Studies. The optional depth preview uses the current frame. Choose a new name each time.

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
| `data` | Ped, face, scenario, duo, performance, vehicle, vehicle-part, weapon, wardrobe and place lists |
| `tests` | Offline test programs |
| `scripts` | Build and live-session PowerShell scripts |
| `assets/screenshots` | In-game screenshots used in this README |
| `third_party` | Dear ImGui and VISE's plugin header, each under its own licence ([notices](THIRD_PARTY_NOTICES.md)) |

</details>

## Good to know

- Director works with game build `1.0.2.1`. I update it when the game changes.
- A film can be up to one hour long, and an MP4 up to 4096 x 2304. PNG frames can be larger.
- Depth, matte, green screen and depth bokeh need a picture from 16:10 to 32:9.
- Windows N and KN need the Media Feature Pack for MP4. Game audio needs Windows 10 version 2004 or later.
- While a film with a recorded street is open, the game's own people and traffic near you are hidden. They come back when you close the editor or start a recording.

## Notices

GTA6 Director started from BF6 Director's editor, timeline, camera paths and film format, and builds in-memory hooks with [KinHook](https://github.com/Marayco/KinHook). Much of how it talks to the game, and most of its lists, come from [Kerosene](https://github.com/ACDevkit/Kerosene) and [ViceHook](https://github.com/0x000NULL/vicehook). The named places come from [GTA VI Landmarks Data](https://map.gtadb.org). Thank you to everyone behind them. Dear ImGui and third-party sources keep their own licences; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Grand Theft Auto and Rockstar Games are trademarks of Take-Two Interactive. This project is not affiliated with or endorsed by Take-Two Interactive or Rockstar Games. The screenshots in `assets/screenshots/` are captured from the game, and the artwork shown belongs to Take-Two Interactive / Rockstar Games. This repository ships no game files.

GTA6 Director is under the [MIT licence](LICENSE). That covers the code, not the screenshots or the names that come from the game.
