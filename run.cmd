@echo off
if not exist "%~dp0build\BasketballGame.exe" call "%~dp0build.cmd"
if errorlevel 1 exit /b %errorlevel%
start "" /D "%~dp0build" "%~dp0build\BasketballGame.exe"

