#include "whitelist.h"

#include "common.h"
#include "sqlite3.h"

#include <algorithm>
#include <cstdio>

namespace {

const wchar_t* kConfigKey = L"SOFTWARE\\westone\\eps\\config";
const wchar_t* kValueName = L"WhiteProcessName";
const wchar_t* kTableName = L"InjectWhiteList";

// 白名单固定存放在 32 位注册表视图：64 位系统上即 SOFTWARE\WOW6432Node\...
REGSAM configSam() { return wt::is64BitOS() ? KEY_WOW64_32KEY : 0; }

struct Schema {
    std::wstring nameColumn;
    std::wstring typeColumn;
    bool valid = false;
};

struct DbHandle {
    sqlite3* db = nullptr;
    ~DbHandle() {
        if (db) sqlite3_close_v2(db);
    }
};

struct StmtHandle {
    sqlite3_stmt* stmt = nullptr;
    ~StmtHandle() {
        if (stmt) sqlite3_finalize(stmt);
    }
};

std::wstring quoteIdent(const std::wstring& name) {
    std::wstring escaped = name;
    size_t pos = 0;
    while ((pos = escaped.find(L'"', pos)) != std::wstring::npos) {
        escaped.insert(pos, 1, L'"');
        pos += 2;
    }
    return L"\"" + escaped + L"\"";
}

std::wstring sqliteError(sqlite3* db, const wchar_t* action) {
    std::wstring message = action;
    message += L": ";
    message += wt::widen(sqlite3_errmsg(db));
    const int code = sqlite3_extended_errcode(db);
    if (code == SQLITE_READONLY || code == SQLITE_CANTOPEN || code == SQLITE_PERM ||
        code == SQLITE_AUTH || code == SQLITE_BUSY || code == SQLITE_LOCKED) {
        message += L"\n若套件自保护已开启，请先临时关闭自保护后重试。";
    }
    return message;
}

bool openDatabase(const std::wstring& path, DbHandle& handle, std::wstring& err) {
    if (path.empty()) {
        err = L"数据库路径为空";
        return false;
    }
    if (!wt::fileExists(path)) {
        err = L"数据库文件不存在: " + path;
        return false;
    }

    sqlite3* db = nullptr;
    const int rc = sqlite3_open16(path.c_str(), &db);
    if (rc != SQLITE_OK) {
        err = L"打开数据库失败: " + wt::widen(db ? sqlite3_errmsg(db) : "unknown error");
        if (db) sqlite3_close_v2(db);
        return false;
    }
    sqlite3_busy_timeout(db, 5000);
    sqlite3_extended_result_codes(db, 1);
    handle.db = db;
    return true;
}

int stepWithRetry(sqlite3* db, sqlite3_stmt* stmt) {
    (void)db;
    for (int i = 0; i < 4; ++i) {
        const int rc = sqlite3_step(stmt);
        if (rc != SQLITE_BUSY && rc != SQLITE_LOCKED) return rc;
        sqlite3_reset(stmt);
        Sleep(400);
    }
    return SQLITE_BUSY;
}

bool prepareSql(sqlite3* db, const std::wstring& sql, StmtHandle& stmt,
                const wchar_t* action, std::wstring& err) {
    const int rc = sqlite3_prepare16_v2(db, sql.c_str(), -1, &stmt.stmt, nullptr);
    if (rc != SQLITE_OK) {
        err = sqliteError(db, action);
        return false;
    }
    return true;
}

void bindText16(sqlite3_stmt* stmt, int index, const std::wstring& text) {
    sqlite3_bind_text16(stmt, index, text.c_str(),
                        (int)(text.size() * sizeof(wchar_t)), SQLITE_TRANSIENT);
}

std::wstring columnText16(sqlite3_stmt* stmt, int index) {
    const void* text = sqlite3_column_text16(stmt, index);
    return text ? std::wstring((const wchar_t*)text) : std::wstring();
}

bool loadSchema(sqlite3* db, bool createIfMissing, Schema& schema, std::wstring& err) {
    schema = Schema();

    {
        StmtHandle query;
        if (!prepareSql(db,
                        L"SELECT name FROM sqlite_master WHERE type='table' AND "
                        L"lower(name)=lower(?1)",
                        query, L"读取数据库结构失败", err))
            return false;
        sqlite3_bind_text16(query.stmt, 1, kTableName, -1, SQLITE_STATIC);
        const int rc = stepWithRetry(db, query.stmt);
        if (rc == SQLITE_ROW) {
            // Table exists.
        } else if (rc == SQLITE_DONE) {
            if (!createIfMissing) {
                err = L"数据库中不存在 InjectWhiteList 表";
                return false;
            }
            StmtHandle create;
            if (!prepareSql(db,
                            L"CREATE TABLE \"InjectWhiteList\" ("
                            L"\"ProcessName\" TEXT NOT NULL, "
                            L"\"Type\" INTEGER NOT NULL DEFAULT 1)",
                            create, L"创建 InjectWhiteList 表失败", err))
                return false;
            const int createRc = stepWithRetry(db, create.stmt);
            if (createRc != SQLITE_DONE) {
                err = sqliteError(db, L"创建 InjectWhiteList 表失败");
                return false;
            }
        } else {
            err = sqliteError(db, L"读取数据库结构失败");
            return false;
        }
    }

    const wchar_t* nameCandidates[] = {L"ProcessName", L"process_name", L"Process",
                                       L"Name",        L"FileName",     L"进程名称"};
    const wchar_t* typeCandidates[] = {L"Type", L"type", L"类型"};

    std::wstring firstColumn;
    std::wstring firstTextColumn;
    std::wstring firstIntegerColumn;

    {
        StmtHandle info;
        if (!prepareSql(db, L"PRAGMA table_info(\"InjectWhiteList\")", info,
                        L"读取 InjectWhiteList 字段失败", err))
            return false;

        int rc = SQLITE_ROW;
        while ((rc = sqlite3_step(info.stmt)) == SQLITE_ROW) {
            const std::wstring column = columnText16(info.stmt, 1);
            std::wstring declared = columnText16(info.stmt, 2);
            declared = wt::lower(declared);
            if (firstColumn.empty()) firstColumn = column;
            if (firstTextColumn.empty() &&
                (declared.find(L"char") != std::wstring::npos ||
                 declared.find(L"text") != std::wstring::npos ||
                 declared.find(L"clob") != std::wstring::npos))
                firstTextColumn = column;
            if (firstIntegerColumn.empty() && declared.find(L"int") != std::wstring::npos)
                firstIntegerColumn = column;
        }
        if (rc != SQLITE_DONE) {
            err = sqliteError(db, L"读取 InjectWhiteList 字段失败");
            return false;
        }
    }

    if (firstTextColumn.empty()) firstTextColumn = firstColumn;

    // Re-read field names to match preferred column names case-insensitively.
    {
        StmtHandle info;
        if (!prepareSql(db, L"PRAGMA table_info(\"InjectWhiteList\")", info,
                        L"读取 InjectWhiteList 字段失败", err))
            return false;
        int rc = SQLITE_ROW;
        while ((rc = sqlite3_step(info.stmt)) == SQLITE_ROW) {
            const std::wstring column = columnText16(info.stmt, 1);
            for (const auto* candidate : nameCandidates) {
                if (schema.nameColumn.empty() && wt::iequals(column, candidate))
                    schema.nameColumn = column;
            }
            for (const auto* candidate : typeCandidates) {
                if (schema.typeColumn.empty() && wt::iequals(column, candidate))
                    schema.typeColumn = column;
            }
        }
        if (rc != SQLITE_DONE) {
            err = sqliteError(db, L"读取 InjectWhiteList 字段失败");
            return false;
        }
    }

    if (schema.nameColumn.empty()) schema.nameColumn = firstTextColumn;
    if (schema.typeColumn.empty()) schema.typeColumn = firstIntegerColumn;

    if (schema.nameColumn.empty()) {
        err = L"InjectWhiteList 表缺少进程名称字段";
        return false;
    }
    schema.valid = true;
    return true;
}

bool dbContains(sqlite3* db, const Schema& schema, const std::wstring& name,
                bool& found, std::wstring& err) {
    found = false;
    const std::wstring sql = L"SELECT 1 FROM " + quoteIdent(kTableName) + L" WHERE " +
                             quoteIdent(schema.nameColumn) +
                             L" = ?1 COLLATE NOCASE LIMIT 1";
    StmtHandle query;
    if (!prepareSql(db, sql, query, L"查询 InjectWhiteList 失败", err)) return false;
    bindText16(query.stmt, 1, name);
    const int rc = stepWithRetry(db, query.stmt);
    if (rc == SQLITE_ROW) {
        found = true;
        return true;
    }
    if (rc == SQLITE_DONE) return true;
    err = sqliteError(db, L"查询 InjectWhiteList 失败");
    return false;
}

bool dbAdd(sqlite3* db, const Schema& schema, const std::wstring& name, int type,
           bool& alreadyExists, std::wstring& err) {
    alreadyExists = false;
    if (!dbContains(db, schema, name, alreadyExists, err)) return false;
    if (alreadyExists) return true;

    std::wstring columns = quoteIdent(schema.nameColumn);
    std::wstring placeholders = L"?1";
    if (!schema.typeColumn.empty()) {
        columns += L", " + quoteIdent(schema.typeColumn);
        placeholders += L", ?2";
    }

    const std::wstring sql = L"INSERT INTO " + quoteIdent(kTableName) + L" (" + columns +
                             L") VALUES (" + placeholders + L")";
    StmtHandle insert;
    if (!prepareSql(db, sql, insert, L"写入 InjectWhiteList 失败", err)) return false;
    bindText16(insert.stmt, 1, name);
    if (!schema.typeColumn.empty()) sqlite3_bind_int(insert.stmt, 2, type);

    const int rc = stepWithRetry(db, insert.stmt);
    if (rc != SQLITE_DONE) {
        err = sqliteError(db, L"写入 InjectWhiteList 失败");
        return false;
    }
    return true;
}

bool dbDelete(sqlite3* db, const Schema& schema, const std::wstring& name, int& affected,
              std::wstring& err) {
    const std::wstring sql = L"DELETE FROM " + quoteIdent(kTableName) + L" WHERE " +
                             quoteIdent(schema.nameColumn) + L" = ?1 COLLATE NOCASE";
    StmtHandle remove;
    if (!prepareSql(db, sql, remove, L"删除 InjectWhiteList 记录失败", err)) return false;
    bindText16(remove.stmt, 1, name);

    const int rc = stepWithRetry(db, remove.stmt);
    if (rc != SQLITE_DONE) {
        err = sqliteError(db, L"删除 InjectWhiteList 记录失败");
        return false;
    }
    affected = sqlite3_changes(db);
    return true;
}

bool readRegistryInternal(std::vector<std::wstring>& out, bool& keyExists,
                          std::wstring& err) {
    out.clear();
    keyExists = wt::regKeyExists(HKEY_LOCAL_MACHINE, kConfigKey, configSam());
    bool exists = false;
    if (!wt::regReadMultiSz(HKEY_LOCAL_MACHINE, kConfigKey, kValueName, out, exists,
                            configSam())) {
        if (keyExists) {
            err = L"读取注册表 WhiteProcessName 失败，请以管理员权限运行";
            return false;
        }
    }
    return true;
}

std::wstring effectiveDbPath(const std::wstring& hint) {
    if (!hint.empty()) return wt::resolveDatabasePath(hint);
    return wt::findDatabasePath();
}

std::wstring cellText(sqlite3_stmt* stmt, int index) {
    switch (sqlite3_column_type(stmt, index)) {
    case SQLITE_NULL:
        return L"NULL";
    case SQLITE_INTEGER:
        return std::to_wstring(sqlite3_column_int64(stmt, index));
    case SQLITE_FLOAT: {
        wchar_t buffer[64] = {0};
        swprintf(buffer, 64, L"%.15g", sqlite3_column_double(stmt, index));
        return buffer;
    }
    case SQLITE_BLOB: {
        const int bytes = sqlite3_column_bytes(stmt, index);
        return L"<BLOB " + std::to_wstring(bytes) + L" 字节>";
    }
    default:
        return columnText16(stmt, index);
    }
}

} // namespace

bool whitelistReadRegistry(std::vector<std::wstring>& out, std::wstring& err) {
    bool keyExists = false;
    return readRegistryInternal(out, keyExists, err);
}

bool whitelistReadDb(const std::wstring& dbPath,
                     std::vector<std::pair<std::wstring, int>>& out, std::wstring& err) {
    out.clear();
    DbHandle db;
    if (!openDatabase(wt::resolveDatabasePath(dbPath), db, err)) return false;

    Schema schema;
    if (!loadSchema(db.db, false, schema, err)) return false;

    std::wstring sql = L"SELECT " + quoteIdent(schema.nameColumn);
    if (!schema.typeColumn.empty()) sql += L", " + quoteIdent(schema.typeColumn);
    sql += L" FROM " + quoteIdent(kTableName);

    StmtHandle query;
    if (!prepareSql(db.db, sql, query, L"读取 InjectWhiteList 失败", err)) return false;

    int rc = SQLITE_ROW;
    while ((rc = sqlite3_step(query.stmt)) == SQLITE_ROW) {
        std::wstring name = columnText16(query.stmt, 0);
        int type = 0;
        if (!schema.typeColumn.empty()) type = sqlite3_column_int(query.stmt, 1);
        out.emplace_back(std::move(name), type);
    }
    if (rc != SQLITE_DONE) {
        err = sqliteError(db.db, L"读取 InjectWhiteList 失败");
        return false;
    }
    return true;
}

WhitelistResult whitelistAdd(const std::wstring& processName, int type,
                             const std::wstring& dbPath) {
    WhitelistResult result;
    const std::wstring name = wt::trim(processName);
    if (name.empty()) {
        result.regMessage = L"进程名称不能为空";
        result.dbMessage = result.regMessage;
        return result;
    }

    std::vector<std::wstring> list;
    bool keyExists = false;
    std::wstring readError;
    if (!readRegistryInternal(list, keyExists, readError)) {
        result.regOk = false;
        result.regMessage = readError;
    } else {
        bool found = false;
        for (const auto& item : list) {
            if (wt::iequals(item, name)) {
                found = true;
                break;
            }
        }
        if (found) {
            result.regOk = true;
            result.regMessage = L"注册表已存在，未重复添加: " + name;
        } else {
            list.push_back(name);
            if (wt::regWriteMultiSz(HKEY_LOCAL_MACHINE, kConfigKey, kValueName, list,
                                    configSam())) {
                result.regOk = true;
                result.regMessage = L"注册表已添加: " + name;
            } else {
                result.regOk = false;
                result.regMessage =
                    L"写入注册表失败: " + wt::win32ErrorMessage() +
                    L"\n请以管理员权限运行；如套件自保护已开启，请先临时关闭自保护。";
            }
        }
    }

    const std::wstring path = effectiveDbPath(dbPath);
    if (path.empty()) {
        result.dbOk = false;
        result.dbMessage = L"未找到 wsttjtools.db，请在界面中指定数据库路径";
        return result;
    }

    DbHandle db;
    std::wstring err;
    if (!openDatabase(path, db, err)) {
        result.dbOk = false;
        result.dbMessage = err;
        return result;
    }

    Schema schema;
    if (!loadSchema(db.db, true, schema, err)) {
        result.dbOk = false;
        result.dbMessage = err;
        return result;
    }

    bool alreadyExists = false;
    if (!dbAdd(db.db, schema, name, type, alreadyExists, err)) {
        result.dbOk = false;
        result.dbMessage = err;
        return result;
    }
    result.dbOk = true;
    result.dbMessage = alreadyExists ? (L"数据库已存在，未重复添加: " + name)
                                     : (L"数据库已添加: " + name);
    return result;
}

WhitelistResult whitelistDelete(const std::wstring& processName,
                                const std::wstring& dbPath) {
    WhitelistResult result;
    const std::wstring name = wt::trim(processName);
    if (name.empty()) {
        result.regMessage = L"进程名称不能为空";
        result.dbMessage = result.regMessage;
        return result;
    }

    std::vector<std::wstring> list;
    bool keyExists = false;
    std::wstring readError;
    if (!readRegistryInternal(list, keyExists, readError)) {
        result.regOk = false;
        result.regMessage = readError;
    } else {
        const size_t before = list.size();
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [&](const std::wstring& item) {
                                      return wt::iequals(item, name);
                                  }),
                   list.end());
        if (list.size() == before) {
            result.regOk = true;
            result.regMessage = L"注册表中未找到: " + name;
        } else if (wt::regWriteMultiSz(HKEY_LOCAL_MACHINE, kConfigKey, kValueName, list,
                                       configSam())) {
            result.regOk = true;
            result.regMessage = L"注册表已删除: " + name;
        } else {
            result.regOk = false;
            result.regMessage =
                L"写入注册表失败: " + wt::win32ErrorMessage() +
                L"\n请以管理员权限运行；如套件自保护已开启，请先临时关闭自保护。";
        }
    }

    const std::wstring path = effectiveDbPath(dbPath);
    if (path.empty()) {
        result.dbOk = false;
        result.dbMessage = L"未找到 wsttjtools.db，请在界面中指定数据库路径";
        return result;
    }

    DbHandle db;
    std::wstring err;
    if (!openDatabase(path, db, err)) {
        result.dbOk = false;
        result.dbMessage = err;
        return result;
    }

    Schema schema;
    if (!loadSchema(db.db, false, schema, err)) {
        result.dbOk = false;
        result.dbMessage = err;
        return result;
    }

    int affected = 0;
    if (!dbDelete(db.db, schema, name, affected, err)) {
        result.dbOk = false;
        result.dbMessage = err;
        return result;
    }
    result.dbOk = true;
    result.dbMessage = affected > 0 ? (L"数据库已删除: " + name)
                                    : (L"数据库中未找到: " + name);
    return result;
}

bool whitelistListTables(const std::wstring& dbPath, std::vector<std::wstring>& tables,
                         std::wstring& err) {    tables.clear();
    DbHandle db;
    if (!openDatabase(wt::resolveDatabasePath(dbPath), db, err)) return false;

    StmtHandle query;
    if (!prepareSql(db.db,
                    L"SELECT name FROM sqlite_master WHERE type='table' AND "
                    L"name NOT LIKE 'sqlite_%' ORDER BY name",
                    query, L"读取数据库表列表失败", err))
        return false;

    int rc = SQLITE_ROW;
    while ((rc = stepWithRetry(db.db, query.stmt)) == SQLITE_ROW)
        tables.push_back(columnText16(query.stmt, 0));
    if (rc != SQLITE_DONE) {
        err = sqliteError(db.db, L"读取数据库表列表失败");
        return false;
    }
    return true;
}

bool whitelistReadTable(const std::wstring& dbPath, const std::wstring& table,
                        DbTableData& out, std::wstring& err) {
    out = DbTableData();
    if (table.empty()) {
        err = L"表名为空";
        return false;
    }

    DbHandle db;
    if (!openDatabase(wt::resolveDatabasePath(dbPath), db, err)) return false;

    {
        StmtHandle check;
        if (!prepareSql(db.db,
                        L"SELECT 1 FROM sqlite_master WHERE type='table' AND name = ?1", check,
                        L"检查数据表失败", err))
            return false;
        bindText16(check.stmt, 1, table);
        if (stepWithRetry(db.db, check.stmt) != SQLITE_ROW) {
            err = L"数据表不存在: " + table;
            return false;
        }
    }

    const std::wstring quoted = quoteIdent(table);

    {
        StmtHandle count;
        if (!prepareSql(db.db, L"SELECT COUNT(*) FROM " + quoted, count, L"统计数据表行数失败",
                        err))
            return false;
        const int rc = stepWithRetry(db.db, count.stmt);
        if (rc != SQLITE_ROW) {
            err = sqliteError(db.db, L"统计数据表行数失败");
            return false;
        }
        out.totalRows = sqlite3_column_int64(count.stmt, 0);
    }

    const int kMaxRows = 2000;
    StmtHandle query;
    if (!prepareSql(db.db, L"SELECT * FROM " + quoted + L" LIMIT " + std::to_wstring(kMaxRows),
                    query, L"读取数据表失败", err))
        return false;

    const int columnCount = sqlite3_column_count(query.stmt);
    int rc = SQLITE_ROW;
    while ((rc = stepWithRetry(db.db, query.stmt)) == SQLITE_ROW) {
        std::vector<std::wstring> row;
        row.reserve((size_t)columnCount);
        for (int i = 0; i < columnCount; ++i) row.push_back(cellText(query.stmt, i));
        out.rows.push_back(std::move(row));
    }
    if (rc != SQLITE_DONE) {
        err = sqliteError(db.db, L"读取数据表失败");
        return false;
    }

    for (int i = 0; i < columnCount; ++i) {
        const void* name = sqlite3_column_name16(query.stmt, i);
        out.columns.push_back(name ? std::wstring((const wchar_t*)name) : std::wstring());
    }
    out.truncated = out.totalRows > (long long)out.rows.size();
    return true;
}

std::wstring whitelistRegistryKeyPath() {
    if (wt::is64BitOS()) return L"SOFTWARE\\WOW6432Node\\westone\\eps\\config";
    return kConfigKey;
}

const wchar_t* whitelistRegistryValueName() { return kValueName; }

const wchar_t* whitelistTableName() { return kTableName; }

bool whitelistRegistryInfo(std::vector<std::wstring>& values, bool& keyExists,
                           std::wstring& err) {
    return readRegistryInternal(values, keyExists, err);
}
