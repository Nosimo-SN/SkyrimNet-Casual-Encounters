# Compiles SNCasual's Papyrus scripts with the Creation Kit compiler.
#
# Needs the vanilla, SKSE, SexLab and OStim script sources (.psc). With Mod Organizer 2,
# point -Imports at the mods' "Scripts\Source" (or "Source\Scripts") folders.
#
# Example:
#   .\tools\compile-papyrus.ps1 `
#       -Compiler "C:\Steam\steamapps\common\Skyrim Special Edition\Papyrus Compiler\PapyrusCompiler.exe" `
#       -Imports "C:\Steam\steamapps\common\Skyrim Special Edition\Data\Source\Scripts",
#                "E:\MyList\mods\SKSE\Scripts\Source",
#                "E:\MyList\mods\SexLab Framework\Scripts\Source"
param(
    [Parameter(Mandatory = $true)][string]$Compiler,
    [Parameter(Mandatory = $true)][string[]]$Imports,
    [string]$Output
)

$ErrorActionPreference = "Stop"
if (-not $Output) { $Output = Join-Path (Split-Path $PSScriptRoot) "dist\Data\Scripts" }  # $PSScriptRoot is empty in param defaults on PowerShell 5.1
# "powershell -File" hands a list over as one comma-joined string: split it back.
$Imports = @($Imports | ForEach-Object { $_ -split "[,;]" } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$source = Resolve-Path "$PSScriptRoot\..\papyrus\Source\Scripts"
$flags = Join-Path (Split-Path $Compiler) "TESV_Papyrus_Flags.flg"
if (-not (Test-Path $flags)) {
    $flags = "TESV_Papyrus_Flags.flg"  # found through the imports (vanilla Source\Scripts)
}
New-Item -ItemType Directory -Force -Path $Output | Out-Null
# Compile-time stubs, never shipped: papyrus\stubs\OStim (so OStim's own sources and their
# SkyUI/PapyrusUtil dependencies are not needed) and papyrus\stubs\SexLabDeps (MfgConsoleFunc,
# NiOverride and FNIS, which SexLab's own sources call, so only SexLab itself is needed).
$stubs = @((Resolve-Path "$PSScriptRoot\..\papyrus\stubs\OStim").Path, (Resolve-Path "$PSScriptRoot\..\papyrus\stubs\SexLabDeps").Path)
$importArg = (@($source) + $stubs + $Imports) -join ";"

foreach ($script in @("SNCasual_Native.psc", "SNCasual_SexLab.psc", "SNCasual_OStim.psc")) {
    & $Compiler (Join-Path $source $script) "-f=$flags" "-i=$importArg" "-o=$Output" -op
    if ($LASTEXITCODE -ne 0) { throw "Papyrus compile failed for $script" }
}
Write-Host "Compiled to $Output"
