#include "shellprofile.h"

#include "apppaths.h"
#include "qtconfig.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>

namespace {

QString findExecutable(const QString &name) {
    if (name.contains('/')) {
        return QFileInfo::exists(name) ? name : QString();
    }
    return QStandardPaths::findExecutable(name);
}

ShellProfile fallbackProfile(const Config &config,
                             const QString &requested,
                             const QString &commandOverride) {
    ShellProfile profile;
    profile.key = requested.trimmed().toLower();
    if (profile.key.isEmpty()) {
        profile.key = config.getStr("shell").trimmed().toLower();
    }
    if (profile.key.isEmpty()) {
        profile.key = "bash";
    }

    if (profile.key == "custom") {
        QString command = commandOverride.trimmed();
        if (command.isEmpty()) {
            command = config.customShell().trimmed();
        }
        profile.argv = QProcess::splitCommand(command);
        if (profile.argv.isEmpty()) {
            profile.error = "Set a custom shell command in Settings first (for example: fish -i).";
            return profile;
        }
        const QString executable = findExecutable(profile.argv.first());
        if (executable.isEmpty()) {
            profile.error = "Command not found: " + profile.argv.first();
            return profile;
        }
        profile.argv[0] = executable;
        profile.label = QFileInfo(executable).fileName();
        if (profile.label.isEmpty()) {
            profile.label = executable;
        }
        return profile;
    }

    if (profile.key == "pwsh") {
        const QString executable = findExecutable("pwsh");
        if (executable.isEmpty()) {
            profile.error = "PowerShell 7 (pwsh) was not found on PATH. Install it or pick another shell.";
            return profile;
        }
        profile.argv = {executable, "-NoLogo", "-NoExit"};
        profile.label = "PowerShell 7";
        return profile;
    }

    const QString executable = findExecutable("bash");
    if (executable.isEmpty()) {
        profile.error = "bash was not found on PATH. Install it or pick another shell.";
        return profile;
    }
    profile.key = "bash";
    profile.argv = {executable, "-i"};
    profile.label = "Bash";
    return profile;
}

ShellProfile fromJson(const QByteArray &payload) {
    ShellProfile profile;
    const QJsonDocument document = QJsonDocument::fromJson(payload);
    if (!document.isObject()) {
        profile.error = "the shell profile helper returned invalid JSON";
        return profile;
    }
    const QJsonObject object = document.object();
    if (object.contains("error")) {
        profile.error = object.value("error").toString();
        return profile;
    }
    profile.key = object.value("key").toString();
    profile.label = object.value("label").toString();
    profile.echoOff = object.value("echo_off").toBool();
    profile.promptCommand = object.value("prompt_command").toString().toUtf8();
    for (const QJsonValue &value : object.value("argv").toArray()) {
        profile.argv.append(value.toString());
    }
    profile.fromHelper = true;
    if (profile.argv.isEmpty()) {
        profile.error = "the shell profile helper returned an empty command";
    }
    return profile;
}

} // namespace

ShellProfile ShellProfile::resolve(const Config &config,
                                   const QString &requested,
                                   const QString &commandOverride) {
    QString key = requested.trimmed().toLower();
    if (key.isEmpty()) {
        key = config.getStr("shell").trimmed().toLower();
    }
    if (key.isEmpty()) {
        key = "bash";
    }

    const QString python = AppPaths::pythonExecutable();
    if (!python.isEmpty()) {
        QProcess process;
        process.setProcessEnvironment(AppPaths::helperEnvironment());
        process.setWorkingDirectory(AppPaths::root());
        QStringList arguments = {"-m", "deepterminal.profilehelper", "--shell", key};
        if (!commandOverride.trimmed().isEmpty()) {
            arguments << "--command" << commandOverride;
        }
        process.start(python, arguments);
        if (process.waitForStarted(1500) && process.waitForFinished(6000)) {
            const QByteArray stdout_data = process.readAllStandardOutput().trimmed();
            if (process.exitCode() == 0) {
                ShellProfile profile = fromJson(stdout_data);
                if (profile.isValid() || !profile.error.isEmpty()) {
                    return profile;
                }
            } else {
                ShellProfile profile = fromJson(stdout_data);
                if (!profile.error.isEmpty()) {
                    return profile;
                }
            }
        } else {
            process.kill();
            process.waitForFinished(500);
        }
    }
    return fallbackProfile(config, key, commandOverride);
}

QProcessEnvironment ShellProfile::environment() {
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("TERM", "xterm-256color");
    environment.insert("COLORTERM", "truecolor");
    environment.insert("TERM_PROGRAM", "DeepTerminal");
    environment.insert("TERM_PROGRAM_VERSION", AppPaths::kAppVersion);
    environment.remove("NO_COLOR");
    environment.remove("CLICOLOR");
    QString lang = environment.value("LANG");
    if (!lang.toUpper().endsWith("UTF-8") && !lang.toUpper().endsWith("UTF8")) {
        lang = "C.UTF-8";
        environment.insert("LANG", lang);
    }
    if (!environment.contains("LC_CTYPE")) {
        environment.insert("LC_CTYPE", lang);
    }
    return environment;
}
