#include "apppaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace {

QString findRoot() {
    const QString from_env = qEnvironmentVariable("DEEPTERMINAL_ROOT").trimmed();
    if (!from_env.isEmpty()) {
        const QString candidate = QDir(from_env).absolutePath();
        if (QFileInfo::exists(candidate + "/deepterminal/config.py")) {
            return candidate;
        }
    }

    QStringList starts;
    starts << QCoreApplication::applicationDirPath() << QDir::currentPath();
    for (const QString &start : starts) {
        QDir dir(start);
        for (int depth = 0; depth < 8; ++depth) {
            if (QFileInfo::exists(dir.filePath("deepterminal/config.py"))) {
                return dir.absolutePath();
            }
            if (!dir.cdUp()) {
                break;
            }
        }
    }
    return QCoreApplication::applicationDirPath();
}

} // namespace

namespace AppPaths {

QString root() {
    static const QString cached = findRoot();
    return cached;
}

QString iconPath() {
    return root() + "/deepterm.png";
}

QString pythonExecutable() {
    const QString override = qEnvironmentVariable("DEEPTERMINAL_PYTHON").trimmed();
    if (!override.isEmpty() && QFileInfo::exists(override)) {
        return override;
    }
    const QString venv = root() + "/.venv/bin/python";
    if (QFileInfo::exists(venv)) {
        return venv;
    }
    return QStandardPaths::findExecutable("python3");
}

QProcessEnvironment helperEnvironment() {
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    const QString root_dir = root();
    if (QFileInfo::exists(root_dir + "/deepterminal/config.py")) {
        QString python_path = environment.value("PYTHONPATH");
        if (!python_path.isEmpty()) {
            python_path.prepend(':');
        }
        environment.insert("PYTHONPATH", root_dir + python_path);
    }
    environment.insert("DEEPTERMINAL_ROOT", root_dir);
    return environment;
}

} // namespace AppPaths
