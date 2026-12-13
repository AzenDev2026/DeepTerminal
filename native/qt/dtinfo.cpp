#include "dtinfo.h"

#include "apppaths.h"
#include "qtconfig.h"

#include <QColor>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QHash>
#include <QStandardPaths>
#include <QSysInfo>
#include <QStringList>

#include <algorithm>

#include "deepterminal_core.h"

namespace {

constexpr int kArtWidth = 28;
constexpr int kArtHeight = 14;
constexpr const char *kHalfBlock = "\xE2\x96\x80"; // ▀

QString sgr(const QColor &fg, const QColor &bg) {
    return QString("\x1b[38;2;%1;%2;%3;48;2;%4;%5;%6m")
        .arg(fg.red())
        .arg(fg.green())
        .arg(fg.blue())
        .arg(bg.red())
        .arg(bg.green())
        .arg(bg.blue());
}

QString shellVersion(const QString &command, const QStringList &arguments,
                     const QRegularExpression &pattern) {
    static QHash<QString, QString> cache;
    const QString key = command + ' ' + arguments.join(' ');
    if (cache.contains(key)) {
        return cache.value(key);
    }
    QString version = "not found";
    const QString executable = QStandardPaths::findExecutable(command);
    if (!executable.isEmpty()) {
        QProcess process;
        process.start(executable, arguments);
        if (process.waitForStarted(1000) && process.waitForFinished(8000)) {
            const QString output = QString::fromUtf8(process.readAllStandardOutput());
            const QRegularExpressionMatch match = pattern.match(output);
            if (match.hasMatch()) {
                version = match.captured(1);
            } else if (!output.trimmed().isEmpty()) {
                version = output.trimmed().section('\n', 0, 0).trimmed();
            } else {
                version = "unknown";
            }
        }
    }
    cache.insert(key, version);
    return version;
}

QStringList artRows(const QString &icon_path, int width, int height,
                    const QColor &background) {
    if (width <= 0 || height <= 0) {
        return {};
    }
    QImage image(icon_path);
    if (image.isNull()) {
        return {};
    }
    const int pixel_width = width;
    const int pixel_height = height * 2;
    QImage canvas(pixel_width, pixel_height, QImage::Format_ARGB32);
    canvas.fill(background);
    QImage scaled = image.scaled(pixel_width, pixel_height, Qt::KeepAspectRatio,
                                 Qt::SmoothTransformation);

    /* Lift the icon's own contrast like the Python DTinfo art does: the
       icon is mostly grey and turns into a dim smudge at this size. */
    QVector<int> luminance;
    for (int y = 0; y < scaled.height(); ++y) {
        for (int x = 0; x < scaled.width(); ++x) {
            const QColor color = scaled.pixelColor(x, y);
            if (color.alpha() == 0) {
                continue;
            }
            luminance.append(int(0.299 * color.red() + 0.587 * color.green() +
                                 0.114 * color.blue()));
        }
    }
    if (!luminance.isEmpty()) {
        std::sort(luminance.begin(), luminance.end());
        const int low = luminance[std::max(0, int(luminance.size()) / 20)];
        const int high = luminance[std::min(int(luminance.size()) - 1,
                                            int(luminance.size()) * 19 / 20)];
        const int span = std::max(1, high - low);
        QImage stretched(scaled.size(), QImage::Format_ARGB32);
        stretched.fill(0);
        for (int y = 0; y < scaled.height(); ++y) {
            for (int x = 0; x < scaled.width(); ++x) {
                const QColor color = scaled.pixelColor(x, y);
                if (color.alpha() == 0) {
                    continue;
                }
                const auto stretch = [low, span](int channel) {
                    return std::clamp(int((channel - low) / double(span) * 255), 0, 255);
                };
                stretched.setPixelColor(
                    x, y,
                    QColor(stretch(color.red()), stretch(color.green()),
                           stretch(color.blue()), color.alpha()));
            }
        }
        scaled = stretched;
    }

    QPainter painter(&canvas);
    painter.drawImage((pixel_width - scaled.width()) / 2,
                      (pixel_height - scaled.height()) / 2, scaled);
    painter.end();

    QStringList rows;
    for (int row = 0; row < height; ++row) {
        QString line;
        for (int column = 0; column < width; ++column) {
            const QColor top = canvas.pixelColor(column, row * 2);
            const QColor bottom = canvas.pixelColor(column, row * 2 + 1);
            line += sgr(top, bottom);
            line += QString::fromUtf8(kHalfBlock);
        }
        line += "\x1b[0m";
        rows.append(line);
    }
    return rows;
}

QStringList infoLines(const Theme &theme) {
    const QString bash = shellVersion(
        "bash", {"--version"}, QRegularExpression("GNU bash, version ([0-9.]+)"));
    const QString pwsh = shellVersion(
        "pwsh", {"--version"}, QRegularExpression("([0-9]+(?:\\.[0-9]+)+)"));
    QStringList lines;
    lines << QString("\x1b[1;38;2;%1;%2;%3mDeepTerminal %4\x1b[0m \x1b[38;2;%1;%2;%3m"
                     "— native Qt6 / C++ terminal\x1b[0m")
                 .arg(theme.accent.red())
                 .arg(theme.accent.green())
                 .arg(theme.accent.blue())
                 .arg(AppPaths::kAppVersion);
    lines << "for PowerShell 7, Bash and any shell";
    lines << "";
    lines << "  PowerShell Core  " + pwsh;
    lines << "  Bash             " + bash;
    lines << QString("  Qt               %1").arg(QString::fromLatin1(qVersion()));
    lines << QString("  C++ core         %1").arg(QString::fromLatin1(DT_CORE_VERSION));
    lines << "  Kernel           " + QSysInfo::kernelVersion();
    lines << "";
    lines << "  DTinfo for info · codeout for fun";
    return lines;
}

} // namespace

namespace DtInfo {

QString build(const Theme &theme, int columns, const QString &iconPath) {
    int width = 0;
    int height = 0;
    if (columns >= 88) {
        width = kArtWidth;
        height = kArtHeight;
    } else if (columns >= 64) {
        width = 20;
        height = 10;
    }
    const QStringList art = artRows(iconPath, width, height, theme.bg);
    const QStringList info = infoLines(theme);
    const int rows = qMax(art.size(), info.size());
    QString text;
    for (int index = 0; index < rows; ++index) {
        const QString left = index < art.size() ? art[index] : QString();
        const QString right = index < info.size() ? info[index] : QString();
        if (!left.isEmpty()) {
            text += left + "\x1b[0m   ";
        } else if (width > 0) {
            text += QString(width, QChar(' ')) + "   ";
        }
        text += right;
        text += "\r\n";
    }
    return text;
}

QString aboutText(const Theme &theme) {
    QString text = infoLines(theme).join('\n');
    static const QRegularExpression ansi("\x1b\\[[0-9;]*m");
    text.remove(ansi);
    return text;
}

} // namespace DtInfo
