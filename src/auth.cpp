#include "auth.h"

#include "common.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {

const wchar_t* kWstProvider = L"{FF032558-38DA-4472-B969-31A636B7E5C7}";
const wchar_t* kLegacyFallback = L"{6f45dc1e-5384-457a-bc13-2cd81b0d28ed}";
const wchar_t* kWin10Fallback = L"{60b78e88-ead8-445c-9cfd-0b87f74ea6cd}";
const wchar_t* kResetGuid = L"{8841d728-1a76-4682-bb6f-a9ea53b4b3ba}";

const wchar_t* kCpPath =
    L"Microsoft\\Windows\\CurrentVersion\\Authentication\\Credential Providers";

const wchar_t* kLegacyConflicts[] = {
    L"{6f45dc1e-5384-457a-bc13-2cd81b0d28ed}",
    L"{8bf9a910-a8ff-457f-999f-a5ca10b4a885}",
    L"{94596c7e-3744-41ce-893e-bbf09122f76a}",
};

const wchar_t* kWin10Conflicts[] = {
    L"{94596c7e-3744-41ce-893e-bbf09122f76a}",
    L"{60b78e88-ead8-445c-9cfd-0b87f74ea6cd}",
    L"{8FD7E19C-3BF7-489B-A72C-846AB3678C96}",
};

struct View {
    REGSAM sam = 0;
    bool wow32 = false;
    std::wstring base;
};

struct Context {
    std::wstring winDir;
    bool offline = false;
    bool mountedLive = false;
    bool target64 = false;
    bool win10 = true;
    std::wstring osName;
    std::wstring softwareRoot;
    wt::OfflineHive hive;
    std::vector<View> views;
};

void appendLog(std::wstring& log, const std::wstring& line) {
    if (!log.empty()) log += L"\n";
    log += line;
}

void appendOk(std::wstring& log, const std::wstring& line) { appendLog(log, L"[OK] " + line); }
void appendErr(std::wstring& log, const std::wstring& line) {
    appendLog(log, L"[失败] " + line);
}

std::wstring providerKey(const Context& ctx, const View& view, const wchar_t* guid) {
    (void)ctx;
    return view.base + L"\\" + guid;
}

std::wstring viewLabel(const Context& ctx, const View& view) {
    if (!ctx.target64) return L"32 位注册表视图";
    return view.wow32 ? L"32 位注册表视图" : L"64 位注册表视图";
}

bool writeProviderValue(const Context& ctx, const View& view, const wchar_t* guid,
                        const std::wstring& value, std::wstring& log) {
    const std::wstring key = providerKey(ctx, view, guid);
    if (!wt::regWriteString(HKEY_LOCAL_MACHINE, key, L"", value, view.sam)) {
        appendErr(log, L"写入凭据提供程序失败: " + key + L"（" + wt::win32ErrorMessage() + L"）");
        return false;
    }
    appendOk(log, L"写入凭据提供程序: " + key);
    return true;
}

bool deleteProvider(const Context& ctx, const View& view, const wchar_t* guid,
                    std::wstring& log) {
    const std::wstring key = providerKey(ctx, view, guid);
    const bool existed = wt::regKeyExists(HKEY_LOCAL_MACHINE, key, view.sam);
    if (!wt::regDeleteTree(HKEY_LOCAL_MACHINE, key, view.sam)) {
        appendErr(log, L"删除凭据提供程序失败: " + key);
        return false;
    }
    appendLog(log, std::wstring(existed ? L"[OK] 已删除凭据提供程序: " : L"[--] 凭据提供程序不存在: ") + key);
    return true;
}

bool readDwordValue(HKEY root, const std::wstring& sub, const wchar_t* name, REGSAM sam,
                    DWORD& out) {
    HKEY key = nullptr;
    if (!wt::regOpen(root, sub, sam, key)) return false;
    DWORD type = 0;
    DWORD data = 0;
    DWORD size = sizeof(data);
    const LONG rc =
        RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<LPBYTE>(&data), &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || type != REG_DWORD || size != sizeof(data)) return false;
    out = data;
    return true;
}

std::wstring readLiveOsVersion(const Context& ctx, bool& win10, std::wstring& osName) {
    const std::wstring sub = ctx.softwareRoot + L"\\Microsoft\\Windows NT\\CurrentVersion";
    const REGSAM sam = ctx.offline ? 0 : (ctx.target64 ? KEY_WOW64_64KEY : 0);

    std::wstring version;
    std::wstring build;
    std::wstring product;
    bool exists = false;
    wt::regReadString(HKEY_LOCAL_MACHINE, sub, L"CurrentVersion", version, sam, &exists);
    wt::regReadString(HKEY_LOCAL_MACHINE, sub, L"CurrentBuildNumber", build, sam);
    wt::regReadString(HKEY_LOCAL_MACHINE, sub, L"ProductName", product, sam);

    int major = 0, minor = 0;
    std::wstring versionText;
    DWORD majorValue = 0;
    DWORD minorValue = 0;
    if (readDwordValue(HKEY_LOCAL_MACHINE, sub, L"CurrentMajorVersionNumber", sam, majorValue)) {
        // Windows 10/11 的 CurrentVersion 字符串仍固定为 6.3，真实版本以 DWORD 为准
        major = static_cast<int>(majorValue);
        if (readDwordValue(HKEY_LOCAL_MACHINE, sub, L"CurrentMinorVersionNumber", sam, minorValue))
            minor = static_cast<int>(minorValue);
        versionText = std::to_wstring(major) + L"." + std::to_wstring(minor);
        if (!build.empty()) versionText += L"." + build;
    } else {
        if (!version.empty()) swscanf(version.c_str(), L"%d.%d", &major, &minor);
        versionText = version;
    }
    win10 = major >= 10;
    if (win10)
        osName = L"Windows 10 / 11";
    else if (major == 6 && minor == 1)
        osName = L"Windows 7";
    else if (major == 6 && (minor == 2 || minor == 3))
        osName = L"Windows 8 / 8.1";
    else if (!product.empty())
        osName = product;
    else
        osName = L"未知系统";
    return versionText;
}

bool prepare(const AuthOptions& options, Context& ctx, std::wstring& err) {
    ctx.winDir = wt::normalizeDir(options.windowsDir.empty() ? wt::autoDetectWindowsDir()
                                                            : options.windowsDir);
    if (ctx.winDir.empty() || !wt::dirExists(ctx.winDir) ||
        !wt::dirExists(wt::joinPath(ctx.winDir, L"System32"))) {
        err = L"目标 Windows 目录无效: " + ctx.winDir;
        return false;
    }

    ctx.offline = !wt::iequals(ctx.winDir, wt::currentSystemRoot());
    if (ctx.offline) {
        // Some WinPE maintenance environments mount the offline system hive as the
        // live HKLM\SOFTWARE. If the suite configuration is already visible there,
        // use it directly instead of loading the hive file again.
        const bool suiteVisible =
            wt::regKeyExists(HKEY_LOCAL_MACHINE, L"SOFTWARE\\westone\\eps",
                             wt::is64BitOS() ? KEY_WOW64_64KEY : 0) ||
            wt::regKeyExists(HKEY_LOCAL_MACHINE, L"SOFTWARE\\westone\\eps",
                             wt::is64BitOS() ? KEY_WOW64_32KEY : 0);
        if (wt::isWinPE() && suiteVisible) {
            ctx.offline = false;
            ctx.mountedLive = true;
            ctx.softwareRoot = L"SOFTWARE";
        } else {
            if (!ctx.hive.load(ctx.winDir, err)) return false;
            ctx.softwareRoot = ctx.hive.prefix();
        }
    } else {
        ctx.softwareRoot = L"SOFTWARE";
    }

    ctx.target64 = wt::dirExists(wt::joinPath(ctx.winDir, L"SysWOW64"));

    if (options.osOverride == 7) {
        ctx.win10 = false;
        ctx.osName = L"Windows 7（手动指定）";
    } else if (options.osOverride == 10) {
        ctx.win10 = true;
        ctx.osName = L"Windows 10 / 11（手动指定）";
    } else {
        std::wstring version = readLiveOsVersion(ctx, ctx.win10, ctx.osName);
        if (!version.empty()) ctx.osName += L"（" + version + L"）";
    }

    ctx.views.clear();
    const bool explicitViews = ctx.offline || (ctx.mountedLive && !wt::is64BitOS());
    if (explicitViews) {
        View native;
        native.sam = 0;
        native.wow32 = false;
        native.base = ctx.softwareRoot + L"\\" + kCpPath;
        ctx.views.push_back(native);

        if (ctx.target64) {
            View wow;
            wow.sam = 0;
            wow.wow32 = true;
            wow.base = ctx.softwareRoot + L"\\WOW6432Node\\" + kCpPath;
            ctx.views.push_back(wow);
        }
    } else {
        if (ctx.target64) {
            View v64;
            v64.sam = KEY_WOW64_64KEY;
            v64.base = L"SOFTWARE\\" + std::wstring(kCpPath);
            ctx.views.push_back(v64);

            View v32;
            v32.sam = KEY_WOW64_32KEY;
            v32.wow32 = true;
            v32.base = L"SOFTWARE\\" + std::wstring(kCpPath);
            ctx.views.push_back(v32);
        } else {
            View v32;
            v32.sam = 0;
            v32.base = L"SOFTWARE\\" + std::wstring(kCpPath);
            ctx.views.push_back(v32);
        }
    }
    return true;
}

std::wstring contextHeader(const Context& ctx, const wchar_t* action) {
    std::wstring text;
    text += L"目标系统: " + ctx.winDir +
            (ctx.offline ? L"（离线加载）" : (ctx.mountedLive ? L"（PE 已挂载本机）" : L"（本机）"));
    text += L"\n系统类型: " + ctx.osName + (ctx.target64 ? L"，64 位" : L"，32 位");
    text += L"\n执行操作: ";
    text += action;
    return text;
}

std::vector<std::wstring> iniTargets(const Context& ctx) {
    std::vector<std::wstring> files;
    auto add = [&](const std::wstring& file) {
        for (const auto& f : files)
            if (wt::iequals(f, file)) return;
        files.push_back(file);
    };

    add(wt::joinPath(wt::systemDriveOf(ctx.winDir), L"WstSecLoginConfig.ini"));
    add(wt::joinPath(ctx.winDir, L"WstSecLoginConfig.ini"));
    add(wt::joinPath(ctx.winDir, L"System32\\WstSecLoginConfig.ini"));
    if (ctx.target64) add(wt::joinPath(ctx.winDir, L"SysWOW64\\WstSecLoginConfig.ini"));
    return files;
}

bool writeIniValue(const std::wstring& file, const wchar_t* section, const wchar_t* key,
                   const wchar_t* value, std::wstring& err) {
    const size_t p = file.find_last_of(L'\\');
    if (p != std::wstring::npos && !wt::dirExists(file.substr(0, p))) {
        err = L"目录不存在: " + file.substr(0, p);
        return false;
    }
    if (!WritePrivateProfileStringW(section, key, value, file.c_str())) {
        err = L"写入失败: " + wt::win32ErrorMessage();
        return false;
    }
    return true;
}

bool setLoginRegistry(const Context& ctx, const wchar_t* value, std::wstring& log) {
    bool allOk = true;
    for (const auto& file : iniTargets(ctx)) {
        std::wstring err;
        if (writeIniValue(file, L"Setup", L"CheckLoginRegistry", value, err)) {
            appendOk(log, L"设置 CheckLoginRegistry=" + std::wstring(value) + L": " + file);
        } else {
            appendErr(log, L"设置 CheckLoginRegistry: " + file + L"（" + err + L"）");
            allOk = false;
        }
    }
    return allOk;
}

std::wstring readIniValue(const std::wstring& file, const wchar_t* section, const wchar_t* key) {
    if (!wt::fileExists(file)) return L"<文件不存在>";
    wchar_t buf[128] = {0};
    GetPrivateProfileStringW(section, key, L"", buf,
                             (DWORD)(sizeof(buf) / sizeof(buf[0])), file.c_str());
    return buf[0] ? std::wstring(buf) : L"<未设置>";
}

void logIniStatus(const Context& ctx, std::wstring& log) {
    for (const auto& file : iniTargets(ctx)) {
        appendLog(log, L"  " + file + L"  CheckLoginRegistry=" +
                           readIniValue(file, L"Setup", L"CheckLoginRegistry"));
    }
}

void logProviderStatus(const Context& ctx, std::wstring& log) {
    for (const auto& view : ctx.views) {
        const std::wstring key = providerKey(ctx, view, kWstProvider);
        std::wstring value;
        bool exists = false;
        wt::regReadString(HKEY_LOCAL_MACHINE, key, L"", value, view.sam, &exists);
        std::wstring state;
        if (!wt::regKeyExists(HKEY_LOCAL_MACHINE, key, view.sam))
            state = L"未安装";
        else if (exists && !value.empty())
            state = L"已安装（" + value + L"）";
        else
            state = L"已安装";
        appendLog(log, L"  " + viewLabel(ctx, view) + L": " + key);
        appendLog(log, L"    -> " + state);
    }
}

std::wstring regTypeName(DWORD type) {
    switch (type) {
    case REG_SZ:
        return L"REG_SZ";
    case REG_EXPAND_SZ:
        return L"REG_EXPAND_SZ";
    case REG_MULTI_SZ:
        return L"REG_MULTI_SZ";
    case REG_DWORD:
        return L"REG_DWORD";
    case REG_QWORD:
        return L"REG_QWORD";
    case REG_BINARY:
        return L"REG_BINARY";
    default: {
        wchar_t buffer[32] = {0};
        swprintf(buffer, 32, L"REG_0x%08lX", type);
        return buffer;
    }
    }
}

std::wstring formatRegValue(DWORD type, const BYTE* data, DWORD size) {
    switch (type) {
    case REG_SZ:
    case REG_EXPAND_SZ: {
        if (size < sizeof(wchar_t)) return L"\"\"";
        std::wstring text((const wchar_t*)data, size / sizeof(wchar_t));
        while (!text.empty() && text.back() == L'\0') text.pop_back();
        return L"\"" + text + L"\"";
    }
    case REG_MULTI_SZ: {
        if (size < sizeof(wchar_t)) return L"\"\"";
        std::wstring result;
        std::wstring current;
        const wchar_t* p = (const wchar_t*)data;
        const size_t count = size / sizeof(wchar_t);
        for (size_t i = 0; i < count; ++i) {
            if (p[i] == L'\0') {
                if (current.empty()) break;
                if (!result.empty()) result += L", ";
                result += L"\"" + current + L"\"";
                current.clear();
            } else {
                current.push_back(p[i]);
            }
        }
        return result.empty() ? L"（空）" : result;
    }
    case REG_DWORD: {
        DWORD value = 0;
        if (size >= sizeof(DWORD)) memcpy(&value, data, sizeof(DWORD));
        wchar_t buffer[48] = {0};
        swprintf(buffer, 48, L"%lu (0x%08lX)", value, value);
        return buffer;
    }
    case REG_QWORD: {
        unsigned long long value = 0;
        if (size >= sizeof(value)) memcpy(&value, data, sizeof(value));
        return std::to_wstring(value);
    }
    case REG_BINARY: {
        std::wstring result;
        const DWORD limit = size < 32 ? size : 32;
        for (DWORD i = 0; i < limit; ++i) {
            wchar_t buffer[8] = {0};
            swprintf(buffer, 8, L"%02X ", data[i]);
            result += buffer;
        }
        if (size > limit) result += L"...";
        return result;
    }
    default:
        return L"<" + std::to_wstring(size) + L" 字节>";
    }
}

void appendKeyValues(HKEY key, std::wstring& log) {
    DWORD index = 0;
    for (;;) {
        wchar_t name[512] = {0};
        DWORD nameLength = 512;
        DWORD type = 0;
        BYTE data[8192] = {0};
        DWORD size = sizeof(data);
        const LONG rc = RegEnumValueW(key, index++, name, &nameLength, nullptr, &type, data, &size);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS) {
            appendErr(log, L"枚举注册表值失败: " + std::to_wstring(rc));
            break;
        }
        std::wstring valueName = nameLength ? std::wstring(name, nameLength) : std::wstring();
        if (valueName.empty()) valueName = L"(默认)";
        appendLog(log, L"    值 [" + valueName + L"]（" + regTypeName(type) + L"）= " +
                           formatRegValue(type, data, size));
    }
}

void appendRegistryKey(HKEY root, const std::wstring& sub, REGSAM sam, std::wstring& log) {
    HKEY key = nullptr;
    if (!wt::regOpen(root, sub, sam, key)) {
        appendLog(log, L"  " + sub + L"  （键不存在）");
        return;
    }
    appendLog(log, L"  " + sub);
    appendKeyValues(key, log);

    DWORD subIndex = 0;
    for (;;) {
        wchar_t subName[512] = {0};
        DWORD length = 512;
        const LONG rc =
            RegEnumKeyExW(key, subIndex++, subName, &length, nullptr, nullptr, nullptr, nullptr);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS) break;
        const std::wstring childName(subName, length);
        HKEY child = nullptr;
        if (wt::regOpen(root, sub + L"\\" + childName, sam, child)) {
            appendLog(log, L"    [" + childName + L"]");
            appendKeyValues(child, log);
            RegCloseKey(child);
        }
    }
    RegCloseKey(key);
}

std::wstring readTextFile(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::wstring();

    LARGE_INTEGER size = {};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 256 * 1024) {
        CloseHandle(file);
        return std::wstring();
    }

    std::string data((size_t)size.QuadPart, '\0');
    DWORD read = 0;
    ReadFile(file, &data[0], (DWORD)data.size(), &read, nullptr);
    CloseHandle(file);
    data.resize(read);
    if (data.empty()) return std::wstring();

    if (data.size() >= 2 && (unsigned char)data[0] == 0xFF && (unsigned char)data[1] == 0xFE)
        return std::wstring((const wchar_t*)(data.data() + 2), (data.size() - 2) / 2);

    UINT codePage = CP_ACP;
    size_t offset = 0;
    if (data.size() >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB &&
        (unsigned char)data[2] == 0xBF) {
        codePage = CP_UTF8;
        offset = 3;
    }
    const int length = MultiByteToWideChar(codePage, 0, data.data() + offset,
                                           (int)(data.size() - offset), nullptr, 0);
    std::wstring text((size_t)length, L'\0');
    MultiByteToWideChar(codePage, 0, data.data() + offset, (int)(data.size() - offset), &text[0],
                        length);
    return text;
}

} // namespace

std::vector<std::wstring> authConfigFileCandidates(const std::wstring& windowsDir) {
    std::vector<std::wstring> files;
    const std::wstring winDir = wt::normalizeDir(windowsDir);
    if (winDir.empty()) return files;
    auto add = [&](const std::wstring& file) {
        for (const auto& f : files)
            if (wt::iequals(f, file)) return;
        files.push_back(file);
    };
    add(wt::joinPath(wt::systemDriveOf(winDir), L"WstSecLoginConfig.ini"));
    add(wt::joinPath(winDir, L"WstSecLoginConfig.ini"));
    add(wt::joinPath(winDir, L"System32\\WstSecLoginConfig.ini"));
    if (wt::dirExists(wt::joinPath(winDir, L"SysWOW64")))
        add(wt::joinPath(winDir, L"SysWOW64\\WstSecLoginConfig.ini"));
    return files;
}

AuthResult authInspect(const AuthOptions& options) {
    AuthResult result;
    Context ctx;
    std::wstring err;
    if (!prepare(options, ctx, err)) {
        result.log = err;
        return result;
    }

    result.log = contextHeader(ctx, L"查看身份鉴别相关信息");

    appendLog(result.log, L"--- 凭据提供程序注册表 ---");
    const wchar_t* guids[] = {kWstProvider, kWin10Fallback, kLegacyFallback};
    for (const auto& view : ctx.views) {
        appendLog(result.log, std::wstring(L"【") + viewLabel(ctx, view) + L"】");
        for (const auto* guid : guids)
            appendRegistryKey(HKEY_LOCAL_MACHINE, providerKey(ctx, view, guid), view.sam,
                              result.log);
    }

    appendLog(result.log, L"--- WstSecLoginConfig.ini ---");
    for (const auto& file : iniTargets(ctx)) {
        const bool exists = wt::fileExists(file);
        appendLog(result.log, L"  路径: " + file + (exists ? L"（存在）" : L"（不存在）"));
        if (!exists) continue;
        appendLog(result.log, L"    Setup/CheckLoginRegistry = " +
                                   readIniValue(file, L"Setup", L"CheckLoginRegistry"));
        const std::wstring content = readTextFile(file);
        if (content.empty()) {
            appendLog(result.log, L"    （文件为空或无法读取）");
            continue;
        }
        appendLog(result.log, L"    内容:");
        size_t start = 0;
        int lines = 0;
        while (start <= content.size() && lines < 200) {
            const size_t end = content.find(L'\n', start);
            std::wstring line =
                content.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
            if (!line.empty() && line.back() == L'\r') line.pop_back();
            appendLog(result.log, L"      " + line);
            if (end == std::wstring::npos) break;
            start = end + 1;
            ++lines;
        }
    }

    result.ok = true;
    return result;
}

AuthResult authDisable(const AuthOptions& options) {
    AuthResult result;
    Context ctx;
    std::wstring err;
    if (!prepare(options, ctx, err)) {
        result.log = err;
        return result;
    }

    result.log = contextHeader(ctx, L"关闭身份鉴别登录");
    bool ok = true;

    const wchar_t* fallback = ctx.win10 ? kWin10Fallback : kLegacyFallback;
    for (const auto& view : ctx.views) {
        appendLog(result.log, std::wstring(L"--- ") + viewLabel(ctx, view) + L" ---");
        ok = deleteProvider(ctx, view, kWstProvider, result.log) && ok;

        if (!writeProviderValue(ctx, view, fallback, L"PasswordProvider", result.log)) ok = false;

        const std::wstring resetKey = providerKey(ctx, view, fallback) + L"\\LogonPasswordReset";
        if (!wt::regWriteString(HKEY_LOCAL_MACHINE, resetKey, L"", kResetGuid, view.sam)) {
            appendErr(result.log, L"写入 LogonPasswordReset 失败: " + resetKey);
            ok = false;
        } else {
            appendOk(result.log, L"写入 LogonPasswordReset: " + resetKey);
        }
    }

    bool iniOk = setLoginRegistry(ctx, L"0", result.log);
    ok = ok && iniOk;

    appendLog(result.log, L"--- 结果 ---");
    logProviderStatus(ctx, result.log);
    appendLog(result.log, L"当前登录配置:");
    logIniStatus(ctx, result.log);

    result.ok = ok;
    if (!ok) appendLog(result.log, L"部分操作失败，请查看上面的错误信息。");
    return result;
}

AuthResult authEnable(const AuthOptions& options) {
    AuthResult result;
    Context ctx;
    std::wstring err;
    if (!prepare(options, ctx, err)) {
        result.log = err;
        return result;
    }

    result.log = contextHeader(ctx, L"恢复身份鉴别登录");
    bool ok = true;

    bool iniOk = setLoginRegistry(ctx, L"1", result.log);
    ok = ok && iniOk;

    for (const auto& view : ctx.views) {
        appendLog(result.log, std::wstring(L"--- ") + viewLabel(ctx, view) + L" ---");
        if (!writeProviderValue(ctx, view, kWstProvider, L"WstCredentialProvider", result.log))
            ok = false;

        const wchar_t** conflicts = ctx.win10 ? kWin10Conflicts : kLegacyConflicts;
        const size_t count = ctx.win10 ? (sizeof(kWin10Conflicts) / sizeof(kWin10Conflicts[0]))
                                       : (sizeof(kLegacyConflicts) / sizeof(kLegacyConflicts[0]));
        for (size_t i = 0; i < count; ++i) {
            if (!deleteProvider(ctx, view, conflicts[i], result.log)) ok = false;
        }
    }

    appendLog(result.log, L"--- 结果 ---");
    logProviderStatus(ctx, result.log);
    appendLog(result.log, L"当前登录配置:");
    logIniStatus(ctx, result.log);

    result.ok = ok;
    if (!ok) appendLog(result.log, L"部分操作失败，请查看上面的错误信息。");
    return result;
}

AuthResult authStatus(const AuthOptions& options) {
    AuthResult result;
    Context ctx;
    std::wstring err;
    if (!prepare(options, ctx, err)) {
        result.log = err;
        return result;
    }

    result.log = contextHeader(ctx, L"查询身份鉴别登录状态");
    appendLog(result.log, L"--- 注册表凭据提供程序 ---");
    logProviderStatus(ctx, result.log);

    appendLog(result.log, L"--- WstSecLoginConfig.ini ---");
    int zeroCount = 0, oneCount = 0, otherCount = 0;
    for (const auto& file : iniTargets(ctx)) {
        const std::wstring value = readIniValue(file, L"Setup", L"CheckLoginRegistry");
        appendLog(result.log, L"  " + file + L"  CheckLoginRegistry=" + value);
        if (value == L"0")
            ++zeroCount;
        else if (value == L"1")
            ++oneCount;
        else
            ++otherCount;
    }

    appendLog(result.log, L"--- 判断 ---");
    if (zeroCount > 0 && oneCount == 0) {
        appendLog(result.log, L"检测到 CheckLoginRegistry=0，身份鉴别登录处于关闭状态。");
    } else if (oneCount > 0 && zeroCount == 0) {
        appendLog(result.log, L"检测到 CheckLoginRegistry=1，身份鉴别登录处于开启状态。");
    } else if (oneCount > 0 && zeroCount > 0) {
        appendLog(result.log, L"多处配置不一致：同时存在 0 和 1，建议重新执行关闭或恢复操作。");
    } else {
        appendLog(result.log, L"未找到有效的 CheckLoginRegistry 配置。");
    }
    (void)otherCount;
    result.ok = true;
    return result;
}
