/* DTinfo: the in-terminal icon + version banner for the Qt6 frontend. */
#ifndef DEEPTERMINAL_DTINFO_H
#define DEEPTERMINAL_DTINFO_H

#include <QString>

struct Theme;

namespace DtInfo {

/* The complete DTinfo text, with \r\n line endings, ready to feed a screen. */
QString build(const Theme &theme, int columns, const QString &iconPath);
QString aboutText(const Theme &theme);

} // namespace DtInfo

#endif // DEEPTERMINAL_DTINFO_H
