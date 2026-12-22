<p align="right"><a href="README.md">Castellano</a> | <b>English</b></p>

<p align="center"><img src="docs/portada.jpg" width="100%" alt="SoulCalibur VR"></p>

# SoulCaliVR

**Soulcalibur** (Dreamcast, Europe, Namco 1999) as a native PC game, and in **virtual reality**
(PCVR, OpenXR). By LoKuS.

**Based on [soulcalibur-recomp](https://github.com/danielgomesvieira2000/soulcalibur-recomp), by Daniel Gomes Vieira**, the native
port of the USA version. SoulCaliVR starts from it and adds the European version, in Spanish, and the
VR mode.

The game's code is recompiled from SH-4 to C++ with
[dreamcomp](https://github.com/danielgomesvieira2000/dreamcomp), and the Dreamcast's graphics, sound
and disc drive run around it as native code.

**Download:** [Releases](../../releases). It starts in Spanish: see [Language](#language) to switch it
to English.

[How to play](#how-to-play) · [Virtual reality](#virtual-reality-pcvr) ·
[VR controllers](#vr-controllers) · [Keyboard](#keyboard-and-gamepad-on-the-monitor) ·
[HD textures](#hd-textures) · [Limitations](#known-limitations) · [What's new](#whats-new) ·
[Building](#building-windows-x64)

## You need your own disc

This repository contains no disc images, music, textures or any other file from the game. The program
reads your image when it starts and checks that it is exactly this version:

| | |
|---|---|
| Game | Soulcalibur for Dreamcast, European version (PAL) |
| Product code | T1401D |
| Version | V1.001 |
| Languages | English, French, German and Spanish |
| File | `Soulcalibur (Europe) (EnFrDeEs).chd`, or as `.cue` / `.gdi` |
| SHA-1 of the boot executable | `f3383ce4e23b399662933931c73f3665c47d3eec` |

The file name does not matter. The USA version and others do not work with this exe.

## Features

- **Immersive VR:** you stand at the ring, everything life size, and you can look around.
- **3D:** a virtual screen with the fight in depth. There is a flat screen too.
- Pictures at your headset's rate (72, 80, 90 or 120 Hz); the game still runs at 60.
- Quest and Pico controllers with configurable buttons, vibration, and the menu inside the headset.
- Launcher and menus in English or Spanish. The game in English, Spanish, French or German.
- Internal resolution up to 4x, and HD textures with Flycast packs.
- Also playable on the monitor, with a keyboard or a gamepad.

## Requirements

- Windows 10/11 x64 and a graphics card with Vulkan.
- If Windows says `MSVCP140.dll` or `VCRUNTIME140.dll` is missing, install the
  [Microsoft Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).
- For VR, a headset with an OpenXR runtime. With no headset connected, you play on the monitor.

## How to play

1. Unzip the folder wherever you like (it must be writable).
2. Open `SoulCaliVR.exe`.
3. **Load Game** (*Cargar juego*) and pick your disc image (`.chd`, `.cue` or `.gdi`).
4. **Start Game** (*Jugar*).

### Language

- **The game's text:** in `soulcalibur_eu.toml`, change the line `language = "Spanish"` to
  `language = "English"` (or `French`, `German`).
- **The launcher and menus:** Settings > General > Language (*Ajustes > General > Idioma*).

## Virtual reality (PCVR)

For PC headsets with OpenXR: Quest or Pico through Virtual Desktop (VDXR runtime), Quest Link,
SteamVR... Connect the headset to the PC before you start.

1. In the launcher (shown on the monitor): Settings > VR > VR mode, pick one and **Apply**.
2. **Start Game**. The game appears in the headset; the monitor keeps showing the normal picture.

| Mode | What it does |
|---|---|
| Immersive | You stand at the ring, everything life size, and you can look around. Menus, character select and videos stay on the screen. |
| 3D | A virtual screen with the fight in depth. |
| Flat screen | The normal picture on a virtual screen. |

**Your place** (Immersive) chooses how you move: "Follow the camera" (the default) glides with the
game's camera; "Fixed" keeps the ring still and changes your place at once. If you feel dizzy, try
"Fixed" or the 3D mode.

**Smoothness** (Settings > VR): "Headset's rate" (the default) draws a picture for every refresh of
the headset, at the rate set in Virtual Desktop: 72, 80, 90 or 120 Hz. The game still runs at 60. The
buttons respond some 20-30 ms later; if you notice it, choose "60 a second". It changes at once.

### VR controllers

<p align="center"><img src="docs/controls-vr-en.png" width="100%" alt="The VR controllers' buttons; all of them are in the table below"></p>

| Controller | Action | Dreamcast |
|---|---|---|
| Left stick | Move | D-pad and stick |
| Right A | Horizontal attack; accept in menus | X |
| Right B | Vertical attack | Y |
| Right trigger | Kick; back in menus | B |
| Right grip | Block | A |
| Left X | Special attack (charge, A+B+K) | R trigger |
| Left Y | Block | L trigger |
| Left menu button, or a short click of the left stick | Options / start game | Start |
| Left stick **held down** | Opens or closes the menu inside the headset; the game waits | |
| Right stick, in Immersive | Up/down, height; left/right, nearer or farther | |
| Right stick, in the screen modes | Up/down, size; left/right, distance | |
| Right stick click | Recentre | |

**The menu inside the headset:** A selects, B closes and the triggers change tab. The VR tab sets
depth, size and distance at once, and they are remembered.

**Changing the buttons:** in that menu, Controls > Edit Profile, A on a box and then the button you
want. It is saved at once. They apply to TYPE A in the game's Controller Setup, its default.

**Vibration:** it is off in the game itself. Turn it on once in Options > Controller Setup >
Vibration ON and go back to the main menu: the game saves it on the memory card. It vibrates when you
are hit and also when you hit. Its strength is set in Settings > General.

## Keyboard and gamepad on the monitor

| Key | Action |
|---|---|
| Arrows | D-pad |
| Z X A S | A B X Y |
| Enter | Start |
| Q W | Triggers |
| F1 | HUD editor |
| F10 | FPS |
| F11 | Frame capture |
| F12 | Screenshot |

Change them in Controls, also with a gamepad: choose the keyboard or the gamepad in the selector at
the bottom.

## HD textures

Pack: [Google Drive](https://drive.google.com/open?id=1ayrOLUq1gvSUHmjYZzVGlnHsRlaNnzOO). Copy its
files into `textures\`, next to the exe, and leave it on in Settings > Mods, which says how many
textures it found. It takes effect when the game starts.

Packs for the Flycast emulator work as they are (`10007772.jpg`, `1003aef4.png`...), and so do those
made for dreamcomp. A pack for the USA version (T1401N) works only in part: with the one tested, the
fighters and the stage seen change, but not many texts or menu backgrounds. When a scene begins you
see the original textures for a moment, and there may be a brief stutter while it loads.

## Saves, settings and log

It is portable: everything is saved next to the exe.

| File | What it holds |
|---|---|
| `vmu_a1.bin` | Memory card: your saves. Copy it to keep a backup |
| `settings.ini` | Settings and the path to the disc |
| `bindings.txt` | Controls |
| `pipeline_cache.bin` | Graphics cache |
| `mods\`, `textures\` | Mods and HD textures, if you use them |
| `log.txt`, `log-prev.txt` | Log of this run and the one before, when opened with a double click. If something fails, look there |

To turn the log off: `log = false` in `settings.ini`.

**From an earlier version:** copy `vmu_a1.bin` and `settings.ini` to the new folder, and move
`textures\` too if you use it. The exe used to be called `soulcalibur-eu-recomp.exe`; that one is no
longer needed.

## Known limitations

- No widescreen (16:9) mode in this European version.
- Tested on one PC and with one headset, through Virtual Desktop (VDXR).
- VR: the launcher shows only on the monitor, and videos are flat.
- Immersive: if you turn your head far or look behind you there are black areas (the game does not
  send that part of the stage). Only some stages have been checked.
- Immersive: Sophitia's temple is hazier than in the normal game.
- A complete playthrough from start to finish has not been tested.

The technical detail of the VR mode is in [dreamcomp/docs/VR.md](dreamcomp/docs/VR.md).

## What's new

**0.3.3**
- The project is now called SoulCaliVR, and the program, `SoulCaliVR.exe`.
- Fixed in Immersive: faces, hair and shoulders looked broken.
- VR at 72, 80, 90 or 120 Hz, depending on the headset (the Smoothness setting).
- In the Spanish menus, the Immersive mode is now called VR Nativo, and the 3D mode, Cine 3D.

<details>
<summary>Earlier versions</summary>

**0.3.2**
- HD textures: packs for the Flycast emulator can be used, in JPG or PNG.
- The game keeps a log, `log.txt`.
- Fixed: in "Quit Soulcalibur?" the stick did not reach the Quit button.

**0.3.1**
- VR controllers: attacks, kick and block on the right hand, with the grip.
- The VR controllers' buttons can be changed from the headset, in Controls.
- Fixed in Immersive: on the pause screen, Options was drawn with the text of the menu below on top,
  and the move list showed one row too many.

**0.3.0**
- Immersive VR mode: inside the stage, life size, instead of in front of a screen.

**0.2.0**
- Virtual reality with OpenXR: virtual screen, stereoscopic 3D and the headset's controllers.
- The game menu inside the headset, with a VR tab.
- Vibration in the headset's controllers and when you hit; longer and stronger pulses.
- Fixed: sometimes the menu did not appear when opened until another key was pressed.

</details>

## Building (Windows x64)

You need Visual Studio 2022 with C++, LLVM (clang-cl), CMake, Ninja, the Vulkan SDK and Python 3.

```powershell
git clone --recurse-submodules https://github.com/lokus77/SoulCaliVR.git
cd SoulCaliVR
python dreamcomp/tools/dc.py deps      # downloads SDL3 and the OpenXR loader
python dreamcomp/tools/dc.py setup . --disc "D:\discs\Soulcalibur (Europe) (En,Fr,De,Es).cue"
python dreamcomp/tools/dc.py build .
```

To build, use the disc as `.cue` or `.gdi`; `.chd` also needs `chdman` (from MAME). To play, all three
work.

The result is `build\game\SoulCaliVR.exe`. `setup` takes from your disc the executable that gets
translated; neither that nor the generated code is ever uploaded to the repository.

| Folder | What it is |
|---|---|
| `game/`, `src/` | this version: configuration measured on the European disc, camera, controllers and vibration |
| `dreamcomp/` | the engine, with the VR mode added; changes in [engine-changes.md](dreamcomp/docs/engine-changes.md) |

## Credits

- [dreamcomp](https://github.com/danielgomesvieira2000/dreamcomp) and
  [soulcalibur-recomp](https://github.com/danielgomesvieira2000/soulcalibur-recomp), by Daniel Gomes
  Vieira, where this version and its icon come from.
- [dream-recomp](https://github.com/phobos665/dream-recomp), by phobos665, which uses parts of
  [Flycast](https://github.com/flyinghead/flycast).
- Other components: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Developed with help from Claude Code (Anthropic).

Soulcalibur © 1998, 1999 Namco Ltd. A fan project, not affiliated with Bandai Namco or Sega.

## License

GPL-2.0 ([LICENSE](LICENSE)).
