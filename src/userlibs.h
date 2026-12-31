#pragma once
#include <cstdlib>
#include <filesystem>
// The per-user library folder, shared by the compiler and the library manager.
inline std::filesystem::path userLibs() {
#ifdef _WIN32
    if (const wchar_t* base = _wgetenv(L"LOCALAPPDATA")) return std::filesystem::path(base) / "Lites" / "libs";
#else
    if (const char* home = getenv("HOME")) return std::filesystem::path(home) / ".lites" / "libs";
#endif
    return std::filesystem::path("libs");
}
