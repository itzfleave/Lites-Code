# Lites source layout

## Folders

- src/ — compiler, parser, native code generator, runtime, CLI, Studio and simple-syntax normalizer.
- assets/ — Lites application icon used by the Windows resource build.
- include/ — public C++ helpers for native library authors.
- libs/ — built-in or user-installed library folders.
- examples/ — beginner-friendly example programs.
- tests/ — regression programs run by the build workflow.
- docs/ — language, library and contributor documentation.
- third_party/ — bundled image helper headers.

## Key source files

- src/compiler.cpp — lexer, parser, type checker, x86-64 code generator and module/plugin resolution.
- src/compiler.h — compiler API and program data structures.
- src/simple_syntax.h — converts readable line-based syntax into the core grammar before lexing.
- src/runtime.cpp — runtime calls, drawing/window/input/files, plugin loading and program loader.
- src/builtins.h — built-in function table.
- src/cli.cpp — lites command-line interface.
- src/studio.h — Windows Lites Studio UI.
- src/install.h — per-user PATH and Windows .li file-association setup.
- include/lites_plugin.h — public plugin interface.

## How compilation works

1. The compiler reads a .li file.
2. The simple-syntax normalizer translates beginner-friendly statements into the existing core grammar. Legacy syntax passes through.
3. The lexer and parser build the program representation.
4. The type checker validates variables, expressions, functions and built-ins.
5. The code generator emits x86-64 machine code.
6. lites build packages the code with the runtime stub; lites run compiles and executes it.

## Extending Lites

- Add .li library modules without rebuilding the compiler.
- Add native shared libraries through the plugin interface.
- Change core syntax or built-ins in src/, then rebuild with ./build.sh.
- Keep examples and regression tests updated when changing language behavior.
