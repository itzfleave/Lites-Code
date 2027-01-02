// The lites command and Lites Studio.
#include "compiler.h"
#include "userlibs.h"
#include <chrono>
#include "stubs.h"
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <algorithm>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <dlfcn.h>
#endif
namespace fs = std::filesystem;
using std::string;
static const char* VERSION = "0.2.0";
#ifdef _WIN32
static const bool HOST_WINDOWS = true;
#else
static const bool HOST_WINDOWS = false;
#endif

struct Options { string source, output; bool windows = HOST_WINDOWS; int gui = -1; bool debug = false; bool interpret = false; };

static void writeFile(const fs::path& p, const string& data) {
    FILE* f = fopen(p.string().c_str(), "wb");
    if (!f) throw std::runtime_error("error: cannot write " + p.string() + " (is the program still running?)");
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = fclose(f) == 0 && ok;
    if (!ok) throw std::runtime_error("error: writing " + p.string() + " failed");
}

static string defaultSource() {
    for (const char* c : {"project.li", "src/main.li", "main.li"}) if (fs::exists(c)) return c;
    throw std::runtime_error("error: no .li file given, and there is no project.li here");
}

// Compile and write a standalone program: runtime stub + machine code + data.
static fs::path build(Options o) {
    if (o.source.empty()) o.source = defaultSource();
    fs::path src = fs::absolute(o.source);
    if (src.extension() != ".li") throw std::runtime_error("error: Lites source files end in .li");
    Program p = compileFile(src.string(), o.windows, o.debug, nullptr, !o.interpret, o.interpret);
    bool gui = o.gui < 0 ? p.usesWindow : o.gui == 1;
    bool project = src.filename() == "project.li";
    fs::path out = o.output.empty()
        ? fs::path("build") / ((project ? src.parent_path().filename() : src.stem()).string() + (o.windows ? ".exe" : ""))
        : fs::path(o.output);
    out = fs::absolute(out);
    if (out.has_parent_path()) fs::create_directories(out.parent_path());

    string bin((const char*)(o.windows ? STUB_WIN : STUB_LINUX), o.windows ? sizeof STUB_WIN : sizeof STUB_LINUX);
    if (o.windows && gui) {                                   // no console window
        uint32_t pe; memcpy(&pe, &bin[0x3C], 4);
        bin[pe + 0x5C] = 2;
    }
    uint64_t start = bin.size();
    auto u32 = [&](uint32_t v) { bin.append((const char*)&v, 4); };
    auto str = [&](const string& s) { u32((uint32_t)s.size()); bin += s; };
    str(o.interpret ? string() : p.code); u32(p.globals); u32((uint32_t)p.strings.size()); for (auto& s : p.strings) str(s);
    u32((uint32_t)p.files.size()); for (auto& s : p.files) str(s);
    u32((uint32_t)p.plugins.size());
    for (auto& pl : p.plugins) {
        fs::path lib = pl.lib;
        string rel = "plugins/" + lib.parent_path().filename().string() + "_" + lib.filename().string();
        fs::create_directories(out.parent_path() / "plugins");
        fs::remove(out.parent_path() / rel);
        fs::copy_file(lib, out.parent_path() / rel);
        str(rel); u32((uint32_t)pl.funcs.size());
        for (auto& fn : pl.funcs) str(fn.symbol);
    }
    u32(gui);
    str(o.interpret ? p.bytecode : string());
    bin.append((const char*)&start, 8); bin += "LITESAPP";
    writeFile(out, bin);
    if (!o.windows) fs::permissions(out, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add);

    // ship the assets folder next to the program
    fs::path assets = src.parent_path() / "assets";
    fs::path dest = out.parent_path() / "assets";
    if (fs::is_directory(assets) && !fs::equivalent(src.parent_path(), out.parent_path()))
    {   // file by file: MinGW's recursive copy cannot overwrite
        fs::create_directories(dest);
        for (auto& e : fs::recursive_directory_iterator(assets)) {
            fs::path to = dest / fs::relative(e.path(), assets);
            if (e.is_directory()) fs::create_directories(to);
            else { fs::remove(to); fs::copy_file(e.path(), to); }
        }
    }
    return out;
}

static int runProgram(const fs::path& exe, const fs::path& cwd) {
#ifdef _WIN32
    STARTUPINFOA si = {sizeof si}; PROCESS_INFORMATION pi;
    string cmd = "\"" + exe.string() + "\"";
    if (!CreateProcessA(0, cmd.data(), 0, 0, TRUE, 0, 0, cwd.string().c_str(), &si, &pi)) throw std::runtime_error("error: cannot start " + exe.string());
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    return (int)code;
#else
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) { if (chdir(cwd.c_str()) == 0) execl(exe.c_str(), exe.c_str(), (char*)0); _exit(127); }
    int st = 0; waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
#endif
}

#include "packages.h"

// Compile to portable bytecode, package it with the runtime stub, and run the interpreter.
static int runInterpreted(Options o) {
    if (o.source.empty()) o.source = defaultSource();
    fs::path src = fs::absolute(o.source);
    if (src.extension() != ".li") throw std::runtime_error("error: Lites source files end in .li");
    TempDir tmp;                                            // removed again afterwards
    Options bo = o; bo.interpret = true; bo.output = (tmp.path / (o.windows ? "app.exe" : "app")).string(); bo.gui = (o.gui < 0 ? 0 : o.gui);
    return runProgram(build(bo), src.parent_path());
}

static void newProject(const string& name) {
    fs::path d = name;
    if (fs::exists(d)) throw std::runtime_error("error: " + name + " already exists");
    for (const char* s : {"src", "assets/images", "tests"}) fs::create_directories(d / s);
    writeFile(d / "project.li", "// Entry point of the project.\nuse \"src/main.li\";\n");
    string title = d.filename().string();
    if (title.empty()) title = "My App";
    for (char& c : title) if (c == '"' || c == '\\') c = ' ';
    writeFile(d / "src/main.li",
        "// A window app. show.txt would print to the command line instead.\n"
        "window.create (\"" + title + "\", 640, 360);\n"
        "var.canvas = canvas.create (640, 360);\n\n"
        "loop.game {\n"
        "    input.update ();\n"
        "    if (input.key (\"escape\")) { game.quit (); }\n\n"
        "    canvas.clear (var.canvas, color.rgb (24, 26, 38));\n"
        "    draw.circle (var.canvas, input.mouse.x (), input.mouse.y (), 20, color.yellow);\n"
        "    draw.text (var.canvas, \"Hello World\", 270, 170);\n"
        "    canvas.present (var.canvas);\n"
        "    window.update ();\n"
        "}\n");
    writeFile(d / "tests/math.li", "var.total = 2 + 3;\ntest.expect (var.total == 5, \"2 + 3 is 5\");\n");
    printf("Created %s. Next:  cd %s   then   lites run\n", name.c_str(), name.c_str());
}

static int runTests() {
    if (!fs::is_directory("tests")) throw std::runtime_error("error: there is no tests folder here");
    std::vector<fs::path> list;
    for (auto& e : fs::directory_iterator("tests")) if (e.path().extension() == ".li") list.push_back(e.path());
    std::sort(list.begin(), list.end());
    int failed = 0, total = 0;
    for (auto& t : list) {
        for (int mode = 0; mode < 2; ++mode) {
            int code = 1; ++total;
            try {
                Options o; o.source = t.string(); o.gui = 0; o.interpret = mode == 1;
                fs::path folder = fs::path("build/tests") / (o.interpret ? "interpreter" : "native");
                o.output = (folder / (t.stem().string() + (HOST_WINDOWS ? ".exe" : ""))).string();
                code = runProgram(build(o), fs::current_path());
            } catch (const std::exception& e) { fprintf(stderr, "%s\n", e.what()); }
            printf("%s  %-12s %s\n", code ? "FAIL" : "PASS", mode ? "interpreter" : "native", t.string().c_str()); fflush(stdout);
            failed += code != 0;
        }
    }
    printf("%d passed, %d failed\n", total - failed, failed);
    return failed ? 1 : 0;
}

#include "studio_server.h"
static int studio(const string& open) {
    StudioHost host;
#ifdef _WIN32
    wchar_t self[4096]; GetModuleFileNameW(0, self, 4096); host.self = fs::path(self).u8string();
#else
    host.self = fs::read_symlink("/proc/self/exe").string();
#endif
    host.build = [](const string& source, const string& out, bool debug) {
        Options o; o.source = fs::u8path(source).string(); o.output = fs::u8path(out).string(); o.debug = debug; o.gui = debug || out.find("-run") != string::npos ? 0 : -1; o.interpret = !debug && out.find("-run") != string::npos;
        return build(o).u8string();
    };
    host.newProject = [](const string& name) { newProject(fs::u8path(name).string()); };
    return runStudio(host, open);
}
#include "install.h"

static void help() {
    puts("Lites (native compiler + bytecode interpreter)\n\n"
         "  lites new NAME            create a project\n"
         "  lites run   [file.li]     interpret checked Lites bytecode immediately\n"
         "  lites interpret [file.li] same as run\n"
         "  lites build [file.li]     compile to a standalone program in build/\n"
         "       -o PATH              choose the output file\n"
         "       --target windows|linux\n"
         "       --window             Windows app without a console\n"
         "       --console            Windows app with a console\n"
         "  lites check [file.li]     find errors without building\n"
         "  lites test                run every tests/*.li\n"
         "  lites clean               delete the project's build folder\n"
         "  lites studio [file.li]    open the Lites Studio IDE\n"
         "  lites install NAME...     install libraries (folder, file.li, owner/repo, URL, name)\n"
         "  lites install -r FILE     install everything listed in FILE\n"
         "  lites uninstall NAME      remove a library\n"
         "  lites list | freeze       installed libraries\n"
         "  lites show NAME           details of a library\n"
         "  lites newlib NAME         start a new library\n"
         "  lites install             add the lites command to your PATH\n"
         "  lites uninstall           remove it again\n"
         "  lites version | help");
}

int main(int argc, char** argv) {
    try {
        std::vector<string> a(argv + 1, argv + argc);
#ifdef _WIN32
        SetConsoleOutputCP(CP_UTF8);
        DWORD pids[2];
        if (a.empty() && GetConsoleProcessList(pids, 2) == 1) { FreeConsole(); return studio(""); }   // double-clicked
#endif
        if (!a.empty() && a[0] == "studio") return studio(a.size() > 1 ? a[1] : "");
        if (a.empty() || a[0] == "help" || a[0] == "--help") { help(); return 0; }
        const string cmd = a[0];
        if (cmd == "version" || cmd == "--version") { printf("lites %s\n", VERSION); return 0; }
        if (cmd == "new") { if (a.size() != 2) throw std::runtime_error("usage: lites new NAME"); newProject(a[1]); return 0; }
        if (cmd == "install" && a.size() == 1) return install();      // no names: add lites to PATH
        if (cmd == "uninstall" && a.size() == 1) return uninstall();
        if (cmd == "install" || cmd == "uninstall" || cmd == "list" || cmd == "show" || cmd == "freeze" || cmd == "newlib") return packageCommand(a);
        if (cmd == "test") return runTests();
        if (cmd == "clean") {
            if (!fs::exists("project.li")) throw std::runtime_error("error: run lites clean inside a project (no project.li here)");
            fs::remove_all("build"); puts("Removed build/"); return 0;
        }
        if (cmd == "format" || cmd == "debug") { fprintf(stderr, "lites %s is not implemented yet\n", cmd.c_str()); return 2; }
        if (cmd != "build" && cmd != "run" && cmd != "check" && cmd != "interpret") { fprintf(stderr, "unknown command: %s\n", cmd.c_str()); help(); return 2; }
        Options o;
        for (size_t i = 1; i < a.size(); i++) {
            if (a[i] == "-o" && i + 1 < a.size()) o.output = a[++i];
            else if (a[i] == "--target" && i + 1 < a.size()) {
                string t = a[++i];
                if (t != "windows" && t != "linux") throw std::runtime_error("error: targets are windows and linux");
                o.windows = t == "windows";
            } else if (a[i] == "--window") o.gui = 1;
            else if (a[i] == "--console") o.gui = 0;
            else if (a[i][0] != '-' && o.source.empty()) o.source = a[i];
            else throw std::runtime_error("error: unknown option " + a[i]);
        }
        if (o.source.empty()) o.source = defaultSource();
        if (cmd == "check") { compileFile(fs::absolute(o.source).string(), o.windows, false, nullptr, false, false); puts("No errors."); return 0; }
        if ((cmd == "run" || cmd == "interpret") && o.windows != HOST_WINDOWS) throw std::runtime_error("error: lites run cannot run a program built for another system");
        if ((cmd == "run" || cmd == "interpret") && o.gui < 0) o.gui = 0;
        if (cmd == "run" || cmd == "interpret") {
            // Interpreter mode: compile and run immediately (temporary program), no build folder output.
            return runInterpreted(o);
        }
        fs::path out = build(o);
        printf("Built %s\n", out.string().c_str());
        return 0;
    } catch (const std::exception& e) {
        fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
