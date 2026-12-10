#pragma once

#include <QtWidgets/QMainWindow>

class QLineEdit;
class QListWidget;
class QSpinBox;
class QPlainTextEdit;
class QComboBox;
class WhitelistInfoDialog;
class AuthInfoDialog;

class MainWindow : public QMainWindow {
public:
    explicit MainWindow(QWidget* parent = nullptr);

private:
    void buildWhitelistTab();
    void buildAuthTab();

    void refreshWhitelist();
    void addWhitelist();
    void deleteWhitelist();
    void browseDatabase();
    void rememberDatabasePath();
    void showWhitelistInfo();

    void autoDetectWindows();
    void runAuth(bool enable);
    void queryAuthStatus();
    void showAuthInfo();

    void logWhitelist(const QString& text);
    void logAuth(const QString& text);

    QLineEdit* dbPathEdit_ = nullptr;
    QListWidget* whitelistView_ = nullptr;
    QLineEdit* processEdit_ = nullptr;
    QSpinBox* typeSpin_ = nullptr;
    QPlainTextEdit* whitelistLog_ = nullptr;

    QLineEdit* windowsDirEdit_ = nullptr;
    QComboBox* osCombo_ = nullptr;
    QPlainTextEdit* authLog_ = nullptr;

    WhitelistInfoDialog* whitelistInfo_ = nullptr;
    AuthInfoDialog* authInfo_ = nullptr;
};
