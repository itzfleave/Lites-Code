# Lites libraries

Put libraries here (this folder is next to `lites.exe`):
`...\Documents\Lites\libs`

Supported libraries (name import: `use mylib;`):
- `mylib.li` — Lites module/library (easy, no C++ build needed)
- `mylib.dll` (Windows) / `mylib.so` (Linux) — native C++ library (for new built-in-style functions)

## Native C++ library quick start
1. Copy `include/lites_plugin.h` helpers/signature style.
2. Build a shared library (`.dll`/`.so`) exporting:
   `extern "C" uint64_t my_fn(const uint64_t* args);`
3. Put the `.dll`/`.so` in this `libs/` folder.
4. Declare it in Lites:

```li
plugin "mylib.dll" {
    fn.number mylib.add(var.number.a, var.number.b) = "my_fn";
}
```

See `docs/LIBRARIES.md` for full details and examples.
