# Player-facing build for the release kit ("Build Dark Tales.bat").
#
# The kit holds no game code. This script gets the RetroPorting toolchain
# (once), asks for YOUR Dark Tales disc image, then runs scripts\setup.ps1,
# which recompiles the game from that disc and builds it on this PC.
#
#   powershell -ExecutionPolicy Bypass -File scripts\install.ps1 [-Cue "C:\path\Dark Tales - From the Lost Soul (Japan).cue"]
#                (a .cue with its .bin tracks, or a .chd)
#     -NoPause   do not wait for Enter at the end (unattended runs)
#     -Prepare   RecompLauncher's setup step (recomplauncher.json): no window,
#                no questions, "progress <0-1> <text>" lines, no shortcuts.
#                Exits at once with "progress 1 Already built" when this kit
#                was already built from the same disc image.
#
# Exit codes: 0 built, 1 failed, 3 the disc image is not the one this needs.
#
# Environment:
#   PSXRECOMP_TOOLCHAIN_DIR  use this toolchain instead of finding or downloading one
#   JOBS                     build parallelism (setup.ps1 picks one per 4 GB of RAM)
[CmdletBinding()]
param([string]$Cue, [switch]$NoPause, [switch]$Prepare)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"   # Invoke-WebRequest is very slow with the progress bar
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root
if ($Prepare) {
    $NoPause = $true
    $env:DT_PROGRESS = "1"
    # The compiler cache goes with the game, not in %LOCALAPPDATA%.
    $data = if ($env:RECOMPLAUNCHER_DATA) { $env:RECOMPLAUNCHER_DATA } else { Join-Path $Root "recompdata" }
    $env:CCACHE_DIR = Join-Path $data "cache\ccache"
    # The launcher reads UTF-8 (disc paths are often Japanese).
    try { [Console]::OutputEncoding = New-Object Text.UTF8Encoding $false } catch { }
}

# Pinned toolchain: RetroPorting cmake-clang-v1, the version this release was
# built and tested with.
$TcVersion = "1.0.14"
$TcUrl = "https://github.com/RetroPortingToolKit/RetroPorting-Toolchains/releases/download/v$TcVersion/cmake-clang-v1-windows-x64.zip"
$TcSha256 = "28da9742385e7ff875b3d9311e8ed89dbdc84f27b6ecba2bc0d0acc11f6d2b4d"
$TcSize = 209497009

function Progress([string]$at, [string]$m) { if ($Prepare) { [Console]::Out.WriteLine("progress $at $m") } }
function Step([string]$m, [string]$at) {
    if ($at) { Progress $at $m }
    Write-Host "== $m ==" -ForegroundColor Cyan
}
function WrongDisc([string]$m) { [Console]::Out.WriteLine("wrong-input game $m"); exit 3 }
function Fail([string]$m) {
    Write-Host "install: $m" -ForegroundColor Red
    if (-not $NoPause) { Read-Host "Press Enter to close" | Out-Null }
    exit 1
}

Write-Host ""
Write-Host "Dark Tales Recompiled - build from your own disc" -ForegroundColor Yellow
Write-Host "This kit contains no game code or data. It needs your own Dark Tales - From the Lost Soul (Japan)"
Write-Host "disc image (.cue + .bin, or .chd) and builds the game on this PC (a few minutes)."
Write-Host ""

# --- already built? (-Prepare) --------------------------------------------
# RecompLauncher runs this step again after every release. The stamp says
# which kit and which disc image DarkTales\ was built from; it is removed
# before a build and written last, so a build cut short never looks finished.
$Play = Join-Path $Root "DarkTales"
$Stamp = Join-Path $Play "build-stamp.txt"
$stampText = $null
if ($Prepare) {
    if (-not $Cue) { Fail "no disc image given (-Cue)" }
    if (-not (Test-Path -LiteralPath $Cue -PathType Leaf)) { WrongDisc "That file is not there any more. Choose your disc image again." }
    if ($Cue -notmatch '\.(cue|chd)$') { WrongDisc "Choose the .cue file (with its .bin files beside it) or a .chd." }
    $item = Get-Item -LiteralPath $Cue
    $Cue = $item.FullName
    $kitFile = Join-Path $Root "kit-version.txt"
    $kit = if (Test-Path $kitFile) { ((Get-Content -LiteralPath $kitFile) -join "`n").Trim() } else { $null }
    if ($kit) {
        $stampText = "$kit`ndisc $Cue`n$($item.Length) $($item.LastWriteTimeUtc.Ticks)"
        if ((Test-Path $Stamp) -and (Test-Path (Join-Path $Play "DarkTales_Recompiled.exe")) -and
            ([IO.File]::ReadAllText($Stamp) -eq $stampText)) {
            [Console]::Out.WriteLine("progress 1 Already built")
            exit 0
        }
    }
    # An update unpacks over the last kit, and every file in a kit has the same
    # fixed date, so Ninja cannot tell which sources changed. CMake's build
    # folders also break when the game folder is moved. Start them over then.
    if ($kit) {
        $built = Join-Path $Root "build-release\kit-build.txt"
        $now = "$kit`n$Root"
        if (-not ((Test-Path $built) -and ([IO.File]::ReadAllText($built) -eq $now))) {
            Progress "0.01" "Clearing the last build"
            foreach ($d in "build-release", "build-recompiler", "psxrecomp\recompiler\build", "generated") {
                $p = Join-Path $Root $d
                if (Test-Path $p) { Remove-Item -LiteralPath $p -Recurse -Force }
            }
            New-Item -ItemType Directory -Force (Join-Path $Root "build-release") | Out-Null
            [IO.File]::WriteAllText($built, $now)
        }
    }
}

if (Test-Path $Stamp) { Remove-Item -LiteralPath $Stamp -Force }

# --- file dates -----------------------------------------------------------
# A zip made in another time zone can unpack with dates in the future; CMake
# and Ninja then re-run configure forever ("Re-running CMake..."). Bring any
# such file back to now. Skips the downloaded toolchain and the build output.
Step "File dates" "0.02"
$now = Get-Date
$future = @(Get-ChildItem -LiteralPath $Root -Recurse -File -Force -ErrorAction SilentlyContinue |
    Where-Object { $_.LastWriteTime -gt $now -and $_.FullName.Substring($Root.Length) -notmatch '^\\(toolchain|build-release|build-recompiler|DarkTales)\\' })
foreach ($f in $future) { try { $f.LastWriteTime = $now } catch { } }
Write-Host "  $($future.Count) file(s) had future dates"

# --- toolchain ------------------------------------------------------------
Step "Toolchain" "0.03"
function Test-Toolchain([string]$d) { $d -and (Test-Path "$d\bin\cmake.exe") -and (Test-Path "$d\python\python.exe") }
$tc = $null
foreach ($cand in @($env:PSXRECOMP_TOOLCHAIN_DIR, (Join-Path $Root "toolchain"), "$env:USERPROFILE\retcomm-toolchain")) {
    if (Test-Toolchain $cand) { $tc = $cand; break }
}
if ($tc) {
    Write-Host "  using $tc"
} else {
    $tc = Join-Path $Root "toolchain"
    $zip = Join-Path $Root "toolchain-download.zip"
    Progress "0.04" "Downloading the build tools ($([math]::Round($TcSize / 1MB)) MB)"
    Write-Host "  downloading cmake-clang-v1 $TcVersion ($([math]::Round($TcSize / 1MB)) MB)..."
    Write-Host "  from $TcUrl"
    try {
        # curl.exe ships with Windows 10 1803+ and shows progress; fall back to Invoke-WebRequest.
        if (Get-Command curl.exe -ErrorAction SilentlyContinue) {
            & curl.exe -L --fail --retry 3 -o $zip $TcUrl
            if ($LASTEXITCODE -ne 0) { throw "curl exited $LASTEXITCODE" }
        } else {
            Invoke-WebRequest -Uri $TcUrl -OutFile $zip -UseBasicParsing
        }
    } catch { Fail "toolchain download failed: $_" }
    Write-Host "  checking SHA-256..."
    $h = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLower()
    if ($h -ne $TcSha256) { Remove-Item $zip -Force; Fail "toolchain download is corrupt (SHA-256 $h). Run again." }
    Progress "0.1" "Unpacking the build tools"
    Write-Host "  unpacking..."
    $tmp = Join-Path $Root "toolchain-unpack"
    if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
    Expand-Archive -LiteralPath $zip -DestinationPath $tmp
    # The zip holds either the toolchain itself or one top-level folder.
    $inner = $tmp
    $kids = @(Get-ChildItem $tmp)
    if ($kids.Count -eq 1 -and $kids[0].PSIsContainer) { $inner = $kids[0].FullName }
    if (Test-Path $tc) { Remove-Item -Recurse -Force $tc }
    Move-Item $inner $tc
    if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
    Remove-Item $zip -Force
    if (-not (Test-Toolchain $tc)) { Fail "toolchain unpacked to $tc but cmake.exe / python.exe are missing" }
    Write-Host "  installed to $tc"
}
$env:PSXRECOMP_TOOLCHAIN_DIR = $tc

# --- disc -----------------------------------------------------------------
Step "Disc"
if (-not $Cue) {
    $remembered = Join-Path $Root "disc.cfg"
    Add-Type -AssemblyName System.Windows.Forms
    $dlg = New-Object System.Windows.Forms.OpenFileDialog
    $dlg.Title = "Choose your Dark Tales - From the Lost Soul (Japan) disc image (.cue or .chd)"
    $dlg.Filter = "Disc image (*.cue;*.chd)|*.cue;*.chd"
    if (Test-Path $remembered) {
        $prev = (Get-Content $remembered -TotalCount 1).Trim()
        if ($prev -and (Test-Path -LiteralPath $prev)) { $dlg.InitialDirectory = Split-Path -Parent $prev; $dlg.FileName = Split-Path -Leaf $prev }
    }
    if ($dlg.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) { Fail "no disc image chosen" }
    $Cue = $dlg.FileName
}
Write-Host "  $Cue"

# --- recompile and build ------------------------------------------------
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "setup.ps1") $Cue
if ($LASTEXITCODE -eq 3 -and $Prepare) {
    WrongDisc "That disc image isn't Dark Tales - From the Lost Soul (Japan, SLPS-02316), or one of its files is missing or damaged."
}
if ($LASTEXITCODE -ne 0) { Fail "the build stopped (see the messages above)" }

# --- tidy play folder -----------------------------------------------------
# Only what the game needs, away from build-release's clutter. Rerunning keeps
# the player's settings there.
Step "Play folder" "0.95"
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "make_play_folder.ps1") -Dest (Join-Path $Root "DarkTales")
if ($LASTEXITCODE -ne 0) { Fail "could not make the DarkTales play folder" }
if ($Prepare) {
    if ($stampText) { [IO.File]::WriteAllText($Stamp, $stampText) }
    # RecompLauncher starts the game itself (recomplauncher.json "start").
    [Console]::Out.WriteLine("progress 1 Dark Tales is built")
    exit 0
}

# --- shortcuts to the game ------------------------------------------------
# The exe finds its disc (disc.cfg) and game.toml beside itself. The shortcut
# adds where memory cards live: %APPDATA%\dark-tales-recomp (standard
# 128 KB .mcd images that emulators can read), the same as DarkTales.ps1.
Step "Shortcuts"
$exe = Get-ChildItem -Path (Join-Path $Root "DarkTales") -Filter "*_Recompiled.exe" -File | Select-Object -First 1
if (-not $exe) { Fail "DarkTales_Recompiled.exe not found in the DarkTales play folder" }
$cards = Join-Path $env:APPDATA "dark-tales-recomp"
New-Item -ItemType Directory -Force $cards | Out-Null
function New-GameShortcut([string]$lnkPath) {
    # Shell.Application, not WScript.Shell: that one fails on letters outside the
    # PC's own code page. It fills in an existing (here empty) .lnk file.
    [IO.File]::WriteAllBytes($lnkPath, [byte[]]@())
    $dir = (New-Object -ComObject Shell.Application).NameSpace([string](Split-Path -Parent $lnkPath))
    $l = $dir.ParseName([string](Split-Path -Leaf $lnkPath)).GetLink
    $l.Path = $exe.FullName
    $l.Arguments = "--memcard-dir `"$cards`""
    $l.WorkingDirectory = $exe.DirectoryName
    $l.SetIconLocation($exe.FullName, 0)
    $l.Description = "Dark Tales Recompiled"
    $l.Save($lnkPath)
    Write-Host "  $lnkPath"
}
New-GameShortcut (Join-Path $Root "Dark Tales.lnk")
if (-not $NoPause) {
    $ans = Read-Host "  Add a Dark Tales shortcut to your desktop too? [Y/n]"
    if ($ans -notmatch '^\s*[nN]') {
        New-GameShortcut (Join-Path ([Environment]::GetFolderPath("Desktop")) "Dark Tales.lnk")
    }
}

Write-Host ""
Write-Host "Dark Tales is built. Start it with the 'Dark Tales' shortcut" -ForegroundColor Green
Write-Host "Your memory cards are in $cards." -ForegroundColor Green
if (-not $NoPause) { Read-Host "Press Enter to close" | Out-Null }
