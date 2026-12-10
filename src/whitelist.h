#pragma once

#include <string>
#include <vector>

struct WhitelistResult {
    bool regOk = false;
    bool dbOk = false;
    std::wstring regMessage;
    std::wstring dbMessage;

    bool success() const { return regOk && dbOk; }
};

struct DbTableData {
    std::vector<std::wstring> columns;
    std::vector<std::vector<std::wstring>> rows;
    long long totalRows = 0; // 表内实际行数（未截断）
    bool truncated = false;  // rows 是否只包含前若干行
};

WhitelistResult whitelistAdd(const std::wstring& processName, int type,
                             const std::wstring& dbPath);
WhitelistResult whitelistDelete(const std::wstring& processName, const std::wstring& dbPath);

bool whitelistReadRegistry(std::vector<std::wstring>& out, std::wstring& err);
bool whitelistReadDb(const std::wstring& dbPath,
                     std::vector<std::pair<std::wstring, int>>& out, std::wstring& err);

// 列出数据库中的用户表，并读取指定表的全部字段与内容（供界面核对）
bool whitelistListTables(const std::wstring& dbPath, std::vector<std::wstring>& tables,
                         std::wstring& err);
bool whitelistReadTable(const std::wstring& dbPath, const std::wstring& table,
                        DbTableData& out, std::wstring& err);

// 白名单注册表位置与内容（供界面直接展示）
std::wstring whitelistRegistryKeyPath();
const wchar_t* whitelistRegistryValueName();
const wchar_t* whitelistTableName();
bool whitelistRegistryInfo(std::vector<std::wstring>& values, bool& keyExists,
                           std::wstring& err);
