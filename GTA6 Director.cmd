@echo off
if "%~1"=="" goto menu
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\gta6.ps1" %*
exit /b %errorlevel%

:menu
title GTA6 Director
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\gta6.ps1" launcher
if errorlevel 1 (
  pause
  exit /b 1
)
