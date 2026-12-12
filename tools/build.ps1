[CmdletBinding()]
param(
    [string]$Compiler = 'clang',
    [string]$Python = 'python',
    [switch]$Package,
    [string[]]$Ports = @()
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
function Invoke-Compile {
    & $Compiler '-std=gnu11' '-O2' '-Wall' '-Wextra' '-I' 'src' @args '-lm'
    if ($LASTEXITCODE -ne 0) { throw "C build failed ($LASTEXITCODE)" }
}
function Invoke-Test {
    & $Python @args
    if ($LASTEXITCODE -ne 0) { throw "Test or packaging failed ($LASTEXITCODE)" }
}

Push-Location -LiteralPath $root
try {
    $target = & $Compiler '-dumpmachine'
    if ($LASTEXITCODE -ne 0 -or $target -notmatch '^x86_64-.*(mingw|windows-gnu)') {
        throw 'Use an x86_64 LLVM-MinGW or MinGW-w64 toolchain.'
    }
    New-Item -ItemType Directory -Force -Path 'build' | Out-Null
    $sources = @(
        'src/riseaim.c', 'src/adapter.c', 'src/act_hook.c', 'src/keymap.c',
        'src/pad_config.c', 'src/pad_menu.c', 'src/leftdraw_fast.c',
        'src/reload_wheel.c', 'src/aim_strafe.c', 'src/mousecam.c', 'src/sym_resolve.c'
    )
    Invoke-Compile '-shared' '-Wl,--no-insert-timestamp,--strip-debug' '-o' 'build/riseaim.dll' @sources
    Invoke-Compile '-Wno-unused-parameter' 'tests/aim_test.c' 'src/sym_resolve.c' '-o' 'build/aim_test.exe'
    Invoke-Compile 'tests/mock_host.c' '-o' 'build/mock_host.exe'
    Invoke-Compile '-municode' 'tests/port_check.c' 'src/sym_resolve.c' '-o' 'build/port_check.exe'
    Invoke-Test 'tests/run.py'
    if ($Ports.Count) { Invoke-Test 'tools/check_ports.py' @Ports }
    if ($Package) { Invoke-Test 'tools/package.py' }
} finally {
    Pop-Location
}
