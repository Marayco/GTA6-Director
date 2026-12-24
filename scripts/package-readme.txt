GTA6 Director {version}
A filmmaking editor drawn inside the running game. Work in progress: expect bugs.

WHAT YOU NEED
- Windows 10 or 11, 64-bit.
- Your own copy of Grand Theft Auto VI, Xbox Series build 1.0.2.1, running under Vodka.
  Any other build is refused and left alone. No game files are included.
- 16 GB of memory or more. Close what you do not need.

START
1. Unpack the whole zip into any folder.
2. Start the game through Vodka and wait until you can move.
3. Double-click "GTA6 Director.cmd" and press Enter.
   F2 shows and hides the editor. Hold the right mouse button to fly.
   K sets a camera key, F3 plays it, Ctrl+K finds everything else.

TAKE IT OUT AGAIN
Open PowerShell in this folder and run:  & ".\GTA6 Director.cmd" eject
Closing the game does the same. Nothing is installed: delete the folder to remove it.

WHERE THINGS ARE
- Films, stills and videos: Documents\GTA6 Director
- The log: program\live\gta6director.log
  (%LOCALAPPDATA%\GTA6 Director\program\live when this folder cannot be written to)

IF IT DOES NOT START
- "The game is not running": start it through Vodka first. If you run Vodka as
  administrator, run the .cmd as administrator too.
- An antivirus may stop gta6d.exe, because it loads a library into another program.
  That is how the editor gets into the game. The source is public if you want to check
  or build it yourself.

SOURCE, HELP AND BUGS
https://github.com/Marayco/GTA6-Director
Please add the end of the log to a bug report.

Not affiliated with Take-Two Interactive or Rockstar Games. Licences are in the
licences folder.
