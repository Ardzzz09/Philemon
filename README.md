# Philemon

Philemon builds native Windows versions of **Revelations: Persona** (1996), **Persona 2: Eternal Punishment** (2000) and its **Bonus Disc**, on your own PC, from your own discs.

![Philemon's home screen](docs/images/home.png)

**No game is included here.** This repository has no disc images, console BIOS, game code, art, music or text. You need your own copy of the US discs, and everything taken from them stays on your computer.

This is an unofficial fan project. It is not affiliated with, endorsed by or sponsored by Atlus, Sega or Sony. See [LEGAL.md](LEGAL.md).

## What you get

- **A native program.** The PlayStation code is translated to C and compiled for your PC with [PSXRecomp](https://github.com/RetroPortingToolKit/psxrecomp).
- **Up to 144 FPS or your screen's refresh rate.** In-between images are drawn while the game keeps its original speed. Some scenes keep the original frame rate. Set it to 60 to turn the extra images off.
- **High resolution**, from the original up to 16x, with antialiasing, texture filtering, steadier 3D and old TV looks.
- **A settings menu inside the games.** Press **Esc**.
- **Prompts that match your controls.** In Persona 1, messages name the key or gamepad button you have bound.
- **Save states**, rewind and fast forward, next to the normal memory card saves.

## Change anything with Esc

Press **Esc** in a game (or **View + left stick click** on a gamepad) to pause it and open the menu. It works with keyboard, mouse or gamepad. The launcher has the same controls and settings: press **Esc** there too.

![Keyboard controls in the launcher](docs/images/settings-keyboard.png)

| Page | What you can change |
| --- | --- |
| Keyboard | Every button and stick direction, two keys or mouse buttons each |
| Gamepad | Every button and stick direction, two inputs each, and the stick dead zone |
| Shortcuts | Full screen, quick save and load, rewind, fast forward, volume and more |
| Display | Screen mode, frame rate, VSync, resolution, filters, 3D correction, CRT look |
| Audio | Volume, enhanced audio, buffer |
| Advanced | Rewind, startup, input latency, automatic resolution, expert options |
| Enhancements, Save states, Game | Only inside the games |

[docs/CONTROLS.md](docs/CONTROLS.md) lists the default controls and the files behind each page.

## Which discs work

| Game | Serial |
| --- | --- |
| Revelations: Persona (USA) | SLUS-00339 |
| Persona 2: Eternal Punishment (USA) | SLUS-01158 |
| Persona 2: Eternal Punishment, Bonus Disc (USA) | SLUS-01339 |

You need a complete `.cue` + `.bin` copy that you made from your own disc. Philemon checks it before building. Please do not ask for game files here.

## Build Philemon

You need 64-bit Windows 10 or 11, [Git](https://git-scm.com/), [Python 3.10+](https://www.python.org/) and [Rust](https://rustup.rs/).

```bat
git clone https://github.com/Ardzzz09/Philemon.git
cd Philemon
python tools/setup.py
python tools/release.py
```

`setup.py` downloads the recompiler and compiler at fixed versions, checks them, and puts them in `payload/`. `release.py` creates `dist/Philemon.exe`, a single file that then works without internet, Python or Rust.

## Play

1. Open `Philemon.exe` and pick a game.
2. Choose the `.cue` file of your disc, or drop it on the window.
3. Press **Build**. It takes several minutes and about 6 GB of free space while it works.
4. Press **Play**. There is a shortcut on your desktop too.

Building again keeps your saves, settings and controls.

![Building a game](docs/images/building.png)

## More

- [How it works](docs/HOW_IT_WORKS.md)
- [Contributing](CONTRIBUTING.md)
- [Legal notes and copyright contact](LEGAL.md)
- [Third-party software](THIRD_PARTY.md)

## Licence

Philemon is free for noncommercial use under the [PolyForm Noncommercial License 1.0.0](LICENSE), the same licence as PSXRecomp. Do not sell it, or games built with it.
