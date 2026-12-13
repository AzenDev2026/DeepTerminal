/* Shared paths, versions and environment for the Qt6 frontend. */
#ifndef DEEPTERMINAL_APPPATHS_H
#define DEEPTERMINAL_APPPATHS_H

#include <QProcessEnvironment>
#include <QString>

namespace AppPaths {

inline constexpr const char *kAppVersion = "6.0.0";

/* Directory that contains deepter.py / deepterminal/ and deepterm.png. */
QString root();
QString iconPath();
QString pythonExecutable();
QProcessEnvironment helperEnvironment();

} // namespace AppPaths

#endif // DEEPTERMINAL_APPPATHS_H
