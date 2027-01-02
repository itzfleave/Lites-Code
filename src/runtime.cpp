// Lites runtime. Compiled once per platform; the compiler appends a program's
// machine code to this executable, and main() below loads and runs it.
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <cstdarg>
#include <cmath>
#include <string>
#include <vector>
#include <set>
#include <unordered_set>
#include <unordered_map>
#include <algorithm>
#include <chrono>
#include <thread>
#include <filesystem>
#include <random>
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#include <io.h>
#include <fcntl.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#include <dlfcn.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image.h"
#include "stb_image_write.h"
#include "font.h"
#include "bigfont.h"
#include "builtins.h"
#include "vm_bytecode.h"

typedef uint64_t u64;
static u64* G;                              // program globals; G[0] is the current line
static std::vector<std::string> files;
static bool guiApp = false;

[[noreturn]] static void fail(const char* fmt, ...) {
    char msg[600], out[900];
    va_list a; va_start(a, fmt); vsnprintf(msg, sizeof msg, fmt, a); va_end(a);
    unsigned line = G ? (unsigned)(G[0] & 0xffffff) : 0, file = G ? (unsigned)(G[0] >> 24) : 0;
    snprintf(out, sizeof out, "%s:%u: runtime error: %s", file < files.size() ? files[file].c_str() : "?", line, msg);
    fflush(stdout); fprintf(stderr, "%s\n", out);
#ifdef _WIN32
    if (guiApp && !getenv("LITES_FRAMES")) MessageBoxA(0, out, "Lites error", MB_ICONERROR);
#endif
    exit(1);
}

// ---------- values ----------
static double N(u64 v) { double d; memcpy(&d, &v, 8); return d; }
static u64 V(double d) { u64 v; memcpy(&v, &d, 8); return v; }
static u64 B(bool b) { return V(b ? 1.0 : 0.0); }
static std::unordered_set<std::string> pool;    // equal texts are stored once
static u64 T(const std::string& s) { return (u64)(uintptr_t)&*pool.insert(s).first; }
static const std::string& S(u64 v) { static const std::string empty; return v ? *(const std::string*)(uintptr_t)v : empty; }
static int I(u64 v) {                           // number -> int, rejecting nonsense
    double d = N(v);
    if (!(d > -1e9 && d < 1e9)) fail("number %g is too large to use here", d);
    return (int)std::floor(d);
}

// ---------- images ----------
struct Img { int w = 0, h = 0; std::vector<uint32_t> p; bool live = false; };
static std::vector<Img*> imgs(1, nullptr);
static Img& im(u64 id) {
    if (id == 0 || id >= imgs.size() || !imgs[id]->live) fail("this image was never created, or was already freed");
    return *imgs[id];
}
static u64 newImg(int w, int h) {
    if (w < 1 || h < 1 || w > 16384 || h > 16384) fail("image size %dx%d is not allowed (1 to 16384)", w, h);
    size_t id;
    id = imgs.size(); imgs.push_back(new Img);   // handles are never reused, so a freed one stays invalid
    Img& m = *imgs[id]; m.w = w; m.h = h; m.live = true; m.p.assign((size_t)w * h, 0);
    return id;
}
static uint32_t& at(Img& m, int x, int y) {
    if (x < 0 || y < 0 || x >= m.w || y >= m.h) fail("pixel (%d, %d) is outside the %dx%d image", x, y, m.w, m.h);
    return m.p[(size_t)y * m.w + x];
}
static uint32_t pack(int r, int g, int b, int a = 255) {
    auto c = [](int v) { return (uint32_t)std::clamp(v, 0, 255); };
    return c(r) | c(g) << 8 | c(b) << 16 | c(a) << 24;
}
#define CH(p, i) ((int)(((uint32_t)(p) >> ((i) * 8)) & 255))
static int channel(const std::string& s) {
    if (s == "red") return 0; if (s == "green") return 1; if (s == "blue") return 2; if (s == "alpha") return 3;
    fail("unknown channel \"%s\" (use red, green, blue or alpha)", s.c_str());
}
// Drawing clips silently; direct pixel access does not.
static inline uint32_t div255(uint32_t x) {
    uint32_t t = x + 128;
    return (t + (t >> 8)) >> 8;
}
static inline void blendPixel(uint32_t& d, uint32_t c) {
    uint32_t a = CH(c, 3);
    if (a == 255) { d = c; return; }
    if (a == 0) return;
    uint32_t inv = 255 - a;
    uint32_t r = div255(CH(c, 0) * a + CH(d, 0) * inv);
    uint32_t g = div255(CH(c, 1) * a + CH(d, 1) * inv);
    uint32_t b = div255(CH(c, 2) * a + CH(d, 2) * inv);
    uint32_t da = a + div255(CH(d, 3) * inv);
    d = pack((int)r, (int)g, (int)b, (int)da);
}
static inline void blendPremul(uint32_t& d, uint32_t ra, uint32_t ga, uint32_t ba, uint32_t a, uint32_t inv) {
    uint32_t r = div255(ra + CH(d, 0) * inv);
    uint32_t g = div255(ga + CH(d, 1) * inv);
    uint32_t b = div255(ba + CH(d, 2) * inv);
    uint32_t da = a + div255(CH(d, 3) * inv);
    d = (r) | (g << 8) | (b << 16) | (da << 24);
}
static inline void blend(Img& m, int x, int y, uint32_t c) {
    if ((unsigned)x >= (unsigned)m.w || (unsigned)y >= (unsigned)m.h) return;
    blendPixel(m.p[(size_t)y * m.w + x], c);
}
template <class F> static u64 map(u64 id, F f) {
    Img& s = im(id); u64 out = newImg(s.w, s.h); Img& d = *imgs[out];
    for (size_t i = 0; i < s.p.size(); i++) d.p[i] = f(s.p[i]);
    return out;
}
static int lum(uint32_t p) { return (CH(p, 0) * 299 + CH(p, 1) * 587 + CH(p, 2) * 114) / 1000; }

// ---------- dynamic lists / arrays ----------
struct LitesList { char type = 0; std::vector<u64> values; };
static std::vector<LitesList*> listHandles(1, nullptr);
static LitesList& getList(u64 id) { if (id == 0 || id >= listHandles.size() || !listHandles[id]) fail("this list was never created"); return *listHandles[id]; }
static u64 newList() { size_t id=listHandles.size();listHandles.push_back(new LitesList());return (u64)id; }
static void checkListType(LitesList& l,char t) { if(l.type&&l.type!=t)fail("a list cannot mix numbers, text and booleans");if(!l.type)l.type=t; }
static size_t listIndex(LitesList& l,u64 v) { double d=N(v);if(!std::isfinite(d)||d<0||d>=(double)l.values.size()||std::floor(d)!=d)fail("list index is outside the list");return (size_t)d; }
// ---------- window ----------
static std::string title = "Lites";
static bool winOpen = false, quitting = false, everOpened = false, usedGameLoop = false, updated = false;
static int mx, my; static bool mdown, mclicked;
static std::unordered_set<std::string> typed;   // keys pressed since the last frame
static std::unordered_set<std::string> keys;
static std::vector<uint32_t> frame; static int fw, fh;
static long frames = 0, maxFrames = -1;
static double delta = 1.0 / 60;
static std::chrono::steady_clock::time_point lastTick;
static void copyToBgra(const std::vector<uint32_t>& p, std::vector<uint32_t>& o) {
    const size_t n = p.size();
    if (o.size() != n) o.resize(n);
    const uint32_t* __restrict src = p.data();
    uint32_t* __restrict dst = o.data();
    for (size_t i = 0; i < n; i++) {
        uint32_t v = src[i];
        dst[i] = (v & 0xff00ff00u) | ((v & 255u) << 16) | ((v >> 16) & 255u);
    }
}
#ifdef _WIN32
static HWND hwnd;
static std::string keyName(WPARAM k) {
    switch (k) { case VK_LEFT: return "left"; case VK_RIGHT: return "right"; case VK_UP: return "up"; case VK_DOWN: return "down";
        case VK_SPACE: return "space"; case VK_ESCAPE: return "escape"; case VK_RETURN: return "enter"; }
    if ((k >= 'A' && k <= 'Z') || (k >= '0' && k <= '9')) return std::string(1, (char)tolower((int)k));
    return "";
}
static void paint(HDC dc) {
    if (frame.empty()) return;
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = fw; bi.bmiHeader.biHeight = -fh;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    RECT r; GetClientRect(hwnd, &r);
    if (r.right == fw && r.bottom == fh) {
        SetDIBitsToDevice(dc, 0, 0, fw, fh, 0, 0, 0, fh, frame.data(), &bi, DIB_RGB_COLORS);
    } else {
        SetStretchBltMode(dc, COLORONCOLOR);
        StretchDIBits(dc, 0, 0, r.right, r.bottom, 0, 0, fw, fh, frame.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    }
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_CLOSE) { winOpen = false; DestroyWindow(h); return 0; }
    if (m == WM_KEYDOWN) keys.insert(keyName(w));
    if (m == WM_KEYUP) keys.erase(keyName(w));
    if (m == WM_KILLFOCUS) keys.clear();
    if (m == WM_MOUSEMOVE) { RECT r; GetClientRect(h, &r); if (r.right && r.bottom && fw) { mx = (short)LOWORD(l) * fw / r.right; my = (short)HIWORD(l) * fh / r.bottom; } }
    if (m == WM_LBUTTONDOWN) { mdown = mclicked = true; RECT r; GetClientRect(h, &r); if (r.right && r.bottom && fw) { mx = (short)LOWORD(l) * fw / r.right; my = (short)HIWORD(l) * fh / r.bottom; } }
    if (m == WM_CHAR && w < 127) { if (w == 8) typed.insert("backspace"); else if (w == 13) typed.insert("enter"); else if (w == 27) typed.insert("escape"); else typed.insert(std::string(1, (char)tolower((int)w))); }
    if (m == WM_LBUTTONUP) mdown = false;
    if (m == WM_PAINT) { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); paint(dc); EndPaint(h, &ps); return 0; }
    return DefWindowProcA(h, m, w, l);
}
static void openWindow(int w, int h) {
    timeBeginPeriod(1);
    SetProcessDPIAware();
    WNDCLASSA wc = {}; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandle(0); wc.lpszClassName = "LitesWindow";
    wc.hCursor = LoadCursor(0, IDC_ARROW); RegisterClassA(&wc);
    RECT r = {0, 0, w, h}; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    hwnd = CreateWindowA("LitesWindow", title.c_str(), WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                         r.right - r.left, r.bottom - r.top, 0, 0, wc.hInstance, 0);
    if (!hwnd) fail("could not open a window");
}
static void show() { HDC dc = GetDC(hwnd); paint(dc); ReleaseDC(hwnd, dc); }
static void pump() { MSG m; while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); } }
#else
static struct X {
    void* lib; Display* d; Window w; GC gc; Atom del; int cw, ch;
    template <class F> F get(const char* n) { return (F)dlsym(lib, n); }
} x;
#define XF(n) x.get<decltype(&n)>(#n)
static void openWindow(int w, int h) {
    x.lib = dlopen("libX11.so.6", RTLD_NOW);
    if (!x.lib) fail("cannot open a window: libX11 is not installed");
    x.d = XF(XOpenDisplay)(0);
    if (!x.d) fail("cannot open a window: there is no display");
    int s = DefaultScreen(x.d);
    x.w = XF(XCreateSimpleWindow)(x.d, RootWindow(x.d, s), 0, 0, w, h, 0, 0, 0);
    XF(XStoreName)(x.d, x.w, title.c_str());
    XF(XSelectInput)(x.d, x.w, KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | ExposureMask);
    x.del = XF(XInternAtom)(x.d, "WM_DELETE_WINDOW", False);
    XF(XSetWMProtocols)(x.d, x.w, &x.del, 1);
    x.gc = XF(XCreateGC)(x.d, x.w, 0, 0); x.cw = w; x.ch = h;
    XF(XMapWindow)(x.d, x.w); XF(XFlush)(x.d);
}
static void show() {
    if (frame.empty()) return;
    int s = DefaultScreen(x.d);
    XImage* i = XF(XCreateImage)(x.d, DefaultVisual(x.d, s), DefaultDepth(x.d, s), ZPixmap, 0, (char*)frame.data(), fw, fh, 32, 0);
    XF(XPutImage)(x.d, x.w, x.gc, i, 0, 0, 0, 0, fw, fh);
    i->data = 0; XDestroyImage(i); XF(XFlush)(x.d);
}
static std::string keyName(KeySym k) {
    switch (k) { case XK_Left: return "left"; case XK_Right: return "right"; case XK_Up: return "up"; case XK_Down: return "down";
        case XK_space: return "space"; case XK_Escape: return "escape"; case XK_Return: return "enter"; }
    if ((k >= 'a' && k <= 'z') || (k >= '0' && k <= '9')) return std::string(1, (char)k);
    return "";
}
static void pump() {
    while (winOpen && XF(XPending)(x.d)) {
        XEvent e; XF(XNextEvent)(x.d, &e);
        if (e.type == KeyPress) { std::string k = keyName(XF(XLookupKeysym)(&e.xkey, 0)); keys.insert(k); typed.insert(k); }
        if (e.type == KeyRelease) keys.erase(keyName(XF(XLookupKeysym)(&e.xkey, 0)));
        if (e.type == MotionNotify) { mx = e.xmotion.x; my = e.xmotion.y; }
        if (e.type == ButtonPress) mdown = mclicked = true;
        if (e.type == ButtonRelease) mdown = false;
        if (e.type == Expose) show();
        if (e.type == ClientMessage && (Atom)e.xclient.data.l[0] == x.del) { winOpen = false; XF(XDestroyWindow)(x.d, x.w); XF(XFlush)(x.d); }
    }
}
#endif
static void ensureWindow(int w, int h) {
    if (winOpen) return;
    if (quitting) return;
    openWindow(w, h); winOpen = true; everOpened = true; lastTick = std::chrono::steady_clock::now();
}
static void tick() {                              // events + 60 fps cap
    if (winOpen) pump();
    auto next = lastTick + std::chrono::microseconds(16667);
    std::this_thread::sleep_until(next);
    auto now = std::chrono::steady_clock::now();
    delta = std::min(0.1, std::chrono::duration<double>(now - lastTick).count());
    lastTick = now;
    if (maxFrames >= 0 && ++frames >= maxFrames) quitting = true;
}

static std::mt19937_64 rng(std::random_device{}());

// ---------- sound (Windows) ----------
struct Wave { int rate = 44100, channels = 1, bits = 16; std::string data; };
#ifdef _WIN32
struct Voice { HWAVEOUT out; WAVEHDR head; std::string data; };
static std::vector<Voice*> voices;
static void reapVoices() {                        // release sounds that finished
    for (size_t i = 0; i < voices.size();) {
        Voice* v = voices[i];
        if (!(v->head.dwFlags & WHDR_DONE)) { i++; continue; }
        waveOutUnprepareHeader(v->out, &v->head, sizeof v->head); waveOutClose(v->out);
        delete v; voices.erase(voices.begin() + i);
    }
}
static void playWave(const Wave& w) {             // sounds overlap; Windows mixes them
    reapVoices();
    if (voices.size() >= 32 || w.data.empty()) return;
    WAVEFORMATEX f = {}; f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = w.channels; f.nSamplesPerSec = w.rate; f.wBitsPerSample = w.bits;
    f.nBlockAlign = w.channels * w.bits / 8; f.nAvgBytesPerSec = w.rate * f.nBlockAlign;
    Voice* v = new Voice(); v->data = w.data;
    static bool warned = false;
    if (waveOutOpen(&v->out, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        if (!warned) fprintf(stderr, "warning: no sound device is available\n");
        warned = true; delete v; return;
    }
    v->head.lpData = v->data.data(); v->head.dwBufferLength = (DWORD)v->data.size();
    if (waveOutPrepareHeader(v->out, &v->head, sizeof v->head) || waveOutWrite(v->out, &v->head, sizeof v->head)) { waveOutClose(v->out); delete v; return; }
    voices.push_back(v);
}
static void finishSounds() {
    for (int i = 0; i < 1000 && !voices.empty(); i++) { Sleep(10); reapVoices(); }
}
#else
static void playWave(const Wave&) { fail("sound is only available in Windows programs in this version"); }
static void finishSounds() {}
#endif
static Wave loadWav(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) fail("cannot open sound \"%s\"", path.c_str());
    std::string s; char b[4096]; size_t n;
    while ((n = fread(b, 1, sizeof b, f))) { s.append(b, n); if (s.size() > (1u << 26)) fail("sound file is larger than 64 MB"); }
    fclose(f);
    auto num = [&](size_t at, int bytes) { uint32_t v = 0; for (int i = 0; i < bytes; i++) v |= (uint32_t)(unsigned char)s[at + i] << (8 * i); return v; };
    if (s.size() < 12 || s.compare(0, 4, "RIFF") || s.compare(8, 4, "WAVE")) fail("\"%s\" is not a WAV file", path.c_str());
    Wave w; bool format = false;
    for (size_t p = 12; p + 8 <= s.size();) {
        size_t len = num(p + 4, 4), body = p + 8;
        if (len > s.size() - body) fail("\"%s\" is damaged", path.c_str());
        if (!s.compare(p, 4, "fmt ") && len >= 16) {
            w.channels = num(body + 2, 2); w.rate = num(body + 4, 4); w.bits = num(body + 14, 2);
            if (num(body, 2) != 1 || (w.bits != 8 && w.bits != 16) || w.channels < 1 || w.channels > 2 || w.rate < 4000 || w.rate > 192000)
                fail("\"%s\": only 8-bit or 16-bit PCM WAV is supported", path.c_str());
            format = true;
        }
        if (!s.compare(p, 4, "data") && format) { w.data = s.substr(body, len); return w; }
        p = body + len + (len & 1);
    }
    fail("\"%s\" has no sound data", path.c_str());
}

// ---------- library ----------
#define F(name) static u64 name([[maybe_unused]] const u64* a)
// ---------- dynamic maps / dictionaries ----------
struct LitesMap { char type = 0; std::unordered_map<std::string, u64> values; };
static std::vector<LitesMap*> mapHandles(1, nullptr);
static LitesMap& getMap(u64 id) {
    if (id == 0 || id >= mapHandles.size() || !mapHandles[id]) fail("this map was never created");
    return *mapHandles[id];
}
static u64 newMap() {
    size_t id = mapHandles.size();
    mapHandles.push_back(new LitesMap());
    return (u64)id;
}
static void checkMapType(LitesMap& m, char t) {
    if (m.type && m.type != t) fail("a map cannot mix text and number values");
    if (!m.type) m.type = t;
}
static u64 mapGet(u64 id, const std::string& key, char t) {
    LitesMap& m = getMap(id);
    if (m.type != t) fail("this map contains a different value type");
    auto it = m.values.find(key);
    if (it == m.values.end()) fail("map key was not found");
    return it->second;
}
F(rt_map_create) { return newMap(); }
F(rt_map_length) { return V((double)getMap(a[0]).values.size()); }
F(rt_map_has) { LitesMap& m=getMap(a[0]);return B(m.values.find(S(a[1])) != m.values.end()); }
F(rt_map_set_number) { LitesMap& m=getMap(a[0]);checkMapType(m,'n');m.values[S(a[1])]=a[2];return 0; }
F(rt_map_set_text) { LitesMap& m=getMap(a[0]);checkMapType(m,'s');m.values[S(a[1])]=a[2];return 0; }
F(rt_map_get_number) { return mapGet(a[0],S(a[1]),'n'); }
F(rt_map_get_text) { return mapGet(a[0],S(a[1]),'s'); }
F(rt_map_set_bool) { LitesMap& m=getMap(a[0]);checkMapType(m,'b');m.values[S(a[1])]=a[2];return 0; }
F(rt_map_get_bool) { return mapGet(a[0],S(a[1]),'b'); }
F(rt_map_keys) {
    const LitesMap& m=getMap(a[0]); u64 id=newList(); LitesList& out=getList(id); out.type='s';
    std::vector<std::string> keys; keys.reserve(m.values.size());
    for(const auto& item:m.values) keys.push_back(item.first);
    std::sort(keys.begin(),keys.end());
    for(const auto& key:keys) out.values.push_back(T(key));
    return id;
}
static u64 mapValues(u64 id,char type) {
    const LitesMap& m=getMap(id);
    if(m.type&&m.type!=type) fail("this map contains a different value type");
    u64 outId=newList(); LitesList& out=getList(outId); out.type=type;
    std::vector<std::string> keys; keys.reserve(m.values.size());
    for(const auto& item:m.values) keys.push_back(item.first);
    std::sort(keys.begin(),keys.end());
    for(const auto& key:keys) out.values.push_back(m.values.at(key));
    return outId;
}
F(rt_map_values_number) { return mapValues(a[0],'n'); }
F(rt_map_values_text) { return mapValues(a[0],'s'); }
F(rt_map_values_bool) { return mapValues(a[0],'b'); }
F(rt_map_free) { const u64 id=a[0];if(id==0||id>=mapHandles.size()||!mapHandles[id])fail("this map was never created, or was already freed");delete mapHandles[id];mapHandles[id]=nullptr;return 0; }

F(rt_map_remove) { LitesMap& m=getMap(a[0]);return B(m.values.erase(S(a[1])) != 0); }
F(rt_map_clear) { getMap(a[0]).values.clear();return 0; }
F(rt_map_text) {
    const LitesMap& m=getMap(a[0]);
    std::vector<std::string> keys; keys.reserve(m.values.size());
    for(const auto& item:m.values) keys.push_back(item.first);
    std::sort(keys.begin(),keys.end());
    auto quote=[](std::string& out,const std::string& value) {
        out.push_back('"');
        for(unsigned char ch:value) {
            if(ch=='\\'||ch=='"') { out.push_back('\\'); out.push_back((char)ch); }
            else if(ch=='\n') out += "\\n";
            else if(ch=='\r') out += "\\r";
            else if(ch=='\t') out += "\\t";
            else out.push_back((char)ch);
        }
        out.push_back('"');
    };
    std::string out="{";
    for(size_t i=0;i<keys.size();++i) {
        if(i) out += ", ";
        quote(out,keys[i]); out += ": ";
        const u64 value=m.values.at(keys[i]);
        if(m.type=='s') quote(out,S(value));
        else if(m.type=='b') out += N(value)!=0 ? "true" : "false";
        else {
            char number[64]; const double d=N(value);
            if(d==std::floor(d)&&std::fabs(d)<1e15) std::snprintf(number,sizeof number,"%.0f",d);
            else std::snprintf(number,sizeof number,"%.10g",d);
            out += number;
        }
        if(out.size()>(1u<<26)) fail("map display text is longer than 64 MB");
    }
    out += "}";
    return T(out);
}
// ---------- debugger (only used by programs Lites Studio builds for debugging) ----------
// Events go to stderr as lines starting with \x1e; commands are read from stdin while paused.
struct DbgVar { std::string name; char type; int slot; };
struct DbgFunc { std::string name; std::vector<DbgVar> vars; };
struct DbgFrame { int func, line, file; u64* rbp; };
static std::vector<DbgFunc> dbgFuncs;
static std::vector<DbgFrame> dbgStack;
static std::set<std::string> dbgBreaks;        // "file.li:12"
static int dbgMode = 1;                        // 0 run, 1 step into, 2 step over, 3 step out
static size_t dbgDepth = 0;

static std::string dbgQuote(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s.substr(0, 300)) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c < 32) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += (char)c;
    }
    return o + "\"";
}
static void dbgReadBreaks(const std::string& list) {
    dbgBreaks.clear();
    size_t at = 0;
    while (at < list.size()) {
        size_t end = list.find(';', at); if (end == std::string::npos) end = list.size();
        if (end > at) dbgBreaks.insert(list.substr(at, end - at));
        at = end + 1;
    }
}
static std::string dbgValue(char t, u64 v) {
    char b[80];
    if (t == 'n') { double d = N(v); if (d == std::floor(d) && std::fabs(d) < 1e15) snprintf(b, sizeof b, "%.0f", d == 0 ? 0.0 : d); else snprintf(b, sizeof b, "%.10g", d); return b; }
    if (t == 'b') return N(v) != 0 ? "true" : "false";
    if (t == 's') return v ? "\"" + S(v) + "\"" : "(not set)";
    if (t == 'p') { snprintf(b, sizeof b, "color 0x%08x", (unsigned)v); return b; }
    if (t == 'i') return v ? "image" : "(not set)";
    if (t == 'l') {
        if (v == 0 || v >= listHandles.size() || !listHandles[v]) return "(no list)";
        const LitesList& l = *listHandles[v];
        std::string o = "list of " + std::to_string(l.values.size()) + " [";
        for (size_t i = 0; i < l.values.size() && i < 20; i++) o += (i ? ", " : "") + dbgValue(l.type, l.values[i]);
        return o + (l.values.size() > 20 ? ", ...]" : "]");
    }
    return v ? "map" : "(not set)";
}
static void dbgPause(const char* reason) {
    fflush(stdout);
    std::string o = "\x1e{\"reason\":" + dbgQuote(reason) + ",\"stack\":[";
    for (size_t i = dbgStack.size(); i-- > 0;) {
        const DbgFrame& f = dbgStack[i];
        const DbgFunc& fn = dbgFuncs[f.func];
        o += "{\"name\":" + dbgQuote(fn.name) + ",\"file\":" + dbgQuote(files[f.file]) + ",\"line\":" + std::to_string(f.line) + ",\"vars\":[";
        bool first = true;
        for (auto& v : fn.vars) {
            u64 raw = f.func == 0 ? G[v.slot] : f.rbp[-(v.slot + 1)];
            o += std::string(first ? "" : ",") + "[" + dbgQuote(v.name) + "," + dbgQuote(dbgValue(v.type, raw)) + "]";
            first = false;
        }
        o += "]}"; if (i) o += ",";
    }
    o += "]}\n";
    fputs(o.c_str(), stderr); fflush(stderr);
    for (;;) {
        std::string c; int ch;
        while ((ch = getchar()) != EOF && ch != '\n') if (ch != '\r') c += (char)ch;
        if (c.rfind("break ", 0) == 0) { dbgReadBreaks(c.substr(6)); continue; }
        if (c == "continue") dbgMode = 0;
        else if (c == "into") dbgMode = 1;
        else if (c == "over") { dbgMode = 2; dbgDepth = dbgStack.size(); }
        else if (c == "out") { dbgMode = 3; dbgDepth = dbgStack.size(); }
        else if (ch == EOF || c == "stop") exit(0);
        else continue;
        break;
    }
}
F(rt_dbg_start) {
    const std::string& info = S(a[0]);
    size_t at = 0;
    while (at < info.size()) {
        size_t end = info.find('\n', at); if (end == std::string::npos) end = info.size();
        std::string line = info.substr(at, end - at); at = end + 1;
        DbgFunc f; size_t p = line.find('\t');
        f.name = line.substr(0, p);
        while (p != std::string::npos) {
            size_t q = line.find('\t', p + 1);
            std::string part = line.substr(p + 1, q == std::string::npos ? q : q - p - 1); p = q;
            size_t c = part.find(':');
            f.vars.push_back({part.substr(0, c), part[c + 1], atoi(part.c_str() + c + 3)});
        }
        dbgFuncs.push_back(f);
    }
    if (const char* b = getenv("LITES_BREAK")) dbgReadBreaks(b);
    const char* stop = getenv("LITES_STOP_AT_START");
    dbgMode = stop && *stop == '1' ? 1 : 0;
    return 0;
}
F(rt_dbg_line) {
    const int func = (int)N(a[1]), line = (int)(G[0] & 0xffffff), file = (int)(G[0] >> 24);
    const size_t depth = (size_t)G[1] + 1;                 // G[1] counts active function calls
    dbgStack.resize(depth, DbgFrame{0, 0, 0, nullptr});
    dbgStack.back() = {func, line, file, (u64*)(uintptr_t)a[0]};
    const bool breakpoint = !dbgBreaks.empty() && dbgBreaks.count(files[file] + ":" + std::to_string(line));
    const bool step = dbgMode == 1 || (dbgMode == 2 && depth <= dbgDepth) || (dbgMode == 3 && depth < dbgDepth);
    if (breakpoint || step) dbgPause(breakpoint ? "breakpoint" : "step");
    return 0;
}

F(rt_error_div) { fail("division by zero"); }
F(rt_error_depth) { fail("functions called themselves too deeply (more than 5000 levels)"); }
F(rt_mod) { if (N(a[1]) == 0) fail("division by zero"); return V(std::fmod(N(a[0]), N(a[1]))); }
F(rt_num_text) { char b[64]; double d = N(a[0]); if (d == std::floor(d) && std::fabs(d) < 1e15) snprintf(b, 64, "%.0f", d == 0 ? 0.0 : d); else snprintf(b, 64, "%.10g", d); return T(b); }
F(rt_bool_text) { return T(N(a[0]) != 0 ? "true" : "false"); }
F(rt_pixel_text) { char b[64]; snprintf(b, 64, "rgba(%d, %d, %d, %d)", CH(a[0], 0), CH(a[0], 1), CH(a[0], 2), CH(a[0], 3)); return T(b); }
F(rt_image_text) { Img& m = im(a[0]); char b[64]; snprintf(b, 64, "image %dx%d", m.w, m.h); return T(b); }
F(rt_concat) { if (S(a[0]).size() + S(a[1]).size() > (1u << 26)) fail("text is longer than 64 MB"); return T(S(a[0]) + S(a[1])); }
F(rt_text_eq) { return B(S(a[0]) == S(a[1])); }
F(rt_print) { const std::string& s = S(a[0]); fwrite(s.data(), 1, s.size(), stdout); fputc('\n', stdout); fflush(stdout); return 0; }
F(rt_game_running) {
    usedGameLoop = true;
    static bool first = true;
    if (!first && !updated) tick();             // loop body never called window.update
    first = false; updated = false;
    return B(!quitting && (winOpen || !everOpened));
}
F(rt_field) { return V(CH(a[0], I(a[1]))); }
F(rt_set_field) { int i = I(a[1]); uint32_t p = (uint32_t)a[0]; p &= ~(255u << (i * 8)); return p | (uint32_t)std::clamp(I(a[2]), 0, 255) << (i * 8); }
F(rt_rgb) { return pack(I(a[0]), I(a[1]), I(a[2])); }
F(rt_rgba) { return pack(I(a[0]), I(a[1]), I(a[2]), I(a[3])); }
F(rt_image_load) {
    int w, h, n; unsigned char* d = stbi_load(S(a[0]).c_str(), &w, &h, &n, 4);
    if (!d) fail("cannot load image \"%s\": %s", S(a[0]).c_str(), stbi_failure_reason());
    u64 id = newImg(w, h); memcpy(imgs[id]->p.data(), d, (size_t)w * h * 4); stbi_image_free(d); return id;
}
F(rt_image_save) {
    Img& m = im(a[0]); std::string p = S(a[1]), e = p.substr(p.find_last_of('.') + 1);
    for (char& c : e) c = (char)tolower((unsigned char)c);
    int ok = 0;
    if (e == "png") ok = stbi_write_png(p.c_str(), m.w, m.h, 4, m.p.data(), m.w * 4);
    else if (e == "bmp") ok = stbi_write_bmp(p.c_str(), m.w, m.h, 4, m.p.data());
    else if (e == "jpg" || e == "jpeg") ok = stbi_write_jpg(p.c_str(), m.w, m.h, 4, m.p.data(), 92);
    else fail("cannot save \"%s\": use .png, .bmp or .jpg", p.c_str());
    if (!ok) fail("could not write \"%s\"", p.c_str());
    return 0;
}
F(rt_image_create) { return newImg(I(a[0]), I(a[1])); }
F(rt_image_free) { Img& m = im(a[0]); m.live = false; std::vector<uint32_t>().swap(m.p); return 0; }
F(rt_image_copy) { return map(a[0], [](uint32_t p) { return p; }); }
F(rt_image_width) { return V(im(a[0]).w); }
F(rt_image_height) { return V(im(a[0]).h); }
F(rt_pixel_get) { return at(im(a[0]), I(a[1]), I(a[2])); }
F(rt_pixel_set) { at(im(a[0]), I(a[1]), I(a[2])) = (uint32_t)a[3]; return 0; }
F(rt_channel_get) { return V(CH(at(im(a[0]), I(a[1]), I(a[2])), channel(S(a[3])))); }
F(rt_channel_set) { uint32_t& p = at(im(a[0]), I(a[1]), I(a[2])); u64 t[3] = {p, V(channel(S(a[3]))), a[4]}; p = (uint32_t)rt_set_field(t); return 0; }
F(rt_crop) {
    int x = I(a[1]), y = I(a[2]), w = I(a[3]), h = I(a[4]); Img& s = im(a[0]);
    if (w < 1 || h < 1 || x < 0 || y < 0 || x > s.w - w || y > s.h - h) fail("crop area is outside the %dx%d image", s.w, s.h);
    u64 o = newImg(w, h); Img& src = im(a[0]);
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) at(*imgs[o], i, j) = at(src, x + i, y + j);
    return o;
}
F(rt_resize) {
    u64 o = newImg(I(a[1]), I(a[2])); Img& s = im(a[0]); Img& d = *imgs[o];
    for (int y = 0; y < d.h; y++) for (int x = 0; x < d.w; x++) at(d, x, y) = at(s, (int)((long long)x * s.w / d.w), (int)((long long)y * s.h / d.h));
    return o;
}
F(rt_rotate) {
    int deg = ((I(a[1]) % 360) + 360) % 360;
    if (deg % 90) fail("image.rotate supports multiples of 90 degrees");
    Img& s0 = im(a[0]); bool sw = deg == 90 || deg == 270;
    u64 o = newImg(sw ? s0.h : s0.w, sw ? s0.w : s0.h); Img& s = im(a[0]); Img& d = *imgs[o];
    for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
        int nx = x, ny = y;
        if (deg == 90) { nx = s.h - 1 - y; ny = x; } else if (deg == 180) { nx = s.w - 1 - x; ny = s.h - 1 - y; } else if (deg == 270) { nx = y; ny = s.w - 1 - x; }
        at(d, nx, ny) = at(s, x, y);
    }
    return o;
}
F(rt_flip) {
    bool h = S(a[1]) == "horizontal";
    if (!h && S(a[1]) != "vertical") fail("image.flip needs \"horizontal\" or \"vertical\"");
    u64 o = map(a[0], [](uint32_t p) { return p; }); Img& s = im(a[0]); Img& d = *imgs[o];
    for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) at(d, x, y) = at(s, h ? s.w - 1 - x : x, h ? y : s.h - 1 - y);
    return o;
}
F(rt_gray) { return map(a[0], [](uint32_t p) { int l = lum(p); return pack(l, l, l, CH(p, 3)); }); }
F(rt_invert) { return map(a[0], [](uint32_t p) { return pack(255 - CH(p, 0), 255 - CH(p, 1), 255 - CH(p, 2), CH(p, 3)); }); }
F(rt_sepia) { return map(a[0], [](uint32_t p) { int r = CH(p, 0), g = CH(p, 1), b = CH(p, 2);
    return pack((r * 393 + g * 769 + b * 189) / 1000, (r * 349 + g * 686 + b * 168) / 1000, (r * 272 + g * 534 + b * 131) / 1000, CH(p, 3)); }); }
F(rt_brightness) { int k = I(a[1]); return map(a[0], [k](uint32_t p) { return pack(CH(p, 0) + k, CH(p, 1) + k, CH(p, 2) + k, CH(p, 3)); }); }
F(rt_blur) {
    int r = I(a[1]); if (r < 0 || r > 100) fail("blur radius must be 0 to 100");
    u64 o = map(a[0], [](uint32_t p) { return p; }); Img& d = *imgs[o]; std::vector<uint32_t> line;
    for (int pass = 0; pass < 2; pass++) {
        int len = pass ? d.h : d.w, count = pass ? d.w : d.h, step = pass ? d.w : 1;
        for (int c = 0; c < count; c++) {
            uint32_t* base = d.p.data() + (pass ? (size_t)c : (size_t)c * d.w);
            line.resize(len); for (int i = 0; i < len; i++) line[i] = base[(size_t)i * step];
            long sum[4] = {};
            for (int i = -r; i <= r; i++) for (int k = 0; k < 4; k++) sum[k] += CH(line[std::clamp(i, 0, len - 1)], k);
            for (int i = 0; i < len; i++) {
                int n = 2 * r + 1; base[(size_t)i * step] = pack(sum[0] / n, sum[1] / n, sum[2] / n, sum[3] / n);
                for (int k = 0; k < 4; k++) sum[k] += CH(line[std::min(i + r + 1, len - 1)], k) - CH(line[std::max(i - r, 0)], k);
            }
        }
    }
    return o;
}
F(rt_edge) {                                      // Sobel on brightness
    u64 o = map(a[0], [](uint32_t p) { return p; }); Img& s = im(a[0]); Img& d = *imgs[o];
    for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
        auto l = [&](int i, int j) { return lum(at(s, std::clamp(x + i, 0, s.w - 1), std::clamp(y + j, 0, s.h - 1))); };
        int gx = l(1, -1) + 2 * l(1, 0) + l(1, 1) - l(-1, -1) - 2 * l(-1, 0) - l(-1, 1);
        int gy = l(-1, 1) + 2 * l(0, 1) + l(1, 1) - l(-1, -1) - 2 * l(0, -1) - l(1, -1);
        int m = (int)std::sqrt((double)gx * gx + (double)gy * gy);
        at(d, x, y) = pack(m, m, m, CH(at(s, x, y), 3));
    }
    return o;
}
F(rt_apply) {
    const std::string& n = S(a[1]); u64 r;
    if (n == "grayscale") r = rt_gray(a); else if (n == "invert") r = rt_invert(a); else if (n == "sepia") r = rt_sepia(a);
    else if (n == "edge") r = rt_edge(a); else fail("unknown filter \"%s\"", n.c_str());
    im(a[0]).p.swap(imgs[r]->p); u64 t[1] = {r}; rt_image_free(t); return 0;
}
F(rt_compare) {
    Img& x = im(a[0]); Img& y = im(a[1]);
    if (x.w != y.w || x.h != y.h) fail("cannot compare images of different sizes (%dx%d and %dx%d)", x.w, x.h, y.w, y.h);
    size_t n = 0; for (size_t i = 0; i < x.p.size(); i++) n += x.p[i] != y.p[i];
    return V((double)n);
}
F(rt_difference) {
    rt_compare(a); u64 o = newImg(im(a[0]).w, im(a[0]).h); Img& x = im(a[0]); Img& y = im(a[1]);
    for (size_t i = 0; i < x.p.size(); i++) imgs[o]->p[i] = pack(abs(CH(x.p[i], 0) - CH(y.p[i], 0)), abs(CH(x.p[i], 1) - CH(y.p[i], 1)), abs(CH(x.p[i], 2) - CH(y.p[i], 2)));
    return o;
}
F(rt_clear) { Img& m = im(a[0]); std::fill(m.p.begin(), m.p.end(), (uint32_t)a[1]); return 0; }
F(rt_present) {
    Img& m = im(a[0]); ensureWindow(m.w, m.h);
    if (winOpen) { copyToBgra(m.p, frame); fw = m.w; fh = m.h; show(); if (!usedGameLoop) pump(); }
    return 0;
}
F(rt_rect) {
    Img& m = im(a[0]); long long x = I(a[1]), y = I(a[2]), w = I(a[3]), h = I(a[4]);
    int x0 = (int)std::max(0LL, x), x1 = (int)std::min<long long>(m.w, x + w);
    int y0 = (int)std::max(0LL, y), y1 = (int)std::min<long long>(m.h, y + h);
    uint32_t c = (uint32_t)a[5];
    uint32_t alpha = CH(c, 3);
    if (alpha == 0 || x0 >= x1 || y0 >= y1) return 0;
    uint32_t ra = CH(c, 0) * alpha, ga = CH(c, 1) * alpha, ba = CH(c, 2) * alpha, inv = 255 - alpha;
    for (int j = y0; j < y1; j++) {
        uint32_t* row = m.p.data() + (size_t)j * m.w;
        if (alpha == 255) {
            std::fill_n(row + x0, x1 - x0, c);
        } else {
            for (int i = x0; i < x1; i++) blendPremul(row[i], ra, ga, ba, alpha, inv);
        }
    }
    return 0;
}
static double num(u64 v) { double d = N(v); if (!(d > -1e7 && d < 1e7)) fail("number %g is too large to draw with", d); return d; }
// Anti-aliased rounded box; a circle is a box whose radius is half its size.
static void roundBox(Img& m, double x, double y, double w, double h, double r, uint32_t c) {
    if (w <= 0 || h <= 0) return;
    uint32_t alpha = CH(c, 3);
    if (alpha == 0) return;
    r = std::clamp(r, 0.0, std::min(w, h) / 2);
    double cx = x + w / 2, cy = y + h / 2;
    double hx = w / 2 - r, hy = h / 2 - r;
    double rIn = std::max(0.0, r - 0.5), rOut = r + 0.5;
    double rIn2 = rIn * rIn, rOut2 = rOut * rOut;
    uint32_t rgb = c & 0xffffff;
    uint32_t ra = CH(c, 0) * alpha, ga = CH(c, 1) * alpha, ba = CH(c, 2) * alpha, inv = 255 - alpha;
    int x0 = (int)std::max(0.0, std::floor(x)), x1 = (int)std::min<double>(m.w - 1, std::ceil(x + w));
    int y0 = (int)std::max(0.0, std::floor(y)), y1 = (int)std::min<double>(m.h - 1, std::ceil(y + h));
    for (int j = y0; j <= y1; j++) {
        double dy = std::fabs(j + 0.5 - cy) - hy;
        double dy2 = dy > 0 ? dy * dy : 0.0;
        uint32_t* row = m.p.data() + (size_t)j * m.w;
        for (int i = x0; i <= x1; i++) {
            double dx = std::fabs(i + 0.5 - cx) - hx;
            if (dx > 0 && dy > 0) {
                double d2 = dx * dx + dy2;
                if (d2 >= rOut2) continue;
                if (d2 <= rIn2) {
                    if (alpha == 255) row[i] = c;
                    else blendPremul(row[i], ra, ga, ba, alpha, inv);
                } else {
                    double d = std::sqrt(d2) - r;
                    blendPixel(row[i], rgb | (uint32_t)(alpha * (0.5 - d)) << 24);
                }
            } else {
                double d = (dx > dy ? dx : dy) - r;
                if (d <= -0.5) {
                    if (alpha == 255) row[i] = c;
                    else blendPremul(row[i], ra, ga, ba, alpha, inv);
                } else if (d < 0.5) {
                    blendPixel(row[i], rgb | (uint32_t)(alpha * (0.5 - d)) << 24);
                }
            }
        }
    }
}
F(rt_circle) { double r = std::fabs(num(a[3])); roundBox(im(a[0]), num(a[1]) - r, num(a[2]) - r, 2 * r, 2 * r, r, (uint32_t)a[4]); return 0; }
F(rt_round) { roundBox(im(a[0]), num(a[1]), num(a[2]), num(a[3]), num(a[4]), num(a[5]), (uint32_t)a[6]); return 0; }
F(rt_line) {
    Img& m = im(a[0]); double x0 = I(a[1]), y0 = I(a[2]), x1 = I(a[3]), y1 = I(a[4]);
    double n = std::max({std::fabs(x1 - x0), std::fabs(y1 - y0), 1.0});
    if (n > 100000) fail("line is too long");
    for (int i = 0; i <= (int)n; i++) blend(m, (int)std::lround(x0 + (x1 - x0) * i / n), (int)std::lround(y0 + (y1 - y0) * i / n), (uint32_t)a[5]);
    return 0;
}
F(rt_draw_image) {
    Img& m = im(a[0]); Img& s = im(a[1]); int ox = I(a[2]), oy = I(a[3]);
    std::vector<uint32_t> tmp;
    const uint32_t* src = s.p.data();
    if (&m == &s) { tmp = s.p; src = tmp.data(); }
    int x0 = std::max(0, -ox), x1 = std::min(s.w, m.w - ox);
    int y0 = std::max(0, -oy), y1 = std::min(s.h, m.h - oy);
    for (int y = y0; y < y1; y++) {
        uint32_t* dstRow = m.p.data() + (size_t)(oy + y) * m.w + ox;
        const uint32_t* srcRow = src + (size_t)y * s.w;
        for (int x = x0; x < x1; x++) blendPixel(dstRow[x], srcRow[x]);
    }
    return 0;
}
static void text(Img& m, const std::string& s, int x, int y, uint32_t c) {
    int px = x;
    for (unsigned char ch : s) {
        if (ch == '\n') { y += 16; px = x; continue; }
        if ((ch & 0xC0) == 0x80) continue;
        if (ch < 32 || ch > 126) ch = '?';
        for (int j = 0; j < 16; j++) for (int i = 0; i < 8; i++) if (FONT[ch - 32][j] >> i & 1) blend(m, px + i, y + j, c);
        px += 8;
    }
}
F(rt_text) { text(im(a[0]), S(a[1]), I(a[2]), I(a[3]), 0xffffffffu); return 0; }
F(rt_text_color) { text(im(a[0]), S(a[1]), I(a[2]), I(a[3]), (uint32_t)a[4]); return 0; }
F(rt_text_big) {                                  // text of any height, smoothed
    Img& m = im(a[0]); const std::string& s = S(a[1]); int x = I(a[2]), y = I(a[3]), h = I(a[5]); uint32_t c = (uint32_t)a[4];
    if (h < 8 || h > 512) fail("text size must be 8 to 512");
    int w = h / 2, px = x;
    for (unsigned char ch : s) {
        if ((ch & 0xC0) == 0x80) continue;
        if (ch < 32 || ch > 126) ch = '?';
        if (px < m.w && px + w > 0) for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
            int sum = 0;
            for (int q = 0; q < 3; q++) for (int p = 0; p < 3; p++) sum += BIGFONT[ch - 32][((j * 3 + q) * 64 / (h * 3)) * 32 + (i * 3 + p) * 32 / (w * 3)];
            if (sum) blend(m, px + i, y + j, (c & 0xffffff) | (uint32_t)(CH(c, 3) * (sum / 9) / 255) << 24);
        }
        px += w;
    }
    return 0;
}
F(rt_pressed) { return B(typed.count(S(a[0])) > 0); }
F(rt_clicked) { return B(mclicked); }
F(rt_fullscreen) {
#ifdef _WIN32
    if (!winOpen) fail("call window.create before window.fullscreen");
    SetWindowLongPtrA(hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
    SetWindowPos(hwnd, HWND_TOP, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), SWP_FRAMECHANGED);
    return 0;
#else
    fail("window.fullscreen is only available in Windows programs in this version");
#endif
}
F(rt_pow) { return V(std::pow(N(a[0]), N(a[1]))); }
F(rt_slice) {
    const std::string& s = S(a[0]); long long from = std::max(0, I(a[1])), count = std::max(0, I(a[2])), i = 0; std::string out;
    for (size_t p = 0; p < s.size(); p++) { if (((unsigned char)s[p] & 0xC0) != 0x80) i++; if (i > from && i <= from + count) out += s[p]; }
    return T(out);
}
F(rt_game_create) { title = S(a[0]); return 0; }
F(rt_quit) { quitting = true; return 0; }
F(rt_delta) { return V(delta); }
F(rt_window_create) { title = S(a[0]); ensureWindow(I(a[1]), I(a[2])); return 0; }
F(rt_window_update) { typed.clear(); mclicked = false; tick(); updated = true; return 0; }
F(rt_input_update) { if (winOpen) pump(); return 0; }
F(rt_key) { return B(keys.count(S(a[0])) > 0); }
F(rt_mouse_x) { return V(mx); }
F(rt_mouse_y) { return V(my); }
F(rt_mouse_down) { return B(mdown); }
F(rt_read) { fputs(S(a[0]).c_str(), stdout); fflush(stdout); std::string s; int c; while ((c = getchar()) != EOF && c != '\n') if (c != '\r') s += (char)c; return T(s); }
F(rt_sqrt) { return V(std::sqrt(N(a[0]))); }
F(rt_abs) { return V(std::fabs(N(a[0]))); }
F(rt_floor) { return V(std::floor(N(a[0]))); }
F(rt_sin) { return V(std::sin(N(a[0]))); }
F(rt_cos) { return V(std::cos(N(a[0]))); }
F(rt_min) { return V(std::min(N(a[0]), N(a[1]))); }
F(rt_max) { return V(std::max(N(a[0]), N(a[1]))); }
F(rt_random) { int lo = I(a[0]), hi = I(a[1]); if (lo > hi) fail("math.random: the first number is bigger than the second"); return V(lo + (double)(rng() % (u64)((long long)hi - lo + 1))); }
F(rt_seed) { rng.seed((u64)I(a[0])); return 0; }
F(rt_length) { size_t n = 0; for (unsigned char c : S(a[0])) n += (c & 0xC0) != 0x80; return V((double)n); }
F(rt_to_number) { const std::string& s = S(a[0]); char* e; double d = strtod(s.c_str(), &e); if (s.empty() || *e) fail("\"%s\" is not a number", s.c_str()); return V(d); }
F(rt_roundn) { return V(std::round(N(a[0]))); }
F(rt_ceil) { return V(std::ceil(N(a[0]))); }
F(rt_clamp) { double v = N(a[0]), lo = N(a[1]), hi = N(a[2]); if (lo > hi) fail("math.clamp: min is bigger than max"); return V(std::min(hi, std::max(lo, v))); }
F(rt_sign) { double v = N(a[0]); return V((v > 0) - (v < 0)); }
F(rt_lerp) { return V(N(a[0]) + (N(a[1]) - N(a[0])) * N(a[2])); }
F(rt_log) { double v = N(a[0]); if (v <= 0) fail("math.log needs a number greater than 0"); return V(std::log(v)); }
F(rt_tan) { return V(std::tan(N(a[0]))); }
F(rt_atan2) { return V(std::atan2(N(a[0]), N(a[1]))); }
F(rt_pi) { return V(3.14159265358979323846); }
static std::string utf8Index(const std::string& s, int idx) {
    if (idx < 0) return "";
    size_t i = 0; int n = 0;
    while (i < s.size()) {
        size_t j = i + 1;
        while (j < s.size() && ((unsigned char)s[j] & 0xC0) == 0x80) j++;
        if (n == idx) return s.substr(i, j - i);
        i = j; n++;
    }
    return "";
}
F(rt_upper) { std::string s = S(a[0]); for (char& c : s) c = (char)toupper((unsigned char)c); return T(s); }
F(rt_lower) { std::string s = S(a[0]); for (char& c : s) c = (char)tolower((unsigned char)c); return T(s); }
F(rt_trim) {
    const std::string& s = S(a[0]);
    size_t i = 0, j = s.size();
    while (i < j && isspace((unsigned char)s[i])) i++;
    while (j > i && isspace((unsigned char)s[j - 1])) j--;
    return T(s.substr(i, j - i));
}
F(rt_contains) { return B(S(a[0]).find(S(a[1])) != std::string::npos); }
F(rt_starts) { const std::string& s = S(a[0]), &p = S(a[1]); return B(s.size() >= p.size() && s.compare(0, p.size(), p) == 0); }
F(rt_ends) {
    const std::string& s = S(a[0]), &p = S(a[1]);
    return B(s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0);
}
F(rt_replace) {
    const std::string& s = S(a[0]), &from = S(a[1]), &to = S(a[2]);
    if (from.empty()) return a[0];
    std::string out; size_t at = 0;
    while (true) {
        size_t pos = s.find(from, at);
        if (pos == std::string::npos) { out += s.substr(at); break; }
        out += s.substr(at, pos - at); out += to; at = pos + from.size();
        if (out.size() > (1u << 26)) fail("text is longer than 64 MB");
    }
    return T(out);
}
F(rt_text_at) { return T(utf8Index(S(a[0]), I(a[1]))); }
F(rt_index) {
    const std::string& s = S(a[0]), &needle = S(a[1]);
    size_t pos = s.find(needle);
    if (pos == std::string::npos) return V(-1);
    size_t n = 0;
    for (size_t i = 0; i < pos; i++) n += ((unsigned char)s[i] & 0xC0) != 0x80;
    return V((double)n);
}
F(rt_repeat) {
    int count = I(a[1]); if (count < 0) fail("text.repeat needs a count of 0 or more");
    const std::string& s = S(a[0]);
    if ((size_t)count * s.size() > (1u << 26)) fail("text is longer than 64 MB");
    std::string out; out.reserve(s.size() * count);
    for (int i = 0; i < count; i++) out += s;
    return T(out);
}
F(rt_now) { return V(std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count()); }
F(rt_sleep) { double s = N(a[0]); if (s > 0) std::this_thread::sleep_for(std::chrono::duration<double>(std::min(s, 86400.0))); return 0; }
F(rt_millis) { return V((double)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }
F(rt_folder) { std::string s = S(a[0]); if (!s.empty() && s.back() != '/' && s.back() != '\\') s += '/'; return T(s); }
F(rt_file_copy) {
    std::error_code ec;
    const bool copied=std::filesystem::copy_file(S(a[0]),S(a[1]),std::filesystem::copy_options::none,ec);
    if(ec) fail("cannot copy file: %s",ec.message().c_str());
    return B(copied);
}
F(rt_file_move) {
    std::error_code ec;
    std::filesystem::rename(S(a[0]),S(a[1]),ec);
    if(ec) fail("cannot move file: %s",ec.message().c_str());
    return B(true);
}
F(rt_folder_create) {
    std::error_code ec;
    const bool created=std::filesystem::create_directories(S(a[0]),ec);
    if(ec) fail("cannot create folder: %s",ec.message().c_str());
    return B(created);
}
F(rt_folder_exists) {
    std::error_code ec;
    const std::filesystem::path path(S(a[0]));
    const bool exists=std::filesystem::exists(path,ec);
    if(ec == std::errc::no_such_file_or_directory || ec == std::errc::not_a_directory) return B(false);
    if(ec) fail("cannot inspect folder: %s",ec.message().c_str());
    if(!exists) return B(false);
    const bool directory=std::filesystem::is_directory(path,ec);
    if(ec) fail("cannot inspect folder: %s",ec.message().c_str());
    return B(directory);
}
F(rt_folder_remove) {
    std::error_code ec;
    const bool removed=std::filesystem::remove(S(a[0]),ec);
    if(ec) fail("cannot remove folder (it must be empty): %s",ec.message().c_str());
    return B(removed);
}

F(rt_file_read) {
    FILE* f = fopen(S(a[0]).c_str(), "rb"); if (!f) fail("cannot open \"%s\"", S(a[0]).c_str());
    std::string s; char b[4096]; size_t n;
    while ((n = fread(b, 1, sizeof b, f))) { s.append(b, n); if (s.size() > (1u << 26)) fail("file is larger than 64 MB"); }
    fclose(f); return T(s);
}
F(rt_file_write) { FILE* f = fopen(S(a[0]).c_str(), "wb"); if (!f) fail("cannot write \"%s\"", S(a[0]).c_str()); const std::string& s = S(a[1]); bool ok = fwrite(s.data(), 1, s.size(), f) == s.size(); ok = fclose(f) == 0 && ok; if (!ok) fail("writing \"%s\" failed", S(a[0]).c_str()); return 0; }
F(rt_file_exists) { FILE* f = fopen(S(a[0]).c_str(), "rb"); if (f) fclose(f); return B(f != 0); }
F(rt_file_append) { FILE* f = fopen(S(a[0]).c_str(), "ab"); if (!f) fail("cannot write \"%s\"", S(a[0]).c_str()); const std::string& s = S(a[1]); bool ok = fwrite(s.data(), 1, s.size(), f) == s.size(); ok = fclose(f) == 0 && ok; if (!ok) fail("writing \"%s\" failed", S(a[0]).c_str()); return 0; }
F(rt_file_delete) { if (remove(S(a[0]).c_str()) != 0) fail("cannot delete \"%s\"", S(a[0]).c_str()); return 0; }
F(rt_file_size) { FILE* f = fopen(S(a[0]).c_str(), "rb"); if (!f) fail("cannot open \"%s\"", S(a[0]).c_str()); fseek(f, 0, SEEK_END); long n = ftell(f); fclose(f); return V(n < 0 ? 0 : (double)n); }
F(rt_env) { const char* v = getenv(S(a[0]).c_str()); return T(v ? v : ""); }
F(rt_sound_tone) {
    double freq = N(a[0]), secs = N(a[1]);
    if (!(freq >= 20 && freq <= 20000) || !(secs > 0 && secs <= 10)) fail("sound.tone needs 20 to 20000 Hz and up to 10 seconds");
    Wave w; int n = (int)(secs * w.rate); w.data.resize((size_t)n * 2);
    for (int i = 0; i < n; i++) {
        double fade = std::min({1.0, i / 220.0, (n - i) / 220.0});          // no clicks
        int16_t v = (int16_t)(std::sin(6.283185307179586 * freq * i / w.rate) * fade * 9000);
        memcpy(&w.data[(size_t)i * 2], &v, 2);
    }
    playWave(w); return 0;
}
F(rt_sound_play) {
    static std::vector<std::pair<std::string, Wave>> cache;
    for (auto& c : cache) if (c.first == S(a[0])) { playWave(c.second); return 0; }
    cache.push_back({S(a[0]), loadWav(S(a[0]))}); playWave(cache.back().second); return 0;
}
// Homogeneous dynamic lists. The compiler checks list handles; runtime checks element type and bounds.
F(rt_list_create) { return newList(); }
F(rt_list_length) { return V((double)getList(a[0]).values.size()); }
static void listPush(u64 id,char t,u64 v) { LitesList& l=getList(id);checkListType(l,t);if(l.values.size()>=10000000)fail("list is too large (limit: 10000000 items)");l.values.push_back(v); }
static void listInsert(u64 id,u64 iv,char t,u64 v) { LitesList& l=getList(id);checkListType(l,t);double d=N(iv);if(!std::isfinite(d)||d<0||d>(double)l.values.size()||std::floor(d)!=d)fail("insert index is outside the list");if(l.values.size()>=10000000)fail("list is too large (limit: 10000000 items)");l.values.insert(l.values.begin()+(size_t)d,v); }
static u64 listGet(u64 id,u64 iv,char t) { LitesList& l=getList(id);if(l.type!=t)fail("this list contains a different value type");return l.values[listIndex(l,iv)]; }
static void listSet(u64 id,u64 iv,char t,u64 v) { LitesList& l=getList(id);if(l.type!=t)fail("this list contains a different value type");l.values[listIndex(l,iv)]=v; }
F(rt_list_push_number) { listPush(a[0],'n',a[1]);return 0; }
F(rt_list_push_text) { listPush(a[0],'s',a[1]);return 0; }
F(rt_list_insert_number) { listInsert(a[0],a[1],'n',a[2]);return 0; }
F(rt_list_insert_text) { listInsert(a[0],a[1],'s',a[2]);return 0; }
F(rt_list_get_number) { return listGet(a[0],a[1],'n'); }
F(rt_list_get_text) { return listGet(a[0],a[1],'s'); }
F(rt_list_set_number) { listSet(a[0],a[1],'n',a[2]);return 0; }
F(rt_list_set_text) { listSet(a[0],a[1],'s',a[2]);return 0; }
F(rt_list_pop_number) { LitesList& l=getList(a[0]);if(l.type!='n')fail("this list does not contain numbers");if(l.values.empty())fail("cannot pop from an empty list");u64 v=l.values.back();l.values.pop_back();return v; }
F(rt_list_pop_text) { LitesList& l=getList(a[0]);if(l.type!='s')fail("this list does not contain text");if(l.values.empty())fail("cannot pop from an empty list");u64 v=l.values.back();l.values.pop_back();return v; }
F(rt_list_remove) { LitesList& l=getList(a[0]);size_t i=listIndex(l,a[1]);l.values.erase(l.values.begin()+i);return 0; }
F(rt_list_clear) { getList(a[0]).values.clear();return 0; }
F(rt_list_free) { u64 id=a[0];if(id==0||id>=listHandles.size()||!listHandles[id])fail("this list was never created, or was already freed");delete listHandles[id];listHandles[id]=nullptr;return 0; }
F(rt_list_clone) { const LitesList& source=getList(a[0]);u64 id=newList();*listHandles[id]=source;return id; }
F(rt_list_reverse) { LitesList& l=getList(a[0]);std::reverse(l.values.begin(),l.values.end());return 0; }
static bool listNumberContains(const LitesList& l,u64 v) { return std::find_if(l.values.begin(),l.values.end(),[&](u64 x){return N(x)==N(v);})!=l.values.end(); }
F(rt_list_contains_number) { const LitesList& l=getList(a[0]);if(l.type&&l.type!='n')fail("this list does not contain numbers");return B(listNumberContains(l,a[1])); }
F(rt_list_contains_text) { const LitesList& l=getList(a[0]);if(l.type&&l.type!='s')fail("this list does not contain text");return B(std::find_if(l.values.begin(),l.values.end(),[&](u64 x){return S(x)==S(a[1]);})!=l.values.end()); }
F(rt_list_contains_bool) { const LitesList& l=getList(a[0]);if(l.type&&l.type!='b')fail("this list does not contain booleans");return B(std::find_if(l.values.begin(),l.values.end(),[&](u64 x){return (N(x)!=0)==(N(a[1])!=0);})!=l.values.end()); }
F(rt_list_index_number) { const LitesList& l=getList(a[0]);if(l.type&&l.type!='n')fail("this list does not contain numbers");for(size_t i=0;i<l.values.size();++i)if(N(l.values[i])==N(a[1]))return V((double)i);return V(-1); }
F(rt_list_index_text) { const LitesList& l=getList(a[0]);if(l.type&&l.type!='s')fail("this list does not contain text");for(size_t i=0;i<l.values.size();++i)if(S(l.values[i])==S(a[1]))return V((double)i);return V(-1); }
F(rt_list_sort_number) {
    LitesList& l=getList(a[0]);if(l.type&&l.type!='n')fail("this list does not contain numbers");
    std::stable_sort(l.values.begin(),l.values.end(),[](u64 a,u64 b){double x=N(a),y=N(b);if(std::isnan(x))return false;if(std::isnan(y))return true;return x<y;});return 0;
}
F(rt_list_sort_text) {
    LitesList& l=getList(a[0]);if(l.type&&l.type!='s')fail("this list does not contain text");
    std::stable_sort(l.values.begin(),l.values.end(),[](u64 a,u64 b){return S(a)<S(b);});return 0;
}

F(rt_list_push_bool) { listPush(a[0],'b',a[1]);return 0; }
F(rt_list_get_bool) { return listGet(a[0],a[1],'b'); }
F(rt_list_set_bool) { listSet(a[0],a[1],'b',a[2]);return 0; }
F(rt_list_pop_bool) { LitesList& l=getList(a[0]);if(l.type!='b')fail("this list does not contain booleans");if(l.values.empty())fail("cannot pop from an empty list");u64 v=l.values.back();l.values.pop_back();return v; }
F(rt_text_split) {
    const std::string& source=S(a[0]); const std::string& separator=S(a[1]);
    if(separator.empty()) fail("text.split needs a non-empty separator");
    u64 id=newList(); LitesList& out=getList(id); out.type='s';
    size_t start=0, at=0;
    while((at=source.find(separator,start))!=std::string::npos) {
        if(out.values.size()>=10000000) fail("text.split produced too many parts");
        out.values.push_back(T(source.substr(start,at-start))); start=at+separator.size();
    }
    if(out.values.size()>=10000000) fail("text.split produced too many parts");
    out.values.push_back(T(source.substr(start)));
    return id;
}
F(rt_text_join) {
    const LitesList& list=getList(a[0]); if(list.type!='s'&&!list.values.empty()) fail("text.join needs a text list");
    const std::string& separator=S(a[1]); std::string out;
    size_t total=0; for(u64 value:list.values) { if(S(value).size()>(1u<<26)-total) fail("joined text is longer than 64 MB"); total+=S(value).size(); }
    if(list.values.size()>1) {
        size_t extra=separator.size()*(list.values.size()-1);
        if(extra>(1u<<26)-total) fail("joined text is longer than 64 MB");
        total+=extra;
    }
    out.reserve(total);
    for(size_t i=0;i<list.values.size();++i) { if(i) out+=separator; out+=S(list.values[i]); }
    return T(out);
}

F(rt_list_reserve) { LitesList& l=getList(a[0]);int n=I(a[1]);if(n<0||n>10000000)fail("list.reserve needs 0 to 10000000");l.values.reserve((size_t)n);return 0; }
F(rt_list_capacity) { return V((double)getList(a[0]).values.capacity()); }
// Bit operations use exact integers in the IEEE-754 safe-integer range.
static int64_t bitArgument(u64 v) { double d=N(v);if(!std::isfinite(d)||std::floor(d)!=d||d< -9007199254740991.0||d>9007199254740991.0)fail("bit operations need exact whole numbers between -9007199254740991 and 9007199254740991");return (int64_t)d; }
static u64 bitResult(int64_t v) { if(v< -9007199254740991LL||v>9007199254740991LL)fail("bitwise result is outside the exact integer range");return V((double)v); }
static int bitShift(u64 v) { int64_t n=bitArgument(v);if(n<0||n>52)fail("bit shift must be from 0 to 52");return (int)n; }
F(rt_bit_and) { return bitResult(bitArgument(a[0])&bitArgument(a[1])); }
F(rt_bit_or) { return bitResult(bitArgument(a[0])|bitArgument(a[1])); }
F(rt_bit_xor) { return bitResult(bitArgument(a[0])^bitArgument(a[1])); }
F(rt_bit_not) { return bitResult(~bitArgument(a[0])); }
F(rt_bit_shift_left) { return bitResult((int64_t)((uint64_t)bitArgument(a[0])<<bitShift(a[1]))); }
F(rt_bit_shift_right) { return bitResult(bitArgument(a[0])>>bitShift(a[1])); }
F(rt_bit_test) { return B((bitArgument(a[0])&bitArgument(a[1]))!=0); }
F(rt_list_text) {
    const LitesList& list = getList(a[0]);
    std::string out = "[";
    for (size_t i = 0; i < list.values.size(); ++i) {
        if (i) out += ", ";
        u64 value = list.values[i];
        if (list.type == 'n') {
            char number[64]; double d = N(value);
            if (d == std::floor(d) && std::fabs(d) < 1e15) std::snprintf(number, sizeof number, "%.0f", d);
            else std::snprintf(number, sizeof number, "%.10g", d);
            out += number;
        } else if (list.type == 's') {
            out.push_back('"');
            for (char c : S(value)) { if (c == '\\' || c == '"') out.push_back('\\'); if (c == '\n') out += "\\n"; else out.push_back(c); }
            out.push_back('"');
        } else if (list.type == 'b') {
            out += N(value) != 0 ? "true" : "false";
        } else {
            fail("cannot display this list value type");
        }
        if (out.size() > (1u << 26)) fail("list display text is longer than 64 MB");
    }
    out += "]";
    return T(out);
}
F(rt_expect) { if (N(a[0]) == 0) fail("expectation failed: %s", S(a[1]).c_str()); return 0; }

typedef u64 (*Fn)(const u64*);
#define X(n, f, a, r) f,
static Fn table[] = { BUILTINS(X) };
#undef X

// ---------- portable bytecode interpreter ----------
static void runBytecode(const std::string& code, std::vector<u64>& mem, unsigned globals, const std::vector<Fn>& full) {
    struct Frame { size_t returnPc; std::vector<u64> locals; };
    std::vector<Frame> frames;
    std::vector<u64> stack;
    size_t pc = 0;
    auto read8 = [&]() -> uint8_t {
        if (pc >= code.size()) fail("interpreter bytecode is damaged");
        return (uint8_t)code[pc++];
    };
    auto read32 = [&]() -> uint32_t {
        if (pc + 4 > code.size()) fail("interpreter bytecode is damaged");
        uint32_t value; memcpy(&value, code.data() + pc, 4); pc += 4; return value;
    };
    auto read64 = [&]() -> uint64_t {
        if (pc + 8 > code.size()) fail("interpreter bytecode is damaged");
        uint64_t value; memcpy(&value, code.data() + pc, 8); pc += 8; return value;
    };
    auto pop = [&]() -> u64 {
        if (stack.empty()) fail("interpreter stack underflow");
        u64 value = stack.back(); stack.pop_back(); return value;
    };
    auto call = [&](uint32_t index, uint32_t argc) {
        if (index >= full.size()) fail("interpreter called an unknown built-in");
        if (argc > stack.size()) fail("interpreter stack underflow in built-in call");
        std::vector<u64> args(argc);
        for (uint32_t i = argc; i > 0; --i) args[i - 1] = pop();
        stack.push_back(full[index](args.data()));
    };

    while (pc < code.size()) {
        const uint8_t instruction = read8();
        switch (instruction) {
        case LVM_HALT:
            return;
        case LVM_PUSH_IMM:
            stack.push_back(read64());
            break;
        case LVM_PUSH_STRING: {
            uint32_t index = read32();
            if ((uint64_t)globals + index >= mem.size()) fail("interpreter string index is invalid");
            stack.push_back(mem[globals + index]);
            break;
        }
        case LVM_LOAD: {
            uint8_t local = read8(); uint32_t slot = read32();
            if (local) {
                if (frames.empty() || slot >= frames.back().locals.size()) fail("interpreter local variable slot is invalid");
                stack.push_back(frames.back().locals[slot]);
            } else {
                if (slot >= globals) fail("interpreter global variable slot is invalid");
                stack.push_back(mem[slot]);
            }
            break;
        }
        case LVM_STORE: {
            uint8_t local = read8(); uint32_t slot = read32(); u64 value = pop();
            if (local) {
                if (frames.empty() || slot >= frames.back().locals.size()) fail("interpreter local variable slot is invalid");
                frames.back().locals[slot] = value;
            } else {
                if (slot >= globals) fail("interpreter global variable slot is invalid");
                mem[slot] = value;
            }
            break;
        }
        case LVM_CALL_BUILTIN: {
            uint32_t index = read32(), argc = read32();
            call(index, argc);
            break;
        }
        case LVM_CALL_USER: {
            uint32_t target = read32(), argc = read32(), localCount = read32();
            if (target >= code.size() || argc > stack.size() || localCount < argc)
                fail("interpreter function call metadata is invalid");
            if (frames.size() >= 5000) {
                if (full.size() > 1) full[1](nullptr);
                fail("interpreter call depth exceeded");
            }
            std::vector<u64> args(argc);
            for (uint32_t i = argc; i > 0; --i) args[i - 1] = pop();
            Frame frame; frame.returnPc = pc; frame.locals.assign(localCount, 0);
            for (uint32_t i = 0; i < argc; ++i) frame.locals[i] = args[i];
            frames.push_back(std::move(frame));
            if (G && globals > 1) G[1] = (u64)frames.size();
            pc = target;
            break;
        }
        case LVM_RETURN: {
            u64 result = pop();
            if (frames.empty()) fail("return reached outside an interpreter function");
            size_t returnPc = frames.back().returnPc;
            frames.pop_back();
            if (G && globals > 1) G[1] = (u64)frames.size();
            pc = returnPc;
            stack.push_back(result);
            break;
        }
        case LVM_POP:
            (void)pop();
            break;
        case LVM_NEG: {
            double value = N(pop());
            stack.push_back(V(-value));
            break;
        }
        case LVM_NOT: {
            double value = N(pop());
            stack.push_back(B(value == 0.0));
            break;
        }
        case LVM_ADD:
        case LVM_SUB:
        case LVM_MUL:
        case LVM_DIV: {
            double right = N(pop()), left = N(pop());
            if (instruction == LVM_DIV && right == 0.0) {
                if (!full.empty()) full[0](nullptr);
                fail("division by zero");
            }
            double result = instruction == LVM_ADD ? left + right :
                            instruction == LVM_SUB ? left - right :
                            instruction == LVM_MUL ? left * right : left / right;
            stack.push_back(V(result));
            break;
        }
        case LVM_MOD: {
            double right = N(pop()), left = N(pop());
            if (right == 0.0) fail("division by zero");
            stack.push_back(V(std::fmod(left, right)));
            break;
        }
        case LVM_COMPARE: {
            uint8_t type = read8(), comparison = read8();
            u64 rightRaw = pop(), leftRaw = pop();
            bool result = false;
            if (comparison == LVM_CMP_EQ || comparison == LVM_CMP_NE) {
                bool equal;
                if (type == 'n' || type == 'b') {
                    const double left = N(leftRaw), right = N(rightRaw);
                    // Match the current native backend's UCOMISD + SETE behavior,
                    // which treats unordered floating-point comparisons as equal.
                    equal = left == right || std::isnan(left) || std::isnan(right);
                } else equal = leftRaw == rightRaw;
                result = comparison == LVM_CMP_EQ ? equal : !equal;
            } else {
                double left = N(leftRaw), right = N(rightRaw);
                result = comparison == LVM_CMP_GT ? left > right :
                         comparison == LVM_CMP_LT ? left < right :
                         comparison == LVM_CMP_GE ? left >= right : left <= right;
            }
            stack.push_back(B(result));
            break;
        }
        case LVM_JUMP: {
            uint32_t target = read32();
            if (target >= code.size()) fail("interpreter jump target is invalid");
            pc = target;
            break;
        }
        case LVM_JUMP_IF_FALSE: {
            uint32_t target = read32(); double condition = N(pop());
            if (condition == 0.0) {
                if (target >= code.size()) fail("interpreter jump target is invalid");
                pc = target;
            }
            break;
        }
        case LVM_LINE:
            if (G) G[0] = (u64)read32();
            else (void)read32();
            break;
        case LVM_SWAP: {
            if (stack.size() < 2) fail("interpreter stack underflow");
            std::iter_swap(stack.end() - 1, stack.end() - 2);
            break;
        }
        case LVM_ROTATE3: {
            if (stack.size() < 3) fail("interpreter stack underflow");
            auto first = stack.end() - 3;
            u64 a = *first, b = *(first + 1), c = *(first + 2);
            *first = b; *(first + 1) = c; *(first + 2) = a;
            break;
        }
        default:
            fail("unknown interpreter bytecode instruction %u", (unsigned)instruction);
        }
    }
    fail("interpreter bytecode ended without a halt instruction");
}

// ---------- loader ----------
static std::string selfPath() {
    char p[4096] = {};
#ifdef _WIN32
    GetModuleFileNameA(0, p, sizeof p - 1);
#else
    if (readlink("/proc/self/exe", p, sizeof p - 1) < 0) return "";
#endif
    return p;
}
int main() {
    FILE* f = fopen(selfPath().c_str(), "rb");
    if (!f) fail("cannot read my own program file");
    char foot[16]; fseek(f, -16, SEEK_END); long end = ftell(f);
    if (fread(foot, 1, 16, f) != 16 || memcmp(foot + 8, "LITESAPP", 8)) fail("this is the bare Lites runtime; build a .li program with the lites command");
    u64 off; memcpy(&off, foot, 8); fseek(f, (long)off, SEEK_SET);
    std::vector<unsigned char> d(end - off);
    if (fread(d.data(), 1, d.size(), f) != d.size()) fail("program file is damaged");
    fclose(f);
    size_t p = 0;
    auto u32 = [&]() { if (p + 4 > d.size()) fail("program file is damaged"); uint32_t v; memcpy(&v, &d[p], 4); p += 4; return v; };
    auto str = [&]() { uint32_t n = u32(); if (p + n > d.size()) fail("program file is damaged"); std::string s((char*)&d[p], n); p += n; return s; };
    std::string code = str();
    uint32_t globals = u32(), nstr = u32();
    std::vector<u64> mem(globals + nstr + 1, 0);
    for (uint32_t i = 0; i < nstr; i++) mem[globals + i] = T(str());
    for (uint32_t i = 0, n = u32(); i < n; i++) files.push_back(str());
    // plugin table (library + exported function symbols)
    struct Plug { std::string lib; std::vector<std::string> syms; };
    std::vector<Plug> plugs;
    for (uint32_t i = 0, n = u32(); i < n; i++) {
        Plug pl; pl.lib = str();
        for (uint32_t j = 0, m = u32(); j < m; j++) pl.syms.push_back(str());
        plugs.push_back(std::move(pl));
    }
    guiApp = u32() != 0;
    std::string bytecode = p < d.size() ? str() : std::string(); // absent in older native-only apps
    if (p != d.size()) fail("program file has unexpected trailing data");
    if (const char* e = getenv("LITES_FRAMES")) maxFrames = atol(e);
    G = mem.data();

    // Build full call table: builtins + plugin functions (resolved at startup).
    std::vector<Fn> full(table, table + (sizeof table / sizeof table[0]));
    for (auto& pl : plugs) {
{   // shipped beside the program
            std::string self = selfPath();
            pl.lib = self.substr(0, self.find_last_of("/\\") + 1) + pl.lib;
        }
#ifdef _WIN32
        HMODULE lib = LoadLibraryA(pl.lib.c_str());
        if (!lib) fail("cannot load plugin library \"%s\"", pl.lib.c_str());
        for (auto& sym : pl.syms) {
            FARPROC fp = GetProcAddress(lib, sym.c_str());
            if (!fp) fail("plugin library \"%s\" is missing \"%s\"", pl.lib.c_str(), sym.c_str());
            full.push_back((Fn)(uintptr_t)fp);
        }
#else
        void* lib = dlopen(pl.lib.c_str(), RTLD_NOW);
        if (!lib) { const char* e = dlerror(); fail("cannot load plugin library \"%s\"%s%s", pl.lib.c_str(), e ? ": " : "", e ? e : ""); }
        for (auto& sym : pl.syms) {
            dlerror();
            void* fp = dlsym(lib, sym.c_str());
            const char* errm = dlerror();
            if (!fp || errm) fail("plugin library \"%s\" is missing \"%s\"", pl.lib.c_str(), sym.c_str());
            full.push_back((Fn)(uintptr_t)fp);
        }
#endif
    }
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    if (!bytecode.empty()) {
        runBytecode(bytecode, mem, globals, full);
    } else {
        if (code.empty()) fail("program contains neither native code nor interpreter bytecode");
#ifdef _WIN32
        void* m = VirtualAlloc(0, code.size(), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!m) fail("out of memory");
        memcpy(m, code.data(), code.size()); DWORD old;
        if (!VirtualProtect(m, code.size(), PAGE_EXECUTE_READ, &old)) fail("cannot make the program executable");
        FlushInstructionCache(GetCurrentProcess(), m, code.size());
#else
        void* m = mmap(0, code.size(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (m == MAP_FAILED) fail("out of memory");
        memcpy(m, code.data(), code.size());
        if (mprotect(m, code.size(), PROT_READ | PROT_EXEC)) fail("cannot make the program executable");
#endif
        ((void (*)(Fn*, u64*))m)(full.data(), G);
    }
    // a picture shown outside a game loop stays up until the window is closed
    while (winOpen && !usedGameLoop && !quitting) tick();
    if (!usedGameLoop) finishSounds();
    return 0;
}
