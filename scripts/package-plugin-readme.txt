GTA6 Director {version}, as a plugin for a mod loader
A filmmaking editor drawn inside the running game. Work in progress: expect bugs.

WHAT YOU NEED
- Windows 10 or 11, 64-bit.
- Your own copy of Grand Theft Auto VI, Xbox Series build 1.0.2.1. Any other build is
  refused and left alone. No game files are included.
- The VISE mod loader. It has only been tested under Vodka.
- 16 GB of memory or more. Close what you do not need.
- For ProRes, WebM, GIF or fallback HEVC encoding, install FFmpeg and FFprobe
  on PATH. They are optional and are not included in this download.

INSTALL
Unpack the zip into the folder that has vise_core.dll in it. gta6director.asi must end up
in the same plugins folder as VISE's own .asi files, such as vise-menu.asi:
  plugins\gta6director.asi
  plugins\gta6director\

USE
Start the game and wait until you can move, then press F2. F2 shows and hides the editor.
It is also in the pause menu: choose GTA6 Director there, then close the menu.
Hold the right mouse button to fly. K sets a camera key, F3 plays it, Ctrl+K finds everything else.
The separate launcher is not needed.

REMOVE
Close the game, then delete plugins\gta6director.asi, plugins\gta6director.asi.stays if it is
there, and the folder plugins\gta6director.

WHERE THINGS ARE
- Films, stills, videos and settings: Documents\GTA6 Director
- The logs: plugins\gta6director\gta6director.log and pass.log beside it. Help > Open log
  folder in Director shows them.

IF F2 DOES NOTHING
- Look at the end of gta6director.log. Another script mod, such as the original ViceHook.dll,
  can hold the same place in the game: take it out and restart the game.
- An antivirus may have taken gta6director.asi or gta6d.exe away.
- If the pointer is held in the middle of the window, VISE's own mouse and keyboard plugin
  (vise-mnk) uses F2 too. Change Director's key under Settings, Keys.

SOURCE, HELP AND BUGS
https://github.com/Marayco/GTA6-Director
Please add the end of gta6director.log to a bug report. It has your Windows user name in it,
so look through it first. This edition has no launcher and cannot make the diagnostic zip.

Not affiliated with VISE, Take-Two Interactive or Rockstar Games. Licences are in
plugins\gta6director\licences.
