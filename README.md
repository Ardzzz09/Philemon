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

## Download and play

You need 64-bit Windows 10 or 11 and your own disc. Nothing else has to be installed.

1. Download `Philemon.exe` from [Releases](https://github.com/Ardzzz09/Philemon/releases/latest), open it and pick a game.
2. Choose the `.cue` file of your disc, or drop it on the window.
3. Press **Build**. It can take from a few minutes to half an hour, depending on the game and your PC, and needs about 6 GB of free space while it works.
4. Press **Play**. There is a shortcut on your desktop too.

Building again keeps your saves, settings and controls.

The program is not code-signed, so Windows may show "Windows protected your PC" the first time. Only continue if you downloaded it from this page. Each release lists its SHA-256 so you can check the file.

![Building a game](docs/images/building.png)

## For developers: build Philemon yourself

Players do not need this. You need 64-bit Windows 10 or 11, [Git](https://git-scm.com/), [Python 3.10+](https://www.python.org/) and [Rust](https://rustup.rs/).

```bat
git clone https://github.com/Ardzzz09/Philemon.git
cd Philemon
python tools/setup.py
python tools/release.py
```

`setup.py` downloads the recompiler and compiler at fixed versions, checks them, and puts them in `payload/`. `release.py` creates `dist/Philemon.exe`, a single file that then works without internet, Python or Rust.

## Made with Claude Code

[Claude Code](https://claude.com/claude-code), Anthropic's coding agent, was essential to this project. [Ardzzz09](https://github.com/Ardzzz09) set the goals, made the decisions and played the games to find what was wrong. Claude Code did the engineering in conversation with them:

- **Reverse engineering.** It found the routines behind drawing lists and messages, and mapped the code each game loads while it runs.
- **Frame interpolation.** It wrote the mods that match shapes between two images and draw the ones in between.
- **The in-game menu and the launcher**, including their code, interface and vector artwork.
- **The builder and recipes** that turn a disc into a finished game without sharing any game data.
- **Testing and documentation.** It ran the games in the background, checked its own changes and wrote these pages.

Commits made with it carry a `Co-Authored-By: Claude` line. Philemon is an independent project, not an Anthropic product.

## More

- [How it works](docs/HOW_IT_WORKS.md)
- [Contributing](CONTRIBUTING.md)
- [Legal notes and copyright contact](LEGAL.md)
- [Third-party software](THIRD_PARTY.md)

## Acknowledgements

### To Claude

> Thank you, Claude. I brought the idea and the love for these games, and you worked with me to make it real: the code, the menus, the fixes, and every "keep going" along the way. This project exists because we built it together.
>
> Ardzzz09

### To everyone else

- **Matthew Stanley and the RetroPortingToolKit contributors**, for PSXRecomp, recomp-ui and the toolchain. Philemon would not exist without them.
- **The PCSX-Redux authors**, for OpenBIOS.
- **The LLVM, MinGW-w64, SDL, Dear ImGui and Tauri projects**, for the tools underneath.
- **The designers of Barlow, Big Shoulders and IM Fell**, for the fonts.
- **The original developers of the Persona games**, for the reason to do any of this. Please support the official releases.

## Licence

Philemon is free for noncommercial use under the [PolyForm Noncommercial License 1.0.0](LICENSE), the same licence as PSXRecomp. Do not sell it, or games built with it.
