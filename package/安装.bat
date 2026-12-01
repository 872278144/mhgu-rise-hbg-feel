@echo off
setlocal
rem Place this mod folder in the game root (next to mhgurecomp.exe), then run this file.
set "ROOT=%~dp0.."
if not exist "%ROOT%\mhgurecomp.exe" (
  echo [ERROR] Put this folder inside the game root where mhgurecomp.exe is.
  pause
  exit /b 1
)
set "SRC=%~dp0engine_modules\riseaim"
set "DST=%ROOT%\engine_modules\riseaim"
if not exist "%DST%" mkdir "%DST%"
copy /Y "%SRC%\riseaim.dll" "%DST%\" >nul
copy /Y "%SRC%\rise_aim.ini" "%DST%\" >nul
findstr /x /c:"riseaim" "%ROOT%\engine_modules\enabled.txt" >nul 2>&1
if errorlevel 1 echo riseaim>> "%ROOT%\engine_modules\enabled.txt"
echo Installed to %DST%
echo Start the game and check log.txt for: [riseaim] v1.0.3
pause
