# Lites 0.2

**Simple to read. Powerful to build. Fast to run.**

Lites is a small compiled programming language. Its beginner-friendly syntax is designed to read almost like plain instructions, while the compiler keeps the existing native-code backend and the language's growing standard library.

Programs use the .li file extension.

## Quick start

On Windows, unzip the Lites folder and open Command Prompt in your project:

    lites new MyFirstApp
    cd MyFirstApp
    lites run
    lites build

A first program:

    show "Hello from Lites!"

Save that as hello.li, then run:

    lites run hello.li

You do not need to type semicolons or braces in the new syntax.

## A small complete example

    var.name = "Alex"
    var.score = 10

    show "Welcome, " + var.name

    when var.score = 10
        show "Perfect score!"
    else
        show "Keep going!"
    end

    repeat 3
        show "Learning Lites"
    end

    fn.add (var.a, var.b)
        return var.a + var.b
    end

    var.total = add(20, 22)
    show var.total

## Main commands

| Command | Purpose |
|---|---|
| lites new NAME | Create a project |
| lites run [file.li] | Compile and run a program |
| lites build [file.li] | Build a standalone app in build/ |
| lites check [file.li] | Check a program without running it |
| lites studio [file.li] | Open Lites Studio |
| lites install NAME | Install a library |
| lites list | List installed libraries |
| lites help | Show command help |

## Design principles

- **Readable first:** indentation and clear words replace most punctuation.
- **One clear way:** common tasks have simple, consistent forms.
- **Power underneath:** advanced libraries and native plugins remain available.
- **Fast by design:** the compiler continues to generate x86-64 machine code.
- **Flexible:** types are inferred from the first value, with optional explicit types.
- **Compatibility:** existing brace-and-semicolon .li files continue to work.

## What is implemented today

- Variables, numbers, text, booleans, colors and images.
- Functions, return values, conditions, counted loops, range loops, while loops and game loops.
- Dynamic homogeneous number/text arrays, bitwise operations and match/case selection.
- Math, text, time, files, environment access and native C++ plugins.
- Basic 2D windows, drawing, keyboard and mouse input.
- Image creation, loading, saving, pixel and channel access, transforms and CPU filters.
- Project commands, library installation and Lites Studio.

**Not implemented yet:** 3D rendering, video processing, GPU compute, parallel loops, a full desktop-widget toolkit, networking, an optimizing compiler and a built-in debugger/profiler. These are planned areas, not features that this version claims to provide.

See docs/LANGUAGE.md for the language guide and docs/LIBRARIES.md for libraries.

## Build from source

On Linux, install g++, mingw-w64, python3 and libx11-dev, then run:

    ./build.sh

The build creates out/lites and out/lites.exe. The GitHub Actions build workflow also checks the beginner-syntax regression test and refreshes the checked-in Windows executable when a source change is pushed to main.

## Repository layout

- src/ — compiler, parser, runtime, CLI, Studio and surface-syntax normalizer.
- include/ — public C++ header for native plugins.
- libs/ — libraries that ship with or are installed for Lites.
- examples/ — small programs written in the beginner-friendly syntax.
- tests/ — regression programs.
- docs/ — language, library and contributor documentation.
- third_party/ — bundled third-party image headers.


## Recent language additions

- Text-keyed dictionaries (maps) with number or text values.
- List capacity reservation and capacity inspection.
- More compile-time constant folding for arithmetic and literal text expressions.

- Boolean lists and text split/join helpers.

- Maps also support booleans, sorted key/value snapshots and explicit release.
- Lists support boolean values, search, sorting, reversing, cloning and explicit release.
- Built-in resolution uses indexed tables to reduce repeated compiler lookup work.

- Enums with implicit or explicit numeric values, optional function parameters, and file/folder copy/move/create/remove utilities.
