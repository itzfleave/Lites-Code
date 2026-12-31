# Lites libraries

## Use a library

Import an installed library in a .li file:

    use mathlib

A local module can be imported by file name:

    use "player.li"

The new syntax does not need semicolons. Older use name; code remains supported.

## Install libraries

    lites install ./mylib
    lites install owner/repo
    lites install owner/repo/folder
    lites install name
    lites install -r requirements.txt

Other commands:

    lites list
    lites freeze
    lites show mylib
    lites uninstall mylib
    lites newlib mylib

Libraries are stored in %LOCALAPPDATA%\Lites\libs on Windows or ~/.lites/libs on Linux. A libs folder beside the source file is searched first.

## Create a library

lites newlib mylib creates:

    mylib/
      lites.pkg
      lib.li

Write new libraries using the beginner-friendly syntax:

    fn.double (var.value)
        return var.value * 2
    end

Users can then write:

    use mylib
    show double(21)

Library modules can still use the older brace-and-semicolon syntax.

## Native C++ libraries

Export a C-compatible function and declare it in the library:

    plugin "mylib.dll" {
        fn.number mylib.add(var.number.a, var.number.b) = "lites_add";
    }

Build a shared library with an appropriate C++ compiler. The public helper header is include/lites_plugin.h. See docs/LANGUAGE.md for the value formats and plugin rules.

Native plugins can execute arbitrary native code. Install libraries only from sources you trust.
