# Assembles the mod at dist\Data and zips it to dist\SNCasual-<version>.zip.
# The zip's root is the Data folder contents, so MO2 "Install a new mod from an archive" takes it as is.
# Run after building the DLL (tools\build.ps1) and compiling Papyrus (tools\compile-papyrus.ps1).
param(
    [string]$BuildDir = "$PSScriptRoot\..\build\release",
    [string]$Version,
    [switch]$NoPdb
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..").Path
$data = Join-Path $root "dist\Data"

if (-not $Version) {
    $m = Select-String -Path "$root\CMakeLists.txt" -Pattern "^\s*VERSION\s+([\d.]+)" | Select-Object -First 1
    $Version = if ($m) { $m.Matches[0].Groups[1].Value } else { "0.0.0" }
}

$missing = @("SNCasual_Native.pex", "SNCasual_SexLab.pex", "SNCasual_OStim.pex") | Where-Object { -not (Test-Path "$data\Scripts\$_") }
if ($missing) { throw "Compiled scripts missing from dist\Data\Scripts: $($missing -join ', '). Run tools\compile-papyrus.ps1." }
if (-not (Test-Path "$BuildDir\SNCasual.dll")) { throw "SNCasual.dll not found in $BuildDir. Run tools\build.ps1." }

# The compiler writes the Windows user and computer name into each .pex header; replace them
# with neutral ones so the release does not carry them. Header (big-endian): magic, version,
# game id, compile time (16 bytes), then source file, user and machine as u16-length strings.
function Clear-PexAuthor([string]$path) {
    $b = [System.IO.File]::ReadAllBytes($path)
    $pos = 16
    $pos += 2 + ($b[$pos] * 256 + $b[$pos + 1])          # skip the source file name
    $start = $pos
    $pos += 2 + ($b[$pos] * 256 + $b[$pos + 1])          # user
    $pos += 2 + ($b[$pos] * 256 + $b[$pos + 1])          # machine
    $out = New-Object System.Collections.Generic.List[byte]
    $out.AddRange([byte[]]$b[0..($start - 1)])
    foreach ($s in "SNCasual", "build") {
        $out.Add(0); $out.Add([byte]$s.Length); $out.AddRange([System.Text.Encoding]::ASCII.GetBytes($s))
    }
    $out.AddRange([byte[]]$b[$pos..($b.Length - 1)])
    [System.IO.File]::WriteAllBytes($path, $out.ToArray())
}
Get-ChildItem "$data\Scripts\*.pex" | ForEach-Object { Clear-PexAuthor $_.FullName }

# Rebuild everything but the compiled scripts, so stale files never ship.
foreach ($dir in "SKSE", "Source", "Magelight", "Scripts\Source") {
    if (Test-Path "$data\$dir") { Remove-Item "$data\$dir" -Recurse -Force }
}
New-Item -ItemType Directory -Force -Path "$data\SKSE\Plugins", "$data\Source\Scripts", "$data\Magelight" | Out-Null
Copy-Item "$BuildDir\SNCasual.dll" "$data\SKSE\Plugins\" -Force
if (-not $NoPdb -and (Test-Path "$BuildDir\SNCasual.pdb")) { Copy-Item "$BuildDir\SNCasual.pdb" "$data\SKSE\Plugins\" -Force }
# The DLL contains CommonLibSSE-NG (GPL-3.0-or-later): ship our notices and the license texts with it.
$clib = Join-Path $BuildDir "_deps\commonlibsse-src"
$texts = "$root\THIRD_PARTY_NOTICES.md", "$root\LICENSE", "$clib\EXCEPTIONS.md", "$clib\COPYING.txt"
$notice = foreach ($t in $texts) {
    if (-not (Test-Path $t)) { throw "License text missing: $t. Run tools\build.ps1 first." }
    "===== $(Split-Path $t -Leaf) ====="
    [System.IO.File]::ReadAllText((Resolve-Path $t).Path)
}
[System.IO.File]::WriteAllText("$data\SKSE\Plugins\SNCasual.LICENSE.txt", ($notice -join "`r`n`r`n"))
Copy-Item "$root\papyrus\Source\Scripts\SNCasual_*.psc" "$data\Source\Scripts\" -Force
Copy-Item "$root\Data\Magelight\SNCasual" "$data\Magelight\" -Recurse -Force

$zip = Join-Path $root "dist\SNCasual-$Version.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
# Entries are written one by one with forward slashes (Windows PowerShell 5.1 would write backslashes).
$archive = [System.IO.Compression.ZipFile]::Open($zip, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    Get-ChildItem $data -Recurse -File | ForEach-Object {
        $entry = $_.FullName.Substring($data.Length + 1).Replace('\', '/')
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $_.FullName, $entry, [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
    }
} finally {
    $archive.Dispose()
}
Write-Host "Mod folder: $data"
Write-Host "Archive:    $zip"
