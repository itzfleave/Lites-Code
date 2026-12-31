// pip-style library manager. Libraries live in one per-user folder:
//   Windows: %LOCALAPPDATA%\Lites\libs\NAME      Linux: ~/.lites/libs/NAME
// A library is a folder holding lib.li (or NAME.li), optional DLL/.so files and lites.pkg.
// Nothing from a downloaded library is executed while installing it.
#include <fstream>
#include <sstream>
#include <map>
#include <set>

static const char* DEFAULT_INDEX = "https://raw.githubusercontent.com/itzfleave/Lites-Code/HEAD/packages.txt";

static bool validName(const string& n) {
    if (n.empty() || n.size() > 64 || isdigit((unsigned char)n[0])) return false;
    for (unsigned char c : n) if (!(islower(c) || isdigit(c) || c == '_')) return false;
    return true;
}
static std::map<string, string> readPkg(const fs::path& dir) {
    std::map<string, string> m; std::ifstream f(dir / "lites.pkg"); string line;
    auto trim = [](string s) { size_t a = s.find_first_not_of(" \t\r\xEF\xBB\xBF"), b = s.find_last_not_of(" \t\r"); return a == string::npos ? string() : s.substr(a, b - a + 1); };
    while (std::getline(f, line)) { size_t eq = line.find('='); if (eq != string::npos) m[trim(line.substr(0, eq))] = trim(line.substr(eq + 1)); }
    return m;
}
// Only characters that are safe inside a quoted command-line argument.
static void checkUrl(const string& u) {
    for (unsigned char c : u) if (!(isalnum(c) || strchr("-._~:/?=&+@", c))) throw std::runtime_error("error: that address has characters that are not allowed");
}
static void download(const string& url, const fs::path& to) {       // curl ships with Windows 10+
    checkUrl(url);
    string cmd = "curl --proto =https --proto-redir =https -fsSL -o \"" + to.string() + "\" \"" + url + "\"";
    if (system(cmd.c_str()) != 0) throw std::runtime_error("error: could not download " + url);
}
struct TempDir {
    fs::path path;
    TempDir() {
        auto base = fs::temp_directory_path();
        auto seed = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int i = 0;; i++) { path = base / ("lites_" + std::to_string(seed + i)); if (fs::create_directory(path)) break; }
    }
    ~TempDir() { std::error_code ec; fs::remove_all(path, ec); }
};
// Copy ordinary files only: links inside an archive are ignored.
static void copyFiles(const fs::path& from, const fs::path& to) {
    fs::create_directories(to);
    for (auto& e : fs::directory_iterator(from)) {
        if (e.is_symlink() || e.path().filename() == ".git") continue;
        if (e.is_directory()) copyFiles(e.path(), to / e.path().filename());
        else if (e.is_regular_file()) { fs::remove(to / e.path().filename()); fs::copy_file(e.path(), to / e.path().filename()); }
    }
}
static string lookupIndex(const string& name, const fs::path& tmp) {
    const char* env = getenv("LITES_INDEX");
    string index = env ? env : DEFAULT_INDEX;
    fs::path file = index;
    if (index.rfind("https://", 0) == 0) { file = tmp / "index.txt"; download(index, file); }
    std::ifstream f(file);
    if (!f) throw std::runtime_error("error: cannot read the package index " + index);
    string line;
    while (std::getline(f, line)) { std::istringstream in(line); string n, src; if (in >> n >> src && n == name) return src; }
    throw std::runtime_error("error: no library called '" + name + "' in the index. Install it from a folder or from GitHub (owner/repo).");
}

// spec: a folder, a .li file, owner/repo[@ref], an https .tar.gz/.zip address, or an index name
static void installPackage(string spec, std::set<string>& seen) {
    if (!seen.insert(spec).second) return;
    TempDir tmp;
    if (!fs::exists(spec) && validName(spec)) spec = lookupIndex(spec, tmp.path);
    fs::path source, subfolder; string name;
    if (fs::is_directory(spec)) {
        source = fs::canonical(spec); name = source.filename().string();
    } else if (fs::is_regular_file(spec) && fs::path(spec).extension() == ".li") {
        source = tmp.path / "one"; fs::create_directory(source);
        name = fs::path(spec).stem().string(); fs::copy_file(spec, source / "lib.li");
    } else {
        string url = spec;
        if (url.rfind("https://", 0) != 0) {
            // owner/repo or owner/repo/folder/inside, each with an optional @ref
            size_t at = url.find('@');
            string ref = at == string::npos ? "HEAD" : url.substr(at + 1);
            std::vector<string> parts; std::stringstream path(url.substr(0, at)); string part;
            while (std::getline(path, part, '/')) {
                if (part.empty() || part == "." || part == ".." || part.find('\\') != string::npos || part.find(':') != string::npos)
                    throw std::runtime_error("error: cannot find " + spec);
                parts.push_back(part);
            }
            if (parts.size() < 2 || url[0] == '.') throw std::runtime_error("error: cannot find " + spec);
            name = parts.back();
            for (size_t i = 2; i < parts.size(); i++) subfolder /= parts[i];
            string repo = parts[0] + "/" + parts[1];
            url = "https://codeload.github.com/" + repo + "/tar.gz/" + ref;
        }
        fs::path archive = tmp.path / "package.archive", out = tmp.path / "out";
        fs::create_directory(out);
        download(url, archive);
        string cmd = "tar -xf \"" + archive.string() + "\" -C \"" + out.string() + "\"";
        if (system(cmd.c_str()) != 0) throw std::runtime_error("error: could not unpack " + url);
        source = out;                                        // GitHub wraps everything in one folder
        int count = 0; fs::path only;
        for (auto& e : fs::directory_iterator(out)) { count++; only = e.path(); }
        if (count == 1 && fs::is_directory(only)) source = only;
        if (!subfolder.empty()) {
            source /= subfolder;
            if (!fs::is_directory(source)) throw std::runtime_error("error: that repository has no folder " + subfolder.generic_string());
        }
    }
    auto pkg = readPkg(source);
    if (pkg.count("name")) name = pkg["name"];
    for (char& c : name) c = c == '-' ? '_' : (char)tolower((unsigned char)c);
    if (!validName(name)) throw std::runtime_error("error: '" + name + "' is not a valid library name (a-z, 0-9, _)");
    if (!fs::is_regular_file(source / "lib.li") && !fs::is_regular_file(source / (name + ".li")))
        throw std::runtime_error("error: this is not a Lites library: it has no lib.li or " + name + ".li");

    // dependencies first: requires = a, owner/repo
    std::stringstream deps(pkg["requires"]); string dep;
    while (std::getline(deps, dep, ',')) {
        size_t a = dep.find_first_not_of(' '), b = dep.find_last_not_of(' ');
        if (a == string::npos) continue;
        dep = dep.substr(a, b - a + 1);
        if (dep.find('/') == string::npos && !validName(dep)) throw std::runtime_error("error: bad dependency: " + dep);
        if (dep.find('/') != string::npos && fs::exists(dep)) throw std::runtime_error("error: a dependency cannot be a local path: " + dep);
        if (!fs::is_directory(userLibs() / dep)) installPackage(dep, seen);
    }
    fs::path dest = userLibs() / name;
    if (fs::exists(dest) && fs::equivalent(source, dest)) { printf("%s is already installed\n", name.c_str()); return; }
    fs::create_directories(userLibs());
    fs::path staging = userLibs() / ("." + name + ".new");
    fs::remove_all(staging);
    copyFiles(source, staging);
    fs::remove_all(dest);
    fs::rename(staging, dest);
    printf("Installed %s %s   (use %s;)\n", name.c_str(), pkg["version"].c_str(), name.c_str());
}

static int packageCommand(const std::vector<string>& a) {
    const string& cmd = a[0];
    if (cmd == "install") {
        std::set<string> seen;
        for (size_t i = 1; i < a.size(); i++) {
            if (a[i] == "-r") {
                if (++i >= a.size()) throw std::runtime_error("usage: lites install -r requirements.txt");
                std::ifstream f(a[i]); if (!f) throw std::runtime_error("error: cannot open " + a[i]);
                string line;
                while (std::getline(f, line)) {
                    size_t s = line.find_first_not_of(" \t\r\xEF\xBB\xBF"), e = line.find_last_not_of(" \t\r");
                    if (s != string::npos && line[s] != '#') installPackage(line.substr(s, e - s + 1), seen);
                }
            } else installPackage(a[i], seen);
        }
        return 0;
    }
    if (cmd == "uninstall" || cmd == "show") {
        for (size_t i = 1; i < a.size(); i++) {
            fs::path d = userLibs() / a[i];
            if (!validName(a[i]) || !fs::is_directory(d)) throw std::runtime_error("error: " + a[i] + " is not installed");
            if (cmd == "uninstall") { fs::remove_all(d); printf("Removed %s\n", a[i].c_str()); }
            else { auto p = readPkg(d); printf("name: %s\nversion: %s\ndescription: %s\nrequires: %s\nlocation: %s\n", a[i].c_str(), p["version"].c_str(), p["description"].c_str(), p["requires"].c_str(), d.string().c_str()); }
        }
        return 0;
    }
    if (cmd == "newlib") {
        if (a.size() != 2 || !validName(a[1])) throw std::runtime_error("usage: lites newlib name   (a-z, 0-9, _)");
        if (fs::exists(a[1])) throw std::runtime_error("error: " + a[1] + " already exists");
        fs::create_directory(a[1]);
        writeFile(fs::path(a[1]) / "lites.pkg", "name = " + a[1] + "\nversion = 0.1.0\ndescription = \nrequires = \n");
        writeFile(fs::path(a[1]) / "lib.li", "fn." + a[1] + "_hello () {\n    show.txt (\"Hello from " + a[1] + "\");\n}\n");
        printf("Created %s. Next:  lites install ./%s\n", a[1].c_str(), a[1].c_str());
        return 0;
    }
    std::set<string> names;                                  // list, freeze
    if (fs::is_directory(userLibs()))
        for (auto& e : fs::directory_iterator(userLibs())) if (e.is_directory() && validName(e.path().filename().string())) names.insert(e.path().filename().string());
    for (auto& n : names) {
        if (cmd == "freeze") printf("%s\n", n.c_str());
        else printf("%-20s %s\n", n.c_str(), readPkg(userLibs() / n)["version"].c_str());
    }
    return 0;
}
