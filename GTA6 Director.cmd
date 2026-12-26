@echo off
if not exist "%~dp0scripts\gta6.ps1" (
  echo The rest of GTA6 Director is not beside this file. Unpack the whole zip into a folder, then start it from there.
  if "%~1"=="" pause
  exit /b 1
)
if "%~1"=="" goto menu
rem An update replaces this file while it runs, so cmd has to have read all that is left of it: one line, or one block.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\gta6.ps1" %* & call exit /b %%errorlevel%%

:menu
title GTA6 Director
(
  powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\gta6.ps1" launcher
  if errorlevel 1 (
    pause
    exit /b 1
  ) else exit /b 0
)
