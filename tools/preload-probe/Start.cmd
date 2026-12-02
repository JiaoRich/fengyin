@echo off
cd /d "%~dp0"
if not exist presets\*.fytonepack (echo Extract the entire ZIP first. & pause & exit /b 2)
if exist result.csv copy /y result.csv result-previous.csv >nul
PreloadProbe.exe
echo Finished. Please send result.csv and audio.txt if present.
pause
