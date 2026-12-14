# Builds SNCasual.dll with the CMake presets and writes build.log in the project root.
#
#   .\tools\build.ps1                     configure + build (release)
#   .\tools\build.ps1 -BuildOnly          build only, after a first configure
#   .\tools\build.ps1 -Preset debug
#   .\tools\build.ps1 -VcpkgRoot D:\vcpkg -VsDir "C:\Program Files\Microsoft Visual Studio\2022\Community"
#
# VcpkgRoot defaults to $env:VCPKG_ROOT, else ..\..\vcpkg next to this project.
# VsDir defaults to the newest Visual Studio with C++ tools that vswhere finds.
param(
    [ValidateSet("release", "debug")][string]$Preset = "release",
    [switch]$BuildOnly,
    [string]$VcpkgRoot = $env:VCPKG_ROOT,
    [string]$VsDir
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..").Path

if (-not $VsDir) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $VsDir = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    }
}
if (-not $VsDir -or -not (Test-Path "$VsDir\VC\Auxiliary\Build\vcvars64.bat")) {
    throw "Visual Studio 2022 with the C++ tools was not found. Pass -VsDir."
}
if (-not $VcpkgRoot) { $VcpkgRoot = Join-Path $root "..\vcpkg" }
if (-not (Test-Path (Join-Path $VcpkgRoot "vcpkg.exe"))) {
    throw "vcpkg not found at $VcpkgRoot. Pass -VcpkgRoot or set VCPKG_ROOT."
}
$VcpkgRoot = (Resolve-Path $VcpkgRoot).Path
$ninjaDir = "$VsDir\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja"

$steps = @()
if (-not $BuildOnly) { $steps += "cmake --preset $Preset" }
$steps += "cmake --build --preset $Preset"

$script = @"
@echo off
set "PATH=${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer;%PATH%"
call "$VsDir\VC\Auxiliary\Build\vcvars64.bat" >nul
set "VCPKG_ROOT=$VcpkgRoot"
set "PATH=$ninjaDir;%PATH%"
cd /d "$root"
$($steps -join " && ")
"@
$tmp = Join-Path $env:TEMP "sncasual-build-$PID.cmd"
Set-Content -Path $tmp -Value $script -Encoding ascii
$ErrorActionPreference = "Continue"  # cmake/vcpkg write progress to stderr
try {
    cmd /c $tmp 2>&1 | ForEach-Object { "$_" } | Tee-Object -FilePath (Join-Path $root "build.log")
    $rc = $LASTEXITCODE
} finally {
    Remove-Item $tmp -ErrorAction SilentlyContinue
}
if ($rc -ne 0) { throw "Build failed (exit $rc), see build.log" }
Write-Host "Build OK: $root\build\$Preset\SNCasual.dll"
