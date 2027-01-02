// Lites Studio back end: a very small local web server plus process control.
#include "studio_server.h"
#include "compiler.h"
#include "userlibs.h"
#include "builtins.h"
#include "studio_files.h"
#include <algorithm>
#include <cstdlib>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <random>
#include <stdexcept>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
typedef SOCKET Sock;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <signal.h>
#include <pthread.h>
#include <unistd.h>
typedef int Sock;
#define closesocket close
#define INVALID_SOCKET (-1)
#endif
namespace fs = std::filesystem;
using std::string;

namespace {
// MinGW's default thread model has no std::thread everywhere, so start threads directly.
struct Job { std::function<void()> f; };
#ifdef _WIN32
DWORD WINAPI jobMain(LPVOID p) { Job* j = (Job*)p; j->f(); delete j; return 0; }
void spawn(std::function<void()> f) { CloseHandle(CreateThread(0, 4u << 20, jobMain, new Job{std::move(f)}, 0, 0)); }
struct Lock { CRITICAL_SECTION c; Lock() { InitializeCriticalSection(&c); } void lock() { EnterCriticalSection(&c); } void unlock() { LeaveCriticalSection(&c); } };
void sleepMs(int ms) { Sleep(ms); }
#else
void* jobMain(void* p) { Job* j = (Job*)p; j->f(); delete j; return 0; }
void spawn(std::function<void()> f) { pthread_t t; if (!pthread_create(&t, 0, jobMain, new Job{std::move(f)})) pthread_detach(t); }
using Lock = std::mutex;
void sleepMs(int ms) { usleep(ms * 1000); }
#endif
struct Guard { Lock& l; Guard(Lock& l) : l(l) { l.lock(); } ~Guard() { l.unlock(); } };

Lock compileLock, procLock;
StudioHost host;
string token;
std::atomic<long long> lastSeen{0};
std::atomic<int> goodbye{0};
long long now() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

fs::path U(const string& s) { return fs::u8path(s); }
string P(const fs::path& p) { return p.u8string(); }

string quote(const string& s) {
    string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c < 32) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += (char)c;
    }
    return o + "\"";
}
FILE* openFile(const fs::path& p, const char* mode) {
#ifdef _WIN32
    return _wfopen(p.wstring().c_str(), std::wstring(mode, mode + strlen(mode)).c_str());
#else
    return fopen(p.c_str(), mode);
#endif
}
string readFile(const fs::path& p) {
    FILE* f = openFile(p, "rb");
    if (!f) throw std::runtime_error("cannot open " + P(p));
    string s; char b[8192]; size_t n;
    while ((n = fread(b, 1, sizeof b, f))) { s.append(b, n); if (s.size() > 4u << 20) { fclose(f); throw std::runtime_error("file is too large to edit"); } }
    fclose(f);
    return s;
}
void writeText(const fs::path& p, const string& s) {
    FILE* f = openFile(p, "wb");
    if (!f) throw std::runtime_error("cannot write " + P(p));
    bool ok = fwrite(s.data(), 1, s.size(), f) == s.size();
    if (fclose(f) != 0 || !ok) throw std::runtime_error("writing " + P(p) + " failed");
}

// ---------- the running program ----------
struct Process {
    bool running = false;
    int exitCode = 0;
    string out, err;                      // not yet collected by the page
#ifdef _WIN32
    HANDLE proc = 0, in = 0;
#else
    pid_t pid = 0; int in = -1;
#endif
    int id = 0, readers = 0;
} proc;

void killProgram() {
    Guard g(procLock);
    if (!proc.running) return;
#ifdef _WIN32
    TerminateProcess(proc.proc, 1);
#else
    kill(proc.pid, SIGKILL);
#endif
}
void append(string& to, const char* data, size_t n) {
    to.append(data, n);
    if (to.size() > 400000) to.erase(0, to.size() - 300000);      // a runaway loop must not fill memory
}

void startProgram(const string& exe, const string& cwd, const string& breaks, bool stopAtStart) {
    killProgram();
    for (int i = 0; i < 100; i++) { { Guard g(procLock); if (!proc.running) break; } sleepMs(20); }
    Guard g(procLock);
    if (proc.running) throw std::runtime_error("the previous program is still stopping");
    proc.out.clear(); proc.err.clear(); proc.exitCode = 0; proc.id++;
#ifdef _WIN32
    SECURITY_ATTRIBUTES sa = {sizeof sa, 0, TRUE};
    HANDLE inR, inW, outR, outW, errR, errW;
    if (!CreatePipe(&inR, &inW, &sa, 0) || !CreatePipe(&outR, &outW, &sa, 0) || !CreatePipe(&errR, &errW, &sa, 0)) throw std::runtime_error("cannot create pipes");
    SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(errR, HANDLE_FLAG_INHERIT, 0);
    SetEnvironmentVariableW(L"LITES_BREAK", U(breaks).wstring().c_str());
    SetEnvironmentVariableW(L"LITES_STOP_AT_START", stopAtStart ? L"1" : L"0");
    STARTUPINFOW si = {}; si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = inR; si.hStdOutput = outW; si.hStdError = errW;
    PROCESS_INFORMATION pi;
    std::wstring cmd = L"\"" + U(exe).wstring() + L"\"";
    BOOL ok = CreateProcessW(0, cmd.data(), 0, 0, TRUE, CREATE_NO_WINDOW, 0, U(cwd).wstring().c_str(), &si, &pi);
    CloseHandle(inR); CloseHandle(outW); CloseHandle(errW);
    if (!ok) { CloseHandle(inW); CloseHandle(outR); CloseHandle(errR); throw std::runtime_error("cannot start the program"); }
    CloseHandle(pi.hThread);
    proc.proc = pi.hProcess; proc.in = inW;
    auto reader = [](HANDLE h, string* to) {
        char b[4096]; DWORD n;
        while (ReadFile(h, b, sizeof b, &n, 0) && n) { Guard g(procLock); append(*to, b, n); }
        CloseHandle(h); Guard g(procLock); proc.readers--;
    };
#else
    int in[2], out[2], er[2];
    if (pipe(in) || pipe(out) || pipe(er)) throw std::runtime_error("cannot create pipes");
    setenv("LITES_BREAK", breaks.c_str(), 1); setenv("LITES_STOP_AT_START", stopAtStart ? "1" : "0", 1);
    pid_t pid = fork();
    if (pid < 0) throw std::runtime_error("cannot start the program");
    if (pid == 0) {
        dup2(in[0], 0); dup2(out[1], 1); dup2(er[1], 2);
        close(in[1]); close(out[0]); close(er[0]);
        if (chdir(cwd.c_str()) == 0) execl(exe.c_str(), exe.c_str(), (char*)0);
        _exit(127);
    }
    close(in[0]); close(out[1]); close(er[1]);
    proc.pid = pid; proc.in = in[1];
    auto reader = [](int fd, string* to) {
        char b[4096]; ssize_t n;
        while ((n = read(fd, b, sizeof b)) > 0) { Guard g(procLock); append(*to, b, n); }
        close(fd); Guard g(procLock); proc.readers--;
    };
#endif
    proc.running = true; proc.readers = 2;
#ifdef _WIN32
    spawn([=] { reader(outR, &proc.out); });
    spawn([=] { reader(errR, &proc.err); });
#else
    spawn([=] { reader(out[0], &proc.out); });
    spawn([=] { reader(er[0], &proc.err); });
#endif
    spawn([] {                           // wait for the end
        int code = 1;
#ifdef _WIN32
        HANDLE h; { Guard g(procLock); h = proc.proc; }
        WaitForSingleObject(h, INFINITE); DWORD c = 1; GetExitCodeProcess(h, &c); code = (int)c;
#else
        pid_t p; { Guard g(procLock); p = proc.pid; }
        int st = 0; waitpid(p, &st, 0); code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#endif
        for (int i = 0; i < 100; i++) { { Guard g(procLock); if (!proc.readers) break; } sleepMs(10); }
        Guard g(procLock);
        proc.exitCode = code; proc.running = false;
#ifdef _WIN32
        CloseHandle(proc.proc); CloseHandle(proc.in);
#else
        close(proc.in);
#endif
    });
}

void sendInput(const string& text) {
    Guard g(procLock);
    if (!proc.running) return;
#ifdef _WIN32
    DWORD n; WriteFile(proc.in, text.data(), (DWORD)text.size(), &n, 0);
#else
    if (write(proc.in, text.data(), text.size()) < 0) return;
#endif
}

// ---------- API ----------
using Params = std::map<string, string>;
string listFolder(const string& dir) {
    fs::path d = fs::absolute(U(dir));
    std::error_code ec;
    string out = "{\"dir\":" + quote(P(d)) + ",\"parent\":" + quote(P(d.parent_path())) + ",\"entries\":[";
    std::vector<std::pair<bool, string>> items;
    for (fs::directory_iterator it(d, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && items.size() < 1000; it.increment(ec)) {
        string name = P(it->path().filename());
        if (name.empty() || name[0] == '.') continue;
        std::error_code e2;
        items.push_back({!it->is_directory(e2), name});
    }
    std::sort(items.begin(), items.end());
    for (size_t i = 0; i < items.size(); i++)
        out += string(i ? "," : "") + "{\"name\":" + quote(items[i].second) + ",\"path\":" + quote(P(d / U(items[i].second))) + ",\"dir\":" + (items[i].first ? "false" : "true") + "}";
    return out + "]}";
}

// Installed libraries and libraries next to the file, with their source for completion.
string libraries(const string& file) {
    std::vector<fs::path> roots;
    if (!file.empty()) roots.push_back(U(file).parent_path() / "libs");
    roots.push_back(userLibs());
    roots.push_back(U(host.self).parent_path() / "libs");
    std::map<string, string> found;
    for (auto& root : roots) {
        std::error_code ec;
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            string name = P(it->path().filename());
            for (const fs::path& c : {it->path() / "lib.li", it->path() / (name + ".li"), it->path() / "init.li"}) {
                std::error_code e2;
                if (!found.count(name) && fs::is_regular_file(c, e2)) { try { found[name] = readFile(c); } catch (const std::exception&) {} }
            }
        }
    }
    string out = "[";
    for (auto& [n, src] : found) out += string(out.size() > 1 ? "," : "") + "{\"name\":" + quote(n) + ",\"source\":" + quote(src) + "}";
    return out + "]";
}

string builtinList() {
    struct B { const char* name; const char* args; char ret; };
    static const B all[] = {
#define X(n, f, a, r) {n, a, r},
        BUILTINS(X)
#undef X
    };
    string out = "[";
    for (auto& b : all) if (b.name[0])
        out += string(out.size() > 1 ? "," : "") + "[" + quote(b.name) + "," + quote(b.args) + "," + quote(string(1, b.ret)) + "]";
    return out + "]";
}

string check(const string& path, const string& text) {
    Guard g(compileLock);
    fs::path p = fs::absolute(U(path));
    std::error_code ec;
    std::map<string, string> overlay{{fs::weakly_canonical(p, ec).string(), text}};
    try { compileFile(p.string(), true, false, &overlay, false, false); }
    catch (const std::exception& e) { return "{\"error\":" + quote(e.what()) + "}"; }
    return "{\"error\":null}";
}

string api(const string& name, Params& q, const string& body) {
    if (name == "hello") return "{\"ok\":true}";
    if (name == "builtins") return builtinList();
    if (name == "list") return listFolder(q["dir"]);
    if (name == "read") return "{\"text\":" + quote(readFile(U(q["path"]))) + "}";
    if (name == "save") { writeText(U(q["path"]), body); return "{}"; }
    if (name == "mkdir") { fs::create_directories(U(q["path"])); return "{}"; }
    if (name == "create") {
        if (fs::exists(U(q["path"]))) throw std::runtime_error("that file already exists");
        writeText(U(q["path"]), body); return "{}";
    }
    if (name == "newproject") {
        fs::path parent = U(q["dir"]);
        if (q["name"].empty() || q["name"].find_first_of("/\\:*?\"<>|") != string::npos) throw std::runtime_error("use a simple project name");
        fs::path full = parent / U(q["name"]);
        host.newProject(P(full));
        return "{\"path\":" + quote(P(full)) + "}";
    }
    if (name == "check") return check(q["path"], body);
    if (name == "libs") return libraries(q["path"]);
    if (name == "run" || name == "build") {
        fs::path src = fs::absolute(U(q["path"]));
        bool debug = q["debug"] == "1";
        fs::path out = src.parent_path() / "build" / (P(src.stem()) + (name == "run" ? (debug ? "-debug" : "-run") : ""));
#ifdef _WIN32
        out += ".exe";
#endif
        string exe;
        try { Guard g(compileLock); exe = host.build(P(src), P(out), debug); }
        catch (const std::exception& e) { return "{\"error\":" + quote(e.what()) + "}"; }
        if (name == "run") startProgram(exe, P(src.parent_path()), q["breaks"], q["stop"] == "1");
        return "{\"error\":null,\"exe\":" + quote(exe) + "}";
    }
    if (name == "poll") {
        Guard g(procLock);
        string r = "{\"id\":" + std::to_string(proc.id) + ",\"running\":" + (proc.running ? "true" : "false") + ",\"code\":" + std::to_string(proc.exitCode) +
                   ",\"out\":" + quote(proc.out) + ",\"err\":" + quote(proc.err) + "}";
        proc.out.clear(); proc.err.clear();
        return r;
    }
    if (name == "input") { sendInput(body); return "{}"; }
    if (name == "stop") { killProgram(); return "{}"; }
    if (name == "library") {            // install / uninstall, through the lites command itself
        string what = q["name"], op = q["op"] == "uninstall" ? "uninstall" : "install";
        if (what.empty() || what[0] == '-') throw std::runtime_error("type a library name, folder or owner/repo");
        for (unsigned char c : what) if (c < 32 || strchr("\"&|<>^%$`;", c)) throw std::runtime_error("that name has characters that are not allowed");
        string cmd = "\"" + host.self + "\" " + op + " \"" + what + "\" 2>&1";
#ifdef _WIN32
        FILE* f = _wpopen((L"\"" + U(cmd).wstring() + L"\"").c_str(), L"r");
#else
        FILE* f = popen(cmd.c_str(), "r");
#endif
        if (!f) throw std::runtime_error("cannot run lites");
        string out; char b[512]; while (fgets(b, sizeof b, f)) out += b;
#ifdef _WIN32
        _pclose(f);
#else
        pclose(f);
#endif
        return "{\"output\":" + quote(out) + "}";
    }
    throw std::runtime_error("unknown request");
}

// ---------- HTTP ----------
string urlDecode(const string& s) {
    string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size()) { o += (char)strtol(s.substr(i + 1, 2).c_str(), 0, 16); i += 2; }
        else o += s[i] == '+' ? ' ' : s[i];
    }
    return o;
}
void sendAll(Sock s, const string& d) {
    size_t at = 0;
    while (at < d.size()) {
        int n = send(s, d.data() + at, (int)std::min<size_t>(d.size() - at, 65536), 0);
        if (n <= 0) return;
        at += n;
    }
}
void respond(Sock s, const char* status, const char* type, const string& body, bool gz = false) {
    string h = string("HTTP/1.1 ") + status + "\r\nContent-Type: " + type + "\r\nContent-Length: " + std::to_string(body.size()) +
               "\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n" + (gz ? "Content-Encoding: gzip\r\n" : "") + "\r\n";
    sendAll(s, h + body);
}

void serve(Sock s, int port) {
    string req; char b[8192]; size_t head = string::npos, length = 0;
    for (;;) {
        int n = recv(s, b, sizeof b, 0);
        if (n <= 0) break;
        req.append(b, n);
        if (req.size() > 6u << 20) break;
        if (head == string::npos && (head = req.find("\r\n\r\n")) != string::npos) {
            string lower = req.substr(0, head);
            for (char& c : lower) c = (char)tolower((unsigned char)c);
            size_t at = lower.find("\ncontent-length:");
            if (at != string::npos) length = strtoul(lower.c_str() + at + 16, 0, 10);
        }
        if (head != string::npos && req.size() >= head + 4 + length) break;
    }
    if (head == string::npos || req.size() < head + 4 + length) { closesocket(s); return; }
    string method = req.substr(0, req.find(' '));
    size_t a = req.find(' ') + 1, z = req.find(' ', a);
    string target = req.substr(a, z - a), headers = req.substr(0, head), body = req.substr(head + 4, length);
    for (char& c : headers) c = (char)tolower((unsigned char)c);
    string path = target.substr(0, target.find('?'));
    Params q;
    if (target.find('?') != string::npos) {
        string qs = target.substr(target.find('?') + 1);
        size_t at = 0;
        while (at < qs.size()) {
            size_t end = qs.find('&', at); if (end == string::npos) end = qs.size();
            string kv = qs.substr(at, end - at); at = end + 1;
            size_t eq = kv.find('=');
            if (eq != string::npos) q[kv.substr(0, eq)] = urlDecode(kv.substr(eq + 1));
        }
    }
    // Only this computer, asked for by this address (stops DNS tricks from web pages).
    const string want = "\nhost: 127.0.0.1:" + std::to_string(port);
    if (headers.find(want) == string::npos) respond(s, "403 Forbidden", "text/plain", "forbidden");
    else if (path.rfind("/api/", 0) == 0) {
        // The secret token is required, so other pages and programs cannot drive the IDE.
        if (method != "POST" || q["token"] != token) respond(s, "403 Forbidden", "text/plain", "forbidden");
        else {
            lastSeen = now();
            string name = path.substr(5);
            if (name == "bye") goodbye = 1; else goodbye = 0;
            try { respond(s, "200 OK", "application/json", name == "bye" ? "{}" : api(name, q, body)); }
            catch (const std::exception& e) { respond(s, "200 OK", "application/json", "{\"fail\":" + quote(e.what()) + "}"); }
        }
    } else {
        if (path == "/") path = "/index.html";
        bool sent = false;
        for (auto& f : STUDIO_FILES) if (path == f.name) {
            respond(s, "200 OK", f.type, string((const char*)f.data, f.size), f.gzip); sent = true; break;
        }
        if (!sent) respond(s, "404 Not Found", "text/plain", "not found");
    }
    closesocket(s);
}

void openWindow(const string& url) {
    if (getenv("LITES_STUDIO_NOWINDOW")) return;
#ifdef _WIN32
    // Edge ships with Windows; --app gives a window without tabs or an address bar.
    std::wstring args = L"--app=" + U(url).wstring() + L" --window-size=1400,900";
    for (const wchar_t* exe : {L"msedge.exe", L"chrome.exe"})
        if ((INT_PTR)ShellExecuteW(0, L"open", exe, args.c_str(), 0, SW_SHOWNORMAL) > 32) return;
    ShellExecuteW(0, L"open", U(url).wstring().c_str(), 0, 0, SW_SHOWNORMAL);
#else
    string cmd = "xdg-open \"" + url + "\" >/dev/null 2>&1 &";
    if (system(cmd.c_str()) != 0) return;
#endif
}
}  // namespace

int runStudio(const StudioHost& h, const string& openPath) {
    host = h;
#ifdef _WIN32
    WSADATA w; if (WSAStartup(MAKEWORD(2, 2), &w)) throw std::runtime_error("error: networking is not available");
#else
    signal(SIGPIPE, SIG_IGN);
#endif
    std::random_device rd;
    const char* hex = "0123456789abcdef";
    for (int i = 0; i < 32; i++) token += hex[rd() & 15];
    Sock server = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr = {}; addr.sin_family = AF_INET; addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (server == INVALID_SOCKET || bind(server, (sockaddr*)&addr, sizeof addr) || listen(server, 64)) throw std::runtime_error("error: cannot start Lites Studio");
    socklen_t len = sizeof addr; getsockname(server, (sockaddr*)&addr, &len);
    const int port = ntohs(addr.sin_port);
    string file, folder;
    if (!openPath.empty()) {
        fs::path p = fs::absolute(U(openPath));
        if (fs::is_directory(p)) folder = P(p); else { file = P(p); folder = P(p.parent_path()); }
    } else {
#ifdef _WIN32
        const wchar_t* home = _wgetenv(L"USERPROFILE");
        fs::path base = home ? fs::path(home) : fs::current_path();
        fs::path d = (fs::is_directory(base / "Documents") ? base / "Documents" : base) / "LitesProjects";
#else
        fs::path d = fs::current_path();
#endif
        std::error_code ec; fs::create_directories(d, ec);
        folder = P(d);
    }
    auto enc = [](const string& s) { string o; for (unsigned char c : s) { if (isalnum(c) || strchr("-_.", c)) o += (char)c; else { char b[4]; snprintf(b, 4, "%%%02X", c); o += b; } } return o; };
    string url = "http://127.0.0.1:" + std::to_string(port) + "/#token=" + token + "&folder=" + enc(folder) + "&file=" + enc(file);
    printf("Lites Studio is running. If no window opened, visit:\n%s\n", url.c_str()); fflush(stdout);
    lastSeen = now() + 60;
    spawn([server] {                     // stop when the window has been closed
        int gone = 0;
        for (;;) {
            sleepMs(1000);
            gone = goodbye ? gone + 1 : 0;
            if (gone >= 5 || now() - lastSeen > 150) { killProgram(); sleepMs(100); exit(0); }
        }
    });
    openWindow(url);
    for (;;) {
        Sock c = accept(server, 0, 0);
        if (c == INVALID_SOCKET) continue;
        spawn([c, port] { serve(c, port); });
    }
}
