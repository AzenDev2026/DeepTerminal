/* Headless tests for the C++ Qt6 frontend. */
#include <QApplication>
#include <QClipboard>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QComboBox>
#include <QTabWidget>

#include <algorithm>
#include <cstdio>
#include <functional>

#include "mainwindow.h"
#include "settingsdialog.h"
#include "qtconfig.h"
#include "shellprofile.h"
#include "terminalwidget.h"

namespace {

int failures = 0;

void check(const char *name, bool condition, const QString &detail = QString()) {
    if (condition) {
        std::printf("PASS  %s\n", name);
    } else {
        std::printf("FAIL  %s%s%s\n", name, detail.isEmpty() ? "" : ": ",
                    detail.toUtf8().constData());
        ++failures;
    }
}

bool waitFor(const std::function<bool()> &predicate, int timeout_ms = 8000) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeout_ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (predicate()) {
            return true;
        }
        QThread::msleep(10);
    }
    return false;
}

ShellProfile plainBash() {
    ShellProfile profile;
    profile.key = "bash";
    profile.label = "Bash";
    profile.argv = {"/bin/bash", "-i"};
    profile.echoOff = false;
    return profile;
}

void testTerminal() {
    Config config;
    config.set("font_size", 10);
    config.set("scrollback", 1000);
    config.set("auto_font", false);
    config.sync();

    TerminalWidget view(&config, plainBash());
    view.resize(900, 560);
    view.show();
    check("terminal starts a shell",
          waitFor([&view]() { return !view.screenText().trimmed().isEmpty(); }, 10000),
          view.screenText().trimmed().right(200));
    view.writeInput("printf 'qt-terminal-ok\\n'\r");
    check("terminal output appears",
          waitFor([&view]() { return view.screenText().contains("qt-terminal-ok"); }),
          view.screenText().right(300));

    const int rows = view.rows();
    const int columns = view.columns();
    const QString expected = QString("%1 %2").arg(rows).arg(columns);
    view.writeInput("stty size\r");
    check("pty window size matches the grid",
          waitFor([&view, expected]() { return view.screenText().contains(expected); }),
          expected + " / " + view.screenText().right(200));
    check("grid is a real terminal size", rows >= 2 && columns >= 2,
          QString("%1x%2").arg(columns).arg(rows));

    view.resize(700, 420);
    check("resize changes the grid",
          waitFor([&view, rows, columns]() {
              return view.rows() != rows || view.columns() != columns;
          }, 3000));
    const QString resized = QString("%1 %2").arg(view.rows()).arg(view.columns());
    view.writeInput("stty size\r");
    check("resize reaches the pty",
          waitFor([&view, resized]() { return view.screenText().contains(resized); }),
          resized);

    view.writeInput("printf 'ALT-QT'; sleep 0.2; printf '\\033[?1049h\\033[2JALT-SCREEN'; sleep 0.4; printf '\\033[?1049l'\r");
    check("alternate screen shows content",
          waitFor([&view]() { return view.altScreen() &&
                                     view.screenText().contains("ALT-SCREEN"); }, 4000),
          view.screenText().right(300));
    check("alternate screen restores the shell",
          waitFor([&view]() { return !view.altScreen(); }, 4000),
          view.screenText().trimmed().right(500));

    view.writeInput("printf '\\033]663;dtinfo\\007'\r");
    check("DTinfo marker shows the native banner",
          waitFor([&view]() {
              return view.screenText().contains("DeepTerminal 6.0.0") &&
                     view.screenText().contains("native Qt6");
          }, 8000),
          view.screenText().left(400));
    check("DTinfo lists the C++ core", view.screenText().contains("C++ core 6.0.0") ||
                                            view.screenText().contains("C++ core"));
    view.writeInput("printf '\\033]663;codeout 1s super\\007'\r");
    check("codeout marker starts the show",
          waitFor([&view]() { return view.codeoutActive(); }, 3000));
    check("codeout prints tagged lines",
          waitFor([&view]() {
              return view.screenText().contains("[successful]") ||
                     view.screenText().contains("[error]") ||
                     view.screenText().contains("[loading]");
          }, 3000),
          view.screenText().right(400));
    view.writeInput("\x03");
    check("Ctrl+C stops codeout", waitFor([&view]() { return !view.codeoutActive(); }, 3000));

    view.writeInput("echo find-me-qt\r");
    waitFor([&view]() { return view.screenText().contains("find-me-qt"); });
    const int matches = view.search("find-me-qt");
    check("search finds output", matches >= 1, QString::number(matches));
    check("search selects a match", view.searchPosition() == 0);
    view.clearSearch();
    view.selectAll();
    check("selection covers the screen", view.selectionText().contains("find-me-qt"),
          view.selectionText().right(200));
    view.copySelection();
    check("copy puts text on the clipboard",
          QApplication::clipboard()->text().contains("find-me-qt"));

    view.shutdown();
    view.close();
    QCoreApplication::processEvents();
}

void testMainWindow() {
    Config config;
    config.set("shell", "bash");
    config.set("font_size", 10);
    config.set("restore_session", true);
    config.sync();

    {
        MainWindow window(&config);
        window.resize(900, 560);
        window.show();
        check("main window opens one terminal",
              waitFor([&window]() {
                  return window.findChildren<TerminalWidget *>().size() == 1;
              }, 5000));
        auto *view = window.findChild<TerminalWidget *>();
        check("main window terminal is alive", view != nullptr);
        if (view) {
            check("main window shell prompt appears",
                  waitFor([view]() { return !view->screenText().trimmed().isEmpty(); }, 10000),
                  view->screenText().trimmed().right(200));
        }
        QMetaObject::invokeMethod(&window, "newDefaultTab", Qt::DirectConnection);
        check("main window adds a tab",
              waitFor([&window]() {
                  return window.findChildren<TerminalWidget *>().size() == 2;
              }, 5000),
              QString::number(window.findChildren<TerminalWidget *>().size()));

        QMetaObject::invokeMethod(&window, "splitHorizontal", Qt::DirectConnection);
        check("main window splits the view",
              waitFor([&window]() {
                  return window.findChildren<QTabWidget *>().size() >= 2 &&
                         window.findChildren<TerminalWidget *>().size() >= 3;
              }, 8000),
              QString::number(window.findChildren<QTabWidget *>().size()));

        SettingsDialog dialog(&config);
        check("settings dialog exposes the shell choice", dialog.findChildren<QComboBox *>().size() >= 1);
        dialog.close();

        window.close();
        QCoreApplication::processEvents();
        check("session file is written on close",
              QFile::exists(QFileInfo(config.filePath()).absolutePath() + "/session.json"));

        MainWindow restored(&config);
        restored.resize(900, 560);
        restored.show();
        check("session restores tabs and panes",
              waitFor([&restored]() {
                  return restored.findChildren<TerminalWidget *>().size() >= 3;
              }, 8000),
              QString::number(restored.findChildren<TerminalWidget *>().size()));
        restored.close();
        QCoreApplication::processEvents();
    }
}

} // namespace

int main(int argc, char **argv) {
    QTemporaryDir temp_dir;
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("XDG_CONFIG_HOME", temp_dir.path().toUtf8());
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName("DeepTerminal");
    QCoreApplication::setOrganizationName("AzenDev");

    testTerminal();
    testMainWindow();

    if (failures > 0) {
        std::printf("\n%d Qt frontend failure(s)\n", failures);
        return 1;
    }
    std::printf("\nQt frontend checks passed.\n");
    return 0;
}
