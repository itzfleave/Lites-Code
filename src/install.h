// lites install / uninstall: per-user, no administrator rights needed.
#ifdef _WIN32
#include <shellapi.h>

static std::wstring installDir() {
    const wchar_t* base = _wgetenv(L"LOCALAPPDATA");
    if (!base) throw std::runtime_error("error: LOCALAPPDATA is not set");
    return std::wstring(base) + L"\\Lites\\bin";
}

// Adds or removes our folder in the user's PATH without touching other entries.
static void editPath(const std::wstring& dir, bool add) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Environment", 0, 0, 0, KEY_READ | KEY_WRITE, 0, &k, 0)) throw std::runtime_error("error: cannot open the registry");
    DWORD type = REG_EXPAND_SZ, size = 0;
    LONG q = RegQueryValueExW(k, L"Path", 0, &type, 0, &size);
    if (q != ERROR_SUCCESS && q != ERROR_FILE_NOT_FOUND) { RegCloseKey(k); throw std::runtime_error("error: cannot read your PATH; nothing was changed"); }
    std::wstring old(size / 2 + 1, L'\0');
    if (q == ERROR_SUCCESS && RegQueryValueExW(k, L"Path", 0, &type, (BYTE*)old.data(), &size)) { RegCloseKey(k); throw std::runtime_error("error: cannot read your PATH; nothing was changed"); }
    old.resize(wcslen(old.c_str()));
    std::wstring out; size_t at = 0;
    while (at <= old.size()) {
        size_t end = old.find(L';', at); if (end == std::wstring::npos) end = old.size();
        std::wstring part = old.substr(at, end - at); at = end + 1;
        if (part.empty() || !_wcsicmp(part.c_str(), dir.c_str())) continue;
        out += (out.empty() ? L"" : L";") + part;
    }
    if (add) out += (out.empty() ? L"" : L";") + dir;
    if (q == ERROR_FILE_NOT_FOUND) type = REG_EXPAND_SZ;
    LONG w = RegSetValueExW(k, L"Path", 0, type, (const BYTE*)out.c_str(), (DWORD)((out.size() + 1) * 2));
    RegCloseKey(k);
    if (w) throw std::runtime_error("error: could not update your PATH");
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"Environment", SMTO_ABORTIFHUNG, 3000, 0);
}

static void setRegistryDefault(const std::wstring& subkey, const std::wstring& value) {
    HKEY key;
    LONG q = RegCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, 0, 0, KEY_SET_VALUE, 0, &key, 0);
    if (q) throw std::runtime_error("error: cannot register the .li file type");
    q = RegSetValueExW(key, L"", 0, REG_SZ, (const BYTE*)value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    if (q) throw std::runtime_error("error: cannot register the .li file type");
}

static std::wstring registryDefault(const std::wstring& subkey) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, KEY_QUERY_VALUE, &key)) return L"";
    DWORD type = 0, bytes = 0;
    LONG q = RegQueryValueExW(key, L"", 0, &type, 0, &bytes);
    if (q || (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < sizeof(wchar_t)) { RegCloseKey(key); return L""; }
    std::wstring value(bytes / sizeof(wchar_t), L'\0');
    q = RegQueryValueExW(key, L"", 0, &type, (BYTE*)value.data(), &bytes);
    RegCloseKey(key);
    if (q) return L"";
    value.resize(wcslen(value.c_str()));
    return value;
}

// A .li file opens in Studio, and its icon is extracted from the installed EXE.
static void registerLiAssociation(const std::wstring& exe) {
    const std::wstring quotedExe = L"\"" + exe + L"\"";
    setRegistryDefault(L"Software\\Classes\\Lites.SourceFile", L"Lites source file");
    setRegistryDefault(L"Software\\Classes\\Lites.SourceFile\\DefaultIcon", quotedExe + L",0");
    setRegistryDefault(L"Software\\Classes\\Lites.SourceFile\\shell\\open\\command", quotedExe + L" studio \"%1\"");
    // Set the extension last so it is not associated until the class is ready.
    setRegistryDefault(L"Software\\Classes\\.li", L"Lites.SourceFile");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);
}

static void unregisterLiAssociation(const std::wstring& exe) {
    const std::wstring quotedExe = L"\"" + exe + L"\"";
    if (registryDefault(L"Software\\Classes\\.li") != L"Lites.SourceFile") return;
    if (registryDefault(L"Software\\Classes\\Lites.SourceFile\\DefaultIcon") != quotedExe + L",0") return;

    // Only remove the association if it still points to this Lites installation.
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\Lites.SourceFile");
    HKEY key;
    if (!RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\.li", 0, KEY_SET_VALUE, &key)) {
        RegDeleteValueW(key, L"");
        RegCloseKey(key);
        RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\.li");
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);
}

static int install() {
    std::wstring dir = installDir(), exe = dir + L"\\lites.exe";
    wchar_t self[4096]; GetModuleFileNameW(0, self, 4096);
    fs::create_directories(dir);
    if (_wcsicmp(self, exe.c_str()) && !CopyFileW(self, exe.c_str(), FALSE)) throw std::runtime_error("error: could not copy lites.exe (close other Lites windows and try again)");
    editPath(dir, true);
    registerLiAssociation(exe);
    printf("Installed. Open a NEW command prompt and type:  lites help\n");
    printf("Windows .li files now use the Lites icon and open in Lites Studio.\n");
    return 0;
}

static int uninstall() {
    std::wstring dir = installDir();
    editPath(dir, false);
    unregisterLiAssociation(dir + L"\\lites.exe");
    printf("Removed from PATH and unregistered the Lites .li file association.\n");
    printf("You can now delete the folder %%LOCALAPPDATA%%\\Lites\n");
    return 0;
}
#else
static fs::path installPath() {
    const char* h = getenv("HOME");
    if (!h) throw std::runtime_error("error: HOME is not set");
    return fs::path(h) / ".local/bin/lites";
}
static int install() {
    fs::create_directories(installPath().parent_path());
    fs::path self = fs::read_symlink("/proc/self/exe");
    if (!fs::exists(installPath()) || !fs::equivalent(self, installPath())) fs::copy_file(self, installPath(), fs::copy_options::overwrite_existing);
    printf("Installed to %s (make sure that folder is on your PATH).\n", installPath().string().c_str());
    return 0;
}
static int uninstall() { fs::remove(installPath()); puts("Removed."); return 0; }
#endif
