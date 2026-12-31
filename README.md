# Lites 0.1

A small programming language (`.li`) with its own compiler and interpreter mode,
written in C++. It turns `.li` programs into x86-64 machine code and can either
run them immediately or package them as standalone apps.

**You do not need Visual Studio, a C++ compiler, or any other package to use it.**

Source is available for reading and auditing under `LICENSE.txt`. You can build
your own libraries against Lites without modifying or redistributing Lites core.

---

## Quick start (Windows)

1. Unzip anywhere and double-click `lites.exe` (Lites Studio opens), or click
   **Install commands** in Studio to add `lites` to your PATH (per-user, no admin).
2. Open a NEW Command Prompt:

```bat
lites new MyGame
cd MyGame
lites run
lites build
```

`lites.exe` is not code-signed, so Windows SmartScreen may warn
(More info > Run anyway).

Quick test — put this in `hello.li` and run `lites run hello.li`:

```li
show.txt ("Hello from Lites");
```

## Commands

| Command | What it does |
|---|---|
| `lites new NAME` | create a project |
| `lites run [file.li]` | interpreter mode: compile and run immediately |
| `lites interpret [file.li]` | same as `run` |
| `lites build [file.li]` | compiler: standalone app in `build\` (`assets\` is copied next to it) |
| `--window` / `--console` | Windows app without / with a console (automatic by default) |
| `--target windows` or `linux` | build for the other system from either one |
| `lites check [file.li]` | report errors only |
| `lites clean` | delete `build\` in a project |
| `lites studio [file.li]` | editor with Check, Run (F5), and Build app buttons |
| `lites install` / `uninstall` | add or remove the command |
| `lites version` / `help` | |

`format` and `debug` are listed in the spec but not implemented; they say so.

---

## Libraries (like pip)

```bat
lites install ./mylib              a folder or a single .li file
lites install owner/repo           from GitHub (add @tag for a version)
lites install owner/repo/folder    one library folder inside a repository
lites install name                 from the index, packages.txt
lites install -r requirements.txt
lites list    | lites freeze | lites show mylib | lites uninstall mylib
lites newlib mylib                 start your own library
```

Then `use mylib;` in a program. A library is a folder with `lib.li` and `lites.pkg`
(name, version, description, requires). Native DLLs go in the same folder and are
declared with `plugin` inside `lib.li`; `lites build` copies them to `build\plugins`.
Libraries can contain native code, so install only ones you trust.

## Folders in this repository

| Folder | What's in it |
|---|---|
| `src/` | Lites source: lexer, parser, type checker, x86-64 codegen, runtime, CLI, Studio |
| `include/` | `lites_plugin.h` — public C++ helpers for native library authors |
| `libs/` | **Library folder** (next to `lites.exe`); put your libraries here |
| `docs/` | `LANGUAGE.md`, `LIBRARIES.md`, `SOURCE_LAYOUT.md` |
| `third_party/` | Bundled stb image headers (needed to rebuild) |

`build.sh` rebuilds the compiler and runtime stubs (Linux / MinGW-w64).

---

## What works, by roadmap stage

| Stage | Status |
|---|---|
| 1 Language | Done: variables, `var.` rule, number/text/bool/color/image types, functions, conditions, loops, `use` modules, compile and runtime errors with line numbers |
| 2 Standard library | Partial: math, text, files, time, console, env, plugins. No lists or collections |
| 3 2D graphics | Partial: window, rounded rectangles, circles, lines, text, images, keyboard, mouse |
| 4 Pixel processing | Partial: CPU only. Get/set pixels and channels, crop, resize, rotate, flip, filters, compare. No GPU, SIMD, or parallel loops |
| 5 2D game framework | Not built (only game loop, delta time, image drawing) |
| Audio | Basic, Windows only: tones and WAV playback |
| 6-9 3D, video, GPU, debugger, profiler | Not built |

Also not built: desktop UI widgets, networking, macOS, optimizer, debug info.
Calls that are not available stop the build with a clear message.

## Rebuilding Lites itself (only if you change its source)

On Linux: `./build.sh` (needs g++, mingw-w64, python3, libX11 headers).
On Windows: compile `src/runtime.cpp` for the stub, generate `out/stubs.h`,
then compile `src/compiler.cpp` + `src/cli.cpp` with `out/stubs.h`.

Tested on Windows (MSYS2 MinGW-w64) and Linux.
