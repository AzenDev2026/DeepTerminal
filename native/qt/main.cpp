/* Temporary launcher used while the Qt6 window is built up. */
#include <QApplication>
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QMessageBox>
#include <QTimer>

#include <cstdio>
#include <cstring>

#include "apppaths.h"
#include "qtconfig.h"
#include "mainwindow.h"
#include "shellprofile.h"

int main(int argc, char **argv) {
    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--version") == 0 ||
            std::strcmp(argv[index], "-v") == 0) {
            std::printf("DeepTerminal %s\n", AppPaths::kAppVersion);
            return 0;
        }
    }
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName("DeepTerminal");
    QCoreApplication::setApplicationVersion(AppPaths::kAppVersion);
    QCoreApplication::setOrganizationName("AzenDev");
    QGuiApplication::setDesktopFileName("deepterminal");
    app.setWindowIcon(QIcon(AppPaths::iconPath()));

    QCommandLineParser parser;
    parser.setApplicationDescription("DeepTerminal — native Qt6 / C++ terminal");
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption shell_option("shell", "Shell for the first tab.", "shell");
    QCommandLineOption command_option("command", "Custom shell command.", "command");
    QCommandLineOption dir_option("working-dir", "Start directory.", "dir");
    QCommandLineOption screenshot_option("screenshot", "Save a window screenshot and quit.",
                                         "file");
    parser.addOption(shell_option);
    parser.addOption(command_option);
    parser.addOption(dir_option);
    parser.addOption(screenshot_option);
    parser.process(app);

    Config config;
    MainWindow window(&config, parser.value(shell_option), parser.value(command_option),
                      parser.value(dir_option));
    window.show();
    if (!parser.value(screenshot_option).isEmpty()) {
        const QString path = parser.value(screenshot_option);
        QTimer::singleShot(2800, &app, [&window, path]() {
            window.grab().save(path);
            QCoreApplication::quit();
        });
    }
    return app.exec();
}
