GTA6 Director {version}
A filmmaking editor drawn inside the running game. Work in progress: expect bugs.

WHAT YOU NEED
- Windows 10 or 11, 64-bit.
- Your own copy of Grand Theft Auto VI, Xbox Series build 1.0.2.1.
  Any other build is refused and left alone. No game files are included.
- 16 GB of memory or more. Close what you do not need.
- For ProRes, WebM, GIF or fallback HEVC encoding, install FFmpeg and FFprobe
  on PATH. They are optional and are not included in this download.

START
1. Unpack the whole zip into any folder.
2. Start the game.
3. Double-click "GTA6 Director.cmd" and press Enter. It waits until the game is loaded.
4. Go back to the game. F2 shows and hides the editor. Hold the right mouse button to fly.
   K sets a camera key, F3 plays it, Ctrl+K finds everything else.

UPDATE
The menu says when a new version is out: press U, then Enter. It downloads the new version from
GitHub into this folder. Films and settings stay. If the game is open, restart it afterwards.
To know that, the menu asks GitHub for the newest versions and their notes each time you open it.

TAKE IT OUT AGAIN
Open PowerShell in this folder and run:  & ".\GTA6 Director.cmd" eject
Closing the game does the same. Nothing is installed: delete the folder to remove it, and
%LOCALAPPDATA%\GTA6 Director if it is there.

WHERE THINGS ARE
- Films, stills, videos and settings: Documents\GTA6 Director
- The log: program\live\gta6director.log
  (%LOCALAPPDATA%\GTA6 Director\program\live when this folder cannot be written to)

IF IT DOES NOT START
- Windows may say that it protected your PC, because the files are not signed. Choose
  "More info", then "Run anyway".
- It keeps waiting although you can move: the program that runs your game is not one that
  Director knows. It looks for Vodka and the programs like it, and was only tested under
  Vodka itself.
- An antivirus may stop gta6d.exe, because it loads a library into another program.
  That is how the editor gets into the game. The source is public if you want to check
  or build it yourself.

SOURCE, HELP AND BUGS
https://github.com/Marayco/GTA6-Director
For a bug, choose Help > Save diagnostic in Director, or press D in the menu if the game has
crashed, and add the zip it makes. It has the logs, your settings, and facts about your PC, your
mods and the program that runs the game. Your Windows user name is taken out of it, film names and
folder names are not, so look through it first. Double-clicking "Save diagnostic.cmd" does the same
as D.

Not affiliated with Take-Two Interactive or Rockstar Games. Licences are in the
licences folder.
