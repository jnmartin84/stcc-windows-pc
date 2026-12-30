# Sega Touring Car Championship

Native offline builds for desktop (SDL2 and OpenGL) and Dreamcast (KallistiOS).
The Dreamcast build supports [bootable CDI images](#boot-from-disc) and [VMU saves](#vmu-saves).

Use your own **Windows CD** in single-BIN/CUE format. The CUE must name a BIN
in the same directory, with one MODE2/2352 data track and 18 audio tracks.
The English PC release is supported. No game files are included.

Run commands from the repository root with Python 3.10 or newer. Replace
`/path/to/SegaTCC.cue` with your CUE path. Prepare data once per disc.
If you want both builds, the Dreamcast preparation step covers both.

## Desktop

Install a C11 compiler (Clang or GCC), CMake 3.20+, pkg-config, SDL2 2.0.18+
and OpenGL development headers. On macOS with Xcode Command Line Tools,
`brew install cmake pkg-config sdl2` supplies the build dependencies.

```sh
python3 tools/prepare.py "/path/to/SegaTCC.cue"
cmake -S . -B build/desktop
cmake --build build/desktop -j8
./build/desktop/stcc
```

Keep the BIN in place for music. If you move it, rerun preparation.
Use `--fullscreen` for full screen or `--mute` to disable audio. Saves go in
`saves/`.

Use the arrow keys and Enter in menus. Steer with Left and Right, accelerate
with X, brake with Z and change view with V. Enter opens the race pause menu.

For a gamepad, connect it before launch. Press F5, choose **Select Devices**
and set **Player 1** to **Game Pad**. Set bindings under **Player 1 Settings**
→ **Buttons**.

## Dreamcast

Install a host C compiler, FFmpeg, GNU Make and KallistiOS with its SH-4
toolchain. Set `KOS_ENVIRON` to the full path of your
KallistiOS `environ.sh` if it is outside `/opt/toolchains/dc/kos`.

```sh
python3 tools/prepare.py --dreamcast "/path/to/SegaTCC.cue"
```

### Boot from disc

Install `mkdcdisc` and run the following command. If it isn't on your PATH,
append `MKDCDISC=/path/to/mkdcdisc`.

```sh
make -f Makefile.dc -j8 cdi
```

Boot `build/dreamcast/stcc.cdi` directly. It includes the executable and the
prepared `Stcc` folder. The game reads data and music from `/cd/Stcc` without
a host connection. Keep the image private because it contains game assets.

### Load over the network

Boot the console into dcload-ip. Run these commands on the host and leave
`dc-tool-ip` running. The game checks `/pc/Stcc` first, then `/cd/Stcc`.

```sh
make -f Makefile.dc -j8
dc-tool-ip -x "$PWD/build/dreamcast/stcc.elf" -c "$PWD/build/disc"
```

### Controls

Use Start at the title screen. Steer with the stick or D-pad, accelerate
with X and brake with Y. Press **A + B + X + Y + Start** together to save and exit.

### VMU saves

Insert a VMU before boot. The game loads from the first memory card it finds
(A1 first) and saves changes when you leave the results screen or exit.
The profile includes records, unlocks, garage setups, settings, controls
and the active AI driver. Keep the card connected until saving finishes.

The game uses one file, `STCC_SAVE`. It needs at least two blocks and can
grow as you play. Interrupting a save can damage the file.
When using dcload, check its terminal for save status. Without a card, progress lasts
for one session. Separate replays, ghosts and extra AI files stay in `/ram`.

## License

This project's original contributions are licensed under
[CC BY-NC-SA 4.0](LICENSE). The license excludes third-party material,
including Sega's original game, assets and trademarks.
