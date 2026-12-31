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
| `lites test` | run every `tests\*.li` |
| `lites clean` | delete `build\` in a project |
| `lites studio [file.li]` | editor with Check, Run (F5), and Build app buttons |
| `lites install` / `uninstall` | add or remove the command |
| `lites version` / `help` | |

`format` and `debug` are listed in the spec but not implemented; they say so.

---

## Folders in this repository

| Folder | What's in it |
|---|---|
| `src/` | Lites source: lexer, parser, type checker, x86-64 codegen, runtime, CLI, Studio |
| `include/` | `lites_plugin.h` — public C++ helpers for native library authors |
| `libs/` | **Library folder** (next to `lites.exe`); put your libraries here |
| `docs/` | `LANGUAGE.md`, `LIBRARIES.md`, `SOURCE_LAYOUT.md` |
| `tests/` | Language/runtime tests (`lites test`) |
| `third_party/` | Bundled stb image headers (needed to rebuild) |

`build.sh` rebuilds the compiler and runtime stubs (Linux / MinGW-w64).

---

## Making libraries for Lites

Libraries live in **`libs\` next to `lites.exe`** (e.g.
`C:\Users\<you>\Documents\Lites\libs`).

### Option A — `.li` module library (easiest)

Put `fn.*` definitions in `libs\mylib.li` (or `libs\my\tools.li`) and import by name:

```li
use mylib;
show.txt (fn.my_func (2, 3));
```

### Option B — native C++ library (`.dll` on Windows, `.so` on Linux)

For speed, OS access, or new built-in-style functions. Write a shared library
exporting C functions with this signature:

```cpp
#include <cstdint>
#include <cstring>

static double asNum(uint64_t v) { double d; std::memcpy(&d, &v, 8); return d; }
static uint64_t fromNum(double d) { uint64_t v; std::memcpy(&v, &d, 8); return v; }

extern "C" __declspec(dllexport) uint64_t lites_add(const uint64_t* args) {
    return fromNum(asNum(args[0]) + asNum(args[1]));
}
```

Build it into `libs\mathx.dll`, then declare and call it:

```li
plugin "mathx.dll" {
    fn.number mathx.add(var.number.a, var.number.b) = "lites_add";
}

show.txt (mathx.add (2, 3));
```

Every value is an 8-byte `uint64_t`:

| Lites type | Encoding |
|---|---|
| `number`, `bool` | IEEE-754 `double` bits (`true` = 1.0, `false` = 0.0) |
| `text` | pointer to a C++ `std::string` (read-only argument) |
| `color` | packed RGBA `r \| g<<8 \| b<<16 \| a<<24` |
| `image` | image handle id |

Prefer returning numbers/bools/colors/images: `text` values are pointers into
the runtime's own interned `std::string` pool.

**Full guide:** `docs/LIBRARIES.md` — including a **"What the language expects
(read the source)"** section with exact files and line numbers that define the
ABI, calling convention, and type system.

**Language reference & builtin list:** `docs/LANGUAGE.md`
**Source map:** `docs/SOURCE_LAYOUT.md`
**C++ helper header:** `include/lites_plugin.h`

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

Tested on Windows (MSYS2 MinGW-w64, `lites test` passes) and Linux.
