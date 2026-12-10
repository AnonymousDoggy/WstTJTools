#include "ui.h"

#include "auth.h"
#include "common.h"
#include "whitelist.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QSettings>
#include <QtCore/QStringList>
#include <QtCore/QTime>
#include <QtGui/QColor>
#include <QtGui/QFont>

#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QStatusBar>
#include <QtWidgets/QTabWidget>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QWidget>

namespace {

QString fromW(const std::wstring& s) { return QString::fromStdWString(s); }
std::wstring toW(const QString& s) { return s.toStdWString(); }

void appendLog(QPlainTextEdit* edit, const QString& text) {
    const QString stamp = QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
    edit->appendPlainText(QStringLiteral("[") + stamp + QStringLiteral("] ") + text);
}

QString dbEntryText(const std::wstring& name, int type) {
    QString text = fromW(name);
    if (type != 0) text += QStringLiteral("  （类型 %1）").arg(type);
    return text;
}

} // namespace

// 只读信息窗口：白名单（数据库表内容 + 注册表内容）
class WhitelistInfoDialog : public QDialog {
public:
    explicit WhitelistInfoDialog(const QString& dbPath, QWidget* parent = nullptr)
        : QDialog(parent), dbPath_(dbPath) {
        setWindowTitle(QStringLiteral("白名单信息"));
        resize(880, 580);

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(10, 10, 10, 10);
        layout->setSpacing(8);

        view_ = new QPlainTextEdit(this);
        view_->setReadOnly(true);
        view_->setLineWrapMode(QPlainTextEdit::NoWrap);
        view_->setFont(QFont(QStringLiteral("Consolas"), 9));
        layout->addWidget(view_, 1);

        auto* bottomRow = new QHBoxLayout();
        bottomRow->addStretch(1);
        auto* closeBtn = new QPushButton(QStringLiteral("关闭"), this);
        bottomRow->addWidget(closeBtn);
        layout->addLayout(bottomRow);
        connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

        refresh(dbPath);
    }

    void refresh(const QString& dbPath) {
        dbPath_ = dbPath;
        QStringList lines;

        lines << QStringLiteral("【数据库】");
        if (dbPath_.trimmed().isEmpty()) {
            lines << QStringLiteral("路径: （未设置）");
        } else {
            const std::wstring resolved = wt::resolveDatabasePath(toW(dbPath_));
            lines << QStringLiteral("路径: ") +
                         QDir::toNativeSeparators(fromW(resolved.empty() ? toW(dbPath_)
                                                                         : resolved));
            if (!wt::fileExists(resolved)) {
                lines << QStringLiteral("状态: 文件不存在");
            } else {
                const std::wstring table = whitelistTableName();
                lines << QStringLiteral("表: ") + fromW(table);

                DbTableData data;
                std::wstring err;
                if (!whitelistReadTable(resolved, table, data, err)) {
                    lines << QStringLiteral("读取失败: ") + fromW(err);
                } else {
                    QString note = QStringLiteral("内容: 共 %1 行").arg((qlonglong)data.totalRows);
                    if (data.truncated)
                        note += QStringLiteral("（仅显示前 %1 行）").arg((int)data.rows.size());
                    lines << note;

                    if (data.rows.empty()) {
                        lines << QStringLiteral("（空表）");
                    } else {
                        QString header;
                        for (const auto& column : data.columns)
                            header += (header.isEmpty() ? QString() : QStringLiteral(" | ")) +
                                      fromW(column);
                        lines << header;
                        lines << QString(header.size(), QLatin1Char('-'));
                        for (const auto& row : data.rows) {
                            QString line;
                            for (size_t i = 0; i < row.size(); ++i)
                                line += (i == 0 ? QString() : QStringLiteral(" | ")) +
                                        fromW(row[i]);
                            lines << line;
                        }
                    }
                }
            }
        }

        lines << QString();
        lines << QStringLiteral("【注册表】");
        lines << QStringLiteral("路径: 计算机\\HKEY_LOCAL_MACHINE\\") +
                     fromW(whitelistRegistryKeyPath());
        lines << QStringLiteral("值: ") + fromW(whitelistRegistryValueName()) +
                     QStringLiteral("（REG_MULTI_SZ）");

        std::vector<std::wstring> values;
        bool keyExists = false;
        std::wstring err;
        if (!whitelistRegistryInfo(values, keyExists, err)) {
            lines << QStringLiteral("读取失败: ") + fromW(err);
        } else {
            lines << QStringLiteral("状态: ") +
                         (keyExists ? QStringLiteral("键存在") : QStringLiteral("键不存在"));
            lines << QStringLiteral("内容: 共 %1 项").arg((int)values.size());
            if (values.empty()) lines << QStringLiteral("  （空）");
            for (const auto& value : values) lines << QStringLiteral("  ") + fromW(value);
        }

        view_->setPlainText(lines.join(QStringLiteral("\n")));
    }

private:
    QString dbPath_;
    QPlainTextEdit* view_ = nullptr;
};

// 只读信息窗口：身份鉴别相关注册表与配置文件内容
class AuthInfoDialog : public QDialog {
public:
    explicit AuthInfoDialog(QWidget* parent = nullptr) : QDialog(parent) {
        setWindowTitle(QStringLiteral("身份鉴别相关信息"));
        resize(920, 620);

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(10, 10, 10, 10);
        layout->setSpacing(8);

        view_ = new QPlainTextEdit(this);
        view_->setReadOnly(true);
        view_->setLineWrapMode(QPlainTextEdit::NoWrap);
        view_->setFont(QFont(QStringLiteral("Consolas"), 9));
        layout->addWidget(view_, 1);

        auto* bottomRow = new QHBoxLayout();
        bottomRow->addStretch(1);
        auto* closeBtn = new QPushButton(QStringLiteral("关闭"), this);
        bottomRow->addWidget(closeBtn);
        layout->addLayout(bottomRow);
        connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    }

    void refresh(const QString& windowsDir, int osOverride) {
        AuthOptions options;
        options.windowsDir = toW(windowsDir);
        options.osOverride = osOverride;
        const AuthResult result = authInspect(options);
        view_->setPlainText(fromW(result.log));
    }

private:
    QPlainTextEdit* view_ = nullptr;
};

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("WstTJTools - 套件维护工具"));
    resize(820, 620);

    auto* tabs = new QTabWidget(this);
    setCentralWidget(tabs);

    auto* wlTab = new QWidget(tabs);
    auto* authTab = new QWidget(tabs);
    tabs->addTab(wlTab, QStringLiteral("注入白名单"));
    tabs->addTab(authTab, QStringLiteral("身份鉴别"));

    buildWhitelistTab();
    buildAuthTab();

    statusBar()->showMessage(wt::isElevated() ? QStringLiteral("管理员权限")
                                              : QStringLiteral("非管理员权限，写入可能失败"));

    const std::wstring defaultDb =
        L"C:\\Program Files (x86)\\westone\\Eps\\share\\data\\wsttjtools.db";
    dbPathEdit_->setText(fromW(defaultDb));

    const std::wstring winDir = wt::autoDetectWindowsDir();
    windowsDirEdit_->setText(fromW(winDir));

    if (wt::isWinPE()) {
        logAuth(QStringLiteral("检测到 WinPE 环境，默认目标: ") + fromW(winDir));
        const auto dirs = wt::findWindowsDirs();
        if (dirs.size() > 1) {
            QStringList list;
            for (const auto& d : dirs) list << fromW(d);
            logAuth(QStringLiteral("发现的系统目录: ") + list.join(QStringLiteral(", ")));
        }
    }

    refreshWhitelist();
}

void MainWindow::buildWhitelistTab() {
    auto* tabs = qobject_cast<QTabWidget*>(centralWidget());
    QWidget* tab = tabs ? tabs->widget(0) : nullptr;
    if (!tab) return;

    auto* layout = new QVBoxLayout(tab);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(8);

    auto* hint = new QLabel(
        QStringLiteral("向注册表 WhiteProcessName（REG_MULTI_SZ）和数据库 InjectWhiteList "
                       "同时添加或删除注入 HOOK 白名单。若写入失败，请先临时关闭套件自保护。"),
        tab);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto* pathRow = new QHBoxLayout();
    pathRow->addWidget(new QLabel(QStringLiteral("数据库："), tab));
    dbPathEdit_ = new QLineEdit(tab);
    dbPathEdit_->setPlaceholderText(
        QStringLiteral("...\\westone\\Eps\\share\\data\\wsttjtools.db"));
    pathRow->addWidget(dbPathEdit_, 1);
    auto* browseDbBtn = new QPushButton(QStringLiteral("选择数据库..."), tab);
    pathRow->addWidget(browseDbBtn);
    auto* viewDbBtn = new QPushButton(QStringLiteral("查看白名单"), tab);
    viewDbBtn->setToolTip(
        QStringLiteral("显示数据库路径、表名与内容，以及注册表路径与内容；再次点击刷新"));
    pathRow->addWidget(viewDbBtn);
    layout->addLayout(pathRow);

    whitelistView_ = new QListWidget(tab);
    whitelistView_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    whitelistView_->setAlternatingRowColors(true);
    layout->addWidget(whitelistView_, 1);

    auto* editRow = new QHBoxLayout();
    editRow->addWidget(new QLabel(QStringLiteral("进程名称："), tab));
    processEdit_ = new QLineEdit(tab);
    processEdit_->setPlaceholderText(QStringLiteral("例如：notepad.exe"));
    editRow->addWidget(processEdit_, 1);
    editRow->addWidget(new QLabel(QStringLiteral("类型："), tab));
    typeSpin_ = new QSpinBox(tab);
    typeSpin_->setRange(0, 999);
    typeSpin_->setValue(1);
    typeSpin_->setToolTip(QStringLiteral("写入数据库 InjectWhiteList 的类型值，默认 1"));
    editRow->addWidget(typeSpin_);
    auto* addBtn = new QPushButton(QStringLiteral("添加"), tab);
    auto* delBtn = new QPushButton(QStringLiteral("删除选中"), tab);
    editRow->addWidget(addBtn);
    editRow->addWidget(delBtn);
    layout->addLayout(editRow);

    whitelistLog_ = new QPlainTextEdit(tab);
    whitelistLog_->setReadOnly(true);
    whitelistLog_->setMaximumBlockCount(500);
    whitelistLog_->setPlaceholderText(QStringLiteral("操作日志"));
    layout->addWidget(whitelistLog_, 1);

    connect(browseDbBtn, &QPushButton::clicked, this, [this] { browseDatabase(); });
    connect(viewDbBtn, &QPushButton::clicked, this, [this] { showWhitelistInfo(); });
    connect(dbPathEdit_, &QLineEdit::editingFinished, this,
            [this] { rememberDatabasePath(); });
    connect(addBtn, &QPushButton::clicked, this, [this] { addWhitelist(); });
    connect(delBtn, &QPushButton::clicked, this, [this] { deleteWhitelist(); });
    connect(processEdit_, &QLineEdit::returnPressed, this, [this] { addWhitelist(); });
}

void MainWindow::buildAuthTab() {
    auto* tabs = qobject_cast<QTabWidget*>(centralWidget());
    QWidget* tab = tabs ? tabs->widget(1) : nullptr;
    if (!tab) return;

    auto* layout = new QVBoxLayout(tab);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(8);

    auto* hint = new QLabel(
        QStringLiteral("WinPE 下选择离线 Windows 目录后执行“关闭身份鉴别”；进入系统后执行"
                       "“恢复身份鉴别”。操作会修改凭据提供程序注册表和 WstSecLoginConfig.ini。"),
        tab);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto* dirRow = new QHBoxLayout();
    dirRow->addWidget(new QLabel(QStringLiteral("Windows 目录："), tab));
    windowsDirEdit_ = new QLineEdit(tab);
    windowsDirEdit_->setPlaceholderText(QStringLiteral("例如：C:\\Windows 或 X:\\Windows"));
    dirRow->addWidget(windowsDirEdit_, 1);
    auto* browseBtn = new QPushButton(QStringLiteral("浏览..."), tab);
    dirRow->addWidget(browseBtn);
    auto* detectBtn = new QPushButton(QStringLiteral("自动检测"), tab);
    dirRow->addWidget(detectBtn);
    layout->addLayout(dirRow);

    auto* osRow = new QHBoxLayout();
    osRow->addWidget(new QLabel(QStringLiteral("系统类型："), tab));
    osCombo_ = new QComboBox(tab);
    osCombo_->addItem(QStringLiteral("自动检测"), 0);
    osCombo_->addItem(QStringLiteral("Windows 7"), 7);
    osCombo_->addItem(QStringLiteral("Windows 10 / 11"), 10);
    osRow->addWidget(osCombo_);
    osRow->addStretch(1);
    layout->addLayout(osRow);

    auto* buttonRow = new QHBoxLayout();
    auto* disableBtn = new QPushButton(QStringLiteral("关闭身份鉴别（WinPE）"), tab);
    auto* enableBtn = new QPushButton(QStringLiteral("恢复身份鉴别（进入系统后）"), tab);
    auto* statusBtn = new QPushButton(QStringLiteral("查询当前状态"), tab);
    buttonRow->addWidget(disableBtn);
    buttonRow->addWidget(enableBtn);
    buttonRow->addWidget(statusBtn);
    buttonRow->addStretch(1);
    layout->addLayout(buttonRow);

    auto* checkRow = new QHBoxLayout();
    auto* infoBtn = new QPushButton(QStringLiteral("显示相关信息"), tab);
    infoBtn->setToolTip(
        QStringLiteral("显示所有相关注册表路径与内容、配置文件路径与内容；再次点击刷新"));
    checkRow->addWidget(infoBtn);
    checkRow->addStretch(1);
    layout->addLayout(checkRow);

    authLog_ = new QPlainTextEdit(tab);
    authLog_->setReadOnly(true);
    authLog_->setMaximumBlockCount(800);
    authLog_->setPlaceholderText(QStringLiteral("操作日志"));
    layout->addWidget(authLog_, 1);

    connect(browseBtn, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择目标 Windows 目录"), windowsDirEdit_->text());
        if (!dir.isEmpty()) windowsDirEdit_->setText(QDir::toNativeSeparators(dir));
    });
    connect(detectBtn, &QPushButton::clicked, this, [this] { autoDetectWindows(); });
    connect(disableBtn, &QPushButton::clicked, this, [this] { runAuth(false); });
    connect(enableBtn, &QPushButton::clicked, this, [this] { runAuth(true); });
    connect(statusBtn, &QPushButton::clicked, this, [this] { queryAuthStatus(); });
    connect(infoBtn, &QPushButton::clicked, this, [this] { showAuthInfo(); });
}

void MainWindow::logWhitelist(const QString& text) { appendLog(whitelistLog_, text); }

void MainWindow::logAuth(const QString& text) { appendLog(authLog_, text); }

void MainWindow::refreshWhitelist() {
    whitelistView_->clear();

    std::vector<std::wstring> regEntries;
    std::wstring regError;
    if (!whitelistReadRegistry(regEntries, regError)) {
        logWhitelist(QStringLiteral("读取注册表失败：") + fromW(regError));
    }

    const std::wstring dbPath = toW(dbPathEdit_->text());
    std::vector<std::pair<std::wstring, int>> dbEntries;
    std::wstring dbError;
    bool dbOk = false;
    if (!dbPath.empty()) {
        dbOk = whitelistReadDb(dbPath, dbEntries, dbError);
        if (!dbOk) logWhitelist(QStringLiteral("读取数据库失败：") + fromW(dbError));
    }

    for (const auto& name : regEntries) {
        int type = 0;
        for (const auto& entry : dbEntries) {
            if (wt::iequals(entry.first, name)) {
                type = entry.second;
                break;
            }
        }
        auto* item = new QListWidgetItem(fromW(name), whitelistView_);
        item->setData(Qt::UserRole, fromW(name));
        if (type != 0) item->setToolTip(QStringLiteral("数据库类型：%1").arg(type));
    }

    for (const auto& entry : dbEntries) {
        bool inRegistry = false;
        for (const auto& name : regEntries) {
            if (wt::iequals(name, entry.first)) {
                inRegistry = true;
                break;
            }
        }
        if (!inRegistry) {
            auto* item = new QListWidgetItem(dbEntryText(entry.first, entry.second) +
                                                 QStringLiteral("  [仅数据库]"),
                                             whitelistView_);
            item->setData(Qt::UserRole, fromW(entry.first));
            item->setForeground(QColor(160, 90, 0));
        }
    }

    QString summary = QStringLiteral("注册表 %1 项").arg((int)regEntries.size());
    if (dbOk) summary += QStringLiteral("，数据库 %1 项").arg((int)dbEntries.size());
    logWhitelist(summary);
}

void MainWindow::browseDatabase() {
    QString start = dbPathEdit_->text().trimmed();
    const QFileInfo info(start);
    if (!start.isEmpty() && !info.isDir()) start = info.absolutePath();
    const QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择 wsttjtools.db"), start,
        QStringLiteral("SQLite 数据库 (*.db);;所有文件 (*)"));
    if (!file.isEmpty()) {
        dbPathEdit_->setText(QDir::toNativeSeparators(file));
        rememberDatabasePath();
        refreshWhitelist();
    }
}

void MainWindow::rememberDatabasePath() {
    const QString path = dbPathEdit_->text().trimmed();
    if (path.isEmpty()) return;
    QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                       QStringLiteral("WstTJTools"), QStringLiteral("WstTJTools"));
    settings.setValue(QStringLiteral("databasePath"), path);
}

void MainWindow::addWhitelist() {
    const std::wstring name = wt::trim(toW(processEdit_->text()));
    if (name.empty()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("请输入进程名称，例如 notepad.exe"));
        return;
    }

    rememberDatabasePath();
    const WhitelistResult result =
        whitelistAdd(name, typeSpin_->value(), toW(dbPathEdit_->text()));
    logWhitelist(QStringLiteral("添加 ") + fromW(name));
    logWhitelist((result.regOk ? QStringLiteral("[注册表] ") : QStringLiteral("[注册表失败] ")) +
                 fromW(result.regMessage));
    logWhitelist((result.dbOk ? QStringLiteral("[数据库] ") : QStringLiteral("[数据库失败] ")) +
                 fromW(result.dbMessage));

    if (result.success()) {
        refreshWhitelist();
    } else {
        QMessageBox::warning(this, QStringLiteral("添加未完全成功"),
                             fromW(result.regMessage) + QStringLiteral("\n\n") +
                                 fromW(result.dbMessage));
    }
}

void MainWindow::deleteWhitelist() {
    const auto items = whitelistView_->selectedItems();
    if (items.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("请先在列表中选择要删除的项"));
        return;
    }

    QStringList names;
    for (auto* item : items) {
        const QString name = item->data(Qt::UserRole).toString();
        if (!name.isEmpty()) names << name;
    }
    if (names.isEmpty()) return;

    rememberDatabasePath();
    if (QMessageBox::question(this, QStringLiteral("确认删除"),
                              QStringLiteral("确定删除以下进程的白名单？\n\n") +
                                  names.join(QStringLiteral("\n")),
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes)
        return;

    bool allOk = true;
    for (const auto& name : names) {
        const WhitelistResult result = whitelistDelete(toW(name), toW(dbPathEdit_->text()));
        logWhitelist(QStringLiteral("删除 ") + name);
        logWhitelist((result.regOk ? QStringLiteral("[注册表] ") : QStringLiteral("[注册表失败] ")) +
                     fromW(result.regMessage));
        logWhitelist((result.dbOk ? QStringLiteral("[数据库] ") : QStringLiteral("[数据库失败] ")) +
                     fromW(result.dbMessage));
        if (!result.success()) allOk = false;
    }

    refreshWhitelist();
    if (!allOk) {
        QMessageBox::warning(this, QStringLiteral("删除未完全成功"),
                             QStringLiteral("部分项目删除失败，请查看日志。"));
    }
}

void MainWindow::autoDetectWindows() {
    const std::wstring dir = wt::autoDetectWindowsDir();
    if (dir.empty()) {
        logAuth(QStringLiteral("自动检测失败，请手工选择 Windows 目录"));
        return;
    }
    windowsDirEdit_->setText(fromW(dir));
    logAuth(QStringLiteral("自动检测到目标目录：") + fromW(dir));
    if (wt::isWinPE()) {
        const auto dirs = wt::findWindowsDirs();
        if (!dirs.empty()) {
            QStringList list;
            for (const auto& d : dirs) list << fromW(d);
            logAuth(QStringLiteral("离线系统列表：") + list.join(QStringLiteral(", ")));
        }
    }
}

void MainWindow::runAuth(bool enable) {
    AuthOptions options;
    options.windowsDir = toW(windowsDirEdit_->text());
    options.osOverride = osCombo_->currentData().toInt();

    logAuth(enable ? QStringLiteral("开始恢复身份鉴别登录...")
                   : QStringLiteral("开始关闭身份鉴别登录..."));
    const AuthResult result = enable ? authEnable(options) : authDisable(options);
    appendLog(authLog_, fromW(result.log));

    if (result.ok) {
        QMessageBox::information(this, QStringLiteral("完成"),
                                 enable ? QStringLiteral("恢复身份鉴别登录完成。")
                                        : QStringLiteral("关闭身份鉴别登录完成。"));
    } else {
        QMessageBox::warning(this, QStringLiteral("操作未完全成功"),
                             QStringLiteral("请查看日志中的失败项。"));
    }
}

void MainWindow::queryAuthStatus() {
    AuthOptions options;
    options.windowsDir = toW(windowsDirEdit_->text());
    options.osOverride = osCombo_->currentData().toInt();

    logAuth(QStringLiteral("查询身份鉴别状态..."));
    const AuthResult result = authStatus(options);
    appendLog(authLog_, fromW(result.log));
}

void MainWindow::showWhitelistInfo() {
    rememberDatabasePath();
    const QString path = dbPathEdit_->text().trimmed();
    if (!whitelistInfo_) {
        whitelistInfo_ = new WhitelistInfoDialog(path, this);
        whitelistInfo_->setAttribute(Qt::WA_DeleteOnClose);
        connect(whitelistInfo_, &QObject::destroyed, this,
                [this] { whitelistInfo_ = nullptr; });
        whitelistInfo_->show();
        return;
    }
    whitelistInfo_->refresh(path);
    whitelistInfo_->raise();
    whitelistInfo_->activateWindow();
}

void MainWindow::showAuthInfo() {
    const QString winDir = windowsDirEdit_->text();
    const int osOverride = osCombo_->currentData().toInt();
    if (!authInfo_) {
        authInfo_ = new AuthInfoDialog(this);
        authInfo_->setAttribute(Qt::WA_DeleteOnClose);
        connect(authInfo_, &QObject::destroyed, this, [this] { authInfo_ = nullptr; });
    }
    authInfo_->refresh(winDir, osOverride);
    authInfo_->show();
    authInfo_->raise();
    authInfo_->activateWindow();
}
