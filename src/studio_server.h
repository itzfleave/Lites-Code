#pragma once
#include <functional>
#include <string>
#include <vector>
// Lites Studio: serves the IDE to a browser window on 127.0.0.1 only.
struct StudioHost {
    // Builds `source` (with `text` instead of the saved file) and returns the program path.
    std::function<std::string(const std::string& source, const std::string& out, bool debug)> build;
    std::function<void(const std::string& name)> newProject;
    std::string self;                    // path of the lites program
};
int runStudio(const StudioHost& host, const std::string& openPath);
