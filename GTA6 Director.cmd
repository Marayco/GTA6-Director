@echo off
if not exist "%~dp0scripts\gta6.ps1" (
  echo The rest of GTA6 Director is not beside this file. Unpack the whole zip into a folder, then start it from there.
  if "%~1"=="" pause
  exit /b 1
)
if "%~1"=="" goto menu
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\gta6.ps1" %*
exit /b %errorlevel%

:menu
title GTA6 Director
rem One block, which cmd reads whole before it runs it: an update replaces this file meanwhile.
(
  powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\gta6.ps1" launcher
  if errorlevel 1 (
    pause
    exit /b 1
  )
  exit /b 0
)
