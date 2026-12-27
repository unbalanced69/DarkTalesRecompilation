# Dark Tales: From the Lost Soul, Recompiled

<a href="https://recomplauncher.com/game/darktalesrecompilation"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>
<a href="https://quiverlauncher.com/apps/dark-tales-from-the-lost-soul-dark-tales-from-the-lost-soul-recompiled">
  <img src="https://quiverlauncher.com/badges/available-on-quiver.png" alt="Available on Quiver Launcher" height="56" />
</a>

A native PC build of *Dark Tales: From the Lost Soul* (PlayStation, Japan,
SLPS-02316, Sammy / Vertex / ZERO, 1999). The game's MIPS executable is
statically recompiled to C by
[psxrecomp](https://github.com/RetroPortingToolKit/psxrecomp) and linked
against a runtime that stands in for the console hardware. It is an ordinary
Windows program, not an emulator.

**This repository contains no game data.** No disc images, no extracted
executables, no BIOS, no recompiled code. You build everything from your own
copy of the game.

## Status

| Area | State |
| --- | --- |
| Boot, logos, intro movie (STR/MDEC) | works |
| Title menu, story select | works |
| Story opening movie, skip with START | works |
| In-game 3D scenes, HUD, pause menu | works in scripted tests (first story, 48k frames in game) |
| Stories 2 and 3 | locked until the previous story is finished (as on PlayStation); not yet tested |
| Code overlays (`PROG\*.PRG`) | compiled to native code on first load and cached |
| Audio (movies, menus, in game) | plays |
| Memory card | LOAD reads the card correctly (blank card: "no file"); saving happens after a story ending and is not yet tested |
| Long unattended soak | 100,000 frames of attract mode, no errors |
| Widescreen / ultrawide | optional mod: 16:9, 21:9, 32:9 or Fit to Window for the 3D story scenes (first story tested) |
| English captions | optional mod, on by default: English captions for the spoken Japanese, and English versions of the Japanese text pictures (menus, memory card messages, newspaper headlines) |
| Steady model faces | optional mod, on by default: thin model faces (for example the cartridges in the open revolver cylinder) stop blinking; needs geometry correction |
| Clean audio | optional mod: less hiss in speech and music, band-limited 44.1 kHz conversion, levelled peaks; off = the original sound, unchanged |
| Platforms | Windows 10/11 x64 only so far |

The game streams models, speech/music (XA) and movies (STR) from your disc
image at run time.

## Quick start: release kit (Windows 10/11 x64)

The [Releases](https://github.com/unbalanced69/DarkTalesRecompilation/releases)
page has a build kit, `DarkTales-<version>-windows-x64-kit.zip`. Like this
repository it holds no game code; it builds the game from your disc without
Git or any manual setup.

1. Unzip it to a short path, for example `C:\Games\DarkTales`.
2. Run **Build Dark Tales.bat** and choose your `.cue` or `.chd` (see the disc
   requirements below). The first run downloads the RetroPorting toolchain
   (about 200 MB, checked by SHA-256) into the kit's `toolchain\` folder, then
   runs `scripts\setup.ps1`.
3. Start the game with the **Dark Tales** shortcut the build made (in the kit
   folder, and on the desktop if you said yes).

The build copies just what the game needs into the kit's `DarkTales\` folder
(`scripts\make_play_folder.ps1`); your settings live there, and the shortcut
keeps memory cards in `%APPDATA%\dark-tales-recomp\`. Running the build again
replaces the game files and keeps your settings. The folder holds code
compiled from your disc: it is for your own use, do not share it.

### RecompLauncher

[RecompLauncher](https://recomplauncher.com) installs the same kit from this
repository's releases and reads `recomplauncher.json` at the top of it. It
asks for your `.cue` or `.chd`, then runs the build without a window
(`Build Dark Tales.bat -Prepare`, which prints progress lines and skips the
shortcuts). Play starts the game with your disc, straight past its own
launcher window; the game's page has a setting to show that window, where the
controls and mods are. Memory cards are in the game folder's
`recompdata\saves`, not `%APPDATA%`. A new release builds again and keeps your
settings. Windows only: the setup step has not been tried under Proton.

### Publishing a release (maintainers)

1. Bump `VERSION` and commit.
2. Tag `v<VERSION>` and push the tag. `.github/workflows/release.yml` checks
   out the repo with its submodules, runs `scripts/package_kit.py` (which
   refuses to package anything that looks like game data) and publishes the
   kit zip as a GitHub Release. Running the workflow by hand from the Actions
   tab builds the zip as a workflow artifact without releasing.

`python scripts/package_kit.py` builds the same zip locally into `dist\`.

The rest of this file is for building from a git checkout.

## Requirements (Windows 10/11 x64)

- Your own dump of *Dark Tales - From the Lost Soul (Japan)* as `.cue` +
  `.bin` (one data track, one audio track), or as a `.chd`. SHA-1 of the data track
  (Track 1): `54b535e8ab3ad5f9dc3699682f681ec2c110b75a`.
- Git for Windows: `winget install Git.Git`
- The RetroPorting toolchain (clang, CMake, Ninja, Python, SDL3): download
  `cmake-clang-v1-windows-x64.zip` from
  [RetroPorting-Toolchains releases](https://github.com/RetroPortingToolKit/RetroPorting-Toolchains/releases)
  and unzip it to `%USERPROFILE%\retcomm-toolchain` (or set
  `PSXRECOMP_TOOLCHAIN_DIR`).
- Several GB of free disk and 8 GB+ RAM.

No BIOS dump is needed: the build uses the bundled open-source OpenBIOS.

## Build

```powershell
git clone --recurse-submodules <this repository>
cd DarkTalesRecomp
powershell -ExecutionPolicy Bypass -File scripts\install-hooks.ps1
powershell -ExecutionPolicy Bypass -File scripts\setup.ps1 "D:\Games\Dark Tales - From the Lost Soul (Japan).cue"
```

`setup.ps1` builds the recompiler, checks your disc against the known
release, extracts the executable into `disc\` and checks its SHA-1,
recompiles it into `generated\`, builds the game into `build-release\`, and
records where your disc is so the game can stream from it. All of those
folders are gitignored.

| Variable | Effect |
| --- | --- |
| `JOBS` | build parallelism. Default: one job per 4 GB of RAM. Too many jobs runs out of memory, and the compiler then dies without a message. |
| `DT_SKIP_VERIFY=1` | skip the SHA-1 checks (other revisions; untested) |
| `PSXRECOMP_FRAMEWORK` | build against another psxrecomp checkout |
| `PSXRECOMP_TOOLCHAIN_DIR` | toolchain location |
| `BUILD_DIR` | build folder (default `build-release`) |

## Play

```powershell
.\DarkTales.ps1
```

The launcher window opens first (settings, controls, BIOS/disc check). Press
Play. Pass `--no-launcher` to go straight into the game.

| Variable | Effect |
| --- | --- |
| `DT_DISC` | disc image (default: the one `setup.ps1` recorded) |
| `DT_MEMCARD_DIR` | memory card folder (default `%APPDATA%\dark-tales-recomp`) |

This is the Japanese release: **Circle confirms, Cross cancels.** START skips
movies and pauses in game.

## Controls

Keyboard (rebind in the launcher's Controls page or `build-release\keybinds.ini`):

| PlayStation | Key |
| --- | --- |
| D-pad | Arrow keys |
| Cross / Circle / Square / Triangle | X / S / Z / A |
| L1 / R1 / L2 / R2 | Q / W / E / R |
| Start / Select | Enter / Right Shift |
| Fullscreen | Alt+Enter or Ctrl+F |

Gamepads are picked up through SDL's game-controller database (Xbox,
DualShock/DualSense, Switch Pro and others) and map by position.

## Widescreen and ultrawide

Off by default. In the launcher open **Mods**, enable **Widescreen /
Ultrawide** and pick 16:9, 21:9, 32:9 or Fit to Window; it applies from the
next start. The 3D story scenes are drawn wider (more of the scene, not a
stretch). Logos, movies, the title screen and the menus stay 4:3 with side
bars, and the in-game HUD keeps its 4:3 position. The game's scrolling fog
layer only covers a 4:3 screen, so the mod adds copies of it to the sides
while the wide view is on. Scenery near the far edges can appear late at the
widest settings.

The same moments of the first story at each setting, all at the same height
(the pictures cycle):

**Original 4:3**

<img src="https://github.com/unbalanced69/DarkTalesRecompilation/raw/media/widescreen/4x3.webp" alt="Dark Tales at the original 4:3" width="320">

**16:9**

<img src="https://github.com/unbalanced69/DarkTalesRecompilation/raw/media/widescreen/16x9.webp" alt="Dark Tales at 16:9" width="427">

**21:9**

<img src="https://github.com/unbalanced69/DarkTalesRecompilation/raw/media/widescreen/21x9.webp" alt="Dark Tales at 21:9" width="560">

**32:9**

<img src="https://github.com/unbalanced69/DarkTalesRecompilation/raw/media/widescreen/32x9.webp" alt="Dark Tales at 32:9" width="853">

The pictures live on the repository's separate `media` branch, which shares
no history with `master` (`git clone --single-branch` skips them).

## English captions

The game is Japanese and fully voiced. The **English Captions** mod (launcher
**Mods**, group Accessibility, on by default) has two parts:

- **English captions**: while someone speaks, in the story movies and in the
  3D scenes, an English caption appears at the bottom of the screen. The
  runtime knows which XA audio sector the drive is playing, and the mod looks
  that sector up in a caption table (`captions.txt` in the package). The
  captions work on every renderer.
- **English menu and newspaper text**: the game draws some Japanese text as
  pictures (Yes/No, the memory card messages, the headline subtitles under
  the newspapers, TIME OVER). This part replaces those pictures with English
  ones. It needs the OpenGL renderer and uses the HD texture system, so it
  takes the place of a pack chosen in **HD Texture Packs** while both are on.

The translation is machine-assisted: the speech was transcribed with Whisper
and translated by an AI, so expect some rough lines. Screams, grunts and
other short exclamations have no caption. To change the wording, copy
`captions.txt` (beside the executable, in
`mods\bundled\dt.enhancement.captions\1.0.0\`), edit it, and pick your copy
in the feature's **Caption file** setting. Each line is
`<first sector> <last sector> <XA channel> <text>`; `\n` breaks a line.

`tools\captions\` holds the scripts that build both parts from your own disc
(map the XA streams, decode, transcribe, build the table, draw the English
text pictures from a texture dump); see the comment at the top of each.

## Clean audio

Off by default; off plays the original sound, through the PlayStation's own
filter as on the console. In the
launcher open **Mods**, enable **Clean Audio** (group Audio); it applies from
the next start. It has three switches, all on by default:

- **Reduce hiss in speech and music**: plays a cleaned copy of the game's
  speech and music (4-bit XA-ADPCM on the disc) in place of the original,
  sector by sector, so timing and lip sync are unchanged. The noise reduction
  is deliberately gentle and never cuts more than 12 dB. This part needs a
  pack built from your own disc (below); without one it does nothing.
- **Smoother highs**: the 37.8 kHz speech and music has to be converted to
  44.1 kHz. The PlayStation's own filter (which the original sound uses)
  leaves spurious tones only 25-56 dB down, a gritty edge in the treble. This
  converts it with a band-limited filter instead (80-100 dB down). The
  cleaned speech and music always use it; this switch adds the rest.
- **Level loud moments**: mixes with headroom and a peak limiter, so loud
  sound effects over music are levelled instead of flattened into crackle.

A fourth switch, **Brighter sound effects** (off), uses cubic instead of the
PlayStation's Gaussian interpolation for sound effects; it keeps more treble
but also lets through more aliasing.

Build the pack once (about a minute with a CUDA GPU; Python with `numpy`,
`numba` and `torch`, for example the same environment as the captions tools):

```powershell
python tools\captions\xa_map.py "D:\Games\Dark Tales - From the Lost Soul (Japan) (Track 1).bin" work\xa_map.json
python tools\audio\clean_xa.py "D:\Games\Dark Tales - From the Lost Soul (Japan) (Track 1).bin" work\xa_map.json build-release\dt-audio
```

It writes `xa_clean.idx` and `xa_clean.pcm` (about 900 MB) to `dt-audio\`
beside the game, where the mod looks by default; to keep them elsewhere, pick
that folder in the feature's **Cleaned audio pack** setting. The pack is made
from your disc: it is gitignored and must never be shared or committed.
`--sample 181,96,4` writes before/after WAVs of a few streams instead, to
listen first.

## Saves

Memory cards are standard 128 KB raw images (`.mcd`), readable by emulators,
stored in `%APPDATA%\dark-tales-recomp` unless `DT_MEMCARD_DIR` says
otherwise.

## Options

Runtime command-line options (pass through `DarkTales.ps1`):

| Option | Effect |
| --- | --- |
| `--no-launcher` | skip the launcher |
| `--disc <file>` | disc image (`.cue` or `.chd`) |
| `--memcard-dir <dir>` | memory card folder |
| `--renderer software\|opengl\|vulkan` | renderer |
| `--capture-out <dir> --capture-every N --exit-at-frame N` | unattended run in a hidden window: write frames as PNG and exit |
| `--capture-wav <file>` | record the audio output |
| `--input-script <file>` | scripted input: lines of `<frame> BUTTON+BUTTON`, `-` releases |

`scripts\playthrough.ps1 -Out work\run1 -Frames 6000 [-InputScript <file>] [-Wav] [-DebugServer]`
wraps the capture options for debugging runs. `-DebugServer` opens the
runtime's TCP debug server on port 4395. The framework's environment
variables are documented in `psxrecomp\docs`.

Volume, internal resolution, filtering and similar settings live in the
launcher and persist in `settings.toml` beside the executable.

## Contributing

- Never commit game data. The pre-commit hook (`scripts\install-hooks.ps1`)
  refuses disc images, executables, overlays, saves, dumps, anything under
  `generated\`/`disc\`/`build*\`/`work\`, and any file over 2 MB.
- Never edit `generated\`. Fix the seed list (`seeds\ghidra_funcs.txt`),
  `game.toml`, or the framework, then regenerate.
- Framework fixes go to the psxrecomp submodule on branch
  `feature/dark-tales-support`; commit and push them there first, then commit
  the new submodule pointer here.

## Legal

Not affiliated with or endorsed by Sammy, Vertex, ZERO or Sony Interactive
Entertainment. You must supply your own legally obtained copy of the game.
psxrecomp is licensed under PolyForm Noncommercial 1.0.0 (see
`psxrecomp\LICENSE` and `psxrecomp\PERMISSIONS.md`); this project is
noncommercial.
