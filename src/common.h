#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <string>
#include <vector>

namespace wt {

std::wstring widen(const std::string& s);
std::string narrow(const std::wstring& s);
std::wstring trim(const std::wstring& s);
std::wstring lower(std::wstring s);
bool iequals(const std::wstring& a, const std::wstring& b);
std::wstring win32ErrorMessage(DWORD err = GetLastError());

std::wstring joinPath(const std::wstring& a, const std::wstring& b);
std::wstring normalizeDir(std::wstring dir);
std::wstring fileNameOf(const std::wstring& path);
std::wstring exeDir();

bool dirExists(const std::wstring& path);
bool fileExists(const std::wstring& path);
bool ensureDirectory(const std::wstring& path);

std::wstring currentSystemRoot();
std::wstring systemDriveOf(const std::wstring& winDir);
std::vector<std::wstring> listDrives();
std::vector<std::wstring> findWindowsDirs();
std::wstring autoDetectWindowsDir();

// WinPE / OS helpers
bool isElevated();
bool isWinPE();
bool is64BitOS();
bool enablePrivilege(const wchar_t* name);

// Console output (silent CLI)
bool attachConsole();
void conOut(const std::wstring& line);
void conErr(const std::wstring& line);

// Registry helpers. `sam` may contain KEY_WOW64_32KEY / KEY_WOW64_64KEY.
bool regOpen(HKEY root, const std::wstring& sub, REGSAM sam, HKEY& out);
bool regCreate(HKEY root, const std::wstring& sub, REGSAM sam, HKEY& out);
bool regKeyExists(HKEY root, const std::wstring& sub, REGSAM sam = 0);
bool regReadString(HKEY root, const std::wstring& sub, const std::wstring& value,
                   std::wstring& out, REGSAM sam = 0, bool* exists = nullptr);
bool regWriteString(HKEY root, const std::wstring& sub, const std::wstring& value,
                    const std::wstring& data, REGSAM sam = 0);
bool regReadMultiSz(HKEY root, const std::wstring& sub, const std::wstring& value,
                    std::vector<std::wstring>& out, bool& exists, REGSAM sam = 0);
bool regWriteMultiSz(HKEY root, const std::wstring& sub, const std::wstring& value,
                     const std::vector<std::wstring>& data, REGSAM sam = 0);
bool regDeleteTree(HKEY root, const std::wstring& sub, REGSAM sam = 0);

// Temporarily mounts an offline Windows SOFTWARE hive under HKLM.
class OfflineHive {
public:
    OfflineHive() = default;
    ~OfflineHive();
    OfflineHive(const OfflineHive&) = delete;
    OfflineHive& operator=(const OfflineHive&) = delete;

    bool load(const std::wstring& winDir, std::wstring& err);
    void unload();
    bool loaded() const { return loaded_; }
    const std::wstring& prefix() const { return prefix_; }

private:
    bool loaded_ = false;
    std::wstring keyName_;
    std::wstring prefix_;
};

// Locate ...\westone\Eps\share\data\wsttjtools.db
std::wstring findDatabasePath(const std::wstring& hint = L"");

// Accepts a .db file path or a directory (install dir / share\data / Eps dir)
// and resolves it to the database file path.
std::wstring resolveDatabasePath(const std::wstring& input);

} // namespace wt
