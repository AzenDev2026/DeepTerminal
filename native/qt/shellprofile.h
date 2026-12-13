/* Resolve the shell for a new tab.  The existing Python prompt designer is
 * reused through deepterminal.profilehelper so prompts, DTinfo and codeout
 * setup stay identical to the Python UI. */
#ifndef DEEPTERMINAL_SHELLPROFILE_H
#define DEEPTERMINAL_SHELLPROFILE_H

#include <QByteArray>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

class Config;

struct ShellProfile {
    QString key;
    QString label;
    QStringList argv;
    QByteArray promptCommand;
    bool echoOff = false;
    bool fromHelper = false;
    QString error;

    bool isValid() const { return error.isEmpty() && !argv.isEmpty(); }

    static ShellProfile resolve(const Config &config,
                                const QString &requested = QString(),
                                const QString &commandOverride = QString());
    static QProcessEnvironment environment();
};

#endif // DEEPTERMINAL_SHELLPROFILE_H
