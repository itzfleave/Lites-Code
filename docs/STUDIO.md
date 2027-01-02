# Lites Studio

Double-click `lites.exe`, or run `lites studio` or `lites studio file.li`.
It opens in an Edge or Chrome app window and works offline. Nothing else has to be installed.

- Completion, parameter hints, hover help, snippets (`Ctrl+Space`)
- Errors underlined while you type, with quick fixes (`Ctrl+.`) and "Fix all" in Commands
- Typing mistakes such as `shwo` are corrected (can be turned off in settings)
- Debugger: runs through the native backend with source-level instrumentation; click left of a line number for a breakpoint. `F5` debug/continue, `F10` over,
  `F8` into, `Shift+F8` out, `Shift+F5` stop. Variables and call stack are shown.
- File actions: `Ctrl+S` save, `Ctrl+O` open folder, `Ctrl+Alt+N` new file.
- Run `Ctrl+F5` (bytecode interpreter), build app `Ctrl+Shift+B` (native compiler), format `Shift+Alt+F`, command palette `Ctrl+Shift+P`.
- Fullscreen `F11` (also in Settings)
- Go to definition `F12`, rename `F2`, find and replace `Ctrl+F` / `Ctrl+H`.
  App-level shortcuts work while focus is outside the editor too.
- Files, outline, search in folder, library installer, function reference

Limits: the compiler reports one error at a time, so the Problems list can be incomplete until
the first errors are fixed. Debugging cannot pause a running program that has no breakpoint.
Autosave is on by default.

The editor is [Monaco](https://github.com/microsoft/monaco-editor) (MIT, see `third_party/monaco`).
The Studio server listens only on 127.0.0.1 and requires a random key for every request.
