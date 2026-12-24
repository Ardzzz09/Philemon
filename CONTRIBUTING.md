# Contributing

Bug reports and pull requests are welcome, in English.

## Never upload game data

This matters more than anything else here. Do not commit, attach or link:

- disc images, game executables, BIOS files, save states or memory cards;
- generated code from `build/`, or overlay captures;
- game art, music, video, screenshots or text, including translations of it.

Run the check before you commit. It also runs on every push:

```bat
python tools/check_repo.py
```

If you report a visual bug, describe the place and the steps. Do not attach a screenshot.

## Where things are

| Path | Contents |
| --- | --- |
| `app/` | The launcher: Rust in `src/`, interface in `ui/` |
| `builder/forge.py` | Turns a disc into an installed game |
| `titles/common/` | The in-game menu, shared by all three games |
| `titles/persona1`, `persona2`, `bonus` | Settings and mods of each game |
| `recipes/` | Where on the disc to find code that is loaded at run time |
| `tools/` | Setup, release, documentation pictures and checks |

The launcher settings (`app/ui/options.js`, `app/src/options.rs`) and the in-game menu (`titles/common/philemon_menu.cpp`) edit the same files. Change them together.

## Test

```bat
cd app && cargo test
```

To try the interface without rebuilding the full program, set `PHILEMON_PAYLOAD` to the full path of `payload` and use `cargo run`.
