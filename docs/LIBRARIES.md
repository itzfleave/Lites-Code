# Making libraries for Lites

This guide is for people who want to **use Lites** and **create libraries** for it.

## Where libraries go (important)
Put libraries in:

`C:\Users\Usmonbek\Documents\Lites\libs\` (next to `lites.exe`)

Lites resolves name imports from this folder.

## 1) Lites module libraries (`.li`) — easiest
A `.li` file can act like a library/module.

**`libs/mathx.li`**
```li
fn.clamp01 (var.x) {
    if (var.x < 0) { return 0; }
    if (var.x > 1) { return 1; }
    return var.x;
}
```

**Use it in a program:**
```li
use mathx;
show.txt (fn.clamp01 (1.5));
```

You can also organize modules in folders:
- `libs/my/tools.li` -> `use my.tools;`

## 2) Native C++ libraries (`.dll` / `.so`) — for new built-in-style features
Use this when you want speed, OS access, or custom features.

### Step A: write the C++ library
Create a `.cpp` file and export functions with the Lites ABI:

```cpp
#include <cstdint>
#include <cstring>

static double asNum(uint64_t v) { double d; std::memcpy(&d, &v, 8); return d; }
static uint64_t fromNum(double d) { uint64_t v; std::memcpy(&v, &d, 8); return v; }

extern "C" __declspec(dllexport) uint64_t lites_add(const uint64_t* args) {
    return fromNum(asNum(args[0]) + asNum(args[1]));
}
```

Notes:
- On Linux use `extern "C" __attribute__((visibility("default"))) ...` (or just `extern "C"`).
- You can include `include/lites_plugin.h` from this repo for helper conversions.

### Step B: build the DLL
Example (MinGW-w64 on Windows):
```bat
g++ -shared -O2 -std=c++17 -o mathx.dll mathx.cpp
```

Copy the resulting `mathx.dll` into:
`C:\Users\Usmonbek\Documents\Lites\libs\`

### Step C: declare and call it from Lites
```li
plugin "mathx.dll" {
    fn.number mathx.add(var.number.a, var.number.b) = "lites_add";
}

show.txt (mathx.add (2, 3));
```

`plugin "mathx.dll"` looks in `Lites/libs` automatically.

## Value format (ABI)
Each argument/result is a `uint64_t`:
- `number` / `bool`: IEEE-754 `double` bits (`true` = 1.0, `false` = 0.0)
- `text`: pointer to a C++ `std::string` object (read-only)
- `color`: packed RGBA (`r | g<<8 | b<<16 | a<<24`)
- `image`: image handle id

Function signature:
```cpp
extern "C" uint64_t my_fn(const uint64_t* args);
```

## What the language expects (read the source)
You don't have to modify Lites core to make a library, but you *do* need to see
the exact contract it uses. The authoritative places in `src/` are:

- `src/builtins.h` — the master list of builtin calls: `X(lites name, C function, arg types, result type)`.
  Type letters: `n` = number, `b` = bool, `s` = text, `i` = image, `p` = color/pixel, `v` = nothing.
- `src/runtime.cpp`, lines 54–65 — value encoding (`N`, `V`, `B`, `T`, `S`, `I`).
  `T()` interns every text value in a runtime-owned `std::string` pool; `S()` reads it.
- `src/runtime.cpp`, lines 627–629 — `typedef uint64_t (*Fn)(const u64*)` and `table[] = { BUILTINS(X) }`.
  Plugin functions are appended to this same table at startup.
- `src/compiler.cpp`, `Gen::finishLib` — the calling convention:
  Windows = `rcx` points to the arg array + 32-byte shadow space; Linux = `rdi` points to it.
  Result comes back in `rax`; the caller owns the stack.
- `src/compiler.cpp`, `Gen::expr` (plugin branch) and `Checker` — how `plugin` declarations are
  type-checked and mapped to an index in the runtime call table.
- `src/compiler.h` — `PluginFunc` / `Plugin` / `Program` structures.
- `src/cli.cpp` — payload format (code, globals, strings, files, plugin libraries + symbol names).

Because `text` values are pointers into the runtime's intern pool, a native plugin should
**take text arguments and return numbers/bools/colors/images**; returning a newly allocated
`std::string*` requires matching the runtime's C++ runtime and leaks unless the runtime frees it.

## Tips
- Keep exported symbol names simple and stable.
- Validate inputs in your C++ code (ranges, null/size assumptions).
- Prefer returning numbers/bools/colors/images from native plugins.
- Ship your library as: `libs/<name>.dll` + a small `.li` example/readme.