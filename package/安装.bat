@echo off
setlocal
rem Two supported layouts:
rem   A) extract the zip directly into the game root  ->  this file sits next to mhgurecomp.exe
rem   B) put the whole extracted folder inside the game root
set "HERE=%~dp0"
set "ROOT=%HERE%.."
if exist "%HERE%mhgurecomp.exe" set "ROOT=%HERE%"
if not exist "%ROOT%\mhgurecomp.exe" (
  echo [ERROR] Cannot find mhgurecomp.exe.
  echo   Extract this zip INTO the game root, or put the whole folder inside the game root.
  pause
  exit /b 1
)
set "SRC=%HERE%engine_modules\riseaim"
set "DST=%ROOT%\engine_modules\riseaim"
if not exist "%DST%" mkdir "%DST%"
copy /Y "%SRC%\riseaim.dll" "%DST%\" >nul
copy /Y "%SRC%\rise_aim.ini" "%DST%\" >nul
if not exist "%ROOT%\engine_modules\enabled.txt" type nul > "%ROOT%\engine_modules\enabled.txt"
findstr /x /c:"riseaim" "%ROOT%\engine_modules\enabled.txt" >nul 2>&1
if errorlevel 1 echo riseaim>> "%ROOT%\engine_modules\enabled.txt"
echo.
echo Installed to %DST%
echo Start the game, then check log.txt for:  [riseaim] v1.0.3
echo.
pause
