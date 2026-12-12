@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Keep the extracted folder next to mhgurecomp.exe. Direct layout also works.
set "HERE=%~dp0"
set "SRC=%HERE%engine_modules\riseaim"
set "ROOT=%HERE%.."
set "DIRECT="
if exist "%HERE%mhgurecomp.exe" (
    set "ROOT=%HERE%."
    set "DIRECT=1"
)
if not exist "%ROOT%\mhgurecomp.exe" (
    echo [ERROR] Put the extracted mod folder next to mhgurecomp.exe.
    goto :failed
)
if not exist "%SRC%\riseaim.dll" goto :incomplete
if not exist "%SRC%\rise_aim.ini" goto :incomplete
set "DST=%ROOT%\engine_modules\riseaim"
set "RISEAIM_LIST=%ROOT%\engine_modules\enabled.txt"
if not exist "%DST%\" mkdir "%DST%"
if not exist "%DST%\" goto :failed
if defined DIRECT goto :enable
copy /Y "%SRC%\riseaim.dll" "%DST%\riseaim.dll" >nul
if errorlevel 1 goto :failed
if exist "%DST%\rise_aim.ini" (
    echo Kept your existing rise_aim.ini.
    goto :enable
)
copy /Y "%SRC%\rise_aim.ini" "%DST%\rise_aim.ini" >nul
if errorlevel 1 goto :failed

:enable
rem Append a complete line only if absent. Preserve other modules and UTF-8 BOM.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command ^
  "$ErrorActionPreference='Stop'; $p=$env:RISEAIM_LIST; $utf8=[Text.UTF8Encoding]::new($false,$true);" ^
  "$s=''; if ([IO.File]::Exists($p)) { $s=$utf8.GetString([IO.File]::ReadAllBytes($p)).TrimStart([char]0xFEFF) };" ^
  "if ($s.IndexOf([char]0) -ge 0) { throw 'Please use UTF-8 for enabled.txt' };" ^
  "if ($s -notmatch '(?im)^[ \t]*riseaim[ \t]*\r?$') { $nl=[Environment]::NewLine; $line='riseaim'+$nl;" ^
  "if ($s.Length -gt 0 -and !$s.EndsWith([char]10)) { $line=$nl+$line }; [IO.File]::AppendAllText($p,$line,$utf8) }"
if errorlevel 1 goto :failed
echo Installed Rise HBG Feel. Check log.txt for [riseaim] after launch.
pause
exit /b 0

:incomplete
echo [ERROR] Missing riseaim.dll or rise_aim.ini. Extract the complete archive.
:failed
echo [ERROR] Installation incomplete. Close the game and check folder permissions.
pause
exit /b 1
