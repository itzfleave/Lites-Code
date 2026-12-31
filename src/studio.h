// Lites Studio: a small editor with Check / Run / Build buttons (plain Win32).
#include "install_decl.h"
static HWND sWin, sEdit, sOut;
static string sFile;
static bool sDirty, sLoading;
enum { ID_NEW = 100, ID_OPEN, ID_SAVE, ID_CHECK, ID_RUN, ID_BUILD, ID_INSTALL, ID_EDIT = 200 };

static std::wstring wide(const string& s) { int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, 0, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n); w.resize(n - 1); return w; }
static string narrow(const std::wstring& w) { int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, 0, 0, 0, 0); string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, 0, 0); s.resize(n - 1); return s; }
static void say(const string& s) { SetWindowTextW(sOut, wide(s).c_str()); }
static void retitle() { SetWindowTextW(sWin, wide("Lites Studio - " + (sFile.empty() ? string("untitled") : sFile) + (sDirty ? " *" : "")).c_str()); }
static void setText(const string& s) {
    string t; for (char c : s) { if (c == '\r') continue; if (c == '\n') t += '\r'; t += c; }
    sLoading = true; SetWindowTextW(sEdit, wide(t).c_str()); sLoading = false; sDirty = false; retitle();
}
static bool dialog(bool saving, string& path) {
    wchar_t buf[4096] = L"";
    OPENFILENAMEW o = {}; o.lStructSize = sizeof o; o.hwndOwner = sWin; o.lpstrFilter = L"Lites source (*.li)\0*.li\0";
    o.lpstrFile = buf; o.nMaxFile = 4096; o.lpstrDefExt = L"li";
    o.Flags = OFN_NOCHANGEDIR | (saving ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (!(saving ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o))) return false;
    path = narrow(buf); return true;
}
static bool save() {
    if (sFile.empty()) { string p; if (!dialog(true, p)) return false; sFile = p; }
    int n = GetWindowTextLengthW(sEdit); std::wstring w(n + 1, 0); GetWindowTextW(sEdit, w.data(), n + 1); w.resize(n);
    writeFile(wide(sFile), narrow(w)); sDirty = false; retitle(); return true;
}
static bool keepChanges() {          // false = cancel the action
    if (!sDirty) return true;
    int r = MessageBoxW(sWin, L"Save your changes?", L"Lites Studio", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return false;
    return r == IDNO || save();
}
static void openPath(const string& p) {
    FILE* f = _wfopen(wide(p).c_str(), L"rb");
    if (!f) { say("Cannot open " + p); return; }
    string s; char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f))) s.append(b, n); fclose(f);
    sFile = p; setText(s); say("Opened " + p);
}
static void command(int id) {
    try {
        if (id == ID_NEW) { if (keepChanges()) { sFile.clear(); setText("show.txt (\"Hello World\");\n"); say(""); } }
        else if (id == ID_OPEN) { string p; if (keepChanges() && dialog(false, p)) openPath(p); }
        else if (id == ID_SAVE) save();
        else if (id == ID_INSTALL) { install(); say("Installed. Open a NEW Command Prompt and type: lites help"); }
        else if (id == ID_CHECK) { if (save()) { compileFile(fs::absolute(sFile).string(), true); say("No errors."); } }
        else if (id == ID_RUN || id == ID_BUILD) {
            if (!save()) return;
            fs::path src = fs::absolute(sFile);
            Options o; o.source = src.string(); o.output = (src.parent_path() / "build" / (src.stem().string() + ".exe")).string();
            bool gui = compileFile(o.source, true).usesWindow;
            fs::path exe = build(o);
            if (id == ID_BUILD) { say("Built " + exe.string()); return; }
            string cmd = gui ? "\"" + exe.string() + "\"" : "cmd.exe /s /k \"\"" + exe.string() + "\"\"";
            STARTUPINFOA si = {sizeof si}; PROCESS_INFORMATION pi;
            if (!CreateProcessA(0, cmd.data(), 0, 0, FALSE, gui ? 0 : CREATE_NEW_CONSOLE, 0, src.parent_path().string().c_str(), &si, &pi)) throw std::runtime_error("error: cannot start the program");
            CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
            say("Running " + exe.string());
        }
    } catch (const std::exception& e) { say(e.what()); }
}
static LRESULT CALLBACK studioProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COMMAND) {
        if (LOWORD(w) == ID_EDIT && HIWORD(w) == EN_CHANGE && !sLoading && !sDirty) { sDirty = true; retitle(); }
        else if (LOWORD(w) >= ID_NEW && LOWORD(w) <= ID_INSTALL) command(LOWORD(w));
        return 0;
    }
    if (m == WM_SIZE) {
        int W = LOWORD(l), H = HIWORD(l), out = 130;
        MoveWindow(sEdit, 0, 40, W, H - 40 - out, TRUE);
        MoveWindow(sOut, 0, H - out, W, out, TRUE);
        return 0;
    }
    if (m == WM_CLOSE) { try { if (keepChanges()) DestroyWindow(h); } catch (const std::exception& e) { say(e.what()); } return 0; }
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(h, m, w, l);
}
static int studio(const string& open) {
    WNDCLASSW wc = {}; wc.lpfnWndProc = studioProc; wc.hInstance = GetModuleHandle(0); wc.lpszClassName = L"LitesStudio";
    wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); RegisterClassW(&wc);
    sWin = CreateWindowW(L"LitesStudio", L"Lites Studio", WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 900, 640, 0, 0, wc.hInstance, 0);
    HFONT ui = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT mono = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
    const wchar_t* names[] = {L"New", L"Open", L"Save", L"Check", L"Run", L"Build app", L"Install commands"};
    for (int i = 0, x = 6; i < 7; i++) {
        int width = i == 6 ? 130 : 80;
        HWND b = CreateWindowW(L"BUTTON", names[i], WS_CHILD | WS_VISIBLE, x, 6, width, 28, sWin, (HMENU)(INT_PTR)(ID_NEW + i), wc.hInstance, 0);
        SendMessageW(b, WM_SETFONT, (WPARAM)ui, 0); x += width + 6;
    }
    DWORD style = WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | WS_VSCROLL | WS_HSCROLL | ES_AUTOVSCROLL | ES_AUTOHSCROLL;
    sEdit = CreateWindowW(L"EDIT", L"", style, 0, 0, 0, 0, sWin, (HMENU)ID_EDIT, wc.hInstance, 0);
    sOut = CreateWindowW(L"EDIT", L"", style | ES_READONLY, 0, 0, 0, 0, sWin, 0, wc.hInstance, 0);
    SendMessageW(sEdit, WM_SETFONT, (WPARAM)mono, 0); SendMessageW(sOut, WM_SETFONT, (WPARAM)mono, 0);
    SendMessageW(sEdit, EM_SETLIMITTEXT, 0, 0);
    UINT tab = 16; SendMessageW(sEdit, EM_SETTABSTOPS, 1, (LPARAM)&tab);
    RECT r; GetClientRect(sWin, &r); SendMessageW(sWin, WM_SIZE, 0, MAKELPARAM(r.right, r.bottom));
    if (!open.empty()) openPath(open); else { setText("show.txt (\"Hello World\");\n"); }
    SetFocus(sEdit);
    MSG msg;
    while (GetMessageW(&msg, 0, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && GetKeyState(VK_CONTROL) < 0 && msg.wParam == 'S') { command(ID_SAVE); continue; }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F5) { command(ID_RUN); continue; }
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    return 0;
}
