@echo off
rem What D does in the launcher, for when the game is closed or stands still.
if not exist "%~dp0scripts\gta6.ps1" (
  echo The rest of GTA6 Director is not beside this file. Unpack the whole zip into a folder, then start it from there.
  pause
  exit /b 1
)
title GTA6 Director
rem An update may replace this file while it runs: cmd reads this block as a whole.
(
  powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\gta6.ps1" ask-diagnostic
  echo.
  pause
  exit /b
)
