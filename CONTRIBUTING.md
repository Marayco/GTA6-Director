# Contributing

Help is welcome, and a lot of it needs no code. For anything bigger than a small fix, open an issue first so we can agree on it before you put time into it.

## What helps most

1. Trying it on your PC. Open an issue with your graphics card, screen size and Windows scaling, and what did and did not work.
2. Bug reports with steps that make the bug happen again.
3. Fixes to the interface. You can build and test it without the game.
4. Anything under [Active bugs](README.md#active-bugs).

## Report a bug

Right after it happens, choose **Help > Save diagnostic** in Director. It saves one zip in `Documents\GTA6 Director\Diagnostics`, and **Help > Open diagnostic folder** shows it. **Help > Change diagnostic folder** puts it somewhere else. Add the zip to the [bug form](https://github.com/Marayco/GTA6-Director/issues/new/choose) and write what went wrong.

If the game has crashed or hangs, open **GTA6 Director.cmd** and press **D** then **Enter**. It asks what went wrong and which film it happens in, and makes the same zip. Nothing is sent by itself.

The plugin zip for a mod loader has no launcher and can't make that zip. Choose **Help > Open log folder** and add the end of `gta6director.log`. It has your Windows user name in it, so look through it first.

In the zip:

- `report.txt`, which begins with your last game starts and recordings and what does not work
- the logs of the last sessions, and what Director says about itself if the game is open
- your settings, and which of them you changed
- the program that runs the game: its name, version, folder, and the options it was started with. Folders, links, names and any other text in them are left out
- mods and other libraries beside the game and in it: names, sizes, dates and versions, not what is in them
- Windows version, graphics card, memory, screens, antivirus, and overlay programs that are running
- what Windows wrote down if the game crashed in the last three days
- if the game stood still for 8 seconds or longer: where its threads were, as names of libraries and places in them
- the film you had open or picked, with as much of its recorded movement as fits

Your Windows user name, the name of your PC and mail addresses are taken out. Film names, folder names, dates and times are not, so look through it before you post it. Please don't attach game files, saves or crash dumps.

## Build it

You need the tools listed in the README under [Install](README.md#install), "Build it from source". You don't need the game to build or to run the tests.

```powershell
git clone https://github.com/Marayco/KinHook
git clone https://github.com/YOUR-NAME/GTA6-Director
cd GTA6-Director
copy local.example.json local.json
```

Set `kinhookRoot` in `local.json` to your KinHook folder, with forward slashes. Then:

```powershell
& ".\GTA6 Director.cmd" build     # about 5 minutes the first time
& ".\GTA6 Director.cmd" test      # about 2 minutes
```

`SKIP local executable check` at the end of the tests is normal.

## Work on the interface without the game

This part does not need KinHook either.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Target ui
.\build\ui\gta6-ui-lab.exe
.\build\ui\gta6-ui-lab.exe --state vehicles --shot build\vehicles.png
```

The second line opens the editor in its own window with a sample film. The third saves a picture of it in a given state. The states and other options are listed at the top of `tools/ui-lab/main.cpp`.

## Try a change in the game

Story mode only, with a spare save.

```powershell
& ".\GTA6 Director.cmd" editor    # load Director and open the editor
& ".\GTA6 Director.cmd" reload    # after a change: build it and swap it into the running game
& ".\GTA6 Director.cmd" log       # the last 40 lines of the log
```

The open film stays open through a `reload`.

## Where code goes

| Folder | What belongs there |
|---|---|
| `src/core` | What works without the game: films, camera paths, keys, timing, layout. The unit tests cover this part, so put logic here when you can |
| `src/plugin` | What runs inside the game |
| `src/ui` | The editor. It reaches the game only through `Host` in `director_ui.h`. The plugin and the lab each have their own |
| `src/shaders` | Colour, depth of field and smoke |
| `src/tool` | `gta6d.exe`, which loads the plugin and sends it commands |
| `data` | Lists of people, vehicles, places and so on, as text |

A new `.cpp` file in these folders is built without a change to the build scripts.

<details>
<summary>Add an action or a key</summary>

1. Add the action in `DirectorUi::BuildActions` in `src/ui/director_ui.cpp`. It then shows up in the action search and runs with `& ".\GTA6 Director.cmd" cmd ui action <id>`. The menus are in `src/ui/menus.cpp`.
2. To give it a key people can change, add a binding with the same id to `MakeDefaults` in `src/core/keymap.cpp`, and raise the count in `tests/keymap_tests.cpp`. Leave `F5` to `F10` free.
3. A key that also works while the editor is hidden needs a `DirectorAction` in `src/core/director_keys.*`, carried out in `src/plugin/free_camera.cpp`.
4. Add the key to the table in the README.

</details>

<details>
<summary>Add a command</summary>

Look first whether `ui action <id>` or `knob <name> <value>` already does it. If not:

1. Write a function in `src/plugin/commands.cpp` that takes the words of the command and returns a `Reply`, which is one line of JSON with `ok` in it. Wrong use returns `protocol::Error("usage: ...")`.
2. Add its name to `Execute` at the end of the file.
3. Calls into the game only work on its script thread, so put them in `script_tick::Run`.

Try it with `& ".\GTA6 Director.cmd" cmd <name>`.

</details>

<details>
<summary>Add a field to the film file</summary>

1. Add the member with its default in `src/core/film.h`.
2. In `src/core/film_io.cpp`, write it only when it is not the default. Read it with the default for films that don't have it, and hold it to sensible limits.
3. Raise `kFeatures` there, and the number in `TestTheFileAsWritten` in `tests/film_io_tests.cpp`. Leave `kVersion` alone unless an older Director could not open the file at all.
4. Change it from the editor through `doc_->EditShot("Name of the change")`, so that it is one undo step.
5. Test that it reads back as written, and that a film without it opens as before.

</details>

<details>
<summary>Add a test</summary>

Make `tests/<name>_tests.cpp` with its own `main`, using `tests/check.h`. The build finds it by its name. `tests/timecode_tests.cpp` is a short example. Tests link `src/core` only.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Target tests    # the unit tests only
.\build\tests\film_io_tests.exe                                             # one of them again
```

Clicks and keys in the editor are tested in `tests/editor_pointer_tests.py`, which runs the lab with a script of steps. It needs a lab built from the current source, so run `-Target ui` before `-Target tests`, or run `test`, which does both.

If you fix a bug that can be shown without the game, add a test that fails without your fix.

</details>

<details>
<summary>If the build takes too much memory</summary>

Set how many files compile at once, then build in the same window:

```powershell
$env:_CL_ = '/MP1'
& ".\GTA6 Director.cmd" build
```

</details>

## Style

- C++17. Warnings are errors.
- Two spaces, no tabs, lines up to about 120 characters. There is no formatter, so please don't reformat lines you are not changing.
- `PascalCase` for functions and types, `snake_case` for variables, `kName` for constants, `name_` for private members, `g_name` for globals.
- A function that can fail returns `false` and puts the reason in a `std::string* error`, in words a person can act on.
- Comments say why something is done, or what went wrong without it.
- Text in the editor is short and plain.

## Pull requests

- Start from `main` and keep each pull request to one change.
- Run `test`, and say what you tried in the lab or in the game. If you could not try it in the game, say so.
- Add a picture if the interface looks different.
- Commit messages are one line that says what changes, like "Turn front wheels along a drive's bends".
- Commits show the name and e-mail address your git is set to. GitHub can give you a [private address](https://docs.github.com/en/account-and-profile/how-tos/email-preferences/setting-your-commit-email-address).

GitHub builds each pull request and runs the same tests. I review them myself. I may ask for changes, or say no if something does not fit.

## What I won't take

- Anything for online play.
- Cheats for playing the game.
- Game files, or anything copied out of them, such as models, textures, sounds or scripts. Lists of names and ids are fine if you say where they come from.
- Code or data from another project without a licence that fits MIT. If the licence fits, say where it comes from and add it to [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Help with getting the game, or getting it to run on a PC.

## Licence

What you contribute is under the project's [MIT licence](LICENSE). You keep the copyright to it.
