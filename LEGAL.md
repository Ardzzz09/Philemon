# Legal notes

Philemon is an unofficial, noncommercial fan project. It is not affiliated with, endorsed by or sponsored by Atlus, Sega, Sony Interactive Entertainment or any other rights holder. *Persona*, *PlayStation* and other names belong to their owners and are used only to say which discs the software works with.

This page explains what the project does. It is not legal advice, and laws differ between countries.

## What this repository contains

- Original source code: the launcher, the builder, the in-game menu, and the frame interpolation and button prompt mods.
- Technical facts needed to work with a disc: checksums, memory addresses and positions.
- Original artwork drawn for this project as vector shapes, and screenshots of Philemon's own interface.

## What it does not contain

- Disc images, executables or any other game file.
- Sony BIOS files. The free [OpenBIOS](https://github.com/grumpycoders/pcsx-redux) that comes with PSXRecomp is used instead.
- Decompiled or recompiled game code. It is generated on the player's PC and never uploaded.
- Game art, music, video, screenshots, script or translations.
- Keys, or tools to bypass copy protection.

The files in `recipes/` list positions and checksums that let the builder find, on the player's own disc, code the game loads while running. Of the rebuilt data they hold only a few hundred bytes, filled in at run time and absent from the disc.

## What players must do

Use a copy made from a disc you own, where your law allows it. Do not share the games you build: they contain copyrighted game code. Do not ask for or link to game files in issues, pull requests or discussions.

## Copyright contact

If you hold rights in something you believe is here by mistake, please open an issue that identifies the file. It will be reviewed promptly and removed if needed.
