#pragma once
#include <string>
#include <vector>
struct PluginFunc {
    std::string name;   // Lites-visible name, e.g. mathx.double
    std::string symbol; // exported C symbol
    std::string args;   // n/b/s/i/p
    char ret = 'v';
};
struct Plugin {
    std::string lib;    // dll/so path or file name (stored as given)
    std::vector<PluginFunc> funcs;
};
struct Program {
    std::string code;                 // x86-64 machine code
    unsigned globals = 0;
    std::vector<std::string> strings, files;
    std::vector<Plugin> plugins;
    bool usesWindow = false;
};
// Throws std::runtime_error with "file:line: error: ..." on a bad program.
Program compileFile(const std::string& path, bool windows);
