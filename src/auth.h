#pragma once

#include <string>
#include <vector>

struct AuthOptions {
    std::wstring windowsDir;
    int osOverride = 0; // 0=auto, 7=Windows 7, 10=Windows 10/11
};

struct AuthResult {
    bool ok = false;
    std::wstring log;
};

AuthResult authDisable(const AuthOptions& options);
AuthResult authEnable(const AuthOptions& options);
AuthResult authStatus(const AuthOptions& options);

// 汇总身份鉴别相关的全部注册表键值与配置文件内容（供界面直接展示）
AuthResult authInspect(const AuthOptions& options);

// 按与身份鉴别操作相同的规则，列出 WstSecLoginConfig.ini 的候选路径（按优先级）
std::vector<std::wstring> authConfigFileCandidates(const std::wstring& windowsDir);
