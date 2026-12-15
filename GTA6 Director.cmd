@echo off
title GTA6 Director
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\gta6.ps1" play %*
echo.
pause
