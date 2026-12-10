#include <windows.h>

#include <QtCore/QCoreApplication>
#include <QtGui/QFont>
#include <QtWidgets/QApplication>
#include <QtWidgets/QMessageBox>

#include "common.h"
#include "ui.h"

extern "C" __declspec(dllexport) int WstTJToolsRunGui() {
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);

    int argc = 1;
    char appName[] = "WstTJTools.exe";
    char* argv[] = {appName, nullptr};
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("WstTJTools"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    app.setFont(QFont(QStringLiteral("Microsoft YaHei"), 9));

    if (!wt::isElevated()) {
        QMessageBox::warning(
            nullptr, QStringLiteral("权限提示"),
            QStringLiteral("当前不是管理员权限，写入注册表和数据库可能失败。\n"
                           "建议右键选择“以管理员身份运行”。"));
    }

    MainWindow window;
    window.show();
    return app.exec();
}
