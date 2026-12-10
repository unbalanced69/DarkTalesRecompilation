# One-command setup: build the recompiler, extract and verify the game's
# executable from YOUR disc image, recompile it, and build the game.
#
#   powershell -ExecutionPolicy Bypass -File scripts\setup.ps1 "C:\path\Dark Tales - From the Lost Soul (Japan).cue"
#
# Environment:
#   PSXRECOMP_TOOLCHAIN_DIR  RetroPorting cmake-clang toolchain (default %USERPROFILE%\retcomm-toolchain)
#   PSXRECOMP_FRAMEWORK      use another psxrecomp tree instead of the psxrecomp/ submodule
#   JOBS                     build parallelism (default: one job per 4 GB of RAM, capped at cores)
#   DT_SKIP_VERIFY=1         skip SHA-1 checks (other disc revisions; untested)
#   BUILD_DIR                build directory (default build-release; gitignored)
[CmdletBinding()]
param([Parameter(Mandatory = $true)][string]$Cue)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root

# Known release: Dark Tales - From the Lost Soul (Japan), SLPS-02316.
# One data track plus one CD-DA track. SLPS_023.16 is the only PS-X EXE;
# PROG\*.PRG are raw overlays the game reads at runtime (not extracted here).
$KnownTrackSha1 = "54b535e8ab3ad5f9dc3699682f681ec2c110b75a"
$KnownExeSha1 = @{ "SLPS_023.16" = "a7685bcd8915ff8d316a7ad1b0724ea41309a38f" }
$CueName = "Dark Tales - From the Lost Soul (Japan).cue"

function Step([string]$m) { Write-Host "== $m ==" -ForegroundColor Cyan }
function Fail([string]$m) { Write-Host "setup: $m" -ForegroundColor Red; exit 1 }
function Run([string]$exe, [string[]]$argv) {
    & $exe @argv
    if ($LASTEXITCODE -ne 0) { Fail "$exe $($argv -join ' ') exited $LASTEXITCODE" }
}

# --- toolchain ------------------------------------------------------------
$tc = if ($env:PSXRECOMP_TOOLCHAIN_DIR) { $env:PSXRECOMP_TOOLCHAIN_DIR } else { "$env:USERPROFILE\retcomm-toolchain" }
if (-not (Test-Path "$tc\bin\cmake.exe")) {
    Fail "toolchain not found at $tc. Download cmake-clang-v1-windows-x64.zip from https://github.com/RetroPortingToolKit/RetroPorting-Toolchains/releases and unzip it there (or set PSXRECOMP_TOOLCHAIN_DIR)."
}
$env:PSXRECOMP_TOOLCHAIN_DIR = $tc; $env:RETCOMM_TOOLCHAIN_DIR = $tc
$gitBin = @("C:\Program Files\Git\cmd", "C:\Program Files\Git\bin") -join ";"
# Toolchain bin first: a foreign libstdc++ earlier on PATH breaks the tools
# (psxrecomp/docs/WINDOWS_TOOLCHAIN_TRAPS.md).
$env:Path = "$tc\bin;$tc\python;$gitBin;$env:Path"
$env:CC = "$tc\bin\clang.exe"; $env:CXX = "$tc\bin\clang++.exe"
$env:AR = "$tc\bin\llvm-ar.exe"; $env:RANLIB = "$tc\bin\llvm-ranlib.exe"
$env:RETCOMM_PYTHON = "$tc\python\python.exe"
$env:PYTHONHOME = $null; $env:PYTHONPATH = $null; $env:PYTHONNOUSERSITE = "1"
$env:ZLIB_ROOT = "$tc\deps"; $env:SDL3_DIR = "$tc\deps\lib\cmake\SDL3"
$Python = "$tc\python\python.exe"
# bash runs the framework's build scripts: Git for Windows' bash if installed,
# else the toolchain's busybox one (release kits need no Git install).
if (-not (Get-Command bash -ErrorAction SilentlyContinue) -and (Test-Path "$tc\busybox\bin\bash.exe")) {
    $env:Path = "$env:Path;$tc\busybox\bin"
}
if (-not (Get-Command bash -ErrorAction SilentlyContinue)) { Fail "bash not found (install Git for Windows)" }

$jobs = $env:JOBS
if (-not $jobs) {
    $gb = [math]::Floor((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory / 1GB)
    $jobs = [math]::Max(1, [math]::Min([math]::Floor($gb / 4), [Environment]::ProcessorCount))
}
$env:CMAKE_BUILD_PARALLEL_LEVEL = "$jobs"
$BuildDir = if ($env:BUILD_DIR) { $env:BUILD_DIR } else { "build-release" }
$skip = $env:DT_SKIP_VERIFY -eq "1"

# --- framework ------------------------------------------------------------
Step "Framework"
if ($env:PSXRECOMP_FRAMEWORK) {
    $Fw = (Resolve-Path $env:PSXRECOMP_FRAMEWORK).Path
    Write-Host "  using PSXRECOMP_FRAMEWORK=$Fw"
} else {
    $Fw = Join-Path $Root "psxrecomp"
    if (-not (Test-Path "$Fw\runtime\runtime.cmake") -or -not (Test-Path "$Root\recomp-ui\src")) {
        if (-not (Get-Command git -ErrorAction SilentlyContinue)) { Fail "git not found (install Git for Windows) and psxrecomp/ or recomp-ui/ is missing" }
        Write-Host "  fetching submodules"
        Run git @("-C", $Root, "submodule", "update", "--init", "--recursive")
    }
}
Run bash @("$Fw/tools/ci/build_emitters.sh".Replace("\", "/"), "--jobs", "$jobs")

# --- disc -----------------------------------------------------------------
Step "Disc"
if (-not (Test-Path -LiteralPath $Cue)) { Fail "cue not found: $Cue" }
$CueAbs = (Resolve-Path -LiteralPath $Cue).Path
$trackLine = Select-String -LiteralPath $CueAbs -Pattern 'FILE\s+"(.+)"' | Select-Object -First 1
if (-not $trackLine) { Fail "no FILE line in $CueAbs" }
$bin = Join-Path (Split-Path -Parent $CueAbs) $trackLine.Matches[0].Groups[1].Value
if (-not (Test-Path -LiteralPath $bin)) { Fail "data track missing: $bin" }
if (-not $skip) {
    Write-Host "  hashing data track (SHA-1)..."
    $h = (Get-FileHash -LiteralPath $bin -Algorithm SHA1).Hash.ToLower()
    if ($h -ne $KnownTrackSha1) { Fail "data track SHA-1 $h is not the known Japan release ($KnownTrackSha1). Set DT_SKIP_VERIFY=1 to try anyway." }
    Write-Host "  data track OK"
}
$DiscDir = Join-Path $Root "disc"
$lines = & $Python -I (Join-Path $PSScriptRoot "extract_disc.py") $CueAbs --out $DiscDir
if ($LASTEXITCODE -ne 0) { Fail "extract_disc.py failed" }
foreach ($l in $lines) {
    Write-Host "  $l"
    $parts = $l -split ' '
    if ($parts[0] -eq "boot" -or $skip) { continue }
    $want = $KnownExeSha1[$parts[0]]
    if (-not $want) { Fail "unexpected executable $($parts[0]); set DT_SKIP_VERIFY=1 to continue" }
    if ($parts[1] -ne $want) { Fail "$($parts[0]) SHA-1 $($parts[1]) != $want" }
}

# --- recompile ------------------------------------------------------------
Step "Recompile (generate)"
Run $Python @("$Fw\psxrecomp_cli.py", "generate", "--config", "game.toml", "--project-root", ".", "--disc", $CueAbs)

# --- build ----------------------------------------------------------------
Step "Build ($jobs jobs) -> $BuildDir"
$rebuild = @("$Fw\psxrecomp_cli.py", "rebuild", "--config", "game.toml", "--project-root", ".", "--build-dir", $BuildDir, "--no-pgo")
if ($env:PSXRECOMP_FRAMEWORK) { $rebuild += @("--cmake-extra", "-DPSXRECOMP_ROOT=$Fw") }
Run $Python $rebuild

# --- remember the disc so the game streams data / XA / movies from it -----
$exe = Get-ChildItem -Path $BuildDir -Filter "Dark*.exe" -File | Select-Object -First 1
if (-not $exe) { Fail "built executable not found in $BuildDir" }
$cfgText = $CueAbs + "`n"
[IO.File]::WriteAllText((Join-Path $exe.DirectoryName "disc.cfg"), $cfgText)
[IO.File]::WriteAllText((Join-Path $Root "disc.cfg"), $cfgText)

# game.toml names disc/<Redump name>.cue relative to itself (portable, committed).
# Write it as a small local cue sheet whose FILE lines point at your images.
$srcDir = Split-Path -Parent $CueAbs
$text = (Get-Content -LiteralPath $CueAbs) | ForEach-Object {
    if ($_ -match '^\s*FILE\s+"(.+)"\s+(\S+)\s*$') {
        $p = $Matches[1]
        if (-not [IO.Path]::IsPathRooted($p)) { $p = Join-Path $srcDir $p }
        "FILE `"$p`" $($Matches[2])"
    } else { $_ }
}
foreach ($dir in @($Root, $exe.DirectoryName)) {
    $d = Join-Path $dir "disc"
    New-Item -ItemType Directory -Force $d | Out-Null
    [IO.File]::WriteAllText((Join-Path $d $CueName), (($text -join "`n") + "`n"))
}

$left = Get-Process -Name cc1, cc1plus, clang, "clang++", ninja, cmake -ErrorAction SilentlyContinue
if ($left) { Write-Warning "compiler processes still running: $(($left | ForEach-Object { "$($_.Name)#$($_.Id)" }) -join ', ')" }

Step "Done"
Write-Host "  game: $($exe.FullName)"
Write-Host "  play: .\DarkTales.ps1"
