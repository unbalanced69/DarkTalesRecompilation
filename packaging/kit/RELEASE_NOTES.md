**Windows 10/11 x64 build kit.** It contains no game code or data: it builds Dark Tales: From the Lost Soul from your own disc image.

1. Download `DarkTales-@VERSION@-windows-x64-kit.zip` and unzip it to a short path (for example `C:\Games\DarkTales`).
2. Double-click **Build Dark Tales.bat** and choose your Dark Tales - From the Lost Soul (Japan, SLPS-02316) `.cue` or `.chd`. The first build downloads the build tools (about 200 MB) and takes a few minutes.
3. Start the game with the **Dark Tales** shortcut (kit folder, or desktop if you said yes). It opens `DarkTales\DarkTales_Recompiled.exe`: a tidy folder with just the game and your settings. Memory cards go to `%APPDATA%\dark-tales-recomp`.

English captions are on by default; widescreen and Clean Audio are on the launcher's Mods page. [RecompLauncher](https://recomplauncher.com/game/darktalesrecompilation) can do all of this for you: it installs the kit, asks for your disc image, builds the game and starts it.

**New in 0.1.2**

- Building by double-click also works in folders with accented or non-English letters (for example `C:\Users\José`). 0.1.1 fixed this only for RecompLauncher.

**New in 0.1.1**

- RecompLauncher can install, build and start the game.
- `.chd` disc images work as well as `.cue` + `.bin`.
- The kit now builds on PCs without Git (0.1.0 stopped with an error there).
- It also builds in folders whose names have accented or other non-English letters.

Git and other installs are not needed. Updating: see `START_HERE.txt` to keep your settings.
