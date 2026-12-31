#pragma once
// Lites native library (plugin) API header.
// Put compiled libraries in: <Lites>/libs  (next to lites.exe)
// Windows: .dll  |  Linux: .so
//
// A Lites native function has this signature:
//   extern "C" LITES_EXPORT uint64_t my_fn(const uint64_t* args);
//
// "args" contains N values in order. Return one value (or 0 for "nothing").
// All values are passed as 8-byte uint64_t.
//
// Value encoding:
// - number: IEEE-754 double bits
// - bool:   0.0 (false) or 1.0 (true) as double bits
// - text:   pointer to a C++ std::string object (read-only in the runtime)
// - color:  packed RGBA = (r | g<<8 | b<<16 | a<<24), low 32 bits used
// - image:  image handle id (number-like handle managed by runtime)

#include <cstdint>
#include <cstring>
#include <string>

#ifdef _WIN32
  #define LITES_EXPORT __declspec(dllexport)
#else
  #define LITES_EXPORT
#endif

namespace lites {

inline double asNumber(uint64_t v) {
    double d;
    std::memcpy(&d, &v, 8);
    return d;
}

inline uint64_t fromNumber(double d) {
    uint64_t v;
    std::memcpy(&v, &d, 8);
    return v;
}

inline bool asBool(uint64_t v) { return asNumber(v) != 0.0; }
inline uint64_t fromBool(bool b) { return fromNumber(b ? 1.0 : 0.0); }

inline const std::string& asText(uint64_t v) {
    static const std::string empty;
    return v ? *reinterpret_cast<const std::string*>(static_cast<uintptr_t>(v)) : empty;
}

// Return a text value by interning through a runtime-provided hook is not exposed;
// for native plugin returns, prefer returning numbers/bools/colors/images.
// (Text arguments are fully supported.)

inline uint32_t asColor(uint64_t v) { return static_cast<uint32_t>(v); }
inline uint64_t fromColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return (uint64_t)r | ((uint64_t)g << 8) | ((uint64_t)b << 16) | ((uint64_t)a << 24);
}

inline uint64_t fromImageHandle(uint64_t handle) { return handle; }
inline uint64_t asImageHandle(uint64_t v) { return v; }

} // namespace lites
