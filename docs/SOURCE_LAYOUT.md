# Lites source layout (for readers/contributors)

This is a small codebase. Here is where things are:

## Folders
- `src/` — Lites source code (compiler, runtime, CLI, Studio)
- `include/` — public header(s) for native library/plugin authors (`lites_plugin.h`)
- `libs/` — libraries (user/extensible). **This is the fixed library location** (`.../Lites/libs`)
- `examples/` — example `.li` programs
- `tests/` — language/runtime tests (`lites test`)
- `docs/` — language and library docs
- `third_party/` — bundled third-party code (stb)

## Key source files
- `src/compiler.cpp` — lexer, parser, type checker, x86-64 code generator, module/plugin resolution
- `src/compiler.h` — compiler API / program data structures
- `src/runtime.cpp` — runtime library (builtins, drawing/window/input/files, plugin loader) and program loader
- `src/builtins.h` — builtin function table (name, C symbol, arg types, return type)
- `src/cli.cpp` — `lites` command (run/interpret/build/check/test/etc.)
- `src/studio.h` — Windows Lites Studio UI
- `src/install.h` — install/uninstall command handling

## How it works (high level)
1. `compileFile(...)` parses `.li` source (including `use` modules and `plugin` declarations).
2. The compiler type-checks and generates x86-64 machine code.
3. `lites build` appends that code + metadata to a runtime stub to make a standalone app.
4. `lites run` / `lites interpret` does the same flow but runs immediately (interpreter-style command).
5. Native plugin calls are resolved at program startup by loading `.dll/.so` from `libs/` (or explicit path) and calling exported C symbols.

## Extending Lites
- **No core rebuild needed for users:** add `.li` modules or native `.dll/.so` libraries in `libs/`.
- **Core change (requires rebuild):** add a builtin in `src/builtins.h` + implement in `src/runtime.cpp` (and update docs/tests).