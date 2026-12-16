<h1 align="center">GTA6 Director</h1>

<p align="center"><b>A filmmaking editor inside the running game.</b><br>
Fly a free camera, key camera paths on a timeline, put actors on their marks, play the move back and export it as stills and video, in an editor drawn over the game's own picture.</p>

<p align="center">
  <img src="https://img.shields.io/badge/status-in_progress-orange.svg" alt="Status: in progress">
  <img src="https://img.shields.io/badge/platform-Windows_x64-blue.svg" alt="Platform: Windows x64">
  <img src="https://img.shields.io/badge/game-Xbox_Series_1.0.2.1_under_Vodka-4b6b3c.svg" alt="Game: Xbox Series 1.0.2.1 under Vodka">
  <img src="https://img.shields.io/badge/graphics-Direct3D_12-555555.svg" alt="Graphics: Direct3D 12">
  <img src="https://img.shields.io/badge/editor-Dear_ImGui_1.88-8A2BE2.svg" alt="Editor: Dear ImGui 1.88">
</p>

## What it is

GTA6 Director is a plugin loaded into the game while it runs under Vodka. It started from BF6 Director's editor, timeline, camera paths and film files; the part that talks to the game is new, and goes through the game's own script natives: a script camera for the free camera, peds made for the film as actors, the game's time scale for frozen and slow time.

Press F2 in the game and the editor comes up over the picture. Your character stays where it is and no longer gets the keys or the mouse; F2 again gives everything back.

## Status

Checked in the running game (Xbox Series 1.0.2.1, started through Vodka) without restarting it, with real mouse and keyboard input and, since 2026-12-15, with the plugin's own hands on the editor and the game's window in the background (see [Working without the desktop](#working-without-the-desktop)):

| | |
|---|---|
| **Works** | Opening and closing the editor (F2). Flying the free camera. Keying the view and playing a camera move from the timeline (Play Cine, or Play while looking through the camera). Adding an actor from a searchable list of 2,234 people, carrying it over the floor with the pointer and putting it down; dragging it to another spot afterwards. Saving a film and opening it again: the camera's keys come back and the actor is made anew on its mark. Freezing the world and slowing it down, with the camera still flying. Depth of field on the Look page: the camera's lens with a focus distance and a blur amount, both of which can be keyed on the timeline (a focus pull) and come out in stills and videos. The sky on the World page: the time of day, the game's clock stopped or running, and one of the game's 33 kinds of weather kept until you give it back. Outfits: your character (World page) and every actor (Actor page) can be put in any of the whole outfits their model has in the game (272 for Lucia in this build), from a list; an actor's outfit is kept in the film. Scenes for actors: the animation browser (Actor page) lists 1,065 of the game's scenes for people (dancing, sitting, leaning, smoking, drinking, phone calls, workouts and so on), searched by words and chips; a scene chosen there is played on the actor at once, or put on his row of the timeline as a clip, and he goes into it where the clip starts and out of it where it ends; a scene made for a seat (a sofa, a bench, a chair, a bar stool) seats him over his mark, on a real seat or on none. Two actors together: with two actors picked (a click, then Ctrl+click), the Actor page's Together row and the right-click menu of either list what the two can do with each other. The game plays these itself, so they have no fixed course: Fight (with fists, the game's own two-person moves; with guns in their hands they fire at each other), Attack, Chase, Threaten, Attack on the ground and Knocked out, each either way round; the two leave their marks while it lasts and Stop puts them back. Under those are eleven scenes for two (on a sofa, a bench, at a table, at a bar: talking turned to each other, drinking, smoking, watching TV): the two are put beside each other on the line they stand on, fronts to the camera, in one undo step, and each plays its half. Your own character is hidden while the director's camera is on (World > Your character shows it again). Vehicles (Vehicle page): a picker with the game's 327 models in eight tabs and a search, and the versions of those that have them (police cars, taxis, wrapped ones: 60 in all); the one chosen is carried over the ground with the pointer and put down, stands on its wheels where it is put, and can be dragged, turned, hidden, made another version, removed and brought back by undo; a helicopter's rotor turns with its Engine switch; two of the film's vehicles are never put inside each other. Drives for vehicles on wheels: Draw a drive on the Vehicle page, then click the ground for each point of the way; the drive is a bar on the vehicle's row of the timeline, with its speed and the roundness of its corners, and while the film plays, and in a video, the game's own physics drive the vehicle along it with its wheels turning (a car stayed within 0.1 to 0.4 m of a 30 m drive at up to 11 m/s in the tests, a motorcycle within 0.3 m); before and after its drive the vehicle stands still, and with the film stopped or scrubbed it stands where the drive has it at that moment. People in vehicles: the Seat row on the Actor page puts an actor on a seat of one of the film's vehicles (the driver's, the passenger's, the back seats of a car that has them; one actor a seat), from the film's start or from the playhead on; an actor that is in the vehicle from a later moment walks to the door and gets in by itself when the film plays up to that moment, and sits there at once when the film is scrubbed past it; the people in a vehicle ride its drive, and a seat the vehicle does not have is refused with a note (a Banshee has two seats, an Asterope four). Holding the game's mission (World > Hold the mission): the mission that has your character is ended and kept from starting again, so the game goes on in free play with no cutscene or objective in the way. Exporting a still (File > Export still: PNG at 8 or 16 bits a channel) and a video of the camera's move (File > Export video: MP4 encoded on the graphics card, or a folder of PNG frames with a `timing.json`), frame by frame, without the editor in the picture and with the world moving at its own speed in the video. Search actions (Ctrl+K), typing in the editor, the changeable keys. Taking the plugin out, or swapping in a new build, with the editor up. Weapons for actors: the Actor page's Weapon row lists the game's 113 weapons by kind (pistols, revolvers, submachine guns, rifles, sniper rifles, shotguns, heavy weapons, thrown, melee and other), and the actor holds the one chosen, or nothing with Unarmed; the choice is kept in the film and undone like any other step. Walks for actors: Draw a walk on the Actor page (or in an actor's right-click menu), then click the ground for each point of the path; the walk is a bar on the actor's row of the timeline, as long as the path takes, and can be a walk or a run, slowed down with Pace, its corners rounded with Curve, its points dragged, extended, and its gait keyed along it. While the film plays, and in a video, the game walks the actor along the path with its own walk and run, starts, turns and stops, kept to the timeline (within about a quarter of a metre walking; a runner can be a metre off for a moment round a corner); two actors walk side by side. A scene before a walk is left for it, and a scene after it begins where the walk ends. With the film stopped or scrubbed the actor stands where the walk has him at that moment. Lights: the Lights' + (or Add a light on the Light page) puts a light of the film's own in front of the camera; its marker is dragged in the picture to where it should hang, and the page gives it one of eight colours, how bright it is (from a glow at night to what shows in daylight) and how far it reaches. On and Off at the playhead key it on the timeline, and the lights are in stills and videos as in the picture. They light people, vehicles and the ground; they cast no shadows. The picture's look (Look page): Brightness, Sharpness, Fade to black, Exposure shift, a Vignette and Film grain (how strong, how coarse, its colour, moving or still, soft or crisp), and the presets Game, Natural and Film. These are the editor's own pass over the game's finished picture, so they are in the picture, in stills and in videos, and only while the director's camera is on. Keys as in After Effects: every value that can change over the film (Brightness, Sharpness, Fade to black, Exposure shift, the vignette's and the grain's amount, the lens's focus and blur) has a diamond before its name. A click on it keys the value at the playhead and a click on a key's diamond takes that key away; the diamond is lit while the value has keys and filled on one; a keyed value moved by its slider is keyed where the playhead stands; a right-click goes to the key before or after, or removes them all. Each keyed value has a row of its keys on the timeline: a click goes to a key, a drag moves it in time, a right-click removes it. A light has the same diamonds on the Light page: before its On and Off, and before its colour, its brightness and its reach, which change over the film from key to key (a colour goes evenly from one to the next) with their rows of keys under the light's track. Record mode: Record (the button at the top, or the Record key if you choose one in Settings > Keys) gives the game back to you from the free camera; you play, a timer at the top right shows how long the recording has run, and F2 (or the Record key) ends it. The recording comes onto the timeline as one bar as long as you played, and the film is as long as the recording; it makes no camera and no keys. If you drove, the vehicle you drove is a vehicle of the film, standing where the drive began, with the recording as its drive: while the film plays, and in a video, the game drives it as you drove it, with its wheels turning and an actor of your character at the wheel, in the outfit chosen for your character on the World page (within 0.1 to 0.4 m of the recording in the tests). If you walked to the vehicle first, that actor walks the way you walked and gets in where you got in. If you were on foot, an actor of your character walks the recording, in the outfit chosen for your character on the World page. With the film stopped or scrubbed the vehicle or the actor stands where the recording has it at that moment. Recording again with the same vehicle, or on foot again, replaces that recording. Record a take on the Actor page (or in an actor's right-click menu) records for that actor instead: your character is put in the actor's place, facing as it faces, the actor waits out of sight, and the way your character goes becomes a take on the actor's row from the playhead, as long as you played. While the film plays, and in a video, the game walks the actor along the take with its own walk and run and has it stand where you stood (it came to each stop and to the take's end on time in the tests, and was up to a metre behind the take for a moment while setting off). With the film stopped or scrubbed the actor stands where the take has it at that moment. Takes are saved with the film and undone like any other step. The street around you comes with a recording: the people and the vehicles that were near you (followed up to 40 within 60 m; the nearest 8 vehicles and 10 people are kept) are items of the film of their own, passers-by with the recording as their bar; a car has its driver at the wheel and drives where it drove, with its wheels turning, and a person walks where it walked. A passer-by is in the scene from when the recording first saw it until it left: before and after, it is out of sight and nothing can hit it, so cars recorded queued on one spot each drive in their turn. Birds and other animals are left out. World > Game people switches the people and the traffic the game makes around you: off, none come and those near are taken out each second, while the film's own people and vehicles, your character's vehicles and the game's mission people stay; a recording with a street in it, and a film with one opened later, switch it off by themselves (you may switch it on again). The film survives a swap of the plugin (`gta6 reload`): the copy that leaves writes it and the copy that comes opens it, and its people and vehicles are made anew. It is also kept on disk a moment after each change, and after a crash the next game opens it again with a note. |
| **Known gaps** | A message of the game's own (a mission's subtitle, a full-screen autosave notice) is drawn into the director's picture when the game shows one, and so into stills and videos; in free play with the mission held it drew none. The game's full-screen notices ("Couldn't autosave", "Autosave successful", "Couldn't save") stop its scripts until a key is pressed, and with the editor up your key does not reach the game: the director now answers them itself, with the editor up or not (World > Answer the game's notices, on unless switched off; with it off, a chip over the picture says the game waits and its Answer it button presses the keys). It finds a notice by the picture: a notice scored 157 of 160 and the pause menu, the start screens and streets 0. The free camera goes through walls. World speed cannot go above 1×: the game clamps it. If the game shows a full-screen notice of its own during a plugin swap (`gta6 reload`) its scripts stand still, and the film's people and vehicles stay in the game as nobody's. |
| **Not there yet** | Recordings: what you did after getting out of a vehicle again is not kept; a recorded vehicle is made anew from its model (the list has every one of this build's 327), so its colours and its version are the game's choice; a vehicle of the film that you drove and then removed is put out of sight under the ground: the game keeps a vehicle you have driven and does not delete it when asked. Takes and recordings on foot: an actor replays where you went and when, not what else you did (no jump, climb, aim, shot or getting into a vehicle); where you turned on the spot it turns only when it walks on; it sets off and stops as the game's people do, which is slower than your character; a sprint is faster than an actor can be asked to run. Of the street around you only where its people and vehicles went is kept: what they did besides (a phone call, a fight, a car's lights and horn) is not, someone who stood still stands, and a passer-by is made of its model with the game's own choice of clothes and colours. The game's scenes that move two bodies as one (a hug, a kiss, a handshake): they are not scenarios, and no way to start one from outside the game's scripts was found yet. Acts and hand-played scenes for two are not kept in the film or on the timeline: they are for the moment. Single animation clips for actors (the game plays its scenes at its own pace: a scene has no speed, direction or freeze frame, and it cannot be scrubbed), an actor aiming or firing his weapon, vehicles that blow up, drives for boats and aircraft (only vehicles on wheels have drives), people getting out of a vehicle again, the places the game counts on a vehicle's roof, bonnet and boot, and the Look page's tone curve, bloom, lens distortion, ambient occlusion, reflections and fixed exposure (the editor's pass works on the finished picture and cannot reach into the game's own): their parts of the editor came over from BF6 Director and say that the game cannot reach them, or are hidden. The look: Exposure shift brightens or darkens the finished picture, so what the game had already burnt out stays white; a look key always eases smoothly (its ease cannot be chosen yet). Animals as actors. Lights: a light shines all round (no spot with a cone) and casts no shadows; where it hangs cannot be keyed (a light does not move during the film); the game's own lamps cannot be switched. Walks: an actor moved along a walk by the playhead (stopped, scrubbed, the world frozen or at another speed than 1) slides in his standing pose, his legs still; there is no crouched walk; a walk the game finds no way for (something in the way for three seconds) is slid the same way. |

## Keys

| | |
|---|---|
| F2 | The editor and the free camera, on and off |
| Right mouse button, held | Fly: W A S D, Space or E up, Ctrl or Q down, Z and C roll, R levels, Shift faster, Alt slower, the mouse to look, the wheel to zoom |
| K, or middle click while flying | Key the camera at the playhead |
| F3, F4 | Play the camera's move from its first key to its last; stop |
| N or Space | Play and pause the timeline |
| V | Look through the camera, so a plain Play moves the view too |
| Ctrl+K | Search every action of the editor |

Vodka keeps F5 to F10 for itself, so the director uses none of them. Every key can be changed in Settings.

## How it runs

`gta6d`, the project's own tool, loads the plugin into the running game from the project's build folder. Nothing is written into the game's folder or Vodka's, and nothing here starts or closes the game: you start it through Vodka as usual.

- **The game's natives.** The plugin binds the script natives of this build by their own 64-bit ids and calls them on the game's script thread, once a frame. That is ViceHook's method; see [the notes](docs/GAME.md).
- **The picture.** The editor is drawn into the frames the game presents, on its own Direct3D 12 queue, behind Vodka's frame generation.
- **Input.** Under Vodka the host reads the keyboard and the mouse itself. While the editor is up the plugin answers those reads with "nothing pressed", keeps the pointer free, and reads its own input.
- **Commands.** The plugin answers commands over a named pipe; the live workflow and its checks drive it that way.

## Working without the desktop

Everything can be done with the game's window behind other windows and nobody at its mouse or keyboard:

| | |
|---|---|
| `gta6d cmd ui show`, `ui page <name>`, `ui action <id>` | The editor, a page of it, any action of its search |
| `gta6d cmd ui do "move 580,243; click; type techno; key Enter"` | The editor's pointer and keys, a step each frame: `move X,Y` (pixels of the game's picture), `down`, `up`, `click` (`right`, `middle`), `wheel N`, `wait N` frames, `key Ctrl+Z`, `hold` and `release` a key, `type` text. While these hands are on, the machine's own mouse and keyboard are not read by the editor; `ui hands off` gives them back, and so do two idle minutes |
| `gta6d cmd frame save <name> editor` | A PNG of the frame the game presented, with the editor in it, in `build\live\shots` |
| `gta6d cmd game key W 1500` | A key held down for the game itself for that many milliseconds; the reply says how many of the host's reads saw it |
| `gta6d cmd game notice [answer\|on\|off]` | Whether the game shows one of its full-screen notices and what the editor's watch did about it; `answer` presses its keys now, `on` and `off` switch the watch |
| `gta6d cmd car ...`, `film ...`, `fly to ...`, `knob ...` | Vehicles, the film, the camera and the editor's values directly |

None of them moves the machine's pointer, presses a key on it or brings a window to the front. `gta6 drive` and `gta6 shot` are the other way (real input, a capture of the window) and need the game in front.

It refuses any executable but the one build it was made for.

## Building

You need Windows x64, the Visual Studio C++ build tools (x64) with the Windows SDK, Python 3.12 and a checkout of [xHook](https://github.com/Marayco/KinHook). Copy `local.example.json` to `local.json` and point it at xHook.

Start the game through Vodka, then double-click **GTA6 Director.cmd** at the root: it builds the director the first time and attaches it to the running game.

```powershell
.\gta6 build      # compile everything
.\gta6 test       # compile everything and run the offline tests (no game needed)
.\gta6 play       # attach the director to the running game
.\gta6 reload     # swap a new build of the plugin into the running game
.\gta6 eject      # take the plugin out again
.\gta6 cmd film state          # one plugin command
.\gta6 drive "key F2, wait 500" # real mouse and keyboard input to the game
.\gta6 shot picture.png        # a screenshot of the game window
```

## Layout

| Path | Contents |
|---|---|
| `src/core` | Portable code shared by everything: the film and its files, camera paths, keys, layout, the command protocol |
| `src/plugin` | The in-game DLL: natives, the script thread, the free camera, actors, their outfits and their scenes, vehicles, lights, the mission's hold, the editor's host, input, the command pipe |
| `src/ui` | The editor's interface, drawn with Dear ImGui |
| `src/tool` | `gta6d`: inject, eject, commands, screenshots, input |
| `tools/ui-lab` | Runs the interface in a window of its own, without the game |
| `data` | The list of ped models the actor list is made from, the list of the game's scenes and of its pairs for two, and the list of its vehicle models with their versions and sizes |
| `tests` | Offline tests, one program per file |
| `scripts` | Build and live-session scripts |
| `docs` | [What was learned about this build of the game](docs/GAME.md), and [the bugs found in it](docs/REGRESSIONS.md) |
| `third_party` | Dear ImGui, under its own licence ([notices](THIRD_PARTY_NOTICES.md)) |

## Scope

- A filmmaking tool for a game you already run. It does not start the game, and has no part in how the game is made to run.
- One fixed build. The plugin refuses any other executable.
- In-house hooking through [xHook](https://github.com/Marayco/KinHook), in memory only.
- This repository ships no game files. Dumps, databases and copies of the executable stay in `re/`, which git ignores.

## Related

BF6 Director is where the editor, the timeline, camera paths and film files come from. [ViceHook](https://github.com/0x000NULL/vicehook) and [Kerosene](https://github.com/ACDevkit/Kerosene) documented how this build's natives, cameras and peds are reached.

Grand Theft Auto and Rockstar Games are trademarks of Take-Two Interactive. This project is not affiliated with or endorsed by Take-Two Interactive or Rockstar Games.
