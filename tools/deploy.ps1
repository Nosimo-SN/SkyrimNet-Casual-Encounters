# Installs the packaged mod (dist\Data) into an MO2 mod folder.
# Backs up SNCasual's files there first to backup\<timestamp>\, replaces them, removes
# SNCasual files that are no longer shipped, and checks the copies by hash.
# Leaves meta.ini and any file that is not SNCasual's alone. Refuses while the game runs.
#
#   .\tools\deploy.ps1 -ModDir "E:\MyList\mods\SNCasual"
#   .\tools\deploy.ps1     (mod folder read from deploy.local.txt in the project root; git ignores it)
param(
    [string]$ModDir
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..").Path
if (-not $ModDir) {
    $local = Join-Path $root "deploy.local.txt"
    if (Test-Path $local) { $ModDir = (Get-Content $local | Where-Object { $_.Trim() } | Select-Object -First 1).Trim() }
}
if (-not $ModDir) { throw "Pass -ModDir <MO2 mod folder>, or put that path on the first line of deploy.local.txt." }
$data = Join-Path $root "dist\Data"

if (Get-Process SkyrimSE, SkyrimVR, SkyrimSELauncher -ErrorAction SilentlyContinue) {
    throw "Skyrim is running; close it before deploying (the DLL is in use)."
}
# Always package first, so what is deployed is the current build and pages, never a stale dist\Data.
& "$PSScriptRoot\package.ps1" | Out-Null
$packaged = "$data\SKSE\Plugins\SNCasual.dll"
if (-not (Test-Path $packaged)) { throw "Nothing packaged. Run tools\package.ps1 first." }
if (-not (Test-Path $ModDir)) { throw "Mod folder not found: $ModDir" }
$ModDir = (Resolve-Path $ModDir).Path

# SNCasual's own files in the mod folder (everything SNCasual has ever shipped lives under these).
function Get-ModFiles([string]$dir) {
    # SNCE is the tag before the rename to SNCasual: its files are found too, so they get backed up and removed.
    $tags = @("SNCasual", "SNCE")
    $patterns = foreach ($t in $tags) { "SKSE\Plugins\$t.*", "Scripts\$($t)_*.pex", "Source\Scripts\$($t)_*.psc", "Scripts\Source\$($t)_*.psc" }
    $files = foreach ($p in $patterns) { Get-ChildItem (Join-Path $dir $p) -File -ErrorAction SilentlyContinue }
    foreach ($t in $tags) {
        if (Test-Path "$dir\Magelight\$t") { $files += Get-ChildItem "$dir\Magelight\$t" -Recurse -File }
    }
    $files | ForEach-Object { $_.FullName.Substring($dir.Length + 1) }
}

$existing = @(Get-ModFiles $ModDir)
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$backup = Join-Path $root "backup\$stamp"
foreach ($rel in $existing) {
    $dest = Join-Path $backup $rel
    New-Item -ItemType Directory -Force -Path (Split-Path $dest) | Out-Null
    Copy-Item (Join-Path $ModDir $rel) $dest
}

$shipped = Get-ChildItem $data -Recurse -File | ForEach-Object { $_.FullName.Substring($data.Length + 1) }
foreach ($rel in $existing) {
    if ($shipped -notcontains $rel) {
        Remove-Item (Join-Path $ModDir $rel)
        Write-Host "removed stale $rel"
    }
}
# The old Magelight\SNCE folder is empty now; remove it so Magelight does not see a second mod.
if (Test-Path "$ModDir\Magelight\SNCE") {
    if (-not (Get-ChildItem "$ModDir\Magelight\SNCE" -Recurse -File)) {
        Remove-Item "$ModDir\Magelight\SNCE" -Recurse -Force
        Write-Host "removed old Magelight\SNCE folder"
    }
}
$bad = @()
foreach ($rel in $shipped) {
    $src = Join-Path $data $rel
    $dest = Join-Path $ModDir $rel
    New-Item -ItemType Directory -Force -Path (Split-Path $dest) | Out-Null
    Copy-Item $src $dest -Force
    if ((Get-FileHash $src).Hash -ne (Get-FileHash $dest).Hash) { $bad += $rel }
}
if ($bad) { throw "Hash mismatch after copy: $($bad -join ', ')" }
Write-Host "Deployed $($shipped.Count) files to $ModDir (hashes verified)"
if ($existing) { Write-Host "Previous files backed up to $backup" }
