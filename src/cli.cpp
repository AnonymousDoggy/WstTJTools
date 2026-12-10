#include "cli.h"

#include "auth.h"
#include "common.h"
#include "whitelist.h"

#include <algorithm>
#include <cwchar>
#include <vector>

namespace {

void printMultiline(const std::wstring& text) {
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) {
            wt::conOut(text.substr(start));
            break;
        }
        wt::conOut(text.substr(start, end - start));
        start = end + 1;
    }
}

void usage() {
    wt::conOut(L"WstTJTools 1.0.0 - 套件维护工具（32 位）");
    wt::conOut(L"");
    wt::conOut(L"用法：");
    wt::conOut(L"  WstTJTools.exe                                   打开图形界面");
    wt::conOut(L"  WstTJTools.exe whitelist list                    列出注入白名单");
    wt::conOut(L"  WstTJTools.exe whitelist add <进程名> [--type N] 添加白名单（默认类型 1）");
    wt::conOut(L"  WstTJTools.exe whitelist del <进程名>            删除白名单");
    wt::conOut(L"  WstTJTools.exe auth disable [--windows-dir 目录] [--os auto|7|10]");
    wt::conOut(L"  WstTJTools.exe auth enable  [--windows-dir 目录] [--os auto|7|10]");
    wt::conOut(L"  WstTJTools.exe auth status  [--windows-dir 目录] [--os auto|7|10]");
    wt::conOut(L"");
    wt::conOut(L"通用参数：--db <wsttjtools.db 路径或所在目录>  指定数据库文件");
    wt::conOut(L"说明：需要管理员权限；WinPE 下请用 --windows-dir 指定离线 Windows 目录。");
}

std::wstring takeOption(std::vector<std::wstring>& args, const std::wstring& name) {
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (wt::iequals(args[i], name)) {
            std::wstring value = args[i + 1];
            args.erase(args.begin() + i, args.begin() + i + 2);
            return value;
        }
    }
    return std::wstring();
}

int parseType(const std::wstring& text, int fallback) {
    if (text.empty()) return fallback;
    wchar_t* end = nullptr;
    long value = wcstol(text.c_str(), &end, 10);
    if (end == text.c_str() || value < 0 || value > 999) return fallback;
    return (int)value;
}

int runWhitelist(std::vector<std::wstring> args, const std::wstring& dbOpt) {
    if (args.size() < 2) {
        usage();
        return 2;
    }
    const std::wstring sub = wt::lower(args[1]);

    const std::wstring dbPath = !dbOpt.empty() ? dbOpt : wt::findDatabasePath();

    if (sub == L"list") {
        std::vector<std::wstring> regEntries;
        std::wstring error;
        if (!whitelistReadRegistry(regEntries, error))
            wt::conErr(L"读取注册表失败: " + error);
        else {
            wt::conOut(L"注册表白名单（WhiteProcessName）：" +
                       std::to_wstring(regEntries.size()) + L" 项");
            for (size_t i = 0; i < regEntries.size(); ++i)
                wt::conOut(L"  " + std::to_wstring(i + 1) + L". " + regEntries[i]);
        }

        if (dbPath.empty()) {
            wt::conErr(L"未找到 wsttjtools.db，可使用 --db 指定数据库路径");
            return 0;
        }
        wt::conOut(L"数据库: " + dbPath);
        std::vector<std::pair<std::wstring, int>> dbEntries;
        if (!whitelistReadDb(dbPath, dbEntries, error)) {
            wt::conErr(L"读取数据库失败: " + error);
            return 1;
        }
        wt::conOut(L"数据库白名单（InjectWhiteList）：" + std::to_wstring(dbEntries.size()) +
                   L" 项");
        for (size_t i = 0; i < dbEntries.size(); ++i) {
            wt::conOut(L"  " + std::to_wstring(i + 1) + L". " + dbEntries[i].first +
                       L"（类型 " + std::to_wstring(dbEntries[i].second) + L"）");
        }
        return 0;
    }

    if (sub == L"add") {
        if (args.size() < 3 || wt::trim(args[2]).empty()) {
            wt::conErr(L"请指定进程名称，例如: WstTJTools.exe whitelist add notepad.exe");
            return 2;
        }
        const std::wstring name = wt::trim(args[2]);
        const std::wstring typeText = takeOption(args, L"--type");
        const int type = parseType(typeText, 1);

        const WhitelistResult result = whitelistAdd(name, type, dbPath);
        wt::conOut(std::wstring(result.regOk ? L"[注册表] " : L"[注册表失败] ") +
                   result.regMessage);
        wt::conOut(std::wstring(result.dbOk ? L"[数据库] " : L"[数据库失败] ") +
                   result.dbMessage);
        return result.success() ? 0 : 1;
    }

    if (sub == L"del" || sub == L"delete" || sub == L"remove") {
        if (args.size() < 3 || wt::trim(args[2]).empty()) {
            wt::conErr(L"请指定要删除的进程名称");
            return 2;
        }
        const std::wstring name = wt::trim(args[2]);
        const WhitelistResult result = whitelistDelete(name, dbPath);
        wt::conOut(std::wstring(result.regOk ? L"[注册表] " : L"[注册表失败] ") +
                   result.regMessage);
        wt::conOut(std::wstring(result.dbOk ? L"[数据库] " : L"[数据库失败] ") +
                   result.dbMessage);
        return result.success() ? 0 : 1;
    }

    usage();
    return 2;
}

int runAuth(std::vector<std::wstring> args) {
    if (args.size() < 2) {
        usage();
        return 2;
    }
    const std::wstring sub = wt::lower(args[1]);

    AuthOptions options;
    options.windowsDir = takeOption(args, L"--windows-dir");
    const std::wstring osText = wt::lower(takeOption(args, L"--os"));
    if (osText == L"7" || osText == L"win7" || osText == L"windows7")
        options.osOverride = 7;
    else if (osText == L"10" || osText == L"win10" || osText == L"windows10" ||
             osText == L"11" || osText == L"win11")
        options.osOverride = 10;
    else
        options.osOverride = 0;

    if (options.windowsDir.empty()) options.windowsDir = wt::autoDetectWindowsDir();

    AuthResult result;
    if (sub == L"disable") {
        result = authDisable(options);
    } else if (sub == L"enable") {
        result = authEnable(options);
    } else if (sub == L"status") {
        result = authStatus(options);
    } else {
        usage();
        return 2;
    }

    printMultiline(result.log);
    wt::conOut(result.ok ? L"[完成] 操作成功" : L"[失败] 操作未完全成功");
    return result.ok ? 0 : 1;
}

} // namespace

int runCli(int argc, wchar_t** argv) {
    wt::attachConsole();

    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);

    for (const auto& arg : args) {
        if (arg == L"--help" || arg == L"-h" || arg == L"/?") {
            usage();
            return 0;
        }
    }

    std::wstring dbOpt = takeOption(args, L"--db");

    if (args.empty()) {
        usage();
        return 2;
    }

    const std::wstring command = wt::lower(args[0]);
    if (command == L"whitelist" || command == L"wl") return runWhitelist(args, dbOpt);
    if (command == L"auth") return runAuth(args);

    usage();
    return 2;
}
