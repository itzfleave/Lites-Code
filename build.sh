#!/bin/sh
# Builds lites (Linux) and lites.exe (Windows) on Linux. Needs g++, mingw-w64, python3, libx11-dev.
set -e
cd "$(dirname "$0")"
mkdir -p out
FLAGS="-std=c++17 -O3 -flto -DNDEBUG -Wall -Isrc -Ithird_party"
MINGW=x86_64-w64-mingw32
$MINGW-windres src/app.rc out/app.o
g++ $FLAGS src/runtime.cpp -o out/stub_linux -static-libstdc++ -static-libgcc -ldl -lX11 -Wl,--as-needed -s
$MINGW-g++ $FLAGS src/runtime.cpp out/app.o -o out/stub_win.exe -static -lgdi32 -luser32 -lwinmm -Wl,--stack,16777216 -s
python3 - <<'PY'
with open('out/stubs.h', 'w') as f:
    for name, path in (('STUB_LINUX', 'out/stub_linux'), ('STUB_WIN', 'out/stub_win.exe')):
        data = open(path, 'rb').read()
        f.write('static const unsigned char %s[] = {%s};\n' % (name, ','.join(map(str, data))))
PY
python3 studio/gen_files.py out/studio_files.h
g++ $FLAGS -Iout src/compiler.cpp src/cli.cpp src/studio_server.cpp -o out/lites -static-libstdc++ -static-libgcc -lpthread -s
$MINGW-g++ $FLAGS -Iout src/compiler.cpp src/cli.cpp src/studio_server.cpp out/app.o -o out/lites.exe -static -lgdi32 -luser32 -lcomdlg32 -ladvapi32 -lshell32 -lws2_32 -Wl,--stack,16777216 -s
echo "built out/lites and out/lites.exe"
