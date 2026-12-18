# customTerminal

A terminal emulator written from scratch in C. It runs zsh on a pseudo-terminal, parses the shell's output and escape sequences into its own screen grid, and renders it in an SDL3 window with FreeType fonts.

This is the second project in my "custom series", where I rebuild everyday software from the ground up to understand how it works. The first was [customOs](https://github.com/kmk541124-creator/customOs). I'm building this one without AI assistance.

> 한국어 README: [README.ko.md](README.ko.md)

## Features

- **PTY** — launches zsh with `forkpty` (80×24, `TERM=xterm-256color`) and reads its output with non-blocking `poll`
- **Escape sequence parser** — a byte-by-byte state machine for ESC, CSI and OSC sequences
  - cursor movement: `A` `B` `C` `D` `H` `f` `G` `d`
  - erase display / line: `J` `K`
  - multi-parameter parsing (`ESC[5;10H`), private sequences (`ESC[?2004h`) and unsupported sequences are skipped safely
- **Control characters** — `\r`, `\n`, `\b`, and tab stops every 8 columns
- **Screen grid** — 80×24 character grid with deferred line wrap, cursor clamping, and scrolling
- **Rendering** — SDL3 window sized from the font's cell metrics; every printable ASCII glyph is rasterized once with FreeType (Menlo, 16px) and cached as a GPU texture
- **Keyboard input** — SDL text input is forwarded to the shell; Enter → `\r`, Backspace → `0x7F`

## How it works

```
 keyboard ──► SDL events ──► PTY master ──► zsh
                                  │
 window  ◄── renderer ◄── grid ◄── parser ◄┘
```

Everything runs in a single loop: poll the PTY for output, feed each byte to the parser, handle SDL input events, then draw the grid.

## Project structure

| File | Description |
| --- | --- |
| `Terminal.c` | First prototype: runs zsh in a PTY and relays raw bytes through the host terminal |
| `screen.c` | The GUI terminal: parser, screen grid and SDL3/FreeType renderer |
| `fonts/` | Font used for rendering |

## Build and run (macOS)

PTY prototype:

```sh
clang Terminal.c -o Terminal
./Terminal
```

GUI terminal (requires SDL3 and FreeType, e.g. `brew install sdl3 freetype pkg-config`):

```sh
clang screen.c -o mutty $(pkg-config --cflags --libs sdl3 freetype2)
./mutty
```

Run it from the repository root so the font in `fonts/` can be found.

## Roadmap

- Performance and code structure improvements
- Prebuilt binary release
