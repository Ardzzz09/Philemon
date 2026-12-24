# How it works

`Philemon.exe` is a small launcher with a compiler, the recompiler and this repository's files attached to it. When you press Build, `builder/forge.py` goes through five steps:

1. **Check.** The disc's checksum must match the original US release.
2. **Translate.** PSXRecomp reads the game's program from your disc and turns it into C code.
3. **Compile.** Clang turns that code, the runtime and the mods into a Windows program.
4. **Modules.** PlayStation games load extra code while they run, for battles, maps and menus. A recipe says where each piece is on the disc, so it can be compiled in advance too.
5. **Install.** The program goes to your folder. Saves, settings and controls that were already there are kept.

All of it happens on your PC, with no internet connection.

## Recipes

A recipe is a compressed JSON file. For each block of memory it holds a list of copies (from this position on the disc, this many bytes, to that position), a SHA-256 checksum, and the few bytes that only exist while the game runs. Without the disc it cannot rebuild anything. If the result does not match the checksum, the build stops.

## The in-game menu

`titles/common/philemon_menu.cpp` uses the menu interface that PSXRecomp offers to games, so the engine is not modified. The engine pauses the game, applies the settings and saves them. The menu draws the pages and changes the control files.

## Frame interpolation

`persona_fi_core.c` compares the drawing commands of two consecutive images, matches the shapes that appear in both, and draws them at positions in between. Shapes without an exact match, and camera cuts, keep the original image. Game logic, timing and sound do not change.

## Changes to the engine

`tools/patch_engine.py` makes two small changes to the downloaded copy: one lets it run on a PC without Git, and the other lets several processes share the compilation of modules.
