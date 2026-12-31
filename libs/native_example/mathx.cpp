// Example native Lites library (build to mathx.dll and place in .../Lites/libs)
// Build (MSYS2 mingw): g++ -shared -O2 -std=c++17 -o ../mathx.dll mathx.cpp
#include <cstdint>
#include <cstring>
static double asNum(uint64_t v){ double d; std::memcpy(&d,&v,8); return d; }
static uint64_t fromNum(double d){ uint64_t v; std::memcpy(&v,&d,8); return v; }
extern "C" __declspec(dllexport) uint64_t lites_add(const uint64_t* a){ return fromNum(asNum(a[0]) + asNum(a[1])); }
