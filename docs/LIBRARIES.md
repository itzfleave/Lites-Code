# Lites libraries

## Using one
`lites install owner/repo` (or a folder, a `.li` file, or a name from `packages.txt`),
then `use name;`. Libraries are stored in `%LOCALAPPDATA%\Lites\libs` (Linux `~/.lites/libs`).
A `libs` folder beside your source file is searched first.

## Writing one
`lites newlib mylib` creates:

    mylib/lites.pkg    name, version, description, requires (comma separated)
    mylib/lib.li       your functions

Test with `lites install ./mylib`. To publish, push the folder's contents to a GitHub
repository; others run `lites install you/mylib`, or `lites install you/repo/mylib`
if the library is a folder inside a repository. To install by short name, add a line
`mylib you/mylib` to `packages.txt` in the Lites repository.

## Native C++ code
Export `extern "C"` functions taking `const uint64_t* args` and returning `uint64_t`
(see `include/lites_plugin.h`). Put the DLL next to `lib.li` and declare it there:

```li
plugin "mylib.dll" {
    fn.number mylib.add(var.number.a, var.number.b) = "lites_add";
}
```

Build with `g++ -shared -O2 -static -o mylib.dll mylib.cpp`.
`number` and `bool` are double bits, `color` is packed RGBA, `image` is a handle,
`text` arguments point to a `std::string`.
