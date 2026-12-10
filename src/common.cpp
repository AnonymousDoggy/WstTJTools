#include "common.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cwctype>

namespace wt {

std::wstring widen(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring out((size_t)n, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &out[0], n);
    return out;
}

std::string narrow(const std::wstring& s) {
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string out((size_t)n, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &out[0], n, nullptr, nullptr);
    return out;
}

std::wstring trim(const std::wstring& s) {
    size_t b = 0, e = s.size();
    while (b < e && iswspace(s[b])) ++b;
    while (e > b && iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

bool iequals(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

std::wstring win32ErrorMessage(DWORD err) {
    wchar_t* buf = nullptr;
    DWORD len = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                   FORMAT_MESSAGE_IGNORE_INSERTS,
                               nullptr, err, 0, (LPWSTR)&buf, 0, nullptr);
    std::wstring msg;
    if (len && buf) {
        msg.assign(buf, len);
        while (!msg.empty() && (msg.back() == L'\r' || msg.back() == L'\n' || msg.back() == L' '))
            msg.pop_back();
    }
    if (buf) LocalFree(buf);
    if (msg.empty()) msg = L"错误码 " + std::to_wstring(err);
    return msg;
}

std::wstring joinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    std::wstring out = a;
    if (out.back() != L'\\' && out.back() != L'/') out += L'\\';
    size_t i = 0;
    while (i < b.size() && (b[i] == L'\\' || b[i] == L'/')) ++i;
    out += b.substr(i);
    return out;
}

std::wstring normalizeDir(std::wstring dir) {
    dir = trim(dir);
    if (dir.size() >= 2 && dir.front() == L'"' && dir.back() == L'"')
        dir = trim(dir.substr(1, dir.size() - 2));
    for (auto& c : dir)
        if (c == L'/') c = L'\\';
    while (dir.size() > 3 && dir.back() == L'\\') dir.pop_back();
    return dir;
}

std::wstring fileNameOf(const std::wstring& path) {
    size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? path : path.substr(p + 1);
}

std::wstring exeDir() {
    wchar_t buf[MAX_PATH * 2] = {0};
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    std::wstring path(buf, n);
    size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? L"." : path.substr(0, p);
}

bool dirExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool fileExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool ensureDirectory(const std::wstring& path) {
    if (path.empty()) return false;
    if (dirExists(path)) return true;
    // Create parent first.
    size_t p = path.find_last_of(L"\\/");
    if (p != std::wstring::npos && p > 2) {
        if (!ensureDirectory(path.substr(0, p))) return false;
    }
    return CreateDirectoryW(path.c_str(), nullptr) != 0 || GetLastError() == ERROR_ALREADY_EXISTS;
}

std::wstring currentSystemRoot() {
    wchar_t buf[MAX_PATH * 2] = {0};
    UINT n = GetWindowsDirectoryW(buf, (UINT)(sizeof(buf) / sizeof(buf[0])));
    if (n == 0) return L"C:\\Windows";
    return normalizeDir(std::wstring(buf, n));
}

std::wstring systemDriveOf(const std::wstring& winDir) {
    if (winDir.size() >= 2 && winDir[1] == L':') return winDir.substr(0, 2);
    wchar_t buf[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"SystemDrive", buf, (DWORD)(sizeof(buf) / sizeof(buf[0]))) > 0)
        return normalizeDir(buf);
    return L"C:";
}

std::vector<std::wstring> listDrives() {
    std::vector<std::wstring> drives;
    DWORD mask = GetLogicalDrives();
    for (wchar_t c = L'C'; c <= L'Z'; ++c) {
        if (!(mask & (1u << (c - L'A')))) continue;
        std::wstring root;
        root.push_back(c);
        root += L":\\";
        UINT type = GetDriveTypeW(root.c_str());
        if (type == DRIVE_FIXED || type == DRIVE_REMOVABLE) drives.push_back(root);
    }
    return drives;
}

std::vector<std::wstring> findWindowsDirs() {
    std::vector<std::wstring> result;
    const bool pe = isWinPE();
    const std::wstring current = currentSystemRoot();
    for (const auto& root : listDrives()) {
        std::wstring win = joinPath(root, L"Windows");
        if (!dirExists(win)) continue;
        if (pe && iequals(win, current)) continue;
        if (fileExists(joinPath(win, L"System32\\config\\SOFTWARE")) ||
            fileExists(joinPath(win, L"explorer.exe")))
            result.push_back(normalizeDir(win));
    }
    return result;
}

static std::wstring safeLoginIniValue(const wchar_t* key) {
    std::wstring ini = joinPath(exeDir(), L"SafeLogin0.ini");
    if (!fileExists(ini)) return std::wstring();
    wchar_t buf[256] = {0};
    GetPrivateProfileStringW(L"System", key, L"", buf, (DWORD)(sizeof(buf) / sizeof(buf[0])),
                             ini.c_str());
    return trim(buf);
}

std::wstring autoDetectWindowsDir() {
    std::wstring root = safeLoginIniValue(L"Root");
    if (!root.empty()) {
        std::wstring drive;
        if (root.size() == 1 && iswalpha(root[0]))
            drive = root + L":";
        else if (root.size() >= 2 && root[1] == L':')
            drive = root.substr(0, 2);
        if (!drive.empty()) {
            std::wstring win = drive + L"\\Windows";
            if (dirExists(win)) return win;
        }
    }

    if (!isWinPE()) return currentSystemRoot();

    auto dirs = findWindowsDirs();
    for (const auto& win : dirs) {
        std::wstring drive = systemDriveOf(win);
        if (dirExists(joinPath(drive, L"westone\\Eps")) ||
            dirExists(joinPath(drive, L"Program Files (x86)\\westone\\Eps")) ||
            dirExists(joinPath(drive, L"Program Files\\westone\\Eps")))
            return win;
    }
    if (!dirs.empty()) return dirs.front();

    std::wstring env;
    wchar_t buf[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"SystemDrive", buf, (DWORD)(sizeof(buf) / sizeof(buf[0]))) > 0) {
        env = normalizeDir(buf) + L"\\Windows";
        if (dirExists(env)) return env;
    }
    return currentSystemRoot();
}

bool isElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = sizeof(elevation);
    BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, size, &size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated != 0;
}

bool isWinPE() {
    HKEY key = nullptr;
    LONG r = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\MiniNT",
                           0, KEY_READ, &key);
    if (r == ERROR_SUCCESS) {
        RegCloseKey(key);
        return true;
    }
    return false;
}

bool is64BitOS() {
    BOOL wow64 = FALSE;
    if (IsWow64Process(GetCurrentProcess(), &wow64)) return wow64 != FALSE;
    return false;
}

bool enablePrivilege(const wchar_t* name) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return false;
    LUID luid{};
    bool ok = false;
    if (LookupPrivilegeValueW(nullptr, name, &luid)) {
        TOKEN_PRIVILEGES tp{};
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Luid = luid;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        ok = AdjustTokenPrivileges(token, FALSE, &tp, sizeof(tp), nullptr, nullptr) != 0 &&
             GetLastError() == ERROR_SUCCESS;
    }
    CloseHandle(token);
    return ok;
}

static HANDLE g_console = INVALID_HANDLE_VALUE;

bool attachConsole() {
    if (g_console != INVALID_HANDLE_VALUE) return true;
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        g_console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                                nullptr);
    }
    if (g_console == INVALID_HANDLE_VALUE) {
        HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
        if (h != nullptr && h != INVALID_HANDLE_VALUE) g_console = h;
    }
    return g_console != INVALID_HANDLE_VALUE;
}

static void consoleWrite(const std::wstring& s) {
    std::wstring line = s + L"\r\n";
    if (g_console == INVALID_HANDLE_VALUE) attachConsole();
    if (g_console == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    if (GetFileType(g_console) == FILE_TYPE_CHAR) {
        WriteConsoleW(g_console, line.c_str(), (DWORD)line.size(), &written, nullptr);
        return;
    }
    std::string bytes = narrow(line);
    if (!bytes.empty())
        WriteFile(g_console, bytes.data(), (DWORD)bytes.size(), &written, nullptr);
}

void conOut(const std::wstring& line) { consoleWrite(line); }

void conErr(const std::wstring& line) { consoleWrite(L"[错误] " + line); }

static REGSAM readSam(REGSAM sam) { return (sam & (KEY_WOW64_32KEY | KEY_WOW64_64KEY)) | KEY_READ; }
static REGSAM writeSam(REGSAM sam) { return (sam & (KEY_WOW64_32KEY | KEY_WOW64_64KEY)) | KEY_WRITE; }

bool regOpen(HKEY root, const std::wstring& sub, REGSAM sam, HKEY& out) {
    return RegOpenKeyExW(root, sub.c_str(), 0, readSam(sam), &out) == ERROR_SUCCESS;
}

bool regCreate(HKEY root, const std::wstring& sub, REGSAM sam, HKEY& out) {
    DWORD disp = 0;
    return RegCreateKeyExW(root, sub.c_str(), 0, nullptr, 0, writeSam(sam), nullptr, &out,
                           &disp) == ERROR_SUCCESS;
}

bool regKeyExists(HKEY root, const std::wstring& sub, REGSAM sam) {
    HKEY key = nullptr;
    if (!regOpen(root, sub, sam, key)) return false;
    RegCloseKey(key);
    return true;
}

bool regReadString(HKEY root, const std::wstring& sub, const std::wstring& value,
                   std::wstring& out, REGSAM sam, bool* exists) {
    out.clear();
    if (exists) *exists = false;
    HKEY key = nullptr;
    if (!regOpen(root, sub, sam, key)) return false;
    DWORD type = 0, bytes = 0;
    LONG r = RegQueryValueExW(key, value.c_str(), nullptr, &type, nullptr, &bytes);
    if (r != ERROR_SUCCESS) {
        RegCloseKey(key);
        return r == ERROR_FILE_NOT_FOUND;
    }
    if (exists) *exists = true;
    if (type != REG_SZ && type != REG_EXPAND_SZ) {
        RegCloseKey(key);
        return false;
    }
    std::vector<wchar_t> buf(bytes / sizeof(wchar_t) + 2, L'\0');
    r = RegQueryValueExW(key, value.c_str(), nullptr, &type, (BYTE*)buf.data(), &bytes);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS) return false;
    out.assign(buf.data());
    return true;
}

bool regWriteString(HKEY root, const std::wstring& sub, const std::wstring& value,
                    const std::wstring& data, REGSAM sam) {
    HKEY key = nullptr;
    if (!regCreate(root, sub, sam, key)) return false;
    LONG r = RegSetValueExW(key, value.c_str(), 0, REG_SZ, (const BYTE*)data.c_str(),
                            (DWORD)((data.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

bool regReadMultiSz(HKEY root, const std::wstring& sub, const std::wstring& value,
                    std::vector<std::wstring>& out, bool& exists, REGSAM sam) {
    out.clear();
    exists = false;
    HKEY key = nullptr;
    if (!regOpen(root, sub, sam, key)) return false;
    DWORD type = 0, bytes = 0;
    LONG r = RegQueryValueExW(key, value.c_str(), nullptr, &type, nullptr, &bytes);
    if (r != ERROR_SUCCESS) {
        RegCloseKey(key);
        return r == ERROR_FILE_NOT_FOUND;
    }
    exists = true;
    std::vector<wchar_t> buf(bytes / sizeof(wchar_t) + 2, L'\0');
    r = RegQueryValueExW(key, value.c_str(), nullptr, &type, (BYTE*)buf.data(), &bytes);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS) return false;

    if (type == REG_SZ || type == REG_EXPAND_SZ) {
        if (buf[0] != L'\0') out.push_back(buf.data());
        return true;
    }
    if (type != REG_MULTI_SZ) return false;

    const wchar_t* p = buf.data();
    const wchar_t* end = buf.data() + buf.size();
    while (p < end && *p != L'\0') {
        size_t len = wcslen(p);
        out.emplace_back(p, len);
        p += len + 1;
    }
    return true;
}

bool regWriteMultiSz(HKEY root, const std::wstring& sub, const std::wstring& value,
                     const std::vector<std::wstring>& data, REGSAM sam) {
    std::vector<wchar_t> buf;
    for (const auto& s : data) {
        if (s.empty()) continue;
        buf.insert(buf.end(), s.begin(), s.end());
        buf.push_back(L'\0');
    }
    buf.push_back(L'\0'); // final extra terminator
    HKEY key = nullptr;
    if (!regCreate(root, sub, sam, key)) return false;
    LONG r = RegSetValueExW(key, value.c_str(), 0, REG_MULTI_SZ, (const BYTE*)buf.data(),
                            (DWORD)(buf.size() * sizeof(wchar_t)));
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

static bool deleteKeyRecursive(HKEY root, const std::wstring& sub, REGSAM sam) {
    HKEY key = nullptr;
    if (!regOpen(root, sub, sam, key)) {
        DWORD err = GetLastError();
        return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND;
    }

    std::vector<std::wstring> children;
    DWORD index = 0;
    for (;;) {
        wchar_t name[512];
        DWORD len = (DWORD)(sizeof(name) / sizeof(name[0]));
        LONG r = RegEnumKeyExW(key, index, name, &len, nullptr, nullptr, nullptr, nullptr);
        if (r != ERROR_SUCCESS) break;
        children.emplace_back(name, len);
        ++index;
    }
    RegCloseKey(key);

    for (const auto& child : children) {
        if (!deleteKeyRecursive(root, sub + L"\\" + child, sam)) return false;
    }

    if (sam == 0) {
        LONG r = RegDeleteKeyW(root, sub.c_str());
        return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND;
    }
    LONG r = RegDeleteKeyExW(root, sub.c_str(), sam, 0);
    return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND;
}

bool regDeleteTree(HKEY root, const std::wstring& sub, REGSAM sam) {
    return deleteKeyRecursive(root, sub, sam);
}

OfflineHive::~OfflineHive() { unload(); }

bool OfflineHive::load(const std::wstring& winDir, std::wstring& err) {
    unload();
    std::wstring hive = joinPath(winDir, L"System32\\config\\SOFTWARE");
    if (!fileExists(hive)) {
        err = L"未找到离线注册表文件: " + hive;
        return false;
    }
    enablePrivilege(L"SeBackupPrivilege");
    enablePrivilege(L"SeRestorePrivilege");
    keyName_ = L"WstTJToolsOffline_" + std::to_wstring(GetCurrentProcessId());
    LONG r = RegLoadKeyW(HKEY_LOCAL_MACHINE, keyName_.c_str(), hive.c_str());
    if (r != ERROR_SUCCESS) {
        err = L"加载离线注册表失败: " + win32ErrorMessage((DWORD)r);
        err += L"\n请确认目标系统未在运行，且本工具具有管理员权限。";
        keyName_.clear();
        return false;
    }
    prefix_ = keyName_ + L"\\SOFTWARE";
    loaded_ = true;
    return true;
}

void OfflineHive::unload() {
    if (!loaded_) return;
    enablePrivilege(L"SeBackupPrivilege");
    enablePrivilege(L"SeRestorePrivilege");
    RegUnLoadKeyW(HKEY_LOCAL_MACHINE, keyName_.c_str());
    loaded_ = false;
    prefix_.clear();
    keyName_.clear();
}

static bool fileExistsNoThrow(const std::wstring& p) { return fileExists(p); }

std::wstring resolveDatabasePath(const std::wstring& input) {
    std::wstring path = normalizeDir(input);
    if (path.empty()) return path;

    if (dirExists(path)) {
        const wchar_t* relatives[] = {
            L"wsttjtools.db",
            L"data\\wsttjtools.db",
            L"share\\data\\wsttjtools.db",
            L"Eps\\share\\data\\wsttjtools.db",
        };
        for (const auto* relative : relatives) {
            std::wstring candidate = joinPath(path, relative);
            if (fileExists(candidate)) return candidate;
        }
        return joinPath(path, L"share\\data\\wsttjtools.db");
    }
    return path;
}

std::wstring findDatabasePath(const std::wstring& hint) {
    std::vector<std::wstring> candidates;
    auto add = [&](std::wstring p) {
        if (p.empty()) return;
        p = normalizeDir(p);
        if (std::find(candidates.begin(), candidates.end(), p) == candidates.end())
            candidates.push_back(p);
    };

    if (!hint.empty()) {
        std::wstring h = normalizeDir(hint);
        add(h);
        if (!iequals(fileNameOf(h), L"wsttjtools.db"))
            add(joinPath(h, L"share\\data\\wsttjtools.db"));
    }

    wchar_t envBuf[MAX_PATH * 2] = {0};
    DWORD n = GetEnvironmentVariableW(L"WSTTJT_DB", envBuf,
                                     (DWORD)(sizeof(envBuf) / sizeof(envBuf[0])));
    if (n > 0) add(normalizeDir(envBuf));

    add(joinPath(exeDir(), L"wsttjtools.db"));

    std::vector<std::wstring> progDirs;
    const wchar_t* envNames[] = {L"ProgramFiles(x86)", L"ProgramFiles"};
    for (auto name : envNames) {
        n = GetEnvironmentVariableW(name, envBuf, (DWORD)(sizeof(envBuf) / sizeof(envBuf[0])));
        if (n > 0) progDirs.push_back(normalizeDir(envBuf));
    }

    std::vector<std::wstring> roots;
    for (const auto& pd : progDirs) add(joinPath(pd, L"westone\\Eps\\share\\data\\wsttjtools.db"));

    std::wstring sysDrive = systemDriveOf(currentSystemRoot());
    add(joinPath(sysDrive, L"westone\\Eps\\share\\data\\wsttjtools.db"));

    // Install path from suite registry keys (both views).
    REGSAM views[] = {0, KEY_WOW64_64KEY};
    const wchar_t* valueNames[] = {L"InstallPath", L"InstallDir", L"InstallLocation",
                                   L"Path", L"Home", L"Root"};
    for (REGSAM sam : views) {
        for (auto vn : valueNames) {
            std::wstring install;
            if (regReadString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\westone\\eps", vn, install, sam)) {
                std::wstring dir = normalizeDir(install);
                add(joinPath(dir, L"share\\data\\wsttjtools.db"));
                add(joinPath(dir, L"Eps\\share\\data\\wsttjtools.db"));
                add(joinPath(dir, L"westone\\Eps\\share\\data\\wsttjtools.db"));
            }
        }
    }

    for (const auto& root : listDrives()) {
        add(joinPath(root, L"westone\\Eps\\share\\data\\wsttjtools.db"));
        add(joinPath(root, L"Program Files (x86)\\westone\\Eps\\share\\data\\wsttjtools.db"));
        add(joinPath(root, L"Program Files\\westone\\Eps\\share\\data\\wsttjtools.db"));
    }

    for (const auto& p : candidates) {
        if (fileExistsNoThrow(p)) return p;
    }
    return std::wstring();
}

} // namespace wt
